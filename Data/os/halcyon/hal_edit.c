/*
 * Halcyon OS - Scribe, the text editor (it grew out of the Reader). Every text file the OS knows opens here.
 *
 * Modelled on a programmer's editor (Notepad++), kept small for now. Implemented:
 *   tabs (6 documents; 12 KB of background tabs), syntax colours for C, assembly, BASIC, Markdown and plain text, line numbers,
 *   current-line and bracket highlights, a document map, undo/redo, clipboard, find (all matches lit),
 *   go to line, save / save as, CRLF or LF kept as found, auto-indent, smart Home, duplicate line.
 * Ready to grow: the language table, the undo log and the bottom bar take find/replace, macros, more
 * languages, per-document undo, word wrap.
 *
 * Memory: the active document is edited in place in WS_TEXT; background tabs are stashed back to back in
 * WS_STASH; undo bytes and the clipboard have their own areas (hal_core.h, bootproto.h).
 */

#include "../../filesystem/lib/pixfont.h"

#define ED_DOCS   6
#define ED_LINES  WS_LINES_MAX
#define ED_OPS    128
#define ED_CW     6             /* character advance of the 5x7 font */
#define ED_LH     9             /* line height */
#define ED_TAB    4
#define ED_TABS_H 12
#define ED_TOOL_H 14
#define ED_STAT_H 11
#define ED_BAR_H  14
#define ED_MAP_W  34
#define ED_HL     1024          /* longest line coloured; the rest is plain */

enum { L_TEXT, L_C, L_ASM, L_BAS, L_MD, L_LUA, L_COUNT };
static const char *lang_names[L_COUNT] = { "Plain text", "C", "Assembly", "BASIC", "Markdown", "Lua" };

typedef struct
{
    int used;
    char path[160];             /* "" = untitled */
    int len, cur, anchor;       /* length, caret, selection anchor (== cur: no selection) */
    int top, left;              /* first visible line and column */
    int modified, crlf, bom, lang;   /* bom: the file began with a UTF-8 byte order mark (kept on save) */
    int stash;                  /* offset in WS_STASH while in a background tab */
} Doc;

typedef struct { int pos, len, ins, data, chain; } UndoOp;

Win *reader_win;                /* the Scribe window */
Doc docs[ED_DOCS];
int ad = -1;                    /* active document */
int stash_used, clip_len;
#define line_ofs WS_LINES
int nlines;
int ed_version;                 /* bumps on every change of the text (caches) */
UndoOp uops[ED_OPS];
int uhead, ucur, udata, u_saved;    /* ops kept, ops applied, undo bytes used, ucur when last saved */
unsigned int u_last_ms;
int ed_rows = 10, ed_cols = 40, ed_want = -1;
int ed_drag;                    /* 1 selecting text, 2 scrollbar, 3 document map */
int ed_bar;                     /* bottom bar: 0 none, 1 find, 2 go to line, 3 save as */
char ed_input[64], find_text[64];
int ed_fresh;                   /* the bar's text is a suggestion: the first key replaces it */
int ed_map = 1, ed_close_armed = -1, ed_hover = -1, ed_hmx, ed_hmy;
unsigned char ed_font[6 + 96 + 95 * 7];
unsigned char ed_held[256];
unsigned int ed_type_ms;
unsigned char hcol[ED_HL];

/* layout of the last draw, content-relative (clicks use it) */
int el_tool_y, el_text_y, el_text_h, el_bar_y, el_stat_y, el_gw, el_tw, el_map_x, el_sb_x;
int tab_x[ED_DOCS + 1], tab_w[ED_DOCS + 1], tab_doc[ED_DOCS + 1], ntab;
#define ED_TOOLS 13
static const char *tool_tips[ED_TOOLS] = { "New  Ctrl+N", "Save  Ctrl+S", "", "Undo  Ctrl+Z", "Redo  Ctrl+Y", "",
    "Cut  Ctrl+X", "Copy  Ctrl+C", "Paste  Ctrl+V", "", "Find  Ctrl+F", "Go to line  Ctrl+G", "Document map  Ctrl+M" };

void load_dir(Win *w);

/* ================================================================ text */

static Doc *cd(void) { return &docs[ad]; }
static int ed_lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int is_id0(int c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
static int is_id(int c) { return is_id0(c) || (c >= '0' && c <= '9'); }
static int is_digit(int c) { return c >= '0' && c <= '9'; }

static int ed_text(int x, int y, int c, const char *s) { return c93_text(P_WIN, ed_font, x, y, c, s, 0, C93_TEXT_MONOSPACE, 0, 0); }

static void ed_index(void)
{
    int n = cd()->len;
    nlines = 0;
    line_ofs[nlines++] = 0;
    for (int i = 0; i < n && nlines < ED_LINES; i++)
        if (WS_TEXT[i] == '\n') line_ofs[nlines++] = (unsigned short)(i + 1);
    ed_version++;
}

static int line_of(int pos)
{
    int lo = 0, hi = nlines - 1;
    while (lo < hi)
    {
        int mid = (lo + hi + 1) / 2;
        if (line_ofs[mid] <= pos) lo = mid; else hi = mid - 1;
    }
    return lo;
}

static int line_end(int l) { return l + 1 < nlines ? line_ofs[l + 1] - 1 : cd()->len; }
static int next_col(int c, int ch) { return ch == '\t' ? (c / ED_TAB + 1) * ED_TAB : c + 1; }

static int vcol(int pos)
{
    int c = 0;
    for (int i = line_ofs[line_of(pos)]; i < pos; i++) c = next_col(c, WS_TEXT[i]);
    return c;
}

/* the position nearest to a visual column of a line */
static int pos_at(int l, int col)
{
    int i = line_ofs[l], e = line_end(l), c = 0;
    while (i < e)
    {
        int n = next_col(c, WS_TEXT[i]);
        if (n > col) { if (col - c > n - col) i++; break; }
        c = n;
        i++;
    }
    return i;
}

/* free bytes; a CRLF document keeps room to put its CRs back when it is saved */
static int ed_room(void) { return WS_TEXT_MAX - 1 - cd()->len - (cd()->crlf ? nlines + 1 : 0); }

static void raw_insert(int pos, const char *s, int n)
{
    Doc *d = cd();
    memmove(WS_TEXT + pos + n, WS_TEXT + pos, d->len - pos + 1);
    memcpy(WS_TEXT + pos, s, n);
    d->len += n;
    ed_index();
}

static void raw_delete(int pos, int n)
{
    Doc *d = cd();
    memmove(WS_TEXT + pos, WS_TEXT + pos + n, d->len - pos - n + 1);
    d->len -= n;
    ed_index();
}

/* ================================================================ undo */

static void u_clear(void) { uhead = ucur = udata = 0; u_saved = cd()->modified ? -1 : 0; }

static void u_drop_oldest(void)
{
    int k = uops[0].len;
    memmove(WS_UNDO, WS_UNDO + k, udata - k);
    udata -= k;
    memmove(uops, uops + 1, (uhead - 1) * sizeof(UndoOp));
    uhead--;
    ucur--;
    u_saved = u_saved > 0 ? u_saved - 1 : -1;
    for (int i = 0; i < uhead; i++) uops[i].data -= k;
    if (uhead) uops[0].chain = 0;
}

/* chain: undo this together with the op before it (a replaced selection) */
static void u_record(int ins, int pos, const char *s, int n, int chain)
{
    uhead = ucur;
    udata = ucur ? uops[ucur - 1].data + uops[ucur - 1].len : 0;
    if (u_saved > ucur) u_saved = -1;
    if (ins && n == 1 && s[0] != '\n' && s[0] != ' ' && !chain && ucur > 0)
    {
        UndoOp *p = &uops[ucur - 1];
        if (p->ins && p->pos + p->len == pos && now_ms - u_last_ms < 1500 && p->len < 200 && udata < WS_UNDO_MAX && u_saved != ucur)
        {
            WS_UNDO[udata++] = s[0];                    /* typing joins the word before it */
            p->len++;
            u_last_ms = now_ms;
            return;
        }
    }
    if (n > WS_UNDO_MAX / 2) { uhead = ucur = udata = 0; u_saved = -1; return; }   /* too big to keep */
    while ((uhead >= ED_OPS || udata + n > WS_UNDO_MAX) && uhead > 0) u_drop_oldest();
    UndoOp *o = &uops[ucur];
    o->pos = pos; o->len = n; o->ins = ins; o->data = udata; o->chain = chain && ucur > 0;
    memcpy(WS_UNDO + udata, s, n);
    udata += n;
    uhead = ++ucur;
    u_last_ms = now_ms;
}

static int ed_insert(int pos, const char *s, int n, int chain)
{
    if (n <= 0) return 0;
    if (n > ed_room()) { toast("Scribe: the document is full (40 KB)", K_RED); return 0; }
    u_record(1, pos, s, n, chain);
    raw_insert(pos, s, n);
    cd()->modified = 1;
    return 1;
}

static void ed_delete(int pos, int n, int chain)
{
    if (n <= 0) return;
    u_record(0, pos, WS_TEXT + pos, n, chain);
    raw_delete(pos, n);
    cd()->modified = 1;
}

static void ed_undo(void)
{
    Doc *d = cd();
    int chain;
    if (!ucur) { toast("Nothing to undo", N(11)); return; }
    do
    {
        UndoOp *o = &uops[--ucur];
        if (o->ins) { raw_delete(o->pos, o->len); d->cur = o->pos; }
        else { raw_insert(o->pos, WS_UNDO + o->data, o->len); d->cur = o->pos + o->len; }
        chain = o->chain;
    } while (chain && ucur > 0);
    d->anchor = d->cur;
    d->modified = ucur != u_saved;
    u_last_ms = 0;
}

static void ed_redo(void)
{
    Doc *d = cd();
    if (ucur >= uhead) { toast("Nothing to redo", N(11)); return; }
    do
    {
        UndoOp *o = &uops[ucur++];
        if (o->ins) { raw_insert(o->pos, WS_UNDO + o->data, o->len); d->cur = o->pos + o->len; }
        else { raw_delete(o->pos, o->len); d->cur = o->pos; }
    } while (ucur < uhead && uops[ucur].chain);
    d->anchor = d->cur;
    d->modified = ucur != u_saved;
    u_last_ms = 0;
}

/* ================================================================ editing */

static int sel_lo(void) { return cd()->cur < cd()->anchor ? cd()->cur : cd()->anchor; }
static int sel_hi(void) { return cd()->cur > cd()->anchor ? cd()->cur : cd()->anchor; }
static int has_sel(void) { return cd()->cur != cd()->anchor; }

static int del_sel(void)
{
    Doc *d = cd();
    if (!has_sel()) return 0;
    int lo = sel_lo();
    ed_delete(lo, sel_hi() - lo, 0);
    d->cur = d->anchor = lo;
    return 1;
}

static void ed_put(const char *s, int n)
{
    Doc *d = cd();
    int chain = del_sel();
    if (ed_insert(d->cur, s, n, chain)) d->cur += n;
    d->anchor = d->cur;
    ed_want = -1;
}

static void ed_copy(void)
{
    if (!has_sel()) return;
    int n = sel_hi() - sel_lo();
    if (n > WS_CLIP_MAX) { n = WS_CLIP_MAX; toast("Scribe: copied the first 2 KB", K_AMBER); }
    memcpy(WS_CLIP, WS_TEXT + sel_lo(), n);
    clip_len = n;
}

static void ed_paste(void) { if (clip_len) ed_put(WS_CLIP, clip_len); }
static void ed_select_all(void) { cd()->anchor = 0; cd()->cur = cd()->len; }

static void ed_newline(void)
{
    char buf[64];
    int ls = line_ofs[line_of(cd()->cur)], n = 0;
    buf[n++] = '\n';
    while (n < 60 && ls < cd()->cur && (WS_TEXT[ls] == ' ' || WS_TEXT[ls] == '\t')) buf[n++] = WS_TEXT[ls++];   /* auto-indent */
    ed_put(buf, n);
}

static void ed_tab(int back)
{
    Doc *d = cd();
    if (back)
    {
        int ls = line_ofs[line_of(d->cur)], n = 0;
        while (n < ED_TAB && WS_TEXT[ls + n] == ' ') n++;
        if (!n && WS_TEXT[ls] == '\t') n = 1;
        if (!n) return;
        ed_delete(ls, n, 0);
        d->cur = d->cur - n < ls ? ls : d->cur - n;
        d->anchor = d->cur;
        return;
    }
    char sp[ED_TAB];
    int n = ED_TAB - vcol(d->cur) % ED_TAB;
    memset(sp, ' ', ED_TAB);
    ed_put(sp, n);
}

static void ed_backspace(void)
{
    Doc *d = cd();
    if (del_sel() || d->cur == 0) return;
    int ls = line_ofs[line_of(d->cur)], n = 1, all_space = 1;
    for (int i = ls; i < d->cur; i++) if (WS_TEXT[i] != ' ') all_space = 0;
    if (all_space && d->cur > ls) { n = vcol(d->cur) % ED_TAB; if (!n) n = ED_TAB; if (n > d->cur - ls) n = d->cur - ls; }   /* unindent */
    ed_delete(d->cur - n, n, 0);
    d->cur -= n;
    d->anchor = d->cur;
}

static void ed_duplicate_line(void)
{
    static char buf[512];
    Doc *d = cd();
    int l = line_of(d->cur), ls = line_ofs[l], n = line_end(l) - ls;
    if (n > 510) { toast("Scribe: line too long to duplicate", K_AMBER); return; }
    memcpy(buf, WS_TEXT + ls, n);
    buf[n] = '\n';
    if (ed_insert(ls, buf, n + 1, 0)) { d->cur += n + 1; d->anchor = d->cur; }
}

static void ed_select_word(int pos)
{
    Doc *d = cd();
    int a = pos, b = pos;
    while (a > 0 && is_id(WS_TEXT[a - 1])) a--;
    while (b < d->len && is_id(WS_TEXT[b])) b++;
    d->anchor = a;
    d->cur = b;
}

static int word_jump(int pos, int dir)
{
    int n = cd()->len;
    if (dir > 0)
    {
        while (pos < n && !is_id(WS_TEXT[pos])) pos++;
        while (pos < n && is_id(WS_TEXT[pos])) pos++;
    }
    else
    {
        while (pos > 0 && !is_id(WS_TEXT[pos - 1])) pos--;
        while (pos > 0 && is_id(WS_TEXT[pos - 1])) pos--;
    }
    return pos;
}

static void ed_visible(void)
{
    Doc *d = cd();
    int l = line_of(d->cur), c = vcol(d->cur);
    if (l < d->top) d->top = l;
    if (l >= d->top + ed_rows) d->top = l - ed_rows + 1;
    if (c < d->left) d->left = c > 4 ? c - 4 : 0;
    if (c >= d->left + ed_cols) d->left = c - ed_cols + 8;
}

/* ================================================================ find */

static int match_at(int pos, const char *s, int n)
{
    if (pos + n > cd()->len) return 0;
    for (int k = 0; k < n; k++) if (ed_lower(WS_TEXT[pos + k]) != ed_lower(s[k])) return 0;
    return 1;
}

static int ed_count(void)
{
    int n = strlen(find_text), c = 0;
    if (!n) return 0;
    for (int i = 0; i + n <= cd()->len; i++) if (match_at(i, find_text, n)) { c++; i += n - 1; }
    return c;
}

static void ed_find(int dir)
{
    Doc *d = cd();
    int n = strlen(find_text), len = d->len;
    if (!n || len < n) return;
    int start = dir > 0 ? sel_hi() : sel_lo() - 1;
    for (int k = 0; k <= len; k++)
    {
        int p = dir > 0 ? (start + k) % (len + 1) : (start - k + 2 * (len + 1)) % (len + 1);
        if (match_at(p, find_text, n))
        {
            d->anchor = p;
            d->cur = p + n;
            ed_visible();
            return;
        }
    }
    toast("Scribe: not found", K_AMBER);
}

/* ================================================================ documents */

static int ed_lang_of(const char *p)
{
    if (str_ieq_suffix(p, ".c") || str_ieq_suffix(p, ".h") || str_ieq_suffix(p, ".json") || str_ieq_suffix(p, ".js") ||
        str_ieq_suffix(p, ".css")) return L_C;
    if (str_ieq_suffix(p, ".asm") || str_ieq_suffix(p, ".inc") || str_ieq_suffix(p, ".s")) return L_ASM;
    if (str_ieq_suffix(p, ".bas")) return L_BAS;
    if (str_ieq_suffix(p, ".md")) return L_MD;
    if (str_ieq_suffix(p, ".lua")) return L_LUA;
    return L_TEXT;
}

static int ed_stash(void)
{
    Doc *d = cd();
    if (stash_used + d->len > WS_STASH_MAX) return 0;
    memcpy(WS_STASH + stash_used, WS_TEXT, d->len);
    d->stash = stash_used;
    stash_used += d->len;
    return 1;
}

static void stash_remove(int i)
{
    int ofs = docs[i].stash, n = docs[i].len;
    memmove(WS_STASH + ofs, WS_STASH + ofs + n, stash_used - ofs - n);
    stash_used -= n;
    for (int j = 0; j < ED_DOCS; j++)
        if (j != i && j != ad && docs[j].used && docs[j].stash > ofs) docs[j].stash -= n;
}

static void ed_unstash(int i)
{
    ad = i;
    memcpy(WS_TEXT, WS_STASH + docs[i].stash, docs[i].len);
    WS_TEXT[docs[i].len] = 0;
    stash_remove(i);
    ed_index();
    u_clear();          /* shortcut: one undo history, for the active tab; keep one per tab when the stash grows */
}

static void ed_activate(int i)
{
    if (i == ad || i < 0 || !docs[i].used) return;
    if (!ed_stash()) { toast("Scribe: no room to switch tabs - close one", K_RED); return; }
    ed_unstash(i);
    win_dirty = 1;
}

static int ed_free_slot(void)
{
    for (int i = 0; i < ED_DOCS; i++) if (!docs[i].used) return i;
    return -1;
}

/* opens a slot for a new document: reuses an untouched untitled one, else stashes the active one */
static int ed_slot(void)
{
    if (ad >= 0 && !cd()->path[0] && !cd()->len && !cd()->modified) return ad;
    int s = ed_free_slot();
    if (s < 0) { toast("Scribe: 6 documents are open - close one", K_RED); return -1; }
    if (ad >= 0 && !ed_stash()) { toast("Scribe: out of room for tabs - close one", K_RED); return -1; }
    return s;
}

static void ed_doc_init(int s, const char *path, int len)
{
    Doc *d = &docs[s];
    memset(d, 0, sizeof(Doc));
    d->used = 1;
    strcpy(d->path, path);
    d->len = len;
    d->lang = ed_lang_of(path);
    ad = s;
    ed_index();
    u_clear();
    ed_bar = 0;
    win_dirty = 1;
}

void ed_new(void)
{
    int s = ed_slot();
    if (s < 0) return;
    WS_TEXT[0] = 0;
    ed_doc_init(s, "", 0);
}

/* reads a file into WS_TEXT; CRLF becomes LF and is put back on save */
static int ed_read(const char *path, int *crlf, int *bom)
{
    int n = (int)c93_file_size(path), j = 0, i = 0;
    c93_load_file(path, WS_TEXT);
    *crlf = 0;
    *bom = n >= 3 && (unsigned char)WS_TEXT[0] == 0xEF && (unsigned char)WS_TEXT[1] == 0xBB && (unsigned char)WS_TEXT[2] == 0xBF;
    if (*bom) i = 3;
    for (; i < n; i++)
    {
        char c = WS_TEXT[i];
        if (c == '\r' && i + 1 < n && WS_TEXT[i + 1] == '\n') { *crlf = 1; continue; }
        WS_TEXT[j++] = c ? c : ' ';
    }
    WS_TEXT[j] = 0;
    return j;
}

Win *ed_window(int fromx, int fromy);

void open_text(const char *path, int fromx, int fromy)
{
    int crlf, bom;
    if (!c93_file_exists(path)) { toast("File not found", K_RED); return; }
    if (c93_file_size(path) > WS_TEXT_MAX - 1) { toast("File is too large for Scribe (40 KB)", K_RED); return; }
    if (!ed_window(fromx, fromy)) return;
    for (int i = 0; i < ED_DOCS; i++)
        if (docs[i].used && !strcmp(docs[i].path, path)) { ed_activate(i); return; }
    int s = ed_slot();
    if (s < 0) return;
    int n = ed_read(path, &crlf, &bom);
    ed_doc_init(s, path, n);
    cd()->crlf = crlf;
    cd()->bom = bom;
}

static void ed_close(int i)
{
    if (!docs[i].used) return;
    if (docs[i].modified && ed_close_armed != i)
    {
        ed_close_armed = i;
        toast("Unsaved changes - close again to discard", K_AMBER);
        return;
    }
    ed_close_armed = -1;
    if (i != ad) { stash_remove(i); docs[i].used = 0; win_dirty = 1; return; }
    docs[i].used = 0;
    for (int j = 0; j < ED_DOCS; j++)
        if (docs[j].used) { ed_unstash(j); win_dirty = 1; return; }
    ad = -1;
    ed_new();
}

static void ed_refresh_drawers(void)
{
    for (int i = 0; i < MAX_WIN; i++)
        if (wins[i].used && wins[i].app == APP_DRAWERS)
        {
            int sel = wins[i].sel, scroll = wins[i].scroll;
            load_dir(&wins[i]);
            wins[i].sel = sel < wins[i].count ? sel : -1;
            wins[i].scroll = scroll;
        }
}

static void ed_write(const char *path)
{
    Doc *d = cd();
    int n = d->len, k = 0, i, j;
    if (d->crlf)                                    /* put the CRs back in place, from the end */
    {
        for (i = 0; i < n; i++) if (WS_TEXT[i] == '\n') k++;
        if (n + k > WS_TEXT_MAX - 1) { toast("Scribe: too big to save as CRLF", K_RED); return; }
        for (i = n - 1, j = n + k - 1; i >= 0; i--)
        {
            WS_TEXT[j--] = WS_TEXT[i];
            if (WS_TEXT[i] == '\n') WS_TEXT[j--] = '\r';
        }
    }
    if (d->bom && n + k + 3 <= WS_TEXT_MAX - 1)            /* the byte order mark goes back in front, then out again */
    {
        memmove(WS_TEXT + 3, WS_TEXT, n + k);
        WS_TEXT[0] = (char)0xEF; WS_TEXT[1] = (char)0xBB; WS_TEXT[2] = (char)0xBF;
        c93_save_file(path, WS_TEXT, n + k + 3);
        memmove(WS_TEXT, WS_TEXT + 3, n + k);
    }
    else c93_save_file(path, WS_TEXT, n + k);
    if (k)
    {
        for (i = j = 0; i < n + k; i++) if (!(WS_TEXT[i] == '\r' && WS_TEXT[i + 1] == '\n')) WS_TEXT[j++] = WS_TEXT[i];
        WS_TEXT[n] = 0;
    }
    if (!c93_file_exists(path)) { toast("Scribe: could not save (does the folder exist?)", K_RED); return; }
    if (strcmp(d->path, path)) { strcpy(d->path, path); d->lang = ed_lang_of(path); }
    d->modified = 0;
    u_saved = ucur;
    char msg[64];
    strcpy(msg, "Saved ");
    strcat(msg, path_last(path));
    toast(msg, K_GREEN);
    if (reader_win) spawn_sparks(reader_win->x + reader_win->w / 2, reader_win->y + 30, 16, 0);
    ed_refresh_drawers();
}

static void ed_save(int as)
{
    if (as || !cd()->path[0])
    {
        ed_bar = 3;
        ed_fresh = 1;
        strcpy(ed_input, cd()->path[0] ? cd()->path : "untitled.txt");
        return;
    }
    ed_write(cd()->path);
}

/* after a program ran: an unchanged document is read again (the program may have rewritten it) */
void ed_after_run(void)
{
    int crlf, bom;
    if (ad < 0 || !cd()->path[0] || cd()->modified || !c93_file_exists(cd()->path)) return;
    if (c93_file_size(cd()->path) > WS_TEXT_MAX - 1) return;
    Doc *d = cd();
    d->len = ed_read(d->path, &crlf, &bom);
    d->crlf = crlf;
    d->bom = bom;
    if (d->cur > d->len) d->cur = d->len;
    d->anchor = d->cur;
    ed_index();
    u_clear();
}

/* ================================================================ syntax colours */

static const char *c_keys[] = { "if", "else", "for", "while", "do", "switch", "case", "default", "break", "continue",
    "return", "goto", "sizeof", "typedef", "struct", "union", "enum", "static", "extern", "const", "volatile",
    "register", "inline", "asm", "true", "false", "NULL" };
static const char *c_types[] = { "int", "char", "short", "long", "unsigned", "signed", "void", "float", "double",
    "bool", "_Bool", "size_t", "uint8_t", "uint16_t", "uint32_t", "int8_t", "int16_t", "int32_t", "Win", "Doc" };
static const char *bas_keys[] = { "PRINT", "INPUT", "IF", "THEN", "ELSE", "ELSEIF", "ENDIF", "END", "FOR", "TO", "STEP",
    "NEXT", "WHILE", "WEND", "DO", "LOOP", "UNTIL", "GOTO", "GOSUB", "RETURN", "LET", "DIM", "AND", "OR", "NOT",
    "MOD", "CLS", "SUB", "FUNCTION", "CALL", "DATA", "READ", "RESTORE", "STOP", "SELECT", "CASE", "CONST" };
static const char *lua_keys[] = { "and", "break", "do", "else", "elseif", "end", "false", "for", "function", "goto", "if",
    "in", "local", "nil", "not", "or", "repeat", "return", "then", "true", "until", "while", "self" };

static int word_in(const char **list, int count, const char *s, int n, int nocase)
{
    for (int i = 0; i < count; i++)
    {
        const char *w = list[i];
        int k = 0;
        while (k < n && w[k] && (nocase ? ed_lower(w[k]) == ed_lower(s[k]) : w[k] == s[k])) k++;
        if (k == n && !w[k]) return 1;
    }
    return 0;
}

static void paint(unsigned char *col, int a, int b, int c) { while (a < b) col[a++] = (unsigned char)c; }
static int is_brace(int c) { return c == '(' || c == ')' || c == '[' || c == ']' || c == '{' || c == '}'; }
static int is_punct(int c) { return c > ' ' && c < 127 && !is_id(c); }

static int str_end(const char *s, int i, int n)
{
    int q = s[i++];
    while (i < n && s[i] != q) { if (s[i] == '\\') i++; i++; }
    return i < n ? i + 1 : n;
}

/* C, or Lua (lua = 1: -- comments, Lua keywords, no preprocessor or block comments) */
static void hl_c(const char *s, int n, unsigned char *col, int *blk, int lua)
{
    int i = 0, pre = 0, j;
    while (i < n && (s[i] == ' ' || s[i] == '\t')) i++;
    if (i < n && s[i] == '#' && !*blk && !lua) pre = 1;
    i = 0;
    while (i < n)
    {
        int c = s[i];
        if (*blk)
        {
            j = i;
            while (j < n && !(s[j] == '*' && j + 1 < n && s[j + 1] == '/')) j++;
            if (j < n) { j += 2; *blk = 0; }
            paint(col, i, j, S_COM); i = j; continue;
        }
        if (i + 1 < n && (lua ? c == '-' && s[i + 1] == '-' : c == '/' && s[i + 1] == '/')) { paint(col, i, n, S_COM); return; }
        if (!lua && c == '/' && i + 1 < n && s[i + 1] == '*') { *blk = 1; paint(col, i, i + 2, S_COM); i += 2; continue; }
        if (c == '"' || c == '\'') { j = str_end(s, i, n); paint(col, i, j, S_STR); i = j; continue; }
        if (is_digit(c) || (c == '.' && i + 1 < n && is_digit(s[i + 1])))
        {
            for (j = i; j < n && (is_id(s[j]) || s[j] == '.'); j++) ;
            paint(col, i, j, S_NUM); i = j; continue;
        }
        if (is_id0(c))
        {
            int caps = 1, k;
            for (j = i; j < n && is_id(s[j]); j++) if (s[j] >= 'a' && s[j] <= 'z') caps = 0;
            for (k = j; k < n && s[k] == ' '; k++) ;
            int cl = pre ? S_PRE : word_in(lua ? lua_keys : c_keys, lua ? 23 : 27, s + i, j - i, 0) ? S_KEY :
                     !lua && word_in(c_types, 20, s + i, j - i, 0) ? S_TYPE :
                     k < n && s[k] == '(' ? S_FUNC : caps && j - i > 1 ? S_CONST : S_TEXT;
            paint(col, i, j, cl); i = j; continue;
        }
        col[i] = (unsigned char)(pre ? S_PRE : is_brace(c) ? S_BRACE : is_punct(c) ? S_OP : S_TEXT);
        i++;
    }
}

static void hl_asm(const char *s, int n, unsigned char *col)
{
    int i = 0, j, first = 1;
    while (i < n)
    {
        int c = s[i];
        if (c == ';' || (c == '/' && i + 1 < n && s[i + 1] == '/')) { paint(col, i, n, S_COM); return; }
        if (c == '"' || c == '\'') { j = str_end(s, i, n); paint(col, i, j, S_STR); i = j; continue; }
        if (c == '#') { for (j = i + 1; j < n && is_id(s[j]); j++) ; paint(col, i, j, S_PRE); i = j; first = 0; continue; }
        if (is_digit(c) || (c == '$' && i + 1 < n && is_id(s[i + 1])))
        {
            for (j = i + 1; j < n && is_id(s[j]); j++) ;
            paint(col, i, j, S_NUM); i = j; continue;
        }
        if (is_id0(c) || c == '.')
        {
            int caps = 1;
            for (j = i + 1; j < n && (is_id(s[j]) || s[j] == '.'); j++) if (!(s[j] >= 'A' && s[j] <= 'Z')) caps = 0;
            if (!(c >= 'A' && c <= 'Z')) caps = 0;
            int cl = c == '.' || (j < n && s[j] == ':') ? S_LABEL : first ? S_KEY : caps && j - i <= 4 ? S_TYPE : S_TEXT;
            if (cl != S_LABEL) first = 0;
            paint(col, i, j, cl); i = j; continue;
        }
        col[i] = (unsigned char)(is_brace(c) ? S_BRACE : is_punct(c) ? S_OP : S_TEXT);
        i++;
    }
}

static void hl_bas(const char *s, int n, unsigned char *col)
{
    int i = 0, j;
    while (i < n && s[i] == ' ') i++;
    if (i < n && is_digit(s[i])) { for (j = i; j < n && is_digit(s[j]); j++) ; paint(col, i, j, S_LABEL); i = j; }
    while (i < n)
    {
        int c = s[i];
        if (c == '\'') { paint(col, i, n, S_COM); return; }
        if (c == '"') { j = str_end(s, i, n); paint(col, i, j, S_STR); i = j; continue; }
        if (is_digit(c) || c == '.') { for (j = i; j < n && (is_digit(s[j]) || s[j] == '.'); j++) ; paint(col, i, j, S_NUM); i = j; continue; }
        if (is_id0(c))
        {
            for (j = i; j < n && (is_id(s[j]) || s[j] == '$' || s[j] == '%'); j++) ;
            if (j - i == 3 && ed_lower(s[i]) == 'r' && ed_lower(s[i + 1]) == 'e' && ed_lower(s[i + 2]) == 'm') { paint(col, i, n, S_COM); return; }
            paint(col, i, j, word_in(bas_keys, 37, s + i, j - i, 1) ? S_KEY : s[j - 1] == '$' ? S_TYPE : j < n && s[j] == '(' ? S_FUNC : S_TEXT);
            i = j; continue;
        }
        col[i] = (unsigned char)(is_brace(c) ? S_BRACE : is_punct(c) ? S_OP : S_TEXT);
        i++;
    }
}

static void hl_md(const char *s, int n, unsigned char *col, int *fence)
{
    int i = 0, j;
    while (i < n && s[i] == ' ') i++;
    if (n - i >= 3 && s[i] == '`' && s[i + 1] == '`' && s[i + 2] == '`') { *fence = !*fence; paint(col, 0, n, S_STR); return; }
    if (*fence) { paint(col, 0, n, S_STR); return; }
    if (i < n && s[i] == '#') { paint(col, 0, n, S_HEAD); return; }
    if (i < n && s[i] == '>') { paint(col, 0, n, S_COM); return; }
    paint(col, 0, n, S_TEXT);
    if (i + 1 < n && (s[i] == '-' || s[i] == '*' || s[i] == '+') && s[i + 1] == ' ') col[i] = S_KEY;
    for (; i < n; i++)
    {
        if (s[i] == '`') { for (j = i + 1; j < n && s[j] != '`'; j++) ; if (j < n) j++; paint(col, i, j, S_STR); i = j - 1; }
        else if (s[i] == '*' && i + 1 < n && s[i + 1] == '*')
        {
            for (j = i + 2; j + 1 < n && !(s[j] == '*' && s[j + 1] == '*'); j++) ;
            j = j + 2 < n ? j + 2 : n;
            paint(col, i, j, S_TYPE); i = j - 1;
        }
        else if (s[i] == '[')
        {
            for (j = i; j < n && s[j] != ']'; j++) ;
            paint(col, i, j < n ? j + 1 : n, S_FUNC); i = j;
            if (j + 1 < n && s[j + 1] == '(') { int k; for (k = j + 1; k < n && s[k] != ')'; k++) ; paint(col, j + 1, k < n ? k + 1 : n, S_COM); i = k; }
        }
    }
}

/* plain text: ALL CAPS lines read as headings, rules and bullets get a colour too */
static void hl_text(const char *s, int n, unsigned char *col)
{
    int i = 0, letters = 0, lower = 0, rule = 1;
    while (i < n && s[i] == ' ') i++;
    for (int k = i; k < n; k++)
    {
        if (s[k] >= 'a' && s[k] <= 'z') lower++;
        if ((s[k] >= 'a' && s[k] <= 'z') || (s[k] >= 'A' && s[k] <= 'Z')) letters++;
        if (s[k] != '=' && s[k] != '-' && s[k] != ' ') rule = 0;
    }
    if (rule && n - i >= 3) { paint(col, 0, n, S_COM); return; }
    paint(col, 0, n, letters >= 3 && !lower && i == 0 ? S_HEAD : S_TEXT);
    if (i + 1 < n && (s[i] == '-' || s[i] == '*') && s[i + 1] == ' ') col[i] = S_KEY;
}

/* colours n chars of one line; st carries a C block comment or a Markdown fence into the next line */
static void hl_line(const char *s, int n, unsigned char *col, int lang, int *st)
{
    if (n > ED_HL) n = ED_HL;
    switch (lang)
    {
        case L_C: hl_c(s, n, col, st, 0); break;
        case L_LUA: { int z = 0; hl_c(s, n, col, &z, 1); break; }
        case L_ASM: hl_asm(s, n, col); break;
        case L_BAS: hl_bas(s, n, col); break;
        case L_MD: hl_md(s, n, col, st); break;
        default: hl_text(s, n, col); break;
    }
}

/* the carried state at the start of a line (cached: scrolling down continues from the last answer) */
int st_ver = -1, st_line, st_val, st_lang;

static int ed_state_at(int line)
{
    Doc *d = cd();
    if (d->lang != L_C && d->lang != L_MD) return 0;
    if (st_ver != ed_version || st_lang != d->lang || st_line > line) { st_ver = ed_version; st_lang = d->lang; st_line = 0; st_val = 0; }
    for (; st_line < line; st_line++)
        hl_line(WS_TEXT + line_ofs[st_line], line_end(st_line) - line_ofs[st_line], hcol, d->lang, &st_val);
    return st_val;
}

/* bracket pair at the caret, or -1 */
static int ed_bracket(int *other)
{
    static const char pairs[] = "()[]{}";
    Doc *d = cd();
    int p = d->cur < d->len && is_brace(WS_TEXT[d->cur]) ? d->cur : d->cur > 0 && is_brace(WS_TEXT[d->cur - 1]) ? d->cur - 1 : -1;
    if (p < 0) return -1;
    int k = strchr(pairs, WS_TEXT[p]) - pairs, dir = k % 2 ? -1 : 1, depth = 0;
    char open = pairs[k - k % 2], close = pairs[k - k % 2 + 1];
    for (int i = p, steps = 0; i >= 0 && i < d->len && steps < 20000; i += dir, steps++)
    {
        if (WS_TEXT[i] == open) depth++;
        if (WS_TEXT[i] == close) depth--;
        if (!depth) { *other = i; return p; }
    }
    return -1;
}

/* ================================================================ drawing */

static int lang_color(int l) { return l == L_C ? K_CSRC : l == L_ASM ? K_ASM : l == L_BAS ? K_BAS : l == L_MD ? SEC(10) : l == L_LUA ? K_LUA : K_TEXTDOC; }

static void ed_icon(int t, int x, int y, int c)
{
    switch (t)
    {
        case 0: c93_rect(P_WIN, x + 2, y, 7, 9, c); c93_fill_rect(P_WIN, x + 6, y, 3, 3, c); break;                     /* new */
        case 1: c93_fill_rect(P_WIN, x + 1, y, 9, 9, c); c93_fill_rect(P_WIN, x + 3, y, 5, 3, N(3));                       /* save: a floppy */
                c93_fill_rect(P_WIN, x + 3, y + 5, 5, 4, N(13)); c93_fill_rect(P_WIN, x + 6, y, 1, 2, c); break;
        case 3: c93_fill_rect(P_WIN, x + 3, y + 3, 6, 2, c); c93_fill_rect(P_WIN, x + 7, y + 3, 2, 5, c);                 /* undo */
                c93_fill_rect(P_WIN, x + 4, y + 7, 4, 1, c); c93_fill_rect(P_WIN, x + 1, y + 2, 1, 4, c); c93_fill_rect(P_WIN, x + 2, y + 1, 1, 6, c); break;
        case 4: c93_fill_rect(P_WIN, x + 2, y + 3, 6, 2, c); c93_fill_rect(P_WIN, x + 2, y + 3, 2, 5, c);                 /* redo */
                c93_fill_rect(P_WIN, x + 3, y + 7, 4, 1, c); c93_fill_rect(P_WIN, x + 9, y + 2, 1, 4, c); c93_fill_rect(P_WIN, x + 8, y + 1, 1, 6, c); break;
        case 6: c93_line(P_WIN, x + 2, y, x + 7, y + 6, c); c93_line(P_WIN, x + 8, y, x + 3, y + 6, c);                   /* cut */
                c93_ellipse(P_WIN, x + 2, y + 7, 1, 1, c); c93_ellipse(P_WIN, x + 8, y + 7, 1, 1, c); break;
        case 7: c93_rect(P_WIN, x + 1, y, 6, 7, c); c93_fill_rect(P_WIN, x + 4, y + 2, 6, 7, N(3)); c93_rect(P_WIN, x + 4, y + 2, 6, 7, c); break;
        case 8: c93_rect(P_WIN, x + 1, y + 1, 8, 8, c); c93_fill_rect(P_WIN, x + 3, y, 4, 2, c); c93_fill_rect(P_WIN, x + 3, y + 4, 4, 1, c); break;
        case 10: c93_ellipse(P_WIN, x + 4, y + 3, 3, 3, c); c93_line(P_WIN, x + 6, y + 6, x + 9, y + 9, c); c93_line(P_WIN, x + 7, y + 6, x + 9, y + 8, c); break;
        case 11: ed_text(x + 2, y + 1, c, "#"); break;
        case 12: c93_rect(P_WIN, x + 2, y, 7, 9, c); for (int i = 0; i < 3; i++) c93_fill_rect(P_WIN, x + 3, y + 2 + i * 2, 2 + (i * 2) % 4, 1, c);
                 c93_fill_rect(P_WIN, x + 6, y + 3, 2, 3, ACC(9)); break;
    }
}

static int tool_enabled(int t)
{
    if (t == 3) return ucur > 0;
    if (t == 4) return ucur < uhead;
    if (t == 6 || t == 7) return has_sel();
    if (t == 8) return clip_len > 0;
    return 1;
}

static void ed_draw_tabs(int x, int y, int cw)
{
    int n = 0, tx = x + 1, avail = cw - 16;
    for (int i = 0; i < ED_DOCS; i++) if (docs[i].used) n++;
    int maxw = n ? avail / n : avail;
    if (maxw > 112) maxw = 112;
    c93_fill_rect(P_WIN, x, y, cw, ED_TABS_H, N(2));
    c93_fill_rect(P_WIN, x, y + ED_TABS_H - 1, cw, 1, ACC(6));
    ntab = 0;
    for (int i = 0; i < ED_DOCS; i++)
    {
        if (!docs[i].used) continue;
        Doc *d = &docs[i];
        char name[40];
        int act = i == ad, w = maxw, hot = inside(mouse_x - ed_hmx, mouse_y - ed_hmy, tx - x, 0, w, ED_TABS_H);
        strcpy(name, d->path[0] ? path_last(d->path) : "untitled");
        int room = (w - 24) / ED_CW;
        if (room < 1) room = 1;
        if ((int)strlen(name) > room) { name[room] = 0; if (room > 1) name[room - 1] = '~'; }
        c93_fill_rect(P_WIN, tx, y + (act ? 0 : 2), w - 1, ED_TABS_H - (act ? 0 : 3), act ? S_BG : hot ? N(4) : N(3));
        if (act) { c93_fill_rect(P_WIN, tx, y, w - 1, 2, K_PULSE); c93_fill_rect(P_WIN, tx + w - 1, y, 1, ED_TABS_H, N(1)); }
        c93_fill_rect(P_WIN, tx + 3, y + 4, 2, 5, lang_color(d->lang));
        ed_text(tx + 8, y + 3, act ? K_WHITE : N(11), name);
        if (d->modified) c93_fill_rect(P_WIN, tx + 9 + strlen(name) * ED_CW, y + 6, 3, 3, K_AMBER);
        if (act || hot)
        {
            int cx = tx + w - 10, c = ed_close_armed == i ? K_RED : N(10);
            c93_line(P_WIN, cx, y + 4, cx + 4, y + 8, c);
            c93_line(P_WIN, cx + 4, y + 4, cx, y + 8, c);
        }
        tab_x[ntab] = tx - x; tab_w[ntab] = w; tab_doc[ntab++] = i;
        tx += w;
    }
    /* the "+" tab */
    c93_fill_rect(P_WIN, tx + 1, y + 2, 11, 9, N(3));
    c93_fill_rect(P_WIN, tx + 4, y + 6, 5, 1, ACC(10));
    c93_fill_rect(P_WIN, tx + 6, y + 4, 1, 5, ACC(10));
    tab_x[ntab] = tx - x; tab_w[ntab] = 13; tab_doc[ntab] = -1;
}

static void ed_draw_tools(int x, int y, int cw)
{
    c93_fill_rect(P_WIN, x, y, cw, ED_TOOL_H, N(3));
    for (int t = 0; t < ED_TOOLS; t++)
    {
        int bx = x + 1 + t * 15;
        if (!tool_tips[t][0]) { c93_fill_rect(P_WIN, bx + 7, y + 3, 1, 8, N(5)); continue; }
        int en = tool_enabled(t), hot = en && ed_hover == t, on = t == 12 && ed_map;
        if (hot || on) bevel(P_WIN, bx, y + 1, 14, 12, hot ? K_HOT : N(5), N(8), N(1));
        ed_icon(t, bx + 2, y + 2, !en ? N(6) : t == 1 && cd()->modified ? K_AMBER : hot ? K_WHITE : N(13));
    }
    /* language pill */
    const char *ln = lang_names[cd()->lang];
    int pw = strlen(ln) * ED_CW + 12, px = x + cw - pw - 2;
    c93_fill_round_rect(P_WIN, px, y + 2, pw, 10, lang_color(cd()->lang), 4);
    ed_text(px + 6, y + 3, K_BLACK, ln);
}

static void ed_draw_map(int x, int y, int w, int h)
{
    Doc *d = cd();
    c93_fill_rect(P_WIN, x, y, w, h, S_GUT);
    int scale = nlines * 2 <= h ? 2 : 1, shown = nlines * scale <= h ? nlines : h;
    int v0 = d->top * shown / (nlines ? nlines : 1), v1 = (d->top + ed_rows) * shown / (nlines ? nlines : 1);
    if (v1 > shown) v1 = shown;
    if (scale == 2) { v0 = d->top * 2; v1 = (d->top + ed_rows) * 2; if (v1 > h) v1 = h; }
    c93_fill_rect(P_WIN, x, y + v0, w, (v1 > v0 ? v1 - v0 : 1) + (scale == 2 ? 0 : 1), S_CURL);
    c93_fill_rect(P_WIN, x, y + v0, 1, (v1 > v0 ? v1 - v0 : 1), ACC(9));
    int st = 0;
    for (int r = 0; r < (scale == 2 ? nlines : shown); r++)
    {
        int l = scale == 2 ? r : r * nlines / shown, ls = line_ofs[l], n = line_end(l) - ls;
        if (n > (w - 3) * 2) n = (w - 3) * 2;
        if (scale == 2 || nlines == shown) hl_line(WS_TEXT + ls, n, hcol, d->lang, &st);
        else { int s0 = 0; hl_line(WS_TEXT + ls, n, hcol, d->lang, &s0); }
        int c = 0, i = 0;
        while (i < n)
        {
            if (WS_TEXT[ls + i] == ' ' || WS_TEXT[ls + i] == '\t') { c = next_col(c, WS_TEXT[ls + i]); i++; continue; }
            int c0 = c, col = hcol[i];
            while (i < n && WS_TEXT[ls + i] != ' ' && WS_TEXT[ls + i] != '\t' && hcol[i] == col) { c++; i++; }
            if (c0 / 2 + 2 < w) c93_fill_rect(P_WIN, x + 2 + c0 / 2, y + r * scale, (c - c0 + 1) / 2, 1, col);
        }
    }
}

static void ed_draw_status(int x, int y, int cw)
{
    Doc *d = cd();
    char s[80], t[16];
    c93_fill_rect(P_WIN, x, y, cw, ED_STAT_H, N(2));
    c93_fill_rect(P_WIN, x, y, cw, 1, N(4));
    if (ed_hover >= 0 && ed_hover < ED_TOOLS) { ed_text(x + 4, y + 2, ACC(11), tool_tips[ed_hover]); }
    else
    {
        strcpy(s, "Ln ");
        fmt_int(t, line_of(d->cur) + 1, 1); strcat(s, t);
        strcat(s, ", Col ");
        fmt_int(t, vcol(d->cur) + 1, 1); strcat(s, t);
        if (has_sel()) { strcat(s, "   Sel "); fmt_int(t, sel_hi() - sel_lo(), 1); strcat(s, t); }
        ed_text(x + 4, y + 2, N(13), s);
    }
    /* right side: size, lines, line ends, charset */
    fmt_int(s, d->len, 1);
    strcat(s, " chars  ");
    fmt_int(t, nlines, 1); strcat(s, t);
    strcat(s, " lines  ");
    strcat(s, d->crlf ? "CRLF" : "LF");
    strcat(s, d->bom ? "  UTF-8 BOM" : "  ASCII");
    ed_text(x + cw - strlen(s) * ED_CW - 12, y + 2, N(10), s);       /* clear of the resize grip */
}

static void ed_draw_bar(int x, int y, int cw)
{
    static const char *labels[4] = { "", "Find", "Go to line", "Save as" };
    static const char *hints[4] = { "", "Enter next  Shift+Enter back  Esc close", "Enter go  Esc close", "Enter save  Esc cancel" };
    char t[24];
    c93_fill_rect(P_WIN, x, y, cw, ED_BAR_H, N(3));
    c93_fill_rect(P_WIN, x, y, cw, 1, ACC(7));
    ed_text(x + 4, y + 4, ACC(11), labels[ed_bar]);
    int ix = x + 4 + strlen(labels[ed_bar]) * ED_CW + 6, iw = ed_bar == 3 ? 180 : 120;
    well(P_WIN, ix, y + 2, iw, 11, S_BG);
    if (ed_fresh && ed_input[0]) c93_fill_rect(P_WIN, ix + 2, y + 3, strlen(ed_input) * ED_CW + 1, 9, S_SELB);
    ed_text(ix + 3, y + 4, K_WHITE, ed_input);
    if ((frame / 20) & 1) c93_fill_rect(P_WIN, ix + 3 + strlen(ed_input) * ED_CW, y + 3, 1, 9, K_SNAP);
    int hx = ix + iw + 8;
    if (ed_bar == 1 && find_text[0])
    {
        int n = ed_count();
        fmt_int(t, n, 1);
        strcat(t, n == 1 ? " match" : " matches");
        ed_text(hx, y + 4, n ? K_GREEN : K_RED, t);
        hx += strlen(t) * ED_CW + 10;
    }
    if (hx + (int)strlen(hints[ed_bar]) * ED_CW < x + cw) ed_text(hx, y + 4, N(9), hints[ed_bar]);
}

void reader_draw(Win *w, int x, int y, int cw, int ch)
{
    Doc *d = cd();
    char line[160], num[12];
    unsigned char lc[160], fl[160];

    ed_hmx = x; ed_hmy = y;
    el_tool_y = ED_TABS_H;
    el_text_y = ED_TABS_H + ED_TOOL_H + 1;
    el_stat_y = ch - ED_STAT_H;
    el_bar_y = el_stat_y - (ed_bar ? ED_BAR_H : 0);
    el_text_h = el_bar_y - el_text_y - 1;
    el_sb_x = cw - 6;
    el_map_x = ed_map ? el_sb_x - ED_MAP_W - 1 : el_sb_x;
    el_tw = el_map_x - 1;
    int digits = nlines >= 1000 ? 4 : nlines >= 100 ? 3 : 2;
    el_gw = digits * ED_CW + 7;

    ed_draw_tabs(x, y, cw);
    ed_draw_tools(x, y + el_tool_y, cw);

    int ty = y + el_text_y, th = el_text_h;
    bevel(P_WIN, x, ty, el_tw, th, S_BG, N(1), N(5));
    c93_fill_rect(P_WIN, x + 1, ty + 1, el_gw, th - 2, S_GUT);
    c93_fill_rect(P_WIN, x + el_gw, ty + 1, 1, th - 2, S_CURL);
    ed_rows = (th - 4) / ED_LH;
    ed_cols = (el_tw - el_gw - 8) / ED_CW;
    if (ed_rows < 1) ed_rows = 1;
    if (ed_cols < 1) ed_cols = 1;
    if (ed_cols > 150) ed_cols = 150;
    if (d->top > nlines - 1) d->top = nlines - 1;
    if (d->top < 0) d->top = 0;

    int lo = sel_lo(), hi = sel_hi(), cl = line_of(d->cur), st = ed_state_at(d->top);
    int other = -1, bpos = ed_bracket(&other), fn = ed_bar == 1 ? strlen(find_text) : 0;
    int tx0 = x + el_gw + 4, active = w == active_window();

    for (int r = 0; r < ed_rows; r++)
    {
        int l = d->top + r;
        if (l >= nlines) break;
        int ry = ty + 2 + r * ED_LH, ls = line_ofs[l], le = line_end(l), n = le - ls;
        if (l == cl) c93_fill_rect(P_WIN, x + el_gw + 1, ry - 1, el_tw - el_gw - 2, ED_LH, S_CURL);
        fmt_int(num, l + 1, 0);
        ed_text(x + el_gw - 3 - strlen(num) * ED_CW, ry, l == cl ? ACC(11) : S_LNUM, num);

        hl_line(WS_TEXT + ls, n, hcol, d->lang, &st);
        /* expand tabs into the visible cells, with flags: 1 selected, 2 find match, 4 bracket */
        int c = 0, k = 0, cells = 0, mend = -1;
        memset(fl, 0, ed_cols + 1);
        for (int i = 0; i < n && c < d->left + ed_cols; i++)
        {
            int p = ls + i, ch2 = WS_TEXT[p], nc = next_col(c, ch2), f = 0;
            if (fn && p >= mend && match_at(p, find_text, fn)) mend = p + fn;
            if (p < mend) f |= 2;
            if (p >= lo && p < hi) f |= 1;
            if (p == bpos || p == other) f |= 4;
            for (; c < nc; c++)
                if (c >= d->left && c < d->left + ed_cols)
                {
                    k = c - d->left;
                    line[k] = ch2 == '\t' ? ' ' : ch2 < 32 || ch2 > 126 ? '?' : (char)ch2;
                    lc[k] = i < ED_HL ? hcol[i] : S_TEXT;
                    fl[k] = (unsigned char)f;
                    cells = k + 1;
                }
        }
        if (le < d->len && le >= lo && le < hi && c >= d->left && c - d->left < ed_cols) { fl[c - d->left] = 1; line[c - d->left] = ' '; lc[c - d->left] = S_TEXT; if (c - d->left + 1 > cells) cells = c - d->left + 1; }
        /* backgrounds, then text in runs of one colour */
        for (k = 0; k < cells; )
        {
            int f = fl[k], e = k;
            while (e < cells && fl[e] == f) e++;
            if (f) c93_fill_rect(P_WIN, tx0 + k * ED_CW, ry - 1, (e - k) * ED_CW, ED_LH, f & 1 ? S_SELB : f & 2 ? S_FINDB : S_BRACKB);
            k = e;
        }
        for (k = 0; k < cells; )
        {
            int e = k, col = lc[k];
            while (e < cells && lc[e] == col) e++;
            char save = line[e];
            line[e] = 0;
            ed_text(tx0 + k * ED_CW, ry, col, line + k);
            line[e] = save;
            k = e;
        }
    }
    /* the caret */
    int cvc = vcol(d->cur) - d->left, crow = cl - d->top;
    if (active && crow >= 0 && crow < ed_rows && cvc >= 0 && cvc <= ed_cols && ((frame / 30) % 2 == 0 || now_ms - ed_type_ms < 600))
    {
        c93_fill_rect(P_WIN, tx0 + cvc * ED_CW - 1, ty + 1 + crow * ED_LH, 2, ED_LH, K_SNAP);
        c93_fill_rect(P_WIN, tx0 + cvc * ED_CW - 2, ty + 1 + crow * ED_LH, 4, 1, K_SNAP);
    }

    int sty, sth;
    scrollbar(x + el_sb_x, ty, th, nlines, ed_rows, d->top, &sty, &sth);
    if (ed_map) ed_draw_map(x + el_map_x, ty, ED_MAP_W, th);
    if (ed_bar) ed_draw_bar(x, y + el_bar_y, cw);
    ed_draw_status(x, y + el_stat_y, cw);
}

/* ================================================================ mouse */

static int ed_hit(int lx, int ly)
{
    Doc *d = cd();
    int r = (ly - el_text_y - 2) / ED_LH, l = d->top + (ly < el_text_y + 2 ? -1 : r);
    if (l < 0) l = 0;
    if (l >= nlines) return d->len;
    int col = (lx - el_gw - 4 + ED_CW / 2) / ED_CW + d->left;
    return pos_at(l, col < 0 ? 0 : col);
}

static void ed_tool(int t)
{
    switch (t)
    {
        case 0: ed_new(); break;
        case 1: ed_save(0); break;
        case 3: ed_undo(); break;
        case 4: ed_redo(); break;
        case 6: ed_copy(); del_sel(); break;
        case 7: ed_copy(); break;
        case 8: ed_paste(); break;
        case 10: ed_bar = 1; ed_fresh = 1; strcpy(ed_input, find_text); break;
        case 11: ed_bar = 2; ed_input[0] = 0; break;
        case 12: ed_map = !ed_map; break;
    }
    if (ad >= 0) ed_visible();
    win_dirty = 1;
}

static void ed_map_jump(int ly)
{
    int h = el_text_h, scale = nlines * 2 <= h ? 2 : 1, shown = nlines * scale <= h ? nlines : h;
    int r = ly - el_text_y, l = scale == 2 ? r / 2 : r * nlines / (shown ? shown : 1);
    cd()->top = l - ed_rows / 2;
    if (cd()->top > nlines - ed_rows) cd()->top = nlines - ed_rows;
    if (cd()->top < 0) cd()->top = 0;
}

int reader_click(Win *w, int lx, int ly, int dbl, int right)
{
    Doc *d = cd();
    (void)w;
    win_dirty = 1;
    if (ly < ED_TABS_H)
    {
        for (int i = 0; i <= ntab; i++)
            if (lx >= tab_x[i] && lx < tab_x[i] + tab_w[i])
            {
                if (tab_doc[i] < 0) ed_new();
                else if (right || lx >= tab_x[i] + tab_w[i] - 12) ed_close(tab_doc[i]);
                else ed_activate(tab_doc[i]);
            }
        return 0;
    }
    if (ly < el_text_y)
    {
        int cw = w->w - RAIL_W - 8, pw = strlen(lang_names[d->lang]) * ED_CW + 12;
        if (lx >= cw - pw - 2) { d->lang = (d->lang + 1) % L_COUNT; return 0; }
        int t = (lx - 1) / 15;
        if (t >= 0 && t < ED_TOOLS && tool_tips[t][0] && tool_enabled(t)) ed_tool(t);
        return 0;
    }
    if (ly >= el_bar_y) return 0;
    if (lx >= el_sb_x) { ed_drag = 2; app_drag(w, lx, ly); return 1; }
    if (ed_map && lx >= el_map_x) { ed_drag = 3; ed_map_jump(ly); return 1; }
    if (right)
    {
        static const char *items[8] = { "Cut", "Copy", "Paste", "-", "Select all", "Duplicate line", "-", "Find..." };
        popup_menu(mouse_x, mouse_y, items, 8, 200);
        return 0;
    }
    int p = ed_hit(lx, ly);
    if (dbl) ed_select_word(p);
    else { d->cur = p; if (!key_down(16)) d->anchor = p; }
    ed_want = -1;
    ed_drag = 1;
    return 1;
}

void reader_drag(Win *w, int lx, int ly)
{
    Doc *d = cd();
    (void)w;
    if (ed_drag == 1)
    {
        if (ly < el_text_y && d->top > 0) d->top--;
        if (ly > el_text_y + el_text_h && d->top < nlines - ed_rows) d->top++;
        d->cur = ed_hit(lx, ly);
    }
    else if (ed_drag == 2 && nlines > ed_rows)
    {
        int t = (ly - el_text_y) * (nlines - ed_rows) / (el_text_h > 1 ? el_text_h : 1);
        d->top = t < 0 ? 0 : t > nlines - ed_rows ? nlines - ed_rows : t;
    }
    else if (ed_drag == 3) ed_map_jump(ly);
    win_dirty = 1;
}

void reader_menu(int item)
{
    switch (item)
    {
        case 0: ed_copy(); del_sel(); break;
        case 1: ed_copy(); break;
        case 2: ed_paste(); break;
        case 4: ed_select_all(); break;
        case 5: ed_duplicate_line(); break;
        case 7: ed_tool(10); break;
    }
    win_dirty = 1;
}

/* ================================================================ keyboard */

static int rep(int k) { int h = ed_held[k]; return h == 1 || (h > 22 && (h - 22) % 3 == 0); }

/* US layout from key codes. shortcut: no other layouts or accents; upgrade by reading the typed-character
   buffer once a char above 255 no longer halts the machine (a recorded decision). */
static int key_char(int k, int sh)
{
    static const char digits_sh[] = ")!@#$%^&*(";
    if (k >= 'A' && k <= 'Z') return sh ? k : k + 32;
    if (k >= '0' && k <= '9') return sh ? digits_sh[k - '0'] : k;
    if (k >= 96 && k <= 105) return '0' + k - 96;
    switch (k)
    {
        case 32: return ' ';
        case 186: return sh ? ':' : ';';   case 187: return sh ? '+' : '=';   case 188: return sh ? '<' : ',';
        case 189: return sh ? '_' : '-';   case 190: return sh ? '>' : '.';   case 191: return sh ? '?' : '/';
        case 192: return sh ? '~' : '`';   case 219: return sh ? '{' : '[';   case 220: return sh ? '|' : '\\';
        case 221: return sh ? '}' : ']';   case 222: return sh ? '"' : '\'';  case 226: return sh ? '>' : '<';
        case 106: return '*'; case 107: return '+'; case 109: return '-'; case 110: return '.'; case 111: return '/';
    }
    return 0;
}

static void bar_key(int sh)
{
    int n = strlen(ed_input);
    if (key_pressed(C93_KEY_ESCAPE)) { ed_bar = 0; return; }
    if (rep(8) && n) { ed_input[n - 1] = 0; ed_fresh = 0; }
    if (key_pressed(13))
    {
        if (ed_bar == 1) { strcpy(find_text, ed_input); ed_find(sh ? -1 : 1); }
        else if (ed_bar == 2)
        {
            int l = atoi(ed_input);
            if (l < 1) l = 1;
            if (l > nlines) l = nlines;
            cd()->cur = cd()->anchor = line_ofs[l - 1];
            cd()->top = l - 1 - ed_rows / 2 > 0 ? l - 1 - ed_rows / 2 : 0;
            ed_bar = 0;
        }
        else if (ed_input[0]) { ed_bar = 0; ed_write(ed_input); }
        return;
    }
    for (int k = 32; k < 256; k++)
        if (rep(k) && n < 60)
        {
            int c = key_char(k, sh);
            if (!c || (ed_bar == 2 && !is_digit(c))) continue;
            if (ed_fresh) { n = 0; ed_fresh = 0; }
            ed_input[n++] = (char)c;
            ed_input[n] = 0;
        }
    if (ed_bar == 1) strcpy(find_text, ed_input);   /* matches light up while typing */
}

void reader_key(Win *w)
{
    Doc *d = cd();
    int sh = key_down(16), ctrl = key_down(17), alt = key_down(18), old = d->cur, moved = 0, typed = 0;
    (void)w;
    for (int k = 0; k < 256; k++) ed_held[k] = (unsigned char)(key_down(k) ? (ed_held[k] < 250 ? ed_held[k] + 1 : 240) : 0);

    if (ctrl)
    {
        if (key_pressed('S')) ed_save(sh);
        if (key_pressed('N')) ed_new();
        if (key_pressed('W')) ed_close(ad);
        if (key_pressed('F')) ed_tool(10);
        if (key_pressed('G')) ed_tool(11);
        if (key_pressed('M')) ed_tool(12);
        if (key_pressed('A')) ed_select_all();
        if (key_pressed('C')) ed_copy();
        if (key_pressed('X')) { ed_copy(); del_sel(); typed = 1; }
        if (rep('V')) { ed_paste(); typed = 1; }
        if (rep('Z')) { if (sh) ed_redo(); else ed_undo(); typed = 1; }
        if (rep('Y')) { ed_redo(); typed = 1; }
        if (rep('D')) { ed_duplicate_line(); typed = 1; }
        if (key_pressed(9))                              /* Ctrl+Tab: next tab, with Shift the one before */
        {
            int i = ad;
            for (int k = 1; k < ED_DOCS; k++)
            {
                int j = (ad + (sh ? -k : k) + ED_DOCS) % ED_DOCS;
                if (docs[j].used) { i = j; break; }
            }
            ed_activate(i);
        }
        d = cd();
        if (rep(37)) { d->cur = word_jump(d->cur, -1); moved = 1; }
        if (rep(39)) { d->cur = word_jump(d->cur, 1); moved = 1; }
        if (key_pressed(36)) { d->cur = 0; moved = 1; }
        if (key_pressed(35)) { d->cur = d->len; moved = 1; }
        if (rep(38) && d->top > 0) d->top--;
        if (rep(40) && d->top < nlines - 1) d->top++;
    }
    else if (ed_bar) bar_key(sh);
    else if (!alt)
    {
        int l = line_of(d->cur);
        if (key_pressed(C93_KEY_ESCAPE)) d->anchor = d->cur;
        if (rep(37)) { if (has_sel() && !sh) d->cur = sel_lo(); else if (d->cur > 0) d->cur--; moved = 1; ed_want = -1; }
        if (rep(39)) { if (has_sel() && !sh) d->cur = sel_hi(); else if (d->cur < d->len) d->cur++; moved = 1; ed_want = -1; }
        if (rep(38) || rep(40) || rep(33) || rep(34))
        {
            int dl = rep(38) ? -1 : rep(40) ? 1 : rep(33) ? -ed_rows : ed_rows, nl = l + dl;
            if (ed_want < 0) ed_want = vcol(d->cur);
            if (nl < 0) { nl = 0; d->cur = 0; }
            else if (nl >= nlines) { nl = nlines - 1; d->cur = d->len; }
            else d->cur = pos_at(nl, ed_want);
            if (dl == -ed_rows || dl == ed_rows) d->top += dl;
            moved = 1;
        }
        if (key_pressed(36))                             /* smart Home: the indent first, then the line start */
        {
            int ls = line_ofs[l], fi = ls;
            while (fi < line_end(l) && (WS_TEXT[fi] == ' ' || WS_TEXT[fi] == '\t')) fi++;
            d->cur = d->cur == fi ? ls : fi;
            moved = 1; ed_want = -1;
        }
        if (key_pressed(35)) { d->cur = line_end(l); moved = 1; ed_want = -1; }
        if (rep(8)) { ed_backspace(); typed = 1; }
        if (rep(46)) { if (!del_sel() && d->cur < d->len) ed_delete(d->cur, 1, 0); typed = 1; }
        if (rep(13)) { ed_newline(); typed = 1; }
        if (rep(9)) { ed_tab(sh); typed = 1; }
        if (key_pressed(114)) { if (!find_text[0]) ed_tool(10); else ed_find(sh ? -1 : 1); }   /* F3 */
        for (int k = 32; k < 256; k++)
            if (rep(k) && k != 46)
            {
                int c = key_char(k, sh);
                if (c) { char cc = (char)c; ed_put(&cc, 1); typed = 1; }
            }
    }
    d = cd();
    if (d->top > nlines - 1) d->top = nlines - 1;
    if (d->top < 0) d->top = 0;
    if (moved && !sh) d->anchor = d->cur;
    if (moved || typed) { ed_visible(); ed_type_ms = now_ms; win_dirty = 1; }
    if (d->cur != old) win_dirty = 1;
    for (int k = 0; k < 256; k++) if (ed_held[k] && key_pressed(k)) win_dirty = 1;
}

/* per frame while open: the caret blinks, toolbar hover */
void reader_tick(Win *w)
{
    if (frame % 30 == 0 && w == active_window()) win_dirty = 1;
    int lx = mouse_x - ed_hmx, ly = mouse_y - ed_hmy, h = -1;
    if (w == win_at(mouse_x, mouse_y) && ly >= el_tool_y && ly < el_text_y && lx >= 0) { h = (lx - 1) / 15; if (h >= ED_TOOLS || !tool_tips[h][0]) h = -1; }
    if (h != ed_hover) { ed_hover = h; win_dirty = 1; }
}

extern char __heap_start[];

Win *ed_window(int fromx, int fromy)
{
    if ((unsigned int)__heap_start > OS_IMAGE_END) { toast("Scribe: the OS image has grown into its memory", K_RED); return 0; }
    if (!reader_win || !reader_win->used || reader_win->app != APP_READER)
    {
        reader_win = new_window(APP_READER, "Scribe", 456, 214, fromx, fromy);
        if (!reader_win) return 0;
    }
    focus_window(reader_win);
    if (reader_win->folded) toggle_fold(reader_win);
    if (!ed_font[0])
    {
        ed_font[0] = 1; ed_font[1] = 5; ed_font[2] = 7; ed_font[3] = 5; ed_font[4] = 7;
        for (int i = 0; i < 96; i++) ed_font[6 + i] = 5;
        memcpy(ed_font + 6 + 96, gx_glyph5, 95 * 7);
        memcpy(ed_font + 6 + 96 + ('a' - 33) * 7, gx_lower5, 26 * 7);
        static const unsigned char braces[3][7] = { { 48, 64, 64, 128, 64, 64, 48 }, { 96, 16, 16, 8, 16, 16, 96 }, { 0, 0, 64, 168, 16, 0, 0 } };   /* the shared font has icons there */
        memcpy(ed_font + 6 + 96 + ('{' - 33) * 7, braces[0], 7);
        memcpy(ed_font + 6 + 96 + ('}' - 33) * 7, braces[1], 7);
        memcpy(ed_font + 6 + 96 + ('~' - 33) * 7, braces[2], 7);
    }
    if (ad < 0) ed_new();
    return reader_win;
}
