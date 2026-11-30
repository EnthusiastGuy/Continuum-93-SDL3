/*
 * AFTERGLOW
 * A jukebox for the Continuum 93 fantasy computer: plays the PHOSPHOR songs (.phs) in a playlist, with an LED
 * clock, a scrolling title, a channel mixer, four visualisers, four skins and a full-screen demo mode
 * (palette-cycled plasma or copper bars, starfield, sine scroller). Open this file from the OS file browser.
 *
 *   Z X C V B   previous, play, pause, stop, next      LEFT/RIGHT seek     - = volume
 *   UP/DOWN ENTER  choose and play a track              1-8 mute a channel (right click a strip: solo)
 *   S shuffle   R repeat   T time / remaining           K skin   TAB visualiser   F full screen   ESC quit
 *
 * Part of Continuum 93, MIT licensed.
 */

#include "../phosphor/phplay.c"
#include "../../lib/pixfont.h"

#define SW 480
#define SH 270
#define UI 1                        /* top layer (the highest page is on top): every window, redrawn each frame (colour 0 shows the backdrop) */
#define BG 0                        /* bottom layer: plasma or copper bars, animated through its palette */
#define SONGDIR "programs/phosphor/songs/"
#define OPTFILE "programs/afterglow/afterglow.dat"
#define MAXT 160

#define MAIN_X 6
#define MAIN_Y 6
#define MAIN_W 236
#define MAIN_H 104
#define MIX_X 6
#define MIX_Y 114
#define MIX_W 236
#define MIX_H 86
#define PL_X 246
#define PL_Y 6
#define PL_W 228
#define PL_H 194
#define PL_ROWS 19
#define VZ_X 6
#define VZ_Y 204
#define VZ_W 468
#define VZ_H 60

#define KEY_BKSP 8
#define KEY_TAB 9
#define KEY_ENTER 13
#define KEY_SHIFT 16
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
#define KEY_PLUS 187
#define KEY_MINUS 189

/* ------------------------------------------------------------------------------------------ skins */

/* UI palette: named entries, then ramps */
enum
{
    C_NONE, C_BLACK, C_FACE, C_FACE2, C_HI, C_LO, C_RIDGE, C_RIDGE2, C_TTXT, C_LABEL, C_LCD, C_LCDOFF, C_LCDON,
    C_LCDHI, C_SEL, C_SELTXT, C_LED, C_LEDOFF, C_KNOB, C_RED, C_COUNT
};
#define R_SPEC 64       /* 32: spectrum, low to hot */
#define R_LOGO 96       /* 32: cycling rainbow */
#define R_GLOW 128      /* 16: LCD background to LCD highlight (scopes, trails) */
#define R_STAR 144      /* 16: black to white (stars) */

#define SKINS 4
static const char *skin_names[SKINS] = { "CHROME NIGHT", "AMBER TUBE", "VAPOR SUNSET", "BEIGE 93" };

/* Per skin: C_BLACK..C_RED, spectrum (3 stops), rainbow (4), backdrop (4) */
#define SK_N (C_COUNT - 1 + 11)
static const unsigned char skins[SKINS][SK_N][3] =
{
    {   /* CHROME NIGHT: brushed steel, green LCD */
        {0,0,0}, {62,64,80}, {44,46,58}, {126,130,152}, {20,21,28}, {40,48,96}, {96,140,232}, {232,238,255},
        {204,208,224}, {3,8,5}, {10,34,18}, {48,255,104}, {210,255,220}, {30,52,130}, {255,255,255},
        {90,255,130}, {22,52,32}, {176,182,204}, {255,60,60},
        {0,180,70}, {244,226,40}, {255,48,40},
        {64,224,255}, {160,96,255}, {255,80,192}, {255,192,80},
        {8,16,72}, {110,30,160}, {255,96,64}, {20,170,200}
    },
    {   /* AMBER TUBE: smoked brown, amber LCD */
        {0,0,0}, {56,42,30}, {40,30,21}, {120,92,62}, {16,10,6}, {80,40,8}, {220,130,30}, {255,232,184},
        {240,210,160}, {9,5,0}, {44,24,4}, {255,178,36}, {255,238,186}, {110,60,10}, {255,250,230},
        {255,190,60}, {64,36,8}, {204,164,112}, {255,80,32},
        {150,64,0}, {255,168,24}, {255,244,176},
        {255,176,32}, {160,80,8}, {255,232,160}, {255,128,16},
        {16,5,0}, {150,64,0}, {255,180,48}, {70,18,0}
    },
    {   /* VAPOR SUNSET: purple plastic, cyan LCD */
        {0,0,0}, {72,34,96}, {52,22,70}, {156,92,186}, {22,8,32}, {140,30,120}, {255,120,210}, {255,240,250},
        {255,222,248}, {12,3,22}, {40,18,72}, {110,246,255}, {232,255,255}, {120,30,130}, {255,255,255},
        {110,246,255}, {44,30,86}, {255,176,232}, {255,70,120},
        {110,246,255}, {184,140,255}, {255,110,199},
        {110,246,255}, {255,110,199}, {184,140,255}, {255,224,110},
        {26,4,58}, {255,56,160}, {255,184,80}, {36,200,255}
    },
    {   /* BEIGE 93: office plastic, grey-green LCD with dark segments */
        {0,0,0}, {198,190,166}, {178,170,146}, {240,236,220}, {104,96,78}, {0,0,128}, {24,140,216}, {255,255,255},
        {24,24,24}, {150,166,124}, {136,152,112}, {28,40,22}, {0,0,0}, {0,0,128}, {255,255,255},
        {40,200,40}, {70,90,70}, {226,220,204}, {200,0,0},
        {80,96,64}, {44,58,32}, {8,14,4},
        {0,0,128}, {24,140,216}, {0,128,128}, {128,0,128},
        {40,64,128}, {200,192,164}, {90,140,204}, {236,228,200}
    },
};

/* ------------------------------------------------------------------------------------------ state */

typedef struct
{
    char file[28];
    char title[32];
    char author[32];
    int len;                        /* ms of one pass (to the end or to where it starts repeating); -1 bad file */
} Track;

enum { REP_OFF, REP_ALL, REP_ONE };
enum { VIS_SPECTRUM, VIS_SCOPE, VIS_TRACKER, VIS_VU, VIS_COUNT };
enum { FS_PLASMA, FS_COPPER, FS_COUNT };

typedef struct
{
    int magic;
    int skin, vol, shuffle, repeat, vis, remain, fsmode;
    char file[28];                  /* last track */
} Options;
#define OPT_MAGIC 0x41474C31        /* "AGL1" */

static PhSong song, scan;
static Options opt;
static Track tracks[MAXT];
static int ntracks, cur = -1, sel, top;
static int playing, paused, elapsed, song_len;
static int ostart[PH_MAX_ORDERS];
static unsigned char ospd[PH_MAX_ORDERS], obpm[PH_MAX_ORDERS];
static int p_order, p_row, p_speed, p_bpm;          /* where a pause stopped */
static int hist[32], nhist;
static int frame, fs, idle_ms, intro = 1, quit, cpu_pct;
static unsigned int now, last_ms, track_ms, click_ms;
static int was_fs;
static int click_row = -1;

static unsigned char keys[32], pkeys[32], hold[256];
static int mouse_x, mouse_y, mouse_b, mouse_pb, mouse_hit, mouse_rhit, pmx, pmy;
static int drag, drag_v;                            /* 1 volume, 2 seek, 3 playlist scroll */
static int flash[8];                                /* transport buttons lit by their keys */

static char note_text[64];                          /* marquee override (seek, volume) */
static unsigned int note_until;

static unsigned char *vram, *plasma;
static unsigned char font3[6 + 96 + 95 * 5], font5[6 + 96 + 95 * 7];
static unsigned char grad[256 * 3];
static int sn[256];
static int bright = 0, pphase;

static int spec[32], peak[32], phold[32], level[PH_CHANNELS], lpeak[PH_CHANNELS];
static int energy, bass, beat, bar_beat, last_rowkey = -1, agc_b = 64, agc_l = 48;
static int needle[2];
static short trail[3][460];
static int stars[160][3];

/* ------------------------------------------------------------------------------------------ helpers */

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static int isin(int a) { return sn[a & 255]; }
static int icos(int a) { return sn[(a + 64) & 255]; }

static void sin_init(void)
{
    int i, p, v;
    for (i = 0; i < 128; i++)
    {
        p = i * (128 - i);
        v = 16 * p * 127 / (5 * 128 * 128 - 4 * p);    /* Bhaskara's sine, good to 0.2% */
        sn[i] = v;
        sn[i + 128] = -v;
    }
}

static int isqrt(int n)
{
    int r = 0, b = 1 << 30;
    while (b > n) b >>= 2;
    while (b)
    {
        if (n >= r + b) { n -= r + b; r = (r >> 1) + b; }
        else r >>= 1;
        b >>= 2;
    }
    return r;
}

static void rect(int x, int y, int w, int h, int c) { if (w > 0 && h > 0) c93_fill_rect(UI, x, y, w, h, c); }
static void frame_box(int x, int y, int w, int h, int c)
{
    rect(x, y, w, 1, c); rect(x, y + h - 1, w, 1, c); rect(x, y, 1, h, c); rect(x + w - 1, y, 1, h, c);
}
static int inside(int x, int y, int w, int h) { return mouse_x >= x && mouse_x < x + w && mouse_y >= y && mouse_y < y + h; }
static int clicked(int x, int y, int w, int h) { return mouse_hit && inside(x, y, w, h); }

static void make_font(unsigned char *f, int w, int h, const unsigned char *rows)
{
    int i;
    f[0] = 1; f[1] = (unsigned char)w; f[2] = (unsigned char)h; f[3] = (unsigned char)w; f[4] = (unsigned char)h; f[5] = 0;
    for (i = 0; i < 96; i++) f[6 + i] = (unsigned char)w;
    memcpy(f + 6 + 96, rows, 95 * h);
}
static int t3(int x, int y, int c, const char *s) { return c93_text(UI, font3, x, y, c, s, 0, C93_TEXT_MONOSPACE, 0, 0); }
static int t5(int x, int y, int c, const char *s) { return c93_text(UI, font5, x, y, c, s, 0, C93_TEXT_MONOSPACE, 0, 0); }
static int w3(const char *s) { int n = strlen(s); return n ? n * 4 - 1 : 0; }
static int w5(const char *s) { int n = strlen(s); return n ? n * 6 - 1 : 0; }

/* 5x7 text at any scale, clipped to [clip_x0, clip_x1): the marquee and the big lettering */
static int clip_x0, clip_x1 = SW;
static void big(int x, int y, int s, int c, const char *t)
{
    int row, col, st, bits, a, b, ch;
    const unsigned char *g;
    for (; *t; t++, x += 6 * s)
    {
        ch = (unsigned char)*t;
        if (ch < 33 || ch > 127 || x + 5 * s <= clip_x0 || x >= clip_x1) continue;
        g = gx_glyph5 + (ch - 33) * 7;
        for (row = 0; row < 7; row++)
        {
            bits = g[row] >> 3;
            col = 0;
            while (col < 5)
            {
                if (!(bits & (16 >> col))) { col++; continue; }
                st = col;
                while (col < 5 && (bits & (16 >> col))) col++;
                a = x + st * s; b = x + col * s;
                if (a < clip_x0) a = clip_x0;
                if (b > clip_x1) b = clip_x1;
                rect(a, y + row * s, b - a, s, c);
            }
        }
    }
}

static void fmt_num(char *o, int v, int digits)
{
    char t[12];
    int n = 0, i;
    if (v < 0) { *o++ = '-'; v = -v; }
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v > 0);
    while (n < digits) t[n++] = '0';
    for (i = 0; i < n; i++) o[i] = t[n - 1 - i];
    o[n] = 0;
}

static void fmt_time(char *o, int ms)
{
    char t[8];
    if (ms < 0) { strcpy(o, "-:--"); return; }
    ms /= 1000;
    fmt_num(o, ms / 60, 1);
    strcat(o, ":");
    fmt_num(t, ms % 60, 2);
    strcat(o, t);
}

static void fmt_hex(char *o, int v, int digits)
{
    static const char hx[] = "0123456789ABCDEF";
    int i;
    for (i = digits - 1; i >= 0; i--) { o[i] = hx[v & 15]; v >>= 4; }
    o[digits] = 0;
}

static void fmt_note(char *o, int note)
{
    static const char names[] = "C-C#D-D#E-F-F#G-G#A-A#B-";
    if (note == 0) { strcpy(o, "..."); return; }
    if (note == PH_NOTE_OFF) { strcpy(o, "==="); return; }
    if (note == PH_NOTE_CUT) { strcpy(o, "^^^"); return; }
    note--;
    o[0] = names[(note % 12) * 2];
    o[1] = names[(note % 12) * 2 + 1];
    o[2] = (char)('0' + note / 12);
    o[3] = 0;
}

static void notify(const char *s)
{
    strcpy(note_text, s);
    note_until = now + 1500;
}

/* ------------------------------------------------------------------------------------------ input */

static void in_poll(void)
{
    int i, b;
    memcpy(pkeys, keys, 32);
    c93_read_keys(keys);
    for (i = 0; i < 256; i++)
        if (c93_key_down(keys, i)) hold[i] = (unsigned char)(hold[i] < 250 ? hold[i] + 1 : 247);
        else hold[i] = 0;
    pmx = mouse_x; pmy = mouse_y;
    b = c93_read_mouse(&mouse_x, &mouse_y);
    mouse_hit = (b & 1) && !(mouse_pb & 1);
    mouse_rhit = (b & 2) && !(mouse_pb & 2);
    mouse_b = b;
    mouse_pb = b;
    if (memcmp(keys, pkeys, 32) || mouse_x != pmx || mouse_y != pmy || b) idle_ms = 0;
}

static int hit(int key) { int h = hold[key & 255]; return h == 1 || (h > 20 && (h - 20) % 4 == 0); }
static int pressed(int key) { return hold[key & 255] == 1; }

/* ------------------------------------------------------------------------------------------ palettes */

static void set_rgb(unsigned char *pal, int i, int r, int g, int b)
{
    pal[i * 3] = (unsigned char)clampi(r, 0, 255);
    pal[i * 3 + 1] = (unsigned char)clampi(g, 0, 255);
    pal[i * 3 + 2] = (unsigned char)clampi(b, 0, 255);
}

static int mixc(int a, int b, int t) { return a + (b - a) * t / 256; }

/* count entries blending through n stops; cyclic ones wrap back to the first */
static void ramp(unsigned char *pal, int base, int count, const unsigned char (*st)[3], int n, int cyclic)
{
    int i, pos, seg, t, a, b, span = cyclic ? n : n - 1;
    for (i = 0; i < count; i++)
    {
        pos = i * span * 256 / (cyclic ? count : count - 1);
        seg = pos / 256;
        t = pos % 256;
        a = seg % n;
        b = (seg + 1) % n;
        if (!cyclic && seg >= n - 1) { a = b = n - 1; t = 0; }
        set_rgb(pal, base + i, mixc(st[a][0], st[b][0], t), mixc(st[a][1], st[b][1], t), mixc(st[a][2], st[b][2], t));
    }
}

static void skin_apply(void)
{
    unsigned char *pal = c93_palette(UI);
    const unsigned char (*k)[3] = skins[opt.skin];
    unsigned char two[2][3];
    int i;
    memset(pal, 0, 768);
    for (i = 1; i < C_COUNT; i++) set_rgb(pal, i, k[i - 1][0], k[i - 1][1], k[i - 1][2]);
    ramp(pal, R_SPEC, 32, k + C_COUNT - 1, 3, 0);
    ramp(pal, R_LOGO, 32, k + C_COUNT + 2, 4, 1);
    memcpy(two[0], k[C_LCD - 1], 3);
    memcpy(two[1], k[C_LCDHI - 1], 3);
    ramp(pal, R_GLOW, 16, two, 2, 0);
    for (i = 0; i < 16; i++) set_rgb(pal, R_STAR + i, i * 17, i * 17, i * 17 + (i < 15 ? 20 : 0));
    /* backdrop gradient: 256 entries cycling through the skin's four backdrop colours */
    for (i = 0; i < 256; i++)
    {
        int seg = i / 64, t = (i % 64) * 4;
        const unsigned char *a = k[C_COUNT + 6 + seg], *b = k[C_COUNT + 6 + (seg + 1) % 4];
        grad[i * 3] = (unsigned char)mixc(a[0], b[0], t);
        grad[i * 3 + 1] = (unsigned char)mixc(a[1], b[1], t);
        grad[i * 3 + 2] = (unsigned char)mixc(a[2], b[2], t);
    }
}

/* per frame: the rainbow rotates */
static void palette_anim(void)
{
    unsigned char *pal = c93_palette(UI);
    unsigned char tmp[96];
    int i, k;
    ramp(pal, R_LOGO, 32, skins[opt.skin] + C_COUNT + 2, 4, 1);
    memcpy(tmp, pal + R_LOGO * 3, 96);
    for (i = 0; i < 32; i++)
    {
        k = ((i + frame / 2) & 31) * 3;
        pal[(R_LOGO + i) * 3] = tmp[k];
        pal[(R_LOGO + i) * 3 + 1] = tmp[k + 1];
        pal[(R_LOGO + i) * 3 + 2] = tmp[k + 2];
    }
}

/* ------------------------------------------------------------------------------------------ backdrop */

/* the plasma is drawn once; afterwards only its palette moves (the oldest demo trick there is) */
static void plasma_render(void)
{
    int x, y, v, dx, dy, i = 0;
    for (y = 0; y < SH; y++)
        for (x = 0; x < SW; x++)
        {
            dx = x - 170; dy = y - 96;
            v = isin(x * 2) + isin(y * 3 + 40) + isin((x + y) * 3 / 2) + isin(isqrt(dx * dx + dy * dy) * 4);
            plasma[i++] = (unsigned char)((v + 508) * 255 / 1016);
        }
}

static int bg_mode = -1;

static void backdrop(void)
{
    unsigned char *pal = c93_palette(BG);
    int i, k, j, y, b, target, mode = fs ? opt.fsmode : FS_PLASMA, sh;
    const unsigned char *g;

    target = intro ? 0 : fs ? 256 : 92;
    bright += (target - bright) / 6 + (target > bright ? 1 : target < bright ? -1 : 0);
    pphase += 16 + energy / 6 + beat / 8;
    sh = (pphase >> 4) & 255;

    if (mode != bg_mode)
    {
        if (mode == FS_PLASMA) c93_copy(c93_video_page(BG), plasma, SW * SH);
        bg_mode = mode;
    }
    if (mode == FS_PLASMA)
    {
        b = bright + (fs ? beat / 5 : beat / 12);
        for (i = 0; i < 256; i++)
        {
            g = grad + ((i + sh) & 255) * 3;
            set_rgb(pal, i, g[0] * b / 256, g[1] * b / 256, g[2] * b / 256);
        }
        return;
    }

    /* copper bars: eight bars on sine paths, each a 15-step gradient up and down */
    c93_clear(BG, 0);
    g = grad;
    set_rgb(pal, 0, g[0] / 5, g[1] / 5, g[2] / 5);
    for (k = 0; k < 8; k++)
    {
        g = grad + ((k * 32 + sh / 2) & 255) * 3;
        for (j = 0; j < 15; j++)
        {
            b = (j + 2) * 17 * bright / 256 + beat / 6;
            set_rgb(pal, 1 + k * 16 + j, g[0] * b / 256 + j * 4, g[1] * b / 256 + j * 4, g[2] * b / 256 + j * 4);
        }
        y = 120 + isin(frame * 2 + k * 22) * (70 + bass / 8) / 127 + icos(frame + k * 40) * 20 / 127;
        for (j = 0; j < 30; j++) c93_fill_rect(BG, 0, y + j, SW, 1, 1 + k * 16 + (j < 15 ? j : 29 - j));
    }
}

/* ------------------------------------------------------------------------------------------ songs */

/* Walks a song as the player will (speed, tempo, jumps; no wrap): the length of one pass and where each
   order starts, for the clock and seeking. Ends at the song's end or when it starts repeating itself. */
static unsigned char seen[PH_MAX_ORDERS * PH_MAX_ROWS / 8];

static int walk(PhSong *s)
{
    int o = 0, r = 0, speed = clampi(s->speed, 1, 31), bpm = clampi(s->bpm, 32, 255), jo, jr, pat, k, ms = 0, rem = 0;
    memset(seen, 0, sizeof(seen));
    for (k = 0; k < PH_MAX_ORDERS; k++) ostart[k] = -1;
    while (o < s->order_count && ms < 3600000)
    {
        k = o * PH_MAX_ROWS + r;
        if (seen[k >> 3] & (1 << (k & 7))) break;
        seen[k >> 3] |= (unsigned char)(1 << (k & 7));
        if (ostart[o] < 0) { ostart[o] = ms; ospd[o] = (unsigned char)speed; obpm[o] = (unsigned char)bpm; }
        pat = ph_pattern_at(s, o);
        ph_row_globals(ph_cell(s, pat, r, 0), &speed, &bpm, &jo, &jr);
        rem += speed * ph_tick_us(bpm);
        ms += rem / 1000;
        rem %= 1000;
        if (jo >= 0 || jr >= 0) { o = jo >= 0 ? jo : o + 1; r = jr >= 0 ? jr : 0; }
        else if (++r >= s->plen[pat]) { r = 0; o++; }
        if (o < s->order_count && r >= s->plen[ph_pattern_at(s, o)]) r = 0;
    }
    return ms;
}

static int is_song(const char *n)
{
    int l = strlen(n);
    return l > 4 && n[l - 4] == '.' && (n[l - 3] | 32) == 'p' && (n[l - 2] | 32) == 'h' && (n[l - 1] | 32) == 's';
}

static void song_path(const char *file, char *out)
{
    strcpy(out, SONGDIR);
    strcat(out, file);
}

static void scan_songs(void)
{
    static char list[16384];
    char path[64], *p;
    int folders = 0, total, i, j;
    Track *t;
    ntracks = 0;
    total = c93_list_dir("programs/phosphor/songs", list, &folders);
    if (total < 0) return;
    p = list;
    for (i = 0; i < folders; i++) p += strlen(p) + 1;
    p++;
    for (i = folders; i < total && ntracks < MAXT; i++, p += strlen(p) + 1)
    {
        if (!is_song(p) || strlen(p) > 27) continue;
        t = &tracks[ntracks];
        strcpy(t->file, p);
        song_path(p, path);
        if (!ph_load(&scan, path)) continue;
        t->len = walk(&scan);
        if (t->len < 10000) continue;               /* instrument banks (sfx_bank) are not songs */
        strcpy(t->title, scan.title);
        strcpy(t->author, scan.author);
        if (!t->title[0])
        {
            for (j = 0; p[j] && p[j] != '.' && j < 31; j++) t->title[j] = (char)(p[j] >= 'a' && p[j] <= 'z' ? p[j] - 32 : p[j] == '_' ? ' ' : p[j]);
            t->title[j] = 0;
        }
        ntracks++;
    }
}

static void play(int i)
{
    char path[64];
    if (i < 0 || i >= ntracks) return;
    song_path(tracks[i].file, path);
    if (!ph_load(&song, path)) { tracks[i].len = -1; notify("CANNOT READ THAT SONG"); return; }
    song_len = walk(&song);
    tracks[i].len = song_len;
    ph.loop = 0;                                    /* one pass; the jukebox decides what comes next */
    ph.master = opt.vol;
    ph_play(&song, 0);
    if (cur != i && nhist < 32) hist[nhist++] = cur;
    else if (cur != i) { memmove(hist, hist + 1, 31 * sizeof(int)); hist[31] = cur; }
    cur = sel = i;
    strcpy(opt.file, tracks[i].file);
    playing = 1;
    paused = 0;
    elapsed = 0;
    track_ms = now;
    last_rowkey = -1;
}

static void stop(void)
{
    ph_stop();
    playing = paused = 0;
    elapsed = 0;
}

static void pause_toggle(void)
{
    if (!playing) { play(cur >= 0 ? cur : sel); return; }
    if (!paused)
    {
        p_order = ph.order; p_row = ph.row; p_speed = ph.speed; p_bpm = ph.bpm;
        ph_stop();
        paused = 1;
    }
    else
    {
        ph_play_from(&song, p_order, p_row);
        ph.speed = p_speed;
        ph.bpm = p_bpm;
        paused = 0;
    }
}

static int next_track(int forced)
{
    int n;
    if (ntracks <= 0) return -1;
    if (opt.repeat == REP_ONE && !forced) return cur;
    if (opt.shuffle && ntracks > 1)
    {
        do { n = rand() % ntracks; } while (n == cur);
        return n;
    }
    n = cur + 1;
    if (n >= ntracks) n = opt.repeat == REP_OFF && !forced ? -1 : 0;
    return n;
}

static void prev_track(void)
{
    int n;
    if (playing && elapsed > 3000) { play(cur); return; }
    if (opt.shuffle && nhist > 0 && hist[nhist - 1] >= 0) { n = hist[--nhist]; play(n); nhist--; return; }
    n = cur - 1;
    if (n < 0) n = ntracks - 1;
    play(n);
}

/* jump to a time: the order that holds it, then the row inside it at that order's speed */
static void seek(int ms)
{
    int o, best = 0, row, rowms;
    char t[40];
    if (!playing || paused) return;
    ms = clampi(ms, 0, song_len - 1);
    for (o = 0; o < song.order_count; o++)
        if (ostart[o] >= 0 && ostart[o] <= ms && ostart[o] >= ostart[best]) best = o;
    rowms = ospd[best] * ph_tick_us(obpm[best]) / 1000;
    row = rowms > 0 ? (ms - ostart[best]) / rowms : 0;
    row = clampi(row, 0, song.plen[ph_pattern_at(&song, best)] - 1);
    ph_play_from(&song, best, row);
    ph.speed = ospd[best];
    ph.bpm = obpm[best];
    elapsed = ostart[best] + row * rowms;
    strcpy(t, "SEEK ");
    fmt_time(t + 5, elapsed);
    notify(t);
}

static void set_volume(int v)
{
    char t[24];
    opt.vol = clampi(v, 0, 64);
    ph.master = opt.vol;
    strcpy(t, "VOLUME ");
    fmt_num(t + 7, opt.vol * 100 / 64, 1);
    strcat(t, "%");
    notify(t);
}

static void mute_toggle(int c, int solo)
{
    int i, others = 0;
    if (!solo) { ph_mute(c, !ph.ch[c].mute); return; }
    for (i = 0; i < PH_CHANNELS; i++) if (i != c && !ph.ch[i].mute) others = 1;
    for (i = 0; i < PH_CHANNELS; i++) ph_mute(i, others ? i != c : 0);
}

/* ------------------------------------------------------------------------------------------ analysis */

static int hz_bin(int hz)
{
    int o = 0;
    if (hz < 40) return 0;
    while (hz >= 80) { hz >>= 1; o++; }
    return clampi(o * 4 + (hz - 40) / 10, 0, 31);
}

static void band_add(int *b, int i, int v) { if (i >= 0 && i < 32) b[i] += v; }

/* There is no audio readback (the synth runs on the host): the visualisers are driven by what was PLAYed,
   each channel's pitch, wave and envelope. shortcut: an estimate, not an FFT; upgrade with an APU tap. */
static void analyse(void)
{
    int band[32], c, l, b, i, w, rk, total = 0, mx = 0;
    PhChan *k;
    memset(band, 0, sizeof(band));
    bass = 0;
    /* automatic gain, as on a cassette deck: quiet songs fill the meters too (fast attack, ~4 s release) */
    for (c = 0; c < PH_CHANNELS; c++) { l = playing ? ph_level(&ph.ch[c], now) : 0; if (l > mx) mx = l; }
    agc_l = mx > agc_l ? mx : agc_l > 16 ? agc_l - agc_l / 256 - 1 : 16;
    for (c = 0; c < PH_CHANNELS; c++)
    {
        k = &ph.ch[c];
        l = playing ? ph_level(k, now) : 0;
        level[c] = clampi(l * 230 / agc_l, 0, 256);
        lpeak[c] = level[c] > lpeak[c] - 5 ? level[c] : lpeak[c] - 5;
        if (lpeak[c] < 0) lpeak[c] = 0;
        if (l <= 0) continue;
        total += l;
        w = k->v_wave;
        if (w == 17 || w >= 50)
        {
            for (i = 10; i < 32; i++) band[i] += l * (i - 6) / 30;
            continue;
        }
        b = hz_bin(k->v_hz);
        if (b < 10) bass += l;
        band_add(band, b, l);
        band_add(band, b - 1, l / 2);
        band_add(band, b + 1, l / 2);
        if (w != 0 && w != 2) { band_add(band, b + 4, l / 3); band_add(band, b + 7, l / 5); band_add(band, b + 9, l / 8); }
    }
    for (i = 0, mx = 0; i < 32; i++) if (band[i] > mx) mx = band[i];
    agc_b = mx > agc_b ? mx : agc_b > 24 ? agc_b - agc_b / 256 - 1 : 24;
    for (i = 0; i < 32; i++)
    {
        l = clampi(band[i] * 236 / agc_b * (88 + rand() % 25) / 100, 0, 256);
        spec[i] = l > spec[i] ? (spec[i] + l * 3) / 4 : spec[i] - 6 > l ? spec[i] - 6 : l;
        if (spec[i] >= peak[i]) { peak[i] = spec[i]; phold[i] = 20; }
        else if (phold[i] > 0) phold[i]--;
        else peak[i] = peak[i] > 4 ? peak[i] - 4 : 0;
    }
    energy = clampi(total * 160 / agc_l, 0, 512);
    bass = clampi(bass * 200 / agc_l, 0, 512);

    /* beats come from the song itself: a pulse on every beat row, a bigger one on every bar */
    beat = beat * 13 / 16;
    bar_beat = bar_beat * 14 / 16;
    if (playing && !paused && ph.state == PH_SONG)
    {
        rk = ph.order * PH_MAX_ROWS + ph.row;
        if (rk != last_rowkey)
        {
            last_rowkey = rk;
            if (ph.row % (song.beat > 0 ? song.beat : 4) == 0) beat = 256;
            if (ph.row % (song.bar > 0 ? song.bar : 16) == 0) bar_beat = 256;
        }
    }
}

/* ------------------------------------------------------------------------------------------ chrome */

static void bevel(int x, int y, int w, int h, int sunk, int fill)
{
    rect(x, y, w, h, fill);
    rect(x, y, w, 1, sunk ? C_LO : C_HI);
    rect(x, y, 1, h, sunk ? C_LO : C_HI);
    rect(x, y + h - 1, w, 1, sunk ? C_HI : C_LO);
    rect(x + w - 1, y, 1, h, sunk ? C_HI : C_LO);
}

/* a sunken LCD well */
static void well(int x, int y, int w, int h)
{
    rect(x - 1, y - 1, w + 2, h + 2, C_LO);
    rect(x, y + h, w + 1, 1, C_HI);
    rect(x + w, y, 1, h + 1, C_HI);
    rect(x, y, w, h, C_LCD);
}

static void ridges(int x0, int x1, int y, int lit)
{
    int k;
    for (k = 0; k < 3; k++)
    {
        rect(x0, y + k * 2, x1 - x0, 1, lit ? C_RIDGE2 : C_RIDGE);
        rect(x0 + 1, y + k * 2 + 1, x1 - x0, 1, C_LO);
    }
}

/* A window: black outline, bevelled face, a title bar with ridges either side of the title.
   Returns 1 when its close button was clicked. */
static int window(int x, int y, int w, int h, const char *title, int logo)
{
    int tw = logo ? w5(title) : w3(title), tx = x + (w - tw) / 2, lit = inside(x, y, w, h), i;
    char ch[2];
    rect(x, y, w, h, C_BLACK);
    bevel(x + 1, y + 1, w - 2, h - 2, 0, C_FACE);
    rect(x + 2, y + 2, w - 4, 9, C_FACE2);
    ridges(x + 5, tx - 4, y + 4, lit);
    ridges(tx + tw + 4, x + w - 16, y + 4, lit);
    if (logo)
    {
        ch[1] = 0;
        for (i = 0; title[i]; i++)
        {
            ch[0] = title[i];
            t5(tx + i * 6 + 1, y + 3, C_BLACK, ch);
            t5(tx + i * 6, y + 2, R_LOGO + ((i * 3 + frame / 3) & 31), ch);
        }
    }
    else t3(tx, y + 4, lit ? C_TTXT : C_LABEL, title);
    /* close button */
    bevel(x + w - 12, y + 3, 8, 7, inside(x + w - 12, y + 3, 8, 7) && (mouse_b & 1), C_FACE);
    rect(x + w - 10, y + 5, 1, 1, C_LABEL); rect(x + w - 7, y + 5, 1, 1, C_LABEL);
    rect(x + w - 9, y + 6, 2, 1, C_LABEL);
    rect(x + w - 10, y + 7, 1, 1, C_LABEL); rect(x + w - 7, y + 7, 1, 1, C_LABEL);
    return clicked(x + w - 12, y + 3, 8, 7);
}

static int btn_down;

/* a push button; returns 1 when clicked. btn_down tells the caller to draw its face 1 px lower. */
static int button(int x, int y, int w, int h, int lit)
{
    int over = inside(x, y, w, h);
    btn_down = (over && (mouse_b & 1)) || lit;
    bevel(x, y, w, h, btn_down, over ? C_FACE : C_FACE2);
    if (btn_down) rect(x + 1, y + 1, w - 2, 1, C_LO);
    return clicked(x, y, w, h);
}

static void led(int x, int y, int on) { rect(x, y, 5, 3, on ? C_LED : C_LEDOFF); if (on) rect(x + 1, y, 2, 1, C_LCDHI); }

static void tri_right(int x, int y, int h, int c)
{
    int i, w;
    for (i = 0; i < h; i++) { w = (i < h - 1 - i ? i : h - 1 - i) + 1; rect(x, y + i, w, 1, c); }
}
static void tri_left(int x, int y, int h, int c)
{
    int i, w, m = (h + 1) / 2;
    for (i = 0; i < h; i++) { w = (i < h - 1 - i ? i : h - 1 - i) + 1; rect(x + m - w, y + i, w, 1, c); }
}

/* 7-segment digit: bit 0 a (top) .. bit 6 g (middle); unlit segments glow faintly, like a real LCD */
static const unsigned char segs[10] = { 0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F };

static void seg7(int x, int y, int w, int h, int t, int d, int on, int off)
{
    int m = d < 0 ? 0x40 : segs[d], hh = h / 2, c;
    c = m & 1 ? on : off;  rect(x + 1, y, w - 2, t, c);
    c = m & 2 ? on : off;  rect(x + w - t, y + 1, t, hh - 1, c);
    c = m & 4 ? on : off;  rect(x + w - t, y + hh + 1, t, hh - 1, c);
    c = m & 8 ? on : off;  rect(x + 1, y + h - t, w - 2, t, c);
    c = m & 16 ? on : off; rect(x, y + hh + 1, t, hh - 1, c);
    c = m & 32 ? on : off; rect(x, y + 1, t, hh - 1, c);
    c = m & 64 ? on : off; rect(x + 1, y + hh - t / 2, w - 2, t, c);
}

/* mm:ss in LED digits; returns the width */
static int clock(int x, int y, int dw, int dh, int t, int ms, int minus, int on, int off)
{
    int s = ms < 0 ? 0 : ms / 1000, m = s / 60, x0 = x, gap = dw + dw / 4 + 1;
    if (m > 99) m = 99;
    if (minus) rect(x - dw / 2 - 3, y + dh / 2 - 1, dw / 2, t, on);
    seg7(x, y, dw, dh, t, m / 10, on, off); x += gap;
    seg7(x, y, dw, dh, t, m % 10, on, off); x += gap;
    rect(x, y + dh / 3, t, t, on); rect(x, y + dh * 2 / 3, t, t, on); x += t + 3;
    seg7(x, y, dw, dh, t, (s % 60) / 10, on, off); x += gap;
    seg7(x, y, dw, dh, t, s % 10, on, off); x += dw;
    return x - x0;
}

/* ------------------------------------------------------------------------------------------ main window */

static int marquee_x;

static void marquee(int x, int y, int w)
{
    char t[120], n[8];
    int tw, i;
    if (note_until && (int)(note_until - now) > 0) strcpy(t, note_text);
    else if (cur >= 0)
    {
        fmt_num(n, cur + 1, 1);
        strcpy(t, n);
        strcat(t, ". ");
        strcat(t, tracks[cur].title);
        if (tracks[cur].author[0]) { strcat(t, " - "); strcat(t, tracks[cur].author); }
        strcat(t, " (");
        fmt_time(t + strlen(t), tracks[cur].len);
        strcat(t, ")  ***  ");
    }
    else strcpy(t, "AFTERGLOW - THE CONTINUUM 93 JUKEBOX  ***  ");
    well(x, y, w, 11);
    clip_x0 = x + 1;
    clip_x1 = x + w - 1;
    tw = strlen(t) * 6;
    if (note_until && (int)(note_until - now) > 0) big(x + 3, y + 2, 1, C_LCDHI, t);
    else if (tw <= w - 4) big(x + 3, y + 2, 1, C_LCDON, t);
    else
    {
        marquee_x = (marquee_x + 1) % tw;
        for (i = -marquee_x; i < w; i += tw) big(x + 2 + i, y + 2, 1, C_LCDON, t);
    }
    clip_x0 = 0;
    clip_x1 = SW;
}

static void readout(int x, int y, int w, const char *value, const char *label)
{
    well(x, y, w, 7);
    t3(x + w - w3(value) - 1, y + 1, C_LCDON, value);
    t3(x + w + 3, y + 1, C_LABEL, label);
}

static void draw_main(void)
{
    int x = MAIN_X, y = MAIN_Y, i, k, v, pos, kx, ms, h;
    char t[16];

    if (window(x, y, MAIN_W, MAIN_H, "AFTERGLOW", 1)) quit = 1;

    /* LCD: state, clock, mini spectrum */
    well(x + 6, y + 14, 94, 40);
    if (playing && !paused) tri_right(x + 10, y + 18, 9, C_LCDON);
    else if (paused) { if (frame % 40 < 26) { rect(x + 10, y + 18, 2, 8, C_LCDON); rect(x + 13, y + 18, 2, 8, C_LCDON); } }
    else rect(x + 10, y + 19, 7, 7, C_LCDON);
    ms = opt.remain && playing ? song_len - elapsed : elapsed;
    if (!playing || (paused && frame % 60 >= 40)) clock(x + 40, y + 17, 9, 17, 2, 0, 0, C_LCDOFF, C_LCDOFF);
    else clock(x + 40, y + 17, 9, 17, 2, ms, opt.remain, C_LCDON, C_LCDOFF);
    if (clicked(x + 6, y + 14, 94, 22)) opt.remain = !opt.remain;
    for (i = 0; i < 16; i++)
    {
        v = spec[i * 2] > spec[i * 2 + 1] ? spec[i * 2] : spec[i * 2 + 1];
        h = v * 12 / 256;
        for (k = 0; k < 12; k += 2) rect(x + 10 + i * 5, y + 50 - k, 4, 1, k < h ? R_SPEC + k * 31 / 11 : C_LCDOFF);
    }
    if (clicked(x + 6, y + 37, 94, 17)) opt.vis = (opt.vis + 1) % VIS_COUNT;

    /* title marquee and readouts */
    marquee(x + 104, y + 14, 126);
    fmt_num(t, playing ? ph.bpm : 0, 3);
    readout(x + 104, y + 29, 15, t, "BPM");
    fmt_num(t, playing ? ph.speed : 0, 2);
    readout(x + 139, y + 29, 11, t, "SPD");
    t3(x + 172, y + 30, C_LABEL, "MONO");
    led(x + 189, y + 31, playing);
    t3(x + 199, y + 30, C_LCDOFF, "STEREO");

    /* volume */
    t3(x + 104, y + 41, C_LABEL, "VOL");
    kx = x + 120 + opt.vol * 100 / 64;
    well(x + 120, y + 42, 106, 3);
    for (i = 0; i < opt.vol * 100 / 64; i += 2) rect(x + 120 + i, y + 42, 1, 3, R_SPEC + i * 31 / 100);
    bevel(kx - 3, y + 39, 9, 9, drag == 1, C_KNOB);
    rect(kx, y + 41, 3, 1, C_LO); rect(kx, y + 43, 3, 1, C_LO); rect(kx, y + 45, 3, 1, C_LO);
    if (mouse_hit && inside(x + 116, y + 38, 116, 11)) drag = 1;
    if (drag == 1) set_volume((mouse_x - x - 120) * 64 / 100);

    /* seek bar */
    well(x + 6, y + 58, 224, 6);
    pos = playing && song_len > 0 ? elapsed * 210 / song_len : 0;
    if (drag == 2) pos = clampi(mouse_x - x - 13, 0, 210);
    for (i = 0; i < pos; i++) rect(x + 7 + i, y + 59, 1, 4, R_GLOW + 4 + (i * 7 / 211) + (i == pos - 1 ? 4 : 0));
    bevel(x + 6 + clampi(pos, 0, 210), y + 56, 14, 10, drag == 2, C_KNOB);
    rect(x + 12 + clampi(pos, 0, 210), y + 59, 2, 4, C_LO);
    if (mouse_hit && inside(x + 4, y + 55, 228, 12) && playing) drag = 2;
    if (drag == 2)
    {
        strcpy(t, "SEEK ");
        fmt_time(t + 5, pos * song_len / 210);
        strcpy(note_text, t);
        note_until = now + 300;
    }

    /* transport */
    k = y + 70;
    if (button(x + 6, k, 22, 16, flash[0])) prev_track();
    i = btn_down; rect(x + 12 + i, k + 4 + i, 2, 8, C_LABEL); tri_left(x + 15 + i, k + 4 + i, 8, C_LABEL);
    if (button(x + 29, k, 22, 16, flash[1] || (playing && !paused))) play(playing ? cur : sel);
    i = btn_down; tri_right(x + 37 + i, k + 3 + i, 9, playing && !paused ? C_LED : C_LABEL);
    if (button(x + 52, k, 22, 16, flash[2] || paused)) pause_toggle();
    i = btn_down; rect(x + 59 + i, k + 4 + i, 3, 8, paused ? C_LED : C_LABEL); rect(x + 64 + i, k + 4 + i, 3, 8, paused ? C_LED : C_LABEL);
    if (button(x + 75, k, 22, 16, flash[3])) stop();
    i = btn_down; rect(x + 82 + i, k + 4 + i, 8, 8, C_LABEL);
    if (button(x + 98, k, 22, 16, flash[4])) play(next_track(1));
    i = btn_down; tri_right(x + 104 + i, k + 4 + i, 8, C_LABEL); rect(x + 109 + i, k + 4 + i, 2, 8, C_LABEL);
    if (button(x + 124, k, 18, 16, flash[5])) { scan_songs(); notify("PLAYLIST RELOADED"); }
    i = btn_down;
    for (v = 0; v < 4; v++) rect(x + 130 + i - v, k + 4 + i + v, 1 + v * 2, 1, C_LABEL);
    rect(x + 127 + i, k + 10 + i, 7, 2, C_LABEL);

    /* toggles */
    if (button(x + 146, k, 26, 7, 0)) opt.shuffle = !opt.shuffle;
    led(x + 149, k + 2, opt.shuffle);
    t3(x + 156 + btn_down, k + 1 + btn_down, C_LABEL, "SHUF");
    if (button(x + 146, k + 9, 26, 7, 0)) opt.repeat = (opt.repeat + 1) % 3;
    led(x + 149, k + 11, opt.repeat != REP_OFF);
    t3(x + 156 + btn_down, k + 10 + btn_down, C_LABEL, opt.repeat == REP_ONE ? "REP1" : "REP");
    if (button(x + 175, k, 26, 7, 0)) { opt.skin = (opt.skin + 1) % SKINS; skin_apply(); notify(skin_names[opt.skin]); }
    t3(x + 179 + btn_down, k + 1 + btn_down, C_LABEL, "SKIN");
    if (button(x + 175, k + 9, 26, 7, 0)) fs = 1;
    t3(x + 179 + btn_down, k + 10 + btn_down, C_LABEL, "FULL");

    /* badge: a little power LED that blinks on the bar */
    rect(x + 205, k, 25, 16, C_LO);
    rect(x + 206, k + 1, 23, 14, C_FACE2);
    t3(x + 212, k + 3, C_LABEL, "C93");
    rect(x + 208, k + 10, 3, 3, playing && bar_beat > 128 ? C_RED : beat > 60 ? C_LED : C_LEDOFF);
    t3(x + 213, k + 9, C_LABEL, "HIFI");

    t3(x + 7, y + 92, C_LABEL, "Z X C V B  TAB VIS  F FULL  K SKIN  T TIME");
}

/* ------------------------------------------------------------------------------------------ mixer */

static const char *wave_tags[22] =
{
    "SIN", "CLP", "HSN", "SQR", "PUL", "TRI", "RMP", "SAW", "RSW", "BRK", "TAN", "EXP", "FLD", "WHS", "ORG", "VOX",
    "RNG", "LFO", "WRP", "FSW", "DET", "PD"
};
static const char *wave_tag(int w) { return w >= 0 && w < 22 ? wave_tags[w] : w == 50 ? "NOI" : w == 51 ? "PNK" : w == 52 ? "GSN" : "MIX"; }

static void draw_mixer(void)
{
    int x = MIX_X, y = MIX_Y, c, sx, lit, pk, seg, mute, solo_cnt = 0, total = 0;
    char t[8];
    if (window(x, y, MIX_W, MIX_H, "CHANNEL MIXER", 0)) quit = 1;
    for (c = 0; c < PH_CHANNELS; c++) if (!ph.ch[c].mute) solo_cnt++;
    for (c = 0; c < PH_CHANNELS; c++)
    {
        sx = x + 7 + c * 25;
        mute = ph.ch[c].mute;
        if (button(sx, y + 14, 22, 9, 0)) mute_toggle(c, 0);
        if (mouse_rhit && inside(sx, y + 14, 22, 76)) mute_toggle(c, 1);
        fmt_num(t, c + 1, 1);
        led(sx + 3 + btn_down, y + 17 + btn_down, !mute);
        t3(sx + 13 + btn_down, y + 16 + btn_down, mute ? C_RED : C_LABEL, t);
        well(sx + 4, y + 27, 14, 40);
        lit = level[c] * 13 / 256;
        pk = lpeak[c] * 13 / 256;
        for (seg = 0; seg < 13; seg++)
            rect(sx + 5, y + 63 - seg * 3, 12, 2, seg < lit ? R_SPEC + seg * 31 / 12 : seg == pk && pk > 0 ? C_LCDHI : C_LCDOFF);
        total += level[c];
        if (playing && ph.ch[c].inst) { fmt_note(t, ph.ch[c].note + 1); t3(sx + 5, y + 71, mute ? C_LCDOFF : C_LABEL, t); }
        else t3(sx + 5, y + 71, C_LCDOFF, "---");
        if (playing) t3(sx + 5, y + 78, level[c] > 0 && !mute ? C_LABEL : C_LCDOFF, wave_tag(ph.ch[c].v_wave));
    }
    /* master */
    sx = x + 210;
    t3(sx + 1, y + 16, C_LABEL, "MIX");
    well(sx + 2, y + 27, 18, 40);
    lit = clampi(total / 3, 0, 256) * 13 / 256;
    for (seg = 0; seg < 13; seg++) rect(sx + 3, y + 63 - seg * 3, 16, 2, seg < lit ? R_SPEC + seg * 31 / 12 : C_LCDOFF);
    fmt_num(t, opt.vol * 100 / 64, 1);
    strcat(t, "%");
    t3(sx + 11 - w3(t) / 2, y + 71, C_LABEL, t);
    t3(sx + 3, y + 78, solo_cnt == 1 ? C_RED : C_LCDOFF, "SOLO");
}

/* ------------------------------------------------------------------------------------------ playlist */

static int total_len(void)
{
    int i, t = 0;
    for (i = 0; i < ntracks; i++) if (tracks[i].len > 0) t += tracks[i].len;
    return t;
}

static void draw_playlist(void)
{
    int x = PL_X, y = PL_Y, i, n, ry, lx = x + 6, lw = 204, c, th, ty, bars;
    char t[40], u[12];
    if (window(x, y, PL_W, PL_H, "PLAYLIST", 0)) quit = 1;
    well(lx, y + 14, lw, PL_ROWS * 8 + 2);
    if (sel < top) top = sel;
    if (sel >= top + PL_ROWS) top = sel - PL_ROWS + 1;
    top = clampi(top, 0, ntracks > PL_ROWS ? ntracks - PL_ROWS : 0);
    if (!ntracks) t5(lx + 8, y + 24, C_LCDON, "NO SONGS IN PHOSPHOR/SONGS");
    for (n = 0; n < PL_ROWS; n++)
    {
        i = top + n;
        if (i >= ntracks) break;
        ry = y + 15 + n * 8;
        if (i == sel) rect(lx, ry, lw, 8, C_SEL);
        c = i == sel ? C_SELTXT : i == cur ? C_LCDHI : C_LCDON;
        if (tracks[i].len < 0) c = C_LCDOFF;
        if (i == cur && playing)
        {
            for (bars = 0; bars < 3; bars++)
            {
                int bh = paused ? 2 : 1 + (level[bars * 2] + level[bars * 2 + 1]) * 5 / 512;
                rect(lx + 9 + bars * 3, ry + 7 - clampi(bh, 1, 6), 2, clampi(bh, 1, 6), C_LCDHI);
            }
        }
        else
        {
            fmt_num(u, i + 1, 1);
            strcat(u, ".");
            t5(lx + 20 - w5(u), ry + 1, c, u);
        }
        strcpy(t, tracks[i].title);
        t[23] = 0;
        t5(lx + 24, ry + 1, c, t);
        fmt_time(u, tracks[i].len);
        t5(lx + lw - 2 - w5(u), ry + 1, c, u);
        if (clicked(lx, ry, lw, 8))
        {
            if (click_row == i && now - click_ms < 400) play(i);
            sel = i;
            click_row = i;
            click_ms = now;
        }
    }
    /* scroll bar */
    well(x + 213, y + 14, 8, PL_ROWS * 8 + 2);
    th = ntracks > PL_ROWS ? clampi(PL_ROWS * PL_ROWS * 8 / ntracks, 10, PL_ROWS * 8) : PL_ROWS * 8;
    ty = ntracks > PL_ROWS ? top * (PL_ROWS * 8 - th) / (ntracks - PL_ROWS) : 0;
    bevel(x + 213, y + 15 + ty, 8, th, drag == 3, C_KNOB);
    if (mouse_hit && inside(x + 213, y + 14, 8, PL_ROWS * 8 + 2) && ntracks > PL_ROWS) drag = 3;
    if (drag == 3 && ntracks > PL_ROWS) top = clampi((mouse_y - y - 15 - th / 2) * (ntracks - PL_ROWS) / (PL_ROWS * 8 - th + 1), 0, ntracks - PL_ROWS);

    /* footer */
    fmt_num(t, ntracks, 1);
    strcat(t, ntracks == 1 ? " TRACK  " : " TRACKS  ");
    fmt_time(t + strlen(t), total_len());
    strcat(t, "   CPU ");
    fmt_num(t + strlen(t), cpu_pct, 1);
    strcat(t, "%");
    t3(x + 7, y + 172, C_LABEL, t);
    if (cur >= 0)
    {
        strcpy(t, "TRACK ");
        fmt_num(t + 6, cur + 1, 1);
        strcat(t, "/");
        fmt_num(t + strlen(t), ntracks, 1);
        t3(x + PL_W - 8 - w3(t), y + 172, C_LABEL, t);
    }
    if (button(x + 6, y + 180, 50, 9, 0)) play(sel);
    t3(x + 15 + btn_down, y + 182 + btn_down, C_LABEL, "PLAY SEL");
    if (button(x + 59, y + 180, 50, 9, 0)) { sel = cur >= 0 ? cur : 0; }
    t3(x + 66 + btn_down, y + 182 + btn_down, C_LABEL, "SHOW CUR");
    t3(x + 116, y + 182, C_LABEL, "DOUBLE CLICK PLAYS");
}

/* ------------------------------------------------------------------------------------------ visualisers */

static int wave_at(int w, int p)
{
    int t;
    p &= 255;
    switch (w)
    {
        case 3: case 10: return p < 128 ? 110 : -110;
        case 4: return p < 64 ? 110 : -110;
        case 5: case 6: case 12: t = p < 128 ? p * 2 - 128 : 383 - p * 2; return t > 127 ? 127 : t;
        case 7: case 9: case 19: return p - 128;
        case 8: return 127 - p;
        case 2: t = sn[p]; return t > 0 ? t : 0;
        case 1: t = sn[p]; return t > 90 ? 90 : t < -90 ? -90 : t;
        case 17: case 50: case 51: case 52: return rand() % 220 - 110;
    }
    return sn[p];
}

static void vspan(int x, int y0, int y1, int c)
{
    unsigned char *p;
    int t;
    if (y0 > y1) { t = y0; y0 = y1; y1 = t; }
    p = vram + y0 * SW + x;
    for (; y0 <= y1; y0++, p += SW) *p = (unsigned char)c;
}

static void vis_spectrum(int x, int y, int w, int h)
{
    int i, bw = w / 32, k, segs = h / 3, lit, py;
    for (i = 0; i < 32; i++)
    {
        lit = spec[i] * segs / 256;
        for (k = 0; k < segs; k++)
            rect(x + i * bw + 1, y + h - 2 - k * 3, bw - 2, 2, k < lit ? R_SPEC + k * 31 / (segs - 1) : C_LCDOFF);
        py = peak[i] * segs / 256;
        if (py > 1) rect(x + i * bw + 1, y + h - 2 - py * 3, bw - 2, 1, C_LCDHI);
    }
}

/* summed waveform with phosphor persistence: the last three frames fade behind the live trace */
static void vis_scope(int x, int y, int w, int h)
{
    int c, i, s, n = 0, mid = y + h / 2, lvl[PH_CHANNELS], step[PH_CHANNELS], ph0, a, b;
    for (c = 0; c < PH_CHANNELS; c++)
    {
        lvl[c] = playing ? ph_level(&ph.ch[c], now) : 0;
        step[c] = (ph.ch[c].v_hz / 50 + 1) * 256 / w;
        if (lvl[c] > 0) n++;
    }
    memmove(trail[2], trail[1], sizeof(trail[0]));
    memmove(trail[1], trail[0], sizeof(trail[0]));
    ph0 = (int)(now * 3);
    for (i = 0; i < w && i < 460; i++)
    {
        s = 0;
        for (c = 0; c < PH_CHANNELS; c++) if (lvl[c] > 0) s += wave_at(ph.ch[c].v_wave, ph0 + i * step[c]) * lvl[c] / 256;
        s = n ? s * 3 / (n + 2) * 200 / agc_l : 0;
        trail[0][i] = (short)clampi(mid - s * (h / 2) / 100, y, y + h - 1);
    }
    rect(x, mid, w, 1, R_GLOW + 3);
    for (i = 0; i < w; i += 16) rect(x + i, y, 1, h, R_GLOW + 1);
    for (a = 2; a >= 0; a--)
        for (i = 1; i < w && i < 460; i++)
        {
            b = a == 0 ? 15 : a == 1 ? 9 : 5;
            vspan(x + i, trail[a][i - 1], trail[a][i], R_GLOW + b);
        }
}

/* the module-player view: the rows going by, the playing one in the bar */
static void vis_tracker(int x, int y, int w, int h)
{
    int r, c, row, ry, pat, cx, cw = (w - 14) / 8, lv;
    unsigned char *cell;
    char t[16], u[8];
    if (!playing) return;
    pat = ph.pattern;
    rect(x, y + 17, w, 7, C_SEL);
    for (r = -2; r <= 2; r++)
    {
        row = ph.row + r;
        ry = y + 18 + r * 7;
        if (row < 0 || row >= song.plen[pat]) continue;
        fmt_hex(t, row, 2);
        t3(x + 2, ry, r == 0 ? C_SELTXT : C_LCDOFF + (row % 4 == 0 ? 2 : 0), t);
        for (c = 0; c < PH_CHANNELS; c++)
        {
            cell = ph_cell(&song, pat, row, c);
            cx = x + 13 + c * cw;
            fmt_note(t, cell[0]);
            strcat(t, " ");
            if (cell[1]) fmt_hex(u, cell[1], 2); else strcpy(u, "..");
            strcat(t, u);
            if (cell[3]) { u[0] = ' '; u[1] = (char)cell[3]; fmt_hex(u + 2, cell[4], 2); strcat(t, u); }
            t3(cx, ry, r == 0 ? (ph.ch[c].mute ? C_RED : C_SELTXT) : cell[0] ? C_LCDON : C_LCDOFF, t);
        }
    }
    for (c = 0; c < PH_CHANNELS; c++)
    {
        lv = level[c] * (cw - 4) / 256;
        rect(x + 13 + c * cw, y + h - 1, lv, 1, R_SPEC + clampi(lv, 0, 31));
    }
}

static void dial(int x, int y, int w, int h, int v, const char *label)
{
    int cx = x + w / 2, cy = y + h + 14, r = h + 8, a, i, r0, ex, ey;
    well(x, y, w, h);
    for (i = 0; i <= 10; i++)
    {
        a = -36 + i * 72 / 10;
        r0 = i % 5 == 0 ? r - 7 : r - 4;
        c93_line(UI, cx + isin(a) * r0 / 127, cy - icos(a) * r0 / 127, cx + isin(a) * r / 127, cy - icos(a) * r / 127, i >= 8 ? C_RED : C_LCDON);
    }
    for (i = 0; i < 8; i++)
    {
        a = 22 + i * 2;
        c93_plot(UI, cx + isin(a) * (r - 1) / 127, cy - icos(a) * (r - 1) / 127, C_RED);
    }
    t3(cx - w3(label) / 2, y + h / 2 + 4, C_LCDON, label);
    t3(x + 3, y + 2, C_LCDON, "-20");
    t3(x + w - 10, y + 2, C_RED, "+3");
    a = -36 + v * 72 / 256;
    ex = cx + isin(a) * (r - 2) / 127;
    ey = cy - icos(a) * (r - 2) / 127;
    c93_line(UI, cx, y + h - 1, ex, ey, C_LCDHI);
    c93_line(UI, cx + 1, y + h - 1, ex + 1, ey, C_LCDHI);
    rect(cx - 3, y + h - 3, 7, 3, C_LO);
}

static void vis_vu(int x, int y, int w, int h)
{
    int lo = clampi(bass / 2, 0, 256), hi = 0, c;
    char t[32], u[8];
    for (c = 0; c < PH_CHANNELS; c++) if (ph.ch[c].v_hz >= 250 || ph.ch[c].v_wave >= 50 || ph.ch[c].v_wave == 17) hi += level[c];
    hi = clampi(hi / 2, 0, 256);
    needle[0] += (lo - needle[0]) / 3;
    needle[1] += (hi - needle[1]) / 3;
    dial(x + 4, y + 2, 140, h - 4, needle[0], "LOW");
    dial(x + w - 144, y + 2, 140, h - 4, needle[1], "HIGH");
    c = x + 160;
    big(c, y + 4, 1, C_LCDON, "ORDER");
    fmt_hex(u, playing ? ph.order : 0, 2); strcpy(t, u); strcat(t, "/"); fmt_hex(u, song.order_count, 2); strcat(t, u);
    big(c + 60, y + 4, 1, C_LCDHI, t);
    big(c, y + 14, 1, C_LCDON, "ROW");
    fmt_hex(t, playing ? ph.row : 0, 2);
    big(c + 60, y + 14, 1, C_LCDHI, t);
    big(c, y + 24, 1, C_LCDON, "PATTERN");
    fmt_hex(t, playing ? ph.pattern : 0, 2);
    big(c + 60, y + 24, 1, C_LCDHI, t);
    big(c, y + 34, 1, C_LCDON, "TEMPO");
    fmt_num(t, playing ? ph.bpm : 0, 3);
    strcat(t, "/");
    fmt_num(t + strlen(t), playing ? ph.speed : 0, 1);
    big(c + 60, y + 34, 1, C_LCDHI, t);
}

/* no signal: the snow of an untuned set */
static void vis_static(int x, int y, int w, int h)
{
    int i, j;
    unsigned char *p;
    for (j = 0; j < h; j += 2)
    {
        p = vram + (y + j) * SW + x;
        for (i = 0; i < w; i += 2) if ((rand() & 7) == 0) p[i] = (unsigned char)(R_GLOW + 1 + (rand() & 3));
    }
    t5(x + w / 2 - 51, y + h / 2 - 3, C_LCDON, "NO SIGNAL - PRESS X");
}

static const char *vis_names[VIS_COUNT] = { "SPECTRUM", "SCOPE", "TRACKER", "VU" };

static void draw_vis(void)
{
    int x = VZ_X, y = VZ_Y, i, tx;
    if (window(x, y, VZ_W, VZ_H, "VISUALIZER", 0)) quit = 1;
    tx = x + 10;
    for (i = 0; i < VIS_COUNT; i++)
    {
        if (button(tx, y + 2, w3(vis_names[i]) + 6, 9, opt.vis == i)) opt.vis = i;
        t3(tx + 3 + btn_down, y + 4 + btn_down, opt.vis == i ? C_TTXT : C_LABEL, vis_names[i]);
        tx += w3(vis_names[i]) + 9;
    }
    if (button(x + VZ_W - 42, y + 2, 26, 9, 0)) fs = 1;
    t3(x + VZ_W - 38 + btn_down, y + 4 + btn_down, C_LABEL, "FULL");
    well(x + 6, y + 14, VZ_W - 12, VZ_H - 20);
    if (!playing && opt.vis != VIS_VU) vis_static(x + 6, y + 14, VZ_W - 12, VZ_H - 20);
    else if (opt.vis == VIS_SPECTRUM) vis_spectrum(x + 8, y + 15, VZ_W - 16, VZ_H - 22);
    else if (opt.vis == VIS_SCOPE) vis_scope(x + 6, y + 14, VZ_W - 12, VZ_H - 20);
    else if (opt.vis == VIS_TRACKER) vis_tracker(x + 7, y + 15, VZ_W - 14, VZ_H - 22);
    else vis_vu(x + 6, y + 14, VZ_W - 12, VZ_H - 20);
    if (mouse_hit && inside(x + 6, y + 14, VZ_W - 12, VZ_H - 20))
    {
        if (now - click_ms < 400 && click_row == -2) fs = 1;
        click_row = -2;
        click_ms = now;
    }
}

/* ------------------------------------------------------------------------------------------ full screen */

static int scroll_x;
static const char scroll_msg[] =
    "AFTERGLOW VISION ... EIGHT CHANNELS OF XSOUND, ONE PALETTE AND A LOT OF LOVE ... "
    "GREETINGS TO EVERY TRACKER KID WHO EVER STAYED UP TOO LATE, TO THE DEMOSCENE, "
    "AND TO YOU FOR LISTENING ... TAB CHANGES THE EFFECT, ESC TAKES YOU BACK ...      ";

static void stars_init(void)
{
    int i;
    for (i = 0; i < 160; i++) { stars[i][0] = rand() % 960 - 480; stars[i][1] = rand() % 540 - 270; stars[i][2] = 1 + rand() % 255; }
}

static void draw_stars(void)
{
    int i, sx, sy, z, speed = 2 + energy / 40 + beat / 40, c;
    for (i = 0; i < 160; i++)
    {
        stars[i][2] -= speed;
        if (stars[i][2] < 1) { stars[i][0] = rand() % 960 - 480; stars[i][1] = rand() % 540 - 270; stars[i][2] = 255; }
        z = stars[i][2];
        sx = SW / 2 + stars[i][0] * 64 / z;
        sy = SH / 2 + stars[i][1] * 64 / z;
        if (sx < 0 || sx >= SW || sy < 0 || sy >= SH) { stars[i][2] = 0; continue; }
        c = R_STAR + 15 - z * 15 / 256;
        rect(sx, sy, z < 70 ? 2 : 1, z < 70 ? 2 : 1, c);
    }
}

static void draw_fullscreen(void)
{
    int i, x, y, h, cx = SW / 2, len, tw, c, a;
    char t[48], ch[2];

    if (opt.fsmode == FS_COPPER) draw_stars();

    /* track title and clock */
    if (cur >= 0)
    {
        strcpy(t, tracks[cur].title);
        big(14, 14, 2, C_BLACK, t);
        big(12, 12, 2, R_LOGO + (frame / 2 & 31), t);
        if (tracks[cur].author[0]) { strcpy(t, "BY "); strcat(t, tracks[cur].author); big(12, 30, 1, C_LCDHI, t); }
    }
    clock(SW - 88, 12, 12, 21, 3, opt.remain ? song_len - elapsed : elapsed, opt.remain, C_LCDHI, C_NONE);

    /* "now playing" card for the first seconds of a track */
    if (playing && now - track_ms < 4000 && cur >= 0)
    {
        a = (int)(now - track_ms);
        strcpy(t, tracks[cur].title);
        tw = strlen(t) * 24;
        x = cx - tw / 2;
        y = 92 + (a < 400 ? (400 - a) * 60 / 400 : 0);
        big(cx - 33, y - 16, 1, C_SELTXT, "NOW PLAYING");
        big(x + 3, y + 3, 4, C_BLACK, t);
        big(x, y, 4, C_SELTXT, t);
    }

    /* mirrored spectrum from the centre out */
    for (i = 0; i < 32; i++)
    {
        h = spec[i] * 70 / 256 + beat / 64;
        c = R_SPEC + clampi(spec[i] * 31 / 256, 0, 31);
        rect(cx + i * 7 + 1, SH - 4 - h, 6, h, c);
        rect(cx - (i + 1) * 7, SH - 4 - h, 6, h, c);
        h = peak[i] * 70 / 256;
        if (h > 4) { rect(cx + i * 7 + 1, SH - 6 - h, 6, 1, C_SELTXT); rect(cx - (i + 1) * 7, SH - 6 - h, 6, 1, C_SELTXT); }
    }

    /* sine scroller */
    len = strlen(scroll_msg);
    scroll_x = (scroll_x + 2 + energy / 128) % (len * 18);
    ch[1] = 0;
    for (i = 0; i < len; i++)
    {
        x = SW + i * 18 - scroll_x;
        if (x < -18) x += len * 18;
        if (x >= SW || x < -18) continue;
        y = 168 + isin(x + frame * 3) * (14 + bass / 32) / 127;
        ch[0] = scroll_msg[i];
        big(x + 2, y + 2, 3, C_BLACK, ch);
        big(x, y, 3, R_LOGO + ((x / 6 + frame) & 31), ch);
    }

    t3(SW - 4 - w3(opt.fsmode == FS_PLASMA ? "PLASMA" : "COPPER"), SH - 9, C_LCDOFF, opt.fsmode == FS_PLASMA ? "PLASMA" : "COPPER");
    if (mouse_hit) fs = 0;
}

/* ------------------------------------------------------------------------------------------ intro */

/* the tube warming up: a dot, a line, then the picture opening from the middle */
static void draw_intro(void)
{
    int t = frame, h, w;
    if (t >= 44) { intro = 0; return; }
    if (t < 12)
    {
        rect(0, 0, SW, SH, C_BLACK);
        w = t < 4 ? 2 : (t - 3) * SW / 8;
        rect(SW / 2 - w / 2, SH / 2 - 1, w, 2, R_STAR + 15);
        rect(SW / 2 - 2, SH / 2 - 2, 4, 4, R_STAR + 15);
        return;
    }
    h = (t - 12) * SH / 32;
    rect(0, 0, SW, SH / 2 - h / 2, C_BLACK);
    rect(0, SH / 2 + h / 2, SW, SH - (SH / 2 + h / 2), C_BLACK);
    rect(0, SH / 2 - h / 2, SW, 1, R_STAR + 15);
    rect(0, SH / 2 + h / 2 - 1, SW, 1, R_STAR + 15);
}

/* ------------------------------------------------------------------------------------------ frame */

static void keys_tick(void)
{
    int c;
    for (c = 0; c < 8; c++) if (flash[c]) flash[c]--;
    if (pressed(KEY_ESC)) { if (fs) fs = 0; else quit = 1; }
    if (pressed('Z')) { prev_track(); flash[0] = 6; }
    if (pressed('X')) { play(playing ? cur : sel); flash[1] = 6; }
    if (pressed('C') || pressed(KEY_SPACE)) { pause_toggle(); flash[2] = 6; }
    if (pressed('V')) { stop(); flash[3] = 6; }
    if (pressed('B')) { play(next_track(1)); flash[4] = 6; }
    if (pressed('F')) fs = !fs;
    if (pressed(KEY_TAB))
    {
        if (fs) opt.fsmode = (opt.fsmode + 1) % FS_COUNT;
        else opt.vis = (opt.vis + 1) % VIS_COUNT;
    }
    if (pressed('S')) { opt.shuffle = !opt.shuffle; notify(opt.shuffle ? "SHUFFLE ON" : "SHUFFLE OFF"); }
    if (pressed('R')) { opt.repeat = (opt.repeat + 1) % 3; notify(opt.repeat == REP_OFF ? "REPEAT OFF" : opt.repeat == REP_ALL ? "REPEAT ALL" : "REPEAT ONE"); }
    if (pressed('T')) opt.remain = !opt.remain;
    if (pressed('K')) { opt.skin = (opt.skin + 1) % SKINS; skin_apply(); notify(skin_names[opt.skin]); }
    if (hit(KEY_UP)) sel = clampi(sel - 1, 0, ntracks - 1);
    if (hit(KEY_DOWN)) sel = clampi(sel + 1, 0, ntracks - 1);
    if (hit(KEY_PGUP)) sel = clampi(sel - PL_ROWS, 0, ntracks - 1);
    if (hit(KEY_PGDN)) sel = clampi(sel + PL_ROWS, 0, ntracks - 1);
    if (pressed(KEY_HOME)) sel = 0;
    if (pressed(KEY_END)) sel = ntracks - 1;
    if (pressed(KEY_ENTER)) play(sel);
    if (hit(KEY_LEFT)) seek(elapsed - 5000);
    if (hit(KEY_RIGHT)) seek(elapsed + 5000);
    if (hit(KEY_MINUS)) set_volume(opt.vol - 2);
    if (hit(KEY_PLUS)) set_volume(opt.vol + 2);
    for (c = 0; c < 8; c++) if (pressed('1' + c)) mute_toggle(c, hold[KEY_SHIFT] != 0);
}

static void tick(int dt)
{
    if (!(mouse_b & 1)) { if (drag == 2) seek(clampi(mouse_x - MAIN_X - 13, 0, 210) * song_len / 210); drag = 0; }
    if (!intro) keys_tick();
    if (playing && !paused)
    {
        elapsed += dt;
        /* the song stopped at its end, or (a song that jumps back on itself) one pass is over */
        if (ph.state == PH_STOPPED || elapsed > song_len + 1500)
        {
            int n = next_track(0);
            if (n < 0) stop(); else play(n);
        }
    }
    if (fs == 2 && idle_ms == 0) fs = 0;                         /* the screensaver ends on any input */
    idle_ms += dt;
    if (playing && !paused && !fs && idle_ms > 60000) fs = 2;     /* screensaver */
}

static void draw(void)
{
    vram = c93_video_page(UI);
    c93_clear(UI, 0);
    analyse();
    palette_anim();
    backdrop();
    if (fs && !was_fs) track_ms = now;               /* the "now playing" card greets every visit */
    was_fs = fs;
    if (fs) draw_fullscreen();
    else
    {
        draw_main();
        draw_mixer();
        draw_playlist();
        draw_vis();
    }
    if (intro) draw_intro();
}

static void opt_load(void)
{
    memset(&opt, 0, sizeof(opt));
    if (c93_file_exists(OPTFILE) && c93_file_size(OPTFILE) == sizeof(opt)) c93_load_file(OPTFILE, &opt);
    if (opt.magic != OPT_MAGIC)
    {
        memset(&opt, 0, sizeof(opt));
        opt.magic = OPT_MAGIC;
        opt.vol = 48;
        opt.repeat = REP_ALL;
    }
    opt.skin = clampi(opt.skin, 0, SKINS - 1);
    opt.vol = clampi(opt.vol, 0, 64);
    opt.repeat = clampi(opt.repeat, 0, 2);
    opt.vis = clampi(opt.vis, 0, VIS_COUNT - 1);
    opt.fsmode = clampi(opt.fsmode, 0, FS_COUNT - 1);
    opt.file[27] = 0;
}

int main(void)
{
    unsigned int next, t;
    int i, first = 0, dt, busy = 0, n = 0;

    c93_set_video_pages(2);
    c93_set_buffer_mode(0);                         /* frames are presented by us: no tearing */
    srand(c93_millis() | 1);
    sin_init();
    make_font(font3, 3, 5, gx_glyph3);
    make_font(font5, 5, 7, gx_glyph5);
    opt_load();
    skin_apply();
    plasma = (unsigned char *)malloc(SW * SH);
    plasma_render();
    stars_init();
    ph_init();
    ph_song_init(&song);
    ph_song_init(&scan);
    scan_songs();
    for (i = 0; i < ntracks; i++) if (!strcmp(tracks[i].file, opt.file)) first = i;
    sel = first;

    /* the power-up cue of the jingle pack while the tube warms up */
    if (ph_load(&scan, SONGDIR "jingle_pack.phs")) { ph.loop = 0; ph.master = opt.vol; ph_play(&scan, 17 + 2 * 2); }

    now = last_ms = next = c93_millis();
    for (;;)
    {
        frame++;
        t = c93_millis();
        now = t;
        dt = (int)(t - last_ms);
        last_ms = t;
        in_poll();
        ph_update();
        if (intro && frame == 44 && ntracks) play(first);
        tick(dt);
        if (quit) break;
        draw();
        ph_update();
        c93_present(3);
        busy += (int)(c93_millis() - t);              /* frame work, as a share of the 16.7 ms a frame has */
        if (++n == 60) { cpu_pct = busy * 100 / 1000; busy = n = 0; }

        next += frame % 3 == 0 ? 16 : 17;           /* ~60 frames per second (16, 17, 17 ms) */
        if ((int)(c93_millis() - next) > 100) next = c93_millis();
        while ((int)(next - c93_millis()) > 0) ph_update();
    }

    ph_stop();
    c93_save_file(OPTFILE, &opt, sizeof(opt));
    c93_set_video_pages(1);
    c93_set_buffer_mode(0xFF);
    return 0;
}
