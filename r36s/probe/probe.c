// C93 Probe: a throwaway libretro core that answers what the R36S clone's frontend does with a new core
// (D-47). It logs to c93probe.log next to its own .so (cubegm/cores), from the moment it is loaded, synced line
// by line so a hard reset keeps it: every call the frontend makes, the folders it reports,
// the pixel formats it accepts, /proc/cpuinfo, a CPU and memory benchmark, the real frame rate and every
// button change. Screen: 480x270 colour bars, a 1-pixel white border (shows cropping), a moving bar (shows
// tearing and pacing), one box per RetroPad button, lit while held. Any held button beeps.
#define _GNU_SOURCE   // readlink, getuid, environ under -std=c99
#include "../../src/third_party/libretro.h"
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <dirent.h>
#include <dlfcn.h>
#include <unistd.h>
#include <sys/utsname.h>

enum { W = 480, H = 270, RATE = 44100 };

static retro_environment_t env;
static retro_video_refresh_t video;
static retro_audio_sample_batch_t audioBatch;
static retro_input_poll_t inputPoll;
static retro_input_state_t inputState;

static FILE* logf_;
static int xrgb;                    // 1: XRGB8888 accepted, 0: RGB565
static uint32_t fb32[W * H];
static uint16_t fb16[W * H];
static unsigned frame, lastMask;
static double phase, lastRun, sumGap, maxGap;

static double now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec * 1e-9;
}

static void say(const char* fmt, ...) {
    if (!logf_) return;
    va_list a;
    va_start(a, fmt);
    vfprintf(logf_, fmt, a);
    va_end(a);
    fputc('\n', logf_);
    fflush(logf_);
    fsync(fileno(logf_));   // a hard reset (the only way out of a hang) drops anything not on the card yet
}

static char soDir[1024];   // our folder, cubegm/cores

static void logNextTo(const char* path) {   // c93probe.log in the folder of path
    char p[1024];
    snprintf(p, sizeof p, "%s", path);
    char* s = strrchr(p, '/');
    if (!s) return;
    snprintf(s + 1, sizeof p - (s + 1 - p), "c93probe.log");
    logf_ = fopen(p, "a");
}

// Runs at dlopen, before any libretro call: our own .so path from /proc/self/maps (on the card for sure).
__attribute__((constructor)) static void onLoad(void) {
    FILE* f = fopen("/proc/self/maps", "r");
    char line[512];
    while (!logf_ && f && fgets(line, sizeof line, f)) {
        char* p = strchr(line, '/');
        if (!p || !strstr(p, "c93probe")) continue;
        p[strcspn(p, "\n")] = 0;
        snprintf(soDir, sizeof soDir, "%s", p);
        char* s = strrchr(soDir, '/');
        if (s) *s = 0;
        logNextTo(p);
    }
    if (f) fclose(f);
    if (!logf_) logf_ = fopen("/mnt/sdcard/c93probe.log", "a");
    double up = 0;
    FILE* u = fopen("/proc/uptime", "r");
    if (u) { if (fscanf(u, "%lf", &up) != 1) up = 0; fclose(u); }
    say("=== loaded (dlopen), uptime %.1f s", up);
}

static void openLog(const char* contentPath) {
    if (!logf_ && contentPath) logNextTo(contentPath);
}

static void dumpFile(const char* path, int maxLines) {
    FILE* f = fopen(path, "r");
    if (!f) { say("%s: not readable", path); return; }
    char line[256];
    for (int i = 0; i < maxLines && fgets(line, sizeof line, f); ++i) {
        line[strcspn(line, "\n")] = 0;
        say("  %s: %s", path, line);
    }
    fclose(f);
}

static void dumpDir(const char* path) {
    DIR* d = opendir(path);
    if (!d) { say("%s/: not listable", path); return; }
    char line[200];
    size_t n = 0;
    for (struct dirent* e; (e = readdir(d));) {
        if (e->d_name[0] == '.') continue;
        if (n + strlen(e->d_name) + 2 > sizeof line) { say("  %s/: %s", path, line); n = 0; }
        n += snprintf(line + n, sizeof line - n, "%s ", e->d_name);
    }
    if (n) say("  %s/: %s", path, line);
    closedir(d);
}

static void dumpLink(const char* path) {
    char to[512];
    ssize_t n = readlink(path, to, sizeof to - 1);
    say("  %s -> %s", path, n > 0 ? (to[n] = 0, to) : "(not a link)");
}

static void dumpCmdline(const char* path, const char* label) {   // NUL-separated arguments
    char b[512];
    FILE* f = fopen(path, "r");
    if (!f) return;
    size_t n = fread(b, 1, sizeof b - 1, f);
    fclose(f);
    for (size_t i = 0; i < n; ++i) if (!b[i]) b[i] = ' ';
    b[n] = 0;
    if (n) say("  %s: %s", label, b);
}

// What runs at boot and from where, for a Continuum-only boot that skips the vendor menu (D-48): the libraries
// this process loaded (a hook that is not integrity-checked?), the processes, the generated start script, mounts,
// device nodes, and which folders accept writes.
static void survey(void) {
    extern char** environ;
    say("Survey: libraries loaded by the frontend");
    FILE* f = fopen("/proc/self/maps", "r");
    char line[512], last[512] = "";
    while (f && fgets(line, sizeof line, f)) {
        char* p = strchr(line, '/');
        if (!p) continue;
        p[strcspn(p, "\n")] = 0;
        if (strcmp(p, last)) { say("  %s", p); snprintf(last, sizeof last, "%s", p); }
    }
    if (f) fclose(f);
    dumpLink("/proc/self/exe");
    dumpLink("/proc/self/cwd");
    dumpLink("/tmp/cubegm");
    dumpCmdline("/proc/self/cmdline", "self");
    say("Survey: processes (uid %d)", (int)getuid());
    DIR* d = opendir("/proc");
    for (struct dirent* e; d && (e = readdir(d));) {
        if (e->d_name[0] < '0' || e->d_name[0] > '9') continue;
        char p[64];
        snprintf(p, sizeof p, "/proc/%s/cmdline", e->d_name);
        dumpCmdline(p, e->d_name);
    }
    if (d) closedir(d);
    say("Survey: environment");
    for (char** e = environ; e && *e; ++e) say("  %s", *e);
    say("Survey: files");
    dumpFile("/proc/cmdline", 4);
    dumpFile("/proc/mounts", 40);
    dumpFile("/tmp/cubegm/icube_start.sh", 120);
    dumpFile("/etc/inittab", 40);
    dumpDir("/tmp");
    dumpDir("/tmp/cubegm");
    dumpDir("/etc/init.d");
    dumpDir("/dev");
    dumpDir("/dev/input");
    dumpDir("/mnt/sdcard");
    say("Survey: writable folders");
    static const char* dirs[] = {"/tmp", "/", "/etc", "/etc/init.d", "/usr/bin", "/mnt/sdcard", "/mnt/sdcard/cubegm"};
    for (unsigned i = 0; i < sizeof dirs / sizeof *dirs; ++i) {
        char p[256];
        snprintf(p, sizeof p, "%s/.c93w", dirs[i]);
        FILE* w = fopen(p, "w");
        say("  %s %s", dirs[i], w ? "writable" : "read-only");
        if (w) { fclose(w); remove(p); }
    }
}

// A switch-dispatched toy interpreter: the shape of an emulator's hot loop, so Mops/s here predicts
// roughly how fast Continuum's CPU core can run on this chip.
static uint32_t benchDispatch(unsigned ops) {
    uint8_t prog[256];
    uint32_t x = 12345, r[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    for (int i = 0; i < 256; ++i) { x = x * 1103515245u + 12345u; prog[i] = (uint8_t)(x >> 16); }
    uint8_t mem[4096] = {0};
    unsigned ip = 0;
    for (unsigned n = 0; n < ops; ++n) {
        uint8_t op = prog[ip++ & 255];
        uint32_t* d = &r[op & 7];
        switch (op >> 4) {
            case 0: *d += r[(op >> 1) & 7]; break;
            case 1: *d -= 3; break;
            case 2: *d ^= r[(op + 1) & 7]; break;
            case 3: *d <<= 1; break;
            case 4: *d >>= 1; break;
            case 5: mem[*d & 4095] = (uint8_t)*d; break;
            case 6: *d += mem[(*d >> 3) & 4095]; break;
            case 7: *d = (*d << 8) | mem[*d & 4095]; break;
            case 8: if (*d & 1) ip += 3; break;
            case 9: *d *= 3; break;
            case 10: *d |= 0x100; break;
            case 11: *d &= 0xFFFFFF; break;
            case 12: mem[(*d + 1) & 4095] = mem[*d & 4095]; break;
            case 13: *d = ~*d; break;
            case 14: *d += op; break;
            default: *d = r[0] + r[7]; break;
        }
    }
    return r[0] ^ r[3] ^ r[7] ^ mem[100];
}

static void benchmarks(void) {
    double t = now();
    uint32_t sink = benchDispatch(20000000);
    double s = now() - t;
    say("Bench: dispatch 20M ops in %.3f s = %.1f Mops/s (sink %u)", s, 20 / s, sink);

    t = now();
    for (int i = 0; i < 200; ++i) { memmove(fb32, fb32 + (i & 1), sizeof fb32 - 4); fb32[i] = sink; }
    s = now() - t;
    say("Bench: memmove 200 x %u KB in %.3f s = %.0f MB/s", (unsigned)(sizeof fb32 / 1024), s,
        200.0 * sizeof fb32 / s / 1e6);

    t = now();
    for (int i = 0; i < 100; ++i)
        for (int p = 0; p < W * H; ++p) {
            uint32_t c = fb32[p] + i;
            fb16[p] = (uint16_t)(((c >> 8) & 0xF800) | ((c >> 5) & 0x07E0) | ((c >> 3) & 0x001F));
        }
    s = now() - t;
    say("Bench: XRGB8888->RGB565 480x270 %.2f ms per frame", s * 10);
}

static void put(int x, int y, uint32_t c) {
    if (xrgb) fb32[y * W + x] = c;
    else fb16[y * W + x] = (uint16_t)(((c >> 8) & 0xF800) | ((c >> 5) & 0x07E0) | ((c >> 3) & 0x001F));
}

static void rect(int x0, int y0, int w, int h, uint32_t c) {
    for (int y = y0; y < y0 + h; ++y)
        for (int x = x0; x < x0 + w; ++x) put(x, y, c);
}

static void draw(unsigned mask) {
    static const uint32_t bars[8] = {0xFFFFFF, 0xFFFF00, 0x00FFFF, 0x00FF00, 0xFF00FF, 0xFF0000, 0x0000FF, 0x202020};
    for (int i = 0; i < 8; ++i) rect(i * W / 8, 0, W / 8, 200, bars[i]);
    rect(0, 200, W, H - 200, 0x101018);
    rect((frame * 4) % (W - 8), 0, 8, 200, 0x000000);   // moving bar: judder = dropped/doubled frames
    for (int b = 0; b < 16; ++b)                  // RetroPad ids 0..15: B Y SEL START U D L R A X L R L2 R2 L3 R3
        rect(8 + b * 29, 220, 24, 24, mask >> b & 1 ? 0x40FF40 : 0x404050);
    for (int x = 0; x < W; ++x) { put(x, 0, 0xFFFFFF); put(x, H - 1, 0xFFFFFF); }
    for (int y = 0; y < H; ++y) { put(0, y, 0xFFFFFF); put(W - 1, y, 0xFFFFFF); }
}

// The vendor frontend only accepts a core that exports these two (every core its menu uses has them; the unused
// ones do not). check_encrypty reads the SPI flash's UID/OTP through the flash controller to confirm a genuine
// handheld: we never touch the flash ourselves, we call the vendor's own copy in libemu_prosystem.so (the unused
// 7800 core next to us), so the device answers exactly as it does for every other game.
RETRO_API int Key3Offset = 0x50;   // the same value in every vendor core; read by the frontend, not by the cores
RETRO_API int check_encrypty(void) {
    char p[1100];
    snprintf(p, sizeof p, "%s/libemu_prosystem.so", soDir);
    void* h = dlopen(p, RTLD_NOW | RTLD_LOCAL);
    int (*f)(void) = h ? (int (*)(void))dlsym(h, "check_encrypty") : NULL;
    say("check_encrypty: called; vendor copy %s", f ? "found" : h ? "missing in prosystem" : dlerror());
    int r = f ? f() : 0;
    say("check_encrypty: returns %d", r);
    return r;
}

// Every entry point logs on arrival, so a hang shows as the last line.
RETRO_API unsigned retro_api_version(void) { say("retro_api_version"); return RETRO_API_VERSION; }
RETRO_API void retro_set_environment(retro_environment_t cb) { say("retro_set_environment"); env = cb; }
RETRO_API void retro_set_video_refresh(retro_video_refresh_t cb) { say("retro_set_video_refresh"); video = cb; }
RETRO_API void retro_set_audio_sample(retro_audio_sample_t cb) { say("retro_set_audio_sample"); (void)cb; }
RETRO_API void retro_set_audio_sample_batch(retro_audio_sample_batch_t cb) { say("retro_set_audio_sample_batch"); audioBatch = cb; }
RETRO_API void retro_set_input_poll(retro_input_poll_t cb) { say("retro_set_input_poll"); inputPoll = cb; }
RETRO_API void retro_set_input_state(retro_input_state_t cb) { say("retro_set_input_state"); inputState = cb; }
RETRO_API void retro_set_controller_port_device(unsigned port, unsigned device) {
    say("Frontend: controller port %u = device %u", port, device);
}

RETRO_API void retro_init(void) { openLog(NULL); say("--- retro_init"); }
RETRO_API void retro_deinit(void) { say("retro_deinit after %u frames", frame); if (logf_) fclose(logf_); logf_ = NULL; }

RETRO_API void retro_get_system_info(struct retro_system_info* i) {
    say("retro_get_system_info");
    memset(i, 0, sizeof *i);
    i->library_name = "C93 Probe";
    i->library_version = "1";
    i->valid_extensions = "c93";
    i->need_fullpath = true;
    i->block_extract = true;
}

RETRO_API void retro_get_system_av_info(struct retro_system_av_info* i) {
    memset(i, 0, sizeof *i);
    i->geometry.base_width = i->geometry.max_width = W;
    i->geometry.base_height = i->geometry.max_height = H;
    i->geometry.aspect_ratio = 16.0f / 9.0f;
    i->timing.fps = 60.0;
    i->timing.sample_rate = RATE;
    say("Frontend: asked for av info");
}

RETRO_API bool retro_load_game(const struct retro_game_info* g) {
    openLog(g ? g->path : NULL);
    say("--- retro_load_game path=%s size=%u", g && g->path ? g->path : "(none)", g ? (unsigned)g->size : 0);
    const char* d = NULL;
    say("Frontend: system dir %s", env(RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY, &d) && d ? d : "(none)");
    d = NULL;
    say("Frontend: save dir %s", env(RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY, &d) && d ? d : "(none)");
    struct retro_log_callback lc;
    say("Frontend: log interface %s", env(RETRO_ENVIRONMENT_GET_LOG_INTERFACE, &lc) ? "yes" : "no");
    enum retro_pixel_format f = RETRO_PIXEL_FORMAT_XRGB8888;
    say("Frontend: asking for XRGB8888");
    xrgb = env(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &f);
    say("Frontend: XRGB8888 %s", xrgb ? "accepted" : "refused");
    if (!xrgb) {
        f = RETRO_PIXEL_FORMAT_RGB565;
        say("Frontend: RGB565 %s", env(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &f) ? "accepted" : "refused");
    }
    struct utsname u;
    if (uname(&u) == 0) say("System: %s %s %s", u.sysname, u.release, u.machine);
    dumpFile("/proc/cpuinfo", 12);
    dumpFile("/proc/meminfo", 4);
    dumpFile("/proc/uptime", 1);   // seconds since power-on when the core started: the autorun boot time
    lastRun = now();
    say("retro_load_game done; benchmarks and survey run at frame 180, after the picture is up");
    return true;
}

RETRO_API bool retro_load_game_special(unsigned t, const struct retro_game_info* g, size_t n) { (void)t; (void)g; (void)n; return false; }
RETRO_API void retro_unload_game(void) { say("retro_unload_game"); sync(); }
RETRO_API unsigned retro_get_region(void) { return RETRO_REGION_NTSC; }
RETRO_API void retro_reset(void) { say("retro_reset"); }

RETRO_API void retro_run(void) {
    double t = now(), gap = t - lastRun;
    lastRun = t;
    if (frame) { sumGap += gap; if (gap > maxGap) maxGap = gap; }
    if (frame && frame % 300 == 0) {
        say("Video: %.1f fps over the last 300 frames, slowest gap %.1f ms", 300 / sumGap, maxGap * 1000);
        sumGap = maxGap = 0;
    }

    if (frame < 3) say("retro_run frame %u", frame);
    if (frame == 180) {   // here, not in load_game: a hang in them must not hide whether the picture works
        say("Bench: start");
        benchmarks();
        static int surveyed;
        if (!surveyed++) { say("Survey: start"); survey(); say("Survey: done"); }
        lastRun = now();
    }
    inputPoll();
    unsigned mask = 0;
    for (unsigned b = 0; b < 16; ++b)
        if (inputState(0, RETRO_DEVICE_JOYPAD, 0, b)) mask |= 1u << b;
    if (mask != lastMask) { say("Input: 0x%04X at frame %u", mask, frame); lastMask = mask; }

    draw(mask);
    if (xrgb) video(fb32, W, H, W * 4);
    else video(fb16, W, H, W * 2);

    static int16_t snd[RATE / 60 * 2];
    int low = 0;
    while (mask && !(mask >> low & 1)) ++low;
    double hz = 220.0 * (1 + low * 0.25);
    for (int i = 0; i < RATE / 60; ++i) {
        phase += hz / RATE;
        if (phase >= 1) phase -= 1;
        snd[2 * i] = snd[2 * i + 1] = mask ? (phase < 0.5 ? 3000 : -3000) : 0;
    }
    audioBatch(snd, RATE / 60);
    ++frame;
}

RETRO_API size_t retro_serialize_size(void) { return sizeof frame; }
RETRO_API bool retro_serialize(void* d, size_t n) { say("retro_serialize %u", (unsigned)n); memcpy(d, &frame, sizeof frame); return true; }
RETRO_API bool retro_unserialize(const void* d, size_t n) { say("retro_unserialize %u", (unsigned)n); memcpy(&frame, d, sizeof frame); return true; }
RETRO_API void retro_cheat_reset(void) {}
RETRO_API void retro_cheat_set(unsigned i, bool on, const char* c) { (void)i; (void)on; (void)c; }
RETRO_API void* retro_get_memory_data(unsigned id) { (void)id; return NULL; }
RETRO_API size_t retro_get_memory_size(unsigned id) { (void)id; return 0; }
