/*
 * PRISMFALL platform layer: input (keyboard + 4 gamepads -> actions), sound PLAY, IEEE floats, files,
 * the settings table. See pf_core.h for the contract.
 */

Settings cfg;
int frame;
Event events[MAX_EVENTS];
int event_count;

void ev_push(int type, int player, int x, int y, int a, int b, int c, int d)
{
    if (event_count >= MAX_EVENTS) return;
    Event *e = &events[event_count++];
    e->type = type; e->player = player; e->x = x; e->y = y;
    e->a = a; e->b = b; e->c = c; e->d = d;
}

/* ------------------------------------------------------------------------------------------ integer helpers */

int imod(int a, int m) { int r = a - (a / m) * m; return r < 0 ? r + m : r; }
int idiv(int a, int b) { int q = a / b; if ((a - q * b) != 0 && ((a < 0) != (b < 0))) q--; return q; }
int iclamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
int iabs(int v) { return v < 0 ? -v : v; }
int rnd(int n) { return n > 0 ? rand() % n : 0; }

void fmt_int(char *out, int v, int digits)
{
    char tmp[12];
    int n = 0, neg = v < 0;
    if (neg) v = -v;
    do { tmp[n++] = (char)('0' + v % 10); v /= 10; } while (v > 0);
    while (n < digits) tmp[n++] = '0';
    if (neg) *out++ = '-';
    for (int i = 0; i < n; i++) out[i] = tmp[n - 1 - i];
    out[n] = 0;
}

void fmt_time(char *out, int frames)
{
    int cs = frames * 100 / FPS;            /* centiseconds */
    int m = cs / 6000, s = (cs / 100) % 60, c = cs % 100;
    fmt_int(out, m, 1);
    int n = strlen(out);
    out[n++] = ':';
    fmt_int(out + n, s, 2);
    n += 2;
    out[n++] = '.';
    fmt_int(out + n, c, 2);
}

/* ------------------------------------------------------------------------------------------ input */

static unsigned char in_keys[32], in_prev_keys[32];
static unsigned char in_pad_raw[41];
static unsigned int in_pad_now[4], in_pad_prev[4];
static unsigned int in_act_now[CTRL_COUNT], in_act_prev[CTRL_COUNT];
static int in_menu_hold[ACT_COUNT];
static int in_menu_fire;                /* bit per ACT_*: menu action fired this frame */

static void plat_read_pads(unsigned char *state)
{
    asm("LD BCD, (QRS + 1)\nLD A, 0x14\nINT 0x02, A");
}

int in_key_down(int key) { return c93_key_down(in_keys, key); }
int in_key_pressed(int key) { return c93_key_down(in_keys, key) && !c93_key_down(in_prev_keys, key); }

int in_any_key_pressed(void)
{
    for (int k = 1; k < 256; k++)
        if (in_key_pressed(k)) return k;
    return 0;
}

int in_pad_connected(int pad) { return (in_pad_raw[0] >> pad) & 1; }
int in_pad_down(int pad, int padb) { return padb < PADB_COUNT && ((in_pad_now[pad] >> padb) & 1); }
int in_pad_pressed(int pad, int padb) { return padb < PADB_COUNT && ((in_pad_now[pad] & ~in_pad_prev[pad]) >> padb) & 1; }

int in_any_pad_pressed(int *pad, int *padb)
{
    for (int p = 0; p < 4; p++)
        for (int b = 0; b < PADB_COUNT; b++)
            if (in_pad_pressed(p, b)) { *pad = p; *padb = b; return 1; }
    return 0;
}

/* Decodes INT 2 / 0x14's 10 bytes per pad into PADB_* bits; the left stick also drives the d-pad bits */
static unsigned int in_decode_pad(int i)
{
    if (!in_pad_connected(i)) return 0;
    unsigned char *o = in_pad_raw + 1 + i * 10;
    unsigned int v = o[0];                                  /* d-pad U D L R, A B X Y */
    v |= (unsigned int)(o[2] & 15) << PADB_LB;              /* LB RB LT RT */
    if (o[2] & 16) v |= 1 << PADB_START;
    if (o[2] & 32) v |= 1 << PADB_BACK;
    if (o[3] & 1) v |= 1 << PADB_LSTICK;
    if (o[3] & 2) v |= 1 << PADB_RSTICK;
    int lx = o[6], ly = o[7];                               /* 0..255, centre ~127, y up = larger */
    if (ly > 200) v |= 1 << PADB_LS_UP;                     /* not d-pad up: a nudged stick must not hard drop */
    if (ly < 55) v |= (1 << PADB_LS_DOWN) | (1 << PADB_DOWN);
    if (lx < 55) v |= (1 << PADB_LS_LEFT) | (1 << PADB_LEFT);
    if (lx > 200) v |= (1 << PADB_LS_RIGHT) | (1 << PADB_RIGHT);
    return v;
}

static unsigned int in_keys_mask(const int *map)
{
    unsigned int m = 0;
    for (int a = 0; a < ACT_COUNT; a++)
        if (map[a] && in_key_down(map[a])) m |= 1u << a;
    return m;
}

static unsigned int in_pad_mask(int pad)
{
    unsigned int m = 0;
    for (int a = 0; a < ACT_COUNT; a++)
        if (cfg.padmap[a] < PADB_COUNT && in_pad_down(pad, cfg.padmap[a])) m |= 1u << a;
    return m;
}

void in_poll(void)
{
    memcpy(in_prev_keys, in_keys, sizeof(in_keys));
    c93_read_keys(in_keys);
    plat_read_pads(in_pad_raw);
    for (int p = 0; p < 4; p++)
    {
        in_pad_prev[p] = in_pad_now[p];
        in_pad_now[p] = in_decode_pad(p);
    }

    for (int c = 0; c < CTRL_COUNT; c++) in_act_prev[c] = in_act_now[c];
    in_act_now[CTRL_KB1] = in_keys_mask(cfg.key1) | in_keys_mask(cfg.key1b);
    in_act_now[CTRL_KB2] = in_keys_mask(cfg.key2);
    for (int p = 0; p < 4; p++) in_act_now[CTRL_PAD1 + p] = in_pad_mask(p);
    in_act_now[CTRL_CPU] = 0;
    in_act_now[CTRL_ANY] = in_act_now[CTRL_KB1] | in_act_now[CTRL_PAD1] | in_act_now[CTRL_PAD2] |
                           in_act_now[CTRL_PAD3] | in_act_now[CTRL_PAD4];

    /* Menu navigation: fixed keys + every pad, with auto-repeat on directions */
    unsigned int pads = in_pad_now[0] | in_pad_now[1] | in_pad_now[2] | in_pad_now[3];
    int down[ACT_COUNT];
    memset(down, 0, sizeof(down));
    down[ACT_UP] = in_key_down(C93_KEY_UP) || in_key_down('W') || ((pads >> PADB_UP) & 1);
    down[ACT_SOFT] = in_key_down(C93_KEY_DOWN) || in_key_down('S') || ((pads >> PADB_DOWN) & 1);
    down[ACT_LEFT] = in_key_down(C93_KEY_LEFT) || in_key_down('A') || ((pads >> PADB_LEFT) & 1);
    down[ACT_RIGHT] = in_key_down(C93_KEY_RIGHT) || in_key_down('D') || ((pads >> PADB_RIGHT) & 1);
    down[ACT_OK] = in_key_down(C93_KEY_ENTER) || in_key_down(C93_KEY_SPACE) || ((pads >> PADB_A) & 1) || ((pads >> PADB_START) & 1);
    down[ACT_BACK] = in_key_down(C93_KEY_ESCAPE) || in_key_down(C93_KEY_BACKSPACE) || ((pads >> PADB_B) & 1) || ((pads >> PADB_BACK) & 1);
    down[ACT_PAUSE] = in_key_down(C93_KEY_ESCAPE) || in_key_down('P') || ((pads >> PADB_START) & 1);
    in_menu_fire = 0;
    for (int a = 0; a < ACT_COUNT; a++)
    {
        if (!down[a]) { in_menu_hold[a] = 0; continue; }
        int h = ++in_menu_hold[a];
        int repeat = a == ACT_UP || a == ACT_SOFT || a == ACT_LEFT || a == ACT_RIGHT;
        if (h == 1 || (repeat && h > 18 && (h - 18) % 5 == 0)) in_menu_fire |= 1 << a;
    }
}

int in_act_down(int ctrl, int act) { return (in_act_now[ctrl] >> act) & 1; }
int in_act_pressed(int ctrl, int act) { return ((in_act_now[ctrl] & ~in_act_prev[ctrl]) >> act) & 1; }
int in_act_released(int ctrl, int act) { return ((~in_act_now[ctrl] & in_act_prev[ctrl]) >> act) & 1; }
int in_menu_pressed(int act) { return (in_menu_fire >> act) & 1; }

const char *in_key_name(int key, char *buf)
{
    if ((key >= 'A' && key <= 'Z') || (key >= '0' && key <= '9')) { buf[0] = (char)key; buf[1] = 0; return buf; }
    if (key >= 112 && key <= 123) { buf[0] = 'F'; fmt_int(buf + 1, key - 111, 1); return buf; }
    if (key >= 96 && key <= 105) { strcpy(buf, "NUM"); fmt_int(buf + 3, key - 96, 1); return buf; }
    switch (key)
    {
        case 0: return "-";
        case 8: return "BKSP";      case 9: return "TAB";       case 13: return "ENTER";
        case 27: return "ESC";      case 32: return "SPACE";    case 37: return "LEFT";
        case 38: return "UP";       case 39: return "RIGHT";    case 40: return "DOWN";
        case 160: return "LSHIFT";  case 161: return "RSHIFT";  case 162: return "LCTRL";
        case 163: return "RCTRL";   case 164: return "LALT";    case 165: return "RALT";
        case 188: return ",";       case 190: return ".";       case 191: return "/";
        case 186: return ";";       case 222: return "'";       case 189: return "-";
        case 187: return "=";       case 219: return "[";       case 221: return "]";
        case 36: return "HOME";     case 35: return "END";      case 33: return "PGUP";
        case 34: return "PGDN";     case 45: return "INS";      case 46: return "DEL";
        case 20: return "CAPS";     case 220: return "\\";      case 192: return "`";
    }
    strcpy(buf, "K");
    fmt_int(buf + 1, key, 1);
    return buf;
}

const char *in_padb_name(int padb)
{
    static const char *names[PADB_COUNT] =
    {
        "DPAD UP", "DPAD DOWN", "DPAD LEFT", "DPAD RIGHT", "A", "B", "X", "Y",
        "LB", "RB", "LT", "RT", "START", "BACK", "L3", "R3",
        "LSTICK UP", "LSTICK DOWN", "LSTICK LEFT", "LSTICK RIGHT"
    };
    return padb < PADB_COUNT ? names[padb] : "-";
}

/* ------------------------------------------------------------------------------------------ sound */

/* IEEE-754 single precision bits of num/den, by binary long division (no floats in this C) */
unsigned int plat_f32(int num, int den)
{
    unsigned int sign = 0;
    if (num == 0) return 0;
    if (num < 0) { sign = 0x80000000u; num = -num; }
    if (den < 0) { sign ^= 0x80000000u; den = -den; }
    unsigned int ip = (unsigned int)num / (unsigned int)den, r = (unsigned int)num % (unsigned int)den;
    unsigned int m;
    int e;
    if (ip)
    {
        int h = 31;
        while (!((ip >> h) & 1)) h--;
        e = h;
        if (h > 23) m = ip >> (h - 23);
        else
        {
            m = ip;
            for (int k = h; k < 23; k++)
            {
                r <<= 1;
                m = (m << 1) | (r >= (unsigned int)den);
                if (r >= (unsigned int)den) r -= den;
            }
        }
    }
    else
    {
        e = 0;
        do { e--; r <<= 1; } while (r < (unsigned int)den && e > -126);   /* first 1 bit of the fraction */
        r -= den;
        m = 1;
        for (int k = 0; k < 23; k++)
        {
            r <<= 1;
            m = (m << 1) | (r >= (unsigned int)den);
            if (r >= (unsigned int)den) r -= den;
        }
    }
    return sign | ((unsigned int)(e + 127) << 23) | (m & 0x7FFFFF);
}

static unsigned char plat_sound_def[128];

static int plat_put_f(int at, int num, int den)
{
    unsigned int b = plat_f32(num, den);
    plat_sound_def[at] = (unsigned char)(b >> 24);
    plat_sound_def[at + 1] = (unsigned char)(b >> 16);
    plat_sound_def[at + 2] = (unsigned char)(b >> 8);
    plat_sound_def[at + 3] = (unsigned char)b;
    return at + 4;
}

static void plat_play_def(unsigned char *def)
{
    asm("LD BCD, (QRS + 1)\nPLAY BCD");
}

/* Builds the XSound definition (flags: wave, attack/decay, punch, freq ramp, vibrato, arpeggio, duty, lpf) and
   PLAYs it; the APU reads it at once, so the buffer is free again on return */
void plat_play(const Sfx *s)
{
    if (s->volume <= 0) return;
    int wave = s->wave;
    if (!(wave <= 21 || (wave >= 50 && wave <= 52))) wave = 3;
    /* peak = gain x 2 (jsfxr) x the wave's peak x (1 + 2 punch); gain = e^v - 1, so v = ln(1 + gain) ~ 2g / (2 + g) */
    int wpeak = wave == 1 ? 100 - iclamp(s->duty, 0, 900) / 10 : 100;
    if (wave == 3 || wave == 4)                        /* +-0.5; a narrow pulse rides up by (0.5 - width) / 2 */
    {
        int h = wave == 3 ? 500 - iclamp(s->duty, 0, 1000) / 2 : iclamp(s->duty, 10, 990);
        wpeak = 50 + (500 - (h < 500 ? h : 1000 - h)) / 20;
    }
    int gain = iclamp(s->volume, 0, 100) * 1000000 / (2 * wpeak * (100 + 2 * iclamp(s->punch, 0, 100)));   /* x10000 */
    unsigned int flags = (1u << 15) | (1u << 14) | (1u << 13) | (1u << 12) | (1u << 11) | (1u << 10) | (1u << 9) | (1u << 5);
    plat_sound_def[0] = (unsigned char)(flags >> 8);
    plat_sound_def[1] = (unsigned char)flags;
    int at = 2;
    at = plat_put_f(at, s->freq > 100 ? s->freq : 100, 100);
    at = plat_put_f(at, s->sustain, 1000);
    at = plat_put_f(at, 2 * gain * 10000 / (20000 + gain), 10000);
    plat_sound_def[at++] = (unsigned char)wave;
    at = plat_put_f(at, s->attack, 1000);
    at = plat_put_f(at, s->decay, 1000);
    at = plat_put_f(at, s->punch, 100);
    at = plat_put_f(at, 20, 1);                                     /* frequency floor (Hz) */
    at = plat_put_f(at, s->slide, 44100);                           /* Hz per second -> per sample */
    at = plat_put_f(at, 0, 1);
    at = plat_put_f(at, s->vib_depth, 1000);
    at = plat_put_f(at, s->vib_speed, 1000);
    at = plat_put_f(at, s->arp_mod, 1000);
    at = plat_put_f(at, s->arp_speed, 1000);
    at = plat_put_f(at, s->duty, 1000);
    at = plat_put_f(at, 0, 1);
    at = plat_put_f(at, s->lpf > 0 && s->lpf < 1000 ? s->lpf : 1000, 1000);
    at = plat_put_f(at, 0, 1);
    at = plat_put_f(at, 0, 1);
    plat_play_def(plat_sound_def);
}

/* ------------------------------------------------------------------------------------------ files */

static void plat_path(const char *name, char *out)
{
    strcpy(out, "programs/prismfall/");
    strcat(out, name);
}

int plat_load(const char *name, void *dst, int len)
{
    char path[96];
    plat_path(name, path);
    if (!c93_file_exists(path) || (int)c93_file_size(path) != len) return 0;
    c93_load_file(path, dst);
    return 1;
}

void plat_save(const char *name, const void *src, int len)
{
    char path[96];
    plat_path(name, path);
    c93_save_file(path, src, len);
}

/* ------------------------------------------------------------------------------------------ settings */

void set_defaults(Settings *s)
{
    memset(s, 0, sizeof(Settings));
    s->magic = SET_MAGIC;
    s->rotation = 0; s->randomizer = 0; s->piece_set = 0; s->next_count = 5; s->hold = 1; s->ghost = 3;
    s->hard_drop = 1; s->up_action = 0; s->lock_delay = 30; s->lock_reset = 0; s->das = 10; s->arr = 2;
    s->soft_speed = 3; s->are = 6; s->clear_delay = 20; s->gravity_mode = 0; s->board_w = 10; s->board_h = 20;
    s->irs = 1; s->rot180 = 1; s->spins = 1; s->scoring = 0; s->start_level = 1; s->garbage_mess = 3;
    s->cascade = 0; s->powerups = 0; s->overdrive = 1; s->visibility = 0; s->big = 0; s->mirror = 0;
    s->hint = 0; s->cpu_level = 5; s->countdown = 1;
    s->theme = 0; s->block_style = 0; s->background = 0; s->particles = 2; s->shake = 1; s->grid = 1;
    s->show_stats = 1; s->popups = 1;
    s->sfx_volume = 7; s->music_volume = 5; s->music_track = 0;

    /* Keyboard 1: arrows, Space hard drop, Up / X rotate right, Z / LCtrl rotate left, A 180, C / LShift hold */
    s->key1[ACT_LEFT] = C93_KEY_LEFT;   s->key1[ACT_RIGHT] = C93_KEY_RIGHT; s->key1[ACT_SOFT] = C93_KEY_DOWN;
    s->key1[ACT_HARD] = C93_KEY_SPACE;  s->key1[ACT_CW] = C93_KEY_UP;       s->key1[ACT_CCW] = 'Z';
    s->key1[ACT_180] = 'A';             s->key1[ACT_HOLD] = 'C';            s->key1[ACT_PAUSE] = C93_KEY_ESCAPE;
    s->key1[ACT_SPECIAL] = 'V';         s->key1[ACT_UP] = C93_KEY_UP;       s->key1[ACT_OK] = C93_KEY_ENTER;
    s->key1[ACT_BACK] = C93_KEY_ESCAPE;
    s->key1b[ACT_CW] = 'X';             s->key1b[ACT_CCW] = 162;            s->key1b[ACT_HOLD] = 160;
    s->key1b[ACT_PAUSE] = 'P';

    /* Keyboard 2 (second player): J L K I, U / O rotate, Y 180, H hold, B overdrive, P pause */
    s->key2[ACT_LEFT] = 'J';  s->key2[ACT_RIGHT] = 'L'; s->key2[ACT_SOFT] = 'K'; s->key2[ACT_HARD] = 'I';
    s->key2[ACT_CW] = 'O';    s->key2[ACT_CCW] = 'U';   s->key2[ACT_180] = 'Y';  s->key2[ACT_HOLD] = 'H';
    s->key2[ACT_PAUSE] = 'P'; s->key2[ACT_SPECIAL] = 'B'; s->key2[ACT_UP] = 'I'; s->key2[ACT_OK] = 'O';
    s->key2[ACT_BACK] = 'U';

    /* Pad: d-pad / left stick move, Up hard drop, A rotate right, B rotate left, Y 180, LB/RB hold, RT overdrive */
    s->padmap[ACT_LEFT] = PADB_LEFT;   s->padmap[ACT_RIGHT] = PADB_RIGHT; s->padmap[ACT_SOFT] = PADB_DOWN;
    s->padmap[ACT_HARD] = PADB_UP;     s->padmap[ACT_CW] = PADB_A;        s->padmap[ACT_CCW] = PADB_B;
    s->padmap[ACT_180] = PADB_Y;       s->padmap[ACT_HOLD] = PADB_LB;     s->padmap[ACT_PAUSE] = PADB_START;
    s->padmap[ACT_SPECIAL] = PADB_RT;  s->padmap[ACT_UP] = PADB_UP;       s->padmap[ACT_OK] = PADB_A;
    s->padmap[ACT_BACK] = PADB_B;

    s->p1_ctrl = CTRL_ANY;
    s->p2_ctrl = CTRL_PAD1;
}

SetDesc set_table[] =
{
    /* page, name, value, lo, hi, labels, help */
    { SETPAGE_GAME, "ROTATION", &cfg.rotation, 0, 4, "SRS|SRS+|ARS|CLASSIC|SEGA", "SRS: modern kicks. ARS: arcade. CLASSIC: 8-bit, no kicks" },
    { SETPAGE_GAME, "RANDOMIZER", &cfg.randomizer, 0, 5, "7-BAG|14-BAG|RANDOM|CLASSIC|HISTORY 4X6|35-POOL", "How the next pieces are chosen" },
    { SETPAGE_GAME, "PIECE SET", &cfg.piece_set, 0, 3, "TETRO|TETRO+PENTO|PENTO|MINI", "Four-block pieces, five-block pieces or small ones" },
    { SETPAGE_GAME, "NEXT PREVIEW", &cfg.next_count, 0, 6, 0, "How many upcoming pieces are shown" },
    { SETPAGE_GAME, "HOLD", &cfg.hold, 0, 1, "OFF|ON", "Keep one piece aside for later" },
    { SETPAGE_GAME, "GHOST", &cfg.ghost, 0, 3, "OFF|OUTLINE|SOLID|GLOW", "Shows where the piece will land" },
    { SETPAGE_GAME, "HARD DROP", &cfg.hard_drop, 0, 1, "OFF|ON", "Instant drop and lock" },
    { SETPAGE_GAME, "DROP KEY", &cfg.up_action, 0, 1, "HARD DROP|SONIC DROP", "Sonic drop falls instantly but does not lock" },
    { SETPAGE_GAME, "INITIAL ROT/HOLD", &cfg.irs, 0, 1, "OFF|ON", "Hold rotate or hold before a piece spawns" },
    { SETPAGE_GAME, "180 ROTATION", &cfg.rot180, 0, 1, "OFF|ON", "Allow flipping a piece in one move" },
    { SETPAGE_GAME, "DAS", &cfg.das, 1, 30, 0, "Frames before auto shift starts" },
    { SETPAGE_GAME, "ARR", &cfg.arr, 0, 10, 0, "Frames between auto shift steps (0 = instant)" },
    { SETPAGE_GAME, "SOFT DROP", &cfg.soft_speed, 0, 5, "X2|X5|X10|X20|X40|INSTANT", "Soft drop speed" },
    { SETPAGE_GAME, "ORACLE HINT", &cfg.hint, 0, 1, "OFF|ON", "The AI shows where it would place the piece" },
    { SETPAGE_GAME, "CPU LEVEL", &cfg.cpu_level, 1, 10, 0, "Strength of the VS CPU opponent" },
    { SETPAGE_GAME, "PLAYER 1 INPUT", &cfg.p1_ctrl, 0, 6, "ANY|KEYS 1|KEYS 2|PAD 1|PAD 2|PAD 3|PAD 4", "Input for player 1" },
    { SETPAGE_GAME, "PLAYER 2 INPUT", &cfg.p2_ctrl, 0, 6, "ANY|KEYS 1|KEYS 2|PAD 1|PAD 2|PAD 3|PAD 4", "Input for player 2 in 2P versus" },
    { SETPAGE_GAME, "COUNTDOWN", &cfg.countdown, 0, 1, "OFF|ON", "3-2-1-GO before each game" },

    { SETPAGE_RULES, "LOCK DELAY", &cfg.lock_delay, 0, 120, 0, "Frames a landed piece waits before locking" },
    { SETPAGE_RULES, "LOCK RESET", &cfg.lock_reset, 0, 3, "MOVE 15|STEP|INFINITE|NONE", "What restarts the lock delay" },
    { SETPAGE_RULES, "ENTRY DELAY", &cfg.are, 0, 30, 0, "Frames before the next piece appears (ARE)" },
    { SETPAGE_RULES, "LINE CLEAR DELAY", &cfg.clear_delay, 0, 60, 0, "Frames the line clear animation takes" },
    { SETPAGE_RULES, "GRAVITY", &cfg.gravity_mode, 0, 2, "MODE CURVE|ALWAYS 20G|ZERO", "Falling speed" },
    { SETPAGE_RULES, "START LEVEL", &cfg.start_level, 1, 30, 0, "Level the game starts at" },
    { SETPAGE_RULES, "BOARD WIDTH", &cfg.board_w, 4, 16, 0, "Columns in the field" },
    { SETPAGE_RULES, "BOARD HEIGHT", &cfg.board_h, 16, 24, 0, "Visible rows in the field" },
    { SETPAGE_RULES, "SPINS", &cfg.spins, 0, 2, "OFF|T-SPINS|ALL-SPINS", "Bonus for twisting pieces into tight spots" },
    { SETPAGE_RULES, "SCORING", &cfg.scoring, 0, 2, "GUIDELINE|CLASSIC|ARCADE", "Points table" },
    { SETPAGE_RULES, "GARBAGE MESS", &cfg.garbage_mess, 0, 10, 0, "How often the garbage hole moves (x10%)" },
    { SETPAGE_RULES, "CASCADE", &cfg.cascade, 0, 1, "OFF|ON", "Loose blocks fall after a clear: chain reactions" },
    { SETPAGE_RULES, "POWER GEMS", &cfg.powerups, 0, 1, "OFF|ON", "Bomb, laser, slow and gold gems inside pieces" },
    { SETPAGE_RULES, "OVERDRIVE", &cfg.overdrive, 0, 1, "OFF|ON", "Fill the meter, then slow time for double points" },
    { SETPAGE_RULES, "VISIBILITY", &cfg.visibility, 0, 3, "NORMAL|FADING|INVISIBLE|FLASHLIGHT", "Challenge: the stack hides itself" },
    { SETPAGE_RULES, "BIG MODE", &cfg.big, 0, 1, "OFF|ON", "Pieces made of 2x2 blocks" },

    { SETPAGE_VISUAL, "THEME", &cfg.theme, 0, 7, "NEON|ARCADE|HANDHELD|PASTEL|MONO|SYNTHWAVE|OCEAN|INFERNO", "Color scheme" },
    { SETPAGE_VISUAL, "BLOCKS", &cfg.block_style, 0, 5, "GLOSSY|FLAT|BEVEL|OUTLINE|RETRO|GEM", "Block look" },
    { SETPAGE_VISUAL, "BACKGROUND", &cfg.background, 0, 4, "STARFIELD|GRID|PLASMA|RAIN|CALM", "Animated backdrop" },
    { SETPAGE_VISUAL, "PARTICLES", &cfg.particles, 0, 2, "OFF|LOW|HIGH", "Sparks and debris" },
    { SETPAGE_VISUAL, "SCREEN SHAKE", &cfg.shake, 0, 1, "OFF|ON", "Shake on big clears and hard drops" },
    { SETPAGE_VISUAL, "GRID", &cfg.grid, 0, 1, "OFF|ON", "Field grid lines" },
    { SETPAGE_VISUAL, "STATS", &cfg.show_stats, 0, 1, "OFF|ON", "Pieces per second, attack, finesse" },
    { SETPAGE_VISUAL, "ACTION TEXT", &cfg.popups, 0, 1, "OFF|ON", "DOUBLE, T-SPIN, COMBO popups" },
    { SETPAGE_VISUAL, "VIEW", &cfg.mirror, 0, 3, "NORMAL|MIRROR|UPSIDE DOWN|BOTH", "Flip the field for a brain twist" },

    { SETPAGE_AUDIO, "SOUND FX", &cfg.sfx_volume, 0, 10, 0, "Effects volume" },
    { SETPAGE_AUDIO, "MUSIC", &cfg.music_volume, 0, 10, 0, "Music volume" },
    { SETPAGE_AUDIO, "TRACK", &cfg.music_track, 0, 5, "AUTO|NEON DRIFT|ARCADE PULSE|CRYSTAL CAVE|OVERCLOCK|OFF", "Background music" },
};
int set_count = sizeof(set_table) / sizeof(set_table[0]);

void set_label(const SetDesc *d, int value, char *out)
{
    if (!d->labels) { fmt_int(out, value, 1); return; }
    const char *p = d->labels;
    for (int i = d->lo; i < value && *p; i++)
    {
        while (*p && *p != '|') p++;
        if (*p == '|') p++;
    }
    int n = 0;
    while (p[n] && p[n] != '|' && n < 23) { out[n] = p[n]; n++; }
    out[n] = 0;
}

void set_load(void)
{
    set_defaults(&cfg);
    if (!plat_load("settings.dat", &cfg, sizeof(Settings)) || cfg.magic != SET_MAGIC)
        set_defaults(&cfg);
    for (int i = 0; i < set_count; i++)         /* a damaged file never yields out-of-range values */
        *set_table[i].value = iclamp(*set_table[i].value, set_table[i].lo, set_table[i].hi);
}

void set_save(void)
{
    cfg.magic = SET_MAGIC;
    plat_save("settings.dat", &cfg, sizeof(Settings));
}

void plat_init(void)
{
    memset(in_keys, 0, sizeof(in_keys));
    memset(in_pad_raw, 0, sizeof(in_pad_raw));
    srand(c93_millis() | 1);
    set_load();
}
