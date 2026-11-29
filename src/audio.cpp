// The APU: Emulator/Audio/APUThreadWrapper.cs, APU.cs, XSound/XSoundPlayer.cs, Wav/WavStreamingPlayer.cs,
// Ogg/OggStreamingPlayer.cs. Callers queue commands; the APU thread wakes on each (condition variable),
// starts XSound sounds and runs stream commands, all on one SDL playback device: each sound or stream is
// an SDL_AudioStream bound to it, and SDL mixes them. A sound is synthesised while it plays, by its
// stream's get callback on SDL's device thread, so PLAY never waits for synthesis. Without
// C93_AUDIO_OUT (the conformance runner) or without a device, commands are accepted and dropped.
// XSound (D-43, docs/SOUND.md): each PLAY plays its own definition; sounds PLAYed together (none newer
// than 0.3 ms, 2 ms at most) are bound in one call, so they start in the same device buffer. A sound
// that cannot start (sample rate outside 8000..48000, kMaxVoices playing) is dropped and logged; audio
// stays up (the reference's APU thread died there).
// Reproduced quirks:
//  - Mono is panned centre at -3 dB per side, stereo plays as is (OpenAL Soft's pan law, which MonoGame used).
//  - WAV: the reference's minimal RIFF parser (16-bit assumed, >2 channels play as mono, one non-"data"
//    chunk skipped, everything after the data start up to the end of the file is audio). Streams refill
//    in 250 ms chunks while fewer than two are queued; at the end of an unlooped stream Stop() drops what
//    is still queued, so the last 250-500 ms are never heard. Volume is clamped to 0..1.
// Not reproduced (DECISIONS D-21): the reference's Ogg path decoded the header packets as audio, assumed
// mono and could not play a real file; the port decodes Ogg Opus at 48 kHz properly (channels, pre-skip, gain).
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <random>
#include <thread>

#include "audio.h"
#include "log.h"
#include "netrandom.h"
#if C93_AUDIO_OUT
#include <SDL3/SDL.h>
#include <ogg/ogg.h>
#include <opus.h>
#endif

namespace c93 {
namespace {

struct Cmd {
    enum Op : uint8_t { Register, Play, Pause, Stop, Volume, Loop } op;
    Stream stream = Stream::Wav;
    uint8_t ch = 0;
    float value = 0;
    std::string path;
};

using Clock = std::chrono::steady_clock;
constexpr int kQueuedSounds = 64;   // PLAYs waiting for the APU thread; more in one go are dropped
std::mutex gLock;                   // guards the queues below, held only to push or pop
std::condition_variable gWake;
std::deque<Cmd> gQueue;             // stream commands
XSoundParams gSounds[kQueuedSounds];
int gSoundHead = 0, gSoundCount = 0, gSoundsLost = 0;
std::atomic<int64_t> gLastPlay{0};  // Clock ticks of the newest PLAY
std::atomic<bool> gRunning{false};
std::thread gThread;

void push(Cmd c) {
    if (!gRunning.load(std::memory_order_relaxed)) return;
    {
        std::lock_guard g(gLock);
        gQueue.push_back(std::move(c));
    }
    gWake.notify_one();
}

#if C93_AUDIO_OUT
SDL_AudioDeviceID gDev = 0;
constexpr float kCentre = 0.70710678f;
NetRandom gSeeds{int32_t(std::random_device{}() & 0x7FFFFFFF)};   // a noise seed per sound

// shortcut: 64 voices, each synthesised on the device thread (cost: PLAN.md Benchmarks); raise it if a
// tracker needs more and the slowest target (Pi Zero 2 W) keeps up
constexpr size_t kMaxVoices = 64;
struct Voice {
    XSound* gen = nullptr;
    SDL_AudioStream* s = nullptr;
    std::atomic<bool> ended{false};
    bool flushed = false;   // APU thread only
    ~Voice() { if (s) SDL_DestroyAudioStream(s); xsoundDelete(gen); }   // destroying unbinds: no callback after
};
std::vector<std::unique_ptr<Voice>> gVoices;   // XSound sounds still playing (APU thread only)

// Synthesises what the device asks for, when it asks (SDL's device thread, the stream locked).
void SDLCALL voiceFill(void* user, SDL_AudioStream* s, int additional, int) {
    auto* v = static_cast<Voice*>(user);
    int16_t buf[1024];
    for (int want = additional / 2; want > 0 && !v->ended.load(std::memory_order_relaxed);) {
        int n = std::min(want, 1024), got = xsoundRender(v->gen, buf, n);
        if (got > 0) SDL_PutAudioStreamData(s, buf, got * 2);
        if (got < n) v->ended.store(true);
        want -= got;
    }
}

void reapVoices() {
    std::erase_if(gVoices, [](const std::unique_ptr<Voice>& v) {
        if (!v->ended.load()) return false;
        // A resampling stream holds its last input back until flushed: without this it never drains.
        if (!v->flushed) { SDL_FlushAudioStream(v->s); v->flushed = true; }
        return SDL_GetAudioStreamQueued(v->s) == 0 && SDL_GetAudioStreamAvailable(v->s) == 0;
    });
}

// The sound's voice, primed with its first 1024 samples; nullptr (logged once per cause) when it cannot play.
Voice* startSound(const XSoundParams& p) {
    static bool badRate = false, full = false;
    float r = p.sampleRate;
    if (!(r >= 8000 && r < 48001)) {
        if (!badRate) LOGW("Audio: PLAY sound at %g Hz is outside 8000..48000; dropped (further ones not logged)", double(r));
        badRate = true;
        return nullptr;
    }
    if (gVoices.size() >= kMaxVoices) {
        if (!full) LOGW("Audio: %d sounds already playing; new sounds are dropped until one ends", int(kMaxVoices));
        full = true;
        return nullptr;
    }
    full = false;
    SDL_AudioSpec spec{SDL_AUDIO_S16, 1, int(r)};
    SDL_AudioStream* s = SDL_CreateAudioStream(&spec, nullptr);
    if (!s) { LOGW("Audio: cannot create a sound stream (%s); sound dropped", SDL_GetError()); return nullptr; }
    auto v = std::make_unique<Voice>();
    v->gen = xsoundNew(p, gSeeds.next(0, INT32_MAX));
    v->s = s;
    SDL_SetAudioStreamGain(s, kCentre);
    int16_t buf[1024];
    int got = xsoundRender(v->gen, buf, 1024);
    if (got > 0) SDL_PutAudioStreamData(s, buf, got * 2);
    if (got < 1024) v->ended = true;
    SDL_SetAudioStreamGetCallback(s, voiceFill, v.get());
    gVoices.push_back(std::move(v));
    return gVoices.back().get();
}

// --- WAV / Ogg streams ----------------------------------------------------------------------------
struct Channel {
    bool ogg = false, valid = false, playing = false, paused = false, stopped = false, looped = false;
    SDL_AudioStream* s = nullptr;
    std::vector<uint8_t> file;
    size_t pos = 0, dataStart = 0, chunk = 0;   // chunk: 250 ms of output bytes
    int rate = 48000, channels = 1;
    float volume = 1;
    // Ogg Opus decoder state
    ogg_sync_state oy{};
    ogg_stream_state os{};
    bool oyInit = false, osInit = false;
    OpusDecoder* dec = nullptr;
    int skip = 0;                 // pre-skip samples per channel still to drop
    std::vector<int16_t> pcm;     // decoded, not yet queued
    size_t pcmPos = 0;

    void oggClose() {
        if (osInit) ogg_stream_clear(&os);
        if (oyInit) ogg_sync_clear(&oy);
        if (dec) opus_decoder_destroy(dec);
        osInit = oyInit = false;
        dec = nullptr;
    }
    ~Channel() { if (s) SDL_DestroyAudioStream(s); oggClose(); }

    bool nextPacket(ogg_packet& op) {
        for (;;) {
            if (osInit) {
                int r = ogg_stream_packetout(&os, &op);
                if (r == 1) return true;
                if (r < 0) continue;   // a gap in the stream: take the next packet
            }
            ogg_page og;
            while (ogg_sync_pageout(&oy, &og) != 1) {
                if (pos >= file.size()) return false;
                size_t n = std::min<size_t>(4096, file.size() - pos);
                std::memcpy(ogg_sync_buffer(&oy, long(n)), &file[pos], n);
                ogg_sync_wrote(&oy, long(n));
                pos += n;
            }
            if (!osInit) { ogg_stream_init(&os, ogg_page_serialno(&og)); osInit = true; }
            ogg_stream_pagein(&os, &og);   // libogg refuses pages of other logical streams
        }
    }
    // (Re)starts decoding at the file start: OpusHead, OpusTags, then audio.
    bool oggOpen() {
        oggClose();
        ogg_sync_init(&oy);
        oyInit = true;
        pos = 0;
        pcm.clear();
        pcmPos = 0;
        ogg_packet op;
        if (!nextPacket(op) || op.bytes < 19 || std::memcmp(op.packet, "OpusHead", 8) != 0) return false;
        channels = op.packet[9];
        skip = op.packet[10] | op.packet[11] << 8;
        int gain = int16_t(op.packet[16] | op.packet[17] << 8);
        if (channels < 1 || channels > 2) return false;   // shortcut: surround needs opus_multistream, add it if a file needs it
        if (!nextPacket(op)) return false;                 // OpusTags
        int err = 0;
        dec = opus_decoder_create(48000, channels, &err);
        if (!dec) return false;
        opus_decoder_ctl(dec, OPUS_SET_GAIN(gain));
        return true;
    }
    // Ogg: decoded 16-bit PCM bytes; WAV: file bytes. 0 at the end.
    size_t read(uint8_t* dst, size_t want) {
        if (!ogg) {
            size_t n = std::min(want, file.size() - pos);
            std::memcpy(dst, file.data() + pos, n);
            pos += n;
            return n;
        }
        while (pcmPos == pcm.size()) {
            ogg_packet op;
            if (!dec || !nextPacket(op)) return 0;
            pcm.resize(5760 * size_t(channels));   // 120 ms, the longest Opus packet
            int n = opus_decode(dec, op.packet, opus_int32(op.bytes), pcm.data(), 5760, 0);
            pcm.resize(size_t(std::max(n, 0)) * channels);   // a broken packet decodes to nothing
            int drop = std::min(skip, std::max(n, 0));
            skip -= drop;
            pcmPos = size_t(drop) * channels;
        }
        size_t n = std::min(want / 2, pcm.size() - pcmPos);
        std::memcpy(dst, pcm.data() + pcmPos, n * 2);
        pcmPos += n;
        return n * 2;
    }
    void rewind() { if (ogg) oggOpen(); else pos = dataStart; }
    void gain() { SDL_SetAudioStreamGain(s, volume * (channels == 2 ? 1.0f : kCentre)); }

    // Play: start, restart after Stop, or resume. Returns whether to bind the stream to the device
    // (done by the caller outside the stream lock: binding takes the device lock).
    bool play() {
        if (!valid || (playing && !paused)) return false;
        if (!playing && stopped) { rewind(); stopped = false; }
        paused = false;
        playing = true;
        return true;
    }
    bool pause() {   // returns whether to unbind (which keeps what is queued)
        if (!valid || paused || !playing) return false;
        paused = true;
        return true;
    }
    void stop() {
        if (!valid || (stopped && !playing)) return;
        stopped = true;
        paused = playing = false;
        SDL_ClearAudioStream(s);
        rewind();
    }
    // DynamicSound_BufferNeeded, run by SDL whenever the device pulls from this stream.
    std::vector<uint8_t> buf;   // one chunk
    void refill() {
        while (playing && !paused && !stopped && (size_t(SDL_GetAudioStreamQueued(s)) + chunk - 1) / chunk < 2) {
            size_t got = 0;
            bool rewound = false;
            while (got < chunk) {
                size_t n = read(buf.data() + got, chunk - got);
                if (n == 0) {
                    if (looped && !rewound) { rewind(); rewound = true; continue; }   // an empty file stops (the reference hung)
                    stop();
                    return;
                }
                rewound = false;
                got += n;
            }
            SDL_PutAudioStreamData(s, buf.data(), int(got));
        }
    }
};
std::unique_ptr<Channel> gCh[2][256];

void SDLCALL refillCallback(void* c, SDL_AudioStream*, int, int) { static_cast<Channel*>(c)->refill(); }

// WavStreamingPlayer.ParseWaveFileHeader: little-endian fields, failures make the channel invalid.
bool parseWav(Channel& c) {
    const std::vector<uint8_t>& f = c.file;
    size_t p = 0;
    bool ok = true;
    auto take = [&](size_t n) { if (p + n > f.size()) { ok = false; return size_t(0); } size_t at = p; p += n; return at; };
    auto u32 = [&] { size_t a = take(4); return ok ? uint32_t(f[a] | f[a + 1] << 8 | f[a + 2] << 16 | uint32_t(f[a + 3]) << 24) : 0u; };
    auto u16 = [&] { size_t a = take(2); return ok ? uint16_t(f[a] | f[a + 1] << 8) : uint16_t(0); };
    auto id = [&](const char* s) { size_t a = take(4); return ok && std::memcmp(&f[a], s, 4) == 0; };
    auto skip = [&](int32_t n) { if (n < 0) ok = false; else p = std::min(f.size(), p + size_t(n)); };   // BinaryReader.ReadBytes
    if (!id("RIFF")) return false;
    u32();
    if (!id("WAVE") || !id("fmt ")) return false;
    int32_t fmtSize = int32_t(u32());
    if (u16() != 1) return false;   // PCM only
    c.channels = int16_t(u16());
    c.rate = int32_t(u32());
    u32(); u16();
    int bits = int16_t(u16());
    if (fmtSize > 16) skip(fmtSize - 16);
    if (!ok) return false;
    if (!id("data")) {
        if (!ok) return false;
        skip(int32_t(u32()));
        if (!id("data")) return false;
    }
    u32();   // the data size is ignored: the reference streams to the end of the file
    c.dataStart = c.pos = p;
    int frame = c.channels * (bits / 8);
    c.channels = c.channels == 2 ? 2 : 1;
    // shortcut: frames < 1 byte, and chunks that are not whole output frames (MonoGame threw), are refused
    c.chunk = size_t(c.rate) * size_t(std::max(frame, 0)) * 250 / 1000 / (2 * c.channels) * (2 * c.channels);
    return ok && frame > 0 && c.chunk > 0 && c.rate >= 8000 && c.rate <= 48000;   // DynamicSoundEffectInstance range
}

void registerStream(Stream kind, const std::string& path, uint8_t ch) {
    auto& slot = gCh[int(kind)][ch];
    slot.reset();
    auto c = std::make_unique<Channel>();
    c->ogg = kind == Stream::Ogg;
    size_t size = 0;
    if (void* data = SDL_LoadFile(path.c_str(), &size)) {   // shortcut: whole file in memory, stream from disk if files get big
        c->file.assign(static_cast<uint8_t*>(data), static_cast<uint8_t*>(data) + size);
        SDL_free(data);
        c->valid = c->ogg ? c->oggOpen() : parseWav(*c);
    }
    if (c->valid && c->ogg) c->chunk = size_t(48000) * c->channels * 2 * 250 / 1000;
    if (c->valid) {
        SDL_AudioSpec spec{SDL_AUDIO_S16, c->channels, c->ogg ? 48000 : c->rate};
        c->s = SDL_CreateAudioStream(&spec, nullptr);
        c->valid = c->s != nullptr;
    }
    if (c->valid) {
        c->buf.resize(c->chunk);
        SDL_SetAudioStreamGetCallback(c->s, refillCallback, c.get());
        c->gain();
    } else LOGW("Audio: %s is not a playable %s file; channel %d stays silent", path.c_str(), c->ogg ? "Ogg Opus" : "PCM WAV", ch);
    slot = std::move(c);
}

// Runs one stream command on the APU thread.
void run(const Cmd& c) {
    if (c.op == Cmd::Register) { registerStream(c.stream, c.path, c.ch); return; }
    Channel* ch = gCh[int(c.stream)][c.ch].get();
    if (!ch) return;
    if (c.op == Cmd::Loop) { ch->looped = c.value != 0; return; }
    if (!ch->valid) return;
    SDL_LockAudioStream(ch->s);   // the device thread refills under this lock
    bool bind = false, unbind = false;
    switch (c.op) {
    case Cmd::Play: bind = ch->play(); break;
    case Cmd::Pause: unbind = ch->pause(); break;
    case Cmd::Stop: ch->stop(); break;
    case Cmd::Volume: ch->volume = c.value > 0 ? std::min(c.value, 1.0f) : 0.0f; ch->gain(); break;   // Math.Clamp; NaN -> 0
    default: break;
    }
    SDL_UnlockAudioStream(ch->s);
    if (bind) SDL_BindAudioStream(gDev, ch->s);
    if (unbind) SDL_UnbindAudioStream(ch->s);
}

void apuLoop() {
    static XSoundParams sounds[kQueuedSounds];
    SDL_AudioStream* bind[kQueuedSounds];
    std::deque<Cmd> cmds;
    bool lostLogged = false;
    std::unique_lock lk(gLock);
    while (gRunning.load()) {
        gWake.wait_for(lk, std::chrono::milliseconds(20), [] { return gSoundCount > 0 || !gQueue.empty() || !gRunning.load(); });
        // Sounds PLAYed together (one guest frame) start together: wait until none came for 0.3 ms, 2 ms at most.
        for (auto t0 = Clock::now(); gSoundCount > 0 && gSoundCount < kQueuedSounds;) {
            auto now = Clock::now();
            if (now - Clock::time_point(Clock::duration(gLastPlay.load())) >= std::chrono::microseconds(300) ||
                now - t0 >= std::chrono::milliseconds(2)) break;
            lk.unlock();
            std::this_thread::yield();
            lk.lock();
        }
        int n = gSoundCount, lost = gSoundsLost;
        for (int i = 0; i < n; i++) sounds[i] = gSounds[(gSoundHead + i) % kQueuedSounds];
        gSoundHead = (gSoundHead + n) % kQueuedSounds;
        gSoundCount = gSoundsLost = 0;
        cmds.swap(gQueue);
        lk.unlock();

        for (const Cmd& c : cmds) run(c);
        cmds.clear();
        if (lost && !lostLogged) LOGW("Audio: %d PLAYs came faster than the APU took them (queue of %d); dropped", lost, kQueuedSounds);
        lostLogged = lost > 0;
        reapVoices();   // first: ended voices must not count against kMaxVoices
        int b = 0;
        for (int i = 0; i < n; i++)
            if (Voice* v = startSound(sounds[i])) bind[b++] = v->s;
        if (b && !SDL_BindAudioStreams(gDev, bind, b)) LOGW("Audio: cannot start %d sounds (%s); dropped", b, SDL_GetError());
        lk.lock();
    }
}
#endif

} // namespace

void audioInit() {
#if C93_AUDIO_OUT
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) { LOGW("Audio: no output device (%s); running silent", SDL_GetError()); return; }
    SDL_AudioSpec want{SDL_AUDIO_F32, 2, 48000};
    gDev = SDL_OpenAudioDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &want);
    if (!gDev) { LOGW("Audio: no output device (%s); running silent", SDL_GetError()); return; }
    SDL_AudioSpec have{};
    int frames = 0;
    SDL_GetAudioDeviceFormat(gDev, &have, &frames);
    const char* name = SDL_GetAudioDeviceName(gDev);
    LOGI("Audio: device '%s' opened, %d Hz, %d ch, %d-frame buffer", name ? name : "default", have.freq, have.channels, frames);
    gRunning = true;
    gThread = std::thread(apuLoop);
#endif
}

void audioShutdown() {
#if C93_AUDIO_OUT
    if (!gRunning.exchange(false)) return;
    gWake.notify_one();
    gThread.join();
    for (auto& set : gCh) for (auto& c : set) c.reset();
    gVoices.clear();
    SDL_CloseAudioDevice(gDev);
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
#endif
}

void audioPlay(const XSoundParams& p) {
    if (!gRunning.load(std::memory_order_relaxed)) return;
    {
        std::lock_guard g(gLock);
        if (gSoundCount == kQueuedSounds) gSoundsLost++;
        else gSounds[(gSoundHead + gSoundCount++) % kQueuedSounds] = p;
        gLastPlay.store(Clock::now().time_since_epoch().count(), std::memory_order_relaxed);
    }
    gWake.notify_one();
}

// PlayInitializationSounds: sound1 only (sound2 is commented out in the reference).
void audioPlayInitializationSounds() {
    XSoundParams p;
    p.waveType = 3;   // SQUARE
    p.frequency = 700.0f;
    p.envelopeAttack = 0.0f;
    p.envelopeSustain = 0.05f;
    p.envelopeDecay = 0.05f;
    p.soundVolume = 0.1f;
    p.repeatSpeed = 0.5f;
    p.phaserOffset = 0.5f;
    p.phaserSweep = 0.9f;
    audioPlay(p);
}

void audioRegister(Stream s, const std::string& path, uint8_t ch) { push({Cmd::Register, s, ch, 0, path}); }
void audioPlayStream(Stream s, uint8_t ch) { push({Cmd::Play, s, ch}); }
void audioPauseStream(Stream s, uint8_t ch) { push({Cmd::Pause, s, ch}); }
void audioStopStream(Stream s, uint8_t ch) { push({Cmd::Stop, s, ch}); }
void audioSetStreamVolume(Stream s, uint8_t ch, float v) { push({Cmd::Volume, s, ch, v}); }
void audioSetStreamLoop(Stream s, uint8_t ch, bool loop) { push({Cmd::Loop, s, ch, loop ? 1.0f : 0.0f}); }

} // namespace c93
