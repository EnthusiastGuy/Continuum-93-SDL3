/*
 * PRISMFALL
 * A falling-block puzzle game for the Continuum 93 fantasy computer, written in C and compiled on the
 * machine itself by the built-in C compiler (open this file from the OS file browser to play).
 *
 * Every popular rule set in one cartridge: modern (SRS, 7-bag, hold, ghost, T-spins, back-to-back),
 * arcade (ARS, 20G, history randomizer, grades), 8-bit classic, pentominoes, big mode, cascades,
 * versus the CPU or a friend, and more. Keyboard or gamepad; everything is configurable in OPTIONS.
 *
 * Part of Continuum 93, MIT licensed.
 */

#include "pf_core.h"
#include "pf_platform.c"
#include "pf_engine.c"
#include "pf_audio.c"
#include "pf_draw.c"
#include "pf_ui.c"

int main(void)
{
    c93_set_video_pages(1);
    c93_set_buffer_mode(0);                            /* frames are presented by us: no tearing */
    plat_init();
    eng_init();
    hs_load();
    dr_init();
    snd_init();
    ui_init();

    unsigned int next = c93_millis();
    for (;;)
    {
        frame++;
        in_poll();
        if (ui_tick())
            break;
        snd_frame();
        plat_audio_flush();
        event_count = 0;
        c93_present(1);

        /* ~60 frames per second: 16, 17, 17 ms */
        next += frame % 3 == 0 ? 16 : 17;
        unsigned int now = c93_millis();
        if ((int)(now - next) > 100)
            next = now;                                /* fell far behind: resync */
        while ((int)(next - c93_millis()) > 0)
            ;
    }

    c93_set_buffer_mode(0xFF);
    return 0;
}
