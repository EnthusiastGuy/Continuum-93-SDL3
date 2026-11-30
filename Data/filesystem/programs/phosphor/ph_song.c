/*
 * PHOSPHOR song screen (settings, the 256-slot order list, options) and disk screen (songs/ browser with a
 * header preview, load, save, save as, new). Options live in phosphor.dat next to the program.
 */

/* ------------------------------------------------------------------------------------------ options */

static void opt_defaults(void)
{
    memset(&opt, 0, sizeof(Options));
    opt.magic = OPT_MAGIC;
    opt.preview_ms = 400;
    opt.autoprev = 1;
    opt.scopes = 1;
    opt.follow = 1;
    opt.octave = 4;
    opt.step = 1;
}

void opt_load(void)
{
    const char *path = HOME "phosphor.dat";
    opt_defaults();
    if (c93_file_exists(path) && (int)c93_file_size(path) == (int)sizeof(Options))
    {
        c93_load_file(path, &opt);
        if (opt.magic != OPT_MAGIC) opt_defaults();
    }
    opt.theme = iclamp(opt.theme, 0, GX_THEMES - 1);
    opt.preview_ms = iclamp(opt.preview_ms, 50, 4000);
    opt.octave = iclamp(opt.octave, 0, 7);
    opt.step = iclamp(opt.step, 0, 16);
    opt.file[31] = 0;
}

void opt_save(void)
{
    opt.magic = OPT_MAGIC;
    c93_save_file(HOME "phosphor.dat", &opt, sizeof(Options));
}

/* ------------------------------------------------------------------------------------------ song */

static void song_reset_view(void)
{
    undo_top = undo_count = 0;
    sel_on = 0;
    cur_row = 0;
    cur_ch = 0;
    cur_col = 0;
    pat_goto_order(0);
}

void song_new(void)
{
    ph_stop();
    ph_song_init(&song);
    ins_generate(&song.inst[1], GEN_LEAD);
    ins_generate(&song.inst[2], GEN_BASS);
    ins_generate(&song.inst[3], GEN_KICK);
    ins_generate(&song.inst[4], GEN_SNARE);
    ins_generate(&song.inst[5], GEN_HAT);
    ins_generate(&song.inst[6], GEN_PAD);
    song_file[0] = 0;
    cur_inst = 1;
    modified = 0;
    song_reset_view();
}

enum { SF_TITLE, SF_AUTHOR, SF_SPEED, SF_BPM, SF_MIX, SF_RESTART, SF_BEAT, SF_BAR, SF_LENGTH, SF_PATTERN, SF_ROWS,
       SF_THEME, SF_PREVIEW, SF_AUTOPREV, SF_SCOPES, SF_FOLLOW, SF_KBD, SF_COUNT };
static const char *song_field_names[SF_COUNT] =
{
    "TITLE", "AUTHOR", "SPEED", "TEMPO BPM", "MIX LEVEL", "RESTART AT", "BEAT ROWS", "BAR ROWS", "SONG LENGTH",
    "PATTERN", "PATTERN ROWS", "THEME", "JAM LENGTH", "AUTO PREVIEW", "CH SCOPES", "FOLLOW PLAY", "KEYBOARD"
};
static const char *song_field_help[SF_COUNT] =
{
    "ENTER TO TYPE THE SONG TITLE", "ENTER TO TYPE THE AUTHOR", "TICKS PER ROW AT THE START (EFFECT A CHANGES IT)",
    "TEMPO AT THE START: A TICK LASTS 2500/BPM MS (EFFECT T CHANGES IT)", "LOUDNESS OF ONE FULL-VOLUME NOTE (40 = GAIN 1.0)",
    "ORDER THE SONG LOOPS BACK TO", "ROWS PER BEAT (HIGHLIGHT)", "ROWS PER BAR (HIGHLIGHT)", "ORDER SLOTS IN THE SONG",
    "PATTERN AT THE SELECTED ORDER SLOT", "ROWS OF THAT PATTERN (1-128)", "COLOUR THEME", "LENGTH OF A JAM / PREVIEW NOTE",
    "INSTRUMENT EDITOR PLAYS EVERY CHANGE", "WAVEFORMS UNDER THE CHANNEL METERS", "THE PATTERN VIEW FOLLOWS PLAYBACK",
    "PIANO LAYOUT: QWERTZ SWAPS Y AND Z"
};

static int song_focus, song_sel, song_hex_pend;

static void song_value(int f, char *o)
{
    int p = song.orders[cur_order];
    o[0] = 0;
    switch (f)
    {
        case SF_TITLE: strcpy(o, song.title); break;
        case SF_AUTHOR: strcpy(o, song.author); break;
        case SF_SPEED: fmt_dec(o, song.speed, 1); break;
        case SF_BPM: fmt_dec(o, song.bpm, 1); break;
        case SF_MIX: fmt_hex(o, song.mix, 2); break;
        case SF_RESTART: fmt_hex(o, song.restart, 2); break;
        case SF_BEAT: fmt_dec(o, song.beat, 1); break;
        case SF_BAR: fmt_dec(o, song.bar, 1); break;
        case SF_LENGTH: fmt_dec(o, song.order_count, 1); break;
        case SF_PATTERN: fmt_hex(o, p, 2); break;
        case SF_ROWS: fmt_dec(o, song.plen[p], 1); strcat(o, " ("); fmt_hex(o + strlen(o), song.plen[p], 2); strcat(o, ")"); break;
        case SF_THEME: strcpy(o, gx_theme_names[opt.theme]); break;
        case SF_PREVIEW: fmt_dec(o, opt.preview_ms, 1); strcat(o, "MS"); break;
        case SF_AUTOPREV: strcpy(o, opt.autoprev ? "ON" : "OFF"); break;
        case SF_SCOPES: strcpy(o, opt.scopes ? "ON" : "OFF"); break;
        case SF_FOLLOW: strcpy(o, opt.follow ? "ON" : "OFF"); break;
        case SF_KBD: strcpy(o, opt.kbd ? "QWERTZ" : "QWERTY"); break;
    }
}

static void song_adjust(int f, int d)
{
    int big = in_shift() ? 10 : 1, p = song.orders[cur_order];
    switch (f)
    {
        case SF_SPEED: song.speed = iclamp(song.speed + d, 1, 31); break;
        case SF_BPM: song.bpm = iclamp(song.bpm + d * big, 32, 255); break;
        case SF_MIX: song.mix = iclamp(song.mix + d * big, 0, 64); break;
        case SF_RESTART: song.restart = iclamp(song.restart + d, 0, song.order_count - 1); break;
        case SF_BEAT: song.beat = iclamp(song.beat + d, 1, 32); break;
        case SF_BAR: song.bar = iclamp(song.bar + d * big, 1, 128); break;
        case SF_LENGTH: song.order_count = iclamp(song.order_count + d, 1, PH_MAX_ORDERS); pat_clamp(); break;
        case SF_PATTERN: song.orders[cur_order] = (unsigned char)iclamp(p + d * big, 0, PH_MAX_PATTERNS - 1); cur_pat = song.orders[cur_order]; break;
        case SF_ROWS: song.plen[p] = (unsigned char)iclamp(song.plen[p] + d * (in_shift() ? 16 : 1), 1, PH_MAX_ROWS); pat_clamp(); break;
        case SF_THEME: opt.theme = (opt.theme + d + GX_THEMES) % GX_THEMES; gx_palette(); return;
        case SF_PREVIEW: opt.preview_ms = iclamp(opt.preview_ms + d * 50 * big, 50, 4000); return;
        case SF_AUTOPREV: opt.autoprev = !opt.autoprev; return;
        case SF_SCOPES: opt.scopes = !opt.scopes; return;
        case SF_FOLLOW: opt.follow = !opt.follow; follow_on = opt.follow; return;
        case SF_KBD: opt.kbd = !opt.kbd; return;
        default: return;
    }
    modified = 1;
}

/* first pattern number that no order uses and that holds nothing */
static int song_free_pattern(void)
{
    int p, i;
    for (p = 0; p < PH_MAX_PATTERNS; p++)
    {
        for (i = 0; i < song.order_count && song.orders[i] != p; i++)
            ;
        if (i == song.order_count && !ph_pattern_used(&song, p)) return p;
    }
    return -1;
}

static void song_order_keys(void)
{
    int h, i, n = song.order_count, p;
    if (in_hit(KEY_LEFT)) { cur_order--; song_hex_pend = 0; }
    if (in_hit(KEY_RIGHT)) { cur_order++; song_hex_pend = 0; }
    if (in_hit(KEY_UP)) { cur_order -= 16; song_hex_pend = 0; }
    if (in_hit(KEY_DOWN)) { cur_order += 16; song_hex_pend = 0; }
    if (in_hit(KEY_HOME)) cur_order = 0;
    if (in_hit(KEY_END)) cur_order = n - 1;
    cur_order = iclamp(cur_order, 0, n < PH_MAX_ORDERS ? n : n - 1);   /* n itself: the append slot */
    if (in_hit(KEY_INS) && n < PH_MAX_ORDERS)
    {
        for (i = n; i > cur_order; i--) song.orders[i] = song.orders[i - 1];
        if (cur_order == n) song.orders[cur_order] = cur_order > 0 ? song.orders[cur_order - 1] : 0;
        song.order_count++;
        modified = 1;
    }
    if (in_hit(KEY_DEL) && n > 1 && cur_order < n)
    {
        for (i = cur_order; i < n - 1; i++) song.orders[i] = song.orders[i + 1];
        song.order_count--;
        if (song.restart >= song.order_count) song.restart = 0;
        modified = 1;
    }
    if (in_ctrl() && in_hit('D') && cur_order < n)
    {
        p = song_free_pattern();
        if (p < 0) { ui_msg("NO FREE PATTERN"); return; }
        c93_copy(ph_cell(&song, p, 0, 0), ph_cell(&song, song.orders[cur_order], 0, 0), PAT_BYTES);
        song.plen[p] = song.plen[song.orders[cur_order]];
        song.orders[cur_order] = (unsigned char)p;
        modified = 1;
        ui_msg("PATTERN CLONED");
    }
    if (!in_ctrl() && (in_hit(187) || in_hit(107) || in_hit(189) || in_hit(109)) && cur_order < n)
    {
        h = (in_hit(187) || in_hit(107)) ? 1 : -1;
        song.orders[cur_order] = (unsigned char)iclamp(song.orders[cur_order] + h, 0, PH_MAX_PATTERNS - 1);
        modified = 1;
    }
    h = in_hex_digit();
    if (h >= 0)
    {
        if (cur_order == n) { song.orders[n] = 0; song.order_count++; }
        p = song_hex_pend ? ((song.orders[cur_order] & 15) << 4) | h : h;
        song.orders[cur_order] = (unsigned char)(p < PH_MAX_PATTERNS ? p : h);
        song_hex_pend = !song_hex_pend;
        modified = 1;
    }
    if (in_hit(KEY_ENTER) && cur_order < song.order_count) { pat_goto_order(cur_order); ui_go(SC_PATTERN); }
    if (cur_order < song.order_count) cur_pat = song.orders[cur_order];
}

void song_tick(void)
{
    int i;
    for (i = 0; i < SF_COUNT; i++) if (ui_click(8, 24 + i * 11 + (i >= SF_THEME ? 12 : 0), 214, 10)) { song_sel = i; song_focus = 0; }
    for (i = 0; i <= song.order_count && i < PH_MAX_ORDERS; i++)
        if (ui_click(250 + (i % 16) * 14, 30 + (i / 16) * 11, 12, 9)) { cur_order = i; song_focus = 1; song_hex_pend = 0; }
    if (in_hit(KEY_TAB)) song_focus = !song_focus;
    if (in_hit(KEY_ESC)) { ui_go(SC_PATTERN); return; }
    if (song_focus) { song_order_keys(); return; }
    if (in_hit(KEY_UP)) song_sel = (song_sel + SF_COUNT - 1) % SF_COUNT;
    if (in_hit(KEY_DOWN)) song_sel = (song_sel + 1) % SF_COUNT;
    if (in_hit(KEY_LEFT)) song_adjust(song_sel, -1);
    if (in_hit(KEY_RIGHT)) song_adjust(song_sel, 1);
    if (in_hit(KEY_ENTER))
    {
        if (song_sel == SF_TITLE) te_begin(song.title, 30, 1);
        else if (song_sel == SF_AUTHOR) te_begin(song.author, 30, 1);
        else song_adjust(song_sel, 1);
    }
}

void song_draw(void)
{
    int i, x, y, o, c;
    char t[48];
    gx_rect(0, 12, SCR_W, 247, K_BG);

    gx_panel(4, 18, 222, 126, "SONG");
    gx_panel(4, 150, 222, 104, "OPTIONS");
    for (i = 0; i < SF_COUNT; i++)
    {
        y = 24 + i * 11 + (i >= SF_THEME ? 12 : 0);
        if (i == song_sel && !song_focus) gx_rect(6, y - 2, 218, 10, K_SEL);
        gx_text5(10, y, i == song_sel && !song_focus ? K_HI : K_DIM, song_field_names[i]);
        song_value(i, t);
        if (i <= SF_AUTHOR) te_draw(92, y, K_NOTE, i == SF_TITLE ? song.title : song.author, 1);
        else gx_text5(92, y, K_TEXT, t);
    }

    gx_panel(230, 18, 246, 236, "ORDER LIST");
    for (i = 0; i < 16; i++)
    {
        fmt_hex(t, i * 16, 2);
        gx_text3(236, 31 + i * 11, K_FAINT, t);
        fmt_hex(t, i, 1);
        gx_text3(252 + i * 14, 22, K_FAINT, t);
    }
    for (o = 0; o < PH_MAX_ORDERS; o++)
    {
        x = 250 + (o % 16) * 14;
        y = 30 + (o / 16) * 11;
        if (o == cur_order) gx_rect(x - 1, y - 1, 12, 8, song_focus ? K_CUR : K_SEL);
        else if (ph.state == PH_SONG && o == ph.order) gx_rect(x - 1, y - 1, 12, 8, K_PLAYROW);
        if (o < song.order_count)
        {
            fmt_hex(t, song.orders[o], 2);
            c = o == cur_order && song_focus ? K_CURTXT : o == song.restart ? K_FX : K_NOTE;
            gx_text3(x + 1, y + 1, c, t);
        }
        else if (o == song.order_count) gx_text3(x + 1, y + 1, K_FAINT, "++");
    }
    y = 210;
    gx_rect(234, y - 4, 238, 1, K_FAINT);
    if (cur_order < song.order_count)
    {
        strcpy(t, "SLOT ");
        fmt_hex(t + 5, cur_order, 2);
        strcat(t, " PLAYS PATTERN ");
        fmt_hex(t + strlen(t), song.orders[cur_order], 2);
        strcat(t, ", ");
        fmt_dec(t + strlen(t), song.plen[song.orders[cur_order]], 1);
        strcat(t, " ROWS");
        gx_text3(236, y, K_TEXT, t);
    }
    else gx_text3(236, y, K_DIM, "APPEND SLOT: TYPE A PATTERN NUMBER");
    gx_text3(236, y + 9, K_DIM, "0-F TYPE   +/- NUMBER   INS/DEL SLOT");
    gx_text3(236, y + 18, K_DIM, "CTRL+D CLONE   ENTER EDIT   TAB FIELDS");
    gx_text3(236, y + 27, K_FX, "ORANGE = RESTART SLOT");

    ui_statusbar(song_focus ? "ORDER LIST: ARROWS MOVE, HEX TYPES A PATTERN, ESC BACK" : song_field_help[song_sel]);
}

/* ------------------------------------------------------------------------------------------ disk */

#define DISK_MAX 160
static char disk_names[DISK_MAX][28];
static int disk_count, disk_sel, disk_scroll, disk_info_for = -1;
static char disk_pending[32], disk_name[24];
static char disk_info[6][40];
static unsigned char *disk_list_buf;

static int disk_is_song(const char *n)
{
    int l = strlen(n);
    return l > 4 && n[l - 4] == '.' && toupper(n[l - 3]) == 'P' && toupper(n[l - 2]) == 'H' && toupper(n[l - 1]) == 'S';
}

void disk_scan(void)
{
    int folders = 0, total, i;
    char *p;
    if (!disk_list_buf) disk_list_buf = (unsigned char *)malloc(16384);
    disk_count = 0;
    disk_info_for = -1;
    if (!c93_dir_exists("programs/phosphor/songs")) return;
    total = c93_list_dir("programs/phosphor/songs", (char *)disk_list_buf, &folders);
    if (total < 0) return;
    p = (char *)disk_list_buf;
    for (i = 0; i < folders; i++) p += strlen(p) + 1;
    p++;                                            /* the empty name after the folders */
    for (i = folders; i < total && disk_count < DISK_MAX; i++)
    {
        if (disk_is_song(p) && strlen(p) < 28) strcpy(disk_names[disk_count++], p);
        p += strlen(p) + 1;
    }
    disk_sel = iclamp(disk_sel, 0, disk_count > 0 ? disk_count - 1 : 0);
}

static void disk_path(const char *name, char *out)
{
    strcpy(out, SONGDIR);
    strcat(out, name);
}

int disk_load(const char *name)
{
    char path[64];
    disk_path(name, path);
    ph_stop();
    if (!ph_load(&song, path)) return 0;
    strncpy(song_file, name, 31);
    song_file[31] = 0;
    strcpy(opt.file, song_file);
    modified = 0;
    cur_inst = 1;
    song_reset_view();
    return 1;
}

int disk_save(const char *name)
{
    char path[64], msg[64];
    int n;
    if (!c93_dir_exists("programs/phosphor/songs")) { ui_msg("THE SONGS FOLDER IS MISSING"); return 0; }
    disk_path(name, path);
    n = ph_save(&song, path);
    if (song_file != name) { strncpy(song_file, name, 31); song_file[31] = 0; }
    strcpy(opt.file, song_file);
    modified = 0;
    opt_save();
    strcpy(msg, "SAVED ");
    strcat(msg, name);
    strcat(msg, " (");
    fmt_dec(msg + strlen(msg), n, 1);
    strcat(msg, " BYTES)");
    ui_msg(msg);
    disk_scan();
    return 1;
}

void disk_confirmed(int action)
{
    if (action == ACT_LOAD)
    {
        if (disk_load(disk_pending)) { ui_msg("LOADED"); ui_go(SC_PATTERN); }
        else ui_msg("NOT A PHOSPHOR SONG (OR DAMAGED)");
    }
    else if (action == ACT_SAVE_OVER) disk_save(disk_pending);
}

void te_done(int result)
{
    char q[64];
    int n;
    if (result != 1) return;
    if (te_action != TE_SAVEAS) { modified = 1; return; }
    n = strlen(disk_name);
    while (n > 0 && disk_name[n - 1] == ' ') disk_name[--n] = 0;
    if (!n) return;
    strcpy(disk_pending, disk_name);
    if (!disk_is_song(disk_pending)) strcat(disk_pending, ".PHS");
    disk_path(disk_pending, q);
    if (c93_file_exists(q))
    {
        strcpy(q, "OVERWRITE ");
        strcat(q, disk_pending);
        strcat(q, "?");
        ui_ask(q, ACT_SAVE_OVER);
    }
    else disk_save(disk_pending);
}

/* reads the header of the selected file for the preview */
static void disk_read_info(void)
{
    char path[64];
    unsigned char *b = ph_iobuf();
    int len, i, oc, k;
    disk_info_for = disk_sel;
    for (i = 0; i < 6; i++) disk_info[i][0] = 0;
    if (disk_sel >= disk_count) return;
    disk_path(disk_names[disk_sel], path);
    len = (int)c93_file_size(path);
    if (len < 80 || len > PH_IO_SIZE) { strcpy(disk_info[0], "NOT A SONG"); return; }
    c93_load_file(path, b);
    if (b[0] != 'P' || b[1] != 'H' || b[2] != 'O' || b[3] != 'S') { strcpy(disk_info[0], "NOT A PHOSPHOR SONG"); return; }
    memcpy(disk_info[0], b + 16, 31); disk_info[0][31] = 0;
    if (!disk_info[0][0]) strcpy(disk_info[0], "(NO TITLE)");
    strcpy(disk_info[1], "BY ");
    memcpy(disk_info[1] + 3, b + 48, 31); disk_info[1][34] = 0;
    if (!b[48]) strcpy(disk_info[1], "BY (UNKNOWN)");
    oc = (b[12] << 8) | b[13];
    strcpy(disk_info[2], "SPEED ");
    fmt_dec(disk_info[2] + 6, b[6], 1);
    strcat(disk_info[2], "  TEMPO ");
    fmt_dec(disk_info[2] + strlen(disk_info[2]), b[7], 1);
    strcat(disk_info[2], " BPM");
    strcpy(disk_info[3], "ORDERS ");
    fmt_dec(disk_info[3] + 7, oc, 1);
    strcat(disk_info[3], "  PATTERNS ");
    fmt_dec(disk_info[3] + strlen(disk_info[3]), b[14], 1);
    strcpy(disk_info[4], "INSTRUMENTS ");
    fmt_dec(disk_info[4] + 12, b[15], 1);
    strcpy(disk_info[5], "FORMAT V");
    fmt_dec(disk_info[5] + 8, b[4], 1);
    strcat(disk_info[5], ", ");
    k = strlen(disk_info[5]);
    fmt_dec(disk_info[5] + k, len, 1);
    strcat(disk_info[5], " BYTES");
}

static void disk_open_sel(void)
{
    if (disk_sel >= disk_count) return;
    strcpy(disk_pending, disk_names[disk_sel]);
    if (modified) ui_ask("DISCARD CHANGES AND LOAD THIS SONG?", ACT_LOAD);
    else disk_confirmed(ACT_LOAD);
}

static void disk_save_as(void)
{
    strcpy(disk_name, song_file);
    if (disk_is_song(disk_name)) disk_name[strlen(disk_name) - 4] = 0;
    te_begin(disk_name, 20, 1);
    te_action = TE_SAVEAS;
}

void disk_tick(void)
{
    int i;
    for (i = 0; i < 22 && disk_scroll + i < disk_count; i++)
        if (ui_click(6, 24 + i * 10, 186, 10)) disk_sel = disk_scroll + i;
    if (ui_click(204, 150, 60, 12)) disk_open_sel();
    if (ui_click(268, 150, 60, 12)) { if (song_file[0]) disk_save(song_file); else disk_save_as(); }
    if (ui_click(332, 150, 66, 12)) disk_save_as();
    if (ui_click(402, 150, 60, 12)) ui_ask(modified ? "DISCARD CHANGES AND START A NEW SONG?" : "START A NEW SONG?", ACT_NEW);

    if (in_hit(KEY_UP)) disk_sel--;
    if (in_hit(KEY_DOWN)) disk_sel++;
    if (in_hit(KEY_PGUP)) disk_sel -= 20;
    if (in_hit(KEY_PGDN)) disk_sel += 20;
    disk_sel = iclamp(disk_sel, 0, disk_count > 0 ? disk_count - 1 : 0);
    if (disk_sel < disk_scroll) disk_scroll = disk_sel;
    if (disk_sel >= disk_scroll + 22) disk_scroll = disk_sel - 21;
    if (in_ctrl()) return;
    if (in_hit(KEY_ENTER)) disk_open_sel();
    if (in_hit('S')) { if (song_file[0]) disk_save(song_file); else disk_save_as(); }
    if (in_hit('A')) disk_save_as();
    if (in_hit('N')) ui_ask(modified ? "DISCARD CHANGES AND START A NEW SONG?" : "START A NEW SONG?", ACT_NEW);
    if (in_hit('R')) { disk_scan(); ui_msg("REFRESHED"); }
    if (in_hit(KEY_ESC)) ui_go(SC_PATTERN);
}

static void disk_button(int x, int y, int w, const char *label, const char *key)
{
    gx_rect(x, y, w, 12, ui_in(x, y, w, 12) ? K_CUR : K_PANEL2);
    gx_frame(x, y, w, 12, K_EDGE);
    gx_text3(x + 4, y + 4, K_FX, key);
    gx_text3(x + 6 + gx_w3(key), y + 4, K_TEXT, label);
}

void disk_draw(void)
{
    int i, y;
    char t[48];
    if (disk_info_for != disk_sel) disk_read_info();
    gx_rect(0, 12, SCR_W, 247, K_BG);
    gx_panel(4, 18, 192, 236, "SONGS/");
    if (!disk_count) gx_text5(10, 26, K_DIM, "NO SONGS YET");
    for (i = 0; i < 22 && disk_scroll + i < disk_count; i++)
    {
        y = 24 + i * 10;
        if (disk_scroll + i == disk_sel) gx_rect(6, y - 2, 188, 10, K_SEL);
        gx_text5(10, y, disk_scroll + i == disk_sel ? K_HI : K_TEXT, disk_names[disk_scroll + i]);
        if (!strcmp(disk_names[disk_scroll + i], song_file)) gx_text5(184, y, K_GREEN, "`");
    }

    gx_panel(200, 18, 276, 122, "SONG FILE");
    for (i = 0; i < 6; i++) gx_text5(208, 26 + i * 12 + (i > 1 ? 8 : 0), i == 0 ? K_NOTE : i == 1 ? K_INST : K_TEXT, disk_info[i]);

    disk_button(204, 150, 60, "LOAD", "ENTER");
    disk_button(268, 150, 60, "SAVE", "S");
    disk_button(332, 150, 66, "SAVE AS", "A");
    disk_button(402, 150, 60, "NEW", "N");

    gx_panel(200, 174, 276, 80, "CURRENT SONG");
    strcpy(t, song.title[0] ? song.title : "(NO TITLE)");
    gx_text5(208, 182, K_NOTE, t);
    strcpy(t, "FILE ");
    strcat(t, song_file[0] ? song_file : "(NOT SAVED YET)");
    if (modified) strcat(t, " - CHANGED");
    gx_text5(208, 194, modified ? K_AMBER : K_TEXT, t);
    if (te_editing(disk_name))
    {
        gx_rect(204, 210, 268, 24, K_PANEL2);
        gx_frame(204, 210, 268, 24, K_EDGE2);
        gx_text3(208, 213, K_DIM, "SAVE AS (ENTER TO SAVE, ESC TO CANCEL):");
        te_draw(208, 222, K_HI, disk_name, 1);
        gx_text5(208 + gx_w5(disk_name) + 8, 222, K_DIM, ".PHS");
    }
    else
    {
        gx_text3(208, 214, K_DIM, "SONGS LIVE IN PROGRAMS/PHOSPHOR/SONGS/");
        gx_text3(208, 223, K_DIM, "GAMES PLAY THEM WITH PHPLAY.C (SEE DOCS)");
        gx_text3(208, 232, K_DIM, "R REFRESHES THE LIST");
    }
    ui_statusbar("UP/DOWN CHOOSE  ENTER LOAD  S SAVE  A SAVE AS  N NEW  ESC BACK");
}
