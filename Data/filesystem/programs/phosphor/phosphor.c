/*
 * PHOSPHOR
 * A music tracker for the Continuum 93 fantasy computer, written in C and compiled on the machine itself
 * (open this file from the OS file browser). Eight channels of XSound synthesis, a full instrument editor
 * with sfxr-style sound generators, an order list, block editing with undo, meters and scopes.
 * Songs are .phs files in songs/; games play them with the player library phplay.c (docs/TRACKER.md).
 *
 * Part of Continuum 93, MIT licensed.
 */

#include "phplay.c"
#include <ctype.h>
#include "ph_core.h"

PhSong song;
Options opt;
int scr, frame, modified;
unsigned int now_ms;
char song_file[32];
int cur_order, cur_pat, cur_row, cur_ch, cur_col, cur_inst = 1, edit_mode;
int perf_avg, perf_max;

int iclamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
int rnd(int n) { return n > 0 ? rand() % n : 0; }
int rnd_range(int lo, int hi) { return hi > lo ? lo + rand() % (hi - lo + 1) : lo; }

#include "ph_gfx.c"
#include "ph_ui.c"
#include "ph_pat.c"
#include "ph_ins.c"
#include "ph_song.c"

int main(void)
{
    unsigned int next, t0;
    int busy_sum = 0, busy_max = 0, n = 0, busy;

    c93_set_video_pages(1);
    c93_set_buffer_mode(0);                         /* frames are presented by us: no tearing */
    srand(c93_millis() | 1);
    ph_init();
    ph_song_init(&song);
    opt_load();
    gx_init();
    pat_init();
    ins_init();
    disk_scan();
    if (!(opt.file[0] && disk_load(opt.file)))
        if (!disk_load("neon_tide.phs")) song_new();
    scr = SC_TITLE;
    ph_play(&song, 0);                             /* the title screen plays the song */

    next = c93_millis();
    for (;;)
    {
        frame++;
        t0 = c93_millis();
        now_ms = t0;
        in_poll();
        ph_update();
        if (ui_tick()) break;
        ph_update();
        c93_present(1);

        /* frame work time, averaged over a second, for the CPU readout */
        busy = (int)(c93_millis() - t0);
        busy_sum += busy;
        if (busy > busy_max) busy_max = busy;
        if (++n == 60) { perf_avg = busy_sum * 10 / 60; perf_max = busy_max * 10; busy_sum = busy_max = n = 0; }

        /* ~60 frames per second (16, 17, 17 ms); the player is polled while waiting for ms-exact ticks */
        next += frame % 3 == 0 ? 16 : 17;
        if ((int)(c93_millis() - next) > 100) next = c93_millis();
        while ((int)(next - c93_millis()) > 0) ph_update();
    }

    ph_stop();
    opt_save();
    c93_set_buffer_mode(0xFF);
    return 0;
}
