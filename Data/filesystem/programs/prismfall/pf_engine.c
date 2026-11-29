/*
 * PRISMFALL engine: pieces, rotation systems, randomizers, gravity/lock, spins, scoring, modes, garbage, AI.
 * Board coordinates: x grows right, y grows DOWN (row 0 = top of the hidden buffer).
 */

Game game;
Scores scores;

ModeInfo mode_info[MODE_COUNT] =
{
    { "MARATHON", "CLEAR 150 LINES. SPEED RISES EVERY 10" },
    { "SPRINT 40L", "CLEAR 40 LINES AS FAST AS YOU CAN" },
    { "ULTRA", "TWO MINUTES. SCORE AS MUCH AS YOU CAN" },
    { "CLASSIC", "8-BIT RULES: NO HOLD, NO GHOST, NO KICKS" },
    { "MASTER", "ARCADE 20G. REACH LEVEL 999 FOR THE TOP GRADE" },
    { "ZEN", "NO GAME OVER. JUST STACK AND BREATHE" },
    { "DIG", "DIG THROUGH 10 GARBAGE ROWS, FAST" },
    { "SURVIVAL", "GARBAGE RISES FASTER AND FASTER" },
    { "PRISM MISSIONS", "BEAT RANDOM MISSIONS BEFORE TIME RUNS OUT" },
    { "CASCADE", "POWER GEMS AND CHAIN REACTION GRAVITY" },
    { "VS CPU", "BATTLE THE MACHINE WITH GARBAGE ATTACKS" },
    { "VS 2 PLAYERS", "LOCAL BATTLE: KEYBOARD AND GAMEPAD" },
};

/* ------------------------------------------------------------------------------------------ shapes */

/* Rotation families: 0 SRS (SRS, SRS+), 1 ARS/SEGA (bottom-aligned, 2-state I/S/Z), 2 CLASSIC (right-handed) */
#define FAM_COUNT 3
static int sh_x[FAM_COUNT][PC_COUNT][4][MAX_CELLS];
static int sh_y[FAM_COUNT][PC_COUNT][4][MAX_CELLS];
static int sh_n[PC_COUNT];
static int sh_box[PC_COUNT];        /* rotation box size (3: JLSTZ, 4: I, 2: O, 5: pentominoes) */

/* Rotation-0 cells, x,y pairs, box size first, count second, -1 ends */
static const int eng_shapes[PC_COUNT][12] =
{
    { 4, 4, 0,1, 1,1, 2,1, 3,1 },                    /* I */
    { 2, 4, 0,0, 1,0, 0,1, 1,1 },                    /* O (shifted right 1 in its box) */
    { 3, 4, 1,0, 0,1, 1,1, 2,1 },                    /* T */
    { 3, 4, 1,0, 2,0, 0,1, 1,1 },                    /* S */
    { 3, 4, 0,0, 1,0, 1,1, 2,1 },                    /* Z */
    { 3, 4, 0,0, 0,1, 1,1, 2,1 },                    /* J */
    { 3, 4, 2,0, 0,1, 1,1, 2,1 },                    /* L */
    { 5, 5, 2,1, 3,1, 1,2, 2,2, 2,3 },               /* F */
    { 5, 5, 1,1, 2,1, 2,2, 3,2, 2,3 },               /* F' */
    { 5, 5, 0,2, 1,2, 2,2, 3,2, 4,2 },               /* I5 */
    { 5, 5, 3,1, 0,2, 1,2, 2,2, 3,2 },               /* L5 */
    { 5, 5, 0,1, 0,2, 1,2, 2,2, 3,2 },               /* J5 */
    { 5, 5, 0,1, 1,1, 1,2, 2,2, 3,2 },               /* N */
    { 5, 5, 2,1, 3,1, 0,2, 1,2, 2,2 },               /* N' */
    { 5, 5, 1,1, 2,1, 3,1, 1,2, 2,2 },               /* P */
    { 5, 5, 1,1, 2,1, 3,1, 2,2, 3,2 },               /* P' */
    { 5, 5, 1,1, 2,1, 3,1, 2,2, 2,3 },               /* T5 */
    { 5, 5, 1,1, 3,1, 1,2, 2,2, 3,2 },               /* U */
    { 5, 5, 1,1, 1,2, 1,3, 2,3, 3,3 },               /* V */
    { 5, 5, 1,1, 1,2, 2,2, 2,3, 3,3 },               /* W */
    { 5, 5, 2,1, 1,2, 2,2, 3,2, 2,3 },               /* X */
    { 5, 5, 2,1, 0,2, 1,2, 2,2, 3,2 },               /* Y */
    { 5, 5, 1,1, 0,2, 1,2, 2,2, 3,2 },               /* Y' */
    { 5, 5, 1,1, 2,1, 2,2, 2,3, 3,3 },               /* Z5 */
    { 5, 5, 2,1, 3,1, 2,2, 1,3, 2,3 },               /* Z5' */
    { 3, 1, 1,1 },                                   /* mono */
    { 2, 2, 0,0, 1,0 },                              /* domino */
    { 3, 3, 0,1, 1,1, 2,1 },                         /* I3 */
    { 2, 3, 0,0, 0,1, 1,1 },                         /* L3 */
};

static void eng_build_shapes(void)
{
    for (int p = 0; p < PC_COUNT; p++)
    {
        int n = eng_shapes[p][0], cnt = eng_shapes[p][1];
        int ox = p == PC_O ? 1 : 0;
        sh_n[p] = cnt;
        sh_box[p] = p == PC_O ? 4 : n;
        for (int r = 0; r < 4; r++)
            for (int i = 0; i < cnt; i++)
            {
                int x = eng_shapes[p][2 + i * 2], y = eng_shapes[p][3 + i * 2];
                for (int k = 0; k < r; k++) { int t = x; x = n - 1 - y; y = t; }   /* clockwise in the n x n box */
                sh_x[0][p][r][i] = x + ox;
                sh_y[0][p][r][i] = y;
            }
    }

    /* ARS / classic: state r is SRS state r+2 pushed down to the bottom of the box; I/S/Z have two states */
    for (int f = 1; f < FAM_COUNT; f++)
        for (int p = 0; p < PC_COUNT; p++)
            for (int r = 0; r < 4; r++)
            {
                int src = (r + 2) & 3;
                if (p <= PC_L && p != PC_O)
                {
                    if (p == PC_I || p == PC_S || p == PC_Z)
                    {
                        src = (r & 1) ? 3 : 2;                                  /* vertical: left column */
                        if (f == 2 && (r & 1)) src = 1;                         /* classic: right-handed */
                        if (p == PC_I) src = (r & 1) ? 1 : 0;
                    }
                }
                else if (p != PC_O) src = r;
                int maxy = 0;
                for (int i = 0; i < sh_n[p]; i++) if (sh_y[0][p][src][i] > maxy) maxy = sh_y[0][p][src][i];
                int dy = (p <= PC_L && p != PC_I && p != PC_O) ? 2 - maxy : 0;
                if (p == PC_I && !(r & 1)) dy = f == 2 ? 1 : 0;                   /* classic I sits one row lower */
                for (int i = 0; i < sh_n[p]; i++)
                {
                    sh_x[f][p][r][i] = sh_x[0][p][src][i];
                    sh_y[f][p][r][i] = sh_y[0][p][src][i] + dy;
                }
            }
}

static int eng_family(void) { return game.r_rotation <= 1 ? 0 : game.r_rotation == 3 ? 2 : 1; }

int eng_piece_cells(int piece, int rot, int *xs, int *ys)
{
    if (piece < 0 || piece >= PC_COUNT) return 0;
    int f = eng_family();
    for (int i = 0; i < sh_n[piece]; i++) { xs[i] = sh_x[f][piece][rot & 3][i]; ys[i] = sh_y[f][piece][rot & 3][i]; }
    return sh_n[piece];
}

int eng_piece_color(int piece)
{
    static const int tetro[7] = { 4, 2, 6, 3, 0, 5, 1 };   /* I cyan, O yellow, T purple, S green, Z red, J blue, L orange */
    if (piece < 0 || piece >= PC_COUNT) return 7;
    if (piece <= PC_L) return tetro[piece];
    return (piece * 3) % 8;
}

int eng_spawn_preview_rot(int piece) { return 0; }

/* ------------------------------------------------------------------------------------------ board helpers */

static int eng_solid(const Player *p, int x, int y)
{
    if (x < 0 || x >= p->bw || y >= p->bh) return 1;
    if (y < 0) return 0;
    return p->cell[y][x] != 0;
}

static int eng_fits(const Player *p, int piece, int rot, int x, int y)
{
    int f = eng_family();
    for (int i = 0; i < sh_n[piece]; i++)
        if (eng_solid(p, x + sh_x[f][piece][rot & 3][i], y + sh_y[f][piece][rot & 3][i])) return 0;
    return 1;
}

int eng_drop_y(const Player *p, int piece, int rot, int x)
{
    int y = 0;
    while (y < p->bh && !eng_fits(p, piece, rot, x, y)) y++;     /* first spot that fits from the top */
    if (y >= p->bh) return -1;
    while (eng_fits(p, piece, rot, x, y + 1)) y++;
    return y;
}

int eng_ghost_y(const Player *p)
{
    if (p->piece == PC_NONE || p->state != PS_FALLING) return p->py;
    int y = p->py;
    while (eng_fits(p, p->piece, p->rot, p->px, y + 1)) y++;
    return y;
}

static void eng_copy_row(Player *p, int dst, int src)
{
    for (int x = 0; x < p->bw; x++) { p->cell[dst][x] = p->cell[src][x]; p->age[dst][x] = p->age[src][x]; }
}

static void eng_clear_row(Player *p, int r)
{
    for (int x = 0; x < p->bw; x++) { p->cell[r][x] = 0; p->age[r][x] = 0; }
}

static int eng_row_full(const Player *p, int r)
{
    for (int x = 0; x < p->bw; x++) if (!p->cell[r][x]) return 0;
    return 1;
}

static int eng_stack_height(const Player *p)
{
    for (int r = 0; r < p->bh; r++)
        for (int x = 0; x < p->bw; x++)
            if (p->cell[r][x]) return p->bh - r;
    return 0;
}

static int eng_board_empty(const Player *p) { return eng_stack_height(p) == 0; }

/* ------------------------------------------------------------------------------------------ randomizers */

static int eng_drought[MAX_PLAYERS][PC_COUNT];
static int eng_last_rand[MAX_PLAYERS];
static int eng_first[MAX_PLAYERS];

static int eng_rand(Player *p, int n)
{
    p->seed = p->seed * 1103515245u + 12345u;
    return n > 0 ? (int)((p->seed >> 16) & 0x7FFF) % n : 0;
}

static int eng_pool(int *out)
{
    int n = 0, set = cfg.piece_set;
    if (game.mode == MODE_CLASSIC || game.mode == MODE_MASTER) set = 0;
    if (set != 2) for (int i = 0; i <= PC_L; i++) out[n++] = i;
    if (set == 1 || set == 2) for (int i = PC_P5_F; i <= PC_P5_Z2; i++) out[n++] = i;
    if (set == 3) for (int i = PC_M1; i <= PC_M3L; i++) out[n++] = i;
    return n;
}

static int eng_in_history(const Player *p, int piece)
{
    for (int i = 0; i < 4; i++) if (p->history[i] == piece) return 1;
    return 0;
}

static int eng_generate(Player *p, int idx)
{
    int pool[PC_COUNT];
    int n = eng_pool(pool);
    int kind = cfg.randomizer, piece;
    if (game.mode == MODE_CLASSIC) kind = 3;
    if (game.mode == MODE_MASTER) kind = 4;
    if (kind == 5 && n > 7) kind = 4;                    /* the 35-pool is a tetromino idea */

    if (kind == 0 || kind == 1)                          /* bags */
    {
        if (p->bag_pos >= p->bag_len)
        {
            int copies = kind == 1 && n * 2 <= 40 ? 2 : 1;
            p->bag_len = 0;
            for (int c = 0; c < copies; c++) for (int i = 0; i < n; i++) p->bag[p->bag_len++] = pool[i];
            for (int i = p->bag_len - 1; i > 0; i--)
            {
                int j = eng_rand(p, i + 1), t = p->bag[i];
                p->bag[i] = p->bag[j]; p->bag[j] = t;
            }
            p->bag_pos = 0;
        }
        piece = p->bag[p->bag_pos++];
    }
    else if (kind == 2) piece = pool[eng_rand(p, n)];
    else if (kind == 3)                                  /* 8-bit: roll n+1, reroll once on a repeat */
    {
        int r = eng_rand(p, n + 1);
        if (r == n || pool[r] == eng_last_rand[idx]) r = eng_rand(p, n);
        piece = pool[r];
    }
    else if (kind == 4)                                  /* history of 4, up to 6 rolls */
    {
        piece = pool[eng_rand(p, n)];
        for (int t = 0; t < 5 && (eng_in_history(p, piece) || (eng_first[idx] && n == 7 && (piece == PC_S || piece == PC_Z || piece == PC_O))); t++)
            piece = pool[eng_rand(p, n)];
        if (eng_first[idx] && n == 7) while (piece == PC_S || piece == PC_Z || piece == PC_O) piece = pool[eng_rand(p, n)];
    }
    else                                                 /* 35-pool with drought refill */
    {
        if (p->bag_len != 35)
        {
            p->bag_len = 35;
            for (int i = 0; i < 35; i++) p->bag[i] = i % 7;
        }
        int slot = eng_rand(p, 35);
        piece = p->bag[slot];
        for (int t = 0; t < 5 && eng_in_history(p, piece); t++) { slot = eng_rand(p, 35); piece = p->bag[slot]; }
        int worst = 0;
        for (int i = 0; i < 7; i++) if (eng_drought[idx][i] > eng_drought[idx][worst]) worst = i;
        p->bag[slot] = worst;
    }

    for (int i = 0; i < PC_COUNT; i++) eng_drought[idx][i]++;
    eng_drought[idx][piece] = 0;
    for (int i = 3; i > 0; i--) p->history[i] = p->history[i - 1];
    p->history[0] = piece;
    eng_last_rand[idx] = piece;
    eng_first[idx] = 0;
    return piece;
}

static int eng_next_piece(Player *p, int idx)
{
    int piece = p->queue[0];
    for (int i = 0; i < QUEUE_LEN - 1; i++) p->queue[i] = p->queue[i + 1];
    p->queue[QUEUE_LEN - 1] = eng_generate(p, idx);
    return piece;
}

/* ------------------------------------------------------------------------------------------ timing tables */

/* Guideline gravity, 1/65536 rows per frame, levels 1..20 */
static const int eng_grav_guideline[20] =
{
    1092, 1377, 1768, 2311, 3075, 4169, 5758, 8109, 11632, 17014,
    25343, 38460, 59687, 94980, 153841, 254016, 436907, 728178, 1213630, 1310720
};
/* 8-bit frames per row by level 0..29 */
static const int eng_classic_fpr[30] =
{
    48, 43, 38, 33, 28, 23, 18, 13, 8, 6, 5, 5, 5, 4, 4, 4, 3, 3, 3, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 1
};
/* Arcade master: level threshold -> gravity in 1/256 G */
static const int eng_master_lv[30] =
{
    0, 30, 35, 40, 50, 60, 70, 80, 90, 100, 120, 140, 160, 170, 200, 220, 230, 233, 236, 239, 243, 247, 251, 300, 330, 360, 400, 420, 450, 500
};
static const int eng_master_g[30] =
{
    4, 6, 8, 10, 12, 16, 32, 48, 64, 80, 96, 112, 128, 144, 4, 32, 64, 96, 128, 160, 192, 224, 256, 512, 768, 1024, 1280, 1024, 768, 5120
};

#define G20 (20 * 65536)

static int eng_gravity(const Player *p)
{
    int g;
    if (cfg.gravity_mode == 1) return G20;
    if (cfg.gravity_mode == 2) return 0;
    if (game.mode == MODE_CLASSIC) g = 65536 / eng_classic_fpr[iclamp(p->level, 0, 29)];
    else if (game.mode == MODE_MASTER)
    {
        int i = 0;
        while (i < 29 && p->level >= eng_master_lv[i + 1]) i++;
        g = eng_master_g[i] * 256;
    }
    else if (game.mode == MODE_ZEN) g = eng_grav_guideline[iclamp(cfg.start_level, 1, 20) - 1];
    else g = p->level > 20 ? G20 : eng_grav_guideline[iclamp(p->level, 1, 20) - 1];
    if (p->overdrive_timer > 0 || p->slow_timer > 0) g = g / 2;
    return g;
}

static int eng_master_section(const Player *p) { return iclamp(p->level / 100, 0, 9); }

static int eng_lock_delay(const Player *p)
{
    static const int master_lock[10] = { 30, 30, 30, 30, 30, 30, 30, 30, 24, 17 };
    if (game.mode == MODE_MASTER) return master_lock[eng_master_section(p)];
    if (game.mode == MODE_CLASSIC) return eng_classic_fpr[iclamp(p->level, 0, 29)];   /* slide until the next gravity step */
    return cfg.lock_delay;
}

static int eng_are(const Player *p)
{
    static const int master_are[10] = { 25, 25, 25, 25, 25, 16, 12, 6, 6, 6 };
    if (game.mode == MODE_MASTER) return master_are[eng_master_section(p)];
    if (game.mode == MODE_CLASSIC) return 10;
    return cfg.are;
}

static int eng_clear_delay(const Player *p)
{
    static const int master_clear[10] = { 40, 40, 40, 40, 40, 25, 16, 12, 6, 6 };
    if (game.mode == MODE_MASTER) return master_clear[eng_master_section(p)];
    if (game.mode == MODE_CLASSIC) return 20;
    return cfg.clear_delay;
}

static int eng_das(void) { return game.mode == MODE_CLASSIC ? 16 : cfg.das; }
static int eng_arr(void) { return game.mode == MODE_CLASSIC ? 6 : cfg.arr; }

/* ------------------------------------------------------------------------------------------ kicks */

/* SRS kicks, y UP as in the guideline (negated when applied), [from state][0 = cw, 1 = ccw][test] */
static const int kick_jlstz[4][2][10] =
{
    { { 0,0, -1,0, -1,1, 0,-2, -1,-2 }, { 0,0, 1,0, 1,1, 0,-2, 1,-2 } },
    { { 0,0, 1,0, 1,-1, 0,2, 1,2 },     { 0,0, 1,0, 1,-1, 0,2, 1,2 } },
    { { 0,0, 1,0, 1,1, 0,-2, 1,-2 },    { 0,0, -1,0, -1,1, 0,-2, -1,-2 } },
    { { 0,0, -1,0, -1,-1, 0,2, -1,2 },  { 0,0, -1,0, -1,-1, 0,2, -1,2 } },
};
static const int kick_i[4][2][10] =
{
    { { 0,0, -2,0, 1,0, -2,-1, 1,2 },  { 0,0, -1,0, 2,0, -1,2, 2,-1 } },
    { { 0,0, -1,0, 2,0, -1,2, 2,-1 },  { 0,0, 2,0, -1,0, 2,1, -1,-2 } },
    { { 0,0, 2,0, -1,0, 2,1, -1,-2 },  { 0,0, 1,0, -2,0, 1,-2, -2,1 } },
    { { 0,0, 1,0, -2,0, 1,-2, -2,1 },  { 0,0, -2,0, 1,0, -2,-1, 1,2 } },
};
static const int kick_180[4][12] =     /* SRS+ 180 kicks, y up */
{
    { 0,0, 0,1, 1,1, -1,1, 1,0, -1,0 },
    { 0,0, 1,0, 1,2, 1,1, 0,2, 0,1 },
    { 0,0, 0,-1, -1,-1, 1,-1, -1,0, 1,0 },
    { 0,0, -1,0, -1,2, -1,1, 0,2, 0,1 },
};
static const int kick_generic[16] = { 0,0, 1,0, -1,0, 0,1, 2,0, -2,0, 1,1, -1,1 };    /* y up */

/* ARS center-column rule: no kick for L/J/T when the first blocked cell (row by row) is in the middle column */
static int eng_ars_center_block(const Player *p, int rot)
{
    int f = eng_family();
    for (int y = 0; y < 3; y++)
        for (int x = 0; x < 3; x++)
            for (int i = 0; i < sh_n[p->piece]; i++)
                if (sh_x[f][p->piece][rot][i] == x && sh_y[f][p->piece][rot][i] == y && eng_solid(p, p->px + x, p->py + y))
                    return x == 1;
    return 0;
}

/* Tries a rotation by dir (1 cw, 3 ccw, 2 = 180); returns the kick index used + 1, or 0 */
static int eng_try_rotate(Player *p, int dir)
{
    int from = p->rot, to = (p->rot + dir) & 3, piece = p->piece;
    const int *k = kick_generic;
    int tests = 8;
    int rs = game.r_rotation;
    if (piece == PC_O && piece <= PC_L) { tests = 1; }
    else if (piece <= PC_L)
    {
        if (rs <= 1)
        {
            if (dir == 2) { k = kick_180[from]; tests = rs == 1 ? 6 : 2; }
            else { k = piece == PC_I ? kick_i[from][dir == 3] : kick_jlstz[from][dir == 3]; tests = 5; }
        }
        else if (rs == 2)                                /* ARS: right, then left; I never kicks */
        {
            tests = piece == PC_I ? 1 : 3;
            if ((piece == PC_T || piece == PC_L || piece == PC_J) && !eng_fits(p, piece, to, p->px, p->py) && eng_ars_center_block(p, to))
                tests = 1;
        }
        else tests = 1;                                  /* classic, sega: no kicks */
    }
    for (int t = 0; t < tests; t++)
    {
        int dx = k[t * 2], dy = -k[t * 2 + 1];
        if (eng_fits(p, piece, to, p->px + dx, p->py + dy))
        {
            p->px += dx; p->py += dy; p->rot = to;
            return t + 1;
        }
    }
    return 0;
}

/* ------------------------------------------------------------------------------------------ setup */

static int eng_human_ctrl(int idx)
{
    if (game.mode == MODE_VS_2P)
    {
        int c = idx == 0 ? cfg.p1_ctrl : cfg.p2_ctrl;
        if (c == CTRL_ANY) c = idx == 0 ? CTRL_KB1 : CTRL_PAD1;
        return c;
    }
    return cfg.p1_ctrl;
}

static void eng_spawn(Player *p, int idx, int piece);
static void eng_add_garbage(Player *p, int rows, int idx);

static void eng_mission_new(Player *p, int idx);

static void eng_reset_player(Player *p, int idx, unsigned int seed)
{
    memset(p, 0, sizeof(Player));
    int w = cfg.board_w, v = cfg.board_h;
    if (game.r_big) { w = w / 2; v = v / 2; if (w < 4) w = 4; }
    p->bw = w; p->vis = v; p->bh = v + BUFFER_ROWS;
    p->seed = seed;
    p->hold = PC_NONE;
    p->piece = PC_NONE;
    p->combo = -1;
    p->b2b = 0;
    p->level = game.mode == MODE_CLASSIC ? cfg.start_level - 1 : game.mode == MODE_MASTER ? 0 : cfg.start_level;
    p->is_cpu = game.demo || (game.mode == MODE_VS_CPU && idx == 1);
    p->ctrl = p->is_cpu ? CTRL_CPU : eng_human_ctrl(idx);
    p->garbage_hole = eng_rand(p, p->bw);
    p->state = PS_ARE;
    p->timer = 1;
    p->lowest_y = -99;
    for (int i = 0; i < 4; i++) p->history[i] = i < 2 ? PC_Z : PC_S;
    eng_first[idx] = 1;
    eng_last_rand[idx] = PC_NONE;
    for (int i = 0; i < PC_COUNT; i++) eng_drought[idx][i] = 0;
    for (int i = 0; i < QUEUE_LEN; i++) p->queue[i] = eng_generate(p, idx);
    if (game.mode == MODE_DIG) eng_add_garbage(p, 10, idx);
    if (game.mode == MODE_PRISM) { p->mission_timer = 45 * FPS; eng_mission_new(p, idx); }
    if (game.mode == MODE_SURVIVAL) p->mission_timer = 10 * FPS;       /* frames to the next garbage rise */
}

void eng_init(void)
{
    eng_build_shapes();
    memset(&game, 0, sizeof(game));
    game.state = GS_OVER;
    game.r_rotation = cfg.rotation;
}

void eng_start(int mode, int demo)
{
    memset(&game, 0, sizeof(game));
    game.mode = mode;
    game.demo = demo;
    game.winner = -1;
    game.nplayers = mode == MODE_VS_CPU || mode == MODE_VS_2P ? 2 : 1;

    game.r_rotation = cfg.rotation; game.r_next = cfg.next_count; game.r_hold = cfg.hold;
    game.r_ghost = cfg.ghost; game.r_hard_drop = cfg.hard_drop; game.r_spins = cfg.spins;
    game.r_scoring = cfg.scoring; game.r_cascade = cfg.cascade; game.r_powerups = cfg.powerups;
    game.r_overdrive = cfg.overdrive; game.r_visibility = cfg.visibility; game.r_big = cfg.big;
    if (mode == MODE_CLASSIC)
    {
        game.r_rotation = 3; game.r_next = 1; game.r_hold = 0; game.r_ghost = 0; game.r_hard_drop = 0;
        game.r_spins = 0; game.r_scoring = 1; game.r_overdrive = 0; game.r_powerups = 0; game.r_cascade = 0;
    }
    if (mode == MODE_MASTER) game.r_scoring = 2;
    if (mode == MODE_CASCADE) { game.r_cascade = 1; game.r_powerups = 1; }
    if (game.nplayers == 2 && game.r_next > 3) game.r_next = 3;    /* two fields leave room for three */

    unsigned int seed = c93_millis() * 2654435761u + (unsigned int)rand();
    for (int i = 0; i < game.nplayers; i++) eng_reset_player(&game.pl[i], i, seed);
    game.goal = mode == MODE_MARATHON ? 150 : mode == MODE_SPRINT ? 40 : mode == MODE_ULTRA ? 120 * FPS :
                mode == MODE_DIG ? 10 : mode == MODE_MASTER ? 999 : 0;
    if (cfg.countdown && !demo) { game.state = GS_COUNTDOWN; game.timer = 4 * 40; ev_push(EV_COUNTDOWN, 0, 0, 0, 3, 0, 0, 0); }
    else game.state = GS_PLAYING;
}

/* ------------------------------------------------------------------------------------------ garbage */

static void eng_add_garbage(Player *p, int rows, int idx)
{
    int over = 0;
    for (int n = 0; n < rows; n++)
    {
        for (int x = 0; x < p->bw; x++) if (p->cell[0][x]) over = 1;
        for (int r = 0; r < p->bh - 1; r++) eng_copy_row(p, r, r + 1);
        if (eng_rand(p, 10) < cfg.garbage_mess || game.mode == MODE_DIG)
        {
            int h = eng_rand(p, p->bw - 1);
            p->garbage_hole = h >= p->garbage_hole ? h + 1 : h;   /* always a different column */
        }
        int gem = game.r_powerups && eng_rand(p, 8) == 0 ? CELL_GEM_BOMB + eng_rand(p, 4) : 0;
        int gx = eng_rand(p, p->bw);
        for (int x = 0; x < p->bw; x++)
        {
            p->cell[p->bh - 1][x] = x == p->garbage_hole ? 0 : (gem && x == gx ? gem : CELL_GARBAGE);
            p->age[p->bh - 1][x] = 0;
        }
    }
    if (p->state == PS_FALLING)                          /* keep the falling piece clear of the rising floor */
        while (p->py > -4 && !eng_fits(p, p->piece, p->rot, p->px, p->py)) p->py--;
    if (rows) ev_push(EV_GARBAGE_IN, idx, 0, p->bh - 1, rows, 0, 0, 0);
    if (over && game.mode != MODE_ZEN) { p->state = PS_DEAD; ev_push(EV_TOPOUT, idx, 0, 0, 0, 0, 0, 0); }
}

static int eng_garbage_rows_left(const Player *p)
{
    int n = 0;
    for (int r = 0; r < p->bh; r++)
        for (int x = 0; x < p->bw; x++)
            if (p->cell[r][x] == CELL_GARBAGE || (p->cell[r][x] >= CELL_GEM_BOMB && p->cell[r][x] <= CELL_GEM_GOLD)) { n++; break; }
    return n;
}

/* ------------------------------------------------------------------------------------------ AI */

/* Rows as bit masks for a fast search */
static unsigned int ai_rows[MAX_BH];
static int ai_bw, ai_bh, ai_full;

static int ai_fits(int piece, int rot, int x, int y)
{
    int f = eng_family();
    for (int i = 0; i < sh_n[piece]; i++)
    {
        int cx = x + sh_x[f][piece][rot][i], cy = y + sh_y[f][piece][rot][i];
        if (cx < 0 || cx >= ai_bw || cy >= ai_bh) return 0;
        if (cy >= 0 && ((ai_rows[cy] >> cx) & 1)) return 0;
    }
    return 1;
}

static int ai_popcount(unsigned int v)
{
    v = v - ((v >> 1) & 0x55555555u);
    v = (v & 0x33333333u) + ((v >> 2) & 0x33333333u);
    v = (v + (v >> 4)) & 0x0F0F0F0Fu;
    return (int)((v * 0x01010101u) >> 24);
}

static int ai_low_bit(unsigned int v) { return ai_popcount((v & (0u - v)) - 1); }

/* El-Tetris style evaluation of the board after placing; returns a score (higher is better) */
static int ai_eval(int piece, int rot, int x, int y, int quad_hunter)
{
    static unsigned int rows[MAX_BH];
    int f = eng_family();
    for (int r = 0; r < ai_bh; r++) rows[r] = ai_rows[r];
    int top = ai_bh, used_well = 0;
    for (int i = 0; i < sh_n[piece]; i++)
    {
        int cx = x + sh_x[f][piece][rot][i], cy = y + sh_y[f][piece][rot][i];
        if (cy < 0) return -1000000;
        rows[cy] |= 1u << cx;
        if (cy < top) top = cy;
        if (cx == ai_bw - 1) used_well = 1;
    }
    int landing = ai_bh - top;
    int lines = 0, w = ai_bh - 1;
    for (int r = ai_bh - 1; r >= 0; r--)                 /* clear full rows */
    {
        if (rows[r] == (unsigned int)ai_full) { lines++; continue; }
        rows[w--] = rows[r];
    }
    while (w >= 0) rows[w--] = 0;

    /* Features with whole-row bit operations: one pass over the occupied rows */
    int row_tr = 0, col_tr = 0, holes = 0, wells = 0, maxh = 0, bump = 0;
    static int height[MAX_BW + 1], depth[MAX_BW + 2];
    unsigned int covered = 0, walls = 1u | (1u << (ai_bw + 1)), inner = ((1u << ai_bw) - 1) << 1;
    for (int c = 0; c < ai_bw; c++) { height[c] = 0; depth[c + 1] = 0; }
    int r0 = 0;
    while (r0 < ai_bh && !rows[r0]) r0++;
    unsigned int prev = 0;
    for (int r = r0; r < ai_bh; r++)
    {
        unsigned int m = rows[r], ext = (m << 1) | walls;
        row_tr += ai_popcount((ext ^ (ext >> 1)) & ((1u << (ai_bw + 1)) - 1));
        col_tr += ai_popcount(m ^ prev);
        prev = m;
        unsigned int fresh = m & ~covered;               /* columns whose top is this row */
        covered |= m;
        while (fresh) { int c = ai_low_bit(fresh); fresh &= fresh - 1; height[c] = ai_bh - r; }
        holes += ai_popcount(covered & ~m);
        unsigned int well = ~ext & (ext << 1) & (ext >> 1) & inner;    /* empty with both sides filled */
        for (unsigned int w2 = inner & ~well; w2; w2 &= w2 - 1) depth[ai_low_bit(w2)] = 0;
        for (; well; well &= well - 1) { int c = ai_low_bit(well); depth[c]++; wells += depth[c]; }
    }
    col_tr += ai_popcount(prev ^ (unsigned int)ai_full);  /* the floor counts as filled */
    for (int c = 0; c < ai_bw; c++)
    {
        if (height[c] > maxh) maxh = height[c];
        if (c) bump += iabs(height[c] - height[c - 1]);
    }
    int score = -450 * landing + 342 * lines - 322 * row_tr - 935 * col_tr - 790 * holes - 339 * wells;
    if (quad_hunter)                                     /* low stack: build for 4-line clears and keep the right well open */
    {
        static const int line_bonus[6] = { 0, -900, -500, 300, 4000, 5000 };
        score += line_bonus[lines > 5 ? 5 : lines] - 342 * lines;
        if (used_well && lines < 3) score -= 1200;
        score -= bump * 30;
    }
    if (maxh > ai_bh - BUFFER_ROWS - 2) score -= 50000;  /* about to top out */
    return score;
}

/* Best placement for a piece; returns score, fills *bx, *brot */
static int ai_search(Player *p, int piece, int *bx, int *brot, int noise)
{
    int best = -2000000000, height = eng_stack_height(p);
    int quad = height < p->vis / 2 && p->bw >= 6 && piece <= PC_L;
    int states = piece == PC_O ? 1 : (piece == PC_I || piece == PC_S || piece == PC_Z) && eng_family() != 0 ? 2 : 4;
    if (piece >= PC_M1) states = 4;
    *bx = p->px; *brot = 0;
    for (int rot = 0; rot < states; rot++)
        for (int x = -3; x < ai_bw + 1; x++)
        {
            int y = 0;
            if (!ai_fits(piece, rot, x, y)) continue;
            while (ai_fits(piece, rot, x, y + 1)) y++;
            int s = ai_eval(piece, rot, x, y, quad);
            if (noise) s += rnd(noise) - noise / 2;   /* not eng_rand: the piece sequence must stay fair */
            if (s > best) { best = s; *bx = x; *brot = rot; }
        }
    return best;
}

void ai_plan(Player *p)
{
    if (p->piece == PC_NONE) { p->ai_valid = 0; return; }
    ai_bw = p->bw; ai_bh = p->bh; ai_full = (1 << p->bw) - 1;
    for (int r = 0; r < p->bh; r++)
    {
        unsigned int m = 0;
        for (int x = 0; x < p->bw; x++) if (p->cell[r][x]) m |= 1u << x;
        ai_rows[r] = m;
    }
    int noise = p->is_cpu ? (10 - iclamp(cfg.cpu_level, 1, 10)) * 900 : 0;
    if (game.demo) noise = p == &game.pl[0] ? 0 : 1500;   /* demo versus: two different styles */
    int x, rot, hx, hrot;
    int s = ai_search(p, p->piece, &x, &rot, noise);
    p->ai_x = x; p->ai_rot = rot; p->ai_hold = 0; p->ai_valid = 1;
    if (game.r_hold && !p->hold_used)
    {
        int alt = p->hold != PC_NONE ? p->hold : p->queue[0];
        int hs = ai_search(p, alt, &hx, &hrot, noise);
        if (hs > s + 100) { p->ai_hold = 1; p->ai_x = hx; p->ai_rot = hrot; }
    }
}

/* ------------------------------------------------------------------------------------------ spawn, hold, lock */

static void eng_topout(Player *p, int idx)
{
    p->state = PS_DEAD;
    p->piece = PC_NONE;
    ev_push(EV_TOPOUT, idx, 0, 0, 0, 0, 0, 0);
}

static void eng_zen_wipe(Player *p, int idx)
{
    int keep = p->bh - p->vis / 3;                       /* clear everything above the bottom third */
    for (int r = 0; r < keep; r++) eng_clear_row(p, r);
    ev_push(EV_CLEAR, idx, 0, keep - 1, 0, EVF_PERFECT, 0, 0);
}

static void eng_spawn(Player *p, int idx, int piece)
{
    int f = eng_family(), maxy = 0, held_ihs = 0;
    p->piece = piece;
    p->rot = 0;
    for (int i = 0; i < sh_n[piece]; i++) if (sh_y[f][piece][0][i] > maxy) maxy = sh_y[f][piece][0][i];
    p->px = (p->bw - sh_box[piece]) / 2;
    p->py = BUFFER_ROWS - maxy;                          /* lowest row of the piece on the first visible row */
    p->grav_acc = 0;
    p->lock_timer = 0;
    p->lock_resets = 0;
    p->lowest_y = p->py;
    p->last_rotated = 0;
    p->last_kick = 0;
    p->state = PS_FALLING;

    /* Initial rotation / hold from buttons held during the entry delay */
    if (cfg.irs && !p->is_cpu && game.mode != MODE_CLASSIC)
    {
        if (game.r_hold && !p->hold_used && in_act_down(p->ctrl, ACT_HOLD)) held_ihs = 1;
        else
        {
            int dir = in_act_down(p->ctrl, ACT_CW) ? 1 : in_act_down(p->ctrl, ACT_CCW) ? 3 :
                      cfg.rot180 && in_act_down(p->ctrl, ACT_180) ? 2 : 0;
            if (dir && eng_fits(p, piece, (dir) & 3, p->px, p->py)) p->rot = dir;
        }
    }

    if (!eng_fits(p, piece, p->rot, p->px, p->py))
    {
        if (eng_fits(p, piece, p->rot, p->px, p->py - 1)) p->py--;
        else if (game.mode == MODE_ZEN) { eng_zen_wipe(p, idx); }
        else { eng_topout(p, idx); return; }
    }
    ev_push(EV_SPAWN, idx, p->px, p->py, piece, 0, 0, 0);
    p->ai_valid = 0;                                     /* CPUs plan in eng_cpu_input, one plan per frame */
    if (held_ihs) return;                                /* handled by the caller's hold check next frame */
    if (!p->is_cpu && cfg.hint && idx == 0 && game.nplayers == 1) ai_plan(p);
    if (p->is_cpu)
    {
        int lvl = iclamp(cfg.cpu_level, 1, 10);
        p->ai_think = game.demo ? 6 : (10 - lvl) * 4 + 2;
    }
}

static int eng_piece_keys_pl[MAX_PLAYERS];                /* finesse: inputs used for the current piece */

static void eng_hold(Player *p, int idx)
{
    if (!game.r_hold || p->hold_used) return;
    int cur = p->piece;
    p->hold_used = 1;
    if (p->hold == PC_NONE) { p->hold = cur; eng_spawn(p, idx, eng_next_piece(p, idx)); }
    else { int h = p->hold; p->hold = cur; eng_spawn(p, idx, h); }
    p->hold_used = 1;
    eng_piece_keys_pl[idx] = 0;
    ev_push(EV_HOLD, idx, p->px, p->py, p->hold, 0, 0, 0);
}

/* Minimal inputs to place a tetromino (simple finesse: rotations + taps, DAS to a wall counts 1) */
static int eng_finesse_min(const Player *p)
{
    int r = p->rot, rots = r == 0 ? 0 : r == 2 ? (cfg.rot180 ? 1 : 2) : 1;
    if (p->piece == PC_O) rots = 0;
    if ((p->piece == PC_I || p->piece == PC_S || p->piece == PC_Z) && r >= 2) rots = r == 2 ? 0 : 1;
    int f = eng_family(), minx = 99, maxx = -99;
    for (int i = 0; i < sh_n[p->piece]; i++)
    {
        int x = p->px + sh_x[f][p->piece][r][i];
        if (x < minx) minx = x;
        if (x > maxx) maxx = x;
    }
    int spawnx = (p->bw - sh_box[p->piece]) / 2;
    int dx = iabs(p->px - spawnx);
    int moves = dx;
    if (minx == 0 || maxx == p->bw - 1) moves = dx > 0 ? 1 : 0;
    else if (dx > 2) moves = 2;                           /* DAS to the wall and tap back */
    return rots + moves;
}

/* T-spin / all-spin detection after a rotation lock. Returns EVF_* bits */
static int eng_spin_flags(const Player *p)
{
    if (!game.r_spins || !p->last_rotated) return 0;
    int f = eng_family();
    if (p->piece == PC_T)
    {
        int cx = 0, cy = 0, has[4] = { 0, 0, 0, 0 };      /* center = the cell with 3 neighbours */
        for (int i = 0; i < 4; i++)
        {
            int n = 0, x = sh_x[f][PC_T][p->rot][i], y = sh_y[f][PC_T][p->rot][i];
            for (int j = 0; j < 4; j++)
                if (iabs(sh_x[f][PC_T][p->rot][j] - x) + iabs(sh_y[f][PC_T][p->rot][j] - y) == 1) n++;
            if (n == 3) { cx = x; cy = y; }
        }
        static const int dxs[4] = { 0, 1, 0, -1 }, dys[4] = { -1, 0, 1, 0 };
        for (int i = 0; i < 4; i++)
            for (int d = 0; d < 4; d++)
                if (sh_x[f][PC_T][p->rot][i] == cx + dxs[d] && sh_y[f][PC_T][p->rot][i] == cy + dys[d]) has[d] = 1;
        int point = 0;
        for (int d = 0; d < 4; d++) if (!has[d]) point = (d + 2) & 3;   /* the T points away from its missing arm */
        int bx = p->px + cx, by = p->py + cy;
        int corners = eng_solid(p, bx - 1, by - 1) + eng_solid(p, bx + 1, by - 1) + eng_solid(p, bx - 1, by + 1) + eng_solid(p, bx + 1, by + 1);
        if (corners < 3) return 0;
        int px = dxs[point], py = dys[point];
        int fx1 = bx + px + (py != 0 ? -1 : 0), fy1 = by + py + (px != 0 ? -1 : 0);
        int fx2 = bx + px + (py != 0 ? 1 : 0), fy2 = by + py + (px != 0 ? 1 : 0);
        int front = eng_solid(p, fx1, fy1) + eng_solid(p, fx2, fy2);
        if (front == 2 || p->last_kick == 5) return EVF_TSPIN;
        return EVF_TSPIN | EVF_MINI;
    }
    if (game.r_spins == 2 && !eng_fits(p, p->piece, p->rot, p->px - 1, p->py) && !eng_fits(p, p->piece, p->rot, p->px + 1, p->py) &&
        !eng_fits(p, p->piece, p->rot, p->px, p->py - 1))
        return EVF_SPIN;
    return 0;
}

static int eng_attack(Player *p, int lines, int flags, int perfect)
{
    static const int combo_tab[12] = { 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 4, 5 };
    int a = 0;
    if (flags & (EVF_TSPIN | EVF_SPIN)) a = (flags & EVF_MINI) ? (lines >= 2 ? 1 : 0) : lines * 2;
    else a = lines == 4 ? 4 : lines - 1;
    if (lines >= 5) a = lines;                           /* pentomino 5-line clears */
    if (a < 0) a = 0;
    if (flags & EVF_B2B) a++;
    if (p->combo > 0) a += combo_tab[p->combo > 11 ? 11 : p->combo];
    if (perfect) a += 10;
    return a;
}

/* Scores a lock that cleared 'lines' (may be 0) */
static int eng_score(Player *p, int lines, int flags, int perfect, int chain)
{
    int pts = 0, L = p->level < 1 ? 1 : p->level;
    if (game.r_scoring == 1)
    {
        static const int classic[6] = { 0, 40, 100, 300, 1200, 2000 };
        pts = classic[lines > 5 ? 5 : lines] * (p->level + 1);
    }
    else if (game.r_scoring == 2)
    {
        if (lines) pts = ((p->level + lines + 3) / 4 + 1) * lines * (2 * (p->combo > 0 ? p->combo : 0) + 1) * (perfect ? 4 : 1);
    }
    else
    {
        static const int normal[6] = { 0, 100, 300, 500, 800, 1200 };
        static const int tspin[4] = { 400, 800, 1200, 1600 };
        static const int mini[3] = { 100, 200, 400 };
        int l5 = lines > 5 ? 5 : lines;
        if ((flags & (EVF_TSPIN | EVF_SPIN)) && (flags & EVF_MINI)) pts = mini[lines > 2 ? 2 : lines];
        else if (flags & (EVF_TSPIN | EVF_SPIN)) pts = tspin[lines > 3 ? 3 : lines];
        else pts = normal[l5];
        pts *= L;
        if (flags & EVF_B2B) pts = pts * 3 / 2;
        if (p->combo > 0 && lines) pts += 50 * p->combo * L;
        if (perfect) { static const int pc[6] = { 0, 800, 1200, 1800, 2000, 3000 }; pts += pc[l5] * L; }
    }
    if (chain > 1) pts *= chain;
    if (p->overdrive_timer > 0) pts *= 2;
    return pts;
}

static void eng_mission_check(Player *p, int idx, int lines, int flags, int piece, int rotated, int used_hold);

/* Applies gem effects in rows about to clear; returns score multiplier */
static int eng_trigger_gems(Player *p, int idx)
{
    int mult = 1;
    for (int r = 0; r < p->bh; r++)
    {
        if (!p->clear_rows[r]) continue;
        for (int x = 0; x < p->bw; x++)
        {
            int c = p->cell[r][x];
            if (c < CELL_GEM_BOMB || c > CELL_GEM_GOLD) continue;
            ev_push(EV_GEM, idx, x, r, c, 0, 0, 0);
            if (c == CELL_GEM_BOMB)
            {
                for (int yy = r - 1; yy <= r + 1; yy++)
                    for (int xx = x - 1; xx <= x + 1; xx++)
                        if (yy >= 0 && yy < p->bh && xx >= 0 && xx < p->bw && !p->clear_rows[yy]) p->cell[yy][xx] = 0;
            }
            else if (c == CELL_GEM_LASER)
            {
                for (int yy = 0; yy < p->bh; yy++) if (!p->clear_rows[yy]) p->cell[yy][x] = 0;
            }
            else if (c == CELL_GEM_SLOW) p->slow_timer = 10 * FPS;
            else mult *= 2;
        }
    }
    return mult;
}

/* Sticky cascade gravity: connected groups fall until they rest. Returns 1 if anything moved */
static unsigned char eng_label[MAX_BH][MAX_BW];
static int eng_cascade(Player *p)
{
    int any = 0, moved = 1, guard = 0;
    static int stack_x[MAX_BH * MAX_BW], stack_y[MAX_BH * MAX_BW];
    while (moved && guard++ < 64)
    {
        moved = 0;
        memset(eng_label, 0, sizeof(eng_label));
        int groups = 0;
        for (int y = 0; y < p->bh; y++)
            for (int x = 0; x < p->bw; x++)
            {
                if (!p->cell[y][x] || eng_label[y][x]) continue;
                if (groups >= 250) continue;
                groups++;
                int sp = 0;
                stack_x[sp] = x; stack_y[sp] = y; sp++;
                eng_label[y][x] = (unsigned char)groups;
                while (sp > 0)
                {
                    sp--;
                    int cx = stack_x[sp], cy = stack_y[sp];
                    static const int dx[4] = { 1, -1, 0, 0 }, dy[4] = { 0, 0, 1, -1 };
                    for (int d = 0; d < 4; d++)
                    {
                        int nx = cx + dx[d], ny = cy + dy[d];
                        if (nx < 0 || ny < 0 || nx >= p->bw || ny >= p->bh || !p->cell[ny][nx] || eng_label[ny][nx]) continue;
                        eng_label[ny][nx] = (unsigned char)groups;
                        stack_x[sp] = nx; stack_y[sp] = ny; sp++;
                    }
                }
            }
        /* a group falls one row when nothing of another group (or the floor) is under any of its cells */
        static unsigned char can[256];
        for (int g = 0; g <= groups; g++) can[g] = 1;
        for (int y = 0; y < p->bh; y++)
            for (int x = 0; x < p->bw; x++)
            {
                int g = eng_label[y][x];
                if (g && (y + 1 >= p->bh || (p->cell[y + 1][x] && eng_label[y + 1][x] != g))) can[g] = 0;
            }
        for (int y = p->bh - 2; y >= 0; y--)             /* bottom-up, so a group never lands on itself */
            for (int x = 0; x < p->bw; x++)
            {
                int g = eng_label[y][x];
                if (!g || !can[g]) continue;
                p->cell[y + 1][x] = p->cell[y][x]; p->age[y + 1][x] = p->age[y][x];
                eng_label[y + 1][x] = (unsigned char)g;
                p->cell[y][x] = 0; eng_label[y][x] = 0;
                moved = 1;
                any = 1;
            }
    }
    return any;
}

static int eng_chain[MAX_PLAYERS];
static int eng_lock_flags[MAX_PLAYERS];

static int eng_mark_full(Player *p)
{
    int n = 0;
    for (int r = 0; r < p->bh; r++) { p->clear_rows[r] = eng_row_full(p, r); n += p->clear_rows[r]; }
    p->clear_count = n;
    return n;
}

static void eng_after_clear_or_lock(Player *p, int idx);

/* Scores and announces a clear of the marked rows */
static void eng_announce_clear(Player *p, int idx, int flags)
{
    int lines = p->clear_count, lowest = 0;
    for (int r = 0; r < p->bh; r++) if (p->clear_rows[r]) lowest = r;
    int gem_mult = eng_trigger_gems(p, idx);

    /* perfect clear: nothing left outside the cleared rows */
    int perfect = 1;
    for (int r = 0; r < p->bh && perfect; r++)
        if (!p->clear_rows[r]) for (int x = 0; x < p->bw; x++) if (p->cell[r][x]) { perfect = 0; break; }

    if (eng_chain[idx] <= 1)
    {
        p->combo++;
        int difficult = lines >= 4 || ((flags & (EVF_TSPIN | EVF_SPIN)) && lines > 0);
        if (difficult) { if (p->b2b > 0) flags |= EVF_B2B; p->b2b++; }
        else p->b2b = 0;
    }
    if (perfect) { flags |= EVF_PERFECT; p->perfects++; }
    if (p->combo > p->max_combo) p->max_combo = p->combo;
    if (lines >= 4) p->quads++;
    if (flags & EVF_TSPIN) p->tspins++;

    int pts = eng_score(p, lines, flags, perfect, eng_chain[idx]) * gem_mult;
    p->score += pts;
    ev_push(EV_CLEAR, idx, 0, lowest, lines, flags, p->combo, pts);

    if (game.r_overdrive && p->overdrive_timer == 0)
    {
        p->overdrive_meter += lines * 80 + ((flags & (EVF_TSPIN | EVF_SPIN)) ? 200 : 0) + (perfect ? 500 : 0);
        if (p->overdrive_meter > 1000) p->overdrive_meter = 1000;
    }

    if (game.nplayers == 2)                              /* versus: cancel own garbage, send the rest */
    {
        int a = eng_attack(p, lines, flags, perfect);
        int cancel = a < p->garbage_queue ? a : p->garbage_queue;
        p->garbage_queue -= cancel;
        a -= cancel;
        if (a > 0)
        {
            Player *o = &game.pl[1 - idx];
            o->garbage_queue += a;
            o->garbage_in += a;
            p->attack_sent += a;
            ev_push(EV_ATTACK, idx, 0, 0, a, 0, 0, 0);
        }
    }

    /* levels */
    int old = p->level;
    p->lines += lines;
    if (game.mode == MODE_MASTER) p->level += lines;
    else if (game.mode == MODE_CLASSIC) { if (p->lines / 10 + cfg.start_level - 1 > p->level) p->level = p->lines / 10 + cfg.start_level - 1; }
    else if (game.mode != MODE_ZEN && game.mode != MODE_PRISM) p->level = cfg.start_level + p->lines / 10;
    if (p->level > old) ev_push(EV_LEVELUP, idx, 0, 0, p->level, 0, 0, 0);
}

static void eng_lock(Player *p, int idx)
{
    int f = eng_family(), above = 1, gem = -1;
    if (game.r_powerups && eng_rand(p, game.mode == MODE_CASCADE ? 5 : 12) == 0) gem = eng_rand(p, sh_n[p->piece]);
    for (int i = 0; i < sh_n[p->piece]; i++)
    {
        int x = p->px + sh_x[f][p->piece][p->rot][i], y = p->py + sh_y[f][p->piece][p->rot][i];
        if (y < 0) continue;
        p->cell[y][x] = (unsigned char)(i == gem ? CELL_GEM_BOMB + eng_rand(p, 4) : p->piece + 1);
        p->age[y][x] = 0;
        if (y >= BUFFER_ROWS) above = 0;
    }
    p->pieces++;
    ev_push(EV_LOCK, idx, p->px, p->py, p->piece, 0, 0, 0);

    /* finesse */
    if (p->piece <= PC_L && p->bw == 10 && !p->is_cpu && eng_piece_keys_pl[idx] > eng_finesse_min(p)) p->finesse_faults++;
    eng_piece_keys_pl[idx] = 0;

    int flags = eng_spin_flags(p);
    eng_lock_flags[idx] = flags;
    int piece = p->piece, rotated = p->last_rotated, used_hold = p->hold_used;
    p->piece = PC_NONE;
    p->hold_used = 0;
    p->ai_valid = 0;

    if (game.mode == MODE_MASTER && (p->level % 100) != 99 && p->level < 998) p->level++;

    if (above && game.mode != MODE_ZEN) { eng_topout(p, idx); return; }   /* locked fully above the field */

    int lines = eng_mark_full(p);
    eng_chain[idx] = 1;
    if (lines)
    {
        eng_announce_clear(p, idx, flags);
        p->state = PS_CLEARING;
        p->timer = eng_clear_delay(p);
        if (p->timer < 1) p->timer = 1;
    }
    else
    {
        p->combo = -1;
        if (flags) { p->score += eng_score(p, 0, flags, 0, 1); ev_push(EV_CLEAR, idx, 0, p->py, 0, flags, 0, 0); }
        eng_after_clear_or_lock(p, idx);
    }
    if (game.mode == MODE_PRISM) eng_mission_check(p, idx, lines, flags, piece, rotated, used_hold);
}

/* Collapses marked rows; cascades; then garbage and the next piece */
static void eng_finish_clear(Player *p, int idx)
{
    int w = p->bh - 1;
    for (int r = p->bh - 1; r >= 0; r--)
    {
        if (p->clear_rows[r]) continue;
        if (w != r) eng_copy_row(p, w, r);
        w--;
    }
    while (w >= 0) eng_clear_row(p, w--);
    for (int r = 0; r < p->bh; r++) p->clear_rows[r] = 0;
    p->clear_count = 0;

    if (game.r_cascade && eng_cascade(p) && eng_mark_full(p))
    {
        eng_chain[idx]++;
        eng_announce_clear(p, idx, 0);
        p->state = PS_CLEARING;
        p->timer = eng_clear_delay(p) > 8 ? eng_clear_delay(p) : 8;
        return;
    }
    eng_after_clear_or_lock(p, idx);
}

static void eng_after_clear_or_lock(Player *p, int idx)
{
    if (p->garbage_queue > 0 && p->state != PS_DEAD)
    {
        int n = p->garbage_queue > 8 ? 8 : p->garbage_queue;
        p->garbage_queue -= n;
        eng_add_garbage(p, n, idx);
        if (p->state == PS_DEAD) return;
    }
    p->state = PS_ARE;
    p->timer = eng_are(p);
}

/* ------------------------------------------------------------------------------------------ missions */

#define MISSION_COUNT 11
static const char *mission_names[MISSION_COUNT] =
{
    "CLEAR A DOUBLE", "CLEAR A TRIPLE", "CLEAR 4 LINES AT ONCE", "DO A T-SPIN", "CLEAR WITH AN I PIECE",
    "CLEAR WITH S OR Z", "HOLD, THEN CLEAR", "MAKE A 3 COMBO", "CLEAR 8 LINES", "CLEAR, KEEP STACK BELOW 4",
    "CLEAR WITHOUT ROTATING"
};

static void eng_mission_new(Player *p, int idx)
{
    int m;
    do m = eng_rand(p, MISSION_COUNT); while (m == p->mission);
    if (p->pieces == 0) m = 0;
    p->mission = m;
    p->mission_progress = 0;
    ev_push(EV_MISSION_NEW, idx, 0, 0, m, 0, 0, 0);
}

const char *eng_mission_text(const Player *p, char *buf)
{
    strcpy(buf, mission_names[p->mission % MISSION_COUNT]);
    if (p->mission == 8)
    {
        int n = strlen(buf);
        buf[n++] = ' ';
        fmt_int(buf + n, p->mission_progress, 1);
        strcat(buf, "/8");
    }
    return buf;
}

static void eng_mission_check(Player *p, int idx, int lines, int flags, int piece, int rotated, int used_hold)
{
    int done = 0;
    switch (p->mission)
    {
        case 0: done = lines == 2; break;
        case 1: done = lines == 3; break;
        case 2: done = lines >= 4; break;
        case 3: done = (flags & EVF_TSPIN) != 0; break;
        case 4: done = lines && piece == PC_I; break;
        case 5: done = lines && (piece == PC_S || piece == PC_Z); break;
        case 6: done = lines && used_hold; break;
        case 7: done = lines && p->combo >= 2; break;
        case 8: p->mission_progress += lines; done = p->mission_progress >= 8; break;
        case 9: done = lines && eng_stack_height(p) - lines <= 4; break;
        case 10: done = lines && !rotated; break;
    }
    if (!done) return;
    p->level++;
    p->score += 1000 * p->level;
    p->mission_timer += 20 * FPS;
    if (p->mission_timer > 90 * FPS) p->mission_timer = 90 * FPS;
    ev_push(EV_MISSION_DONE, idx, 0, 0, p->mission, 0, 0, 1000 * p->level);
    ev_push(EV_LEVELUP, idx, 0, 0, p->level, 0, 0, 0);
    eng_mission_new(p, idx);
}

/* ------------------------------------------------------------------------------------------ per-frame player logic */

static void eng_grounded_reset(Player *p, int moved)
{
    if (!moved) return;
    int grounded = !eng_fits(p, p->piece, p->rot, p->px, p->py + 1);
    if (cfg.lock_reset == 2) p->lock_timer = 0;
    else if (cfg.lock_reset == 0 && p->lock_resets < 15) { if (p->lock_timer > 0 || grounded) { p->lock_timer = 0; p->lock_resets++; } }
}

static int eng_shift(Player *p, int idx, int dx)
{
    if (!eng_fits(p, p->piece, p->rot, p->px + dx, p->py)) return 0;
    p->px += dx;
    p->last_rotated = 0;
    eng_grounded_reset(p, 1);
    ev_push(EV_MOVE, idx, p->px, p->py, dx, 0, 0, 0);
    return 1;
}

static void eng_rotate(Player *p, int idx, int dir)
{
    int k = eng_try_rotate(p, dir);
    if (!k)
    {
        if (p->is_cpu) p->ai_rot = p->rot;               /* blocked: settle for the current orientation */
        ev_push(EV_ROTATE_FAIL, idx, p->px, p->py, dir, 0, 0, 0);
        return;
    }
    p->last_rotated = 1;
    p->last_kick = k;
    eng_grounded_reset(p, 1);
    ev_push(EV_ROTATE, idx, p->px, p->py, dir, k, 0, 0);
}

static void eng_hard_drop(Player *p, int idx, int lock)
{
    int y = eng_ghost_y(p), dist = y - p->py;
    if (dist > 0) p->last_rotated = 0;
    p->py = y;
    if (lock)
    {
        p->score += dist * 2;
        ev_push(EV_HARDDROP, idx, p->px, y, dist, p->piece, 0, 0);
        eng_lock(p, idx);
    }
    else if (dist > 0) ev_push(EV_SOFT, idx, p->px, y, dist, 0, 0, 0);
}

static int eng_ai_budget;                                 /* AI searches left this frame */

/* Input for this frame as bit masks of ACT_* */
static void eng_cpu_input(Player *p, int idx, int *held, int *pressed)
{
    *held = 0; *pressed = 0;
    if (p->state != PS_FALLING) return;
    if (!p->ai_valid)
    {
        if (eng_ai_budget <= 0) return;                  /* the other CPU planned this frame */
        eng_ai_budget--;
        ai_plan(p);
    }
    int aligned = p->rot == p->ai_rot && p->px == p->ai_x && !(p->ai_hold && game.r_hold && !p->hold_used);
    if (aligned && !game.r_hard_drop) *held = 1 << ACT_SOFT;    /* no hard drop: keep pushing down */
    if (p->ai_think > 0) { p->ai_think--; return; }
    int lvl = game.demo ? 9 : iclamp(cfg.cpu_level, 1, 10);
    p->ai_think = lvl >= 10 ? 0 : (10 - lvl) / 2 + 1;
    if (p->ai_hold && game.r_hold && !p->hold_used) { *pressed = 1 << ACT_HOLD; return; }
    if (p->rot != p->ai_rot)
    {
        int d = (p->ai_rot - p->rot) & 3;
        int can180 = cfg.rot180 && game.mode != MODE_CLASSIC;
        *pressed = 1 << (d == 1 ? ACT_CW : d == 3 ? ACT_CCW : (can180 ? ACT_180 : ACT_CW));
        return;
    }
    if (p->px < p->ai_x) { if (eng_fits(p, p->piece, p->rot, p->px + 1, p->py)) { *pressed = 1 << ACT_RIGHT; return; } }
    else if (p->px > p->ai_x) { if (eng_fits(p, p->piece, p->rot, p->px - 1, p->py)) { *pressed = 1 << ACT_LEFT; return; } }
    if (game.r_hard_drop) *pressed = 1 << ACT_HARD;
    else *held = 1 << ACT_SOFT;
}

static void eng_player_update(Player *p, int idx)
{
    int held = 0, pressed = 0;
    if (p->state == PS_DEAD || p->state == PS_DONE) return;

    if (p->is_cpu) { eng_cpu_input(p, idx, &held, &pressed); held |= pressed & ((1 << ACT_LEFT) | (1 << ACT_RIGHT)); }
    else
        for (int a = 0; a <= ACT_SPECIAL; a++)
        {
            if (in_act_down(p->ctrl, a)) held |= 1 << a;
            if (in_act_pressed(p->ctrl, a)) { pressed |= 1 << a; if (a <= ACT_HOLD) { p->keypresses++; eng_piece_keys_pl[idx]++; } }
        }

    /* age of the stack (fading / invisible) */
    for (int r = 0; r < p->bh; r++)
        for (int x = 0; x < p->bw; x++)
            if (p->cell[r][x] && p->age[r][x] < 255) p->age[r][x]++;

    if (p->slow_timer > 0) p->slow_timer--;
    if (p->overdrive_timer > 0 && --p->overdrive_timer == 0) ev_push(EV_OVERDRIVE_OFF, idx, 0, 0, 0, 0, 0, 0);
    if (game.r_overdrive && (pressed & (1 << ACT_SPECIAL)) && p->overdrive_meter >= 1000)
    {
        p->overdrive_meter = 0;
        p->overdrive_timer = 8 * FPS;
        ev_push(EV_OVERDRIVE_ON, idx, 0, 0, 0, 0, 0, 0);
    }
    if (p->is_cpu && game.r_overdrive && p->overdrive_meter >= 1000 && eng_stack_height(p) > p->vis / 2)
    {
        p->overdrive_meter = 0;
        p->overdrive_timer = 8 * FPS;
        ev_push(EV_OVERDRIVE_ON, idx, 0, 0, 0, 0, 0, 0);
    }

    /* auto shift: the last pressed direction wins; it charges during ARE and line clears too */
    int L = (held >> ACT_LEFT) & 1, R = (held >> ACT_RIGHT) & 1, tap = 0;
    if (pressed & (1 << ACT_LEFT)) { p->das_dir = -1; p->das_timer = 0; p->arr_timer = 0; tap = 1; }
    else if (pressed & (1 << ACT_RIGHT)) { p->das_dir = 1; p->das_timer = 0; p->arr_timer = 0; tap = 1; }
    else if ((p->das_dir < 0 && !L) || (p->das_dir > 0 && !R) || (!p->das_dir && (L || R)))
    {
        p->das_dir = L ? -1 : R ? 1 : 0;
        p->das_timer = 0;
    }
    else if (p->das_dir) p->das_timer++;
    int dir = p->das_dir, new_press = tap;

    if (p->state == PS_ARE)
    {
        if (--p->timer <= 0) eng_spawn(p, idx, eng_next_piece(p, idx));
        if (p->state == PS_FALLING && cfg.irs && !p->is_cpu && game.r_hold && in_act_down(p->ctrl, ACT_HOLD)) eng_hold(p, idx);
        return;
    }
    if (p->state == PS_CLEARING)
    {
        if (--p->timer <= 0) eng_finish_clear(p, idx);
        return;
    }

    /* PS_FALLING */
    if (pressed & (1 << ACT_HOLD)) { eng_hold(p, idx); if (p->state != PS_FALLING) return; }
    if (pressed & (1 << ACT_CW)) eng_rotate(p, idx, 1);
    if (pressed & (1 << ACT_CCW)) eng_rotate(p, idx, 3);
    if ((pressed & (1 << ACT_180)) && cfg.rot180 && game.mode != MODE_CLASSIC) eng_rotate(p, idx, 2);

    if (dir)
    {
        if (new_press) eng_shift(p, idx, dir);
        else if (p->is_cpu) { }
        else if (p->das_timer >= eng_das())
        {
            int arr = eng_arr();
            if (arr == 0) { while (eng_shift(p, idx, dir)) ; }
            else if (++p->arr_timer >= arr) { p->arr_timer = 0; eng_shift(p, idx, dir); }
        }
    }

    if (pressed & (1 << ACT_HARD))
    {
        if (game.r_hard_drop) { eng_hard_drop(p, idx, cfg.up_action == 0 || p->is_cpu); if (p->state != PS_FALLING) return; }
        else if (game.mode != MODE_CLASSIC) eng_hard_drop(p, idx, 0);
    }

    /* gravity */
    int g = eng_gravity(p);
    int soft = (held & (1 << ACT_SOFT)) != 0;
    if (soft)
    {
        static const int factor[6] = { 2, 5, 10, 20, 40, 0 };
        int fct = game.mode == MODE_CLASSIC ? 0 : factor[iclamp(cfg.soft_speed, 0, 5)];
        if (game.mode == MODE_CLASSIC) g = g > 32768 ? g : 32768;          /* 8-bit: half a row per frame */
        else if (fct == 0) g = G20;
        else { int sg = g * fct, minimum = fct * 1092; g = sg > minimum ? sg : minimum; }
        if (g > G20) g = G20;
    }
    p->grav_acc += g;
    int fell = 0;
    while (p->grav_acc >= 65536)
    {
        p->grav_acc -= 65536;
        if (!eng_fits(p, p->piece, p->rot, p->px, p->py + 1)) { p->grav_acc = 0; break; }
        p->py++;
        fell++;
        if (soft) p->score++;
        p->last_rotated = 0;
    }
    if (fell && p->py > p->lowest_y)
    {
        p->lowest_y = p->py;
        if (cfg.lock_reset != 3) p->lock_timer = 0;
        if (cfg.lock_reset == 0) p->lock_resets = 0;
    }

    /* lock */
    if (!eng_fits(p, p->piece, p->rot, p->px, p->py + 1))
    {
        int delay = eng_lock_delay(p);
        if (game.mode == MODE_CLASSIC && soft) delay = 1;   /* 8-bit: locks on the next (soft) gravity step */
        if (++p->lock_timer > delay || (cfg.lock_reset == 0 && p->lock_resets >= 15 && game.mode != MODE_CLASSIC))
            eng_lock(p, idx);
    }
}

/* ------------------------------------------------------------------------------------------ mode logic */

static void eng_finish(int winner)
{
    if (game.state == GS_OVER) return;
    game.state = GS_OVER;
    game.timer = 0;
    game.winner = winner;
    Player *p = &game.pl[0];
    if (winner >= 0) { game.pl[winner].won = 1; ev_push(EV_WIN, winner, 0, 0, 0, 0, 0, 0); }
    game.new_best = 0;
    if (!game.demo && game.nplayers == 1)
    {
        int ok = !eng_result_is_time() || p->won;          /* times only count when finished */
        if (ok) game.new_best = hs_submit(game.mode, eng_result_value(p), p->lines);
    }
}

static void eng_update_danger(Player *p, int idx)
{
    int h = eng_stack_height(p);
    int d = iclamp((h * 100 / p->vis - 50) * 2, 0, 100);
    if (d >= 75 && p->danger < 75) ev_push(EV_DANGER, idx, 0, 0, d, 0, 0, 0);
    p->danger = d;
}

void eng_update(void)
{
    if (game.state == GS_COUNTDOWN)
    {
        game.timer--;
        if (game.timer > 0 && game.timer % 40 == 0) ev_push(EV_COUNTDOWN, 0, 0, 0, game.timer / 40 - 1 > 0 ? game.timer / 40 - 1 : 0, 0, 0, 0);
        if (game.timer <= 40) game.state = GS_PLAYING;   /* GO stays on screen while play starts */
        return;
    }
    if (game.state == GS_OVER) { game.timer++; return; }
    if (game.state != GS_PLAYING) return;

    game.frames++;
    eng_ai_budget = 1;
    for (int i = 0; i < game.nplayers; i++)
    {
        Player *p = &game.pl[i];
        if (p->state == PS_DEAD || p->state == PS_DONE) continue;
        p->frames++;
        if (game.mode == MODE_MASTER) p->section_frames++;
        eng_player_update(p, i);
        eng_update_danger(p, i);

        /* mode rules */
        switch (game.mode)
        {
            case MODE_MARATHON: if (p->lines >= 150) { p->state = PS_DONE; p->won = 1; } break;
            case MODE_SPRINT: if (p->lines >= 40) { p->state = PS_DONE; p->won = 1; } break;
            case MODE_ULTRA: if (p->frames >= 120 * FPS) { p->state = PS_DONE; p->won = 1; } break;
            case MODE_MASTER:
                if (p->level >= 999) { p->level = 999; p->state = PS_DONE; p->won = 1; }
                p->grade = 0;
                {
                    static const int need[18] = { 0, 400, 800, 1400, 2000, 3500, 5500, 8000, 12000, 16000, 22000, 30000, 40000, 52000, 66000, 82000, 100000, 120000 };
                    while (p->grade < 17 && p->score >= need[p->grade + 1]) p->grade++;
                    if (p->won && p->grade == 17) p->grade = 18;
                }
                break;
            case MODE_DIG: if (p->state != PS_DEAD && eng_garbage_rows_left(p) == 0) { p->state = PS_DONE; p->won = 1; } break;
            case MODE_SURVIVAL:
                if (--p->mission_timer <= 0)
                {
                    int interval = 600 - p->lines * 12;
                    p->mission_timer = interval < 90 ? 90 : interval;
                    if (p->state == PS_CLEARING) p->garbage_queue++;     /* rises after the clear animation */
                    else eng_add_garbage(p, 1, i);
                }
                break;
            case MODE_PRISM: if (--p->mission_timer <= 0) { p->mission_timer = 0; eng_topout(p, i); } break;
        }
    }

    /* end of game */
    if (game.nplayers == 2)
    {
        int d0 = game.pl[0].state == PS_DEAD, d1 = game.pl[1].state == PS_DEAD;
        if (d0 || d1) eng_finish(d0 && d1 ? -1 : d0 ? 1 : 0);
    }
    else
    {
        Player *p = &game.pl[0];
        if (p->state == PS_DEAD || p->state == PS_DONE) eng_finish(p->won ? 0 : -1);
        if (game.state == GS_OVER && !p->won) game.winner = -1;
    }
}

/* ------------------------------------------------------------------------------------------ HUD text, results */

void eng_mode_goal_text(char *out)
{
    Player *p = &game.pl[0];
    char t[24];
    out[0] = 0;
    switch (game.mode)
    {
        case MODE_MARATHON: strcpy(out, "LINES "); fmt_int(t, p->lines, 1); strcat(out, t); strcat(out, "/150"); break;
        case MODE_SPRINT:
            strcpy(out, "LINES "); fmt_int(t, 40 - p->lines > 0 ? 40 - p->lines : 0, 1); strcat(out, t); strcat(out, " LEFT"); break;
        case MODE_ULTRA: strcpy(out, "TIME "); fmt_time(t, 120 * FPS - p->frames > 0 ? 120 * FPS - p->frames : 0); strcat(out, t); break;
        case MODE_MASTER:
            strcpy(out, "LEVEL "); fmt_int(t, p->level, 3); strcat(out, t); strcat(out, "/");
            fmt_int(t, p->level >= 900 ? 999 : (p->level / 100 + 1) * 100, 3); strcat(out, t); break;
        case MODE_DIG: strcpy(out, "GARBAGE "); fmt_int(t, eng_garbage_rows_left(p), 1); strcat(out, t); strcat(out, " LEFT"); break;
        case MODE_PRISM: strcpy(out, "TIME "); fmt_time(t, p->mission_timer); strcat(out, t); break;
        case MODE_SURVIVAL: strcpy(out, "SURVIVED "); fmt_int(t, p->lines, 1); strcat(out, t); break;
        case MODE_VS_CPU: case MODE_VS_2P: strcpy(out, "SENT "); fmt_int(t, p->attack_sent, 1); strcat(out, t); break;
        default: strcpy(out, "LINES "); fmt_int(t, p->lines, 1); strcat(out, t); break;
    }
}

int eng_result_is_time(void) { return game.mode == MODE_SPRINT || game.mode == MODE_DIG; }

int eng_result_value(const Player *p)
{
    if (eng_result_is_time()) return p->frames;
    if (game.mode == MODE_ZEN || game.mode == MODE_SURVIVAL) return p->lines;
    return p->score;
}

const char *eng_grade_name(int grade)
{
    static const char *names[19] = { "9", "8", "7", "6", "5", "4", "3", "2", "1", "S1", "S2", "S3", "S4", "S5", "S6", "S7", "S8", "S9", "GM" };
    return names[iclamp(grade, 0, 18)];
}

/* ------------------------------------------------------------------------------------------ high scores */

#define HS_MAGIC 0x50465331

void hs_load(void)
{
    if (!plat_load("scores.dat", &scores, sizeof(Scores)) || scores.magic != HS_MAGIC)
    {
        memset(&scores, 0, sizeof(Scores));
        scores.magic = HS_MAGIC;
    }
}

int hs_submit(int mode, int value, int lines)
{
    int lower = mode == MODE_SPRINT || mode == MODE_DIG;
    if (mode < 0 || mode >= MODE_COUNT || value <= 0) return 0;
    int rank = HS_PER_MODE;
    for (int i = 0; i < HS_PER_MODE; i++)
    {
        int v = scores.value[mode][i];
        if (v == 0 || (lower ? value < v : value > v)) { rank = i; break; }
    }
    if (rank >= HS_PER_MODE) return 0;
    for (int i = HS_PER_MODE - 1; i > rank; i--)
    {
        scores.value[mode][i] = scores.value[mode][i - 1];
        scores.lines[mode][i] = scores.lines[mode][i - 1];
    }
    scores.value[mode][rank] = value;
    scores.lines[mode][rank] = lines;
    scores.magic = HS_MAGIC;
    plat_save("scores.dat", &scores, sizeof(Scores));
    return rank + 1;
}
