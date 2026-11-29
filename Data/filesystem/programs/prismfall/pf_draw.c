/*
 * PRISMFALL drawing: themes/palette, blocks, boards, HUD, backgrounds and effects.
 * Everything is redrawn every frame on page 0; costs are kept to a few hundred fill calls.
 */

/* ------------------------------------------------------------------------------------------ palette layout */

#define PAL_HUE      16     /* 13 slots x 6 shades: 16..93 */
#define HUE_SHADES   6
enum { SH_BASE, SH_LIGHT, SH_HI, SH_DARK, SH_DEEP, SH_GLOW };
#define SLOT_GARBAGE 8
#define SLOT_GEM     9      /* 9 bomb, 10 laser, 11 slow, 12 gold */
#define SLOT_COUNT   13
#define PAL_BG       96     /* 32-step background ramp */
#define PAL_SPARK    128    /* 16: dark accent -> white hot */
#define PAL_GLOW     144    /* 16: background -> accent */
#define PAL_STAR     160    /* 16: background -> white */
#define PAL_DANGER   176    /* 8: background -> red */
#define PAL_RAINBOW  184    /* 16 cycling hues */
#define PAL_FIELD    200    /* field fill */
#define PAL_FIELD_GRID 201
#define PAL_FIELD_EDGE 202
#define PAL_GLOW2    204    /* 16: background -> accent2 */
#define PAL_PLASMA   224    /* 32 cycling entries for the plasma background */

#define DRB_FLASH    1      /* dr_block flags */
#define DRB_DIM      2
#define DRB_GHOST    4
#define DRB_FAINT    8

/* Per theme: 8 hue slots in spectrum order (red orange yellow green cyan blue purple pink, see eng_piece_color), then bg top, bg bottom, accent, accent2, panel, text, field */
static const unsigned char dr_themes[8][15][3] =
{
    {   /* NEON */
        {255,50,90},{255,140,30},{255,225,40},{60,255,120},{40,230,255},{50,110,255},{200,70,255},{255,80,220},
        {8,2,24},{30,10,60},{0,230,255},{255,60,200},{18,8,40},{235,235,255},{6,3,16}
    },
    {   /* ARCADE */
        {240,0,0},{240,160,0},{240,240,0},{0,240,0},{0,240,240},{0,0,240},{160,0,240},{240,240,240},
        {0,0,0},{20,20,50},{255,200,0},{255,40,40},{16,16,32},{255,255,255},{0,0,0}
    },
    {   /* HANDHELD: four greens */
        {48,98,48},{155,188,15},{139,172,15},{139,172,15},{155,188,15},{15,56,15},{48,98,48},{139,172,15},
        {155,188,15},{139,172,15},{15,56,15},{48,98,48},{139,172,15},{15,56,15},{155,188,15}
    },
    {   /* PASTEL */
        {245,165,175},{250,200,150},{250,235,150},{170,235,180},{150,225,240},{160,180,245},{205,170,240},{245,175,225},
        {60,50,80},{110,90,130},{255,190,220},{160,220,255},{70,60,95},{255,250,255},{45,38,62}
    },
    {   /* MONO */
        {185,185,185},{245,245,245},{200,200,200},{215,215,215},{230,230,230},{155,155,155},{170,170,170},{140,140,140},
        {0,0,0},{30,30,30},{255,255,255},{160,160,160},{20,20,20},{255,255,255},{8,8,8}
    },
    {   /* SYNTHWAVE */
        {255,70,90},{255,130,60},{255,210,70},{120,255,140},{0,255,240},{110,90,255},{255,60,200},{220,120,255},
        {20,0,40},{90,10,80},{255,40,180},{255,170,40},{30,6,50},{255,230,250},{12,0,26}
    },
    {   /* OCEAN */
        {255,120,140},{255,180,110},{240,230,160},{80,230,190},{90,230,255},{40,120,230},{120,140,255},{180,200,255},
        {0,20,45},{0,70,110},{70,220,255},{120,255,210},{6,30,60},{220,245,255},{0,12,30}
    },
    {   /* INFERNO */
        {220,30,30},{255,120,0},{255,200,40},{255,160,60},{255,230,120},{180,60,20},{255,90,40},{255,255,200},
        {20,0,0},{70,10,0},{255,120,0},{255,220,60},{40,8,4},{255,240,220},{12,2,0}
    },
};
enum { TH_BGTOP = 8, TH_BGBOT, TH_ACCENT, TH_ACCENT2, TH_PANEL, TH_TEXT, TH_FIELD };

static int dr_mix(int a, int b, int t, int n) { return a + (b - a) * t / n; }

static void dr_rgb(int idx, int r, int g, int b) { c93_set_color(PAGE, idx, iclamp(r, 0, 255), iclamp(g, 0, 255), iclamp(b, 0, 255)); }

static void dr_ramp(int idx, int n, const unsigned char *a, const unsigned char *b)
{
    for (int i = 0; i < n; i++)
        dr_rgb(idx + i, dr_mix(a[0], b[0], i, n - 1), dr_mix(a[1], b[1], i, n - 1), dr_mix(a[2], b[2], i, n - 1));
}

static void dr_hue_slot(int slot, int r, int g, int b, const unsigned char *bg)
{
    int i = PAL_HUE + slot * HUE_SHADES;
    dr_rgb(i + SH_BASE, r, g, b);
    dr_rgb(i + SH_LIGHT, r + (255 - r) * 2 / 5, g + (255 - g) * 2 / 5, b + (255 - b) * 2 / 5);
    dr_rgb(i + SH_HI, r + (255 - r) * 4 / 5, g + (255 - g) * 4 / 5, b + (255 - b) * 4 / 5);
    dr_rgb(i + SH_DARK, r * 3 / 5, g * 3 / 5, b * 3 / 5);
    dr_rgb(i + SH_DEEP, r / 3, g / 3, b / 3);
    dr_rgb(i + SH_GLOW, (r + bg[0] * 2) / 3, (g + bg[1] * 2) / 3, (b + bg[2] * 2) / 3);
}

/* Integer hue wheel: h 0..359 -> rgb at full saturation/value */
static void dr_hue(int h, int *r, int *g, int *b)
{
    int x = (h % 60) * 255 / 60, s = h / 60;
    *r = s == 0 || s == 5 ? 255 : s == 1 ? 255 - x : s == 4 ? x : 0;
    *g = s == 0 ? x : s <= 2 ? 255 : s == 3 ? 255 - x : 0;
    *b = s <= 1 ? 0 : s == 2 ? x : s <= 4 ? 255 : 255 - x;
}

static const unsigned char dr_white[3] = { 255, 255, 255 };
static int dr_handheld;

void dr_palette(void)
{
    const unsigned char (*t)[3] = dr_themes[iclamp(cfg.theme, 0, 7)];
    const unsigned char *bg = t[TH_FIELD];
    dr_handheld = cfg.theme == 2;
    c93_set_color(PAGE, 0, 0, 0, 0);
    dr_rgb(COL_BLACK, dr_handheld ? 15 : 0, dr_handheld ? 40 : 0, dr_handheld ? 15 : 0);
    if (dr_handheld) c93_set_color(PAGE, COL_WHITE, 15, 56, 15);   /* handheld: the strongest ink is the darkest */ else c93_set_color(PAGE, COL_WHITE, 255, 255, 255);
    dr_rgb(COL_TEXT, t[TH_TEXT][0], t[TH_TEXT][1], t[TH_TEXT][2]);
    dr_rgb(COL_DIM, (t[TH_TEXT][0] + t[TH_PANEL][0]) / 2, (t[TH_TEXT][1] + t[TH_PANEL][1]) / 2, (t[TH_TEXT][2] + t[TH_PANEL][2]) / 2);
    dr_rgb(COL_ACCENT, t[TH_ACCENT][0], t[TH_ACCENT][1], t[TH_ACCENT][2]);
    dr_rgb(COL_ACCENT2, t[TH_ACCENT2][0], t[TH_ACCENT2][1], t[TH_ACCENT2][2]);
    if (dr_handheld) { dr_rgb(COL_GOOD, 15, 56, 15); dr_rgb(COL_BAD, 48, 98, 48); }
    else { dr_rgb(COL_GOOD, 90, 255, 130); dr_rgb(COL_BAD, 255, 70, 70); }
    dr_rgb(COL_PANEL, t[TH_PANEL][0], t[TH_PANEL][1], t[TH_PANEL][2]);
    dr_rgb(COL_PANEL_EDGE, (t[TH_ACCENT][0] + t[TH_PANEL][0]) / 2, (t[TH_ACCENT][1] + t[TH_PANEL][1]) / 2, (t[TH_ACCENT][2] + t[TH_PANEL][2]) / 2);
    dr_rgb(COL_PANEL_HI, t[TH_ACCENT][0], t[TH_ACCENT][1], t[TH_ACCENT][2]);

    for (int s = 0; s < 8; s++) dr_hue_slot(s, t[s][0], t[s][1], t[s][2], bg);
    if (dr_handheld)
    {
        for (int s = SLOT_GARBAGE; s < SLOT_COUNT; s++) dr_hue_slot(s, 48, 98, 48, bg);
    }
    else
    {
        dr_hue_slot(SLOT_GARBAGE, 120, 120, 135, bg);
        dr_hue_slot(SLOT_GEM + 0, 255, 60, 40, bg);      /* bomb */
        dr_hue_slot(SLOT_GEM + 1, 60, 240, 255, bg);     /* laser */
        dr_hue_slot(SLOT_GEM + 2, 170, 110, 255, bg);    /* slow */
        dr_hue_slot(SLOT_GEM + 3, 255, 200, 40, bg);     /* gold */
    }
    if (cfg.theme == 4) for (int s = SLOT_GEM; s < SLOT_COUNT; s++) dr_hue_slot(s, 250, 250, 250, bg);

    dr_ramp(PAL_BG, 32, t[TH_BGTOP], t[TH_BGBOT]);
    unsigned char dark[3];
    dark[0] = (unsigned char)(t[TH_ACCENT][0] / 3); dark[1] = (unsigned char)(t[TH_ACCENT][1] / 3); dark[2] = (unsigned char)(t[TH_ACCENT][2] / 3);
    dr_ramp(PAL_SPARK, 8, dark, t[TH_ACCENT]);
    dr_ramp(PAL_SPARK + 8, 8, t[TH_ACCENT], dr_white);
    dr_ramp(PAL_GLOW, 16, t[TH_BGBOT], t[TH_ACCENT]);
    dr_ramp(PAL_GLOW2, 16, t[TH_BGBOT], t[TH_ACCENT2]);
    dr_ramp(PAL_STAR, 16, t[TH_BGTOP], dr_handheld ? t[0] : dr_white);
    unsigned char red[3];
    red[0] = dr_handheld ? 15 : 255; red[1] = dr_handheld ? 56 : 30; red[2] = dr_handheld ? 15 : 40;
    dr_ramp(PAL_DANGER, 8, t[TH_FIELD], red);
    dr_rgb(PAL_FIELD, bg[0], bg[1], bg[2]);
    dr_rgb(PAL_FIELD_GRID, bg[0] + (t[TH_ACCENT][0] - bg[0]) / 7, bg[1] + (t[TH_ACCENT][1] - bg[1]) / 7, bg[2] + (t[TH_ACCENT][2] - bg[2]) / 7);
    dr_rgb(PAL_FIELD_EDGE, t[TH_ACCENT][0], t[TH_ACCENT][1], t[TH_ACCENT][2]);
    dr_rgb(PAL_FIELD_EDGE + 1, t[TH_ACCENT2][0], t[TH_ACCENT2][1], t[TH_ACCENT2][2]);
}

/* Per-frame palette animation: rainbow and plasma rotate, a few writes only */
static void dr_palette_cycle(void)
{
    int r, g, b;
    for (int i = 0; i < 16; i++)
    {
        dr_hue((i * 22 + frame * 3) % 360, &r, &g, &b);
        if (dr_handheld) { int l = (r + g + b) / 3; r = 48 + l / 3; g = 98 + l / 3; b = 30; }
        else if (cfg.theme == 4) { int l = 120 + (r + g + b) / 6; r = g = b = l; }
        else { r = (r + 255) / 2; g = (g + 255) / 2; b = (b + 255) / 2; }
        dr_rgb(PAL_RAINBOW + i, r, g, b);
    }
    if (cfg.background == 2)
    {
        const unsigned char (*t)[3] = dr_themes[iclamp(cfg.theme, 0, 7)];
        for (int i = 0; i < 32; i++)
        {
            int k = (i * 8 + frame * 2) & 255;
            int w = k < 128 ? k : 255 - k;                  /* triangle 0..127 */
            int a = t[TH_ACCENT][0], a2 = t[TH_ACCENT2][0];
            dr_rgb(PAL_PLASMA + i, (t[TH_BGTOP][0] * 3 + dr_mix(a, a2, w, 127)) / 5,
                   (t[TH_BGTOP][1] * 3 + dr_mix(t[TH_ACCENT][1], t[TH_ACCENT2][1], w, 127)) / 5,
                   (t[TH_BGTOP][2] * 3 + dr_mix(t[TH_ACCENT][2], t[TH_ACCENT2][2], w, 127)) / 5);
        }
    }
}

/* Darkens everything but the named UI colors (pause / results backdrop); dr_palette restores */
void dr_dim(int keep256)
{
    unsigned char *p = c93_palette(PAGE);
    for (int i = COL_NAMED_COUNT * 3; i < 768; i++) p[i] = (unsigned char)(p[i] * keep256 >> 8);
}

/* ------------------------------------------------------------------------------------------ text */

static unsigned char dr_font_s[2048], dr_font_m[2048], dr_font_l[2560];
static int dr_fonts_ok;

static const unsigned char *dr_font(int scale)
{
    if (!dr_fonts_ok) return 0;
    return scale == 1 ? dr_font_s : scale == 2 ? dr_font_m : scale == 3 ? dr_font_l : 0;
}

int dr_text_w(int scale, const char *s)
{
    const unsigned char *f = dr_font(scale);
    return f ? c93_text_width_font(f, s) - 1 : c93_text_width(s, scale);
}

int dr_text_h(int scale)
{
    const unsigned char *f = dr_font(scale);
    return f ? c93_font_height(f) : 7 * scale;
}

void dr_text(int x, int y, int scale, int color, const char *s)
{
    const unsigned char *f = dr_font(scale);
    if (f) c93_text(PAGE, f, x, y, color, s, 480, 0, 0, 0);
    else c93_draw_text(PAGE, x, y, scale, color, s);
}

void dr_text_center(int y, int scale, int color, const char *s) { dr_text((SCR_W - dr_text_w(scale, s)) / 2, y, scale, color, s); }

void dr_text_shadow(int x, int y, int scale, int color, const char *s)
{
    const unsigned char *f = dr_font(scale);
    if (f) { c93_text(PAGE, f, x, y, color, s, 480, C93_TEXT_OUTLINE, dr_handheld ? COL_PANEL : COL_BLACK, 0xFF); return; }
    int d = scale / 3 + 1;
    c93_draw_text(PAGE, x + d, y + d, scale, COL_BLACK, s);
    c93_draw_text(PAGE, x, y, scale, color, s);
}

void dr_text_cx(int cx, int y, int scale, int color, const char *s) { dr_text_shadow(cx - dr_text_w(scale, s) / 2, y, scale, color, s); }

/* Big blocky title: one cycling hue per letter, letters bob on a wave */
void dr_rainbow_title(int y, int scale, const char *s, int wave)
{
    int x = (SCR_W - c93_text_width(s, scale)) / 2, d = scale / 3 + 1;
    char one[2];
    one[1] = 0;
    for (int i = 0; s[i]; i++, x += 6 * scale)
    {
        int ph = (frame * 4 + i * 40) & 255;
        int dy = wave ? (ph < 128 ? ph : 255 - ph) * scale / 128 - scale / 2 : 0;
        one[0] = s[i];
        c93_draw_text(PAGE, x + d, y + dy + d, scale, COL_BLACK, one);
        c93_draw_text(PAGE, x, y + dy, scale, PAL_RAINBOW + ((i * 2 + 16) & 15), one);
    }
}

void dr_panel(int x, int y, int w, int h)
{
    c93_fill_round_rect(PAGE, x - 1, y - 1, w + 2, h + 2, COL_PANEL_EDGE, 4);
    c93_fill_round_rect(PAGE, x, y, w, h, COL_PANEL, 3);
    c93_fill_rect(PAGE, x + 4, y, w - 8, 1, COL_PANEL_HI);
}

/* ------------------------------------------------------------------------------------------ blocks */

static int dr_cell_slot(int v)
{
    v &= 0x7F;
    if (v >= CELL_GEM_BOMB && v <= CELL_GEM_GOLD) return SLOT_GEM + v - CELL_GEM_BOMB;
    if (v == CELL_GARBAGE) return SLOT_GARBAGE;
    return eng_piece_color(v - 1) & 7;
}

static void dr_gem_icon(int x, int y, int s, int gem)
{
    int c = s / 2, k = s / 4 > 1 ? s / 4 : 1;
    switch (gem)
    {
        case 0: c93_fill_ellipse(PAGE, x + c, y + c + 1, k + 1, k + 1, COL_BLACK);                /* bomb + fuse spark */
                c93_fill_rect(PAGE, x + c + 1, y + 1, 1, 2, PAL_SPARK + 15 - (frame / 3) % 6); break;
        case 1: c93_fill_rect(PAGE, x + 1, y + c, s - 2, 1, COL_WHITE);                         /* laser beam */
                c93_fill_rect(PAGE, x + c, y + 1, 1, s - 2, COL_WHITE); break;
        case 2: c93_fill_rect(PAGE, x + c - k, y + 2, k * 2 + 1, 1, COL_WHITE);                  /* hourglass */
                c93_fill_rect(PAGE, x + c - k, y + s - 3, k * 2 + 1, 1, COL_WHITE);
                c93_line(PAGE, x + c - k, y + 2, x + c + k, y + s - 3, COL_WHITE);
                c93_line(PAGE, x + c + k, y + 2, x + c - k, y + s - 3, COL_WHITE); break;
        default: c93_fill_rect(PAGE, x + c - k, y + c, k * 2 + 1, 1, COL_WHITE);                 /* star */
                c93_fill_rect(PAGE, x + c, y + c - k, 1, k * 2 + 1, COL_WHITE);
                c93_plot(PAGE, x + c - 1, y + c - 1, COL_WHITE); c93_plot(PAGE, x + c + 1, y + c + 1, COL_WHITE); break;
    }
}

void dr_block(int x, int y, int s, int slot, int style, int flags)
{
    int b = PAL_HUE + slot * HUE_SHADES;
    if (flags & DRB_FLASH) { c93_fill_rect(PAGE, x, y, s, s, COL_WHITE); return; }
    if (flags & DRB_GHOST)
    {
        if (game.r_ghost == 1) c93_rect(PAGE, x, y, s, s, b + SH_DARK);
        else if (game.r_ghost == 2) { c93_fill_rect(PAGE, x, y, s, s, b + SH_DEEP); c93_rect(PAGE, x, y, s, s, b + SH_DARK); }
        else { c93_fill_rect(PAGE, x, y, s, s, b + SH_GLOW); c93_rect(PAGE, x, y, s, s, b + ((frame >> 3) & 1 ? SH_BASE : SH_DARK)); }
        return;
    }
    if (flags & DRB_FAINT) { c93_rect(PAGE, x, y, s, s, b + SH_DEEP); return; }
    if (flags & DRB_DIM) { c93_fill_rect(PAGE, x, y, s, s, b + SH_DEEP); c93_fill_rect(PAGE, x + 1, y + 1, s - 2, 1, b + SH_DARK); return; }
    if (s < 4) { c93_fill_rect(PAGE, x, y, s, s, b); return; }
    switch (style)
    {
        case 0:     /* GLOSSY: dark rim, body, light upper half, specular dot */
            c93_fill_rect(PAGE, x, y, s, s, b + SH_DARK);
            c93_fill_rect(PAGE, x + 1, y + 1, s - 2, s - 2, b + SH_BASE);
            c93_fill_rect(PAGE, x + 1, y + 1, s - 2, (s - 2) / 3, b + SH_LIGHT);
            c93_fill_rect(PAGE, x + 2, y + 2, 2, 1, b + SH_HI);
            break;
        case 1:     /* FLAT */
            c93_fill_rect(PAGE, x, y, s - 1, s - 1, b + SH_BASE);
            break;
        case 2:     /* BEVEL */
            c93_fill_rect(PAGE, x, y, s, s, b + SH_BASE);
            c93_fill_rect(PAGE, x, y, s, 1, b + SH_HI);
            c93_fill_rect(PAGE, x, y + 1, 1, s - 1, b + SH_LIGHT);
            c93_fill_rect(PAGE, x + 1, y + s - 1, s - 1, 1, b + SH_DEEP);
            c93_fill_rect(PAGE, x + s - 1, y + 1, 1, s - 2, b + SH_DARK);
            break;
        case 3:     /* OUTLINE: neon tube */
            c93_fill_rect(PAGE, x, y, s, s, b + SH_DEEP);
            c93_rect(PAGE, x, y, s, s, b + SH_BASE);
            c93_fill_rect(PAGE, x + 2, y + 2, s - 4, s - 4, b + SH_GLOW);
            break;
        case 4:     /* RETRO: 8-bit tile with a shine corner */
            c93_fill_rect(PAGE, x, y, s - 1, s - 1, b + SH_BASE);
            c93_fill_rect(PAGE, x + 2, y + 2, s - 5, s - 5, b + SH_HI);
            c93_fill_rect(PAGE, x + 3, y + 3, s - 6, s - 6, b + SH_BASE);
            c93_plot(PAGE, x, y, COL_WHITE);
            break;
        default:    /* GEM: faceted jewel */
            c93_fill_rect(PAGE, x, y, s, s, b + SH_DEEP);
            c93_fill_round_rect(PAGE, x, y, s, s, b + SH_DARK, s / 3);
            c93_fill_rect(PAGE, x + s / 4, y + 1, s / 2, s - 2, b + SH_BASE);
            c93_fill_rect(PAGE, x + 1, y + s / 4, s - 2, s / 2, b + SH_BASE);
            c93_fill_rect(PAGE, x + s / 4, y + s / 4, s / 3, s / 3, b + SH_HI);
            break;
    }
    if (slot >= SLOT_GEM) dr_gem_icon(x, y, s, slot - SLOT_GEM);
}

/* Piece in a preview box, centered on its own cells */
void dr_piece_preview(int cx, int cy, int piece, int size)
{
    if (piece < 0 || piece >= PC_COUNT) return;
    int xs[MAX_CELLS], ys[MAX_CELLS];
    int n = eng_piece_cells(piece, eng_spawn_preview_rot(piece), xs, ys);
    int x0 = 99, x1 = -99, y0 = 99, y1 = -99;
    for (int i = 0; i < n; i++)
    {
        if (xs[i] < x0) x0 = xs[i];
        if (xs[i] > x1) x1 = xs[i];
        if (ys[i] < y0) y0 = ys[i];
        if (ys[i] > y1) y1 = ys[i];
    }
    int ox = cx - (x1 - x0 + 1) * size / 2, oy = cy - (y1 - y0 + 1) * size / 2;
    int slot = eng_piece_color(piece) & 7;
    for (int i = 0; i < n; i++)
        dr_block(ox + (xs[i] - x0) * size, oy + (ys[i] - y0) * size, size, slot, cfg.block_style, 0);
}

/* ------------------------------------------------------------------------------------------ effects */

#define MAX_PARTS  220
#define MAX_POPS   10
#define MAX_STREAK 8
#define MAX_RINGS  8
#define MAX_ORBS   6

typedef struct { int x, y, vx, vy, life, color, size; } DrPart;
typedef struct { char text[24]; int x, y, life, scale, color, rainbow; } DrPop;
typedef struct { int x, y0, y1, w, life, slot; } DrStreak;
typedef struct { int x, y, r, life, color; } DrRing;
typedef struct { int x0, y0, x1, y1, t, rows; } DrOrb;

static DrPart dr_parts[MAX_PARTS];
static DrPop dr_pops[MAX_POPS];
static DrStreak dr_streaks[MAX_STREAK];
static DrRing dr_rings[MAX_RINGS];
static DrOrb dr_orbs[MAX_ORBS];
static int dr_next_part, dr_next_pop;
static int dr_shake, dr_sx, dr_sy;
static int dr_flash[MAX_PLAYERS], dr_lvflash, dr_garb_flash[MAX_PLAYERS];
static int dr_count_val = -1, dr_count_t;
static int dr_over_t;
static int dr_confetti;

/* Board layout, recomputed each frame */
static int dr_bx[MAX_PLAYERS], dr_by[MAX_PLAYERS], dr_cs[MAX_PLAYERS];

static void dr_spark(int x, int y, int vx, int vy, int life, int color, int size)
{
    if (cfg.particles == 0) return;
    if (cfg.particles == 1 && (dr_next_part & 1)) { dr_next_part++; return; }   /* LOW: every other spark */
    DrPart *p = &dr_parts[dr_next_part];
    dr_next_part = (dr_next_part + 1) % MAX_PARTS;
    p->x = x << 8; p->y = y << 8; p->vx = vx; p->vy = vy; p->life = life; p->color = color; p->size = size;
}

static void dr_burst(int x, int y, int color, int n, int power)
{
    for (int i = 0; i < n; i++)
        dr_spark(x, y, rnd(power * 2 + 1) - power, rnd(power * 2 + 1) - power * 3 / 2, 20 + rnd(25), color, 1 + rnd(3));
}

static void dr_popup(int x, int y, int scale, int color, int rainbow, const char *text)
{
    if (!cfg.popups) return;
    DrPop *p = &dr_pops[dr_next_pop];
    dr_next_pop = (dr_next_pop + 1) % MAX_POPS;
    strncpy(p->text, text, 23);
    p->text[23] = 0;
    p->x = x; p->y = y; p->life = 70; p->scale = scale; p->color = color; p->rainbow = rainbow;
}

static void dr_ring(int x, int y, int color)
{
    for (int i = 0; i < MAX_RINGS; i++)
        if (dr_rings[i].life <= 0) { dr_rings[i].x = x; dr_rings[i].y = y; dr_rings[i].r = 2; dr_rings[i].life = 24; dr_rings[i].color = color; return; }
}

static void dr_kick(int amount) { if (cfg.shake && amount > dr_shake) dr_shake = amount; }

/* Board cell -> screen center, honoring mirror/upside-down views */
static int dr_cell_x(int pl, int c) { const Player *p = &game.pl[pl]; if (cfg.mirror & 1) c = p->bw - 1 - c; return dr_bx[pl] + c * dr_cs[pl]; }
static int dr_cell_y(int pl, int r) { const Player *p = &game.pl[pl]; int v = r - BUFFER_ROWS; if (cfg.mirror & 2) v = p->vis - 1 - v; return dr_by[pl] + v * dr_cs[pl]; }

static void dr_clear_text(int lines, char *out)
{
    static const char *names[6] = { "", "SINGLE", "DOUBLE", "TRIPLE", "QUAD", "PENTA" };
    strcpy(out, lines <= 5 ? names[lines] : "MEGA");
}

void dr_effects_update(void)
{
    char buf[32];
    for (int e = 0; e < event_count; e++)
    {
        Event *ev = &events[e];
        int pl = ev->player >= 0 && ev->player < game.nplayers ? ev->player : 0;
        Player *p = &game.pl[pl];
        int cs = dr_cs[pl];
        int bcx = dr_bx[pl] + p->bw * cs / 2;           /* board center */
        int bcy = dr_by[pl] + p->vis * cs / 2;
        switch (ev->type)
        {
            case EV_HARDDROP:
            {
                int xs[MAX_CELLS], ys[MAX_CELLS], n = 0;
                if (p->piece >= 0 && p->piece < PC_COUNT) n = eng_piece_cells(p->piece, p->rot, xs, ys);
                int slot = n ? eng_piece_color(p->piece) & 7 : 0;
                for (int i = 0; i < n; i++)
                {
                    int sx = dr_cell_x(pl, ev->x + xs[i]);
                    int y1 = dr_cell_y(pl, ev->y + ys[i]), y0 = dr_cell_y(pl, ev->y + ys[i] - iclamp(ev->a, 0, 30));
                    if (y0 > y1) { int t = y0; y0 = y1; y1 = t; }
                    for (int k = 0; k < MAX_STREAK; k++)
                        if (dr_streaks[k].life <= 0)
                        {
                            DrStreak *s = &dr_streaks[k];
                            s->x = sx; s->y0 = y0; s->y1 = y1 + cs; s->w = cs; s->life = 10; s->slot = slot;
                            break;
                        }
                    dr_spark(sx + cs / 2, dr_cell_y(pl, ev->y + ys[i]) + cs, rnd(300) - 150, -rnd(200), 12, PAL_HUE + slot * HUE_SHADES + SH_HI, 1);
                }
                dr_kick(ev->a > 8 ? 3 : 2);
                break;
            }
            case EV_LOCK:
                break;
            case EV_CLEAR:
            {
                int lines = ev->a, flags = ev->b;
                /* sparks along every clearing row, in the colors of its cells */
                for (int r = 0; r < p->bh; r++)
                {
                    if (!p->clear_rows[r]) continue;
                    for (int c = 0; c < p->bw; c++)
                    {
                        int v = p->cell[r][c];
                        int col = v ? PAL_HUE + dr_cell_slot(v) * HUE_SHADES + SH_LIGHT : PAL_SPARK + 12;
                        int n = cfg.particles == 2 ? 3 : 1;
                        for (int k = 0; k < n; k++)
                            dr_spark(dr_cell_x(pl, c) + cs / 2, dr_cell_y(pl, r) + cs / 2, rnd(900) - 450, -rnd(700) - 100, 25 + rnd(30), col, 1 + rnd(3));
                    }
                }
                dr_flash[pl] = 8 + lines * 2;
                for (int k = 0; k < MAX_POPS; k++)                 /* older text on this board makes room */
                    if (dr_pops[k].life > 12 && iabs(dr_pops[k].x - bcx) < 4) dr_pops[k].life = 12;
                char line1[24];
                int big = lines >= 4 || (flags & (EVF_TSPIN | EVF_PERFECT));
                if (flags & (EVF_TSPIN | EVF_SPIN))
                {
                    strcpy(line1, flags & EVF_TSPIN ? "T-SPIN" : "SPIN");
                    if (flags & EVF_MINI) strcat(line1, " MINI");
                    if (lines > 0) { strcat(line1, " "); dr_clear_text(lines, buf); strcat(line1, buf); }
                }
                else dr_clear_text(lines, line1);
                int py = bcy - 30;
                if (line1[0]) dr_popup(bcx, py, big ? 3 : 2, big ? COL_ACCENT2 : COL_TEXT, big, line1);
                if (flags & EVF_B2B) dr_popup(bcx, py + 20, 1, COL_ACCENT, 0, "BACK-TO-BACK");
                if (ev->c >= 1)
                {
                    fmt_int(buf, ev->c, 1);
                    strcat(buf, " COMBO");
                    dr_popup(bcx, py + 32, 2, PAL_SPARK + 12, 0, buf);
                }
                if (ev->d > 0) { buf[0] = '+'; fmt_int(buf + 1, ev->d, 1); dr_popup(bcx, py + 48, 1, COL_GOOD, 0, buf); }
                if (flags & EVF_PERFECT)
                {
                    dr_popup(bcx, bcy - 60, 3, COL_WHITE, 1, "PERFECT CLEAR!");
                    for (int k = 0; k < 4; k++) dr_ring(bcx, bcy, PAL_RAINBOW + k * 4);
                    dr_confetti = 90;
                }
                dr_kick(lines >= 4 || (flags & EVF_TSPIN) ? 7 : lines >= 2 ? 3 : 1);
                break;
            }
            case EV_LEVELUP:
                dr_lvflash = 30;
                strcpy(buf, "LEVEL ");
                fmt_int(buf + 6, ev->a, 1);
                dr_popup(bcx, dr_by[pl] + 20, 2, COL_ACCENT, 1, buf);
                for (int k = 0; k < 2; k++) dr_ring(bcx, bcy, PAL_GLOW + 15);
                break;
            case EV_GARBAGE_IN:
                dr_garb_flash[pl] = 20;
                dr_kick(2 + iclamp(ev->a, 0, 6));
                break;
            case EV_ATTACK:
            {
                int to = game.nplayers > 1 ? 1 - pl : pl;
                for (int k = 0; k < MAX_ORBS; k++)
                    if (dr_orbs[k].t <= 0)
                    {
                        DrOrb *o = &dr_orbs[k];
                        o->x0 = bcx; o->y0 = bcy;
                        o->x1 = dr_bx[to] - 6; o->y1 = dr_by[to] + game.pl[to].vis * dr_cs[to] - 20;
                        o->t = 30; o->rows = ev->a;
                        break;
                    }
                break;
            }
            case EV_GEM:
            {
                int gx = dr_cell_x(pl, ev->x) + cs / 2, gy = dr_cell_y(pl, ev->y) + cs / 2;
                int slot = dr_cell_slot(ev->a);
                dr_ring(gx, gy, PAL_HUE + slot * HUE_SHADES + SH_LIGHT);
                dr_burst(gx, gy, PAL_HUE + slot * HUE_SHADES + SH_HI, 24, 700);
                static const char *gem_names[4] = { "BOOM!", "LASER!", "SLOW TIME", "GOLD!" };
                if (ev->a >= CELL_GEM_BOMB && ev->a <= CELL_GEM_GOLD) dr_popup(gx, gy - 14, 2, PAL_HUE + slot * HUE_SHADES + SH_HI, 0, gem_names[ev->a - CELL_GEM_BOMB]);
                dr_kick(ev->a == CELL_GEM_BOMB ? 6 : 3);
                break;
            }
            case EV_OVERDRIVE_ON:
                dr_popup(bcx, bcy - 40, 3, COL_ACCENT2, 1, "OVERDRIVE!");
                dr_ring(bcx, bcy, COL_ACCENT2);
                dr_kick(4);
                break;
            case EV_MISSION_DONE:
                dr_popup(bcx, bcy - 50, 2, COL_GOOD, 1, "MISSION CLEAR!");
                dr_ring(bcx, bcy, COL_GOOD);
                break;
            case EV_MISSION_NEW:
                dr_popup(bcx, bcy + 40, 1, COL_ACCENT, 0, "NEW MISSION");
                break;
            case EV_COUNTDOWN:
                dr_count_val = ev->a;
                dr_count_t = 0;
                break;
            case EV_TOPOUT:
                for (int r = BUFFER_ROWS; r < p->bh; r += 2)
                    dr_burst(bcx, dr_cell_y(pl, r), PAL_DANGER + 7, 3, 600);
                dr_kick(10);
                break;
            case EV_WIN:
                dr_confetti = 150;
                break;
            case EV_HOLD:
                dr_spark(dr_bx[pl] - 30, dr_by[pl] + 20, 0, -100, 10, PAL_SPARK + 15, 2);
                break;
        }
    }

    /* animate pools */
    for (int i = 0; i < MAX_PARTS; i++)
    {
        DrPart *p = &dr_parts[i];
        if (p->life <= 0) continue;
        p->x += p->vx; p->y += p->vy;
        p->vy += 34;
        p->vx = p->vx * 15 / 16;
        p->life--;
    }
    for (int i = 0; i < MAX_POPS; i++) if (dr_pops[i].life > 0) { dr_pops[i].life--; if (dr_pops[i].life < 40 && (dr_pops[i].life & 1)) dr_pops[i].y--; }
    for (int i = 0; i < MAX_STREAK; i++) if (dr_streaks[i].life > 0) dr_streaks[i].life--;
    for (int i = 0; i < MAX_RINGS; i++) if (dr_rings[i].life > 0) { dr_rings[i].life--; dr_rings[i].r += 3 + (24 - dr_rings[i].life) / 4; }
    for (int i = 0; i < MAX_ORBS; i++)
        if (dr_orbs[i].t > 0)
        {
            DrOrb *o = &dr_orbs[i];
            o->t--;
            int x = dr_mix(o->x1, o->x0, o->t, 30), y = dr_mix(o->y1, o->y0, o->t, 30) - (o->t * (30 - o->t)) / 4;
            dr_spark(x, y, rnd(200) - 100, rnd(200) - 100, 10, PAL_SPARK + 8 + rnd(8), 2);
            if (o->t == 0) { dr_burst(o->x1, o->y1, PAL_DANGER + 7, 16, 500); dr_ring(o->x1, o->y1, PAL_DANGER + 7); }
        }
    for (int pl = 0; pl < MAX_PLAYERS; pl++) { if (dr_flash[pl] > 0) dr_flash[pl]--; if (dr_garb_flash[pl] > 0) dr_garb_flash[pl]--; }
    if (dr_lvflash > 0) dr_lvflash--;
    if (dr_confetti > 0)
    {
        dr_confetti--;
        if (frame & 1) dr_spark(rnd(SCR_W), -4, rnd(400) - 200, rnd(200), 90, PAL_RAINBOW + rnd(16), 2 + rnd(2));
    }
    if (dr_count_val >= 0) { dr_count_t++; if (dr_count_t > 50) dr_count_val = -1; }
    if (dr_shake > 0)
    {
        dr_shake--;
        dr_sx = rnd(dr_shake + 1) - dr_shake / 2;
        dr_sy = rnd(dr_shake + 1) - dr_shake / 2;
    }
    else dr_sx = dr_sy = 0;
}

/* Clears every effect (new game / back to menu) */
void dr_effects_reset(void)
{
    memset(dr_parts, 0, sizeof(dr_parts));
    memset(dr_pops, 0, sizeof(dr_pops));
    memset(dr_streaks, 0, sizeof(dr_streaks));
    memset(dr_rings, 0, sizeof(dr_rings));
    memset(dr_orbs, 0, sizeof(dr_orbs));
    dr_shake = dr_lvflash = dr_confetti = dr_over_t = 0;
    dr_count_val = -1;
    for (int i = 0; i < MAX_PLAYERS; i++) dr_flash[i] = dr_garb_flash[i] = 0;
}

static void dr_draw_effects(void)
{
    for (int i = 0; i < MAX_STREAK; i++)
    {
        DrStreak *s = &dr_streaks[i];
        if (s->life <= 0) continue;
        int h = s->y1 - s->y0, b = PAL_HUE + s->slot * HUE_SHADES;
        c93_fill_rect(PAGE, s->x + dr_sx + s->w / 4, s->y0 + h * (10 - s->life) / 10 + dr_sy, s->w / 2, h * s->life / 10, s->life > 6 ? b + SH_LIGHT : b + SH_GLOW);
    }
    for (int i = 0; i < MAX_RINGS; i++)
        if (dr_rings[i].life > 0) c93_ellipse(PAGE, dr_rings[i].x, dr_rings[i].y, dr_rings[i].r, dr_rings[i].r * 3 / 4, dr_rings[i].color);
    for (int i = 0; i < MAX_PARTS; i++)
    {
        DrPart *p = &dr_parts[i];
        if (p->life <= 0) continue;
        int s = p->life > 12 ? p->size : 1;
        c93_fill_rect(PAGE, (p->x >> 8) + dr_sx, (p->y >> 8) + dr_sy, s, s, p->life > 30 && p->color < PAL_RAINBOW ? COL_WHITE : p->color);
    }
    for (int i = 0; i < MAX_ORBS; i++)
    {
        DrOrb *o = &dr_orbs[i];
        if (o->t <= 0) continue;
        int x = dr_mix(o->x1, o->x0, o->t, 30), y = dr_mix(o->y1, o->y0, o->t, 30) - (o->t * (30 - o->t)) / 4;
        c93_fill_ellipse(PAGE, x, y, 5, 5, PAL_DANGER + 6);
        c93_fill_ellipse(PAGE, x, y, 3, 3, COL_WHITE);
    }
    for (int i = 0; i < MAX_POPS; i++)
    {
        DrPop *p = &dr_pops[i];
        if (p->life <= 0) continue;
        int age = 70 - p->life;
        int sc = p->scale;
        if (age < 6 && sc > 1) sc = sc + 1;                         /* pop in larger, then settle */
        int bounce = age < 12 ? (12 - age) * (12 - age) / 12 : 0;
        int w = dr_text_w(sc, p->text);
        int x = iclamp(p->x - w / 2, 2, SCR_W - w - 2);
        int col = p->rainbow ? PAL_RAINBOW + ((frame + i * 3) & 15) : p->color;
        if (p->life < 12 && (p->life & 2)) continue;                /* blink out */
        dr_text_shadow(x, p->y - bounce, sc, col, p->text);
    }
}

/* ------------------------------------------------------------------------------------------ backgrounds */

#define BG_STARS 90
static int dr_star_x[BG_STARS], dr_star_y[BG_STARS], dr_star_z[BG_STARS];
#define BG_RAIN 14
static int dr_rain_x[BG_RAIN], dr_rain_y[BG_RAIN], dr_rain_p[BG_RAIN], dr_rain_v[BG_RAIN];
static unsigned char dr_plasma[14][24];

static void dr_gradient(int offset)
{
    for (int band = 0; band < 18; band++)
        c93_fill_rect(PAGE, 0, band * 15, SCR_W, 15, PAL_BG + iclamp(band * 31 / 17 + offset, 0, 31));
}

void dr_background(void)
{
    switch (cfg.background)
    {
        case 0:     /* STARFIELD: three parallax layers drifting down */
            dr_gradient(0);
            for (int i = 0; i < BG_STARS; i++)
            {
                int z = dr_star_z[i];
                int y = (dr_star_y[i] + frame * z / 4) % SCR_H;
                int tw = (frame + i * 7) & 31;
                int b = z * 4 + (tw < 16 ? tw : 31 - tw) / 4;
                if (z == 3) c93_fill_rect(PAGE, dr_star_x[i], y, 2, 2, PAL_STAR + iclamp(b, 0, 15));
                else c93_plot(PAGE, dr_star_x[i], y, PAL_STAR + iclamp(b, 0, 15));
            }
            break;
        case 1:     /* GRID: synthwave sun and a floor rushing towards the viewer */
        {
            dr_gradient(0);
            int hz = 170;
            c93_fill_ellipse(PAGE, SCR_W / 2, hz - 10, 70, 70, PAL_GLOW2 + 9);
            c93_fill_ellipse(PAGE, SCR_W / 2, hz - 10, 62, 62, PAL_GLOW2 + 14);
            for (int k = 0; k < 6; k++) c93_fill_rect(PAGE, SCR_W / 2 - 75, hz - 40 + k * 7 + (frame / 4) % 7, 150, 2 + k / 2, PAL_BG + 31);
            c93_fill_rect(PAGE, 0, hz, SCR_W, SCR_H - hz, PAL_BG + 31);
            c93_fill_rect(PAGE, 0, hz, SCR_W, 1, PAL_GLOW + 15);
            for (int k = 0; k < 8; k++)
            {
                int t = k * 16 + frame % 16;
                int y = hz + t * t / 160;
                if (y < SCR_H) c93_fill_rect(PAGE, 0, y, SCR_W, 1, t > 64 ? PAL_GLOW + 12 : PAL_GLOW + 7);
            }
            for (int k = -10; k <= 10; k++) c93_line(PAGE, SCR_W / 2 + k * 12, hz, SCR_W / 2 + k * 64, SCR_H, PAL_GLOW + 8);
            break;
        }
        case 2:     /* PLASMA: precomputed low-res field, animated purely by palette rotation */
            for (int y = 0; y < 14; y++)
                for (int x = 0; x < 24; x++)
                    c93_fill_rect(PAGE, x * 20, y * 20, 20, 20, PAL_PLASMA + dr_plasma[y][x]);
            break;
        case 3:     /* RAIN: slow falling piece silhouettes */
            dr_gradient(0);
            for (int i = 0; i < BG_RAIN; i++)
            {
                int xs[MAX_CELLS], ys[MAX_CELLS];
                int n = eng_piece_cells(dr_rain_p[i], (dr_rain_y[i] / 400) & 3, xs, ys);
                int slot = eng_piece_color(dr_rain_p[i]) & 7;
                int s = 6 + dr_rain_v[i] * 2;
                int y = dr_rain_y[i] / 10;
                for (int k = 0; k < n; k++)
                    c93_fill_rect(PAGE, dr_rain_x[i] + xs[k] * s, y + ys[k] * s, s - 1, s - 1, PAL_HUE + slot * HUE_SHADES + (dr_rain_v[i] > 2 ? SH_DEEP : SH_GLOW));
                dr_rain_y[i] += dr_rain_v[i] * 4;
                if (y > SCR_H) { dr_rain_y[i] = -400; dr_rain_x[i] = rnd(SCR_W); dr_rain_p[i] = rnd(7); }
            }
            break;
        default:    /* CALM: a breathing gradient and drifting soft orbs */
        {
            int ph = (frame / 3) & 127;
            dr_gradient((ph < 64 ? ph : 127 - ph) / 8 - 4);
            for (int i = 0; i < 5; i++)
            {
                int t = (frame / 2 + i * 97) % 600;
                c93_fill_ellipse(PAGE, (i * 113 + t / 3) % (SCR_W + 80) - 40, SCR_H + 40 - t / 2, 30 + i * 6, 30 + i * 6, PAL_GLOW + 2 + i % 3);
            }
            break;
        }
    }
}

/* ------------------------------------------------------------------------------------------ boards */

static void dr_layout(void)
{
    for (int pl = 0; pl < game.nplayers && pl < MAX_PLAYERS; pl++)
    {
        Player *p = &game.pl[pl];
        int bw = p->bw > 0 ? p->bw : 10, vis = p->vis > 0 ? p->vis : 20;
        int maxw = game.nplayers > 1 ? 150 : 220, maxh = game.nplayers > 1 ? 218 : 240;
        int cs = iclamp(maxh / vis, 4, 24);
        if (cs * bw > maxw) cs = maxw / bw;
        if (cs < 3) cs = 3;
        dr_cs[pl] = cs;
        int cx = game.nplayers > 1 ? (pl == 0 ? 128 : 352) : SCR_W / 2;
        dr_bx[pl] = cx - bw * cs / 2;
        dr_by[pl] = (game.nplayers > 1 ? 28 : 16) + (maxh - vis * cs) / 2;
    }
}

/* Is a locked cell visible under the visibility challenge rules? Returns 0 hidden, 1 dim, 2 normal */
static int dr_cell_vis(const Player *p, int r, int c)
{
    if (game.state == GS_OVER)                                  /* game over: sweep the stack into view */
        return dr_over_t * 2 > (p->bh - r) * 3 ? 2 : game.r_visibility >= 2 ? 0 : 2;
    int age = p->age[r][c];
    switch (game.r_visibility)
    {
        case 1: return age < 90 ? 2 : age < 180 ? 1 : 0;
        case 2: return age < 6 ? 2 : 0;
        case 3:
        {
            if (p->state != PS_FALLING) return 0;
            int dx = c - (p->px + 2), dy = r - (p->py + 2);
            int d = dx * dx + dy * dy;
            return d < 10 ? 2 : d < 20 ? 1 : 0;
        }
    }
    return 2;
}

static void dr_board(int pl)
{
    Player *p = &game.pl[pl];
    int cs = dr_cs[pl], bw = p->bw, vis = p->vis;
    int x0 = dr_bx[pl] + dr_sx, y0 = dr_by[pl] + dr_sy;
    int W = bw * cs, H = vis * cs;
    int danger = p->danger > 60 && p->state != PS_DEAD ? (p->danger - 60) / 6 : 0;   /* 0..6 */
    int pulse = (frame * (2 + danger)) & 31;
    pulse = pulse < 16 ? pulse : 31 - pulse;

    /* frame glow: accent, red when in danger, rainbow in overdrive */
    int edge = p->overdrive_timer > 0 ? PAL_RAINBOW + (frame & 15) : danger ? PAL_DANGER + 3 + pulse / 4 : PAL_GLOW + 8 + pulse / 4;
    c93_fill_rect(PAGE, x0 - 4, y0 - 4, W + 8, H + 8, PAL_GLOW + 3);
    c93_fill_rect(PAGE, x0 - 3, y0 - 3, W + 6, H + 6, edge);
    c93_fill_rect(PAGE, x0 - 1, y0 - 1, W + 2, H + 2, COL_BLACK);
    c93_fill_rect(PAGE, x0, y0, W, H, danger > 3 && (pulse & 8) ? PAL_DANGER + 1 : PAL_FIELD);
    if (dr_flash[pl] > 4) c93_fill_rect(PAGE, x0, y0, W, H, PAL_GLOW + dr_flash[pl] / 2);
    if (cfg.grid && cs >= 6)
    {
        for (int c = 1; c < bw; c++) c93_fill_rect(PAGE, x0 + c * cs, y0, 1, H, PAL_FIELD_GRID);
        for (int r = 1; r < vis; r++) c93_fill_rect(PAGE, x0, y0 + r * cs, W, 1, PAL_FIELD_GRID);
    }
    /* overdrive: scanlines sweeping the field */
    if (p->overdrive_timer > 0)
        for (int k = 0; k < 6; k++) c93_fill_rect(PAGE, x0, y0 + imod(k * H / 6 + frame * 2, H), W, 1, PAL_GLOW2 + 6);

    int clearing = p->state == PS_CLEARING;
    int prog = 0;                                               /* 0..256 progress of the clear animation */
    if (clearing) { int total = cfg.clear_delay > 0 ? cfg.clear_delay : 1; prog = iclamp(256 - p->timer * 256 / total, 0, 256); }

    for (int r = BUFFER_ROWS; r < p->bh; r++)
    {
        int y = dr_cell_y(pl, r) + dr_sy;
        if (clearing && p->clear_rows[r])
        {
            /* flash white, then dissolve outward from the middle */
            int gone = prog * (bw + 1) / 2 / 256;
            for (int c = 0; c < bw; c++)
            {
                int d = c < bw / 2 ? bw / 2 - 1 - c : c - bw / 2;
                if (d < gone) continue;
                int x = dr_cell_x(pl, c) + dr_sx;
                if (prog < 90) c93_fill_rect(PAGE, x, y, cs, cs, COL_WHITE);
                else
                {
                    dr_block(x, y, cs, dr_cell_slot(p->cell[r][c] ? p->cell[r][c] : 1), cfg.block_style, 0);
                    c93_fill_rect(PAGE, x + 1, y + cs / 2 - 1, cs - 2, 2, COL_WHITE);
                }
            }
            continue;
        }
        for (int c = 0; c < bw; c++)
        {
            int v = p->cell[r][c];
            if (!v) continue;
            int x = dr_cell_x(pl, c) + dr_sx;
            int shown = dr_cell_vis(p, r, c);
            if (shown == 0) { if (game.r_visibility == 2 && game.state != GS_OVER) continue; dr_block(x, y, cs, dr_cell_slot(v), 0, DRB_FAINT); continue; }
            int fl = (v & CELL_LOCKFLASH) || p->age[r][c] < 3 ? DRB_FLASH : 0;
            if (p->state == PS_DEAD && game.state == GS_OVER) fl = DRB_DIM;
            if (shown == 1) fl |= DRB_DIM;
            dr_block(x, y, cs, dr_cell_slot(v), cfg.block_style, fl);
        }
    }

    /* Oracle hint, ghost and active piece */
    if (p->state == PS_FALLING && p->piece >= 0 && p->piece < PC_COUNT)
    {
        int xs[MAX_CELLS], ys[MAX_CELLS];
        if (cfg.hint && p->ai_valid && !p->is_cpu)
        {
            int hp = p->ai_hold ? (p->hold < PC_COUNT ? p->hold : p->queue[0]) : p->piece;
            int hy = eng_drop_y(p, hp, p->ai_rot, p->ai_x);
            if (hy >= 0)
            {
                int n = eng_piece_cells(hp, p->ai_rot, xs, ys);
                for (int i = 0; i < n; i++)
                    if (hy + ys[i] >= BUFFER_ROWS)
                    {
                        int hx = dr_cell_x(pl, p->ai_x + xs[i]) + dr_sx, hyy = dr_cell_y(pl, hy + ys[i]) + dr_sy;
                        c93_rect(PAGE, hx + 1, hyy + 1, cs - 2, cs - 2, PAL_RAINBOW + ((frame / 2 + i * 4) & 15));
                    }
            }
        }
        int n = eng_piece_cells(p->piece, p->rot, xs, ys);
        int slot = eng_piece_color(p->piece) & 7;
        if (game.r_ghost)
        {
            int gy = eng_ghost_y(p);
            if (gy != p->py)
                for (int i = 0; i < n; i++)
                    if (gy + ys[i] >= BUFFER_ROWS)
                        dr_block(dr_cell_x(pl, p->px + xs[i]) + dr_sx, dr_cell_y(pl, gy + ys[i]) + dr_sy, cs, slot, 0, DRB_GHOST);
        }
        /* lock delay: the piece dims as its lock timer runs out */
        int fl = p->lock_timer > 0 && cfg.lock_delay > 0 && p->lock_timer * 3 < cfg.lock_delay && (frame & 4) ? DRB_DIM : 0;
        for (int i = 0; i < n; i++)
        {
            int r = p->py + ys[i];
            if (r < BUFFER_ROWS - ((cfg.mirror & 2) ? 0 : 2)) continue;
            int y = dr_cell_y(pl, r) + dr_sy;
            if (r < BUFFER_ROWS && (cfg.mirror & 2)) continue;
            dr_block(dr_cell_x(pl, p->px + xs[i]) + dr_sx, y, cs, slot, cfg.block_style, fl);
        }
    }

    /* garbage queue bar on the left edge */
    if (p->garbage_queue > 0)
    {
        int h = iclamp(p->garbage_queue * cs, 0, H);
        c93_fill_rect(PAGE, x0 - 9, y0 + H - h, 4, h, dr_garb_flash[pl] & 2 ? COL_WHITE : PAL_DANGER + 7);
    }
    if (p->state == PS_DEAD)
    {
        for (int k = 0; k < H; k += 4) c93_fill_rect(PAGE, x0, y0 + k, W, 1, COL_BLACK);
    }
}

/* ------------------------------------------------------------------------------------------ HUD */

static void dr_label_value(int x, int y, const char *label, const char *value, int color)
{
    dr_text(x, y, 1, COL_DIM, label);
    dr_text_shadow(x, y + 9, 2, color, value);
}

static void dr_box_title(int x, int y, int w, const char *title)
{
    c93_fill_rect(PAGE, x, y, w, 10, COL_PANEL_EDGE);
    dr_text(x + (w - dr_text_w(1, title)) / 2, y + 1, 1, COL_WHITE, title);
}

static void dr_hud(int pl)
{
    Player *p = &game.pl[pl];
    char buf[40];
    int cs = dr_cs[pl], W = p->bw * cs, H = p->vis * cs;
    int bx = dr_bx[pl], by = dr_by[pl];
    int two = game.nplayers > 1;
    int ps = two ? 6 : 8;                                       /* preview cell size */

    /* HOLD */
    if (game.r_hold)
    {
        int hw = two ? 40 : 56, hx = bx - hw - 10, hy = by;
        dr_panel(hx, hy, hw, two ? 34 : 44);
        dr_box_title(hx, hy, hw, "HOLD");
        if (p->hold >= 0 && p->hold < PC_COUNT)
        {
            dr_piece_preview(hx + hw / 2, hy + (two ? 22 : 27), p->hold, ps);
            if (p->hold_used) c93_fill_rect(PAGE, hx + 3, hy + 13, hw - 6, 2, COL_BAD);
        }
    }
    /* NEXT queue: the first one larger */
    int nc = iclamp(game.r_next, 0, 6);
    if (nc > 0)
    {
        int nw = two ? 40 : 56, nx = bx + W + 10, ny = by;
        int first = two ? 28 : 34, step = two ? 22 : 24;
        dr_panel(nx, ny, nw, 12 + first + (nc - 1) * step);
        dr_box_title(nx, ny, nw, "NEXT");
        for (int i = 0; i < nc; i++)
        {
            int cy = i == 0 ? ny + 12 + first / 2 : ny + 12 + first + (i - 1) * step + step / 2;
            dr_piece_preview(nx + nw / 2, cy, p->queue[i], i == 0 ? ps : ps * 3 / 4);
        }
    }

    if (two)
    {
        /* compact: name above, score/lines below */
        const char *name = p->is_cpu ? "CPU" : pl == 0 ? "PLAYER 1" : "PLAYER 2";
        dr_text_cx(bx + W / 2, by - 22, 2, pl == 0 ? COL_ACCENT : COL_ACCENT2, name);
        fmt_int(buf, p->score, 1);
        dr_text_cx(bx + W / 2, by + H + 6, 1, COL_TEXT, buf);
        strcpy(buf, "LINES ");
        fmt_int(buf + 6, p->lines, 1);
        strcat(buf, "  SENT ");
        fmt_int(buf + strlen(buf), p->attack_sent, 1);
        dr_text_cx(bx + W / 2, by + H + 16, 1, COL_DIM, buf);
    }
    else
    {
        /* left column: score and progress */
        int lx = 14, ly = by + 60;
        dr_panel(lx - 6, ly - 6, 150, 150);
        fmt_int(buf, p->score, 1);
        dr_label_value(lx, ly, "SCORE", buf, COL_WHITE);
        fmt_int(buf, p->level, 1);
        dr_label_value(lx, ly + 30, game.mode == MODE_MASTER ? "LEVEL" : "LEVEL", buf, COL_ACCENT);
        fmt_int(buf, p->lines, 1);
        dr_label_value(lx + 70, ly + 30, "LINES", buf, COL_ACCENT2);
        fmt_time(buf, p->frames);
        dr_label_value(lx, ly + 60, "TIME", buf, COL_TEXT);
        eng_mode_goal_text(buf);
        dr_text(lx, ly + 90, 1, COL_DIM, "GOAL");
        dr_text_shadow(lx, ly + 100, 1, COL_WHITE, buf);
        if (game.mode == MODE_MASTER)
        {
            dr_text(lx + 90, ly + 60, 1, COL_DIM, "GRADE");
            dr_text_shadow(lx + 90, ly + 69, 3, PAL_RAINBOW + (frame / 4 & 15), eng_grade_name(p->grade));
        }
        if (p->combo > 1)
        {
            fmt_int(buf, p->combo, 1);
            strcat(buf, " COMBO");
            dr_text_shadow(lx, ly + 116, 2, PAL_SPARK + 10 + (frame / 3 & 3), buf);
        }
        else if (p->b2b > 0) dr_text_shadow(lx, ly + 120, 1, COL_ACCENT, "BACK-TO-BACK READY");
    }

    /* Overdrive meter: a vertical gauge to the right of the board */
    if (game.r_overdrive)
    {
        int gx = bx + W + 4, gh = H, fill = iclamp(p->overdrive_meter, 0, 1000) * gh / 1000;
        if (p->overdrive_timer > 0) fill = gh * iclamp(p->overdrive_timer, 0, 600) / 600;
        c93_fill_rect(PAGE, gx, by, 3, gh, PAL_FIELD_GRID);
        int full = p->overdrive_meter >= 1000 || p->overdrive_timer > 0;
        c93_fill_rect(PAGE, gx, by + gh - fill, 3, fill, full ? PAL_RAINBOW + (frame & 15) : PAL_GLOW2 + 12);
        if (p->overdrive_meter >= 1000 && !two && (frame & 16)) dr_text(gx - 20, by + H + 4, 1, COL_ACCENT2, "OVERDRIVE READY");
    }

    /* Prism missions */
    if (game.mode == MODE_PRISM)
    {
        int nc3 = iclamp(game.r_next, 0, 6);
        int mx = two ? bx : bx + W + 12, my = two ? by + H + 26 : by + (nc3 ? 12 + 34 + (nc3 - 1) * 24 + 10 : 0);
        eng_mission_text(p, buf);
        dr_panel(mx - 4, my - 4, 160, 34);
        dr_text(mx, my, 1, COL_ACCENT, "MISSION");
        dr_text_shadow(mx, my + 10, 1, COL_WHITE, buf);
        int t = iclamp(p->mission_timer, 0, 60 * 60);
        c93_fill_rect(PAGE, mx, my + 22, 150, 3, PAL_FIELD_GRID);
        c93_fill_rect(PAGE, mx, my + 22, 150 * t / (60 * 60), 3, t < 600 && (frame & 8) ? COL_BAD : COL_GOOD);
    }

    /* stats */
    if (cfg.show_stats && !two)
    {
        int nc2 = iclamp(game.r_next, 0, 6);
        int sx = bx + W + 12, sy = by + (nc2 ? 12 + 34 + (nc2 - 1) * 24 + 10 : 0);
        if (game.mode == MODE_PRISM) sy += 44;
        int secs100 = p->frames * 100 / FPS;
        int pps = secs100 > 0 ? p->pieces * 10000 / secs100 : 0;        /* x100 */
        strcpy(buf, "PPS ");
        fmt_int(buf + 4, pps / 100, 1);
        strcat(buf, ".");
        fmt_int(buf + strlen(buf), pps % 100, 2);
        dr_text(sx, sy, 1, COL_DIM, buf);
        int kpp = p->pieces > 0 ? p->keypresses * 100 / p->pieces : 0;
        strcpy(buf, "KPP ");
        fmt_int(buf + 4, kpp / 100, 1);
        strcat(buf, ".");
        fmt_int(buf + strlen(buf), kpp % 100, 2);
        dr_text(sx, sy + 10, 1, COL_DIM, buf);
        strcpy(buf, "PIECES ");
        fmt_int(buf + 7, p->pieces, 1);
        dr_text(sx, sy + 20, 1, COL_DIM, buf);
        strcpy(buf, "FINESSE ");
        fmt_int(buf + 8, p->finesse_faults, 1);
        dr_text(sx, sy + 30, 1, p->finesse_faults ? COL_BAD : COL_DIM, buf);
        strcpy(buf, "QUADS ");
        fmt_int(buf + 6, p->quads, 1);
        strcat(buf, "  T-SPINS ");
        fmt_int(buf + strlen(buf), p->tspins, 1);
        dr_text(sx, sy + 40, 1, COL_DIM, buf);
    }
}

/* ------------------------------------------------------------------------------------------ game frame */

static int dr_overlay_word(int pl, const char *word, int color)
{
    Player *p = &game.pl[pl];
    int cs = dr_cs[pl];
    int cx = dr_bx[pl] + p->bw * cs / 2, cy = dr_by[pl] + p->vis * cs / 2;
    int w = dr_text_w(3, word);
    c93_fill_rect(PAGE, cx - w / 2 - 8, cy - 14, w + 16, 30, COL_BLACK);
    c93_fill_rect(PAGE, cx - w / 2 - 8, cy - 14, w + 16, 1, color);
    c93_fill_rect(PAGE, cx - w / 2 - 8, cy + 15, w + 16, 1, color);
    dr_text_shadow(cx - w / 2, cy - 8, 3, color, word);
    return 0;
}

void dr_game(void)
{
    dr_palette_cycle();
    dr_layout();
    dr_background();
    if (dr_lvflash > 20) c93_fill_rect(PAGE, 0, 0, SCR_W, SCR_H, PAL_GLOW + (dr_lvflash - 18));
    if (game.state == GS_OVER) dr_over_t++; else dr_over_t = 0;

    for (int pl = 0; pl < game.nplayers; pl++)
    {
        dr_board(pl);
        dr_hud(pl);
    }
    dr_draw_effects();

    /* mode banner */
    if (game.nplayers == 1)
    {
        dr_text_shadow(8, 6, 2, COL_ACCENT, mode_info[game.mode].name ? mode_info[game.mode].name : "");
        if (game.pl[0].overdrive_timer > 0) dr_text_shadow(8, 22, 1, PAL_RAINBOW + (frame & 15), "OVERDRIVE x2");
    }
    else
    {
        char buf[24];
        fmt_time(buf, game.frames);
        dr_text_cx(SCR_W / 2, 6, 2, COL_TEXT, buf);
        dr_text_cx(SCR_W / 2, 22, 1, COL_DIM, "VERSUS");
    }

    /* countdown: big blocky digits that shrink in */
    if (game.state == GS_COUNTDOWN || dr_count_val >= 0)
    {
        int v = dr_count_val >= 0 ? dr_count_val : (game.timer + 59) / 60;
        const char *word = v == 3 ? "3" : v == 2 ? "2" : v == 1 ? "1" : "GO!";
        int t = dr_count_val >= 0 ? dr_count_t : 20;
        int sc = iclamp(14 - t / 2, 7, 14);
        int w = c93_text_width(word, sc);
        int col = v == 0 ? PAL_RAINBOW + (frame & 15) : COL_WHITE;
        if (!(v == 0 && t > 40 && (frame & 2)))
        {
            c93_draw_text(PAGE, (SCR_W - w) / 2 + sc / 2, (SCR_H - 7 * sc) / 2 + sc / 2, sc, COL_BLACK, word);
            c93_draw_text(PAGE, (SCR_W - w) / 2, (SCR_H - 7 * sc) / 2, sc, col, word);
        }
    }

    /* end of game overlays */
    if (game.state == GS_OVER && dr_over_t > 10)
    {
        for (int pl = 0; pl < game.nplayers; pl++)
        {
            Player *p = &game.pl[pl];
            if (game.nplayers > 1) dr_overlay_word(pl, game.winner == pl ? "WIN!" : "LOSE", game.winner == pl ? COL_GOOD : COL_BAD);
            else if (p->state == PS_DEAD) dr_overlay_word(pl, "GAME OVER", COL_BAD);
            else dr_overlay_word(pl, "COMPLETE!", COL_GOOD);
        }
    }
}

/* ------------------------------------------------------------------------------------------ init */

void dr_init(void)
{
    if (c93_file_exists("fonts/ModernDOS 8x8.png") && c93_file_exists("fonts/ModernDOS-8x13.png") && c93_file_exists("fonts/ModernDOS-8x15.png"))
    {
        c93_load_font("fonts/ModernDOS 8x8.png", dr_font_s);
        c93_load_font("fonts/ModernDOS-8x13.png", dr_font_m);
        c93_load_font("fonts/ModernDOS-8x15.png", dr_font_l);
        dr_fonts_ok = 1;
    }
    for (int i = 0; i < BG_STARS; i++) { dr_star_x[i] = rnd(SCR_W); dr_star_y[i] = rnd(SCR_H); dr_star_z[i] = 1 + rnd(3); }
    for (int i = 0; i < BG_RAIN; i++) { dr_rain_x[i] = rnd(SCR_W); dr_rain_y[i] = rnd(SCR_H * 10); dr_rain_p[i] = rnd(7); dr_rain_v[i] = 1 + rnd(3); }
    /* plasma: sum of a few integer "waves" (triangle approximations of sines) */
    for (int y = 0; y < 14; y++)
        for (int x = 0; x < 24; x++)
        {
            int a = imod(x * 11, 64), b = imod(y * 13 + x * 5, 64), c = imod((x - 12) * (x - 12) + (y - 7) * (y - 7), 64);
            a = a < 32 ? a : 63 - a; b = b < 32 ? b : 63 - b; c = c < 32 ? c : 63 - c;
            dr_plasma[y][x] = (unsigned char)((a + b + c) * 31 / 93);
        }
    dr_effects_reset();
    dr_palette();
}
