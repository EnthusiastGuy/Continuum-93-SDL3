/*
 * PHOSPHOR ui: keyboard (auto-repeat, modifiers, piano layout) and mouse, the top bar with screen tabs and
 * transport, the status bar, yes/no dialogs, text entry, the help and title screens, screen dispatch.
 */

/* ------------------------------------------------------------------------------------------ input */

static unsigned char in_keys[32], in_prev[32];
static unsigned char in_hold[256];
int mouse_x, mouse_y, mouse_b, mouse_hit, mouse_rhit, mouse_drag;
static int mouse_pb;

void in_poll(void)
{
    int i, b, k;
    unsigned char *h;
    memcpy(in_prev, in_keys, 32);
    c93_read_keys(in_keys);
    for (i = 0; i < 32; i++)
    {
        h = in_hold + i * 8;
        if (!in_keys[i])
        {
            if (in_prev[i]) memset(h, 0, 8);
            continue;
        }
        for (b = 0; b < 8; b++)
        {
            if ((in_keys[i] >> (7 - b)) & 1)
            {
                k = h[b];
                h[b] = (unsigned char)(k < 250 ? k + 1 : 247);
            }
            else h[b] = 0;
        }
    }
    b = c93_read_mouse(&mouse_x, &mouse_y);
    mouse_hit = (b & 1) && !(mouse_pb & 1);
    mouse_rhit = (b & 2) && !(mouse_pb & 2);
    mouse_drag = (b & 1) && (mouse_pb & 1);
    mouse_b = b;
    mouse_pb = b;
}

int in_down(int key) { return c93_key_down(in_keys, key); }
int in_shift(void) { return in_down(KEY_SHIFT); }
int in_ctrl(void) { return in_down(KEY_CTRL); }
int in_alt(void) { return in_down(KEY_ALT); }

int in_hit(int key)
{
    int h = in_hold[key & 255];
    return h == 1 || (h > 18 && (h - 18) % 3 == 0);
}

static int in_pressed(int key) { return in_hold[key & 255] == 1; }

int in_hex_digit(void)
{
    int k;
    if (in_ctrl() || in_alt()) return -1;
    for (k = 0; k < 10; k++) if (in_hit('0' + k) || in_hit(96 + k)) return k;
    for (k = 0; k < 6; k++) if (in_hit('A' + k)) return 10 + k;
    return -1;
}

/* Two-row piano: Z S X D C V G B H N J M , L . ; /  and  Q 2 W 3 E R 5 T 6 Y 7 U I 9 O 0 P [ = ] */
static const unsigned char in_piano_keys[] =
{
    'Z', 'S', 'X', 'D', 'C', 'V', 'G', 'B', 'H', 'N', 'J', 'M', 188, 'L', 190, 186, 191,
    'Q', '2', 'W', '3', 'E', 'R', '5', 'T', '6', 'Y', '7', 'U', 'I', '9', 'O', '0', 'P', 219, 187, 221
};
static const unsigned char in_piano_semi[] =
{
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16,
    12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31
};

int in_piano(void)
{
    int i, k;
    if (in_ctrl() || in_alt()) return -1;
    for (i = 0; i < (int)sizeof(in_piano_keys); i++)
    {
        k = in_piano_keys[i];
        if (opt.kbd == 1 && (k == 'Y' || k == 'Z')) k = k == 'Y' ? 'Z' : 'Y';
        if (in_pressed(k)) return in_piano_semi[i];
    }
    return -1;
}

int ui_in(int x, int y, int w, int h) { return mouse_x >= x && mouse_x < x + w && mouse_y >= y && mouse_y < y + h; }
int ui_click(int x, int y, int w, int h) { return mouse_hit && ui_in(x, y, w, h); }
int ui_rclick(int x, int y, int w, int h) { return mouse_rhit && ui_in(x, y, w, h); }

/* ------------------------------------------------------------------------------------------ messages, dialogs, text */

static char ui_msg_text[64];
static int ui_msg_t;
static char ui_ask_text[64];
static int ui_ask_action, ui_quit;

void ui_msg(const char *s)
{
    strncpy(ui_msg_text, s, 63);
    ui_msg_text[63] = 0;
    ui_msg_t = 180;
}

void ui_ask(const char *question, int action)
{
    strncpy(ui_ask_text, question, 63);
    ui_ask_text[63] = 0;
    ui_ask_action = action;
}

void ui_do(int action)
{
    if (action == ACT_QUIT) ui_quit = 1;
    else if (action == ACT_NEW) { song_new(); ui_go(SC_PATTERN); ui_msg("NEW SONG"); }
    else if (action == ACT_LOAD || action == ACT_SAVE_OVER) disk_confirmed(action);
}

int te_active, te_action;
static char *te_target, te_backup[40];
static int te_max, te_cursor_t, te_fresh;   /* te_fresh: the first typed character replaces the text */

void te_begin(char *buf, int max, int upper)
{
    te_target = buf;
    te_max = max;
    strcpy(te_backup, buf);
    te_active = 1;
    te_action = TE_MODIFY;
    te_cursor_t = 0;
    te_fresh = 1;
}

int te_editing(const char *buf) { return te_active && te_target == buf; }

/* draws a text field's content with the cursor when it is being edited */
void te_draw(int x, int y, int c, const char *buf, int font5)
{
    int w;
    w = font5 ? gx_text5(x, y, c, buf) : gx_text3(x, y, c, buf);
    if (te_editing(buf) && (frame & 16)) gx_rect(x + w + 1, y, font5 ? 5 : 3, font5 ? 7 : 5, K_HI);
}

/* 1 when finished (Enter), -1 cancelled (Esc) */
static int te_tick(void)
{
    int n = strlen(te_target), k, c = 0;
    if (in_hit(KEY_ENTER)) { te_active = 0; return 1; }
    if (in_hit(KEY_ESC)) { strcpy(te_target, te_backup); te_active = 0; return -1; }
    if (in_hit(KEY_BKSP) && n > 0) { te_target[n - 1] = 0; te_fresh = 0; return 0; }
    for (k = 'A'; k <= 'Z' && !c; k++) if (in_hit(k)) c = k;
    for (k = '0'; k <= '9' && !c; k++) if (in_hit(k)) c = k;
    if (!c && in_hit(KEY_SPACE)) c = ' ';
    if (!c && in_hit(189)) c = in_shift() ? '_' : '-';
    if (!c && in_hit(190)) c = '.';
    if (!c && in_hit(191)) c = in_shift() ? '?' : '/';
    if (c && te_fresh) { te_target[0] = 0; n = 0; }
    if (c) te_fresh = 0;
    if (c && n < te_max) { te_target[n] = (char)c; te_target[n + 1] = 0; }
    return 0;
}

/* ------------------------------------------------------------------------------------------ screens */

static int ui_prev_screen = SC_PATTERN;
static int ui_title_t, ui_help_scroll, ui_last_rows, ui_title_autoplay = 1;

void ui_go(int screen)
{
    if (screen == scr) return;
    if (scr != SC_TITLE && scr != SC_HELP) ui_prev_screen = scr;
    scr = screen;
    if (screen == SC_DISK) disk_scan();
    if (screen == SC_TITLE) ui_title_t = 0;
}

void ui_preview(int note)
{
    if (note < 0 || note >= PH_NOTES) return;
    ph_note(&song, cur_inst, note, song.inst[cur_inst].f[PH_IF_VOLUME], opt.preview_ms, cur_ch);
}

/* F5 song from the current order, F6 loop the pattern, F7 song from the cursor row, F8 stop */
void ui_transport(void)
{
    if (in_pressed(KEY_F(5))) { ph_play(&song, cur_order); ui_msg("PLAY SONG"); }
    if (in_pressed(KEY_F(6))) { ph_play_pattern(&song, cur_order, 0); ui_msg("PLAY PATTERN"); }
    if (in_pressed(KEY_F(7))) { ph_play_from(&song, cur_order, cur_row); ui_msg("PLAY FROM CURSOR"); }
    if (in_pressed(KEY_F(8))) { ph_stop(); ui_msg("STOP"); }
}

static const char *ui_tab_name[5] = { "F2 PATTERN", "F3 INSTRUMENT", "F4 SONG", "F9 DISK", "F10 HELP" };
static const int ui_tab_screen[5] = { SC_PATTERN, SC_INST, SC_SONG, SC_DISK, SC_HELP };

void ui_topbar(void)
{
    int i, x, w, s;
    char buf[48], t[8];
    gx_rect(0, 0, SCR_W, 11, K_PANEL2);
    gx_rect(0, 11, SCR_W, 1, K_EDGE);
    for (i = 0; i < 8; i++)
    {
        t[0] = "PHOSPHOR"[i];
        t[1] = 0;
        gx_text5(4 + i * 6, 2, K_LOGO + ((i * 3 + frame / 3) & 31), t);
    }
    x = 58;
    for (i = 0; i < 5; i++)
    {
        w = gx_w3(ui_tab_name[i]) + 8;
        if (scr == ui_tab_screen[i]) { gx_rect(x, 1, w, 10, K_PANEL); gx_rect(x, 1, w, 1, K_EDGE2); }
        gx_text3(x + 4, 4, scr == ui_tab_screen[i] ? K_HI : K_DIM, ui_tab_name[i]);
        if (ui_click(x, 0, w, 11)) ui_go(ui_tab_screen[i]);
        x += w + 2;
    }

    /* transport: state, position, time, CPU */
    x = 290;
    s = ph.state;
    gx_text5(x, 2, s ? K_GREEN : K_DIM, s ? "`" : "{");
    if (ui_click(x - 2, 0, 9, 11)) { if (s) ph_stop(); else ph_play(&song, cur_order); }
    strcpy(buf, s == PH_PATTERN ? "LOOP" : s ? "SONG" : "STOP");
    gx_text3(x + 8, 4, s ? K_TEXT : K_DIM, buf);
    if (s)
    {
        fmt_hex(buf, ph.order, 2);
        strcat(buf, "/");
        fmt_hex(buf + 3, ph.row, 2);
        gx_text3(x + 28, 4, K_DIM, buf);
        {
            int sec = (int)(now_ms - ph.row_ms) / 1000 + ph.row_count * ph.speed * ph_tick_us(ph.bpm) / 1000000;
            fmt_dec(buf, sec / 60, 2);
            strcat(buf, ":");
            fmt_dec(buf + strlen(buf), sec % 60, 2);
            gx_text3(x + 54, 4, K_TEXT, buf);
        }
    }
    strcpy(buf, "CPU ");
    fmt_dec(buf + 4, perf_avg / 10, 1);
    strcat(buf, ".");
    fmt_dec(buf + strlen(buf), perf_avg % 10, 1);
    strcat(buf, " MAX ");
    fmt_dec(buf + strlen(buf), perf_max / 10, 1);
    strcat(buf, "MS");
    gx_text3(SCR_W - 4 - gx_w3(buf), 4, perf_max > 120 ? K_RED : K_DIM, buf);
}

void ui_statusbar(const char *hints)
{
    int x;
    char buf[40];
    gx_rect(0, 259, SCR_W, 11, K_PANEL2);
    gx_rect(0, 259, SCR_W, 1, K_EDGE);
    if (ui_msg_t > 0) gx_text3(4, 262, K_AMBER, ui_msg_text);
    else gx_text3(4, 262, K_DIM, hints);
    x = SCR_W - 4;
    strcpy(buf, song_file[0] ? song_file : "(UNSAVED)");
    if (modified) strcat(buf, "*");
    x -= gx_w3(buf);
    gx_text3(x, 262, modified ? K_AMBER : K_DIM, buf);
    if (edit_mode)
    {
        x -= 22;
        gx_rect(x - 2, 260, 19, 9, K_RED);
        gx_text3(x, 262, K_BLACK, "REC");
    }
}

static void ui_dialog(void)
{
    int w = gx_w5(ui_ask_text) + 24, x, y = 108;
    if (w < 200) w = 200;
    x = (SCR_W - w) / 2;
    gx_rect(x + 3, y + 3, w, 46, K_SHADOW);
    gx_panel(x, y, w, 46, "CONFIRM");
    gx_text5c(SCR_W / 2, y + 10, K_HI, ui_ask_text);
    gx_text3(SCR_W / 2 - gx_w3("Y = YES      N / ESC = NO") / 2, y + 30, K_DIM, "Y = YES      N / ESC = NO");
}

/* ------------------------------------------------------------------------------------------ help */

/* '#' heading, otherwise "KEYS|WHAT" */
static const char *ui_help[] =
{
    "#SCREENS AND TRANSPORT",
    "F2 / F3 / F4 / F9|PATTERN, INSTRUMENT, SONG, DISK",
    "F10 / F12|THIS HELP / TITLE AND ABOUT",
    "F5|PLAY THE SONG FROM THE CURRENT ORDER",
    "F6|LOOP THE CURRENT PATTERN",
    "F7|PLAY THE SONG FROM THE CURSOR ROW",
    "F8|STOP (STARTED NOTES RING OUT)",
    "SPACE|STOP IF PLAYING, ELSE TOGGLE RECORD (EDIT) MODE",
    "CTRL+S / CTRL+O|SAVE THE SONG / OPEN THE DISK SCREEN",
    "CTRL+N / CTRL+Q|NEW SONG / QUIT",
    "#PATTERN: MOVING",
    "ARROWS|MOVE (LEFT/RIGHT GO THROUGH THE COLUMNS)",
    "TAB / SHIFT+TAB|NEXT / PREVIOUS CHANNEL",
    "PGUP / PGDN|16 ROWS UP / DOWN",
    "HOME / END|FIRST / LAST ROW",
    "CTRL+PGUP / PGDN|PREVIOUS / NEXT ORDER POSITION",
    "ALT+PGUP / PGDN|PREVIOUS / NEXT PATTERN NUMBER",
    "CTRL+UP / DOWN|OCTAVE UP / DOWN",
    "CTRL+LEFT / RIGHT|PREVIOUS / NEXT INSTRUMENT",
    "CTRL+0..9|EDIT STEP (ROWS THE CURSOR MOVES AFTER AN ENTRY)",
    "CTRL+F|FOLLOW PLAYBACK ON / OFF",
    "#PATTERN: ENTERING",
    "Z S X D C V G B H N J M|PIANO, LOWER OCTAVE (, L . ; / CONTINUE)",
    "Q 2 W 3 E R 5 T 6 Y 7 U|PIANO, UPPER OCTAVE (I 9 O 0 P [ = ] CONTINUE)",
    "1|NOTE CUT ^^^ (GATE ENDS, 3 MS RELEASE)",
    "` (BACKQUOTE)|NOTE OFF === (GATE ENDS, RELEASE PLAYS)",
    "0-9 A-F|HEX DIGITS IN THE INSTRUMENT / VOLUME / PARAMETER COLUMNS",
    "A-Z|EFFECT LETTER IN THE EFFECT COLUMN",
    "DEL|CLEAR THE FIELD (NOTE COLUMN: NOTE, INSTRUMENT, VOLUME)",
    "SHIFT+DEL|CLEAR THE WHOLE CELL",
    "INS / BACKSPACE|INSERT / DELETE A ROW IN THE CHANNEL (SHIFT: ALL)",
    "ENTER|PLAY THE ROW UNDER THE CURSOR",
    "ALT+1..8 / ALT+S|MUTE A CHANNEL / SOLO THE CURSOR CHANNEL",
    "ALT+0|UNMUTE ALL",
    "#PATTERN: BLOCKS",
    "SHIFT+MOVE|SELECT A BLOCK",
    "CTRL+L|SELECT THE CHANNEL, AGAIN: THE PATTERN",
    "CTRL+C / X / V|COPY / CUT / PASTE",
    "CTRL+M|MIX PASTE (ONLY INTO EMPTY FIELDS)",
    "DEL|CLEAR THE BLOCK",
    "ALT+Q / ALT+A|TRANSPOSE UP / DOWN A SEMITONE (SHIFT: OCTAVE)",
    "CTRL+I|INTERPOLATE VOLUMES AND EFFECT VALUES",
    "CTRL+B|SET THE CURRENT INSTRUMENT ON EVERY NOTE",
    "CTRL+Z / CTRL+Y|UNDO / REDO",
    "ESC|DROP THE SELECTION",
    "#INSTRUMENT SCREEN",
    "UP / DOWN|CHOOSE A FIELD",
    "LEFT / RIGHT|CHANGE IT (SHIFT: x10, CTRL: FINE)",
    "PGUP / PGDN|PREVIOUS / NEXT INSTRUMENT",
    "ENTER|EDIT THE NAME / PREVIEW",
    "PIANO KEYS|PREVIEW NOTES",
    "CTRL+G / SHIFT+CTRL+G|NEXT / PREVIOUS GENERATOR, MAKES A NEW SOUND",
    "CTRL+R / CTRL+M|RANDOMIZE / MUTATE",
    "CTRL+C / CTRL+V|COPY / PASTE THE INSTRUMENT",
    "MOUSE|CLICK FIELDS, DRAG SLIDERS, CLICK GENERATORS",
    "#SONG SCREEN",
    "TAB|SWITCH BETWEEN SETTINGS AND THE ORDER LIST",
    "0-9 A-F|TYPE A PATTERN NUMBER INTO THE ORDER SLOT",
    "+ / -|NEXT / PREVIOUS PATTERN NUMBER IN THE SLOT",
    "INS / DEL|INSERT / REMOVE AN ORDER SLOT",
    "CTRL+D|CLONE THE SLOT'S PATTERN INTO A NEW PATTERN",
    "ENTER|EDIT THE SLOT'S PATTERN",
    "#EFFECTS (EFFECT COLUMN, PARAMETER XX IN HEX)",
    "AXX|SPEED: XX TICKS PER ROW (01-1F)",
    "BXX|JUMP TO ORDER XX AFTER THIS ROW",
    "CXX|BREAK: NEXT ORDER, FROM ROW XX",
    "DXX|DELAY THE NOTE BY XX TICKS",
    "EXX / FXX|SLIDE DOWN / UP XX SEMITONES OVER THE NOTE",
    "GXX|GLIDE FROM THE PREVIOUS NOTE IN XX TICKS (00: ONE ROW)",
    "HXY|VIBRATO: SPEED X, DEPTH Y",
    "JXY|ARPEGGIO: NOTE, +X, +Y SEMITONES, ONE STEP PER TICK",
    "KXX|CUT THE NOTE AFTER XX TICKS",
    "LXX|NOTE LENGTH: EXACTLY XX TICKS (MAY OVERLAP THE NEXT)",
    "MXX|CHANNEL VOLUME 00-40",
    "NXX|DETUNE: XX-80 CENTS (80 = NONE)",
    "QXY|RATCHET: RETRIGGER EVERY Y TICKS, X = FADE PER HIT",
    "RXX|RELEASE: XX TICKS",
    "TXX|TEMPO: XX BPM (20-FF)",
    "WXX|DUTY CYCLE XX/FF",
    "XXX|WAVE TYPE XX",
    "YXX / ZXX|HIGH-PASS / LOW-PASS CUTOFF XX/FF",
    "#ABOUT THE SOUND",
    "EVERY NOTE IS ONE XSOUND PLAY|RENDERED WHOLE WHEN IT STARTS",
    "GATE INSTRUMENTS|LAST UNTIL THE NEXT NOTE, OFF OR CUT IN THE CHANNEL",
    "ONESHOT INSTRUMENTS|ALWAYS PLAY THEIR OWN ENVELOPE",
    "STOPPING|NOTES ALREADY STARTED RING OUT (NO NOTE-OFF)",
    "MONO|THE MACHINE HAS NO PANNING",
};
#define UI_HELP_N ((int)(sizeof(ui_help) / sizeof(ui_help[0])))

static void ui_help_tick(void)
{
    int page = 24;
    if (in_hit(KEY_UP)) ui_help_scroll--;
    if (in_hit(KEY_DOWN)) ui_help_scroll++;
    if (in_hit(KEY_PGUP)) ui_help_scroll -= page;
    if (in_hit(KEY_PGDN)) ui_help_scroll += page;
    if (in_hit(KEY_HOME)) ui_help_scroll = 0;
    if (in_hit(KEY_END)) ui_help_scroll = UI_HELP_N;
    ui_help_scroll = iclamp(ui_help_scroll, 0, UI_HELP_N - page > 0 ? UI_HELP_N - page : 0);
    if (in_hit(KEY_ESC)) ui_go(ui_prev_screen);
}

static void ui_help_draw(void)
{
    int i, y = 22, n;
    char key[40];
    const char *s, *bar;
    gx_panel(4, 18, SCR_W - 8, 238, "HELP - EVERY KEY");
    for (i = ui_help_scroll; i < UI_HELP_N && y < 250; i++, y += 9)
    {
        s = ui_help[i];
        if (s[0] == '#')
        {
            gx_rect(10, y + 3, SCR_W - 20, 1, K_FAINT);
            gx_rect(10, y, gx_w5(s + 1) + 8, 8, K_PANEL);
            gx_text5(14, y + 1, K_FX, s + 1);
            continue;
        }
        bar = strchr(s, '|');
        n = bar ? (int)(bar - s) : strlen(s);
        if (n > 39) n = 39;
        memcpy(key, s, n);
        key[n] = 0;
        gx_text5(14, y + 1, K_NOTE, key);
        if (bar) gx_text5(168, y + 1, K_TEXT, bar + 1);
    }
    /* scroll bar */
    gx_rect(SCR_W - 10, 24, 2, 226, K_FAINT);
    gx_rect(SCR_W - 10, 24 + ui_help_scroll * 200 / UI_HELP_N, 2, 26, K_EDGE2);
}

/* ------------------------------------------------------------------------------------------ title / about */

static void ui_title_draw(void)
{
    int i, x, y, w, lw = gx_logo_w(6), lx = (SCR_W - lw) / 2, ly = 52, t = ui_title_t;
    int c, lvl, beam;
    char buf[48];

    /* phosphor bands with a sweeping beam */
    beam = (t * 3) % (SCR_H + 60) - 30;
    for (y = 0; y < SCR_H; y += 3)
    {
        int d = y - beam;
        c = (y / 3) & 1 ? K_BG2 : K_BG;
        if (d > -12 && d < 0) c = K_BEAT;
        if (d >= 0 && d < 3) c = K_BAR;
        gx_rect(0, y, SCR_W, 3, c);
    }

    /* the eight channel meters as a skyline behind the logo */
    for (i = 0; i < PH_CHANNELS; i++)
    {
        lvl = iclamp(ph_level(&ph.ch[i], now_ms) * 3, 0, 256);
        w = 40;
        x = SCR_W / 2 - 4 * 52 + i * 52 + 6;
        y = lvl * 46 / 256;
        for (c = 0; c < y; c += 3) gx_rect(x, 146 - c, w, 2, K_RAMP + c * 31 / 46);
    }

    gx_logo(lx, ly + (t < 30 ? (30 - t) * (30 - t) / 12 : 0), 6, frame / 2);
    gx_text5c(SCR_W / 2, ly + 50, K_TEXT, "EIGHT CHANNEL XSOUND TRACKER");
    gx_rect(SCR_W / 2 - 100, ly + 62, 200, 1, K_EDGE);

    vis_deck_scope(SCR_W / 2 - 100, 154, 200, 34);

    if (ph.state && song.title[0])
    {
        strcpy(buf, "NOW PLAYING: ");
        strcat(buf, song.title);
        gx_text5c(SCR_W / 2, 198, K_NOTE, buf);
    }
    if ((t / 30) & 1 || t < 30) gx_text5c(SCR_W / 2, 214, K_HI, "PRESS ANY KEY");
    gx_text3(SCR_W / 2 - gx_w3("F10 HELP   F5 PLAY   F8 STOP") / 2, 228, K_DIM, "F10 HELP   F5 PLAY   F8 STOP");
    strcpy(buf, "VERSION ");
    strcat(buf, VERSION);
    strcat(buf, " - PART OF CONTINUUM 93 - MIT LICENSE");
    gx_text3(SCR_W / 2 - gx_w3(buf) / 2, 252, K_FAINT, buf);
}

static void ui_title_tick(void)
{
    int k;
    ui_title_t++;
    if (ui_title_t < 20) return;
    if (in_pressed(KEY_F(5)) || in_pressed(KEY_F(8))) return;
    if (in_pressed(KEY_F(10))) { ui_go(SC_HELP); return; }
    for (k = 8; k < 256; k++)
        if (in_pressed(k) && k != KEY_SHIFT && k != KEY_CTRL && k != KEY_ALT && (k < 160 || k > 165))
        {
            if (ui_title_autoplay) ph_stop();
            ui_title_autoplay = 0;
            ui_go(ui_prev_screen);
            return;
        }
    if (mouse_hit) { if (ui_title_autoplay) ph_stop(); ui_title_autoplay = 0; ui_go(ui_prev_screen); }
}

/* ------------------------------------------------------------------------------------------ dispatch */

int ui_tick(void)
{
    gx_palette_anim();
    vis_update();
    if (ui_msg_t > 0) ui_msg_t--;
    if (ph.state && ph.row_count != ui_last_rows) { ui_last_rows = ph.row_count; gx_flash(ph.row % (song.beat ? song.beat : 4) ? 60 : 140); }

    if (ui_ask_action)
    {
        if (in_pressed('Y') || in_pressed(KEY_ENTER)) { int a = ui_ask_action; ui_ask_action = 0; ui_do(a); }
        else if (in_pressed('N') || in_pressed(KEY_ESC)) ui_ask_action = 0;
    }
    else if (te_active) te_done(te_tick());
    else
    {
        ui_transport();
        if (in_pressed(KEY_F(2))) ui_go(SC_PATTERN);
        if (in_pressed(KEY_F(3))) ui_go(SC_INST);
        if (in_pressed(KEY_F(4))) ui_go(SC_SONG);
        if (in_pressed(KEY_F(9))) ui_go(SC_DISK);
        if (in_pressed(KEY_F(10))) ui_go(scr == SC_HELP ? ui_prev_screen : SC_HELP);
        if (in_pressed(KEY_F(12))) ui_go(SC_TITLE);
        if (in_ctrl() && in_pressed('S')) { if (song_file[0]) disk_save(song_file); else ui_go(SC_DISK); }
        if (in_ctrl() && in_pressed('O')) ui_go(SC_DISK);
        if (in_ctrl() && in_pressed('N')) ui_ask(modified ? "DISCARD CHANGES AND START A NEW SONG?" : "START A NEW SONG?", ACT_NEW);
        if (in_ctrl() && in_pressed('Q')) ui_ask(modified ? "QUIT WITHOUT SAVING?" : "QUIT PHOSPHOR?", ACT_QUIT);
        if (in_pressed(KEY_SPACE) && scr != SC_TITLE && ph.state) { ph_stop(); ui_msg("STOP"); in_hold[KEY_SPACE] = 2; }
        switch (scr)
        {
            case SC_TITLE: ui_title_tick(); break;
            case SC_PATTERN: pat_tick(); break;
            case SC_INST: ins_tick(); break;
            case SC_SONG: song_tick(); break;
            case SC_DISK: disk_tick(); break;
            case SC_HELP: ui_help_tick(); break;
        }
    }

    switch (scr)
    {
        case SC_TITLE: ui_title_draw(); break;
        case SC_PATTERN: pat_draw(); break;
        case SC_INST: ins_draw(); break;
        case SC_SONG: song_draw(); break;
        case SC_DISK: disk_draw(); break;
        case SC_HELP:
            gx_rect(0, 0, SCR_W, SCR_H, K_BG);
            ui_help_draw();
            ui_statusbar("UP/DOWN/PGUP/PGDN SCROLL   ESC/F10 BACK");
            break;
    }
    if (scr != SC_TITLE) ui_topbar();
    if (ui_ask_action) ui_dialog();
    return ui_quit;
}
