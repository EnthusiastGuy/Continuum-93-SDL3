/*
 * PHOSPHOR tracker - shared contract between the modules (unity build: phosphor.c includes every file).
 *
 *   phplay.h/.c   the player library (also used by games): song memory, files, sequencer, PLAY builder
 *   ph_core.h     this file: layout, colours, app state, every cross-module prototype
 *   ph_gfx.c      fonts, palettes/themes, drawing primitives, the logo
 *   ph_ui.c       input, top bar, status bar, dialogs, text entry, help, title/about, screen dispatch
 *   ph_pat.c      pattern editor, block operations, undo, meters and scopes
 *   ph_ins.c      instrument editor, sound generators (sfxr-style and musical presets)
 *   ph_song.c     song settings and order list, disk browser, options file
 *
 * Prefixes: gx_ (graphics), in_/ui_ (ui), pat_/vis_ (pattern), ins_ (instruments), song_/disk_/opt_ (song).
 */

#ifndef PH_CORE_H
#define PH_CORE_H

#define SCR_W   480
#define SCR_H   270
#define PAGE    0
#define VERSION "1.0"
#define HOME    "programs/phosphor/"
#define SONGDIR "programs/phosphor/songs/"

/* ------------------------------------------------------------------------------------------ colours */

/* Named palette entries; gx_palette fills them from the theme */
enum
{
    K_BG, K_BG2, K_BEAT, K_BAR, K_PANEL, K_PANEL2, K_EDGE, K_EDGE2, K_TEXT, K_DIM, K_FAINT, K_HI,
    K_NOTE, K_INST, K_VOL, K_FX, K_PARAM, K_CUR, K_CURTXT, K_SEL, K_PLAYROW, K_EDITROW, K_RED, K_GREEN,
    K_AMBER, K_BLACK, K_SHADOW, K_NAMED_COUNT
};
#define K_RAMP  64      /* 32 entries: meter ramp, dark to hot */
#define K_LOGO  96      /* 32 entries: cycling logo/accent colours */
#define K_GLOW  128     /* 16 entries: scope glow, faint to bright */

/* ------------------------------------------------------------------------------------------ app state */

enum { SC_TITLE, SC_PATTERN, SC_INST, SC_SONG, SC_DISK, SC_HELP, SC_COUNT };

typedef struct
{
    int magic;
    int theme;              /* 0..GX_THEMES-1 */
    int preview_ms;         /* length of a jam / preview note */
    int autoprev;           /* instrument editor plays the sound after every change */
    int scopes;             /* channel scopes in the pattern header */
    int follow;             /* the pattern view follows playback */
    int kbd;                /* 0 QWERTY, 1 QWERTZ (Y and Z swapped) */
    int octave, step;
    char file[32];          /* last song file name in songs/ */
} Options;
#define OPT_MAGIC 0x50484F31    /* "PHO1" */

extern PhSong song;
extern Options opt;
extern int scr, frame, modified;
extern unsigned int now_ms;
extern char song_file[32];
extern int cur_order, cur_pat, cur_row, cur_ch, cur_col, cur_inst, edit_mode;
extern int perf_avg, perf_max;          /* frame work time, x10 ms */

/* ------------------------------------------------------------------------------------------ gfx */

#define GX_THEMES 6
extern unsigned char *gx_vram;
extern const char *gx_theme_names[GX_THEMES];
void gx_init(void);
void gx_palette(void);                                  /* rebuild from opt.theme */
void gx_palette_anim(void);                             /* per frame: cycling colours, beat flash */
void gx_flash(int amount);                              /* brighten the play row colour (decays) */
void gx_rect(int x, int y, int w, int h, int c);
void gx_frame(int x, int y, int w, int h, int c);
void gx_pixel(int x, int y, int c);
int  gx_text3(int x, int y, int c, const char *s);      /* 3x5 font, 4 px per char; returns width */
int  gx_text5(int x, int y, int c, const char *s);      /* 5x7 font, 6 px per char */
void gx_text5c(int cx, int y, int c, const char *s);    /* centred on cx */
void gx_text5s(int x, int y, int c, const char *s);     /* with a drop shadow */
int  gx_w3(const char *s);
int  gx_w5(const char *s);
void gx_panel(int x, int y, int w, int h, const char *title);
void gx_meter(int x, int y, int w, int h, int level);   /* horizontal segmented meter, level 0..256 */
void gx_logo(int x, int y, int scale, int phase);       /* big PHOSPHOR wordmark */
int  gx_logo_w(int scale);
void fmt_hex(char *o, int v, int digits);
void fmt_dec(char *o, int v, int digits);               /* zero padded; digits 0 = as needed */
void fmt_note(char *o, int note);                       /* "C-4", "===", "^^^", "..." */

/* ------------------------------------------------------------------------------------------ ui */

#define KEY_SHIFT 16
#define KEY_CTRL 17
#define KEY_ALT 18
#define KEY_BKSP 8
#define KEY_TAB 9
#define KEY_ENTER 13
#define KEY_ESC 27
#define KEY_SPACE 32
#define KEY_PGUP 33
#define KEY_PGDN 34
#define KEY_END 35
#define KEY_HOME 36
#define KEY_LEFT 37
#define KEY_UP 38
#define KEY_RIGHT 39
#define KEY_DOWN 40
#define KEY_INS 45
#define KEY_DEL 46
#define KEY_F(n) (111 + (n))

extern int mouse_x, mouse_y, mouse_b, mouse_hit, mouse_rhit, mouse_drag;
void in_poll(void);
int  in_down(int key);
int  in_hit(int key);                                   /* pressed this frame, or auto-repeating */
int  in_shift(void);
int  in_ctrl(void);
int  in_alt(void);
int  in_hex_digit(void);                                /* 0..15 for a newly typed 0-9 / A-F, else -1 */
int  in_piano(void);                                    /* semitone 0..31 of a newly pressed piano key, else -1 */
int  ui_in(int x, int y, int w, int h);                 /* mouse over */
int  ui_click(int x, int y, int w, int h);              /* left press inside */
int  ui_rclick(int x, int y, int w, int h);
void ui_msg(const char *s);
void ui_go(int screen);
void ui_ask(const char *question, int action);          /* Y/N dialog; ui_do(action) on yes */
void ui_do(int action);
enum { ACT_NONE, ACT_NEW, ACT_LOAD, ACT_QUIT, ACT_SAVE_OVER };
void te_begin(char *buf, int max, int upper);           /* text entry into buf (max chars) */
extern int te_active, te_action;
enum { TE_NONE, TE_MODIFY, TE_SAVEAS };
void te_done(int result);                               /* ph_song.c: Enter (1) or Esc (-1) ended an entry */
int  te_editing(const char *buf);
void te_draw(int x, int y, int c, const char *buf, int font5);
void disk_confirmed(int action);
int  ui_tick(void);                                     /* one frame of the app; 1 = quit */
void ui_transport(void);                                /* F5..F8 and friends, any screen */
void ui_topbar(void);
void ui_statusbar(const char *hints);
void ui_preview(int note);                              /* jam a note with the current instrument */

/* ------------------------------------------------------------------------------------------ pattern */

void pat_init(void);
void pat_tick(void);
void pat_draw(void);
void pat_goto_order(int order);
void pat_clamp(void);
void undo_push(int pat);
void vis_update(void);                                  /* meters: per-frame peak hold */
void vis_scope(int x, int y, int w, int h, int ch, int bright);   /* ch -1: master */
void vis_deck_scope(int x, int y, int w, int h);

/* ------------------------------------------------------------------------------------------ instruments */

void ins_init(void);
void ins_tick(void);
void ins_draw(void);
const char *ins_wave_name(int w);
void ins_generate(PhInst *in, int kind);                /* GEN_* */
enum { GEN_PICKUP, GEN_LASER, GEN_EXPLOSION, GEN_POWERUP, GEN_HIT, GEN_JUMP, GEN_BLIP,
       GEN_BASS, GEN_LEAD, GEN_PAD, GEN_PLUCK, GEN_BELL, GEN_KICK, GEN_SNARE, GEN_HAT, GEN_TOM,
       GEN_RANDOM, GEN_MUTATE, GEN_COUNT };

/* ------------------------------------------------------------------------------------------ song / disk */

void song_tick(void);
void song_draw(void);
void disk_tick(void);
void disk_draw(void);
void disk_scan(void);
int  disk_load(const char *name);                       /* name inside songs/; 1 = ok */
int  disk_save(const char *name);
void song_new(void);
void opt_load(void);
void opt_save(void);

int  iclamp(int v, int lo, int hi);
int  rnd(int n);
int  rnd_range(int lo, int hi);

#endif
