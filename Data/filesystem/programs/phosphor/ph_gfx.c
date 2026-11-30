/*
 * PHOSPHOR graphics: two bitmap fonts drawn natively by the video hardware (built in memory at start),
 * six palette themes with animated entries, panels, meters and the wordmark.
 */

#include "../../lib/pixfont.h"

unsigned char *gx_vram;
static unsigned char gx_font3[6 + 96 + 95 * 5], gx_font5[6 + 96 + 95 * 7];
static int gx_flash_v;

const char *gx_theme_names[GX_THEMES] = { "SPECTRAL", "P1 GREEN", "P3 AMBER", "ICE", "VAPOR", "PAPER" };

/* Per theme: the K_NAMED_COUNT named colours, then meter ramp (3 stops), logo cycle (4 stops), glow (2 stops) */
#define GX_TC (K_NAMED_COUNT + 9)
static const unsigned char gx_themes[GX_THEMES][GX_TC][3] =
{
    {   /* SPECTRAL */
        {8,10,20}, {12,15,28}, {18,23,42}, {26,34,62}, {14,18,34}, {22,27,50}, {40,52,94}, {92,124,208},
        {214,224,255}, {112,128,176}, {46,56,92}, {255,255,255}, {120,230,255}, {255,120,216}, {154,255,120},
        {255,176,72}, {255,222,140}, {52,88,224}, {255,255,255}, {38,44,98}, {48,30,80}, {28,36,64},
        {255,76,108}, {76,255,154}, {255,196,76}, {0,0,0}, {3,4,9},
        {16,96,128}, {64,240,192}, {255,80,144},
        {64,224,255}, {160,96,255}, {255,80,192}, {255,192,80},
        {14,26,52}, {150,240,255}
    },
    {   /* P1 GREEN */
        {1,8,3}, {2,12,5}, {4,22,9}, {7,34,14}, {2,14,6}, {4,22,9}, {12,60,24}, {48,160,72},
        {140,255,156}, {52,156,76}, {14,52,24}, {216,255,216}, {176,255,184}, {80,216,108}, {108,240,132},
        {156,255,96}, {124,224,128}, {44,140,64}, {232,255,232}, {12,48,22}, {16,64,28}, {6,36,14},
        {224,255,96}, {96,255,128}, {192,255,112}, {0,0,0}, {0,4,1},
        {8,48,16}, {48,192,80}, {192,255,192},
        {60,255,120}, {20,140,50}, {180,255,190}, {90,220,110},
        {4,30,10}, {160,255,176}
    },
    {   /* P3 AMBER */
        {10,5,0}, {16,8,1}, {28,15,2}, {42,23,4}, {18,9,1}, {28,15,2}, {76,42,6}, {176,104,16},
        {255,184,48}, {160,104,20}, {64,36,6}, {255,224,160}, {255,208,96}, {224,144,32}, {255,168,40},
        {255,200,112}, {240,176,72}, {144,80,8}, {255,240,192}, {56,32,4}, {72,38,4}, {38,20,2},
        {255,112,32}, {255,208,80}, {255,192,64}, {0,0,0}, {4,2,0},
        {48,24,2}, {192,112,16}, {255,224,144},
        {255,176,32}, {160,80,8}, {255,232,160}, {255,128,16},
        {30,14,2}, {255,214,120}
    },
    {   /* ICE */
        {4,6,10}, {7,10,16}, {14,20,30}, {22,32,46}, {10,14,22}, {16,22,34}, {42,58,80}, {128,168,208},
        {228,240,255}, {124,144,168}, {38,50,68}, {255,255,255}, {255,255,255}, {168,200,255}, {184,232,240},
        {208,224,255}, {160,192,224}, {80,120,168}, {255,255,255}, {28,40,60}, {32,48,72}, {20,28,42},
        {255,128,144}, {144,255,208}, {255,224,144}, {0,0,0}, {2,3,5},
        {24,48,80}, {96,176,224}, {255,255,255},
        {200,230,255}, {90,140,200}, {255,255,255}, {140,200,240},
        {12,20,34}, {220,240,255}
    },
    {   /* VAPOR */
        {18,6,28}, {24,9,36}, {36,14,52}, {50,20,72}, {26,8,40}, {36,12,54}, {90,34,122}, {255,110,199},
        {255,230,248}, {176,120,200}, {74,34,94}, {255,255,255}, {110,246,255}, {255,110,199}, {255,224,110},
        {184,140,255}, {224,200,255}, {192,60,156}, {255,255,255}, {64,24,88}, {72,20,90}, {46,16,64},
        {255,80,128}, {110,255,200}, {255,208,110}, {0,0,0}, {8,2,12},
        {48,16,96}, {96,192,255}, {255,110,199},
        {110,246,255}, {255,110,199}, {184,140,255}, {255,224,110},
        {30,10,50}, {255,180,240}
    },
    {   /* PAPER */
        {216,212,196}, {208,204,186}, {196,192,172}, {180,174,152}, {204,200,182}, {192,188,168}, {140,134,112}, {64,58,44},
        {32,28,20}, {112,106,88}, {168,162,140}, {0,0,0}, {16,48,96}, {128,32,64}, {32,96,48},
        {144,80,0}, {96,64,16}, {48,44,32}, {240,236,224}, {176,184,200}, {232,200,144}, {200,196,176},
        {192,32,48}, {32,128,64}, {176,112,0}, {0,0,0}, {160,156,136},
        {144,160,128}, {64,112,64}, {192,32,48},
        {32,32,32}, {96,64,32}, {32,64,96}, {128,32,48},
        {176,170,150}, {16,16,16}
    },
};

static int gx_mix(int a, int b, int t) { return a + (b - a) * t / 256; }

static void gx_set(unsigned char *pal, int i, int r, int g, int b)
{
    pal[i * 3] = (unsigned char)r;
    pal[i * 3 + 1] = (unsigned char)g;
    pal[i * 3 + 2] = (unsigned char)b;
}

/* count entries from base blending through n stops (cyclic: back to the first) */
static void gx_grad(unsigned char *pal, int base, int count, const unsigned char (*stops)[3], int n, int cyclic)
{
    int i, seg, t, a, b, pos, span = cyclic ? n : n - 1;
    for (i = 0; i < count; i++)
    {
        pos = i * span * 256 / (cyclic ? count : count - 1);
        seg = pos / 256;
        t = pos % 256;
        a = seg % n;
        b = (seg + 1) % n;
        if (!cyclic && seg >= n - 1) { a = b = n - 1; t = 0; }
        gx_set(pal, base + i, gx_mix(stops[a][0], stops[b][0], t), gx_mix(stops[a][1], stops[b][1], t), gx_mix(stops[a][2], stops[b][2], t));
    }
}

void gx_palette(void)
{
    unsigned char *pal = c93_palette(PAGE);
    const unsigned char (*t)[3] = gx_themes[iclamp(opt.theme, 0, GX_THEMES - 1)];
    int i;
    for (i = 0; i < 256; i++) gx_set(pal, i, t[K_BG][0], t[K_BG][1], t[K_BG][2]);
    for (i = 0; i < K_NAMED_COUNT; i++) gx_set(pal, i, t[i][0], t[i][1], t[i][2]);
    gx_grad(pal, K_RAMP, 32, t + K_NAMED_COUNT, 3, 0);
    gx_grad(pal, K_LOGO, 32, t + K_NAMED_COUNT + 3, 4, 1);
    gx_grad(pal, K_GLOW, 16, t + K_NAMED_COUNT + 7, 2, 0);
}

void gx_flash(int amount) { if (amount > gx_flash_v) gx_flash_v = amount; }

/* Per frame: the logo colours rotate, the play row flashes on each row, the edit row turns red while recording */
void gx_palette_anim(void)
{
    unsigned char *pal = c93_palette(PAGE);
    const unsigned char (*t)[3] = gx_themes[iclamp(opt.theme, 0, GX_THEMES - 1)];
    int i, k, ph = frame / 2;
    unsigned char tmp[96];
    gx_grad(pal, K_LOGO, 32, t + K_NAMED_COUNT + 3, 4, 1);
    memcpy(tmp, pal + K_LOGO * 3, 96);
    for (i = 0; i < 32; i++)
    {
        k = (i + ph) & 31;
        pal[(K_LOGO + i) * 3] = tmp[k * 3];
        pal[(K_LOGO + i) * 3 + 1] = tmp[k * 3 + 1];
        pal[(K_LOGO + i) * 3 + 2] = tmp[k * 3 + 2];
    }
    k = gx_flash_v;
    gx_set(pal, K_PLAYROW, gx_mix(t[K_PLAYROW][0], t[K_EDGE2][0], k), gx_mix(t[K_PLAYROW][1], t[K_EDGE2][1], k),
           gx_mix(t[K_PLAYROW][2], t[K_EDGE2][2], k));
    gx_flash_v = gx_flash_v * 3 / 4;
    k = edit_mode ? 80 + (frame % 60 < 30 ? 24 : 0) : 0;
    gx_set(pal, K_EDITROW, gx_mix(t[K_EDITROW][0], t[K_RED][0], k), gx_mix(t[K_EDITROW][1], t[K_RED][1], k),
           gx_mix(t[K_EDITROW][2], t[K_RED][2], k));
}

static void gx_make_font(unsigned char *f, int w, int h, const unsigned char *rows)
{
    int i;
    f[0] = 1; f[1] = (unsigned char)w; f[2] = (unsigned char)h; f[3] = (unsigned char)w; f[4] = (unsigned char)h; f[5] = 0;
    for (i = 0; i < 96; i++) f[6 + i] = (unsigned char)w;
    memcpy(f + 6 + 96, rows, 95 * h);
}

void gx_init(void)
{
    gx_vram = c93_video_page(PAGE);
    gx_make_font(gx_font3, 3, 5, gx_glyph3);
    gx_make_font(gx_font5, 5, 7, gx_glyph5);
    gx_palette();
}

/* ------------------------------------------------------------------------------------------ primitives */

void gx_rect(int x, int y, int w, int h, int c)
{
    if (w > 0 && h > 0) c93_fill_rect(PAGE, x, y, w, h, c);
}

void gx_frame(int x, int y, int w, int h, int c)
{
    gx_rect(x, y, w, 1, c);
    gx_rect(x, y + h - 1, w, 1, c);
    gx_rect(x, y, 1, h, c);
    gx_rect(x + w - 1, y, 1, h, c);
}

void gx_pixel(int x, int y, int c)
{
    if (x >= 0 && x < SCR_W && y >= 0 && y < SCR_H) gx_vram[y * SCR_W + x] = (unsigned char)c;
}

int gx_text3(int x, int y, int c, const char *s) { return c93_text(PAGE, gx_font3, x, y, c, s, 0, C93_TEXT_MONOSPACE, 0, 0); }
int gx_text5(int x, int y, int c, const char *s) { return c93_text(PAGE, gx_font5, x, y, c, s, 0, C93_TEXT_MONOSPACE, 0, 0); }
int gx_w3(const char *s) { int n = strlen(s); return n ? n * 4 - 1 : 0; }
int gx_w5(const char *s) { int n = strlen(s); return n ? n * 6 - 1 : 0; }
void gx_text5c(int cx, int y, int c, const char *s) { gx_text5(cx - gx_w5(s) / 2, y, c, s); }
void gx_text5s(int x, int y, int c, const char *s) { gx_text5(x + 1, y + 1, K_SHADOW, s); gx_text5(x, y, c, s); }

/* A panel: body, a hairline edge with bright corner ticks, and a title tab */
void gx_panel(int x, int y, int w, int h, const char *title)
{
    int tw;
    gx_rect(x, y, w, h, K_PANEL);
    gx_frame(x, y, w, h, K_EDGE);
    gx_rect(x, y, 3, 1, K_EDGE2);
    gx_rect(x, y, 1, 3, K_EDGE2);
    gx_rect(x + w - 3, y + h - 1, 3, 1, K_EDGE2);
    gx_rect(x + w - 1, y + h - 3, 1, 3, K_EDGE2);
    if (title && title[0])
    {
        tw = gx_w3(title);
        gx_rect(x + 4, y - 3, tw + 5, 7, K_PANEL2);
        gx_rect(x + 4, y - 3, 1, 7, K_EDGE2);
        gx_text3(x + 7, y - 2, K_DIM, title);
    }
}

void gx_meter(int x, int y, int w, int h, int level)
{
    int segs = w / 3, lit = level * segs / 256, i;
    for (i = 0; i < segs; i++)
        gx_rect(x + i * 3, y, 2, h, i < lit ? K_RAMP + i * 31 / (segs > 1 ? segs - 1 : 1) : K_FAINT);
}

/* PHOSPHOR in the 5x7 font: pixel blocks with a scanline gap, colours cycling through K_LOGO */
static const char gx_logo_text[] = "PHOSPHOR";

int gx_logo_w(int scale) { return 8 * 6 * scale - scale; }

void gx_logo(int x, int y, int scale, int phase)
{
    int i, row, col, start, bits, gap = scale >= 3 ? 1 : 0, sh = scale / 3 + 1;
    const unsigned char *g;
    for (i = 0; gx_logo_text[i]; i++)
    {
        g = gx_glyph5 + (gx_logo_text[i] - 33) * 7;
        for (row = 0; row < 7; row++)
        {
            bits = g[row] >> 3;
            col = 0;
            while (col < 5)
            {
                if (!(bits & (16 >> col))) { col++; continue; }
                start = col;
                while (col < 5 && (bits & (16 >> col))) col++;
                gx_rect(x + (i * 6 + start) * scale + sh, y + row * scale + sh, (col - start) * scale, scale - gap, K_SHADOW);
                gx_rect(x + (i * 6 + start) * scale, y + row * scale, (col - start) * scale, scale - gap, K_LOGO + ((row * 3 + i * 2 + phase) & 31));
            }
        }
    }
}

/* ------------------------------------------------------------------------------------------ formatting */

void fmt_hex(char *o, int v, int digits)
{
    static const char hx[] = "0123456789ABCDEF";
    int i;
    for (i = digits - 1; i >= 0; i--) { o[i] = hx[v & 15]; v >>= 4; }
    o[digits] = 0;
}

void fmt_dec(char *o, int v, int digits)
{
    char t[12];
    int n = 0, neg = v < 0, i;
    if (neg) v = -v;
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v > 0);
    while (n < digits) t[n++] = '0';
    if (neg) *o++ = '-';
    for (i = 0; i < n; i++) o[i] = t[n - 1 - i];
    o[n] = 0;
}

void fmt_note(char *o, int note)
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
