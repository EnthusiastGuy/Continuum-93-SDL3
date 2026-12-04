// c93host: the R36S clone's Continuum-only boot (D-48). A minimal libretro frontend that runs our core with the
// vendor's own hardware layer: driver.so (decrypted to /tmp/cubegm at boot by the vendor's S99app) draws frames
// through the GE and plays PCM through the AVP, called exactly as rkgame calls it (R36S-Handheld-OS decompilation).
// The pad comes from cubevol's GPIO scan in the /tmp/joy_key shared memory. Started by start.sh from the card's
// inittab; exits when the guest shuts down, and init starts it again.
#include <dlfcn.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#include <time.h>
#include "libretro.h"

#define DRIVER "/tmp/cubegm/driver.so"
#define CORE "/mnt/sdcard/Continuum93/libemu_continuum.so"
#define LAUNCHER "/mnt/sdcard/Continuum93/start.c93"
#define CARD "/mnt/sdcard"

static void say(const char* fmt, ...) {
    va_list a;
    va_start(a, fmt);
    vfprintf(stderr, fmt, a);
    va_end(a);
    fputc('\n', stderr);
    fflush(stderr);
}

// driver.so, as rkgame binds it: video_driver_setting({colormode, 1, 1, 640, 480}); colormode 1 RGB565, 3 XRGB8888.
static int (*videoSetting)(int*);
static int (*videoInit)(void);
static void (*videoFrame)(const void*, int, int, int);
static void (*soundInit)(int, int, int);
static int (*soundFrame)(const void*, int);
static int colormode = 3;

// cubevol's pad mask -> RetroPad. The 12 serial bits follow the SNES shift-register order (B Y Select Start Up Down
// Left Right A X L R), the two direct pins are taken as L2/R2 (DT key-tl1/key-tr1), FN is unmapped.
// shortcut: this order is inferred, not observed; every mask change is logged so one button walk confirms it.
static const struct { uint32_t mask; unsigned id; } kPad[] = {
    {0x0400, RETRO_DEVICE_ID_JOYPAD_B},     {0x1000, RETRO_DEVICE_ID_JOYPAD_Y},
    {0x8000, RETRO_DEVICE_ID_JOYPAD_SELECT}, {0x0800, RETRO_DEVICE_ID_JOYPAD_START},
    {0x4000, RETRO_DEVICE_ID_JOYPAD_UP},    {0x2000, RETRO_DEVICE_ID_JOYPAD_DOWN},
    {0x0001, RETRO_DEVICE_ID_JOYPAD_LEFT},  {0x0008, RETRO_DEVICE_ID_JOYPAD_RIGHT},
    {0x0010, RETRO_DEVICE_ID_JOYPAD_A},     {0x0040, RETRO_DEVICE_ID_JOYPAD_X},
    {0x0080, RETRO_DEVICE_ID_JOYPAD_L},     {0x0020, RETRO_DEVICE_ID_JOYPAD_R},
    {0x0200, RETRO_DEVICE_ID_JOYPAD_L2},    {0x0100, RETRO_DEVICE_ID_JOYPAD_R2},
};
static volatile uint32_t* joy;   // word 0: built-in pad (plus USB pad 1), word 1: USB pad 2
static uint32_t pad, lastPad;

static void attachPad(void) {
    int id = shmget(ftok("/tmp/joy_key", 0x61), 8, 0);   // created by cubevol; it may start after us
    void* p = id < 0 ? (void*)-1 : shmat(id, NULL, SHM_RDONLY);
    if (p != (void*)-1) { joy = (volatile uint32_t*)p; say("Input: attached to cubevol's pad state"); }
}

static void inputPoll(void) {
    static int tries;
    if (!joy && tries++ % 60 == 0) attachPad();   // once a second until cubevol is up
    pad = joy ? joy[0] : 0;
    if (pad != lastPad) { say("Input: pad mask 0x%05X", (unsigned)pad); lastPad = pad; }
}

static int16_t inputState(unsigned port, unsigned device, unsigned index, unsigned id) {
    (void)index;
    if (port != 0 || device != RETRO_DEVICE_JOYPAD) return 0;
    for (size_t i = 0; i < sizeof kPad / sizeof kPad[0]; ++i)
        if (kPad[i].id == id && (pad & kPad[i].mask)) return 1;
    return 0;
}

static void video(const void* data, unsigned w, unsigned h, size_t pitch) {
    if (data) videoFrame(data, (int)w, (int)h, (int)pitch);
}

static size_t audioBatch(const int16_t* data, size_t frames) {
    soundFrame(data, (int)frames);   // drops the batch when the AVP holds over 90% (as under rkgame)
    return frames;
}
static void audioSample(int16_t l, int16_t r) { (void)l; (void)r; }

static int shutdownAsked;
static bool environment(unsigned cmd, void* data) {
    static const char* card = CARD;
    switch (cmd) {
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: {
        enum retro_pixel_format f = *(const enum retro_pixel_format*)data;
        if (f == RETRO_PIXEL_FORMAT_XRGB8888) colormode = 3;
        else if (f == RETRO_PIXEL_FORMAT_RGB565) colormode = 1;
        else return false;
        return true;
    }
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY: *(const char**)data = card; return true;
    case RETRO_ENVIRONMENT_SHUTDOWN: shutdownAsked = 1; return true;
    default: return false;
    }
}

static void* sym(void* lib, const char* name) {
    void* p = dlsym(lib, name);
    if (!p) { say("Host: %s missing from its library; stopped", name); exit(1); }
    return p;
}

int main(void) {
    void* drv = dlopen(DRIVER, RTLD_NOW);
    if (!drv) { say("Host: cannot load %s (%s); stopped", DRIVER, dlerror()); return 1; }
    void* core = dlopen(CORE, RTLD_NOW);
    if (!core) { say("Host: cannot load %s (%s); stopped", CORE, dlerror()); return 1; }
    *(void**)&videoSetting = sym(drv, "video_driver_setting");
    *(void**)&videoInit = sym(drv, "video_drivers_init");
    *(void**)&videoFrame = sym(drv, "video_driver_disp_frame");
    *(void**)&soundInit = sym(drv, "sound_driver_init");
    *(void**)&soundFrame = sym(drv, "sound_driver_playframe");

    void (*setEnv)(retro_environment_t), (*setVideo)(retro_video_refresh_t), (*setSample)(retro_audio_sample_t);
    void (*setBatch)(retro_audio_sample_batch_t), (*setPoll)(retro_input_poll_t), (*setState)(retro_input_state_t);
    void (*init)(void), (*run)(void), (*avInfo)(struct retro_system_av_info*);
    bool (*load)(const struct retro_game_info*);
    *(void**)&setEnv = sym(core, "retro_set_environment");
    *(void**)&setVideo = sym(core, "retro_set_video_refresh");
    *(void**)&setSample = sym(core, "retro_set_audio_sample");
    *(void**)&setBatch = sym(core, "retro_set_audio_sample_batch");
    *(void**)&setPoll = sym(core, "retro_set_input_poll");
    *(void**)&setState = sym(core, "retro_set_input_state");
    *(void**)&init = sym(core, "retro_init");
    *(void**)&run = sym(core, "retro_run");
    *(void**)&avInfo = sym(core, "retro_get_system_av_info");
    *(void**)&load = sym(core, "retro_load_game");

    setEnv(environment);
    setVideo(video);
    setSample(audioSample);
    setBatch(audioBatch);
    setPoll(inputPoll);
    setState(inputState);
    init();
    struct retro_game_info game = {LAUNCHER, NULL, 0, NULL};
    if (!load(&game)) { say("Host: the core refused %s; stopped", LAUNCHER); return 1; }
    struct retro_system_av_info av;
    avInfo(&av);

    int cfg[5] = {colormode, 1, 1, 640, 480};   // set after load: the core picks its pixel format there
    videoSetting(cfg);
    videoInit();
    soundInit(1, (int)av.timing.sample_rate, 2);
    say("Host: running %s, colormode %d, sound %d Hz", LAUNCHER, colormode, (int)av.timing.sample_rate);

    // 60 Hz on an absolute clock: the GE draw does not wait for vblank and the AVP takes PCM as fast as it comes.
    struct timespec next;
    clock_gettime(CLOCK_MONOTONIC, &next);
    const long step = (long)(1e9 / av.timing.fps);
    while (!shutdownAsked) {
        run();
        next.tv_nsec += step;
        if (next.tv_nsec >= 1000000000L) { next.tv_nsec -= 1000000000L; next.tv_sec++; }
        struct timespec now;
        clock_gettime(CLOCK_MONOTONIC, &now);
        if (now.tv_sec > next.tv_sec + 1) next = now;   // far behind (a long compile): don't race to catch up
        clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next, NULL);
    }
    say("Host: the guest shut down; exiting (init starts it again)");
    ((void (*)(void))sym(core, "retro_unload_game"))();   // stops the CPU thread before exit frees the machine
    ((void (*)(void))sym(core, "retro_deinit"))();
    return 0;
}
