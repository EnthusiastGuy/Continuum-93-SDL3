/*
 * PRISMFALL app flow: title + attract demo, menus, mode select with rule presets, options, control
 * remapping, records, help, pause and results. Navigation goes through in_menu_pressed so the keyboard
 * and every gamepad work everywhere.
 */

enum { UI_TITLE, UI_MENU, UI_MODES, UI_VERSUS, UI_OPTIONS, UI_CONTROLS, UI_RECORDS, UI_HELP, UI_GAME, UI_PAUSE, UI_RESULTS };
enum { PRE_CUSTOM, PRE_MODERN, PRE_CLASSIC, PRE_ARCADE, PRE_PENTO, PRE_COUNT };

static int ui_screen, ui_next, ui_trans;        /* ui_trans: 1..24 while a wipe runs (screen swaps at 12) */
static int ui_t;                                /* frames on the current screen */
static int ui_sel[16];                          /* cursor per screen */
static int ui_idle;
static int ui_quit_ask, ui_quit_sel;
static int ui_preset;
static int ui_opt_page, ui_opt_scroll, ui_opt_from_game;
static int ui_ctl_tab, ui_ctl_col, ui_capture, ui_cap_t;
static int ui_rec_mode, ui_help_page;
static int ui_over_t, ui_last_mode;
static int ui_rules_saved;
static Settings ui_saved;
static int ui_title_x[10], ui_title_y[10], ui_title_p[10], ui_title_r[10];

static const char *ui_preset_name[PRE_COUNT] = { "YOUR OPTIONS", "MODERN", "CLASSIC 8-BIT", "ARCADE MASTER", "PENTO PARTY" };
static const char *ui_preset_help[PRE_COUNT] =
{
    "Plays with the rules set in OPTIONS.",
    "Guideline: SRS kicks, 7-bag, hold, ghost, T-spins, 5 next.",
    "8-bit era: no hold, no ghost, no kicks, one next, slow shift.",
    "Arcade: ARS rotation, history randomizer, sonic drop, IRS.",
    "Modern rules with pentominoes on a 12-wide field. All-spins!",
};

/* ------------------------------------------------------------------------------------------ helpers */

/* snd_music_set numbering = cfg.music_track (0 follows the setting; AUTO picks by mode, -1 off) */
static int ui_music(int def) { return cfg.music_track == 0 ? def : 0; }
static int ui_game_track(int mode) { return 0; }

static void ui_go(int screen)
{
    if (ui_trans) return;
    ui_next = screen;
    ui_trans = 1;
}

static void ui_enter(int screen)
{
    ui_screen = screen;
    ui_t = 0;
    ui_idle = 0;
    if (screen == UI_TITLE || screen == UI_MENU) snd_music_set(ui_music(1));
}

static int ui_any_input(void)
{
    int pad, b;
    return in_any_key_pressed() || in_any_pad_pressed(&pad, &b);
}

/* Moves a cursor with up/down, wrapping; returns 1 when it moved */
static int ui_nav(int *sel, int count)
{
    if (in_menu_pressed(ACT_UP)) { *sel = *sel > 0 ? *sel - 1 : count - 1; snd_ui(SNDUI_MOVE); return 1; }
    if (in_menu_pressed(ACT_SOFT)) { *sel = *sel < count - 1 ? *sel + 1 : 0; snd_ui(SNDUI_MOVE); return 1; }
    return 0;
}

/* -1 / +1 from left / right, 0 otherwise */
static int ui_lr(void)
{
    if (in_menu_pressed(ACT_LEFT)) return -1;
    if (in_menu_pressed(ACT_RIGHT)) return 1;
    return 0;
}

static int ui_wrap_val(int v, int d, int lo, int hi)
{
    v += d;
    if (v > hi) v = lo;
    if (v < lo) v = hi;
    return v;
}

/* Word-wrapped text; returns the y after the last line */
static int ui_wrap(int x, int y, int w, int scale, int color, const char *s)
{
    char line[80], word[40];
    int n = 0;
    line[0] = 0;
    while (*s)
    {
        int k = 0;
        while (*s == ' ') s++;
        while (*s && *s != ' ' && k < 39) word[k++] = *s++;
        word[k] = 0;
        if (!k) break;
        char test[80];
        strcpy(test, line);
        if (n) strcat(test, " ");
        strcat(test, word);
        if (n && dr_text_w(scale, test) > w)
        {
            dr_text(x, y, scale, color, line);
            y += dr_text_h(scale) + 2;
            strcpy(line, word);
        }
        else strcpy(line, test);
        n = strlen(line);
    }
    if (n) { dr_text(x, y, scale, color, line); y += dr_text_h(scale) + 2; }
    return y;
}

/* A menu row: animated highlight bar with a bouncing cursor */
static void ui_row(int x, int y, int w, int selected, const char *label, const char *value)
{
    if (selected)
    {
        int pulse = (frame * 2) & 31;
        pulse = pulse < 16 ? pulse : 31 - pulse;
        c93_fill_round_rect(PAGE, x - 4, y - 3, w + 8, 15, PAL_GLOW + 4 + pulse / 4, 4);
        c93_fill_rect(PAGE, x - 4, y + 11, w + 8, 1, COL_ACCENT);
        int bx = x - 12 + ((frame / 4) & 3 ? 0 : 1) - (((frame >> 3) & 1));
        dr_text(bx, y, 1, COL_ACCENT, ">");
    }
    dr_text_shadow(x, y, 1, selected ? COL_WHITE : COL_TEXT, label);
    if (value)
    {
        int vw = dr_text_w(1, value);
        int vx = x + w - vw;
        if (selected) { dr_text(vx - 10, y, 1, COL_ACCENT, "<"); dr_text(x + w + 2, y, 1, COL_ACCENT, ">"); }
        dr_text_shadow(vx, y, 1, selected ? COL_ACCENT2 : COL_DIM, value);
    }
}

/* Block-art logo from the built-in 5x7 font: letters drop in one by one and bounce */
static void ui_logo(int cy, int bs, int intro)
{
    const char *s = "PRISMFALL";
    int n = 9, lw = 6 * bs;
    int x0 = (SCR_W - n * lw + bs) / 2;
    int shine = (frame * 3) % 600;                                /* a white sweep every few seconds */
    for (int i = 0; i < n; i++)
    {
        int t = intro - i * 5, dy = 0;
        if (t < 0) continue;
        if (t < 18) dy = -(18 - t) * (18 - t) * 12 / 18;
        else if (t < 30) { int k = t - 18; dy = -(k * (12 - k)) / 6; }
        const unsigned char *g = __c93_font + (s[i] - 32) * 7;
        int slot = (i + frame / 40) % 8;
        for (int row = 0; row < 7; row++)
            for (int col = 0; col < 5; col++)
                if (g[row] & (16 >> col))
                {
                    int x = x0 + i * lw + col * bs, y = cy + row * bs + dy;
                    int fl = iabs(x + y / 2 - shine) < bs ? DRB_FLASH : 0;
                    c93_fill_rect(PAGE, x + bs / 2, y + bs / 2, bs, bs, COL_BLACK);   /* drop shadow */
                    dr_block(x, y, bs, slot, cfg.block_style, fl);
                }
    }
}

static void ui_falling_pieces(void)
{
    for (int i = 0; i < 10; i++)
    {
        int xs[MAX_CELLS], ys[MAX_CELLS];
        int n = eng_piece_cells(ui_title_p[i], ui_title_r[i] & 3, xs, ys);
        int slot = eng_piece_color(ui_title_p[i]) & 7;
        int bs = 10 + (i & 3) * 2;
        for (int k = 0; k < n; k++)
            dr_block(ui_title_x[i] + xs[k] * bs, ui_title_y[i] / 4 + ys[k] * bs, bs, slot, cfg.block_style, DRB_DIM);
        ui_title_y[i] += 2 + (i & 3);
        if ((frame + i * 13) % 50 == 0) ui_title_r[i]++;
        if (ui_title_y[i] / 4 > SCR_H) { ui_title_y[i] = -240; ui_title_x[i] = rnd(SCR_W - 40); ui_title_p[i] = rnd(7); }
    }
}

static void ui_header(const char *title)
{
    dr_text_shadow((SCR_W - dr_text_w(3, title)) / 2, 8, 3, COL_ACCENT, title);
    c93_fill_rect(PAGE, 40, 28, SCR_W - 80, 1, COL_PANEL_EDGE);
    for (int i = 0; i < 16; i++) c93_fill_rect(PAGE, 40 + i * (SCR_W - 80) / 16, 28, (SCR_W - 80) / 16, 1, PAL_RAINBOW + ((i + frame / 2) & 15));
}

static void ui_footer(const char *s)
{
    c93_fill_rect(PAGE, 0, SCR_H - 14, SCR_W, 14, COL_BLACK);
    dr_text_center(SCR_H - 11, 1, COL_DIM, s);
}

static void ui_format_record(int mode, int value, char *out)
{
    int keep = game.mode;
    game.mode = mode;                                           /* eng_result_is_time asks about game.mode */
    if (value <= 0) strcpy(out, "---");
    else if (eng_result_is_time()) fmt_time(out, value);
    else fmt_int(out, value, 1);
    game.mode = keep;
}

/* ------------------------------------------------------------------------------------------ rule presets */

/* The gameplay fields a preset may change (restored after the game so OPTIONS stay as the user left them) */
static void ui_rules_copy(Settings *d, const Settings *s)
{
    d->rotation = s->rotation; d->randomizer = s->randomizer; d->piece_set = s->piece_set; d->next_count = s->next_count;
    d->hold = s->hold; d->ghost = s->ghost; d->hard_drop = s->hard_drop; d->up_action = s->up_action;
    d->lock_delay = s->lock_delay; d->lock_reset = s->lock_reset; d->das = s->das; d->arr = s->arr;
    d->soft_speed = s->soft_speed; d->are = s->are; d->clear_delay = s->clear_delay; d->gravity_mode = s->gravity_mode;
    d->board_w = s->board_w; d->board_h = s->board_h; d->irs = s->irs; d->rot180 = s->rot180; d->spins = s->spins;
    d->scoring = s->scoring; d->big = s->big; d->visibility = s->visibility; d->cascade = s->cascade; d->powerups = s->powerups;
}

static void ui_apply_preset(int pre)
{
    if (pre == PRE_CUSTOM) return;
    Settings def;
    ui_saved = cfg;
    ui_rules_saved = 1;
    set_defaults(&def);
    ui_rules_copy(&cfg, &def);                                  /* MODERN baseline */
    if (pre == PRE_CLASSIC)
    {
        cfg.rotation = 3; cfg.randomizer = 3; cfg.next_count = 1; cfg.hold = 0; cfg.ghost = 0; cfg.hard_drop = 0;
        cfg.lock_delay = 0; cfg.lock_reset = 3; cfg.das = 16; cfg.arr = 6; cfg.soft_speed = 1; cfg.are = 10;
        cfg.clear_delay = 18; cfg.irs = 0; cfg.rot180 = 0; cfg.spins = 0; cfg.scoring = 1;
    }
    else if (pre == PRE_ARCADE)
    {
        cfg.rotation = 2; cfg.randomizer = 4; cfg.next_count = 3; cfg.ghost = 1; cfg.up_action = 1; cfg.lock_reset = 1;
        cfg.das = 14; cfg.arr = 1; cfg.are = 25; cfg.clear_delay = 40; cfg.irs = 1; cfg.rot180 = 0; cfg.spins = 0; cfg.scoring = 2;
    }
    else if (pre == PRE_PENTO)
    {
        cfg.piece_set = 1; cfg.board_w = 12; cfg.board_h = 22; cfg.spins = 2;
    }
}

static void ui_restore_rules(void)
{
    if (!ui_rules_saved) return;
    ui_rules_copy(&cfg, &ui_saved);
    ui_rules_saved = 0;
}

static void ui_start_game(int mode, int demo)
{
    ui_last_mode = mode;
    if (!demo) ui_apply_preset(ui_preset);
    dr_effects_reset();
    eng_start(mode, demo);
    ui_over_t = 0;
    snd_music_set(ui_game_track(mode));
    if (!demo) snd_ui(SNDUI_START);
    ui_go(UI_GAME);
}

static void ui_leave_game(int screen)
{
    ui_restore_rules();
    dr_effects_reset();
    dr_palette();
    ui_go(screen);
}

/* ------------------------------------------------------------------------------------------ title */

static void ui_title(void)
{
    dr_background();
    ui_falling_pieces();
    ui_logo(50, 8, ui_t);
    if (ui_t > 60)
    {
        if ((frame / 24) & 1) dr_text_center(140, 2, COL_WHITE, "PRESS ENTER OR START");
        dr_text_center(166, 1, COL_DIM, "A falling block festival for the Continuum 93");
        /* records ticker: one mode at a time */
        int m = (ui_t / 180) % 10;
        char buf[64], v[16];
        ui_format_record(m, scores.value[m][0], v);
        strcpy(buf, "BEST ");
        strcat(buf, mode_info[m].name ? mode_info[m].name : "");
        strcat(buf, "  ");
        strcat(buf, v);
        dr_text_center(200, 2, PAL_RAINBOW + ((frame / 3) & 15), buf);
    }
    ui_footer("ARROWS / D-PAD MOVE    ENTER / A OK    ESC / B BACK    -    WRITTEN IN C ON CONTINUUM 93");

    if (ui_quit_ask) return;
    if (in_menu_pressed(ACT_OK)) { snd_ui(SNDUI_START); ui_go(UI_MENU); return; }
    if (in_menu_pressed(ACT_BACK)) { ui_quit_ask = 1; ui_quit_sel = 1; return; }
    if (ui_any_input()) ui_idle = 0;
    else if (++ui_idle > 20 * FPS) ui_start_game(MODE_MARATHON, 1);   /* attract mode */
}

/* ------------------------------------------------------------------------------------------ main menu */

static void ui_menu(void)
{
    static const char *items[7] = { "PLAY", "VERSUS", "OPTIONS", "CONTROLS", "RECORDS", "HOW TO PLAY", "QUIT" };
    static const char *help[7] =
    {
        "Solo modes: Marathon, Sprint, Ultra, Classic, Master, Zen and more.",
        "Battle the CPU or a friend. Clears send garbage to the other side.",
        "Rotation systems, randomizers, timings, themes, sound...",
        "Remap the keyboard and the gamepad.",
        "Your best results in every mode.",
        "Rules, controls and the special features.",
        "Back to the operating system.",
    };
    int *sel = &ui_sel[UI_MENU];
    dr_background();
    ui_falling_pieces();
    ui_logo(16, 4, 99);
    int x = 170, y = 66, w = 140;
    dr_panel(x - 20, y - 10, w + 40, 7 * 20 + 12);
    for (int i = 0; i < 7; i++) ui_row(x, y + i * 20, w, *sel == i, items[i], 0);
    dr_panel(40, 228, 400, 20);
    dr_text_center(234, 1, COL_TEXT, help[*sel]);
    ui_footer("UP/DOWN SELECT    OK CONFIRM    BACK TITLE");

    if (ui_quit_ask) return;
    ui_nav(sel, 7);
    if (in_menu_pressed(ACT_BACK)) { snd_ui(SNDUI_BACK); ui_go(UI_TITLE); return; }
    if (!in_menu_pressed(ACT_OK)) return;
    snd_ui(SNDUI_OK);
    switch (*sel)
    {
        case 0: ui_go(UI_MODES); break;
        case 1: ui_go(UI_VERSUS); break;
        case 2: ui_opt_from_game = 0; ui_opt_page = 0; ui_sel[UI_OPTIONS] = 0; ui_go(UI_OPTIONS); break;
        case 3: ui_go(UI_CONTROLS); break;
        case 4: ui_rec_mode = 0; ui_go(UI_RECORDS); break;
        case 5: ui_help_page = 0; ui_go(UI_HELP); break;
        default: ui_quit_ask = 1; ui_quit_sel = 1; break;
    }
}

/* ------------------------------------------------------------------------------------------ mode select */

static void ui_modes(void)
{
    int *sel = &ui_sel[UI_MODES];                               /* 0 = rules row, 1..10 = modes 0..9 */
    char buf[48];
    dr_background();
    ui_header("CHOOSE A MODE");
    dr_panel(20, 38, 180, 206);
    ui_row(34, 46, 150, *sel == 0, "RULES", ui_preset_name[ui_preset]);
    c93_fill_rect(PAGE, 28, 62, 166, 1, COL_PANEL_EDGE);
    for (int m = 0; m < 10; m++) ui_row(34, 70 + m * 17, 150, *sel == m + 1, mode_info[m].name ? mode_info[m].name : "?", 0);

    dr_panel(214, 38, 248, 206);
    if (*sel == 0)
    {
        dr_text_shadow(226, 48, 2, COL_ACCENT2, ui_preset_name[ui_preset]);
        ui_wrap(226, 70, 226, 1, COL_TEXT, ui_preset_help[ui_preset]);
        ui_wrap(226, 120, 226, 1, COL_DIM, "Presets apply for this game only; your OPTIONS are kept. Left / right to change.");
    }
    else
    {
        int m = *sel - 1;
        dr_text_shadow(226, 48, 3, COL_ACCENT2, mode_info[m].name ? mode_info[m].name : "?");
        ui_wrap(226, 72, 226, 2, COL_TEXT, mode_info[m].desc ? mode_info[m].desc : "");
        dr_text(226, 170, 1, COL_DIM, "BEST");
        ui_format_record(m, scores.value[m][0], buf);
        dr_text_shadow(226, 180, 3, PAL_RAINBOW + ((frame / 3) & 15), buf);
        strcpy(buf, "RULES: ");
        strcat(buf, ui_preset_name[ui_preset]);
        dr_text(226, 222, 1, COL_DIM, buf);
        /* a little preview piece spinning in the corner */
        int xs[MAX_CELLS], ys[MAX_CELLS];
        int n = eng_piece_cells(m % 7, (frame / 30) & 3, xs, ys);
        for (int k = 0; k < n; k++) dr_block(410 + xs[k] * 9, 150 + ys[k] * 9, 9, eng_piece_color(m % 7) & 7, cfg.block_style, 0);
    }
    ui_footer("OK START    LEFT/RIGHT RULES PRESET    BACK MENU");

    ui_nav(sel, 11);
    int d = ui_lr();
    if (d && *sel == 0) { ui_preset = ui_wrap_val(ui_preset, d, 0, PRE_COUNT - 1); snd_ui(SNDUI_TOGGLE); }
    if (in_menu_pressed(ACT_BACK)) { snd_ui(SNDUI_BACK); ui_go(UI_MENU); return; }
    if (in_menu_pressed(ACT_OK))
    {
        if (*sel == 0) { ui_preset = ui_wrap_val(ui_preset, 1, 0, PRE_COUNT - 1); snd_ui(SNDUI_TOGGLE); }
        else ui_start_game(*sel - 1, 0);
    }
}

/* ------------------------------------------------------------------------------------------ versus */

static void ui_versus(void)
{
    static const char *ctl[7] = { "ANY", "KEYS 1", "KEYS 2", "PAD 1", "PAD 2", "PAD 3", "PAD 4" };
    int *sel = &ui_sel[UI_VERSUS];
    char buf[16];
    dr_background();
    ui_header("VERSUS");
    int x = 110, y = 54, w = 260;
    dr_panel(x - 20, y - 12, w + 40, 150);
    ui_row(x, y, w, *sel == 0, "FIGHT THE CPU", 0);
    fmt_int(buf, cfg.cpu_level, 1);
    ui_row(x, y + 20, w, *sel == 1, "CPU LEVEL", buf);
    ui_row(x, y + 46, w, *sel == 2, "TWO PLAYERS", 0);
    ui_row(x, y + 66, w, *sel == 3, "PLAYER 1 INPUT", ctl[iclamp(cfg.p1_ctrl, 0, 6)]);
    ui_row(x, y + 86, w, *sel == 4, "PLAYER 2 INPUT", ctl[iclamp(cfg.p2_ctrl, 0, 6)]);
    ui_row(x, y + 112, w, *sel == 5, "RULES", ui_preset_name[ui_preset]);
    /* CPU level meter */
    for (int i = 0; i < 10; i++) c93_fill_rect(PAGE, x + i * 26, y + 32, 22, 3, i < cfg.cpu_level ? PAL_HUE + (i * 8 / 10) * HUE_SHADES : PAL_FIELD_GRID);
    dr_panel(60, 206, 360, 34);
    int pads = 0;
    for (int p = 0; p < 4; p++) pads += in_pad_connected(p);
    strcpy(buf, "PADS FOUND: ");
    fmt_int(buf + 12, pads, 1);
    dr_text_center(212, 1, pads ? COL_GOOD : COL_DIM, buf);
    dr_text_center(224, 1, COL_DIM, "2P: player 1 on KEYS 1, player 2 on PAD 1 or KEYS 2 (IJKL)");
    ui_footer("OK START    LEFT/RIGHT CHANGE    BACK MENU");

    ui_nav(sel, 6);
    int d = ui_lr();
    if (d)
    {
        if (*sel == 1) cfg.cpu_level = ui_wrap_val(cfg.cpu_level, d, 1, 10);
        if (*sel == 3) cfg.p1_ctrl = ui_wrap_val(cfg.p1_ctrl, d, 0, 6);
        if (*sel == 4) cfg.p2_ctrl = ui_wrap_val(cfg.p2_ctrl, d, 0, 6);
        if (*sel == 5) ui_preset = ui_wrap_val(ui_preset, d, 0, PRE_COUNT - 1);
        if (*sel != 0 && *sel != 2) snd_ui(SNDUI_TOGGLE);
    }
    if (in_menu_pressed(ACT_BACK)) { set_save(); snd_ui(SNDUI_BACK); ui_go(UI_MENU); return; }
    if (in_menu_pressed(ACT_OK))
    {
        if (*sel == 0) { set_save(); ui_start_game(MODE_VS_CPU, 0); }
        else if (*sel == 2)
        {
            if (cfg.p1_ctrl == CTRL_ANY) cfg.p1_ctrl = CTRL_KB1;  /* "any" would let one player drive both */
            set_save();
            ui_start_game(MODE_VS_2P, 0);
        }
    }
}

/* ------------------------------------------------------------------------------------------ options */

static int ui_opt_items(int page, int *idx)
{
    int n = 0;
    for (int i = 0; i < set_count; i++) if (set_table[i].page == page) idx[n++] = i;
    return n;
}

static void ui_options(void)
{
    static const char *tabs[SETPAGE_COUNT] = { "GAME", "RULES", "VISUAL", "AUDIO" };
    int idx[64];
    int first_page = ui_opt_from_game ? SETPAGE_VISUAL : 0;
    if (ui_opt_page < first_page) ui_opt_page = first_page;
    int n = ui_opt_items(ui_opt_page, idx);
    int total = n + 2;                                          /* + RESET, BACK */
    int *sel = &ui_sel[UI_OPTIONS];                             /* -1 = tab bar */
    if (*sel >= total) *sel = total - 1;

    dr_background();
    ui_header("OPTIONS");

    /* tabs */
    int tw = 90, tx = (SCR_W - (SETPAGE_COUNT - first_page) * (tw + 6)) / 2;
    for (int p = first_page; p < SETPAGE_COUNT; p++)
    {
        int x = tx + (p - first_page) * (tw + 6), on = p == ui_opt_page;
        c93_fill_round_rect(PAGE, x, 34, tw, 15, on ? (*sel < 0 ? COL_ACCENT : COL_PANEL_EDGE) : COL_PANEL, 4);
        dr_text(x + (tw - dr_text_w(1, tabs[p])) / 2, 38, 1, on ? COL_WHITE : COL_DIM, tabs[p]);
    }

    /* list with scrolling */
    int rows = 12, x = 36, y = 60, w = 250;
    if (*sel >= 0)
    {
        if (*sel < ui_opt_scroll) ui_opt_scroll = *sel;
        if (*sel >= ui_opt_scroll + rows) ui_opt_scroll = *sel - rows + 1;
    }
    dr_panel(20, 54, 290, rows * 15 + 10);
    char val[32];
    for (int r = 0; r < rows; r++)
    {
        int i = ui_opt_scroll + r;
        if (i >= total) break;
        if (i < n)
        {
            SetDesc *d = &set_table[idx[i]];
            set_label(d, *d->value, val);
            ui_row(x, y + r * 15, w, *sel == i, d->name, val);
        }
        else ui_row(x, y + r * 15, w, *sel == i, i == n ? "RESET TO DEFAULTS" : "BACK", 0);
    }
    if (ui_opt_scroll > 0) dr_text(296, 58, 1, COL_ACCENT, "^");
    if (ui_opt_scroll + rows < total) dr_text(296, 58 + rows * 15 - 6, 1, COL_ACCENT, "v");

    /* right side: live preview of the look */
    dr_panel(322, 54, 140, rows * 15 + 10);
    dr_text(330, 60, 1, COL_DIM, "PREVIEW");
    static const unsigned char demo[6][7] = { {0,0,0,0,0,0,0}, {0,0,3,0,0,0,0}, {0,0,3,3,0,0,7}, {1,0,0,3,5,5,7}, {1,6,6,2,2,5,7}, {1,6,2,2,4,4,4} };
    int bs = 14, bx = 343, by = 82;
    c93_fill_rect(PAGE, bx - 2, by - 2, 7 * bs + 4, 6 * bs + 4, PAL_FIELD_EDGE);
    c93_fill_rect(PAGE, bx, by, 7 * bs, 6 * bs, PAL_FIELD);
    for (int r = 0; r < 6; r++)
        for (int c = 0; c < 7; c++)
            if (demo[r][c]) dr_block(bx + c * bs, by + r * bs, bs, (demo[r][c] - 1) & 7, cfg.block_style, 0);
    for (int k = 0; k < 4; k++) dr_block(bx + (3 + k % 2) * bs, by + (k / 2) * bs, bs, SLOT_GEM + k, cfg.block_style, 0);
    for (int i = 0; i < 16; i++) c93_fill_rect(PAGE, 332 + i * 7, by + 6 * bs + 10, 6, 6, PAL_RAINBOW + i);

    /* help line */
    const char *help = *sel < 0 ? "Left / right: switch page" : *sel < n ? set_table[idx[*sel]].help : *sel == n ? "Every option back to its default (controls are kept)" : "Save and go back";
    dr_panel(20, 248 - 10, 442, 14);
    dr_text_center(240, 1, COL_TEXT, help ? help : "");

    /* input */
    if (in_menu_pressed(ACT_UP)) { *sel = *sel > -1 ? *sel - 1 : total - 1; snd_ui(SNDUI_MOVE); }
    if (in_menu_pressed(ACT_SOFT)) { *sel = *sel < total - 1 ? *sel + 1 : -1; snd_ui(SNDUI_MOVE); }
    int dlr = ui_lr();
    if (*sel < 0 && dlr)
    {
        ui_opt_page = ui_wrap_val(ui_opt_page, dlr, first_page, SETPAGE_COUNT - 1);
        ui_opt_scroll = 0;
        snd_ui(SNDUI_MOVE);
    }
    else if (*sel >= 0 && *sel < n && (dlr || in_menu_pressed(ACT_OK)))
    {
        SetDesc *d = &set_table[idx[*sel]];
        *d->value = ui_wrap_val(*d->value, dlr ? dlr : 1, d->lo, d->hi);
        snd_ui(SNDUI_TOGGLE);
        if (ui_opt_page == SETPAGE_VISUAL) dr_palette();       /* theme changes apply live */
        if (d->value == &cfg.music_track) snd_music_set(ui_opt_from_game ? ui_game_track(game.mode) : ui_music(1));
    }
    else if (*sel == n && in_menu_pressed(ACT_OK))
    {
        Settings keep = cfg;
        set_defaults(&cfg);
        memcpy(cfg.key1, keep.key1, sizeof(cfg.key1));
        memcpy(cfg.key1b, keep.key1b, sizeof(cfg.key1b));
        memcpy(cfg.key2, keep.key2, sizeof(cfg.key2));
        memcpy(cfg.padmap, keep.padmap, sizeof(cfg.padmap));
        cfg.p1_ctrl = keep.p1_ctrl; cfg.p2_ctrl = keep.p2_ctrl;
        dr_palette();
        snd_ui(SNDUI_OK);
    }
    if (in_menu_pressed(ACT_BACK) || (*sel == n + 1 && in_menu_pressed(ACT_OK)))
    {
        set_save();
        snd_ui(SNDUI_BACK);
        if (ui_opt_from_game) { ui_screen = UI_PAUSE; dr_palette(); dr_dim(110); }
        else ui_go(UI_MENU);
    }
}

/* ------------------------------------------------------------------------------------------ controls */

static const char *ui_act_name[ACT_COUNT] =
{
    "MOVE LEFT", "MOVE RIGHT", "SOFT DROP", "HARD DROP", "ROTATE RIGHT", "ROTATE LEFT", "ROTATE 180", "HOLD",
    "PAUSE", "OVERDRIVE", "MENU UP", "MENU OK", "MENU BACK"
};

static int *ui_ctl_map(int tab, int col)
{
    if (tab == 0) return col ? cfg.key1b : cfg.key1;
    if (tab == 1) return cfg.key2;
    return cfg.padmap;
}

static void ui_controls(void)
{
    static const char *tabs[3] = { "KEYBOARD 1", "KEYBOARD 2", "GAMEPAD" };
    int *sel = &ui_sel[UI_CONTROLS];                            /* -1 tab bar, 0..ACT_COUNT-1 actions, ACT_COUNT defaults */
    char kb[16];
    dr_background();
    ui_header("CONTROLS");
    for (int t = 0; t < 3; t++)
    {
        int x = 66 + t * 120, on = t == ui_ctl_tab;
        c93_fill_round_rect(PAGE, x, 34, 110, 15, on ? (*sel < 0 ? COL_ACCENT : COL_PANEL_EDGE) : COL_PANEL, 4);
        dr_text(x + (110 - dr_text_w(1, tabs[t])) / 2, 38, 1, on ? COL_WHITE : COL_DIM, tabs[t]);
    }
    dr_panel(40, 54, 400, (ACT_COUNT + 1) * 13 + 8);
    int x = 56, y = 59;
    if (ui_ctl_tab == 0) { dr_text(250, y - 1, 1, COL_DIM, ""); }
    for (int a = 0; a <= ACT_COUNT; a++)
    {
        int ry = y + a * 13, on = *sel == a;
        if (on) c93_fill_round_rect(PAGE, x - 6, ry - 2, 380, 12, PAL_GLOW + 4, 3);
        if (a == ACT_COUNT) { dr_text_shadow(x, ry, 1, on ? COL_WHITE : COL_TEXT, "RESTORE DEFAULT CONTROLS"); continue; }
        dr_text_shadow(x, ry, 1, on ? COL_WHITE : COL_TEXT, ui_act_name[a]);
        int cols = ui_ctl_tab == 0 ? 2 : 1;
        for (int c = 0; c < cols; c++)
        {
            int *map = ui_ctl_map(ui_ctl_tab, c);
            const char *name = ui_ctl_tab == 2 ? in_padb_name(map[a]) : in_key_name(map[a], kb);
            int cx = 220 + c * 110;
            int focus = on && c == ui_ctl_col;
            if (focus && ui_capture)
            {
                c93_fill_rect(PAGE, cx - 4, ry - 2, 100, 12, (frame & 8) ? COL_ACCENT2 : COL_PANEL_EDGE);
                dr_text(cx, ry, 1, COL_BLACK, ui_ctl_tab == 2 ? "PRESS BUTTON" : "PRESS KEY");
            }
            else
            {
                if (focus) c93_rect(PAGE, cx - 4, ry - 2, 100, 12, COL_ACCENT);
                dr_text(cx, ry, 1, focus ? COL_ACCENT2 : COL_DIM, name);
            }
        }
    }
    /* connected pads */
    char buf[64];
    strcpy(buf, "");
    for (int p = 0; p < 4; p++)
    {
        strcat(buf, "PAD ");
        fmt_int(buf + strlen(buf), p + 1, 1);
        strcat(buf, in_pad_connected(p) ? ": ON   " : ": --   ");
    }
    dr_text_center(247, 1, COL_DIM, buf);
    ui_footer(ui_capture ? "PRESS THE NEW KEY OR BUTTON  -  ESC CANCELS" : "OK REBIND    LEFT/RIGHT COLUMN    BACK SAVE");

    if (ui_capture)
    {
        int *map = ui_ctl_map(ui_ctl_tab, ui_ctl_col);
        int a = *sel;
        if (++ui_cap_t > 6 * FPS || (ui_ctl_tab == 2 && in_key_pressed(C93_KEY_ESCAPE))) { ui_capture = 0; snd_ui(SNDUI_BACK); return; }
        if (ui_ctl_tab == 2)
        {
            int pad, b;
            if (in_any_pad_pressed(&pad, &b)) { map[a] = b; ui_capture = 0; snd_ui(SNDUI_OK); }
            return;
        }
        int k = in_any_key_pressed();
        if (!k) return;
        if (k == C93_KEY_ESCAPE) { ui_capture = 0; snd_ui(SNDUI_BACK); return; }
        for (int o = 0; o < ACT_COUNT; o++)                     /* a key already in use swaps places */
            if (o != a && map[o] == k && o < ACT_UP && a < ACT_UP) map[o] = map[a];
        map[a] = k;
        ui_capture = 0;
        snd_ui(SNDUI_OK);
        return;
    }
    if (in_menu_pressed(ACT_UP)) { *sel = *sel > -1 ? *sel - 1 : ACT_COUNT; snd_ui(SNDUI_MOVE); }
    if (in_menu_pressed(ACT_SOFT)) { *sel = *sel < ACT_COUNT ? *sel + 1 : -1; snd_ui(SNDUI_MOVE); }
    int d = ui_lr();
    if (d && *sel < 0) { ui_ctl_tab = ui_wrap_val(ui_ctl_tab, d, 0, 2); ui_ctl_col = 0; snd_ui(SNDUI_MOVE); }
    else if (d && ui_ctl_tab == 0) { ui_ctl_col = 1 - ui_ctl_col; snd_ui(SNDUI_MOVE); }
    if (ui_ctl_tab != 0) ui_ctl_col = 0;
    if (in_menu_pressed(ACT_OK) && *sel >= 0)
    {
        if (*sel == ACT_COUNT)
        {
            Settings def;
            set_defaults(&def);
            memcpy(cfg.key1, def.key1, sizeof(cfg.key1));
            memcpy(cfg.key1b, def.key1b, sizeof(cfg.key1b));
            memcpy(cfg.key2, def.key2, sizeof(cfg.key2));
            memcpy(cfg.padmap, def.padmap, sizeof(cfg.padmap));
            snd_ui(SNDUI_OK);
        }
        else { ui_capture = 1; ui_cap_t = 0; snd_ui(SNDUI_OK); }
    }
    else if (in_menu_pressed(ACT_BACK)) { set_save(); snd_ui(SNDUI_BACK); ui_go(UI_MENU); }
}

/* ------------------------------------------------------------------------------------------ records */

static void ui_records(void)
{
    char buf[24];
    dr_background();
    ui_header("RECORDS");
    int m = ui_rec_mode;
    dr_panel(90, 40, 300, 196);
    dr_text_cx(SCR_W / 2, 48, 3, COL_ACCENT2, mode_info[m].name ? mode_info[m].name : "?");
    dr_text(102, 52, 2, COL_ACCENT, "<");
    dr_text(370, 52, 2, COL_ACCENT, ">");
    dr_text(120, 80, 1, COL_DIM, "RANK");
    dr_text(190, 80, 1, COL_DIM, game.mode == m ? "RESULT" : "RESULT");
    dr_text(310, 80, 1, COL_DIM, "LINES");
    static const char *ranks[5] = { "1ST", "2ND", "3RD", "4TH", "5TH" };
    for (int i = 0; i < HS_PER_MODE; i++)
    {
        int y = 96 + i * 24;
        int col = i == 0 ? PAL_RAINBOW + ((frame / 3) & 15) : COL_TEXT;
        dr_text_shadow(120, y, 2, col, ranks[i]);
        ui_format_record(m, scores.value[m][i], buf);
        dr_text_shadow(190, y, 2, col, buf);
        if (scores.value[m][i] > 0) { fmt_int(buf, scores.lines[m][i], 1); dr_text_shadow(310, y, 2, COL_DIM, buf); }
    }
    for (int k = 0; k < MODE_COUNT; k++) c93_fill_rect(PAGE, SCR_W / 2 - MODE_COUNT * 5 + k * 10, 226, 6, 3, k == m ? COL_ACCENT : COL_PANEL_EDGE);
    ui_footer("LEFT/RIGHT MODE    BACK MENU");
    int d = ui_lr();
    if (d) { ui_rec_mode = ui_wrap_val(ui_rec_mode, d, 0, MODE_COUNT - 1); snd_ui(SNDUI_MOVE); }
    if (in_menu_pressed(ACT_BACK) || in_menu_pressed(ACT_OK)) { snd_ui(SNDUI_BACK); ui_go(UI_MENU); }
}

/* ------------------------------------------------------------------------------------------ how to play */

static void ui_help(void)
{
    static const char *titles[4] = { "CONTROLS", "THE BASICS", "BIG MOVES", "SPECIAL FEATURES" };
    static const char *pages[4] =
    {
        "Keyboard: LEFT/RIGHT move, DOWN soft drop, SPACE hard drop, UP or X rotate right, Z or CTRL rotate left, A rotate 180, C or SHIFT hold, V overdrive, ESC or P pause. Gamepad: d-pad or stick move, UP hard drop, A/B rotate, Y 180, LB hold, RT overdrive, START pause. Everything can be remapped in CONTROLS.",
        "Pieces fall into the field. Fill a whole row to clear it. The game ends when the stack reaches the top. HOLD keeps a piece aside for later; the GHOST shows where it lands; NEXT shows what is coming. Speed rises with the level.",
        "Clear 4 rows at once for a QUAD. Twist a T piece into a tight slot for a T-SPIN. Chain difficult clears for BACK-TO-BACK bonus, clear on consecutive pieces for COMBOS, and empty the field for a PERFECT CLEAR.",
        "OVERDRIVE: clears fill the meter; trigger it to slow time and double points. POWER GEMS: bombs, lasers, slow time and gold inside pieces. CASCADE: loose blocks fall and chain. ORACLE: the AI shows a suggested placement. VIEW: mirror or flip the field.",
    };
    dr_background();
    ui_header("HOW TO PLAY");
    int p = ui_help_page;
    dr_panel(50, 42, 380, 190);
    dr_text_shadow(66, 52, 2, COL_ACCENT2, titles[p]);
    ui_wrap(66, 76, 348, 2, COL_TEXT, pages[p]);
    for (int k = 0; k < 4; k++) c93_fill_rect(PAGE, SCR_W / 2 - 22 + k * 12, 222, 8, 3, k == p ? COL_ACCENT : COL_PANEL_EDGE);
    ui_footer("LEFT/RIGHT PAGE    BACK MENU");
    int d = ui_lr();
    if (d) { ui_help_page = ui_wrap_val(ui_help_page, d, 0, 3); snd_ui(SNDUI_MOVE); }
    if (in_menu_pressed(ACT_OK)) { ui_help_page = (ui_help_page + 1) % 4; snd_ui(SNDUI_MOVE); }
    if (in_menu_pressed(ACT_BACK)) { snd_ui(SNDUI_BACK); ui_go(UI_MENU); }
}

/* ------------------------------------------------------------------------------------------ in game */

static void ui_game(void)
{
    if (ui_trans == 0 && !game.demo && game.state != GS_OVER && in_menu_pressed(ACT_PAUSE))
    {
        ui_screen = UI_PAUSE;
        ui_sel[UI_PAUSE] = 0;
        snd_ui(SNDUI_BACK);
        dr_dim(110);
        dr_game();
        return;
    }
    if (ui_trans == 0 || ui_trans > 12) eng_update();
    dr_effects_update();
    dr_game();

    if (game.demo)
    {
        c93_fill_rect(PAGE, 150, 0, 180, 11, COL_BLACK);
        if ((frame / 30) & 1) dr_text_center(2, 1, COL_ACCENT2, "DEMO - PRESS ANY KEY");
        if (ui_trans == 0 && (ui_any_input() || (game.state == GS_OVER && ++ui_over_t > 180)))
            ui_leave_game(UI_TITLE);
        return;
    }
    if (game.state == GS_OVER)
    {
        ui_over_t++;
        if (ui_trans == 0 && (ui_over_t > 200 || (ui_over_t > 100 && in_menu_pressed(ACT_OK))))
        {
            ui_screen = UI_RESULTS;
            ui_t = 0;
            ui_sel[UI_RESULTS] = 0;
            dr_dim(90);
            snd_music_set(ui_music(1));
        }
    }
}

static void ui_pause(void)
{
    static const char *items[4] = { "RESUME", "RESTART", "OPTIONS", "QUIT TO MENU" };
    int *sel = &ui_sel[UI_PAUSE];
    dr_game();                                                  /* frozen: no engine update */
    int x = 180, y = 104, w = 120;
    dr_panel(x - 24, 70, w + 48, 128);
    dr_text_cx(SCR_W / 2, 80, 3, PAL_RAINBOW + ((frame / 2) & 15), "PAUSED");
    for (int i = 0; i < 4; i++) ui_row(x, y + i * 20, w, *sel == i, items[i], 0);
    ui_nav(sel, 4);
    int resume = in_menu_pressed(ACT_BACK) || (in_menu_pressed(ACT_PAUSE) && ui_t > 1);
    if (in_menu_pressed(ACT_OK))
    {
        snd_ui(SNDUI_OK);
        if (*sel == 0) resume = 1;
        else if (*sel == 1) { dr_palette(); ui_restore_rules(); ui_start_game(ui_last_mode, 0); return; }
        else if (*sel == 2) { ui_opt_from_game = 1; ui_opt_page = SETPAGE_VISUAL; ui_sel[UI_OPTIONS] = 0; ui_opt_scroll = 0; dr_palette(); ui_screen = UI_OPTIONS; return; }
        else { ui_leave_game(UI_MENU); return; }
    }
    if (resume) { dr_palette(); ui_screen = UI_GAME; }
}

static void ui_stat(int x, int y, const char *label, int value)
{
    char buf[16];
    fmt_int(buf, value, 1);
    dr_text(x, y, 1, COL_DIM, label);
    dr_text_shadow(x + 110 - dr_text_w(1, buf), y, 1, COL_WHITE, buf);
}

static void ui_results(void)
{
    static const char *items[2] = { "PLAY AGAIN", "MENU" };
    int *sel = &ui_sel[UI_RESULTS];
    Player *p = &game.pl[0];
    char buf[32];
    dr_game();
    dr_panel(100, 30, 280, 214);

    const char *title;
    int tcol = COL_GOOD;
    if (game.nplayers > 1)
    {
        title = game.winner == 0 ? "PLAYER 1 WINS!" : game.winner == 1 ? (game.mode == MODE_VS_CPU ? "CPU WINS!" : "PLAYER 2 WINS!") : "DRAW";
        if (game.winner == 1 && game.mode == MODE_VS_CPU) tcol = COL_BAD;
    }
    else if (p->state == PS_DEAD) { title = "GAME OVER"; tcol = COL_BAD; }
    else title = "COMPLETE!";
    dr_text_cx(SCR_W / 2, 38, 3, tcol, title);
    dr_text_cx(SCR_W / 2, 58, 1, COL_DIM, mode_info[game.mode].name ? mode_info[game.mode].name : "");

    /* headline number (solo modes: what the records table ranks) */
    if (game.nplayers == 1)
    {
        ui_format_record(game.mode, eng_result_value(p), buf);
        dr_text_cx(SCR_W / 2, 72, 3, COL_WHITE, buf);
    }
    if (game.new_best > 0 && !game.demo)
    {
        strcpy(buf, "NEW RECORD!  RANK ");
        fmt_int(buf + strlen(buf), game.new_best, 1);
        if ((frame / 8) & 1) dr_text_cx(SCR_W / 2, 94, 2, PAL_RAINBOW + ((frame / 2) & 15), buf);
        if (ui_t == 1) dr_confetti = 200;
    }

    /* stats in two columns (player 1, or both players in versus) */
    for (int k = 0; k < game.nplayers; k++)
    {
        Player *q = &game.pl[k];
        int x = game.nplayers > 1 ? 114 + k * 134 : 120, y = 114;
        if (game.nplayers > 1) dr_text(x, y - 2, 1, k ? COL_ACCENT2 : COL_ACCENT, k ? (q->is_cpu ? "CPU" : "PLAYER 2") : "PLAYER 1");
        if (game.nplayers > 1) y += 10;
        ui_stat(x, y, "SCORE", q->score);
        ui_stat(x, y + 10, "LINES", q->lines);
        ui_stat(x, y + 20, "PIECES", q->pieces);
        ui_stat(x, y + 30, game.nplayers > 1 ? "ATTACK" : "QUADS", game.nplayers > 1 ? q->attack_sent : q->quads);
        ui_stat(x, y + 40, "T-SPINS", q->tspins);
        ui_stat(x, y + 50, "MAX COMBO", q->max_combo);
        if (game.nplayers == 1)
        {
            ui_stat(x + 130, y, "LEVEL", q->level);
            fmt_time(buf, q->frames);
            dr_text(x + 130, y + 10, 1, COL_DIM, "TIME");
            dr_text_shadow(x + 240 - dr_text_w(1, buf), y + 10, 1, COL_WHITE, buf);
            int secs100 = q->frames * 100 / FPS;
            int pps = secs100 > 0 ? q->pieces * 10000 / secs100 : 0;
            strcpy(buf, "");
            fmt_int(buf, pps / 100, 1);
            strcat(buf, ".");
            fmt_int(buf + strlen(buf), pps % 100, 2);
            dr_text(x + 130, y + 20, 1, COL_DIM, "PIECES/SEC");
            dr_text_shadow(x + 240 - dr_text_w(1, buf), y + 20, 1, COL_WHITE, buf);
            ui_stat(x + 130, y + 30, "PERFECTS", q->perfects);
            ui_stat(x + 130, y + 40, "FINESSE ERR", q->finesse_faults);
            if (game.mode == MODE_MASTER) { dr_text(x + 130, y + 50, 1, COL_DIM, "GRADE"); dr_text_shadow(x + 220, y + 48, 2, COL_ACCENT2, eng_grade_name(q->grade)); }
        }
    }
    for (int i = 0; i < 2; i++) ui_row(160 + i * 100, 214, 70, *sel == i, items[i], 0);
    dr_effects_update();                                        /* keep the confetti falling */

    if (in_menu_pressed(ACT_LEFT) || in_menu_pressed(ACT_RIGHT) || ui_nav(sel, 2)) { *sel = in_menu_pressed(ACT_LEFT) || in_menu_pressed(ACT_UP) ? 0 : in_menu_pressed(ACT_RIGHT) || in_menu_pressed(ACT_SOFT) ? 1 : *sel; snd_ui(SNDUI_MOVE); }
    if (ui_t > 45 && in_menu_pressed(ACT_OK))
    {
        snd_ui(SNDUI_OK);
        dr_palette();
        if (*sel == 0) { ui_restore_rules(); ui_start_game(ui_last_mode, 0); }
        else ui_leave_game(game.nplayers > 1 ? UI_VERSUS : UI_MODES);
    }
    else if (ui_t > 45 && in_menu_pressed(ACT_BACK)) { dr_palette(); ui_leave_game(UI_MENU); }
}

/* ------------------------------------------------------------------------------------------ quit dialog + wipe */

static int ui_quit_dialog(void)
{
    dr_panel(140, 96, 200, 76);
    dr_text_cx(SCR_W / 2, 106, 2, COL_WHITE, "QUIT PRISMFALL?");
    ui_row(180, 140, 40, ui_quit_sel == 0, "YES", 0);
    ui_row(262, 140, 40, ui_quit_sel == 1, "NO", 0);
    if (++ui_quit_ask < 3) return 0;                            /* the press that opened it is not an answer */
    if (in_menu_pressed(ACT_LEFT) || in_menu_pressed(ACT_RIGHT) || in_menu_pressed(ACT_UP) || in_menu_pressed(ACT_SOFT)) { ui_quit_sel = 1 - ui_quit_sel; snd_ui(SNDUI_MOVE); }
    if (in_menu_pressed(ACT_BACK)) { ui_quit_ask = 0; snd_ui(SNDUI_BACK); return 0; }
    if (in_menu_pressed(ACT_OK))
    {
        if (ui_quit_sel == 0) return 1;
        ui_quit_ask = 0;
        snd_ui(SNDUI_BACK);
    }
    return 0;
}

/* Diagonal wipe of colored bars: closes over the old screen, opens on the new one */
static void ui_wipe(void)
{
    int ph = ui_trans <= 12 ? ui_trans : 24 - ui_trans;        /* 0..12 coverage */
    for (int i = 0; i < 9; i++)
    {
        int w = iclamp(ph * 60 - i * 24, 0, SCR_W + 40);
        if (!w) continue;
        int x = ui_trans <= 12 ? 0 : SCR_W - w;
        c93_fill_rect(PAGE, x, i * 30, w, 30, i & 1 ? COL_PANEL : COL_BLACK);
        c93_fill_rect(PAGE, ui_trans <= 12 ? x + w - 3 : x, i * 30, 3, 30, PAL_RAINBOW + ((i * 2 + frame) & 15));
    }
}

/* ------------------------------------------------------------------------------------------ entry points */

void ui_init(void)
{
    for (int i = 0; i < 10; i++) { ui_title_x[i] = rnd(SCR_W - 40); ui_title_y[i] = -rnd(1200); ui_title_p[i] = rnd(7); ui_title_r[i] = rnd(4); }
    ui_preset = PRE_CUSTOM;
    ui_opt_page = 0;
    ui_sel[UI_OPTIONS] = 0;
    ui_enter(UI_TITLE);
}

int ui_tick(void)
{
    ui_t++;
    if (ui_screen != UI_GAME && ui_screen != UI_PAUSE && ui_screen != UI_RESULTS)
        dr_palette_cycle();

    int input_ok = ui_trans == 0;                               /* screens ignore input mid-wipe */
    if (!input_ok && ui_screen != UI_GAME)
    {
        /* draw only: swallow this frame's menu presses */
        int keep = in_menu_fire;
        in_menu_fire = 0;
        switch (ui_screen)
        {
            case UI_TITLE: ui_title(); break;
            case UI_MENU: ui_menu(); break;
            case UI_MODES: ui_modes(); break;
            case UI_VERSUS: ui_versus(); break;
            case UI_OPTIONS: ui_options(); break;
            case UI_CONTROLS: ui_controls(); break;
            case UI_RECORDS: ui_records(); break;
            case UI_HELP: ui_help(); break;
            case UI_RESULTS: ui_results(); break;
            default: break;
        }
        in_menu_fire = keep;
    }
    else
    {
        switch (ui_screen)
        {
            case UI_TITLE: ui_title(); break;
            case UI_MENU: ui_menu(); break;
            case UI_MODES: ui_modes(); break;
            case UI_VERSUS: ui_versus(); break;
            case UI_OPTIONS: ui_options(); break;
            case UI_CONTROLS: ui_controls(); break;
            case UI_RECORDS: ui_records(); break;
            case UI_HELP: ui_help(); break;
            case UI_GAME: ui_game(); break;
            case UI_PAUSE: ui_pause(); break;
            case UI_RESULTS: ui_results(); break;
        }
    }
    if (ui_quit_ask && ui_quit_dialog()) return 1;

    if (ui_trans)
    {
        ui_wipe();
        if (++ui_trans == 12) ui_enter(ui_next);
        if (ui_trans >= 24) ui_trans = 0;
    }
    return 0;
}
