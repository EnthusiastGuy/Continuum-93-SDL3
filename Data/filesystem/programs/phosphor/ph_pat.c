/*
 * PHOSPHOR pattern editor: the 8-channel grid (one native text call per colour per row), cursor and record
 * mode, block selection with copy/cut/paste/mix/transpose/interpolate, undo/redo by pattern snapshots,
 * the deck (order, instruments, edit state, master scope) and per-channel meters and scopes.
 * Meters and scopes are drawn from what the player triggered (envelope, wave, pitch): the machine does not
 * hand the rendered audio back to programs.
 */

#define PT_GX   12                      /* x of the text grid (4 px per column) */
#define PT_CH0  3                       /* grid column of channel 0 */
#define PT_CHW  14                      /* grid columns per channel */
#define PT_COLS (PT_CH0 + PH_CHANNELS * PT_CHW)
#define PT_Y    81
#define PT_RH   7
#define PT_ROWS 25
#define PT_MID  12
#define PT_HY   63                      /* channel header */
#define CHX(c)  (PT_GX + (PT_CH0 + (c) * PT_CHW) * 4)

static const unsigned char pt_col_off[8] = { 0, 4, 5, 7, 8, 10, 11, 12 };
static const unsigned char pt_col_w[8] = { 3, 1, 1, 1, 1, 1, 1, 1 };
static const char pt_fx_letters[] = "ABCDEFGHJKLMNQRTWXYZ";

static int sel_on, sel_c0, sel_r0, sel_c1, sel_r1, sel_level;
static int follow_on;
static int vis_peak[PH_CHANNELS];

static void pat_sel_box(int *c0, int *r0, int *c1, int *r1)
{
    *c0 = sel_c0 < sel_c1 ? sel_c0 : sel_c1;
    *c1 = sel_c0 < sel_c1 ? sel_c1 : sel_c0;
    *r0 = sel_r0 < sel_r1 ? sel_r0 : sel_r1;
    *r1 = sel_r0 < sel_r1 ? sel_r1 : sel_r0;
}

static int pat_len(void) { return song.plen[cur_pat]; }

void pat_clamp(void)
{
    cur_order = iclamp(cur_order, 0, song.order_count - 1);
    cur_pat = iclamp(cur_pat, 0, PH_MAX_PATTERNS - 1);
    cur_row = iclamp(cur_row, 0, pat_len() - 1);
    cur_ch = iclamp(cur_ch, 0, PH_CHANNELS - 1);
    cur_col = iclamp(cur_col, 0, 7);
}

void pat_goto_order(int order)
{
    cur_order = iclamp(order, 0, song.order_count - 1);
    cur_pat = song.orders[cur_order];
    pat_clamp();
}

/* ------------------------------------------------------------------------------------------ undo */

#define UNDO_N 48
#define PAT_BYTES (PH_MAX_ROWS * PH_CHANNELS * PH_CELL)
static unsigned char *undo_buf, *undo_tmp;
static int undo_pat[UNDO_N];
static int undo_base, undo_count, undo_top;     /* ring: entries [0, undo_top) can be undone, [undo_top, undo_count) redone */

void undo_push(int pat)
{
    int slot;
    if (undo_top == UNDO_N) { undo_base = (undo_base + 1) % UNDO_N; undo_top--; }
    slot = (undo_base + undo_top) % UNDO_N;
    undo_pat[slot] = pat;
    c93_copy(undo_buf + slot * PAT_BYTES, ph_cell(&song, pat, 0, 0), PAT_BYTES);
    undo_top++;
    undo_count = undo_top;
    modified = 1;
}

static void undo_swap(int slot)
{
    unsigned char *p = ph_cell(&song, undo_pat[slot], 0, 0), *u = undo_buf + slot * PAT_BYTES;
    c93_copy(undo_tmp, p, PAT_BYTES);
    c93_copy(p, u, PAT_BYTES);
    c93_copy(u, undo_tmp, PAT_BYTES);
    cur_pat = undo_pat[slot];
    pat_clamp();
    modified = 1;
}

static void pat_undo(void)
{
    if (!undo_top) { ui_msg("NOTHING TO UNDO"); return; }
    undo_top--;
    undo_swap((undo_base + undo_top) % UNDO_N);
    ui_msg("UNDO");
}

static void pat_redo(void)
{
    if (undo_top >= undo_count) { ui_msg("NOTHING TO REDO"); return; }
    undo_swap((undo_base + undo_top) % UNDO_N);
    undo_top++;
    ui_msg("REDO");
}

/* ------------------------------------------------------------------------------------------ clipboard */

static unsigned char *clip;
static int clip_w, clip_h;

void pat_init(void)
{
    undo_buf = (unsigned char *)malloc(UNDO_N * PAT_BYTES);
    undo_tmp = (unsigned char *)malloc(PAT_BYTES);
    clip = (unsigned char *)malloc(PAT_BYTES);
    follow_on = opt.follow;
}

static void cell_clear(unsigned char *c) { c[0] = 0; c[1] = 0; c[2] = PH_NO_VOL; c[3] = 0; c[4] = 0; }

static void pat_copy(int cut)
{
    int c0, r0, c1, r1, c, r;
    if (!sel_on) { sel_c0 = sel_c1 = cur_ch; sel_r0 = sel_r1 = cur_row; }
    pat_sel_box(&c0, &r0, &c1, &r1);
    clip_w = c1 - c0 + 1;
    clip_h = r1 - r0 + 1;
    if (cut) undo_push(cur_pat);
    for (r = r0; r <= r1; r++)
        for (c = c0; c <= c1; c++)
        {
            memcpy(clip + ((r - r0) * PH_CHANNELS + (c - c0)) * PH_CELL, ph_cell(&song, cur_pat, r, c), PH_CELL);
            if (cut) cell_clear(ph_cell(&song, cur_pat, r, c));
        }
    ui_msg(cut ? "CUT" : "COPIED");
}

static void pat_paste(int mix)
{
    int c, r;
    unsigned char *s, *d;
    if (!clip_w) { ui_msg("CLIPBOARD IS EMPTY"); return; }
    undo_push(cur_pat);
    for (r = 0; r < clip_h && cur_row + r < pat_len(); r++)
        for (c = 0; c < clip_w && cur_ch + c < PH_CHANNELS; c++)
        {
            s = clip + (r * PH_CHANNELS + c) * PH_CELL;
            d = ph_cell(&song, cur_pat, cur_row + r, cur_ch + c);
            if (!mix) { memcpy(d, s, PH_CELL); continue; }
            if (!d[0]) d[0] = s[0];
            if (!d[1]) d[1] = s[1];
            if (d[2] == PH_NO_VOL) d[2] = s[2];
            if (!d[3]) { d[3] = s[3]; d[4] = s[4]; }
        }
    ui_msg(mix ? "MIX PASTED" : "PASTED");
}

/* applies op to every cell of the selection (or the cursor cell): 0 clear, 1 transpose by n, 2 set instrument */
static void pat_block_op(int op, int n)
{
    int c0, r0, c1, r1, c, r, v;
    unsigned char *d;
    if (sel_on) pat_sel_box(&c0, &r0, &c1, &r1);
    else { c0 = c1 = cur_ch; r0 = r1 = cur_row; }
    undo_push(cur_pat);
    for (r = r0; r <= r1; r++)
        for (c = c0; c <= c1; c++)
        {
            d = ph_cell(&song, cur_pat, r, c);
            if (op == 0) cell_clear(d);
            else if (op == 1 && d[0] >= 1 && d[0] <= PH_NOTES)
            {
                v = d[0] + n;
                d[0] = (unsigned char)iclamp(v, 1, PH_NOTES);
            }
            else if (op == 2 && d[0] >= 1 && d[0] <= PH_NOTES) d[1] = (unsigned char)cur_inst;
        }
}

static void pat_interpolate(void)
{
    int c0, r0, c1, r1, c, r, a, b, n = 0;
    unsigned char *top, *bot, *d;
    if (!sel_on) { ui_msg("SELECT A BLOCK FIRST (SHIFT+ARROWS)"); return; }
    pat_sel_box(&c0, &r0, &c1, &r1);
    if (r1 - r0 < 2) return;
    undo_push(cur_pat);
    for (c = c0; c <= c1; c++)
    {
        top = ph_cell(&song, cur_pat, r0, c);
        bot = ph_cell(&song, cur_pat, r1, c);
        if (top[2] != PH_NO_VOL && bot[2] != PH_NO_VOL)
        {
            a = top[2]; b = bot[2]; n++;
            for (r = r0 + 1; r < r1; r++) ph_cell(&song, cur_pat, r, c)[2] = (unsigned char)(a + (b - a) * (r - r0) / (r1 - r0));
        }
        if (top[3] && top[3] == bot[3])
        {
            a = top[4]; b = bot[4]; n++;
            for (r = r0 + 1; r < r1; r++)
            {
                d = ph_cell(&song, cur_pat, r, c);
                d[3] = top[3];
                d[4] = (unsigned char)(a + (b - a) * (r - r0) / (r1 - r0));
            }
        }
    }
    ui_msg(n ? "INTERPOLATED" : "NEED VOLUMES OR THE SAME EFFECT ON THE FIRST AND LAST ROW");
}

/* insert (dir 1) or delete (dir -1) a row at the cursor, in one channel or all */
static void pat_shift_rows(int dir, int all)
{
    int c, r, len = pat_len(), c0 = all ? 0 : cur_ch, c1 = all ? PH_CHANNELS - 1 : cur_ch;
    undo_push(cur_pat);
    for (c = c0; c <= c1; c++)
    {
        if (dir > 0)
        {
            for (r = len - 1; r > cur_row; r--) memcpy(ph_cell(&song, cur_pat, r, c), ph_cell(&song, cur_pat, r - 1, c), PH_CELL);
            cell_clear(ph_cell(&song, cur_pat, cur_row, c));
        }
        else
        {
            for (r = cur_row; r < len - 1; r++) memcpy(ph_cell(&song, cur_pat, r, c), ph_cell(&song, cur_pat, r + 1, c), PH_CELL);
            cell_clear(ph_cell(&song, cur_pat, len - 1, c));
        }
    }
}

/* plays the row under the cursor on every channel (the jam length) */
static void pat_audition(void)
{
    int c, inst, vol;
    unsigned char *d;
    for (c = 0; c < PH_CHANNELS; c++)
    {
        d = ph_cell(&song, cur_pat, cur_row, c);
        if (d[0] < 1 || d[0] > PH_NOTES || ph.ch[c].mute) continue;
        inst = d[1] ? d[1] : cur_inst;
        vol = d[2] != PH_NO_VOL ? d[2] : song.inst[inst].f[PH_IF_VOLUME];
        ph_note(&song, inst, d[0] - 1, vol, opt.preview_ms, c);
    }
}

static void pat_advance(void)
{
    if (ph.state && follow_on) return;          /* recording live: the song moves the cursor */
    cur_row += opt.step;
    if (cur_row >= pat_len()) cur_row %= pat_len();
}

/* ------------------------------------------------------------------------------------------ input */

static void pat_move(int dr, int dc_col)
{
    int shift = in_shift();
    if (shift && !sel_on) { sel_on = 1; sel_c0 = sel_c1 = cur_ch; sel_r0 = sel_r1 = cur_row; }
    if (dr)
    {
        cur_row += dr;
        if (!shift)
        {
            if (cur_row < 0) cur_row = dr == -1 ? pat_len() - 1 : 0;
            if (cur_row >= pat_len()) cur_row = dr == 1 ? 0 : pat_len() - 1;
        }
    }
    if (dc_col)
    {
        if (shift) cur_ch += dc_col;
        else
        {
            cur_col += dc_col;
            if (cur_col > 7) { cur_col = 0; cur_ch = (cur_ch + 1) % PH_CHANNELS; }
            if (cur_col < 0) { cur_col = 7; cur_ch = (cur_ch + PH_CHANNELS - 1) % PH_CHANNELS; }
        }
    }
    pat_clamp();
    if (shift) { sel_c1 = cur_ch; sel_r1 = cur_row; }
    else if (sel_on && (dr || dc_col)) sel_level = 0;
}

static void pat_mute_toggle(int c)
{
    ph_mute(c, !ph.ch[c].mute);
}

static void pat_solo(int c)
{
    int i, solo = !ph.ch[c].mute;
    for (i = 0; i < PH_CHANNELS; i++) if (i != c && !ph.ch[i].mute) solo = 0;
    for (i = 0; i < PH_CHANNELS; i++) ph_mute(i, solo ? 0 : i != c);
}

static void pat_keys_ctrl(void)
{
    int k;
    if (in_hit(KEY_UP)) { opt.octave = iclamp(opt.octave + 1, 0, 7); }
    if (in_hit(KEY_DOWN)) { opt.octave = iclamp(opt.octave - 1, 0, 7); }
    if (in_hit(KEY_LEFT)) cur_inst = cur_inst > 1 ? cur_inst - 1 : PH_MAX_INST;
    if (in_hit(KEY_RIGHT)) cur_inst = cur_inst < PH_MAX_INST ? cur_inst + 1 : 1;
    if (in_hit(KEY_PGUP)) pat_goto_order(cur_order - 1);
    if (in_hit(KEY_PGDN)) pat_goto_order(cur_order + 1);
    for (k = 0; k <= 9; k++) if (in_hit('0' + k)) { opt.step = k; ui_msg(k ? "EDIT STEP SET" : "EDIT STEP 0: THE CURSOR STAYS"); }
    if (in_hit('F')) { follow_on = !follow_on; opt.follow = follow_on; ui_msg(follow_on ? "FOLLOW ON" : "FOLLOW OFF"); }
    if (in_hit('Z')) pat_undo();
    if (in_hit('Y')) pat_redo();
    if (in_hit('C')) pat_copy(0);
    if (in_hit('X')) pat_copy(1);
    if (in_hit('V')) pat_paste(0);
    if (in_hit('M')) pat_paste(1);
    if (in_hit('I')) pat_interpolate();
    if (in_hit('B')) { pat_block_op(2, 0); ui_msg("INSTRUMENT SET"); }
    if (in_hit('L'))
    {
        sel_on = 1;
        sel_level = sel_level == 1 ? 2 : 1;
        sel_c0 = sel_level == 2 ? 0 : cur_ch;
        sel_c1 = sel_level == 2 ? PH_CHANNELS - 1 : cur_ch;
        sel_r0 = 0;
        sel_r1 = pat_len() - 1;
    }
}

static void pat_keys_alt(void)
{
    int k, n = in_shift() ? 12 : 1;
    if (in_hit('Q')) pat_block_op(1, n);
    if (in_hit('A')) pat_block_op(1, -n);
    for (k = 1; k <= PH_CHANNELS; k++) if (in_hit('0' + k)) pat_mute_toggle(k - 1);
    if (in_hit('0')) for (k = 0; k < PH_CHANNELS; k++) ph_mute(k, 0);
    if (in_hit('S')) pat_solo(cur_ch);
    if (in_hit(KEY_PGUP)) { cur_pat = iclamp(cur_pat - 1, 0, PH_MAX_PATTERNS - 1); pat_clamp(); }
    if (in_hit(KEY_PGDN)) { cur_pat = iclamp(cur_pat + 1, 0, PH_MAX_PATTERNS - 1); pat_clamp(); }
}

static void pat_enter_note(int semi)
{
    int note = opt.octave * 12 + semi;
    unsigned char *d;
    if (note >= PH_NOTES) return;
    if (!edit_mode || cur_col != 0) { ui_preview(note); return; }
    undo_push(cur_pat);
    d = ph_cell(&song, cur_pat, cur_row, cur_ch);
    d[0] = (unsigned char)(note + 1);
    if (cur_inst) d[1] = (unsigned char)cur_inst;
    ui_preview(note);
    pat_advance();
}

static void pat_keys_edit(void)
{
    unsigned char *d = ph_cell(&song, cur_pat, cur_row, cur_ch);
    int h, v, k, sh;
    if (cur_col == 0)
    {
        if (in_hit('1') || in_hit(192))
        {
            undo_push(cur_pat);
            d[0] = in_hit('1') ? PH_NOTE_CUT : PH_NOTE_OFF;
            d[1] = 0;
            pat_advance();
        }
        return;
    }
    if (cur_col == 5)
    {
        for (k = 0; pt_fx_letters[k]; k++)
            if (in_hit(pt_fx_letters[k]))
            {
                undo_push(cur_pat);
                d[3] = (unsigned char)pt_fx_letters[k];
                pat_advance();
                return;
            }
        return;
    }
    h = in_hex_digit();
    if (h < 0) return;
    undo_push(cur_pat);
    sh = (cur_col == 1 || cur_col == 3 || cur_col == 6) ? 4 : 0;
    if (cur_col <= 2)
    {
        v = d[1];
        v = sh ? (h << 4) | (v & 15) : (v & 0xF0) | h;
        d[1] = (unsigned char)iclamp(v, 0, PH_MAX_INST);
        if (d[1]) cur_inst = d[1];
    }
    else if (cur_col <= 4)
    {
        v = d[2] == PH_NO_VOL ? 0 : d[2];
        v = sh ? (h << 4) | (v & 15) : (v & 0xF0) | h;
        d[2] = (unsigned char)iclamp(v, 0, 64);
    }
    else
    {
        v = d[4];
        d[4] = (unsigned char)(sh ? (h << 4) | (v & 15) : (v & 0xF0) | h);
    }
    /* first digit of a pair moves to the second; the second goes back and steps down */
    if (sh) cur_col++;
    else { cur_col--; pat_advance(); }
}

static void pat_delete(void)
{
    unsigned char *d = ph_cell(&song, cur_pat, cur_row, cur_ch);
    if (sel_on) { pat_block_op(0, 0); sel_on = 0; return; }
    undo_push(cur_pat);
    if (in_shift()) cell_clear(d);
    else if (cur_col == 0) { d[0] = 0; d[1] = 0; d[2] = PH_NO_VOL; }
    else if (cur_col <= 2) d[1] = 0;
    else if (cur_col <= 4) d[2] = PH_NO_VOL;
    else { d[3] = 0; d[4] = 0; }
    pat_advance();
}

static void pat_mouse(void)
{
    int c, col, r, gx;
    for (c = 0; c < PH_CHANNELS; c++)
    {
        if (ui_click(CHX(c) - 2, PT_HY, 54, 16)) pat_mute_toggle(c);
        if (ui_rclick(CHX(c) - 2, PT_HY, 54, 16)) pat_solo(c);
    }
    if (!mouse_hit || mouse_y < PT_Y || mouse_y >= PT_Y + PT_ROWS * PT_RH) return;
    r = cur_row + (mouse_y - PT_Y) / PT_RH - PT_MID;
    gx = (mouse_x - PT_GX) / 4 - PT_CH0;
    if (gx < 0 || r < 0 || r >= pat_len()) return;
    c = gx / PT_CHW;
    col = gx % PT_CHW;
    if (c >= PH_CHANNELS || col > 12) return;
    cur_ch = c;
    cur_row = r;
    for (cur_col = 7; cur_col > 0 && pt_col_off[cur_col] > col; cur_col--)
        ;
    sel_on = 0;
}

void pat_tick(void)
{
    int semi;
    if (ph.state && follow_on)
    {
        if (ph.state == PH_SONG) cur_order = ph.order;
        cur_pat = ph.pattern;
        cur_row = ph.row;
        pat_clamp();
    }
    pat_mouse();
    if (in_ctrl()) { pat_keys_ctrl(); return; }
    if (in_alt()) { pat_keys_alt(); return; }

    if (in_hit(KEY_UP)) pat_move(-1, 0);
    if (in_hit(KEY_DOWN)) pat_move(1, 0);
    if (in_hit(KEY_LEFT)) pat_move(0, -1);
    if (in_hit(KEY_RIGHT)) pat_move(0, 1);
    if (in_hit(KEY_PGUP)) pat_move(-16, 0);
    if (in_hit(KEY_PGDN)) pat_move(16, 0);
    if (in_hit(KEY_HOME)) pat_move(-cur_row, 0);
    if (in_hit(KEY_END)) pat_move(pat_len() - 1 - cur_row, 0);
    if (in_hit(KEY_TAB))
    {
        cur_ch = (cur_ch + (in_shift() ? PH_CHANNELS - 1 : 1)) % PH_CHANNELS;
        cur_col = 0;
    }
    if (in_hit(KEY_ESC)) { sel_on = 0; sel_level = 0; }
    if (in_hit(KEY_ENTER)) pat_audition();
    if (in_hit(KEY_SPACE) && !ph.state) { edit_mode = !edit_mode; ui_msg(edit_mode ? "RECORD ON" : "RECORD OFF"); }
    if (in_hit(KEY_INS)) pat_shift_rows(1, in_shift());
    if (in_hit(KEY_BKSP)) pat_shift_rows(-1, in_shift());
    if (in_hit(KEY_DEL)) pat_delete();

    semi = (cur_col == 0 || !edit_mode) ? in_piano() : -1;
    if (semi >= 0) pat_enter_note(semi);
    else if (edit_mode) pat_keys_edit();
}

/* ------------------------------------------------------------------------------------------ meters and scopes */

static const signed char vis_sin[64] =
{
    0, 12, 25, 37, 49, 60, 71, 81, 90, 98, 106, 112, 117, 122, 125, 126,
    127, 126, 125, 122, 117, 112, 106, 98, 90, 81, 71, 60, 49, 37, 25, 12,
    0, -12, -25, -37, -49, -60, -71, -81, -90, -98, -106, -112, -117, -122, -125, -126,
    -127, -126, -125, -122, -117, -112, -106, -98, -90, -81, -71, -60, -49, -37, -25, -12
};

/* one sample (-127..127) of a wave type at phase 0..255 */
static int vis_wave(int w, int p)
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
        case 2: t = vis_sin[p >> 2]; return t > 0 ? t : 0;
        case 1: t = vis_sin[p >> 2]; return t > 90 ? 90 : t < -90 ? -90 : t;
        case 17: case 50: case 51: case 52: return rand() % 220 - 110;
    }
    return vis_sin[p >> 2];
}

void vis_update(void)
{
    int c, l;
    for (c = 0; c < PH_CHANNELS; c++)
    {
        l = ph_level(&ph.ch[c], now_ms);
        l = iclamp(l * 3, 0, 256);
        vis_peak[c] = l > vis_peak[c] - 6 ? l : vis_peak[c] - 6;
        if (vis_peak[c] < 0) vis_peak[c] = 0;
    }
}

/* vertical span into video memory (clipped to the box) */
static void vis_span(int x, int y0, int y1, int c)
{
    unsigned char *p;
    int t;
    if (y0 > y1) { t = y0; y0 = y1; y1 = t; }
    p = gx_vram + y0 * SCR_W + x;
    for (; y0 <= y1; y0++, p += SCR_W) *p = (unsigned char)c;
}

/* a channel's waveform, drawn from its last trigger: shape, pitch (a few cycles), envelope level */
void vis_scope(int x, int y, int w, int h, int ch, int bright)
{
    PhChan *k = &ph.ch[ch];
    int lvl = ph_level(k, now_ms), mid = y + h / 2, i, s, prev = mid, step, ph0, cyc, yy, amp = h / 2;
    if (lvl <= 0) { gx_rect(x, mid, w, 1, K_FAINT); return; }
    cyc = k->v_hz / 90;
    cyc = cyc < 1 ? 1 : cyc > 7 ? 7 : cyc;
    step = cyc * 256 / w;
    ph0 = (int)(now_ms * 4) & 255;
    for (i = 0; i < w; i++)
    {
        s = vis_wave(k->v_wave, ph0 + i * step);
        yy = mid - s * lvl / 256 * amp / 128;
        vis_span(x + i, i ? prev : yy, yy, K_GLOW + (bright ? 15 : 10));
        prev = yy;
    }
}

/* master scope with a pitch spectrum behind it: every sounding channel summed */
void vis_deck_scope(int x, int y, int w, int h)
{
    int lvl[PH_CHANNELS], step[PH_CHANNELS], c, i, s, yy, prev = 0, mid = y + h / 2, n = 0, band, bh, ph0;
    int bars[24];
    memset(bars, 0, sizeof(bars));
    for (c = 0; c < PH_CHANNELS; c++)
    {
        lvl[c] = ph_level(&ph.ch[c], now_ms);
        step[c] = (ph.ch[c].v_hz / 60 + 1) * 256 / w;
        if (lvl[c] > 0)
        {
            n++;
            band = iclamp(ph.ch[c].v_hz < 60 ? 0 : ph.ch[c].v_hz < 120 ? 2 : ph.ch[c].v_hz < 250 ? 5 : ph.ch[c].v_hz < 500 ? 9 : ph.ch[c].v_hz < 1000 ? 13 : ph.ch[c].v_hz < 2000 ? 17 : 21, 0, 23);
            if (ph.ch[c].v_wave >= 50 || ph.ch[c].v_wave == 17) { for (i = 0; i < 24; i++) bars[i] += lvl[c] / 4; }
            else { bars[band] += lvl[c]; if (band > 0) bars[band - 1] += lvl[c] / 3; if (band < 23) bars[band + 1] += lvl[c] / 3; }
        }
    }
    gx_rect(x, y, w, h, K_SHADOW);
    for (i = 0; i < 24; i++)
    {
        bh = iclamp(bars[i] * h / 400, 0, h - 1);
        if (bh) gx_rect(x + i * w / 24, y + h - bh, w / 24 - 1, bh, K_GLOW + 2 + bh * 5 / h);
    }
    gx_rect(x, mid, w, 1, K_GLOW + 1);
    if (!n) return;
    ph0 = (int)(now_ms * 3);
    for (i = 0; i < w; i++)
    {
        s = 0;
        for (c = 0; c < PH_CHANNELS; c++)
            if (lvl[c] > 0) s += vis_wave(ph.ch[c].v_wave, ph0 + i * step[c]) * lvl[c] / 256;
        s = s * 3 / (n + 2);
        yy = iclamp(mid - s * (h / 2) / 128, y, y + h - 1);
        vis_span(x + i, i ? prev : yy, yy, K_GLOW + 15);
        prev = yy;
    }
}

/* ------------------------------------------------------------------------------------------ drawing */

static char pt_line[8][PT_COLS + 1];
static const unsigned char pt_line_col[8] = { K_NOTE, K_INST, K_VOL, K_FX, K_PARAM, K_FAINT, K_RED, K_FAINT };

static void pat_put(int cls, int col, const char *s)
{
    while (*s) pt_line[cls][col++] = *s++;
}

static void pat_draw_rows(void)
{
    int i, r, c, cls, y, len = pat_len(), col, center = cur_row, play_row = -1, c0, r0, c1, r1;
    unsigned char *d;
    char t[8];
    if (ph.state && ph.pattern == cur_pat) play_row = ph.row;
    if (sel_on) pat_sel_box(&c0, &r0, &c1, &r1);

    gx_rect(0, PT_Y - 1, SCR_W, PT_ROWS * PT_RH + 1, K_BG);
    for (i = 0; i < PT_ROWS; i++)
    {
        r = center - PT_MID + i;
        if (r < 0 || r >= len) continue;
        y = PT_Y + i * PT_RH;
        if (song.bar && r % song.bar == 0) gx_rect(PT_GX - 4, y - 1, PT_COLS * 4 + 6, PT_RH, K_BAR);
        else if (song.beat && r % song.beat == 0) gx_rect(PT_GX - 4, y - 1, PT_COLS * 4 + 6, PT_RH, K_BEAT);
        if (r == play_row) gx_rect(PT_GX - 4, y - 1, PT_COLS * 4 + 6, PT_RH, K_PLAYROW);
        if (i == PT_MID) gx_rect(PT_GX - 4, y - 1, PT_COLS * 4 + 6, PT_RH, K_EDITROW);
        if (sel_on && r >= r0 && r <= r1) gx_rect(CHX(c0) - 2, y - 1, (c1 - c0) * PT_CHW * 4 + 54, PT_RH, K_SEL);
    }
    for (c = 1; c < PH_CHANNELS; c++) gx_rect(CHX(c) - 3, PT_Y - 1, 1, PT_ROWS * PT_RH, K_FAINT);

    for (i = 0; i < PT_ROWS; i++)
    {
        r = center - PT_MID + i;
        if (r < 0 || r >= len) continue;
        y = PT_Y + i * PT_RH;
        for (cls = 0; cls < 8; cls++) { c93_fill(pt_line[cls], ' ', PT_COLS); pt_line[cls][PT_COLS] = 0; }
        fmt_hex(t, r, 2);
        gx_text3(PT_GX, y, (song.beat && r % song.beat == 0) ? K_TEXT : K_DIM, t);
        for (c = 0; c < PH_CHANNELS; c++)
        {
            d = ph_cell(&song, cur_pat, r, c);
            col = PT_CH0 + c * PT_CHW;
            if (ph.ch[c].mute)
            {
                fmt_note(t, d[0]); pat_put(7, col, t);
                continue;
            }
            fmt_note(t, d[0]);
            pat_put(d[0] == 0 ? 5 : d[0] > PH_NOTES ? 6 : 0, col, t);
            if (d[1]) { fmt_hex(t, d[1], 2); pat_put(1, col + 4, t); } else pat_put(5, col + 4, "..");
            if (d[2] != PH_NO_VOL) { fmt_hex(t, d[2], 2); pat_put(2, col + 7, t); } else pat_put(5, col + 7, "..");
            if (d[3] || d[4])
            {
                t[0] = d[3] ? (char)d[3] : '.'; t[1] = 0;
                pat_put(3, col + 10, t);
                fmt_hex(t, d[4], 2);
                pat_put(4, col + 11, t);
            }
            else pat_put(5, col + 10, "...");
        }
        for (cls = 0; cls < 8; cls++) gx_text3(PT_GX, y, pt_line_col[cls], pt_line[cls]);
    }

    /* cursor */
    y = PT_Y + PT_MID * PT_RH;
    col = PT_CH0 + cur_ch * PT_CHW + pt_col_off[cur_col];
    gx_rect(PT_GX + col * 4 - 1, y - 1, pt_col_w[cur_col] * 4 + 1, PT_RH, K_CUR);
    d = ph_cell(&song, cur_pat, cur_row, cur_ch);
    if (cur_col == 0) fmt_note(t, d[0]);
    else
    {
        int v = cur_col <= 2 ? d[1] : cur_col <= 4 ? d[2] : d[4];
        if (cur_col == 5) { t[0] = d[3] ? (char)d[3] : '.'; t[1] = 0; }
        else if ((cur_col <= 2 && !v) || (cur_col <= 4 && cur_col >= 3 && v == PH_NO_VOL) || (cur_col >= 6 && !d[3] && !v)) strcpy(t, ".");
        else { fmt_hex(t, v, 2); t[0] = t[(cur_col == 2 || cur_col == 4 || cur_col == 7) ? 1 : 0]; t[1] = 0; }
    }
    gx_text3(PT_GX + col * 4, y, K_CURTXT, t);
}

static void pat_draw_headers(void)
{
    int c, x, lvl;
    char t[4];
    for (c = 0; c < PH_CHANNELS; c++)
    {
        x = CHX(c) - 2;
        gx_rect(x, PT_HY, 54, 16, c == cur_ch ? K_PANEL2 : K_PANEL);
        gx_rect(x, PT_HY + 15, 54, 1, ph.ch[c].mute ? K_RED : c == cur_ch ? K_EDGE2 : K_EDGE);
        t[0] = (char)('1' + c); t[1] = 0;
        gx_text5(x + 2, PT_HY + 1, ph.ch[c].mute ? K_RED : c == cur_ch ? K_HI : K_DIM, t);
        if (ph.ch[c].mute) gx_text3(x + 9, PT_HY + 2, K_RED, "MUTE");
        else
        {
            lvl = iclamp(ph_level(&ph.ch[c], now_ms) * 3, 0, 256);     /* x3: a full mix is rare */
            gx_meter(x + 9, PT_HY + 2, 42, 4, lvl);
            if (vis_peak[c] > 8) gx_rect(x + 9 + vis_peak[c] * 42 / 256, PT_HY + 2, 1, 4, K_HI);
        }
        if (opt.scopes) vis_scope(x + 9, PT_HY + 8, 42, 6, c, c == cur_ch);
    }
}

static void pat_draw_deck(void)
{
    int i, o, y, x, inst;
    char t[40], u[8];

    /* ORDER */
    gx_panel(4, 18, 82, 41, "ORDER");
    for (i = 0; i < 5; i++)
    {
        o = cur_order - 2 + i;
        y = 22 + i * 7;
        if (o < 0 || o >= song.order_count) continue;
        fmt_hex(t, o, 2);
        strcat(t, "  PAT ");
        fmt_hex(u, song.orders[o], 2);
        strcat(t, u);
        if (o == cur_order) gx_rect(6, y - 1, 78, 7, K_SEL);
        gx_text3(14, y, o == cur_order ? K_HI : K_DIM, t);
        if (ph.state == PH_SONG && ph.order == o) gx_text3(8, y, K_GREEN, ">");
        if (ui_click(6, y - 1, 78, 7)) pat_goto_order(o);
    }

    /* INSTRUMENTS */
    gx_panel(90, 18, 132, 41, "INSTRUMENT");
    for (i = 0; i < 5; i++)
    {
        inst = cur_inst - 2 + i;
        y = 22 + i * 7;
        if (inst < 1 || inst > PH_MAX_INST) continue;
        fmt_hex(t, inst, 2);
        strcat(t, " ");
        strcat(t, song.inst[inst].name[0] ? song.inst[inst].name : "-");
        if (inst == cur_inst) gx_rect(92, y - 1, 128, 7, K_SEL);
        gx_text3(96, y, inst == cur_inst ? K_INST : K_DIM, t);
        if (ui_click(92, y - 1, 128, 7)) cur_inst = inst;
    }

    /* EDIT STATE */
    gx_panel(226, 18, 92, 41, "EDIT");
    strcpy(t, "OCT ");
    fmt_dec(t + 4, opt.octave, 1);
    strcat(t, "   STEP ");
    fmt_dec(t + strlen(t), opt.step, 1);
    gx_text3(231, 22, K_TEXT, t);
    strcpy(t, "PAT ");
    fmt_hex(t + 4, cur_pat, 2);
    strcat(t, "  LEN ");
    fmt_hex(t + strlen(t), pat_len(), 2);
    gx_text3(231, 29, song.orders[cur_order] == cur_pat ? K_TEXT : K_AMBER, t);
    strcpy(t, "SPD ");
    fmt_dec(t + 4, ph.state ? ph.speed : song.speed, 2);
    strcat(t, "  BPM ");
    fmt_dec(t + strlen(t), ph.state ? ph.bpm : song.bpm, 3);
    gx_text3(231, 36, K_TEXT, t);
    gx_text3(231, 43, follow_on ? K_GREEN : K_FAINT, "FOLLOW");
    gx_text3(259, 43, edit_mode ? K_RED : K_FAINT, "REC");
    gx_text3(275, 43, sel_on ? K_AMBER : K_FAINT, "BLOCK");
    if (song.orders[cur_order] != cur_pat) gx_text3(231, 50, K_AMBER, "NOT AT THIS ORDER");
    else
    {
        strcpy(t, "COL ");
        strcat(t, cur_col == 0 ? "NOTE" : cur_col <= 2 ? "INSTR" : cur_col <= 4 ? "VOLUME" : cur_col == 5 ? "EFFECT" : "PARAM");
        gx_text3(231, 50, K_FAINT, t);
    }

    /* SCOPE */
    gx_panel(322, 18, 154, 41, "OUTPUT");
    vis_deck_scope(324, 21, 150, 36);
}

void pat_draw(void)
{
    gx_rect(0, 12, SCR_W, 247, K_BG);
    pat_draw_deck();
    pat_draw_headers();
    pat_draw_rows();
    ui_statusbar(edit_mode ? "PIANO WRITES  DEL CLEAR  INS/BKSP ROWS  SHIFT+ARROWS BLOCK  SPACE STOP REC"
                           : "SPACE RECORD  F5 SONG  F6 PATTERN  F7 FROM CURSOR  F8 STOP  F10 HELP");
}
