/*
 * Halcyon OS - desktop stacks: shortcuts to programs, documents and folders, kept in drawers on the desktop
 * that spring open into a grid. Right-click a file in Drawers > Add to desktop; right-click a stack or a
 * shortcut to rename it, recolour it, change its icon, move or remove it. Saved to halcyon.desk.
 */

#define MAX_LINKS   32
#define MAX_STACKS  8
#define STACK_MAX   24              /* shortcuts per stack: 6 columns x 4 rows */
#define LINK_PATH   72
#define DESK_FILE   "halcyon.desk"
#define DESK_MAGIC  0x48444B31u     /* "HDK1" */
#define ICONS       16
#define COLOURS     8
#define CELL_W      74              /* fits a 9-letter name */
#define CELL_H      42

typedef struct { char name[20]; char path[LINK_PATH]; unsigned char icon, stack, used, kind; } Link;
typedef struct { char name[16]; int x, y; unsigned char used, color, pad[2]; } Stack;
typedef struct { unsigned int magic; Stack st[MAX_STACKS]; Link ln[MAX_LINKS]; } Desk;

#define desk (*(Desk *)WS_DESK)  /* 3300 bytes, outside the OS image (it has no room to spare) */

/* 12 x 12 pixel art; each character is a paint colour (0-f), '.' is transparent */
static const char *icon_art[ICONS] = {
    "0000000000.." "08dddd8d880." "08dddd8d8880" "08dddddd8880" "088888888880" "088888888880"
    "081111111180" "081cccccc180" "081111111180" "081cccccc180" "081111111180" "000000000000",
    "....0000...." "...022120..." "...022220..." "...022220..." "....0000...." ".....00....."
    ".....cc....." "..2..cc....." ".0000000000." ".0dddddddd0." ".0cccccccc0." ".0000000000.",
    ".....00....." "....0dd0...." "....0dd0...." "...0d77d0..." "...0d77d0..." "...0dddd0..."
    "...0dddd0..." "..02dddd20.." ".022dddd220." ".020dddd020." "....3443...." ".....33.....",
    ".....00....." ".....0a0...." ".....0aa0..." ".....0a0a0.." ".....0a00a0." ".....0a0.0a0"
    ".....0a0..0." "..0000a0...." ".0aaaaa0...." "0a1aaaa0...." "0aaaaa0....." ".00000......",
    "000000000000" "0dddddddddd0" "0d00000000d0" "0d05000000d0" "0d00500000d0" "0d05055500d0"
    "0d00000000d0" "0d00000000d0" "0dddddddddd0" "000000000000" "....0cc0...." "..00000000..",
    "...c.c.c.c.." "...c.c.c.c.." ".0000000000." "c0ffffffff0c" ".0f888888f0." "c0f877778f0c"
    ".0f877778f0." "c0f888888f0c" ".0ffffffff0." ".0000000000." "...c.c.c.c.." "...c.c.c.c..",
    ".....44....." ".....14....." "....4444...." "444444444444" ".4444444444." "..44444444.."
    "...444444..." "...444444..." "..444..444.." "..44....44.." ".44......44." "............",
    "............" "..222..222.." ".2212222222." ".2122222222." ".2222222222." ".2222222222."
    "..22222222.." "...222222..." "....2222...." ".....22....." "............" "............",
    ".....dd....." "..d..dd..d.." ".dddddddddd." "..dddddddd.." "..ddd00ddd.." "dddd0..0dddd"
    "dddd0..0dddd" "..ddd00ddd.." "..dddddddd.." ".dddddddddd." "..d..dd..d.." ".....dd.....",
    "..........00" ".........0b0" "........0b0." ".......0b0.." "......0b0..." ".....0b0...."
    "....0dd0...." "...0aa0....." "..0aaa0....." ".0aaa0......" "0aa00......." "000.........",
    ".00000000000" "0f8888888880" "0f8811111880" "0f8888888880" "0f8888888880" "0f8888888880"
    "0f8888888880" "0f8888888880" "0f8888888880" "0f0000000000" "0f1111111110" ".00000000000",
    "............" ".00000......" "0333330000.." "033333333330" "000000000000" "041444444440"
    "044444444440" "044444444440" "044444444440" "044444444440" "033333333330" "000000000000",
    "....0000...." "..00777700.." ".0777777770." ".0711771170." "077187718770" "077777777770"
    "077777777770" "077777777770" "077777777770" "077777777770" "070.0770.070" "00...00...00",
    "............" "...000000..." "..07717770.." ".0777777770." "071111111170" ".0677777760."
    "..06777760.." "...067760..." "....0660...." ".....00....." "............" "............",
    ".......000.." "......0440.." ".....0440..." "....0440...." "...04440000." "..044444440."
    ".000004440.." ".....0440..." "....0440...." "...0440....." "...040......" "...00.......",
    "....0000...." "..00888800.." ".0885588880." ".0855558880." "085555888550" "088555885550"
    "088855888550" "088885888880" ".0888855880." ".0888855880." "..00888800.." "....0000...."
};
static const char *icon_names[ICONS] = { "Floppy", "Joystick", "Rocket", "Note", "Terminal", "Chip", "Star", "Heart",
    "Gear", "Brush", "Book", "Folder", "Ghost", "Gem", "Bolt", "Globe" };
static const char *colour_names[COLOURS] = { "Cyan", "Rose", "Amber", "Lime", "Violet", "Tangerine", "Ruby", "Cobalt" };

/* Animation and editing state */
int st_open = -1, st_goal, st_t;            /* the open stack, opening (1) or closing (0), openness 0..256 */
int st_drag = -1, st_grab_x, st_grab_y, st_moved;
int st_hover = -1;
int st_bounce[MAX_STACKS];
int ln_x[MAX_LINKS], ln_y[MAX_LINKS], ln_vx[MAX_LINKS], ln_vy[MAX_LINKS], ln_wait[MAX_LINKS];   /* 1/16 px springs */
int pn_items[MAX_LINKS], pn_n, pn_cols, pn_x, pn_y, pn_w, pn_h, pn_hover = -1;
int pk_kind, pk_target, pk_x, pk_y, pk_w, pk_h, pk_t;  /* picker: 1 = icon of a link, 2 = colour of a stack */
int ren_kind, ren_target, ren_fresh;                   /* rename: 1 = link, 2 = stack */
char ren_buf[20];
int menu_link, menu_stack;
char add_path[LINK_PATH];
const char *pick_items[MAX_STACKS + 1];
int pick_map[MAX_STACKS + 1];
char del_label[40];

/* ---------------------------------------------------------------- drawing */

void draw_glyph(int page, int icon, int x, int y, int s, int col)
{
    const char *g = icon_art[icon];
    for (int r = 0; r < 12; r++)
        for (int c = 0; c < 12;)
        {
            int ch = g[r * 12 + c], n = 1;
            if (ch == '.') { c++; continue; }
            while (c + n < 12 && g[r * 12 + c + n] == ch) n++;   /* one rectangle per run */
            c93_fill_rect(page, x + c * s, y + r * s, n * s, s, col ? col : K_PAINT + (ch <= '9' ? ch - '0' : ch - 'a' + 10));
            c += n;
        }
}

static void draw_icon_shadowed(int page, int icon, int x, int y, int s)
{
    draw_glyph(page, icon, x + s, y + s, s, K_SHADOW);
    draw_glyph(page, icon, x, y, s, 0);
}

static int stack_list(int s, int *out)
{
    int n = 0;
    for (int i = 0; i < MAX_LINKS; i++)
        if (desk.ln[i].used && desk.ln[i].stack == s) out[n++] = i;
    return n;
}

/* A drawer cabinet (36 x 34 area at x, y) with up to three shortcuts peeking out of the top */
void draw_drawer(int page, int x, int y, int colour, int open, int s)
{
    int L = K_STACK + colour * 3, M = L + 1, D = L + 2;
    if (s >= 0)
    {
        int idx[MAX_LINKS], n = stack_list(s, idx);
        for (int k = 0; k < n && k < 3; k++)
            draw_icon_shadowed(page, desk.ln[idx[k]].icon, x + 1 + k * 11, y + (k == 1 ? 1 : 4) - open * 3, 1);
    }
    c93_fill_round_rect(page, x + 2, y + 14, 36, 20, K_SHADOW, 4);
    c93_fill_round_rect(page, x, y + 12, 36, 20, M, 4);
    c93_fill_rect(page, x + 3, y + 12, 30, 2, L);
    c93_fill_rect(page, x + 3, y + 30, 30, 2, D);
    int fy = y + 16 + (open ? 4 : 0);
    if (open) c93_fill_rect(page, x + 4, y + 15, 28, 5, K_SHADOW);          /* the gap behind a pulled drawer */
    c93_fill_round_rect(page, x + 4, fy, 28, 12, D, 3);
    c93_fill_round_rect(page, x + 5, fy + 1, 26, 10, M, 2);
    c93_fill_rect(page, x + 7, fy + 1, 22, 1, L);
    c93_fill_round_rect(page, x + 12, fy + 4, 12, 4, D, 1);                   /* handle */
    c93_fill_rect(page, x + 13, fy + 5, 10, 1, K_WHITE);
}

void stacks_draw_desk(void)
{
    char num[8];
    for (int s = 0; s < MAX_STACKS; s++)
    {
        Stack *st = &desk.st[s];
        if (!st->used) continue;
        int x = st->x, y = st->y - (st_bounce[s] > 0 ? tri(st_bounce[s] * 12) / 32 : 0);
        int lit = s == st_hover || s == st_open || s == st_drag;
        if (lit) c93_fill_round_rect(P_DESK, x - 6, y - 2, 48, 48, K_SEL, 8);
        draw_drawer(P_DESK, x, y, st->color, s == st_open && st_goal, s);
        int idx[MAX_LINKS], n = stack_list(s, idx);
        if (n)
        {
            fmt_int(num, n, 0);
            int bw = txt_w(F_S, num) + 6;
            c93_fill_round_rect(P_DESK, x + 36 - bw / 2, y + 8, bw, 10, K_RED, 4);
            txt(P_DESK, F_S, x + 39 - bw / 2, y + 9, K_WHITE, num);
        }
        if (!(ren_kind == 2 && ren_target == s))
        {
            int tw = txt_w(F_S, st->name), tx = x + 18 - tw / 2;
            tx = tx + tw > SCREEN_W - 2 ? SCREEN_W - 2 - tw : tx < 2 ? 2 : tx;
            txt_shadow(P_DESK, F_S, tx, y + 35, lit ? K_WHITE : N(14), st->name);
        }
    }
}

int stack_at(int mx, int my)
{
    for (int s = MAX_STACKS - 1; s >= 0; s--)
        if (desk.st[s].used && inside(mx, my, desk.st[s].x - 6, desk.st[s].y - 2, 48, 48)) return s;
    return -1;
}

/* ---------------------------------------------------------------- the file */

static void stack_home(int slot, int *x, int *y)
{
    *x = SCREEN_W - 58 - slot / 4 * 58;
    *y = DESK_TOP + 6 + slot % 4 * 52;
}

void desk_save(void)
{
    desk.magic = DESK_MAGIC;
#ifndef HAL_SCRIPT
    c93_save_file(DESK_FILE, &desk, sizeof(Desk));
#endif
}

static int stack_new(const char *name, int colour)
{
    for (int s = 0; s < MAX_STACKS; s++)
        if (!desk.st[s].used)
        {
            Stack *st = &desk.st[s];
            memset(st, 0, sizeof(Stack));
            st->used = 1;
            st->color = (unsigned char)(colour % COLOURS);
            strcpy(st->name, name);
            stack_home(s, &st->x, &st->y);
            return s;
        }
    return -1;
}

static int link_new(int s, const char *path, const char *name, int icon, int kind)
{
    for (int i = 0; i < MAX_LINKS; i++)
        if (!desk.ln[i].used)
        {
            Link *l = &desk.ln[i];
            memset(l, 0, sizeof(Link));
            l->used = 1;
            l->stack = (unsigned char)s;
            l->icon = (unsigned char)icon;
            l->kind = (unsigned char)kind;
            strcpy(l->path, path);
            int n = 0;                      /* the given name, or the file name without its extension */
            const char *p = name[0] ? name : path_last(path);
            while (p[n] && n < 19) n++;
            memcpy(l->name, p, n);
            l->name[n] = 0;
            if (kind != FK_DIR && !name[0])
                for (int k = n - 1; k > 0; k--)
                    if (l->name[k] == '.') { l->name[k] = 0; break; }
            return i;
        }
    return -1;
}

static void desk_defaults(void)
{
    memset(&desk, 0, sizeof(Desk));
    int a = stack_new("Games & Music", 1), b = stack_new("Demos", 0);
    link_new(a, "programs/afterglow/afterglow.c", "Afterglow", 3, FK_C);
    link_new(a, "programs/phosphor/phosphor.c", "Phosphor", 4, FK_C);
    link_new(a, "programs/prismfall/prismfall.c", "Prismfall", 1, FK_C);
    link_new(a, "programs/neon-ricochet/neon-ricochet.c", "Ricochet", 6, FK_C);
    link_new(a, "programs/lantern/lantern.lua", "Lantern", 14, FK_LUA);
    link_new(b, "programs/bubble-universe-demo/bubble-universe.asm", "Bubbles", 15, FK_ASM);
    link_new(b, "programs/cube3d/cube3d.asm", "Cube 3D", 13, FK_ASM);
    link_new(b, "programs/3D test/3D demo.asm", "3D demo", 2, FK_ASM);
    link_new(b, "programs", "Programs", 11, FK_DIR);
}

/* Loads halcyon.desk; anything out of range in it falls back to the defaults */
void desk_load(void)
{
#ifndef HAL_SCRIPT
    if (c93_file_exists(DESK_FILE) && c93_file_size(DESK_FILE) == sizeof(Desk))
    {
        c93_load_file(DESK_FILE, &desk);
        int ok = desk.magic == DESK_MAGIC;
        for (int s = 0; s < MAX_STACKS; s++)
        {
            Stack *st = &desk.st[s];
            st->name[15] = 0;
            if (st->color >= COLOURS) st->color = 0;
            if (st->x < 0 || st->x > SCREEN_W - 40 || st->y < DESK_TOP || st->y > DESK_BOTTOM - 46) stack_home(s, &st->x, &st->y);
        }
        for (int i = 0; i < MAX_LINKS; i++)
        {
            Link *l = &desk.ln[i];
            l->name[19] = 0;
            l->path[LINK_PATH - 1] = 0;
            if (l->used && (l->stack >= MAX_STACKS || !desk.st[l->stack].used || l->icon >= ICONS)) ok = 0;
        }
        if (ok) return;
    }
#endif
    desk_defaults();
}

/* ---------------------------------------------------------------- the open stack */

static int has(const char *s, const char *w)
{
    for (int n = strlen(w); *s; s++)
        if (!strncmp(s, w, n)) return 1;
    return 0;
}

static int link_icon_for(const char *path, int kind)
{
    char low[LINK_PATH];
    int n = 0;
    for (; path[n] && n < LINK_PATH - 1; n++) low[n] = (char)(path[n] >= 'A' && path[n] <= 'Z' ? path[n] + 32 : path[n]);
    low[n] = 0;
    if (kind == FK_DIR) return 11;
    if (has(low, "song") || has(low, "music") || has(low, "phosphor") || has(low, "afterglow") || has(low, "audio")) return 3;
    if (has(low, "game") || has(low, "invader") || has(low, "tetr") || has(low, "prism")) return 1;
    if (has(low, "3d") || has(low, "cube")) return 13;
    switch (kind)
    {
        case FK_ASM: return 5;
        case FK_C: case FK_LUA: return 2;
        case FK_BAS: return 4;
        case FK_TEXT: case FK_H: return 10;
        case FK_IMG: return 9;
    }
    return 0;
}

static void panel_layout(void)
{
    Stack *st = &desk.st[st_open];
    pn_n = stack_list(st_open, pn_items);
    pn_cols = pn_n <= 4 ? (pn_n < 3 ? 3 : pn_n) : pn_n <= 16 ? 4 : (pn_n + 3) / 4;
    int rows = pn_n ? (pn_n + pn_cols - 1) / pn_cols : 1;
    pn_w = pn_cols * CELL_W + 12;
    pn_h = rows * CELL_H + 34;
    pn_x = st->x + 18 > SCREEN_W / 2 ? st->x - pn_w - 12 : st->x + 48;
    if (pn_x < 4) pn_x = 4;
    if (pn_x + pn_w > SCREEN_W - 4) pn_x = SCREEN_W - 4 - pn_w;
    pn_y = st->y + 20 - pn_h / 2;
    if (pn_y > DESK_BOTTOM - pn_h) pn_y = DESK_BOTTOM - pn_h;
    if (pn_y < DESK_TOP + 2) pn_y = DESK_TOP + 2;
}

static void cell_pos(int k, int *x, int *y)
{
    *x = pn_x + 6 + k % pn_cols * CELL_W;
    *y = pn_y + 18 + k / pn_cols * CELL_H;
}

static int panel_item_at(int mx, int my)
{
    if (st_open < 0 || !st_goal || st_t < 200) return -1;
    for (int k = 0; k < pn_n; k++)
    {
        int x, y;
        cell_pos(k, &x, &y);
        if (inside(mx, my, x, y, CELL_W, CELL_H)) return k;
    }
    return -1;
}

void stack_open(int s)
{
    if (st_open >= 0 && st_open != s) desk_dirty = 1;
    st_open = s;
    st_goal = 1;
    st_t = 0;
    pk_kind = ren_kind = 0;
    panel_layout();
    int cx = desk.st[s].x + 6, cy = desk.st[s].y + 8;
    for (int k = 0; k < pn_n; k++)
    {
        int i = pn_items[k];
        ln_x[i] = cx * 16;
        ln_y[i] = cy * 16;
        ln_vx[i] = ln_vy[i] = 0;
        ln_wait[i] = k * 2;             /* they leave the drawer one after another */
    }
    spawn_sparks(cx + 12, cy + 4, 12, 0);
    desk_dirty = 1;
}

void stack_close(void)
{
    if (st_open < 0) return;
    if (ren_kind == 1) ren_kind = 0;
    pk_kind = 0;
    st_goal = 0;
    for (int k = 0; k < pn_n; k++) ln_wait[pn_items[k]] = (pn_n - 1 - k);
    desk_dirty = 1;
}

/* ---------------------------------------------------------------- actions */

static void link_launch(int i)
{
    Link *l = &desk.ln[i];
    int x, y, k = 0;
    while (k < pn_n && pn_items[k] != i) k++;
    cell_pos(k, &x, &y);
    x += CELL_W / 2 - 24;
    zoom_box(x + 12, y + 2, 24, 24, SCREEN_W / 2 - 60, SCREEN_H / 2 - 40, 120, 80);
    spawn_sparks(x + 24, y + 14, 24, 0);
    stack_close();
    if (l->kind == FK_DIR) { open_drawer(l->path, x + 24, y + 14); return; }
    if (!c93_file_exists(l->path)) { toast("The shortcut's file is gone", K_RED); return; }
    if (l->kind == FK_ASM || l->kind == FK_C || l->kind == FK_BAS || l->kind == FK_LUA) { st_open = -1; request_run(l->path); return; }
    if (l->kind == FK_IMG || l->kind == FK_FONT) { toast("Images and fonts are used by programs", K_AMBER); return; }
    open_text(l->path, x + 24, y + 14);
}

static void link_add_to(int s)
{
    int idx[MAX_LINKS], n = stack_list(s, idx);
    Stack *st = &desk.st[s];
    for (int k = 0; k < n; k++)
        if (!strcmp(desk.ln[idx[k]].path, add_path))
        {
            st_bounce[s] = 20;
            toast("It is already in that stack", K_AMBER);
            return;
        }
    if (n >= STACK_MAX) { toast("That stack is full", K_RED); return; }
    int kind = c93_dir_exists(add_path) ? FK_DIR : file_kind(add_path);
    int i = link_new(s, add_path, "", link_icon_for(add_path, kind), kind);
    if (i < 0) { toast("The desktop is full (32 shortcuts)", K_RED); return; }
    desk_save();
    zoom_box(mouse_x - 10, mouse_y - 6, 20, 12, st->x, st->y + 12, 36, 20);
    spawn_sparks(st->x + 18, st->y + 14, 28, 0);
    st_bounce[s] = 20;
    if (st_open == s) stack_open(s);
    desk_dirty = 1;
    char msg[64];
    strcpy(msg, desk.ln[i].name);
    strcat(msg, " added to ");
    strcat(msg, st->name);
    toast(msg, ACC(10));
}

static void ren_start(int kind, int target)
{
    ren_kind = kind;
    ren_target = target;
    ren_fresh = 1;
    strcpy(ren_buf, kind == 1 ? desk.ln[target].name : desk.st[target].name);
    desk_dirty = 1;
}

static void ren_commit(void)
{
    if (!ren_kind) return;
    if (ren_buf[0])
    {
        strcpy(ren_kind == 1 ? desk.ln[ren_target].name : desk.st[ren_target].name, ren_buf);
        desk_save();
    }
    ren_kind = 0;
    desk_dirty = 1;
}

static void picker_open(int kind, int target, int ax, int ay)
{
    pk_kind = kind;
    pk_target = target;
    pk_t = 0;
    pk_w = kind == 1 ? 8 * 28 + 12 : COLOURS * 42 + 12;
    pk_h = kind == 1 ? 2 * 28 + 34 : 48 + 34;
    pk_x = ax - pk_w / 2;
    if (pk_x < 4) pk_x = 4;
    if (pk_x + pk_w > SCREEN_W - 4) pk_x = SCREEN_W - 4 - pk_w;
    pk_y = ay + pk_h + 8 < DESK_BOTTOM ? ay + 8 : ay - pk_h - 8;
    if (pk_y < DESK_TOP + 2) pk_y = DESK_TOP + 2;
}

static int picker_cell(int mx, int my)
{
    int n = pk_kind == 1 ? ICONS : COLOURS, cw = pk_kind == 1 ? 28 : 42, ch = pk_kind == 1 ? 28 : 48, cols = pk_kind == 1 ? 8 : COLOURS;
    for (int k = 0; k < n; k++)
        if (inside(mx, my, pk_x + 6 + k % cols * cw, pk_y + 18 + k / cols * ch, cw, ch)) return k;
    return -1;
}

static void stack_delete(int s)
{
    for (int i = 0; i < MAX_LINKS; i++)
        if (desk.ln[i].used && desk.ln[i].stack == s) desk.ln[i].used = 0;
    if (st_open == s) st_open = -1;
    desk.st[s].used = 0;
    spawn_sparks(desk.st[s].x + 18, desk.st[s].y + 20, 40, 0);
    ripple(desk.st[s].x + 18, desk.st[s].y + 20);
    desk_save();
    desk_dirty = 1;
}

static void stacks_arrange(void)
{
    int slot = 0;
    for (int s = 0; s < MAX_STACKS; s++)
        if (desk.st[s].used)
        {
            int x0 = desk.st[s].x, y0 = desk.st[s].y;
            stack_home(slot++, &desk.st[s].x, &desk.st[s].y);
            zoom_box(x0, y0 + 12, 36, 20, desk.st[s].x, desk.st[s].y + 12, 36, 20);
        }
    desk_save();
    desk_dirty = 1;
}

static void new_stack_and_name(void)
{
    int used = 0;
    for (int s = 0; s < MAX_STACKS; s++) used += desk.st[s].used;
    int s = stack_new("New stack", used * 3 + 2);
    if (s < 0) { toast("Eight stacks is the limit", K_RED); return; }
    spawn_sparks(desk.st[s].x + 18, desk.st[s].y + 20, 30, 0);
    st_bounce[s] = 20;
    desk_save();
    ren_start(2, s);
}

/* Builds a menu of stack names (all but `skip`) plus "New stack..." */
static int stack_menu_items(int skip)
{
    int n = 0;
    for (int s = 0; s < MAX_STACKS; s++)
        if (desk.st[s].used && s != skip)
        {
            pick_items[n] = desk.st[s].name;
            pick_map[n++] = s;
        }
    pick_items[n] = "+ New stack";
    pick_map[n++] = -1;
    return n;
}

/* Drawers > Add to desktop */
void link_add(const char *path)
{
    if (strlen(path) >= LINK_PATH) { toast("That path is too long for a shortcut", K_RED); return; }
    strcpy(add_path, path);
    int n = 0, only = -1;
    for (int s = 0; s < MAX_STACKS; s++)
        if (desk.st[s].used) { n++; only = s; }
    if (n == 0) only = stack_new("Shortcuts", 0);
    if (n <= 1) { link_add_to(only); return; }
    popup_menu(mouse_x, mouse_y, pick_items, stack_menu_items(-1), 330);
}

static const char *link_items[7] = { "Open", "Edit in Scribe", "Rename", "Change icon...", "Move to...", "-", "Remove shortcut" };
static const char *stack_items[6] = { "Open", "Rename", "Colour...", "New stack", "-", "Delete stack" };
static const char *desk_items[2] = { "New stack", "Arrange stacks" };

static void link_moved_to(int t)
{
    Link *l = &desk.ln[menu_link];
    int x = ln_x[menu_link] / 16, y = ln_y[menu_link] / 16;
    l->stack = (unsigned char)t;
    zoom_box(x, y, 24, 24, desk.st[t].x, desk.st[t].y + 12, 36, 20);
    spawn_sparks(x + 12, y + 12, 16, 0);
    st_bounce[t] = 20;
    desk_save();
    panel_layout();
    desk_dirty = 1;
}

/* Right-click menu choices (tags 300-350) */
void links_menu(int tag, int item)
{
    if (tag == 300)
    {
        Link *l = &desk.ln[menu_link];
        int k = 0, x, y;
        while (k < pn_n && pn_items[k] != menu_link) k++;
        cell_pos(k, &x, &y);
        x += CELL_W / 2 - 24;
        switch (item)
        {
            case 0: link_launch(menu_link); break;
            case 1:
                if (l->kind == FK_DIR) toast("Folders open in Drawers", K_AMBER);
                else { stack_close(); open_text(l->path, x + 24, y + 14); }
                break;
            case 2: ren_start(1, menu_link); break;
            case 3: picker_open(1, menu_link, x + 24, pn_y + pn_h - 8); break;
            case 4: popup_menu(mouse_x, mouse_y, pick_items, stack_menu_items(l->stack), 340); break;
            case 6:
                l->used = 0;
                spawn_sparks(x + 24, y + 14, 30, 0);
                ripple(x + 24, y + 14);
                desk_save();
                panel_layout();
                desk_dirty = 1;
                break;
        }
    }
    else if (tag == 310)
    {
        Stack *st = &desk.st[menu_stack];
        int idx[MAX_LINKS], n = stack_list(menu_stack, idx);
        switch (item)
        {
            case 0: if (st_open == menu_stack && st_goal) stack_close(); else stack_open(menu_stack); break;
            case 1: ren_start(2, menu_stack); break;
            case 2: picker_open(2, menu_stack, st->x + 18, st->y + 46); break;
            case 3: new_stack_and_name(); break;
            case 5:
                if (!n) { stack_delete(menu_stack); break; }
                strcpy(del_label, "Delete with ");
                fmt_int(del_label + strlen(del_label), n, 0);
                strcat(del_label, n == 1 ? " shortcut" : " shortcuts");
                pick_items[0] = del_label;
                pick_items[1] = "Keep it";
                popup_menu(mouse_x, mouse_y, pick_items, 2, 350);
                break;
        }
    }
    else if (tag == 320)
    {
        if (item == 0) new_stack_and_name();
        else stacks_arrange();
    }
    else if (tag == 330 || tag == 340)
    {
        int t = pick_map[item];
        if (t < 0)
        {
            int used = 0;
            for (int s = 0; s < MAX_STACKS; s++) used += desk.st[s].used;
            t = stack_new("New stack", used * 3 + 2);
            if (t < 0) { toast("Eight stacks is the limit", K_RED); return; }
            ren_start(2, t);
        }
        if (tag == 330) link_add_to(t);
        else if (stack_list(t, pn_items) >= STACK_MAX) { panel_layout(); toast("That stack is full", K_RED); }
        else link_moved_to(t);
    }
    else if (tag == 350 && item == 0)
        stack_delete(menu_stack);
}

/* ---------------------------------------------------------------- input */

/* Desktop click on a stack: left starts a drag (a click without moving opens it), right opens its menu */
void stack_press(int s, int right)
{
    if (right)
    {
        menu_stack = s;
        popup_menu(mouse_x, mouse_y, stack_items, 6, 310);
        return;
    }
    st_drag = s;
    st_moved = 0;
    st_grab_x = mouse_x - desk.st[s].x;
    st_grab_y = mouse_y - desk.st[s].y;
}

void desk_menu(void)
{
    popup_menu(mouse_x, mouse_y, desk_items, 2, 320);
}

/* Returns 1 if the stacks (dragging, the open panel or a picker) took this frame's mouse input */
int stacks_input(void)
{
    int h = stack_at(mouse_x, mouse_y);
    if (h != st_hover) { st_hover = h; desk_dirty = 1; }

    if (st_drag >= 0)
    {
        Stack *st = &desk.st[st_drag];
        if (mouse_b & 1)
        {
            int nx = mouse_x - st_grab_x, ny = mouse_y - st_grab_y;
            if (!st_moved && abs(nx - st->x) + abs(ny - st->y) > 3) { st_moved = 1; if (st_open == st_drag) stack_close(); }
            if (st_moved)
            {
                nx = nx < 4 ? 4 : nx > SCREEN_W - 42 ? SCREEN_W - 42 : nx;
                ny = ny < DESK_TOP ? DESK_TOP : ny > DESK_BOTTOM - 46 ? DESK_BOTTOM - 46 : ny;
                if (nx != st->x || ny != st->y) { st->x = nx; st->y = ny; desk_dirty = 1; }
            }
            return 1;
        }
        if (st_moved) { desk_save(); ripple(st->x + 18, st->y + 22); }
        else if (st_open == st_drag && st_goal) stack_close();
        else stack_open(st_drag);
        st_drag = -1;
        desk_dirty = 1;
        return 1;
    }

    if (pk_kind)
    {
        if (!clicked && !rclicked) return 1;
        int k = picker_cell(mouse_x, mouse_y);
        if (k >= 0 && clicked)
        {
            if (pk_kind == 1) desk.ln[pk_target].icon = (unsigned char)k;
            else desk.st[pk_target].color = (unsigned char)k;
            spawn_sparks(mouse_x, mouse_y, 20, 0);
            desk_save();
            desk_dirty = 1;
        }
        if (k >= 0 || !inside(mouse_x, mouse_y, pk_x, pk_y, pk_w, pk_h)) pk_kind = 0;
        return 1;
    }

    if (st_open >= 0 && st_goal)
    {
        int in = inside(mouse_x, mouse_y, pn_x, pn_y, pn_w, pn_h);
        if (!clicked && !rclicked) return in;
        ren_commit();
        if (in)
        {
            int k = panel_item_at(mouse_x, mouse_y);
            if (k >= 0 && rclicked)
            {
                menu_link = pn_items[k];
                popup_menu(mouse_x, mouse_y, link_items, 7, 300);
            }
            else if (k >= 0) link_launch(pn_items[k]);
            return 1;
        }
        int on_own = clicked && stack_at(mouse_x, mouse_y) == st_open;   /* a right-click goes on to the stack's menu */
        stack_close();
        return on_own;
    }
    if ((clicked || rclicked) && ren_kind) ren_commit();
    return 0;
}

/* Returns 1 if the stacks took this frame's keys (renaming, or Escape closing a picker or the panel) */
int stacks_key(void)
{
    if (ren_kind)
    {
        int n = strlen(ren_buf), max = ren_kind == 1 ? 19 : 15, sh = key_down(16);
        if (key_pressed(C93_KEY_ESCAPE)) { ren_kind = 0; desk_dirty = 1; return 1; }
        if (key_pressed(13)) { ren_commit(); return 1; }
        if (key_pressed(8)) { if (ren_fresh) n = 0; else if (n) n--; ren_buf[n] = 0; ren_fresh = 0; }
        for (int k = 32; k < 256; k++)
            if (key_pressed(k))
            {
                int c = key_char(k, sh);
                if (!c) continue;
                if (ren_fresh) { n = 0; ren_fresh = 0; }
                if (n < max) { ren_buf[n++] = (char)c; ren_buf[n] = 0; }
            }
        return 1;
    }
    if (key_pressed(C93_KEY_ESCAPE))
    {
        if (pk_kind) { pk_kind = 0; return 1; }
        if (st_open >= 0 && st_goal) { stack_close(); return 1; }
    }
    return 0;
}

/* ---------------------------------------------------------------- the top layer: panel, picker, rename field */

static void draw_rename(int x, int y, int w)
{
    c93_fill_round_rect(P_TOP, x + 1, y + 2, w, 12, K_SHADOW, 3);
    c93_fill_round_rect(P_TOP, x, y, w, 12, N(0), 3);
    c93_round_rect(P_TOP, x, y, w, 12, K_SNAP, 3);
    int tw = txt_w(F_S, ren_buf), tx = x + w / 2 - tw / 2;
    if (tx < x + 3) tx = x + 3;
    if (ren_fresh && tw) c93_fill_rect(P_TOP, tx - 1, y + 2, tw + 2, 9, K_SEL);
    txt_clip(P_TOP, F_S, tx, y + 2, K_WHITE, ren_buf, w - 6);
    if ((frame >> 4) & 1)
        c93_fill_rect(P_TOP, tx + (tw < w - 8 ? tw : w - 8) + 1, y + 2, 1, 9, ACC(12));
}

/* Returns how many shortcuts are still flying back while the stack closes */
static int draw_panel(void)
{
    Stack *st = &desk.st[st_open];
    int L = K_STACK + st->color * 3, M = L + 1, D = L + 2;
    int cx = st->x + 18, cy = st->y + 20;

    /* the panel grows out of the drawer */
    int e = st_t;
    int x = cx + (pn_x - cx) * e / 256, y = cy + (pn_y - cy) * e / 256, w = pn_w * e / 256, h = pn_h * e / 256;
    if (w > 10 && h > 10)
    {
        c93_fill_round_rect(P_TOP, x + 3, y + 4, w, h, K_SHADOW, 7);
        c93_fill_round_rect(P_TOP, x, y, w, h, N(1), 7);
        c93_round_rect(P_TOP, x, y, w, h, K_PULSE, 7);
        c93_round_rect(P_TOP, x + 1, y + 1, w - 2, h - 2, N(3), 6);
        if (e > 200)
        {
            /* the notch that points at the drawer */
            int left = pn_x > st->x, nx = left ? pn_x - 1 : pn_x + pn_w, ny = cy - 6;
            if (ny < pn_y + 18) ny = pn_y + 18;
            if (ny > pn_y + pn_h - 20) ny = pn_y + pn_h - 20;
            for (int i = 0; i < 6; i++)
            {
                c93_fill_rect(P_TOP, left ? nx - i : nx + i, ny + i, 1, 12 - i * 2, i == 5 ? K_PULSE : N(1));
                c93_fill_rect(P_TOP, left ? nx - i : nx + i, ny + i, 1, 1, K_PULSE);
                c93_fill_rect(P_TOP, left ? nx - i : nx + i, ny + 11 - i, 1, 1, K_PULSE);
            }

            /* header in the stack's colour, with a glint sweeping across it */
            c93_fill_round_rect(P_TOP, pn_x + 3, pn_y + 3, pn_w - 6, 13, M, 4);
            c93_fill_rect(P_TOP, pn_x + 6, pn_y + 3, pn_w - 12, 1, L);
            c93_fill_rect(P_TOP, pn_x + 6, pn_y + 15, pn_w - 12, 1, D);
            int gx = pn_x + (frame * 3) % (pn_w + 120) - 40;
            for (int r = 0; r < 11; r++)
            {
                int px = gx + (10 - r);
                if (px > pn_x + 5 && px < pn_x + pn_w - 10) c93_fill_rect(P_TOP, px, pn_y + 4 + r, 4, 1, L);
            }
            txt_shadow(P_TOP, F_S, pn_x + 9, pn_y + 6, K_WHITE, st->name);
            char num[16];
            fmt_int(num, pn_n, 0);
            strcat(num, pn_n == 1 ? " item" : " items");
            txt(P_TOP, F_S, pn_x + pn_w - 9 - txt_w(F_S, num), pn_y + 6, D, num);

            /* footer: the hovered shortcut's target, or a hint */
            const char *foot = pn_hover >= 0 ? desk.ln[pn_items[pn_hover]].path : pn_n ? "Right-click for options" : "";
            c93_fill_rect(P_TOP, pn_x + 6, pn_y + pn_h - 15, pn_w - 12, 1, N(3));
            txt_clip(P_TOP, F_S, pn_x + 8, pn_y + pn_h - 11, pn_hover >= 0 ? ACC(11) : N(8), foot, pn_w - 16);
            if (!pn_n)
            {
                txt_center(P_TOP, F_S, pn_x + pn_w / 2, pn_y + 24, N(12), "Empty stack");
                txt_center(P_TOP, F_S, pn_x + pn_w / 2, pn_y + 36, N(8), "Right-click a file");
                txt_center(P_TOP, F_S, pn_x + pn_w / 2, pn_y + 46, N(8), "in Drawers > Add");
            }
        }
    }

    /* the shortcuts spring out to their cells (or back into the drawer) */
    int flying = 0;
    for (int k = 0; k < pn_n; k++)
    {
        int i = pn_items[k], tx, ty;
        cell_pos(k, &tx, &ty);
        tx += (CELL_W - 24) / 2;
        ty += 2;
        if (!st_goal) { tx = st->x + 6; ty = st->y + 8; }
        if (ln_wait[i] > 0) { ln_wait[i]--; if (st_goal) continue; }
        else
        {
            ln_vx[i] = (ln_vx[i] + (tx * 16 - ln_x[i]) / 4) * 176 / 256;
            ln_vy[i] = (ln_vy[i] + (ty * 16 - ln_y[i]) / 4) * 176 / 256;
            ln_x[i] += ln_vx[i];
            ln_y[i] += ln_vy[i];
        }
        int px = ln_x[i] / 16, py = ln_y[i] / 16;
        int settled = st_goal && abs(px - tx) < 2 && abs(py - ty) < 2;
        if (!st_goal && abs(px - tx) < 5 && abs(py - ty) < 5) continue;
        flying += !st_goal;
        int hot = settled && k == pn_hover;
        if (hot)
        {
            cell_pos(k, &tx, &ty);
            c93_fill_round_rect(P_TOP, tx + 1, ty, CELL_W - 2, CELL_H - 1, K_HOT, 5);
            c93_round_rect(P_TOP, tx + 1, ty, CELL_W - 2, CELL_H - 1, K_GLOW, 5);
            py -= 2 + isin(frame * 8) * 2 / 127;
        }
        draw_icon_shadowed(P_TOP, desk.ln[i].icon, px, py, 2);
        if (settled && !(ren_kind == 1 && ren_target == i))
        {
            cell_pos(k, &tx, &ty);
            const char *nm = desk.ln[i].name;
            int tw = txt_w(F_S, nm);
            if (tw > CELL_W - 2) txt_clip(P_TOP, F_S, tx + 1, ty + 29, hot ? K_WHITE : N(13), nm, CELL_W - 2);
            else txt_center(P_TOP, F_S, tx + CELL_W / 2, ty + 29, hot ? K_WHITE : N(13), nm);
            if (hot && tw > CELL_W - 2)     /* the whole name in a pill over a cut label */
            {
                int px0 = tx + CELL_W / 2 - tw / 2 - 5;
                if (px0 < 2) px0 = 2;
                if (px0 + tw + 10 > SCREEN_W - 2) px0 = SCREEN_W - 12 - tw;
                c93_fill_round_rect(P_TOP, px0, ty + 27, tw + 10, 12, N(0), 4);
                c93_round_rect(P_TOP, px0, ty + 27, tw + 10, 12, K_GLOW, 4);
                txt(P_TOP, F_S, px0 + 5, ty + 29, K_WHITE, nm);
            }
        }
    }
    return flying;
}

static void draw_picker(void)
{
    int e = pk_t, cx = pk_x + pk_w / 2, cy = pk_y + pk_h / 2;
    int w = pk_w * e / 256, h = pk_h * e / 256;
    c93_fill_round_rect(P_TOP, cx - w / 2 + 3, cy - h / 2 + 4, w, h, K_SHADOW, 7);
    c93_fill_round_rect(P_TOP, cx - w / 2, cy - h / 2, w, h, N(2), 7);
    c93_round_rect(P_TOP, cx - w / 2, cy - h / 2, w, h, K_SNAP, 7);
    if (e < 230) return;
    int hov = picker_cell(mouse_x, mouse_y);
    int cur = pk_kind == 1 ? desk.ln[pk_target].icon : desk.st[pk_target].color;
    txt(P_TOP, F_S, pk_x + 8, pk_y + 5, N(15), pk_kind == 1 ? "Choose an icon" : "Choose a colour");
    const char *nm = pk_kind == 1 ? icon_names[hov >= 0 ? hov : cur] : colour_names[hov >= 0 ? hov : cur];
    txt(P_TOP, F_S, pk_x + pk_w - 8 - txt_w(F_S, nm), pk_y + 5, ACC(11), nm);
    int n = pk_kind == 1 ? ICONS : COLOURS;
    for (int k = 0; k < n; k++)
    {
        int x = pk_x + 6 + (pk_kind == 1 ? k % 8 * 28 : k * 42), y = pk_y + 18 + (pk_kind == 1 ? k / 8 * 28 : 0);
        int cw = pk_kind == 1 ? 28 : 42, ch = pk_kind == 1 ? 28 : 48;
        if (k == hov) c93_fill_round_rect(P_TOP, x, y, cw - 1, ch - 1, K_HOT, 5);
        if (k == cur) c93_round_rect(P_TOP, x, y, cw - 1, ch - 1, K_PULSE, 5);
        int bob = k == hov ? 1 + isin(frame * 10) * 2 / 127 : 0;
        if (pk_kind == 1) draw_icon_shadowed(P_TOP, k, x + 2, y + 2 - bob, 2);
        else draw_drawer(P_TOP, x + 3, y + 4 - bob, k, 0, -1);
    }
    txt(P_TOP, F_S, pk_x + 8, pk_y + pk_h - 12, N(8), "Click to apply - Esc closes");
}

void draw_stacks_top(void)
{
    for (int s = 0; s < MAX_STACKS; s++)
        if (st_bounce[s] > 0) { st_bounce[s]--; desk_dirty = 1; }

    if (st_open >= 0)
    {
        if (!desk.st[st_open].used) st_open = -1;
        else
        {
            st_t += st_goal ? (256 - st_t) * 80 / 256 + 2 : -(st_t * 80 / 256 + 2);
            st_t = st_t > 256 ? 256 : st_t < 0 ? 0 : st_t;
            panel_layout();
            int hv = panel_item_at(mouse_x, mouse_y);
            if (pk_kind || popup_open) hv = pn_hover;        /* keep the item a menu or picker is about */
            pn_hover = hv;
            if (!draw_panel() && !st_goal && !st_t) { st_open = -1; desk_dirty = 1; }
        }
    }
    if (st_open < 0) pn_hover = -1;

    if (ren_kind == 1 && st_open >= 0 && st_goal)
    {
        int k = 0, x, y;
        while (k < pn_n && pn_items[k] != ren_target) k++;
        if (k < pn_n)
        {
            cell_pos(k, &x, &y);
            int w = 92, rx = x + CELL_W / 2 - w / 2;
            if (rx < 4) rx = 4;
            if (rx + w > SCREEN_W - 4) rx = SCREEN_W - 4 - w;
            draw_rename(rx, y + 28, w);
        }
        else ren_kind = 0;
    }
    else if (ren_kind == 1) ren_kind = 0;
    if (ren_kind == 2)
    {
        int rx = desk.st[ren_target].x + 18 - 40;
        if (rx < 4) rx = 4;
        if (rx + 80 > SCREEN_W - 4) rx = SCREEN_W - 84;
        draw_rename(rx, desk.st[ren_target].y + 33, 80);
    }

    if (pk_kind)
    {
        pk_t += (256 - pk_t) * 100 / 256 + 4;
        if (pk_t > 256) pk_t = 256;
        draw_picker();
    }
}
