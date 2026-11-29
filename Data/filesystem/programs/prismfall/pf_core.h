/*
 * PRISMFALL - shared contract between the modules (unity build: prismfall.c includes every .c file).
 *
 *   pf_core.h      this file: constants, types, globals, every cross-module prototype
 *   pf_platform.c  raw keyboard/gamepad, action mapping, PLAY primitive, IEEE floats, files, settings table
 *   pf_engine.c    rules: pieces, rotation systems, randomizers, gravity/lock, scoring, modes, garbage, AI
 *   pf_audio.c     sound effects and the procedural music sequencer (on top of plat_play)
 *   pf_draw.c      palette/themes, board/HUD/particles/backgrounds
 *   pf_ui.c        app flow: title, menus, settings, remapping, pause, results, high score tables
 *   prismfall.c    main loop
 *
 * Prefixes (one namespace in a unity build): plat_ in_ set_ (platform), eng_ ai_ (engine),
 * snd_ (audio), dr_ (draw), ui_ (ui). Static helpers inside a module use their module prefix too.
 *
 * Compiler notes (Continuum 93 C): no float/double, no long long, no designated initializers, no compound
 * literals, no struct by value in calls/returns, no bit-fields, no VLAs, no variadic definitions.
 * Every function needs a prototype before use (implicit declarations are errors). int is 32-bit.
 * Avoid % and / on negative numbers and >> of negative numbers: use the eng_/plat_ helpers below.
 */

#ifndef PF_CORE_H
#define PF_CORE_H

#include <continuum.h>
#include <stdlib.h>
#include <string.h>

#define SCR_W       C93_SCREEN_WIDTH        /* 480 */
#define SCR_H       C93_SCREEN_HEIGHT       /* 270 */
#define PAGE        0                       /* everything is drawn on page 0, presented by main */
#define FPS         60

/* ------------------------------------------------------------------------------------------ pieces */

/* Piece ids. 0..6 are the seven tetrominoes; 7..24 the eighteen free pentominoes (with mirrors);
   25..27 small pieces for the "Mini" set (mono, domino, I-tromino) and 28..29 (L-tromino, + unused). */
enum
{
    PC_I, PC_O, PC_T, PC_S, PC_Z, PC_J, PC_L,                                    /* 0..6 */
    PC_P5_F, PC_P5_F2, PC_P5_I, PC_P5_L, PC_P5_L2, PC_P5_N, PC_P5_N2, PC_P5_P,   /* 7..14 */
    PC_P5_P2, PC_P5_T, PC_P5_U, PC_P5_V, PC_P5_W, PC_P5_X, PC_P5_Y, PC_P5_Y2,    /* 15..22 */
    PC_P5_Z, PC_P5_Z2,                                                           /* 23..24 */
    PC_M1, PC_M2, PC_M3I, PC_M3L,                                                /* 25..28 */
    PC_COUNT
};
#define PC_NONE     255
#define MAX_CELLS   5       /* most cells in one piece */

/* Board cell values: 0 empty, 1..PC_COUNT = piece id + 1 (its color), then specials */
#define CELL_EMPTY      0
#define CELL_GARBAGE    40
#define CELL_GEM_BOMB   41  /* power-up gems (setting "powerups"): clearing the row triggers them */
#define CELL_GEM_LASER  42
#define CELL_GEM_SLOW   43
#define CELL_GEM_GOLD   44
#define CELL_LOCKFLASH  0x80 /* OR-ed in for a few frames after locking (draw shows it brighter) */

/* ------------------------------------------------------------------------------------------ board */

#define MAX_BW      16      /* board width setting 4..16 */
#define MAX_VIS     24      /* visible rows setting 16..24 */
#define BUFFER_ROWS 4       /* hidden rows above the visible field where pieces spawn */
#define MAX_BH      (MAX_VIS + BUFFER_ROWS)
#define MAX_PLAYERS 2
#define QUEUE_LEN   8       /* pieces generated ahead (next preview shows up to 6) */

/* Row 0 is the TOP of the hidden buffer; row (bh - 1) is the bottom. Visible rows: BUFFER_ROWS .. bh-1. */

/* ------------------------------------------------------------------------------------------ actions */

enum
{
    ACT_LEFT, ACT_RIGHT, ACT_SOFT, ACT_HARD, ACT_CW, ACT_CCW, ACT_180, ACT_HOLD,
    ACT_PAUSE, ACT_SPECIAL,    /* SPECIAL: trigger the Overdrive meter */
    ACT_UP,                    /* menu up (also the default hard drop key/dpad) */
    ACT_OK, ACT_BACK,          /* menu confirm / back */
    ACT_COUNT
};

/* Controllers: input sources a player can be bound to */
enum { CTRL_ANY, CTRL_KB1, CTRL_KB2, CTRL_PAD1, CTRL_PAD2, CTRL_PAD3, CTRL_PAD4, CTRL_CPU, CTRL_COUNT };

/* ------------------------------------------------------------------------------------------ settings */

/* Every option is an int, so the settings menu is generic: see set_table / set_count in pf_platform.c.
   Option value lists marked [..] are the label order. */
typedef struct
{
    int magic;              /* SET_MAGIC: file version check */

    /* Gameplay */
    int rotation;           /* [SRS, SRS+ (180 kicks), ARS arcade, Classic (no kicks, right-handed), Sega] */
    int randomizer;         /* [7-bag, 14-bag, Pure random, Classic reroll, History 4x6, 35-pool] */
    int piece_set;          /* [Tetro, Tetro+Pento, Pento only, Mini (1-3 + tetro)] */
    int next_count;         /* 0..6 */
    int hold;               /* 0/1 */
    int ghost;              /* [Off, Outline, Solid, Glow] */
    int hard_drop;          /* 0/1 */
    int up_action;          /* [Hard drop, Sonic drop] what ACT_HARD does when hard_drop is on */
    int lock_delay;         /* frames 0..120 (0 = lock on touch) */
    int lock_reset;         /* [Move reset (15), Step reset, Infinite, None] */
    int das;                /* frames 1..30 */
    int arr;                /* frames 0..10 (0 = instant) */
    int soft_speed;         /* [x2, x5, x10, x20, x40, Instant (sonic)] */
    int are;                /* entry delay frames 0..30 */
    int clear_delay;        /* line clear delay frames 0..60 */
    int gravity_mode;       /* [Mode curve, Always 20G, Zero gravity] */
    int board_w;            /* 4..16 */
    int board_h;            /* 16..24 visible rows */
    int irs;                /* initial rotation / hold system 0/1 */
    int rot180;             /* 180 rotation allowed 0/1 */
    int spins;              /* [Off, T-spins, All-spins] */
    int scoring;            /* [Guideline, Classic, Arcade (grade style)] */
    int start_level;        /* 1..30 */
    int garbage_mess;       /* 0..10 how often the garbage hole moves (x10%) */
    int cascade;            /* 0/1 sticky cascade gravity after clears */
    int powerups;           /* 0/1 gems in pieces / garbage */
    int overdrive;          /* 0/1 Overdrive meter (time-slow zone, invented) */
    int visibility;         /* [Normal, Fading, Invisible, Flashlight] */
    int big;                /* 0/1 big mode: 2x2 cells on a half-width board */
    int mirror;             /* [Off, Mirror, Upside down, Mirror + upside down] (visual only) */
    int hint;               /* 0/1 Oracle: shows the AI's suggested placement */
    int cpu_level;          /* 1..10 VS CPU strength */
    int countdown;          /* 0/1 3-2-1-GO before a game */

    /* Visual */
    int theme;              /* [Neon, Arcade, Handheld, Pastel, Mono, Synthwave, Ocean, Inferno] */
    int block_style;        /* [Glossy, Flat, Bevel, Outline, Retro, Gem] */
    int background;         /* [Starfield, Grid, Plasma, Rain, Calm] */
    int particles;          /* [Off, Low, High] */
    int shake;              /* 0/1 */
    int grid;               /* 0/1 field grid lines */
    int show_stats;         /* 0/1 side stats (PPS, APM, finesse) */
    int popups;             /* 0/1 action text (DOUBLE, T-SPIN...) */

    /* Audio */
    int sfx_volume;         /* 0..10 */
    int music_volume;       /* 0..10 */
    int music_track;        /* [Auto, Neon Drift, Arcade Pulse, Crystal Cave, Overclock, Off] */

    /* Controls: Continuum key codes per action, two keyboard layouts; pad button index per action */
    int key1[ACT_COUNT];
    int key1b[ACT_COUNT];   /* keyboard 1 alternates (0 = none): X also rotates, Shift also holds... */
    int key2[ACT_COUNT];
    int padmap[ACT_COUNT];  /* PADB_* */
    int p1_ctrl;            /* CTRL_* for player 1 (CTRL_ANY = keyboard 1 + every pad) */
    int p2_ctrl;            /* CTRL_* for player 2 */
} Settings;

#define SET_MAGIC 0x50463033     /* "PF03": bump when Settings changes layout */

/* Setting descriptor used by the generic settings menu */
enum { SETPAGE_GAME, SETPAGE_RULES, SETPAGE_VISUAL, SETPAGE_AUDIO, SETPAGE_COUNT };
typedef struct
{
    int page;                   /* SETPAGE_* */
    const char *name;           /* "ROTATION" */
    int *value;                 /* into cfg */
    int lo, hi;                 /* inclusive range */
    const char *labels;         /* "SRS|SRS+|ARS|CLASSIC|SEGA" or 0 for plain numbers */
    const char *help;           /* one line shown at the bottom */
} SetDesc;

extern Settings cfg;
extern SetDesc set_table[];
extern int set_count;

void set_defaults(Settings *s);
void set_load(void);
void set_save(void);
void set_label(const SetDesc *d, int value, char *out);   /* label for a value ("SRS", "12", "ON") */

/* ------------------------------------------------------------------------------------------ gamepad buttons */

/* Logical pad inputs (index into plat pad state). Stick directions are digital with a threshold. */
enum
{
    PADB_UP, PADB_DOWN, PADB_LEFT, PADB_RIGHT, PADB_A, PADB_B, PADB_X, PADB_Y,
    PADB_LB, PADB_RB, PADB_LT, PADB_RT, PADB_START, PADB_BACK, PADB_LSTICK, PADB_RSTICK,
    PADB_LS_UP, PADB_LS_DOWN, PADB_LS_LEFT, PADB_LS_RIGHT,
    PADB_COUNT
};
#define PADB_NONE 255

/* ------------------------------------------------------------------------------------------ platform API */

extern int frame;                                   /* global frame counter (main loop) */

void plat_init(void);
void in_poll(void);                                 /* once per frame: keys, pads, action states */
int  in_key_down(int key);                          /* raw keyboard */
int  in_key_pressed(int key);
int  in_any_key_pressed(void);                      /* returns key code or 0 (for remapping) */
int  in_pad_connected(int pad);                     /* 0..3 */
int  in_pad_down(int pad, int padb);                /* PADB_* */
int  in_pad_pressed(int pad, int padb);
int  in_any_pad_pressed(int *pad, int *padb);       /* for remapping; returns 1 if something was pressed */
int  in_act_down(int ctrl, int act);                /* CTRL_* source, ACT_* action (mapped through cfg) */
int  in_act_pressed(int ctrl, int act);
int  in_act_released(int ctrl, int act);
int  in_menu_pressed(int act);                      /* any source: ACT_UP/SOFT(down)/LEFT/RIGHT/OK/BACK/PAUSE, with auto-repeat for directions */
const char *in_key_name(int key, char *buf);        /* "LEFT", "Z", "SPACE" */
const char *in_padb_name(int padb);                 /* "A", "LB", "DPAD UP" */

/* Sound: one PLAY per frame at most (the APU replays the LAST queued definition when it wakes every 10 ms).
   plat_play queues; plat_audio_flush (main loop, once per frame) issues the highest-priority one. */
typedef struct
{
    int wave;           /* 0 sine, 1 clipped sine, 3 square, 4 pulse(duty), 5 triangle, 7 saw, 50 noise, 20 detuned */
    int freq;           /* Hz x 100 (44000 = 440 Hz) */
    int sustain;        /* ms */
    int attack;         /* ms */
    int decay;          /* ms */
    int punch;          /* 0..100 */
    int slide;          /* frequency ramp, signed, x1000 (sfxr-style freqRamp; e.g. -300 = -0.3) */
    int vib_depth;      /* x1000 */
    int vib_speed;      /* x1000 */
    int arp_mod;        /* x1000 (0 = off) */
    int arp_speed;      /* x1000 */
    int duty;           /* x1000 (square/pulse) */
    int lpf;            /* x1000 low pass cutoff (1000 = open) */
    int volume;         /* 0..100 */
} Sfx;

void plat_play(const Sfx *s, int priority);         /* higher priority wins this frame */
void plat_audio_flush(void);
unsigned int plat_f32(int num, int den);            /* IEEE-754 bits of num/den */

int  plat_load(const char *name, void *dst, int len);   /* file in the game folder; returns 1 if loaded with that exact size */
void plat_save(const char *name, const void *src, int len);

/* Integer helpers that are safe for negatives */
int  imod(int a, int m);                            /* always 0..m-1 */
int  idiv(int a, int b);                            /* floor division */
int  iclamp(int v, int lo, int hi);
int  iabs(int v);
int  rnd(int n);                                    /* 0..n-1 (shared visual RNG; the engine has its own seeded RNG) */
void fmt_int(char *out, int v, int digits);         /* zero padded decimal */
void fmt_time(char *out, int frames);               /* M:SS.cc */

/* ------------------------------------------------------------------------------------------ modes */

enum
{
    MODE_MARATHON,      /* 150 lines (or endless), levels every 10 lines */
    MODE_SPRINT,        /* 40 lines as fast as possible */
    MODE_ULTRA,         /* 2 minutes score attack */
    MODE_CLASSIC,       /* 8-bit era rules: no hold/ghost, classic rotation & gravity, level select */
    MODE_MASTER,        /* 20G arcade master: levels 0..999 with section speedups and grades */
    MODE_ZEN,           /* no game over, relaxing: the top rows clear themselves */
    MODE_DIG,           /* clear 10 garbage rows as fast as possible (cheese race) */
    MODE_SURVIVAL,      /* rising garbage at an accelerating pace */
    MODE_PRISM,         /* invented: missions ("clear a double with S", "T-spin", ...) against a timer */
    MODE_CASCADE,       /* invented: power-up gems + cascade gravity + chain combos */
    MODE_VS_CPU,        /* versus the AI with garbage attacks */
    MODE_VS_2P,         /* local two players */
    MODE_COUNT
};

typedef struct { const char *name; const char *desc; } ModeInfo;
extern ModeInfo mode_info[MODE_COUNT];   /* defined in pf_engine.c */

/* ------------------------------------------------------------------------------------------ engine state */

enum { PS_ARE, PS_FALLING, PS_CLEARING, PS_DEAD, PS_DONE };    /* per player */
enum { GS_COUNTDOWN, GS_PLAYING, GS_PAUSED, GS_OVER };          /* game */

typedef struct
{
    unsigned char cell[MAX_BH][MAX_BW];
    unsigned char age[MAX_BH][MAX_BW];      /* frames since locked, saturating at 255 (fading / invisible / flash) */
    int bw, bh, vis;                        /* width, total rows, visible rows (bh = vis + BUFFER_ROWS) */
    int ctrl;                               /* CTRL_* source driving this player */
    int is_cpu;

    /* active piece */
    int piece, rot, px, py;                 /* px,py: board coordinates of the piece's 5x5 box top-left */
    int state, timer;                       /* PS_*, frames left in ARE / clear animation */
    int grav_acc;                           /* gravity accumulator in 1/65536 rows */
    int lock_timer, lock_resets, lowest_y;
    int last_rotated, last_kick;            /* spin detection */
    int hold, hold_used;
    int queue[QUEUE_LEN];

    /* auto shift */
    int das_dir, das_timer, arr_timer;

    /* randomizer state */
    int bag[40], bag_len, bag_pos;
    int history[4];
    unsigned int seed;

    /* clearing */
    int clear_rows[MAX_BH];                 /* 1 = row is being cleared */
    int clear_count;

    /* scoring and stats */
    int score, lines, level, pieces, combo, b2b;
    int tspins, quads, perfects, max_combo;
    int frames;                             /* frames in play */
    int keypresses, finesse_faults;
    int attack_sent, garbage_in;            /* versus */
    int garbage_queue;                      /* incoming rows waiting to rise */
    int garbage_hole;
    int grade;                              /* master mode grade index */
    int section_frames;                     /* master: time in current section */
    int mission, mission_progress, mission_timer;   /* prism mode */
    int overdrive_meter, overdrive_timer;   /* 0..1000 meter, frames left */
    int slow_timer;                         /* gem: slow time */
    int danger;                             /* 0..100 how close to topping out (for music/visuals) */
    int won;

    /* AI */
    int ai_x, ai_rot, ai_hold, ai_valid;    /* current target (CPU play and Oracle hint) */
    int ai_think;                           /* frames before the CPU acts (speed by cpu_level) */
} Player;

typedef struct
{
    int mode;
    int state;              /* GS_* */
    int timer;              /* countdown frames / game over timer */
    int frames;             /* frames since GO */
    int nplayers;
    int goal;               /* lines / rows / ms depending on mode */
    int winner;             /* versus: player index, -1 none */
    int demo;               /* 1 = attract mode (CPU plays player 0) */
    int new_best;           /* set when the result enters the high score table (rank+1) */
    /* Effective rules after mode overrides (classic forces no hold/ghost...): draw/ui use these, not cfg.
       r_big: Player boards are LOGICAL (half width/height); draw each cell at double size. */
    int r_rotation, r_next, r_hold, r_ghost, r_hard_drop, r_spins, r_scoring;
    int r_cascade, r_powerups, r_overdrive, r_visibility, r_big;
    Player pl[MAX_PLAYERS];
} Game;

extern Game game;

/* Events for effects/sound/popups. The engine pushes; draw/ui/audio read during the frame; main clears. */
enum
{
    EV_MOVE, EV_ROTATE, EV_ROTATE_FAIL, EV_SOFT, EV_HARDDROP, EV_LOCK, EV_HOLD, EV_SPAWN,
    EV_CLEAR,           /* a = lines, b = flags (EVF_*), c = combo, d = points */
    EV_LEVELUP,         /* a = new level */
    EV_GARBAGE_IN,      /* a = rows */
    EV_ATTACK,          /* a = rows sent */
    EV_GEM,             /* a = gem cell type, x/y = board pos */
    EV_OVERDRIVE_ON, EV_OVERDRIVE_OFF,
    EV_MISSION_DONE, EV_MISSION_NEW,
    EV_COUNTDOWN,       /* a = 3,2,1,0(GO) */
    EV_TOPOUT, EV_WIN, EV_DANGER,
    EV_COUNT
};
#define EVF_TSPIN    1
#define EVF_MINI     2
#define EVF_B2B      4
#define EVF_PERFECT  8
#define EVF_SPIN     16    /* all-spin (non-T) */

typedef struct { int type, player, x, y, a, b, c, d; } Event;
#define MAX_EVENTS 64
extern Event events[MAX_EVENTS];
extern int event_count;
void ev_push(int type, int player, int x, int y, int a, int b, int c, int d);

/* Engine API (pf_engine.c) */
void eng_init(void);
void eng_start(int mode, int demo);                 /* sets up game from cfg + mode */
void eng_update(void);                              /* one frame (handles GS_COUNTDOWN..GS_OVER, not pause UI) */
int  eng_piece_cells(int piece, int rot, int *xs, int *ys);   /* cells of a piece in its 5x5 box; returns count */
int  eng_piece_color(int piece);                    /* 0..7 color slot (theme hue) for a piece id */
int  eng_ghost_y(const Player *p);
int  eng_drop_y(const Player *p, int piece, int rot, int x);   /* landing py for a piece at box x (Oracle hint), -1 if it does not fit */
int  eng_spawn_preview_rot(int piece);              /* rotation used to draw queue/hold previews */
void eng_mode_goal_text(char *out);                 /* "LINES 23/40", "TIME 1:23.45" ... for the HUD */
int  eng_result_value(const Player *p);             /* the number ranked in the high score table for the mode */
int  eng_result_is_time(void);                      /* 1: lower is better (sprint/dig), shown as a time */
void ai_plan(Player *p);                            /* fills ai_x/ai_rot/ai_hold/ai_valid for the current piece */
const char *eng_mission_text(const Player *p, char *buf);   /* prism mode current mission */
const char *eng_grade_name(int grade);              /* master mode */

/* High scores (pf_engine.c), 5 per mode */
#define HS_PER_MODE 5
typedef struct { int value[MODE_COUNT][HS_PER_MODE]; int lines[MODE_COUNT][HS_PER_MODE]; int magic; } Scores;
extern Scores scores;
void hs_load(void);
int  hs_submit(int mode, int value, int lines);     /* returns rank 1..5 or 0 */

/* Audio (pf_audio.c) */
void snd_init(void);
void snd_frame(void);                               /* reacts to events[], steps the music; call before plat_audio_flush */
void snd_ui(int which);                             /* SNDUI_* menu sounds */
enum { SNDUI_MOVE, SNDUI_OK, SNDUI_BACK, SNDUI_TOGGLE, SNDUI_START };
void snd_music_set(int track);                      /* -1 off */

/* Draw (pf_draw.c) */
void dr_init(void);
void dr_palette(void);                              /* (re)builds the palette from cfg.theme */
void dr_background(void);
void dr_game(void);                                 /* full in-game frame: background, boards, HUD, effects */
void dr_effects_update(void);                       /* particles/popups/shake from events[] */
void dr_text(int x, int y, int scale, int color, const char *s);
void dr_text_center(int y, int scale, int color, const char *s);
void dr_text_shadow(int x, int y, int scale, int color, const char *s);
void dr_rainbow_title(int y, int scale, const char *s, int wave);
void dr_panel(int x, int y, int w, int h);          /* a framed translucent-looking panel */
void dr_block(int x, int y, int size, int color_slot, int style, int flags);   /* one cell */
void dr_piece_preview(int cx, int cy, int piece, int size);                     /* centered at cx,cy */
/* Named palette entries used by ui (dr_ fills them per theme) */
enum { COL_TRANSPARENT, COL_BLACK, COL_WHITE, COL_TEXT, COL_DIM, COL_ACCENT, COL_ACCENT2, COL_GOOD, COL_BAD,
       COL_PANEL, COL_PANEL_EDGE, COL_PANEL_HI, COL_NAMED_COUNT };

/* UI (pf_ui.c) */
void ui_init(void);
int  ui_tick(void);                                 /* one frame of the whole app; returns 1 to quit */

#endif
