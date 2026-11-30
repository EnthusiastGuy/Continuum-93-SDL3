/*
 * PHOSPHOR player library - plays .phs songs made with the PHOSPHOR tracker, from any guest C program.
 *
 *   #include "../phosphor/phplay.c"     (one include: this header comes with it)
 *
 *   static PhSong song;
 *   ph_init();
 *   if (ph_load(&song, "programs/phosphor/songs/demo.phs")) ph_play(&song, 0);
 *   for (;;) { ...; ph_update(); ...; wait for the next frame (call ph_update() in the wait loop too
 *              for tighter timing); }
 *
 * Every note is one PLAY of an XSound definition built from the note's instrument, so notes cost the
 * guest CPU only when they start (a few thousand instructions); ph_update() is nearly free in between.
 * Full documentation: docs/TRACKER.md (song format, effects, timing, API).
 * Part of Continuum 93, MIT licensed.
 */

#ifndef PHPLAY_H
#define PHPLAY_H

#include <continuum.h>
#include <string.h>
#include <stdlib.h>

#define PH_CHANNELS     8
#define PH_MAX_PATTERNS 128
#define PH_MAX_ROWS     128
#define PH_MAX_ORDERS   256
#define PH_MAX_INST     32          /* instrument numbers 1..32; 0 = none */
#define PH_CELL         5           /* bytes per cell: note, instrument, volume, effect, parameter */
#define PH_NOTES        96          /* notes 1..96 = C-0..B-7 */
#define PH_NOTE_OFF     97          /* "===": the gate ends here, the release tail plays */
#define PH_NOTE_CUT     98          /* "^^^": the gate ends here with a 3 ms release */
#define PH_NO_VOL       255         /* empty volume column */
#define PH_FILE_VERSION 1

/* Instrument fields. The order is the file order: never reorder, only append (and bump nothing: the file
   stores the field count, older files get defaults for fields they lack). Units in docs/TRACKER.md. */
enum
{
    PH_IF_WAVE,         /* XSound wave type 0..21, 50..52 */
    PH_IF_VOLUME,       /* 0..64 */
    PH_IF_MODE,         /* 0 GATE (lasts until the next event on the channel), 1 ONESHOT (own envelope) */
    PH_IF_ATTACK,       /* ms */
    PH_IF_SUSTAIN,      /* ms (ONESHOT only) */
    PH_IF_DECAY,        /* ms: the release tail */
    PH_IF_PUNCH,        /* per mille */
    PH_IF_TRANSPOSE,    /* semitones */
    PH_IF_FINETUNE,     /* cents */
    PH_IF_SLIDE,        /* pitch ramp, per mille of the note frequency per second */
    PH_IF_DSLIDE,       /* ramp of the ramp, per mille of the note frequency per second^2 */
    PH_IF_LIMIT,        /* cut-off: the sound ends below this per mille of the note frequency (0 = never) */
    PH_IF_VIB_DEPTH,    /* per mille (the XSound field x1000), same for the rest unless noted */
    PH_IF_VIB_SPEED,
    PH_IF_ARP_MOD,
    PH_IF_ARP_SPEED,
    PH_IF_DUTY,
    PH_IF_DUTY_RAMP,
    PH_IF_REPEAT,
    PH_IF_FLANGER,
    PH_IF_FLANGER_RAMP,
    PH_IF_PHASER,
    PH_IF_PHASER_SWEEP,
    PH_IF_LPF,          /* 1000 = filter off */
    PH_IF_LPF_RAMP,
    PH_IF_LPF_RES,
    PH_IF_HPF,
    PH_IF_HPF_RAMP,
    PH_IF_BITS,         /* bit depth 1..16 */
    PH_IF_RATE,         /* sample rate in Hz, 8000..48000 */
    PH_IF_MAXLEN,       /* ms: longest a GATE note may last */
    PH_IF_COUNT
};
#define PH_MODE_GATE    0
#define PH_MODE_ONESHOT 1

typedef struct
{
    char name[16];                  /* NUL terminated, up to 15 characters */
    int f[PH_IF_COUNT];             /* PH_IF_* */
    int dirty;                      /* set after changing f[]: the cached PLAY template is rebuilt */
    unsigned char def[108];         /* cached XSound definition (player internal) */
} PhInst;

typedef struct
{
    char title[32];
    char author[32];
    int speed;                      /* ticks per row 1..31 */
    int bpm;                        /* 32..255; a tick lasts 2500 / bpm ms */
    int mix;                        /* 0..64: peak of one full-volume note on a +-1 wave (64 = full scale) */
    int restart;                    /* order the song loops back to */
    int order_count;                /* 1..256 */
    int beat, bar;                  /* rows per beat / per bar (editor highlight only) */
    unsigned char orders[PH_MAX_ORDERS];
    unsigned char plen[PH_MAX_PATTERNS];    /* rows per pattern 1..128 */
    unsigned char *cells;           /* PH_MAX_PATTERNS * PH_MAX_ROWS * PH_CHANNELS * PH_CELL bytes */
    PhInst inst[PH_MAX_INST + 1];   /* [0] unused */
} PhSong;

/* What a channel is doing; read-only for callers (the tracker draws its meters from the v_ fields). */
typedef struct
{
    int note, inst, vol;            /* last note 0..95, instrument, note volume 0..64 */
    int chvol;                      /* channel volume (effect M) 0..64 */
    int mute;
    int freq_mhz;                   /* pitch of the last note, for glides */
    int delay_tick;                 /* note delay (effect D): tick the cell below starts at, -1 none */
    unsigned char delayed[PH_CELL];
    int fx, param;                  /* effect of the sounding note (per-note overrides, segments) */
    int seg;                        /* segmented voice: 0 none, 1 arpeggio, 2 ratchet, 3 glide */
    int seg_a, seg_b, seg_step, seg_vol, seg_rowlen;
    int seg_t0;                     /* ph.ticks when the note started */
    int target_mhz;                 /* glide: pitch the note ends on */
    unsigned int gate_end;          /* ms: when the current note's gate closes */
    /* last trigger, for meters: start ms, attack/hold/release ms, amplitude 0..256, wave, Hz */
    unsigned int v_start;
    int v_attack, v_hold, v_release, v_amp, v_wave, v_hz, v_note, v_hits;
} PhChan;

enum { PH_STOPPED, PH_SONG, PH_PATTERN };

typedef struct
{
    PhSong *song;
    int state;                      /* PH_STOPPED / PH_SONG / PH_PATTERN (loops one pattern) */
    int order, row, tick;           /* position being played */
    int pattern;                    /* pattern being played (PH_PATTERN: the one looped) */
    int speed, bpm;                 /* current (effects A and T change them) */
    int master;                     /* 0..64, default 64 */
    int loop;                       /* 1 (default): a song wraps to its restart order; 0: it stops */
    int loops;                      /* how many times the song wrapped */
    int row_count;                  /* rows played since ph_play (UI animation) */
    int ticks;                      /* ticks played since ph_play */
    int jump_order, jump_row;       /* pending B / C at the end of the row (-1 none) */
    unsigned int next_ms;           /* when the next tick is due */
    int next_us;                    /* sub-millisecond part of next_ms (0..999) */
    unsigned int row_ms;            /* when the current row started */
    PhChan ch[PH_CHANNELS];
} PhPlayer;

extern PhPlayer ph;

/* ------------------------------------------------------------------------------------------ API */

void ph_init(void);                                         /* once */
void ph_song_init(PhSong *s);                               /* empty song (allocates cells the first time) */
void ph_inst_default(PhInst *in);                           /* a plain square-wave GATE instrument */
int  ph_load(PhSong *s, const char *path);                  /* 1 = loaded; 0 = missing/bad (s unchanged if bad header) */
int  ph_save(PhSong *s, const char *path);                  /* returns the file size */
void ph_play(PhSong *s, int order);                         /* play the song from an order position */
void ph_play_pattern(PhSong *s, int pattern, int row);      /* loop one pattern (by number), from a row */
void ph_play_from(PhSong *s, int order, int row);           /* song mode from any row */
void ph_stop(void);                                         /* no new notes; ones already started ring out */
void ph_update(void);                                       /* call every frame (cheap when nothing is due) */
void ph_mute(int ch, int on);
/* One note outside the sequencer (sound effects, previews): instrument of s, note 0..95, volume 0..64,
   length in ms for GATE instruments; ch picks whose meters show it (0..7). */
void ph_note(PhSong *s, int inst, int note, int vol, int len_ms, int ch);

/* Helpers the tracker shares */
unsigned char *ph_cell(PhSong *s, int pat, int row, int ch);
int  ph_note_mhz(int note, int cents);                      /* note 0..95 (+ cents) -> frequency in mHz */
int  ph_tick_us(int bpm);                                   /* tick length in microseconds */
int  ph_wave_valid(int w);
int  ph_level(PhChan *c, unsigned int now);                 /* meter level 0..256 of a channel's last note */

#endif
