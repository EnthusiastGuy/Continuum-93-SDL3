// Audio: XSound synthesis (audio_xsound.cpp) and the APU that plays it (audio.cpp).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace c93 {

struct Machine;

// A PLAY sound definition (fields of XSoundParams.cs, same defaults; docs/SOUND.md). waveType holds an
// XSoundParams.WaveTypes value. Trivially copyable: PLAY queues it without allocating.
struct XSoundParams {
    uint8_t waveType = 0;                                  // SINE
    uint8_t complexCount = 0;                              // COMPLEX: (type, weight %) in definition order
    uint8_t complexType[26]{}, complexWeight[26]{};        // 26 = every valid type once (duplicates are refused)
    float envelopeAttack = 0, envelopeSustain = 0, envelopePunch = 0, envelopeDecay = 0;
    float freqLimit = 0, freqRamp = 0, freqDramp = 0;
    float sampleRate = 44100;
    int bitDepth = 16;
    float frequency = 440, soundVolume = 0.5f;
    float dutyCycle = 0, dutyCycleRamp = 0;
    float lpfFreq = 1, lpfRamp = 0, lpfResonance = 0, hpfFreq = 0, hpfRamp = 0;
    float vibratoDepth = 0, vibratoSpeed = 0;
    float arpeggioMod = 0, arpeggioSpeed = 0;
    float repeatSpeed = 0;
    float flangerOffset = 0, flangerRamp = 0;
    float phaserOffset = 0, phaserSweep = 0;
};

// The sound definition PLAY points at (XSoundParamsProcessing.ReadSoundParams). Returns "" or why it
// is refused (invalid wave type, a COMPLEX type listed twice: the reference threw, D-16).
std::string readSoundParams(const Machine& m, uint32_t addr, XSoundParams& out);

// The synth (jsfxr's algorithm, D-43): one sound being rendered, a piece at a time.
struct XSound;
XSound* xsoundNew(const XSoundParams& p, int32_t noiseSeed);
void xsoundDelete(XSound* x);
int xsoundRender(XSound* x, int16_t* out, int n);   // mono int16 at (int)sampleRate; fewer than n: it ended
constexpr double kXSoundMaxSeconds = 60;           // a longer (or endless) sound is cut there
// The whole sound at once (tests).
void xsoundGenerate(const XSoundParams& p, int32_t noiseSeed, std::vector<int16_t>& pcm);

// --- APU (APUThreadWrapper.cs). Callable from any thread; never blocks the caller. ----------------
// Until audioInit runs (the conformance runner never calls it) every command is accepted and dropped.
void audioInit();                       // app: SDL audio device + APU thread; no device -> silent
void audioShutdown();
void audioPlay(const XSoundParams& p);  // PLAY: queued, no allocation; never blocks on synthesis
void audioPlayInitializationSounds();   // the boot sound (Computer(initWithAudio: true))
// WAV / Ogg Opus streams on channels 0..255, one set per format, as the reference.
enum class Stream : uint8_t { Wav, Ogg };
void audioRegister(Stream s, const std::string& path, uint8_t ch);
void audioPlayStream(Stream s, uint8_t ch);
void audioPauseStream(Stream s, uint8_t ch);
void audioStopStream(Stream s, uint8_t ch);
void audioSetStreamVolume(Stream s, uint8_t ch, float v);
void audioSetStreamLoop(Stream s, uint8_t ch, bool loop);

} // namespace c93
