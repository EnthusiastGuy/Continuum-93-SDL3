/*
 * PHOSPHOR player example: the smallest program that plays a song made with the tracker, plus sound
 * effects from a second song used as an instrument bank. Copy this pattern into a game.
 *   SPACE  coin (instrument 1 of sfx_bank.phs)     ENTER  explosion (instrument 3)
 *   M      music on / off                           ESC    quit
 * Part of Continuum 93, MIT licensed.
 */

#include "phplay.c"

static PhSong music, sfx;

int main(void)
{
    unsigned char keys[32], prev[32];
    unsigned int next;
    int frame = 0, c, lvl;

    c93_set_video_pages(1);
    c93_set_buffer_mode(0);
    ph_init();
    ph_load(&sfx, "programs/phosphor/songs/sfx_bank.phs");
    if (ph_load(&music, "programs/phosphor/songs/neon_tide.phs")) ph_play(&music, 0);
    memset(keys, 0, 32);

    next = c93_millis();
    for (;;)
    {
        memcpy(prev, keys, 32);
        c93_read_keys(keys);
        if (c93_key_down(keys, C93_KEY_ESCAPE)) break;
        if (c93_key_down(keys, C93_KEY_SPACE) && !c93_key_down(prev, C93_KEY_SPACE)) ph_note(&sfx, 1, 48, 64, 0, 7);
        if (c93_key_down(keys, C93_KEY_ENTER) && !c93_key_down(prev, C93_KEY_ENTER)) ph_note(&sfx, 3, 48, 64, 0, 7);
        if (c93_key_down(keys, 'M') && !c93_key_down(prev, 'M'))
        {
            if (ph.state) ph_stop(); else ph_play(&music, 0);
        }

        ph_update();                                    /* starts the notes that are due */

        c93_clear(0, 0);
        c93_draw_text(0, 20, 20, 2, 255, "PHOSPHOR PLAYER");
        c93_draw_text(0, 20, 50, 1, 200, ph.state ? music.title : "MUSIC OFF");
        c93_draw_text(0, 20, 240, 1, 150, "SPACE COIN  ENTER BOOM  M MUSIC  ESC QUIT");
        for (c = 0; c < PH_CHANNELS; c++)                /* a meter per channel from what it last played */
        {
            lvl = ph_level(&ph.ch[c], c93_millis()) * 3;
            if (lvl > 256) lvl = 256;
            c93_fill_rect(0, 40 + c * 50, 200 - lvl / 2, 40, lvl / 2 + 1, 40 + c * 25);
        }
        c93_present(1);

        frame++;
        next += frame % 3 == 0 ? 16 : 17;               /* ~60 fps */
        while ((int)(next - c93_millis()) > 0) ph_update();   /* polling while waiting: ms-exact ticks */
    }
    ph_stop();
    c93_set_buffer_mode(0xFF);
    return 0;
}
