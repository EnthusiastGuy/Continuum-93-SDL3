// Continuum 93 as a libretro core (D-47): the R36S clone's menu loads it, and so can RetroArch anywhere.
//
// Content is a launcher, a small .c93 text file whose first line is what to run: a guest path
// ("programs/lantern/lantern.lua") or "halcyon". The boot selector is built as on the desktop and finds that
// request in its mailbox (bootproto.h), so it skips its menu; when the program ends the machine shuts down and
// the frontend's menu comes back. As main.cpp: the machine runs free on its own thread, and every retro_run
// shows what is in the back buffers (torn frames possible and accepted). No SDL; sound is silent for now.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <new>
#include <string>
#include <thread>

#include "input.h"
#include "ints.h"
#include "log.h"
#include "machine.h"
#include "third_party/libretro.h"

#if defined(__GLIBC__)
#include <malloc.h>
#endif

using namespace c93;
namespace fs = std::filesystem;

namespace {

constexpr int kRate = 48000;
constexpr uint32_t kMailbox = 0x07FD00, kDirectMagic = 0x43393344;   // bootproto.h: BOOT_MAILBOX, "C93D"
constexpr uint32_t kMailboxPath = kMailbox + 24;                       // after six 32-bit fields
constexpr unsigned kMailboxPathSize = 200;

retro_environment_t env;
retro_video_refresh_t video;
retro_audio_sample_batch_t audioBatch;
retro_input_poll_t inputPoll;
retro_input_state_t inputState;

// ~26 MB, in fresh calloc pages: the kernel backs only the pages the guest writes (the handheld has 43 MB, about
// 15 free). Tracked as in main.cpp (D-26).
struct FreeMachine { void operator()(TrackedMachine* m) const { m->~TrackedMachine(); std::free(m); } };
std::unique_ptr<TrackedMachine, FreeMachine> gM;
std::thread gCpu;
bool gXrgb = true, gShutdownSent = false;
uint32_t gFrame[kVSize];
uint16_t gFrame16[kVSize];

// Data/ next to a Continuum93 folder somewhere above the launcher (the SD card: /mnt/sdcard/Continuum93/Data),
// else in the frontend's system folder (RetroArch: system/Continuum93/Data).
// Resident RAM in KB from /proc/self/statm (Linux; 0 elsewhere). shortcut: assumes 4 KB pages, true on the handheld.
unsigned residentKb() {
    unsigned long size = 0, resident = 0;
    std::ifstream f("/proc/self/statm");
    return f >> size >> resident ? unsigned(resident * 4) : 0;
}

fs::path findData(const fs::path& content) {
    std::error_code ec;
    for (fs::path p = content.parent_path(); !p.empty(); p = p.parent_path()) {
        if (fs::exists(p / "Continuum93" / "Data" / "os", ec)) return p / "Continuum93" / "Data";
        if (p == p.parent_path()) break;
    }
    const char* sys = nullptr;
    if (env(RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY, &sys) && sys && fs::exists(fs::path(sys) / "Continuum93" / "Data" / "os", ec))
        return fs::path(sys) / "Continuum93" / "Data";
    return {};
}

// RetroPad -> the kPad bits, laid out as an Xbox pad (RetroPad B is the bottom button, Xbox A).
uint16_t padButtons() {
    static const unsigned kIds[15] = {
        RETRO_DEVICE_ID_JOYPAD_UP, RETRO_DEVICE_ID_JOYPAD_DOWN, RETRO_DEVICE_ID_JOYPAD_LEFT, RETRO_DEVICE_ID_JOYPAD_RIGHT,
        RETRO_DEVICE_ID_JOYPAD_B, RETRO_DEVICE_ID_JOYPAD_A, RETRO_DEVICE_ID_JOYPAD_Y, RETRO_DEVICE_ID_JOYPAD_X,
        RETRO_DEVICE_ID_JOYPAD_L, RETRO_DEVICE_ID_JOYPAD_R, RETRO_DEVICE_ID_JOYPAD_START,
        RETRO_DEVICE_ID_JOYPAD_SELECT, 255, RETRO_DEVICE_ID_JOYPAD_L3, RETRO_DEVICE_ID_JOYPAD_R3};   // 255: no Guide
    uint16_t b = 0;
    for (int k = 0; k < 15; ++k)
        if (kIds[k] != 255 && inputState(0, RETRO_DEVICE_JOYPAD, 0, kIds[k])) b |= uint16_t(1u << k);
    return b;
}

void pollInput() {
    inputPoll();
    int16_t ax[6] = {   // libretro's axes are SDL's range and direction, so padFromSdl applies the same dead zones
        inputState(0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_X),
        inputState(0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_Y),
        inputState(0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_X),
        inputState(0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_RIGHT, RETRO_DEVICE_ID_ANALOG_Y),
        int16_t(inputState(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L2) ? 32767 : 0),   // digital triggers
        int16_t(inputState(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R2) ? 32767 : 0)};
    PadState p = padFromSdl(ax, padButtons());
    static bool capsSent = false;
    std::lock_guard l(gInput.mu);
    gInput.pads[0] = p;
    if (!capsSent) {   // a RetroPad has every control but Guide; no rumble through this core
        capsSent = true;
        gInput.caps[0] = padCapsFromMapping("dpup:,dpdown:,dpleft:,dpright:,a:,b:,x:,y:,leftx:,lefty:,rightx:,righty:,"
            "start:,back:,leftshoulder:,rightshoulder:,lefttrigger:,righttrigger:,leftstick:,rightstick:", false, "RetroPad");
    }
}

} // namespace

RETRO_API unsigned retro_api_version() { return RETRO_API_VERSION; }
RETRO_API void retro_set_environment(retro_environment_t cb) { env = cb; }
RETRO_API void retro_set_video_refresh(retro_video_refresh_t cb) { video = cb; }
RETRO_API void retro_set_audio_sample(retro_audio_sample_t) {}
RETRO_API void retro_set_audio_sample_batch(retro_audio_sample_batch_t cb) { audioBatch = cb; }
RETRO_API void retro_set_input_poll(retro_input_poll_t cb) { inputPoll = cb; }
RETRO_API void retro_set_input_state(retro_input_state_t cb) { inputState = cb; }
RETRO_API void retro_set_controller_port_device(unsigned, unsigned) {}
RETRO_API void retro_init() {
#if defined(__GLIBC__)
    // One arena: the guest's compiler runs on the CPU thread, and a per-thread arena would keep its pages after
    // the compile; the main arena hands freed memory back (the handheld has ~15 MB free).
    mallopt(M_ARENA_MAX, 1);
#endif
}
RETRO_API void retro_deinit() { log::close(); }

RETRO_API void retro_get_system_info(retro_system_info* i) {
    *i = {};
    i->library_name = "Continuum 93";
    i->library_version = C93_VERSION;
    i->valid_extensions = "c93";
    i->need_fullpath = true;
    i->block_extract = true;
}

RETRO_API void retro_get_system_av_info(retro_system_av_info* i) {
    *i = {};
    i->geometry.base_width = i->geometry.max_width = kW;
    i->geometry.base_height = i->geometry.max_height = kH;
    i->geometry.aspect_ratio = float(kW) / float(kH);
    i->timing.fps = 60.0;
    i->timing.sample_rate = kRate;
}

RETRO_API bool retro_load_game(const retro_game_info* g) {
    if (!g || !g->path) return false;
    fs::path content = g->path, data = findData(content);
    log::open(data.empty() ? nullptr : data.parent_path().string().c_str());
    LOGI("Continuum: version %s (libretro core), launcher %s", C93_VERSION, g->path);
    if (data.empty()) { LOGE("Continuum: no Continuum93/Data above %s or in the system folder; not started", g->path); return false; }

    std::string what;
    if (std::ifstream f(content); !std::getline(f, what)) { LOGE("Continuum: cannot read %s; not started", g->path); return false; }
    while (!what.empty() && (what.back() == '\r' || what.back() == ' ')) what.pop_back();
    if (what.empty() || what.size() >= kMailboxPathSize) { LOGE("Continuum: %s names no program; not started", g->path); return false; }

    retro_pixel_format fmt = RETRO_PIXEL_FORMAT_XRGB8888;
    gXrgb = env(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &fmt);
    if (!gXrgb && (fmt = RETRO_PIXEL_FORMAT_RGB565, !env(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &fmt))) {
        LOGE("Video: the frontend takes neither XRGB8888 nor RGB565; not started");
        return false;
    }
    LOGI("Video: %s frames", gXrgb ? "XRGB8888" : "RGB565");

    gFsRoot = (data / "filesystem").string();
    void* mem = std::calloc(1, sizeof(TrackedMachine));
    if (!mem) { LOGE("Machine: no memory for the machine (%u MB); not started", unsigned(sizeof(TrackedMachine) >> 20)); return false; }
    gM.reset(new (mem) TrackedMachine);   // default-init: ram/rs/cs/back keep calloc's untouched zeros
    gM->reset(true);
    fs::path boot = data / "os" / "boot" / "boot.c";
    Loaded l = compileCInto(*gM, boot.string(), true, "");
    if (!l.loaded) { LOGE("Machine: the boot selector %s did not build; not started", boot.string().c_str()); return false; }
    gM->wr<32>(kMailbox, kDirectMagic);   // the direct start (bootproto.h)
    for (unsigned i = 0; i < kMailboxPathSize; ++i) gM->ram[kMailboxPath + i] = uint8_t(i < what.size() ? what[i] : 0);

    {   // no host mouse here: it rests mid-screen, so the guest's pointer starts there and the pad moves it
        std::lock_guard l(gInput.mu);
        gInput.mouseX = kW / 2;
        gInput.mouseY = kH / 2;
    }
    pollInput();   // the guest's first read sees the real pad
    gShutdownSent = false;
    gM->ip = l.firstBlock;
    gM->running = true;
    gCpu = std::thread([m = gM.get()] { m->run(); LOGI("Machine: halted at 0x%06X", m->ip & kRamMask); });
    LOGI("Machine: booted %s at 0x%06X, running %s; resident %u KB", boot.string().c_str(), l.firstBlock, what.c_str(), residentKb());
    return true;
}

RETRO_API void retro_unload_game() {
    if (!gM) return;
    gM->running.store(false);
    gM->debugWake();
    if (gCpu.joinable()) gCpu.join();
    gM.reset();
    LOGI("Continuum: unloaded");
}

RETRO_API void retro_run() {
    pollInput();
    if (gM->shutdownRequest.load() && !gShutdownSent) {   // the program ended: back to the frontend's menu
        gShutdownSent = true;
        LOGI("Machine: shut down by the guest; asking the frontend to close the core");
        env(RETRO_ENVIRONMENT_SHUTDOWN, nullptr);
    }
    gM->fullscreenRequest.store(false);   // the frontend owns the screen and the pointer
    gM->hostCursorRequest.store(-1);

    int order[8], count = gM->frameLayers(order);
    gM->backDirty.store(0, std::memory_order_relaxed);
    if (count) gM->composite(order, count, gFrame, kW * 4);
    else std::memset(gFrame, 0, sizeof gFrame);
    if (gXrgb) video(gFrame, kW, kH, kW * 4);
    else {
        for (uint32_t i = 0; i < kVSize; ++i) {
            uint32_t c = gFrame[i];
            gFrame16[i] = uint16_t((c >> 8 & 0xF800) | (c >> 5 & 0x07E0) | (c >> 3 & 0x001F));
        }
        video(gFrame16, kW, kH, kW * 2);
    }

    static int16_t silence[kRate / 60 * 2];   // shortcut: no sound yet, step 2b mixes the APU's voices here
    audioBatch(silence, kRate / 60);

    // Every 30 s, as main.cpp: frames shown and the slowest one.
    static auto since = std::chrono::steady_clock::now(), last = since;
    static double worst = 0;
    static int frames = 0;
    auto now = std::chrono::steady_clock::now();
    worst = std::max(worst, std::chrono::duration<double, std::milli>(now - last).count());
    last = now;
    if (double s = std::chrono::duration<double>(now - since).count(); ++frames, s >= 30) {
        LOGI("Video: %.1f fps over %.0f s, slowest frame %.1f ms; resident %u KB", frames / s, s, worst, residentKb());
        since = now, worst = 0, frames = 0;
    }
}

RETRO_API void retro_reset() {}
RETRO_API size_t retro_serialize_size() { return 0; }   // shortcut: no save states; a 30 MB machine plus its threads
RETRO_API bool retro_serialize(void*, size_t) { return false; }
RETRO_API bool retro_unserialize(const void*, size_t) { return false; }
RETRO_API void retro_cheat_reset() {}
RETRO_API void retro_cheat_set(unsigned, bool, const char*) {}
RETRO_API bool retro_load_game_special(unsigned, const retro_game_info*, size_t) { return false; }
RETRO_API unsigned retro_get_region() { return RETRO_REGION_NTSC; }
RETRO_API void* retro_get_memory_data(unsigned) { return nullptr; }
RETRO_API size_t retro_get_memory_size(unsigned) { return 0; }
