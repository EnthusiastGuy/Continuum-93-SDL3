/*
 * lua93 runtime - the guest half of the Continuum 93 Lua compiler (src/lua.cpp, docs/LUA.md).
 *
 * The compiler turns a .lua file into C that calls this file's functions, puts this file in front and builds it
 * with the machine's own C compiler. Values are 32-bit words: odd = integer (n * 2 + 1), 0 = nil, 2 = false,
 * 4 = true, anything else points at an object (string, table, function or upvalue box).
 *
 * Lua locals and temporaries live in a value stack, so the collector (mark and sweep) sees every live value. It
 * only runs at safe points the compiler places (function entry, loop ends), never inside an expression. Errors
 * cannot unwind the C stack (no longjmp on this machine): they set L_err, and generated code returns after every
 * call and at every loop end while it is set, back to main, which shows the message.
 */
#include <continuum.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>

typedef int V;
#define NIL     0
#define VFALSE  2
#define VTRUE   4
#define INT(n)  ((V)((n) * 2 + 1))
#define IV(v)   ((v) >> 1)
#define ISINT(v) ((v) & 1)
#define TRUTHY(v) (((v) & ~2) != 0)
#define BOOL(c) ((c) ? VTRUE : VFALSE)
#define ISOBJ(v) (!((v) & 1) && (v) > 4)
#define OTYPE(v) (((Obj *)(v))->type)
#define ISTYPE(v, t) (ISOBJ(v) && OTYPE(v) == (t))

enum { T_STR = 1, T_TAB, T_FUN, T_BOX };

typedef struct Obj { struct Obj *next; unsigned char type, mark, pad1, pad2; } Obj;
typedef struct Str { Obj h; int len; unsigned int hash; char s[4]; } Str;
typedef struct Node { V key, val; } Node;
typedef struct Tab { Obj h; Obj *gray; struct Tab *meta; V *arr; int acap; Node *node; int hcap; int hcount; } Tab;
typedef struct Clo Clo;
typedef int (*LFn)(V *R, int n, Clo *cl);
struct Clo { Obj h; Obj *gray; LFn fn; const char *name; int nup; V up[1]; };
typedef struct Box { Obj h; Obj *gray; V v; } Box;

#define BV(b)   (((Box *)(b))->v)
#define UP(c, i) (((Clo *)(c))->up[i])
#define SVAL(v) (((Str *)(v))->s)
#define SLEN(v) (((Str *)(v))->len)

V *L_stack, *L_top, *L_end;
int L_line, L_poll, L_err, L_gclock;
char L_msg[200];
Tab *L_G, *L_strlib;
V *L_K;
int L_nk;
V L_n_index, L_n_newindex, L_n_call, L_n_tostring;

V l_tonum(V v);
V l_index(V o, V k);

/* ================================================================ memory */

#define HEAP_END   0xD00000            /* the C stack (top 0xE00000) and video pages sit above */
#define HEAP_SPARE 0x10000             /* kept back so an out-of-memory error can still unwind */

char *mem_ptr, *mem_end;
void *mem_free[33];                    /* free blocks of 8..256 bytes, by size / 8 */
typedef struct Big { struct Big *next; int size; } Big;
Big *mem_big;                          /* larger free blocks (exact-size reuse: arrays grow by doubling) */
unsigned int gc_bytes, gc_limit;
Obj *gc_all, *gc_gray;

void l_error(const char *a, const char *b);

void *l_alloc(int size)
{
    size = (size + 7) & ~7;
    gc_bytes += size;
    if (gc_bytes > gc_limit) L_poll = 1;
    if (size <= 256)
    {
        void **p = (void **)mem_free[size >> 3];
        if (p) { mem_free[size >> 3] = *p; return p; }
    }
    else
    {
        Big **pp = &mem_big;
        for (Big *b = mem_big; b; pp = &b->next, b = b->next)
            if (b->size == size) { *pp = b->next; return b; }
    }
    if (mem_ptr + size > mem_end)
    {
        if (mem_end < (char *)HEAP_END) { mem_end = (char *)HEAP_END; l_error("out of memory", 0); }
        else { mem_ptr = mem_end - HEAP_SPARE; }      /* already unwinding: recycle the spare */
    }
    void *p = mem_ptr;
    mem_ptr += size;
    return p;
}

void l_free(void *p, int size)
{
    size = (size + 7) & ~7;
    gc_bytes -= size;
    if (size <= 256) { *(void **)p = mem_free[size >> 3]; mem_free[size >> 3] = p; return; }
    Big *b = (Big *)p;
    b->size = size;
    b->next = mem_big;
    mem_big = b;
}

/* ================================================================ errors */

static void l_cat(char *d, const char *s, int max) { int n = strlen(d); while (*s && n < max - 1) d[n++] = *s++; d[n] = 0; }

static void l_itoa(char *out, int v)
{
    char tmp[12];
    int n = 0, neg = v < 0;
    unsigned int u = neg ? (unsigned int)(-v) : (unsigned int)v;
    do { tmp[n++] = (char)('0' + u % 10); u /= 10; } while (u);
    int k = 0;
    if (neg) out[k++] = '-';
    while (n) out[k++] = tmp[--n];
    out[k] = 0;
}

void l_error(const char *a, const char *b)
{
    if (L_err) return;
    char num[12];
    L_err = 1;
    L_poll = 1;
    strcpy(L_msg, "line ");
    l_itoa(num, L_line);
    l_cat(L_msg, num, 200);
    l_cat(L_msg, ": ", 200);
    l_cat(L_msg, a, 200);
    if (b) l_cat(L_msg, b, 200);
}

const char *l_typename(V v)
{
    if (v == NIL) return "nil";
    if (v == VTRUE || v == VFALSE) return "boolean";
    if (ISINT(v)) return "number";
    switch (OTYPE(v)) { case T_STR: return "string"; case T_TAB: return "table"; case T_FUN: return "function"; }
    return "userdata";
}

static void l_type_error(const char *what, V v, const char *name)
{
    char m[100];
    strcpy(m, what);
    l_cat(m, " a ", 100);
    l_cat(m, l_typename(v), 100);
    l_cat(m, " value", 100);
    if (name) { l_cat(m, " (", 100); l_cat(m, name, 100); l_cat(m, ")", 100); }
    l_error(m, 0);
}

/* ================================================================ strings (all interned: equal strings are one object) */

Str **str_tab;
int str_size, str_count;

static unsigned int l_hash(const char *s, int n)
{
    unsigned int h = 2166136261u;
    for (int i = 0; i < n; i++) h = (h ^ (unsigned char)s[i]) * 16777619u;
    return h;
}

static void str_resize(int size)
{
    Str **t = (Str **)l_alloc(size * 4);
    memset(t, 0, size * 4);
    for (int i = 0; i < str_size; i++)
        for (Str *p = str_tab[i], *nx; p; p = nx)
        {
            nx = (Str *)p->h.next;
            p->h.next = (Obj *)t[p->hash & (size - 1)];
            t[p->hash & (size - 1)] = p;
        }
    if (str_tab) l_free(str_tab, str_size * 4);
    str_tab = t;
    str_size = size;
}

V l_newstr(const char *s, int n)
{
    unsigned int h = l_hash(s, n);
    for (Str *p = str_tab[h & (str_size - 1)]; p; p = (Str *)p->h.next)
        if (p->hash == h && p->len == n && !memcmp(p->s, s, n)) return (V)p;
    Str *p = (Str *)l_alloc(17 + n);
    p->h.type = T_STR;
    p->h.mark = 0;
    p->len = n;
    p->hash = h;
    memcpy(p->s, s, n);
    p->s[n] = 0;
    p->h.next = (Obj *)str_tab[h & (str_size - 1)];
    str_tab[h & (str_size - 1)] = p;
    if (++str_count > str_size) str_resize(str_size * 2);
    return (V)p;
}

V l_cstr(const char *s) { return l_newstr(s, strlen(s)); }

/* ================================================================ tables */

static void link_obj(Obj *o, int type) { o->type = (unsigned char)type; o->mark = 0; o->next = gc_all; gc_all = o; }

V l_newtab(int na, int nh)
{
    Tab *t = (Tab *)l_alloc(sizeof(Tab));
    link_obj(&t->h, T_TAB);
    t->meta = 0;
    t->acap = na;
    t->arr = 0;
    if (na) { t->arr = (V *)l_alloc(na * 4); memset(t->arr, 0, na * 4); }
    t->hcap = 0;
    t->hcount = 0;
    t->node = 0;
    if (nh)
    {
        int c = 4;
        while (c * 3 < nh * 4) c *= 2;
        t->hcap = c;
        t->node = (Node *)l_alloc(c * 8);
        memset(t->node, 0, c * 8);
    }
    return (V)t;
}

static unsigned int hkey(V k)
{
    unsigned int x = ISTYPE(k, T_STR) ? ((Str *)k)->hash : (unsigned int)k * 2654435761u;
    return x ^ (x >> 15);
}

static Node *tfind(Tab *t, V k)
{
    if (!t->hcap) return 0;
    unsigned int m = t->hcap - 1, i = hkey(k) & m;
    for (;;)
    {
        Node *n = &t->node[i];
        if (n->key == k) return n;
        if (n->key == NIL) return 0;
        i = (i + 1) & m;
    }
}

V l_rawget(Tab *t, V k)
{
    if (ISINT(k))
    {
        int i = IV(k);
        if (i >= 1 && i <= t->acap) return t->arr[i - 1];
    }
    Node *n = tfind(t, k);
    return n ? n->val : NIL;
}

static void node_put(Node *node, int cap, V k, V v)
{
    unsigned int m = cap - 1, i = hkey(k) & m;
    while (node[i].key != NIL) i = (i + 1) & m;
    node[i].key = k;
    node[i].val = v;
}

static void rehash(Tab *t)
{
    int live = 0;
    for (int i = 0; i < t->hcap; i++) live += t->node[i].val != NIL;
    int c = 4;
    while (c < (live + 1) * 2) c *= 2;
    Node *nn = (Node *)l_alloc(c * 8);
    memset(nn, 0, c * 8);
    int cnt = 0;
    for (int i = 0; i < t->hcap; i++)
        if (t->node[i].val != NIL) { node_put(nn, c, t->node[i].key, t->node[i].val); cnt++; }
    if (t->node) l_free(t->node, t->hcap * 8);
    t->node = nn;
    t->hcap = c;
    t->hcount = cnt;
}

static void grow_array(Tab *t)
{
    int c = t->acap ? t->acap * 2 : 4;
    V *a = (V *)l_alloc(c * 4);
    if (t->acap) memcpy(a, t->arr, t->acap * 4);
    memset(a + t->acap, 0, (c - t->acap) * 4);
    for (int i = t->acap + 1; i <= c && t->hcount; i++)      /* integer keys that now fit move over */
    {
        Node *n = tfind(t, INT(i));
        if (n && n->val != NIL) { a[i - 1] = n->val; n->val = NIL; }
    }
    if (t->arr) l_free(t->arr, t->acap * 4);
    t->arr = a;
    t->acap = c;
}

void l_rawset(Tab *t, V k, V v)
{
    if (ISINT(k))
    {
        int i = IV(k);
        if (i >= 1 && i <= t->acap) { t->arr[i - 1] = v; return; }
        if (i == t->acap + 1 && v != NIL) { grow_array(t); t->arr[i - 1] = v; return; }
    }
    else if (k == NIL) { l_error("table index is nil", 0); return; }
    Node *n = tfind(t, k);
    if (n) { n->val = v; return; }
    if (v == NIL) return;
    if ((t->hcount + 1) * 4 > t->hcap * 3) rehash(t);
    node_put(t->node, t->hcap, k, v);
    t->hcount++;
}

int l_tlen(Tab *t)
{
    int j = t->acap;
    if (j > 0 && t->arr[j - 1] == NIL)
    {
        int lo = 0, hi = j;
        while (hi - lo > 1)
        {
            int m = (lo + hi) / 2;
            if (t->arr[m - 1] == NIL) hi = m; else lo = m;
        }
        return lo;
    }
    while (t->hcount && l_rawget(t, INT(j + 1)) != NIL) j++;
    return j;
}

/* next(t, k): the array part in order, then the hash part */
int l_next(Tab *t, V k, V *out)
{
    int i = 0;
    if (k != NIL)
    {
        if (ISINT(k) && IV(k) >= 1 && IV(k) <= t->acap) i = IV(k);
        else
        {
            Node *n = tfind(t, k);
            if (!n) { l_error("invalid key to 'next'", 0); return 0; }
            i = t->acap + (int)(n - t->node) + 1;
        }
    }
    for (; i < t->acap; i++)
        if (t->arr[i] != NIL) { out[0] = INT(i + 1); out[1] = t->arr[i]; return 1; }
    for (i -= t->acap; i < t->hcap; i++)
        if (t->node[i].val != NIL) { out[0] = t->node[i].key; out[1] = t->node[i].val; return 1; }
    return 0;
}

/* ================================================================ functions and calls */

V l_closure(LFn fn, int nup, const char *name)
{
    Clo *c = (Clo *)l_alloc(24 + nup * 4);
    link_obj(&c->h, T_FUN);
    c->fn = fn;
    c->name = name;
    c->nup = nup;
    for (int i = 0; i < nup; i++) c->up[i] = NIL;
    return (V)c;
}

V l_box(V v)
{
    Box *b = (Box *)l_alloc(sizeof(Box));
    link_obj(&b->h, T_BOX);
    b->v = v;
    return (V)b;
}

/* fs[0] = function, fs[1..nargs] = arguments. Results go to fs[0..]; want < 0 keeps them all (returns the count),
   otherwise exactly `want` of them, padded with nil. */
int l_call(V *fs, int nargs, int want, const char *name)
{
    V f = fs[0];
    if (!ISTYPE(f, T_FUN))
    {
        V h = ISTYPE(f, T_TAB) && ((Tab *)f)->meta ? l_rawget(((Tab *)f)->meta, L_n_call) : NIL;
        if (ISTYPE(h, T_FUN))
        {
            for (int i = nargs; i >= 0; i--) fs[i + 1] = fs[i];
            fs[0] = h;
            nargs++;
            f = h;
        }
        else
        {
            l_type_error("attempt to call", f, name);
            for (int i = 0; i < want; i++) fs[i] = NIL;
            return want < 0 ? 0 : want;
        }
    }
    int n = ((Clo *)f)->fn(fs + 1, nargs, (Clo *)f);
    if (L_err) n = 0;
    if (want < 0) { for (int i = 0; i < n; i++) fs[i] = fs[i + 1]; return n; }
    for (int i = 0; i < want; i++) fs[i] = i < n ? fs[i + 1] : NIL;
    return want;
}

/* Calls a Lua value from inside the runtime (metamethods, sort's comparator): no collection meanwhile */
static V call2(V *scratch, V f, V a, V b, int nargs)
{
    V *s = scratch > L_top ? scratch : L_top;
    s[0] = f;
    s[1] = a;
    s[2] = b;
    L_gclock++;
    l_call(s, nargs, 1, 0);
    L_gclock--;
    return s[0];
}

void l_overflow(void) { l_error("stack overflow", 0); }

/* ================================================================ indexing */

static char L_keybuf[48];
static const char *l_keyname(V k)          /* "key 'name'" for an error message */
{
    strcpy(L_keybuf, "key '");
    l_cat(L_keybuf, SVAL(k), 44);
    l_cat(L_keybuf, "'", 48);
    return L_keybuf;
}

V l_index(V o, V k)
{
    for (int depth = 0; depth < 64; depth++)
    {
        if (ISTYPE(o, T_TAB))
        {
            Tab *t = (Tab *)o;
            V v = l_rawget(t, k);
            if (v != NIL || !t->meta) return v;
            V h = l_rawget(t->meta, L_n_index);
            if (h == NIL) return NIL;
            if (ISTYPE(h, T_FUN)) return call2(0, h, o, k, 2);
            o = h;
            continue;
        }
        if (ISTYPE(o, T_STR)) { o = (V)L_strlib; continue; }
        l_type_error("attempt to index", o, ISTYPE(k, T_STR) ? l_keyname(k) : 0);
        return NIL;
    }
    l_error("'__index' chain too long", 0);
    return NIL;
}

void l_setindex(V o, V k, V v)
{
    for (int depth = 0; depth < 64; depth++)
    {
        if (!ISTYPE(o, T_TAB)) { l_type_error("attempt to index", o, ISTYPE(k, T_STR) ? l_keyname(k) : 0); return; }
        Tab *t = (Tab *)o;
        if (t->meta)
        {
            V h = l_rawget(t->meta, L_n_newindex);
            if (h != NIL && l_rawget(t, k) == NIL)
            {
                if (ISTYPE(h, T_FUN))
                {
                    V *s = L_top;
                    s[0] = h; s[1] = o; s[2] = k; s[3] = v;
                    L_gclock++;
                    l_call(s, 3, 0, 0);
                    L_gclock--;
                    return;
                }
                o = h;
                continue;
            }
        }
        l_rawset(t, k, v);
        return;
    }
}

V l_getg(V k) { return l_rawget(L_G, k); }

void l_setlist(V t, int start, V *vals, int n) { for (int i = 0; i < n; i++) l_rawset((Tab *)t, INT(start + i), vals[i]); }

/* a numeric for's start, limit or step */
int l_forint(V v, const char *what)
{
    V x = l_tonum(v);
    if (x == NIL) { l_error("'for' needs a number as its ", what); return 0; }
    return IV(x);
}
void l_setg(V k, V v) { l_rawset(L_G, k, v); }

/* ================================================================ operators (fast integer paths are macros) */

V l_tonum(V v)
{
    if (ISINT(v)) return v;
    if (!ISTYPE(v, T_STR)) return NIL;
    const char *s = SVAL(v);
    int neg = 0, x = 0, any = 0;
    while (*s == ' ') s++;
    if (*s == '-') { neg = 1; s++; }
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X'))
        for (s += 2; isdigit(*s) || (tolower(*s) >= 'a' && tolower(*s) <= 'f'); s++, any = 1)
            x = x * 16 + (isdigit(*s) ? *s - '0' : tolower(*s) - 'a' + 10);
    else
        for (; isdigit(*s); s++, any = 1) x = x * 10 + *s - '0';
    while (*s == ' ') s++;
    if (!any || *s) return NIL;
    return INT(neg ? -x : x);
}

static int floordiv(int a, int b) { int q = a / b; if ((a % b != 0) && ((a < 0) != (b < 0))) q--; return q; }
static int floormod(int a, int b) { int r = a % b; if (r != 0 && ((r < 0) != (b < 0))) r += b; return r; }

V l_arith(int op, V a, V b)
{
    V x = l_tonum(a), y = l_tonum(b);
    if (x == NIL || y == NIL) { l_type_error("attempt to perform arithmetic on", x == NIL ? a : b, 0); return INT(0); }
    int p = IV(x), q = IV(y);
    switch (op)
    {
        case 0: return INT(p + q);
        case 1: return INT(p - q);
        case 2: return INT(p * q);
        case 3:
        case 4: if (!q) { l_error("attempt to divide by zero", 0); return INT(0); } return INT(floordiv(p, q));
        case 5: if (!q) { l_error("attempt to perform 'n%%0'", 0); return INT(0); } return INT(floormod(p, q));
        case 6: { int r = 1; if (q < 0) return INT(p == 1 ? 1 : 0); while (q--) r *= p; return INT(r); }
        case 7: return INT(p & q);
        case 8: return INT(p | q);
        case 9: return INT(p ^ q);
        case 10: return INT(q >= 31 ? 0 : p << q);
        case 11: return INT(q >= 31 ? (p < 0 ? -1 : 0) : p >> q);
        case 12: return INT(-p);
        case 13: return INT(~p);
    }
    return NIL;
}

V l_mul(V a, V b) { return (a & b & 1) ? INT(IV(a) * IV(b)) : l_arith(2, a, b); }
V l_div(V a, V b) { return (a & b & 1) && b != INT(0) ? INT(floordiv(IV(a), IV(b))) : l_arith(3, a, b); }
V l_mod(V a, V b) { return (a & b & 1) && b != INT(0) ? INT(floormod(IV(a), IV(b))) : l_arith(5, a, b); }

#define ADD(a, b)  (((a) & (b) & 1) ? (a) + (b) - 1 : l_arith(0, a, b))
#define SUB(a, b)  (((a) & (b) & 1) ? (a) - (b) + 1 : l_arith(1, a, b))
#define MUL(a, b)  l_mul(a, b)
#define DIV(a, b)  l_div(a, b)
#define IDIV(a, b) l_div(a, b)
#define MOD(a, b)  l_mod(a, b)
#define POW(a, b)  l_arith(6, a, b)
#define BAND(a, b) (((a) & (b) & 1) ? ((a) & (b)) : l_arith(7, a, b))
#define BOR(a, b)  (((a) & (b) & 1) ? ((a) | (b)) : l_arith(8, a, b))
#define BXOR(a, b) (((a) & (b) & 1) ? (((a) ^ (b)) | 1) : l_arith(9, a, b))
#define SHL(a, b)  l_arith(10, a, b)
#define SHR(a, b)  l_arith(11, a, b)
#define UNM(a)     (ISINT(a) ? 2 - (a) : l_arith(12, a, a))
#define BNOT(a)    (ISINT(a) ? ~(a) + 1 : l_arith(13, a, a))
#define NOT(a)     BOOL(!TRUTHY(a))
#define EQ(a, b)   BOOL((a) == (b))
#define NE(a, b)   BOOL((a) != (b))

static int strcmpv(V a, V b)
{
    int la = SLEN(a), lb = SLEN(b), c = memcmp(SVAL(a), SVAL(b), la < lb ? la : lb);
    return c ? c : la - lb;
}

int l_lt(V a, V b)
{
    if (a & b & 1) return a < b;
    if (ISTYPE(a, T_STR) && ISTYPE(b, T_STR)) return strcmpv(a, b) < 0;
    char m[80];
    strcpy(m, "attempt to compare ");
    l_cat(m, l_typename(a), 80);
    l_cat(m, " with ", 80);
    l_cat(m, l_typename(b), 80);
    l_error(m, 0);
    return 0;
}

int l_le(V a, V b)
{
    if (a & b & 1) return a <= b;
    if (ISTYPE(a, T_STR) && ISTYPE(b, T_STR)) return strcmpv(a, b) <= 0;
    return l_lt(a, b);
}

#define CLT(a, b) (((a) & (b) & 1) ? (a) < (b) : l_lt(a, b))
#define CLE(a, b) (((a) & (b) & 1) ? (a) <= (b) : l_le(a, b))
#define LT(a, b)  BOOL(CLT(a, b))
#define LE(a, b)  BOOL(CLE(a, b))

V l_len(V v)
{
    if (ISTYPE(v, T_STR)) return INT(SLEN(v));
    if (ISTYPE(v, T_TAB)) return INT(l_tlen((Tab *)v));
    l_type_error("attempt to get length of", v, 0);
    return INT(0);
}

/* Text form of a number or string (else 0); buf holds numbers */
static const char *l_text(V v, char *buf, int *len)
{
    if (ISINT(v)) { l_itoa(buf, IV(v)); *len = strlen(buf); return buf; }
    if (ISTYPE(v, T_STR)) { *len = SLEN(v); return SVAL(v); }
    return 0;
}

V l_concat(V a, V b)
{
    char ba[12], bb[12];
    int la, lb;
    const char *sa = l_text(a, ba, &la), *sb = l_text(b, bb, &lb);
    if (!sa || !sb) { l_type_error("attempt to concatenate", sa ? b : a, 0); return a; }
    if (!lb && ISTYPE(a, T_STR)) return a;
    if (!la && ISTYPE(b, T_STR)) return b;
    char small[256];
    char *buf = la + lb <= 256 ? small : (char *)l_alloc(la + lb);
    memcpy(buf, sa, la);
    memcpy(buf + la, sb, lb);
    V r = l_newstr(buf, la + lb);
    if (buf != small) l_free(buf, la + lb);
    return r;
}

/* ================================================================ the collector */

static void mark(V v)
{
    if (!ISOBJ(v)) return;
    Obj *o = (Obj *)v;
    if (o->mark) return;
    o->mark = 1;
    if (o->type != T_STR) { ((Tab *)o)->gray = gc_gray; gc_gray = o; }
}

static void free_obj(Obj *o)
{
    if (o->type == T_TAB)
    {
        Tab *t = (Tab *)o;
        if (t->arr) l_free(t->arr, t->acap * 4);
        if (t->node) l_free(t->node, t->hcap * 8);
        l_free(t, sizeof(Tab));
    }
    else if (o->type == T_FUN) l_free(o, 24 + ((Clo *)o)->nup * 4);
    else l_free(o, sizeof(Box));
}

void l_gc(void)
{
    L_poll = L_err;
    if (L_gclock) return;
    for (V *p = L_stack; p < L_top; p++) mark(*p);
    for (int i = 0; i < L_nk; i++) mark(L_K[i]);
    mark((V)L_G);
    mark((V)L_strlib);
    mark(L_n_index); mark(L_n_newindex); mark(L_n_call); mark(L_n_tostring);
    while (gc_gray)
    {
        Obj *o = gc_gray;
        gc_gray = ((Tab *)o)->gray;
        if (o->type == T_TAB)
        {
            Tab *t = (Tab *)o;
            if (t->meta) mark((V)t->meta);
            for (int i = 0; i < t->acap; i++) mark(t->arr[i]);
            for (int i = 0; i < t->hcap; i++) if (t->node[i].val != NIL) { mark(t->node[i].key); mark(t->node[i].val); }
        }
        else if (o->type == T_FUN) { Clo *c = (Clo *)o; for (int i = 0; i < c->nup; i++) mark(c->up[i]); }
        else mark(((Box *)o)->v);
    }
    for (int i = 0; i < str_size; i++)
    {
        Str **pp = &str_tab[i];
        while (*pp)
        {
            Str *s = *pp;
            if (s->h.mark) { s->h.mark = 0; pp = (Str **)&s->h.next; }
            else { *pp = (Str *)s->h.next; str_count--; l_free(s, 17 + s->len); }
        }
    }
    Obj **op = &gc_all;
    while (*op)
    {
        Obj *o = *op;
        if (o->mark) { o->mark = 0; op = &o->next; }
        else { *op = o->next; free_obj(o); }
    }
    /* dead keys stay in their tables (their values are nil): a later rehash drops them */
    gc_limit = gc_bytes * 2 > 0x40000 ? gc_bytes * 2 : 0x40000;
}

#define GCSTEP  if (L_poll) { if (L_err) { L_top = T0; return 0; } l_gc(); }
#define CHK     if (L_err) { L_top = T0; return 0; }

/* Function entry: frame of fs registers; extra slots start nil (the collector scans the whole frame) */
#define ENTER(fs) V *T0 = L_top; if (R + (fs) + 8 > L_end) { l_overflow(); return 0; } \
    { int i_ = nargs < 0 ? 0 : nargs; while (i_ < (fs)) R[i_++] = NIL; } L_top = R + (fs); GCSTEP

/* ================================================================ library helpers */

static int arg_int(V *R, int n, int i, int def)
{
    if (i >= n || R[i] == NIL) return def;
    V v = l_tonum(R[i]);
    if (v == NIL) { l_type_error("bad argument: number expected, got", R[i], 0); return def; }
    return IV(v);
}

static Tab *arg_tab(V *R, int n, int i)
{
    if (i < n && ISTYPE(R[i], T_TAB)) return (Tab *)R[i];
    l_type_error("bad argument: table expected, got", i < n ? R[i] : NIL, 0);
    return 0;
}

static V arg_str(V *R, int n, int i)
{
    if (i < n && ISTYPE(R[i], T_STR)) return R[i];
    if (i < n && ISINT(R[i])) { char b[12]; l_itoa(b, IV(R[i])); return l_cstr(b); }
    l_type_error("bad argument: string expected, got", i < n ? R[i] : NIL, 0);
    return l_cstr("");
}

void l_reg(Tab *t, const char *name, LFn fn) { l_rawset(t, l_cstr(name), l_closure(fn, 0, name)); }

V l_tostring(V v, V *scratch)
{
    char b[32];
    if (ISTYPE(v, T_STR)) return v;
    if (ISINT(v)) { l_itoa(b, IV(v)); return l_cstr(b); }
    if (v == NIL) return l_cstr("nil");
    if (v == VTRUE) return l_cstr("true");
    if (v == VFALSE) return l_cstr("false");
    if (ISTYPE(v, T_TAB) && ((Tab *)v)->meta)
    {
        V h = l_rawget(((Tab *)v)->meta, L_n_tostring);
        if (h != NIL) return call2(scratch, h, v, NIL, 1);
    }
    strcpy(b, l_typename(v));
    strcat(b, ": 0x");
    unsigned int a = (unsigned int)v;
    for (int i = 5; i >= 0; i--) { char d[2]; d[0] = "0123456789abcdef"[(a >> (i * 4)) & 15]; d[1] = 0; strcat(b, d); }
    return l_cstr(b);
}

/* ================================================================ screen output (print, errors) */

unsigned char *L_font, *L_bigfont;
int L_pages = 3, L_page, L_cx, L_cy;

static unsigned char *l_font(int big)
{
    if (!L_font)
    {
        L_font = (unsigned char *)l_alloc(2048);
        c93_load_font("fonts/ModernDOS 8x8.png", L_font);
    }
    if (big && !L_bigfont)
    {
        L_bigfont = (unsigned char *)l_alloc(6144);
        c93_load_font("fonts/ModernDOS-9x15.png", L_bigfont);   /* inside the guest file system: ../ is refused */
    }
    return big ? L_bigfont : L_font;
}

static int b_print(V *R, int n, Clo *cl)
{
    char line[200];
    line[0] = 0;
    for (int i = 0; i < n; i++)
    {
        if (i) l_cat(line, "    ", 200);
        V s = l_tostring(R[i], R + n);
        l_cat(line, SVAL(s), 200);
    }
    int page = L_pages - 1;
    if (L_cy > 260) { L_cy = 0; c93_clear(page, 0); }
    c93_text(page, l_font(0), 2, L_cy, 15, line, 476, C93_TEXT_OUTLINE, 1, 0xFF);
    L_cy += 10;
    return 0;
}

void l_report(void)
{
    if (!L_err) return;
    int page = L_pages - 1;
    unsigned char keys[32];
    c93_set_buffer_mode(0xFF);
    c93_set_color(page, 1, 20, 0, 0);
    c93_set_color(page, 2, 255, 80, 80);
    c93_set_color(page, 3, 255, 255, 255);
    c93_fill_rect(page, 20, 80, 440, 110, 1);
    c93_rect(page, 20, 80, 440, 110, 2);
    c93_text(page, l_font(0), 34, 92, 2, "LUA ERROR", 420, 0, 0, 0);
    c93_text(page, l_font(0), 34, 112, 3, L_msg, 412, C93_TEXT_WRAP, 0, 0);
    c93_text(page, l_font(0), 34, 172, 2, "Press Enter or Escape to return", 420, 0, 0, 0);
    c93_present(255);
    c93_wait_ms(300);
    for (;;)
    {
        c93_read_keys(keys);
        if (c93_key_down(keys, 13) || c93_key_down(keys, 27)) break;
    }
}

/* ================================================================ base library */

static int b_type(V *R, int n, Clo *cl) { R[0] = l_cstr(l_typename(n ? R[0] : NIL)); return 1; }
static int b_tostring(V *R, int n, Clo *cl) { R[0] = l_tostring(n ? R[0] : NIL, R + n); return 1; }
static int b_tonumber(V *R, int n, Clo *cl)
{
    if (n > 1 && R[1] != NIL && ISTYPE(R[0], T_STR))
    {
        int base = arg_int(R, n, 1, 10), x = 0, any = 0;
        const char *s = SVAL(R[0]);
        for (; *s; s++, any = 1)
        {
            int d = isdigit(*s) ? *s - '0' : isalpha(*s) ? tolower(*s) - 'a' + 10 : 99;
            if (d >= base) { R[0] = NIL; return 1; }
            x = x * base + d;
        }
        R[0] = any ? INT(x) : NIL;
        return 1;
    }
    R[0] = n ? l_tonum(R[0]) : NIL;
    return 1;
}
static int b_next(V *R, int n, Clo *cl)
{
    Tab *t = arg_tab(R, n, 0);
    if (!t) return 0;
    V out[2];
    if (!l_next(t, n > 1 ? R[1] : NIL, out)) { R[0] = NIL; return 1; }
    R[0] = out[0];
    R[1] = out[1];
    return 2;
}
static int b_pairs(V *R, int n, Clo *cl)
{
    if (!arg_tab(R, n, 0)) return 0;
    R[1] = R[0];
    R[0] = l_getg(l_cstr("next"));
    R[2] = NIL;
    return 3;
}
static int b_ipairs_it(V *R, int n, Clo *cl)
{
    int i = IV(R[1]) + 1;
    V v = ISTYPE(R[0], T_TAB) ? l_index(R[0], INT(i)) : NIL;
    if (v == NIL) { R[0] = NIL; return 1; }
    R[0] = INT(i);
    R[1] = v;
    return 2;
}
V L_ipairs_it;
static int b_ipairs(V *R, int n, Clo *cl)
{
    if (!arg_tab(R, n, 0)) return 0;
    R[1] = R[0];
    R[0] = L_ipairs_it;
    R[2] = INT(0);
    return 3;
}
static int b_select(V *R, int n, Clo *cl)
{
    if (n && ISTYPE(R[0], T_STR) && SVAL(R[0])[0] == '#') { R[0] = INT(n - 1); return 1; }
    int i = arg_int(R, n, 0, 1);
    if (i < 0) i = n + i; else if (i == 0) { l_error("bad argument to 'select'", 0); return 0; }
    if (i >= n) return 0;
    for (int k = 0; k < n - i; k++) R[k] = R[i + k];
    return n - i;
}
static int b_rawget(V *R, int n, Clo *cl) { Tab *t = arg_tab(R, n, 0); R[0] = t ? l_rawget(t, n > 1 ? R[1] : NIL) : NIL; return 1; }
static int b_rawset(V *R, int n, Clo *cl) { Tab *t = arg_tab(R, n, 0); if (t) l_rawset(t, n > 1 ? R[1] : NIL, n > 2 ? R[2] : NIL); return 1; }
static int b_rawequal(V *R, int n, Clo *cl) { R[0] = BOOL(n > 1 && R[0] == R[1]); return 1; }
static int b_rawlen(V *R, int n, Clo *cl) { R[0] = l_len(n ? R[0] : NIL); return 1; }
static int b_setmetatable(V *R, int n, Clo *cl)
{
    Tab *t = arg_tab(R, n, 0);
    if (t) t->meta = n > 1 && ISTYPE(R[1], T_TAB) ? (Tab *)R[1] : 0;
    return 1;
}
static int b_getmetatable(V *R, int n, Clo *cl)
{
    R[0] = n && ISTYPE(R[0], T_TAB) && ((Tab *)R[0])->meta ? (V)((Tab *)R[0])->meta : n && ISTYPE(R[0], T_STR) ? (V)L_strlib : NIL;
    return 1;
}
static int b_error(V *R, int n, Clo *cl)
{
    V s = n ? l_tostring(R[0], R + n) : l_cstr("error");
    l_error(SVAL(s), 0);
    return 0;
}
static int b_assert(V *R, int n, Clo *cl)
{
    if (n && TRUTHY(R[0])) return n;
    l_error(n > 1 && ISTYPE(R[1], T_STR) ? SVAL(R[1]) : "assertion failed!", 0);
    return 0;
}
/* collectgarbage(["collect" | "count"]): collecting here is safe, every live value is in the value stack */
static int b_collectgarbage(V *R, int n, Clo *cl)
{
    const char *opt = n && ISTYPE(R[0], T_STR) ? SVAL(R[0]) : "collect";
    if (!strcmp(opt, "count")) { R[0] = INT((int)(gc_bytes / 1024)); return 1; }
    V *top = L_top;
    if (L_top < R + n) L_top = R + n;
    l_gc();
    L_top = top;
    R[0] = INT(0);
    return 1;
}
static int b_unpack(V *R, int n, Clo *cl)
{
    Tab *t = arg_tab(R, n, 0);
    if (!t) return 0;
    int i = arg_int(R, n, 1, 1), j = n > 2 && R[2] != NIL ? arg_int(R, n, 2, 0) : l_tlen(t);
    if (j - i + 1 > 200) { l_error("too many results to unpack", 0); return 0; }
    if (R + (j - i + 1) + 8 > L_end) { l_overflow(); return 0; }
    int k = 0;
    for (; i <= j; i++) R[k++] = l_rawget(t, INT(i));
    return k;
}

/* ================================================================ math (integers only) */

unsigned int L_rand = 0x2545F491u;
static unsigned int l_rnd(void) { L_rand ^= L_rand << 13; L_rand ^= L_rand >> 17; L_rand ^= L_rand << 5; return L_rand; }

static int m_abs(V *R, int n, Clo *cl) { int x = arg_int(R, n, 0, 0); R[0] = INT(x < 0 ? -x : x); return 1; }
static int m_floor(V *R, int n, Clo *cl) { R[0] = INT(arg_int(R, n, 0, 0)); return 1; }
static int m_min(V *R, int n, Clo *cl)
{
    int m = arg_int(R, n, 0, 0);
    for (int i = 1; i < n; i++) { int x = arg_int(R, n, i, 0); if (x < m) m = x; }
    R[0] = INT(m);
    return 1;
}
static int m_max(V *R, int n, Clo *cl)
{
    int m = arg_int(R, n, 0, 0);
    for (int i = 1; i < n; i++) { int x = arg_int(R, n, i, 0); if (x > m) m = x; }
    R[0] = INT(m);
    return 1;
}
static int m_random(V *R, int n, Clo *cl)
{
    int lo = 1, hi = arg_int(R, n, 0, 0);
    if (n == 0) { R[0] = INT((int)(l_rnd() % 1000000)); return 1; }   /* shortcut: no floats, so random() is 0..999999 */
    if (n > 1) { lo = hi; hi = arg_int(R, n, 1, 0); }
    if (hi < lo) { l_error("bad argument to 'random' (interval is empty)", 0); return 0; }
    R[0] = INT(lo + (int)(l_rnd() % (unsigned int)(hi - lo + 1)));
    return 1;
}
static int m_randomseed(V *R, int n, Clo *cl) { L_rand = (unsigned int)arg_int(R, n, 0, (int)c93_millis()) | 1; return 0; }
static int m_sqrt(V *R, int n, Clo *cl)
{
    int x = arg_int(R, n, 0, 0), r = 0;
    while ((r + 1) * (r + 1) <= x) r++;
    R[0] = INT(r);
    return 1;
}
/* sin/cos of an angle in degrees, times 1024 */
static const short sin_tab[91] = {
    0, 18, 36, 54, 71, 89, 107, 125, 143, 160, 178, 195, 213, 230, 248, 265, 282, 299, 316, 333, 350, 367, 384, 400,
    416, 433, 449, 465, 481, 496, 512, 527, 543, 558, 573, 587, 602, 616, 630, 644, 658, 672, 685, 698, 711, 724, 737,
    749, 761, 773, 784, 796, 807, 818, 828, 839, 849, 859, 868, 878, 887, 896, 904, 912, 920, 928, 935, 943, 949, 956,
    962, 968, 974, 979, 984, 989, 994, 998, 1002, 1005, 1008, 1011, 1014, 1016, 1018, 1020, 1022, 1023, 1023, 1024, 1024
};
static int isin(int d)
{
    d %= 360;
    if (d < 0) d += 360;
    if (d <= 90) return sin_tab[d];
    if (d <= 180) return sin_tab[180 - d];
    if (d <= 270) return -sin_tab[d - 180];
    return -sin_tab[360 - d];
}
static int m_sin(V *R, int n, Clo *cl) { R[0] = INT(isin(arg_int(R, n, 0, 0))); return 1; }
static int m_cos(V *R, int n, Clo *cl) { R[0] = INT(isin(arg_int(R, n, 0, 0) + 90)); return 1; }

/* ================================================================ string */

static int s_len(V *R, int n, Clo *cl) { R[0] = INT(SLEN(arg_str(R, n, 0))); return 1; }
static int s_sub(V *R, int n, Clo *cl)
{
    V s = arg_str(R, n, 0);
    int len = SLEN(s), i = arg_int(R, n, 1, 1), j = arg_int(R, n, 2, -1);
    if (i < 0) i = len + i + 1;
    if (j < 0) j = len + j + 1;
    if (i < 1) i = 1;
    if (j > len) j = len;
    R[0] = i > j ? l_cstr("") : l_newstr(SVAL(s) + i - 1, j - i + 1);
    return 1;
}
static int s_case(V *R, int n, int up)
{
    V s = arg_str(R, n, 0);
    int len = SLEN(s);
    char *b = (char *)l_alloc(len + 1);
    for (int i = 0; i < len; i++) b[i] = (char)(up ? toupper(SVAL(s)[i]) : tolower(SVAL(s)[i]));
    R[0] = l_newstr(b, len);
    l_free(b, len + 1);
    return 1;
}
static int s_upper(V *R, int n, Clo *cl) { return s_case(R, n, 1); }
static int s_lower(V *R, int n, Clo *cl) { return s_case(R, n, 0); }
static int s_rep(V *R, int n, Clo *cl)
{
    V s = arg_str(R, n, 0);
    int k = arg_int(R, n, 1, 0), len = SLEN(s);
    if (k <= 0 || !len) { R[0] = l_cstr(""); return 1; }
    if (len * k > 65536) { l_error("resulting string too large", 0); return 0; }
    char *b = (char *)l_alloc(len * k);
    for (int i = 0; i < k; i++) memcpy(b + i * len, SVAL(s), len);
    R[0] = l_newstr(b, len * k);
    l_free(b, len * k);
    return 1;
}
static int s_reverse(V *R, int n, Clo *cl)
{
    V s = arg_str(R, n, 0);
    int len = SLEN(s);
    char *b = (char *)l_alloc(len + 1);
    for (int i = 0; i < len; i++) b[i] = SVAL(s)[len - 1 - i];
    R[0] = l_newstr(b, len);
    l_free(b, len + 1);
    return 1;
}
static int s_byte(V *R, int n, Clo *cl)
{
    V s = arg_str(R, n, 0);
    int len = SLEN(s), i = arg_int(R, n, 1, 1), j = arg_int(R, n, 2, i), k = 0;
    if (i < 0) i = len + i + 1;
    if (j < 0) j = len + j + 1;
    for (; i <= j && i <= len; i++) if (i >= 1) R[k++] = INT((unsigned char)SVAL(s)[i - 1]);
    return k;
}
static int s_char(V *R, int n, Clo *cl)
{
    char b[256];
    if (n > 256) n = 256;
    for (int i = 0; i < n; i++) b[i] = (char)arg_int(R, n, i, 0);
    R[0] = l_newstr(b, n);
    return 1;
}
static int s_find(V *R, int n, Clo *cl)                      /* shortcut: plain search only (no patterns) */
{
    V s = arg_str(R, n, 0), p = arg_str(R, n, 1);
    int len = SLEN(s), pl = SLEN(p), i = arg_int(R, n, 2, 1);
    if (i < 0) i = len + i + 1;
    if (i < 1) i = 1;
    for (; i - 1 + pl <= len; i++)
        if (!memcmp(SVAL(s) + i - 1, SVAL(p), pl)) { R[0] = INT(i); R[1] = INT(i + pl - 1); return 2; }
    R[0] = NIL;
    return 1;
}
/* format: %d %i %s %x %X %c %% with flags '-' '0' and a width */
static int s_format(V *R, int n, Clo *cl)
{
    V f = arg_str(R, n, 0);
    char out[512], num[40];
    int o = 0, a = 1;
    for (const char *p = SVAL(f); *p && o < 500; p++)
    {
        if (*p != '%') { out[o++] = *p; continue; }
        p++;
        if (*p == '%') { out[o++] = '%'; continue; }
        int left = 0, zero = 0, width = 0;
        for (; *p == '-' || *p == '0'; p++) { if (*p == '-') left = 1; else zero = 1; }
        for (; isdigit(*p); p++) width = width * 10 + *p - '0';
        const char *txt = num;
        int tl;
        if (*p == 'd' || *p == 'i') { l_itoa(num, arg_int(R, n, a++, 0)); }
        else if (*p == 'x' || *p == 'X')
        {
            unsigned int u = (unsigned int)arg_int(R, n, a++, 0);
            int k = 0;
            char tmp[12];
            do { tmp[k++] = (*p == 'x' ? "0123456789abcdef" : "0123456789ABCDEF")[u & 15]; u >>= 4; } while (u);
            for (int q = 0; q < k; q++) num[q] = tmp[k - 1 - q];
            num[k] = 0;
        }
        else if (*p == 'c') { num[0] = (char)arg_int(R, n, a++, 0); num[1] = 0; }
        else if (*p == 's') { V s = l_tostring(a < n ? R[a] : NIL, R + n); a++; txt = SVAL(s); zero = 0; }
        else { l_error("invalid conversion in format", 0); return 0; }
        tl = strlen(txt);
        if (!left)
        {
            if (zero && txt[0] == '-' && tl < width) { out[o++] = '-'; txt++; tl--; width--; }
            while (width > tl && o < 500) { out[o++] = zero ? '0' : ' '; width--; }
        }
        for (; *txt && o < 500; txt++) out[o++] = *txt;
        while (left && width > tl && o < 500) { out[o++] = ' '; width--; }
    }
    R[0] = l_newstr(out, o);
    return 1;
}

/* ================================================================ table */

static int t_insert(V *R, int n, Clo *cl)
{
    Tab *t = arg_tab(R, n, 0);
    if (!t) return 0;
    int len = l_tlen(t);
    if (n == 2) { l_rawset(t, INT(len + 1), R[1]); return 0; }
    int pos = arg_int(R, n, 1, len + 1);
    if (pos < 1 || pos > len + 1) { l_error("bad argument to 'insert' (position out of bounds)", 0); return 0; }
    for (int i = len; i >= pos; i--) l_rawset(t, INT(i + 1), l_rawget(t, INT(i)));
    l_rawset(t, INT(pos), n > 2 ? R[2] : NIL);
    return 0;
}
static int t_remove(V *R, int n, Clo *cl)
{
    Tab *t = arg_tab(R, n, 0);
    if (!t) return 0;
    int len = l_tlen(t), pos = arg_int(R, n, 1, len);
    if (!len && n < 2) { R[0] = NIL; return 1; }
    if (pos < 1 || pos > len + 1) { l_error("bad argument to 'remove' (position out of bounds)", 0); return 0; }
    V v = l_rawget(t, INT(pos));
    for (int i = pos; i < len; i++) l_rawset(t, INT(i), l_rawget(t, INT(i + 1)));
    if (pos <= len) l_rawset(t, INT(len), NIL);
    R[0] = v;
    return 1;
}
static int t_concat(V *R, int n, Clo *cl)
{
    Tab *t = arg_tab(R, n, 0);
    if (!t) return 0;
    V sep = n > 1 && R[1] != NIL ? arg_str(R, n, 1) : l_cstr("");
    int i = arg_int(R, n, 2, 1), j = n > 3 && R[3] != NIL ? arg_int(R, n, 3, 0) : l_tlen(t);
    V acc = l_cstr("");
    for (; i <= j && !L_err; i++)
    {
        acc = l_concat(acc, l_rawget(t, INT(i)));
        if (i < j) acc = l_concat(acc, sep);
    }
    R[0] = acc;
    return 1;
}
/* insertion sort for short runs, else merge sort through a scratch array; cmp is a Lua function or nil */
static int sort_less(V *scratch, V cmp, V a, V b)
{
    if (cmp == NIL) return CLT(a, b);
    return TRUTHY(call2(scratch, cmp, a, b, 2));
}
static int t_sort(V *R, int n, Clo *cl)
{
    Tab *t = arg_tab(R, n, 0);
    if (!t) return 0;
    V cmp = n > 1 ? R[1] : NIL, *scratch = R + n + 1;
    int len = l_tlen(t);
    if (len > t->acap) { l_error("table.sort: the table has holes", 0); return 0; }
    V *a = t->arr;
    V *tmp = (V *)l_alloc(len * 4 + 4);
    for (int w = 1; w < len && !L_err; w *= 2)
        for (int lo = 0; lo < len - w && !L_err; lo += 2 * w)
        {
            int mid = lo + w, hi = lo + 2 * w < len ? lo + 2 * w : len, i = lo, j = mid, k = lo;
            while (i < mid && j < hi && !L_err) tmp[k++] = sort_less(scratch, cmp, a[j], a[i]) ? a[j++] : a[i++];
            while (i < mid) tmp[k++] = a[i++];
            while (j < hi) tmp[k++] = a[j++];
            for (k = lo; k < hi; k++) a[k] = tmp[k];
        }
    l_free(tmp, len * 4 + 4);
    return 0;
}

/* ================================================================ the machine: video */

static int pg(V *R, int n, int i) { int p = arg_int(R, n, i, L_page); return p < 0 ? 0 : p; }

static int v_pages(V *R, int n, Clo *cl) { L_pages = arg_int(R, n, 0, 3); c93_set_video_pages(L_pages); return 0; }
static int v_target(V *R, int n, Clo *cl) { L_page = arg_int(R, n, 0, 0); return 0; }
static int v_layers(V *R, int n, Clo *cl) { c93_set_layers_visible(arg_int(R, n, 0, 255)); return 0; }
static int v_cls(V *R, int n, Clo *cl) { c93_clear(pg(R, n, 1), arg_int(R, n, 0, 0)); L_cy = 0; return 0; }
static int v_rect(V *R, int n, Clo *cl)
{
    int w = arg_int(R, n, 2, 0), h = arg_int(R, n, 3, 0);
    if (w > 0 && h > 0) c93_fill_rect(pg(R, n, 5), arg_int(R, n, 0, 0), arg_int(R, n, 1, 0), w, h, arg_int(R, n, 4, 0));
    return 0;
}
static int v_rectline(V *R, int n, Clo *cl)
{
    int w = arg_int(R, n, 2, 0), h = arg_int(R, n, 3, 0);
    if (w > 0 && h > 0) c93_rect(pg(R, n, 5), arg_int(R, n, 0, 0), arg_int(R, n, 1, 0), w, h, arg_int(R, n, 4, 0));
    return 0;
}
static int v_rrect(V *R, int n, Clo *cl)
{
    int w = arg_int(R, n, 2, 0), h = arg_int(R, n, 3, 0);
    if (w > 0 && h > 0)
        c93_fill_round_rect(pg(R, n, 6), arg_int(R, n, 0, 0), arg_int(R, n, 1, 0), w, h, arg_int(R, n, 5, 0), arg_int(R, n, 4, 2));
    return 0;
}
static int v_line(V *R, int n, Clo *cl)
{
    c93_line(pg(R, n, 5), arg_int(R, n, 0, 0), arg_int(R, n, 1, 0), arg_int(R, n, 2, 0), arg_int(R, n, 3, 0), arg_int(R, n, 4, 0));
    return 0;
}
static int v_pset(V *R, int n, Clo *cl)
{
    int x = arg_int(R, n, 0, 0), y = arg_int(R, n, 1, 0);
    if (x >= 0 && y >= 0 && x < 480 && y < 270) c93_plot(pg(R, n, 3), x, y, arg_int(R, n, 2, 0));
    return 0;
}
static int v_circ(V *R, int n, Clo *cl)
{
    int r = arg_int(R, n, 2, 0);
    if (r > 0) c93_ellipse(pg(R, n, 4), arg_int(R, n, 0, 0), arg_int(R, n, 1, 0), r, r, arg_int(R, n, 3, 0));
    return 0;
}
static int v_circfill(V *R, int n, Clo *cl)
{
    int r = arg_int(R, n, 2, 0);
    if (r > 0) c93_fill_ellipse(pg(R, n, 4), arg_int(R, n, 0, 0), arg_int(R, n, 1, 0), r, r, arg_int(R, n, 3, 0));
    return 0;
}
static int v_pal(V *R, int n, Clo *cl)
{
    int i = arg_int(R, n, 0, 0), r = arg_int(R, n, 1, 0), g = arg_int(R, n, 2, 0), b = arg_int(R, n, 3, 0);
    if (n > 4 && R[4] != NIL) c93_set_color(arg_int(R, n, 4, 0), i, r, g, b);
    else for (int p = 0; p < L_pages; p++) c93_set_color(p, i, r, g, b);
    return 0;
}
/* text(s, x, y, colour [, page [, big [, outline colour]]]) -> width */
static int v_text(V *R, int n, Clo *cl)
{
    V s = l_tostring(n ? R[0] : NIL, R + n);
    int oc = arg_int(R, n, 6, -1);
    int big = n > 5 && TRUTHY(R[5]);
    R[0] = INT(c93_text(pg(R, n, 4), l_font(big), arg_int(R, n, 1, 0), arg_int(R, n, 2, 0), arg_int(R, n, 3, 15), SVAL(s), 480,
                        oc >= 0 ? C93_TEXT_OUTLINE : 0, oc, 0xFF));
    return 1;
}
static int v_textwidth(V *R, int n, Clo *cl)
{
    V s = l_tostring(n ? R[0] : NIL, R + n);
    R[0] = INT(c93_text_width_font(l_font(n > 1 && TRUTHY(R[1])), SVAL(s)));
    return 1;
}
/* image(art, map): rows of characters (split at new lines or '|', blanks trimmed) -> w, h, pixels */
static int v_image(V *R, int n, Clo *cl)
{
    V art = arg_str(R, n, 0);
    Tab *map = n > 1 && ISTYPE(R[1], T_TAB) ? (Tab *)R[1] : 0;
    const char *s = SVAL(art);
    int w = 0, h = 0, len = SLEN(art);
    for (int i = 0; i <= len;)                                  /* measure */
    {
        int a = i;
        while (i < len && s[i] != '\n' && s[i] != '|') i++;
        int b = i;
        while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r')) a++;
        while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r')) b--;
        if (b > a) { h++; if (b - a > w) w = b - a; }
        i++;
    }
    if (w > 255 || h > 255) { l_error("image: at most 255 x 255", 0); return 0; }
    char *px = (char *)l_alloc(w * h + 2);
    memset(px, 0, w * h + 2);
    px[0] = (char)w;
    px[1] = (char)h;
    int row = 0;
    for (int i = 0; i <= len;)
    {
        int a = i;
        while (i < len && s[i] != '\n' && s[i] != '|') i++;
        int b = i;
        while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r')) a++;
        while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r')) b--;
        if (b > a)
        {
            for (int x = 0; x < b - a; x++)
            {
                char ch = s[a + x];
                V c = map ? l_rawget(map, l_newstr(&ch, 1)) : NIL;
                px[2 + row * w + x] = (char)(ISINT(c) ? IV(c) : 0);
            }
            row++;
        }
        i++;
    }
    R[0] = l_newstr(px, w * h + 2);
    l_free(px, w * h + 2);
    return 1;
}
/* draw(img, x, y [, page [, flip]]): colour 0 is see-through on pages above 0 */
unsigned char *L_flipbuf;                                    /* 64 KB, allocated at start */
static int v_draw(V *R, int n, Clo *cl)
{
    if (!n || !ISTYPE(R[0], T_STR) || SLEN(R[0]) < 2) { l_error("draw: not an image", 0); return 0; }
    const unsigned char *s = (const unsigned char *)SVAL(R[0]);
    int w = s[0], h = s[1], x = arg_int(R, n, 1, 0), y = arg_int(R, n, 2, 0);
    if (SLEN(R[0]) < w * h + 2 || x >= 480 || y >= 270 || x + w <= 0 || y + h <= 0) return 0;
    const unsigned char *px = s + 2;
    if (n > 4 && TRUTHY(R[4]))
    {
        for (int r = 0; r < h; r++)
            for (int c = 0; c < w; c++) L_flipbuf[r * w + c] = px[r * w + w - 1 - c];
        px = L_flipbuf;
    }
    c93_draw_sprite(px, pg(R, n, 3), x, y, w, h);
    return 0;
}

/* ================================================================ the machine: frames, input, sound, files */

unsigned char L_keys[32], L_prev[32];
unsigned char L_padraw[41];
unsigned int L_pad[4], L_padprev[4];                         /* bits: see pad_names */

static void read_pads(unsigned char *state) { asm("LD BCD, (QRS + 1)\nLD A, 0x14\nINT 0x02, A"); }

/* INT 2 / 0x14 gives 10 bytes per pad (as PRISMFALL reads them); the left stick also drives the d-pad */
static void l_pads(void)
{
    read_pads(L_padraw);
    for (int i = 0; i < 4; i++)
    {
        L_padprev[i] = L_pad[i];
        unsigned int v = 0;
        if ((L_padraw[0] >> i) & 1)
        {
            unsigned char *o = L_padraw + 1 + i * 10;
            v = o[0] | (unsigned int)(o[2] & 15) << 8;         /* d-pad U D L R, A B X Y; LB RB LT RT */
            if (o[2] & 16) v |= 1 << 12;                         /* start */
            if (o[2] & 32) v |= 1 << 13;                         /* back */
            if (o[7] > 200) v |= 1;                              /* stick: 0..255, centre ~127, up = larger */
            if (o[7] < 55) v |= 2;
            if (o[6] < 55) v |= 4;
            if (o[6] > 200) v |= 8;
        }
        L_pad[i] = v;
    }
}
unsigned int L_next_frame;
int L_frame, L_manual;

static int v_flip(V *R, int n, Clo *cl)
{
    if (!L_manual) { c93_set_buffer_mode(0); L_manual = 1; }
    c93_present(255);
    unsigned int now = c93_millis();
    if (!L_next_frame || (int)(now - L_next_frame) > 100) L_next_frame = now;
    L_next_frame += L_frame % 3 == 0 ? 16 : 17;                 /* 60 frames a second */
    while ((int)(L_next_frame - c93_millis()) > 0)
        ;
    L_frame++;
    memcpy(L_prev, L_keys, 32);
    c93_read_keys(L_keys);
    l_pads();
    return 0;
}

static const char *pad_names[14] = { "up", "down", "left", "right", "a", "b", "x", "y", "lb", "rb", "lt", "rt", "start", "back" };

/* btn(name [, pad]) / btnp(...): a button held / pressed this frame, on one pad (0..3) or any */
static int pad_query(V *R, int n, int pressed)
{
    V s = arg_str(R, n, 0);
    int b = -1, pad = arg_int(R, n, 1, -1);
    for (int i = 0; i < 14; i++) if (!strcmp(SVAL(s), pad_names[i])) b = i;
    if (b < 0) { l_error("btn: unknown button ", SVAL(s)); return 0; }
    unsigned int m = 0;
    for (int i = 0; i < 4; i++)
        if (pad < 0 || pad == i) m |= pressed ? L_pad[i] & ~L_padprev[i] : L_pad[i];
    R[0] = BOOL((m >> b) & 1);
    return 1;
}
static int i_btn(V *R, int n, Clo *cl) { return pad_query(R, n, 0); }
static int i_btnp(V *R, int n, Clo *cl) { return pad_query(R, n, 1); }
static int i_pads(V *R, int n, Clo *cl)
{
    int c = 0;
    for (int i = 0; i < 4; i++) c += (L_padraw[0] >> i) & 1;
    R[0] = INT(c);
    return 1;
}
static int i_key(V *R, int n, Clo *cl) { R[0] = BOOL(c93_key_down(L_keys, arg_int(R, n, 0, 0))); return 1; }
static int i_keyp(V *R, int n, Clo *cl)
{
    int k = arg_int(R, n, 0, 0);
    R[0] = BOOL(c93_key_down(L_keys, k) && !c93_key_down(L_prev, k));
    return 1;
}
static int i_mouse(V *R, int n, Clo *cl)
{
    int x, y, b = c93_read_mouse(&x, &y);
    R[0] = INT(x);
    R[1] = INT(y);
    R[2] = INT(b);
    return 3;
}
static int i_millis(V *R, int n, Clo *cl) { R[0] = INT((int)(c93_millis() & 0x3FFFFFFF)); return 1; }

/* IEEE-754 single bits of num/den without floats */
static unsigned int f32(int num, int den)
{
    unsigned int sign = 0;
    if (num == 0) return 0;
    if (num < 0) { sign = 0x80000000u; num = -num; }
    if (den < 0) { sign ^= 0x80000000u; den = -den; }
    unsigned int ip = (unsigned int)num / (unsigned int)den, r = (unsigned int)num % (unsigned int)den, m;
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
            for (int k = h; k < 23; k++) { r <<= 1; m = (m << 1) | (r >= (unsigned int)den); if (r >= (unsigned int)den) r -= den; }
        }
    }
    else
    {
        e = 0;
        do { e--; r <<= 1; } while (r < (unsigned int)den && e > -126);   /* first 1 bit of the fraction */
        r -= den;
        m = 1;
        for (int k = 0; k < 23; k++) { r <<= 1; m = (m << 1) | (r >= (unsigned int)den); if (r >= (unsigned int)den) r -= den; }
    }
    return sign | ((unsigned int)(e + 127) << 23) | (m & 0x7FFFFF);
}

unsigned char L_sound[128];
static int put_f(int at, int num, int den)
{
    unsigned int b = f32(num, den);
    L_sound[at] = (unsigned char)(b >> 24);
    L_sound[at + 1] = (unsigned char)(b >> 16);
    L_sound[at + 2] = (unsigned char)(b >> 8);
    L_sound[at + 3] = (unsigned char)b;
    return at + 4;
}
static void play_def(unsigned char *def) { asm("LD BCD, (QRS + 1)\nPLAY BCD"); }
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

/* sfx(wave, hz, sustain ms, decay ms, volume % [, slide Hz/s [, duty 0..1000 [, punch % [, attack ms]]]])
   waves (jsfxr, docs/SOUND.md): 0 sine, 3 square, 4 pulse, 5 triangle, 7 saw, 50 noise. Same encoding as PRISMFALL. */
static int a_sfx(V *R, int n, Clo *cl)
{
    int wave = arg_int(R, n, 0, 3), hz = arg_int(R, n, 1, 440), sus = arg_int(R, n, 2, 100), dec = arg_int(R, n, 3, 200);
    int vol = clampi(arg_int(R, n, 4, 20), 0, 100), slide = arg_int(R, n, 5, 0), duty = arg_int(R, n, 6, 0);
    int punch = clampi(arg_int(R, n, 7, 0), 0, 100), att = arg_int(R, n, 8, 0);
    if (vol <= 0) return 0;
    if (!(wave <= 21 || (wave >= 50 && wave <= 52))) wave = 3;
    int wpeak = wave == 1 ? 100 - clampi(duty, 0, 900) / 10 : 100;
    if (wave == 3 || wave == 4)
    {
        int h = wave == 3 ? 500 - clampi(duty, 0, 1000) / 2 : clampi(duty, 10, 990);
        wpeak = 50 + (500 - (h < 500 ? h : 1000 - h)) / 20;
    }
    int gain = vol * 1000000 / (2 * wpeak * (100 + 2 * punch));
    unsigned int flags = (1u << 15) | (1u << 14) | (1u << 13) | (1u << 12) | (1u << 11) | (1u << 10) | (1u << 9) | (1u << 5);
    L_sound[0] = (unsigned char)(flags >> 8);
    L_sound[1] = (unsigned char)flags;
    int at = 2;
    at = put_f(at, hz > 1 ? hz * 100 : 100, 100);
    at = put_f(at, sus, 1000);
    at = put_f(at, 2 * gain * 10000 / (20000 + gain), 10000);
    L_sound[at++] = (unsigned char)wave;
    at = put_f(at, att, 1000);
    at = put_f(at, dec, 1000);
    at = put_f(at, punch, 100);
    at = put_f(at, 20, 1);
    at = put_f(at, slide, 44100);
    at = put_f(at, 0, 1);
    at = put_f(at, 0, 1000);
    at = put_f(at, 0, 1000);
    at = put_f(at, 0, 1000);
    at = put_f(at, 0, 1000);
    at = put_f(at, duty, 1000);
    at = put_f(at, 0, 1);
    at = put_f(at, 1000, 1000);
    at = put_f(at, 0, 1);
    at = put_f(at, 0, 1);
    play_def(L_sound);
    return 0;
}

static int f_exists(V *R, int n, Clo *cl) { R[0] = BOOL(c93_file_exists(SVAL(arg_str(R, n, 0)))); return 1; }
static int f_read(V *R, int n, Clo *cl)
{
    V p = arg_str(R, n, 0);
    if (!c93_file_exists(SVAL(p))) { R[0] = NIL; return 1; }
    int len = (int)c93_file_size(SVAL(p));
    char *b = (char *)l_alloc(len + 1);
    c93_load_file(SVAL(p), b);
    R[0] = l_newstr(b, len);
    l_free(b, len + 1);
    return 1;
}
static int f_write(V *R, int n, Clo *cl)
{
    V p = arg_str(R, n, 0), s = arg_str(R, n, 1);
    c93_save_file(SVAL(p), SVAL(s), SLEN(s));
    return 0;
}

/* ================================================================ start-up */

static Tab *lib(const char *name)
{
    V t = l_newtab(0, 16);
    l_rawset(L_G, l_cstr(name), t);
    return (Tab *)t;
}

static void setk(Tab *t, const char *name, int v) { l_rawset(t, l_cstr(name), INT(v)); }

extern char __heap_start[];

void l_init(V *k, int nk)
{
    mem_ptr = (char *)(((unsigned int)__heap_start + 7) & ~7u);
    mem_end = (char *)HEAP_END - HEAP_SPARE;
    gc_limit = 0x40000;
    L_stack = (V *)l_alloc(32768 * 4);
    L_end = L_stack + 32768;
    memset(L_stack, 0, 32768 * 4);
    L_top = L_stack;
    str_resize(1024);
    L_K = k;
    L_nk = nk;
    L_G = (Tab *)l_newtab(0, 64);
    L_n_index = l_cstr("__index");
    L_n_newindex = l_cstr("__newindex");
    L_n_call = l_cstr("__call");
    L_n_tostring = l_cstr("__tostring");
    L_ipairs_it = l_closure(b_ipairs_it, 0, "ipairs iterator");
    l_rawset(L_G, l_cstr("_G"), (V)L_G);
    l_rawset(L_G, l_cstr("_VERSION"), l_cstr("Lua 5.4 (Continuum 93 integer subset)"));

    l_reg(L_G, "print", b_print);          l_reg(L_G, "type", b_type);
    l_reg(L_G, "tostring", b_tostring);    l_reg(L_G, "tonumber", b_tonumber);
    l_reg(L_G, "next", b_next);            l_reg(L_G, "pairs", b_pairs);
    l_reg(L_G, "ipairs", b_ipairs);        l_reg(L_G, "select", b_select);
    l_reg(L_G, "rawget", b_rawget);        l_reg(L_G, "rawset", b_rawset);
    l_reg(L_G, "rawequal", b_rawequal);    l_reg(L_G, "rawlen", b_rawlen);
    l_reg(L_G, "setmetatable", b_setmetatable);
    l_reg(L_G, "getmetatable", b_getmetatable);
    l_reg(L_G, "error", b_error);          l_reg(L_G, "assert", b_assert);
    l_reg(L_G, "unpack", b_unpack);        l_reg(L_G, "collectgarbage", b_collectgarbage);

    Tab *m = lib("math");
    l_reg(m, "abs", m_abs);       l_reg(m, "floor", m_floor);   l_reg(m, "ceil", m_floor);
    l_reg(m, "min", m_min);       l_reg(m, "max", m_max);       l_reg(m, "random", m_random);
    l_reg(m, "randomseed", m_randomseed);                       l_reg(m, "sqrt", m_sqrt);
    l_reg(m, "sin", m_sin);       l_reg(m, "cos", m_cos);       l_reg(m, "tointeger", m_floor);
    setk(m, "maxinteger", 0x3FFFFFFF);
    setk(m, "mininteger", -0x40000000);

    L_strlib = lib("string");
    l_reg(L_strlib, "len", s_len);     l_reg(L_strlib, "sub", s_sub);     l_reg(L_strlib, "upper", s_upper);
    l_reg(L_strlib, "lower", s_lower); l_reg(L_strlib, "rep", s_rep);     l_reg(L_strlib, "reverse", s_reverse);
    l_reg(L_strlib, "byte", s_byte);   l_reg(L_strlib, "char", s_char);   l_reg(L_strlib, "find", s_find);
    l_reg(L_strlib, "format", s_format);

    Tab *t = lib("table");
    l_reg(t, "insert", t_insert); l_reg(t, "remove", t_remove); l_reg(t, "concat", t_concat);
    l_reg(t, "sort", t_sort);     l_reg(t, "unpack", b_unpack);

    l_reg(L_G, "pages", v_pages);     l_reg(L_G, "target", v_target);   l_reg(L_G, "layers", v_layers);
    l_reg(L_G, "cls", v_cls);         l_reg(L_G, "rect", v_rect);       l_reg(L_G, "rectline", v_rectline);
    l_reg(L_G, "rrect", v_rrect);     l_reg(L_G, "line", v_line);       l_reg(L_G, "pset", v_pset);
    l_reg(L_G, "circ", v_circ);       l_reg(L_G, "circfill", v_circfill);
    l_reg(L_G, "pal", v_pal);         l_reg(L_G, "text", v_text);       l_reg(L_G, "textwidth", v_textwidth);
    l_reg(L_G, "image", v_image);     l_reg(L_G, "draw", v_draw);       l_reg(L_G, "flip", v_flip);
    l_reg(L_G, "key", i_key);         l_reg(L_G, "keyp", i_keyp);       l_reg(L_G, "mouse", i_mouse);
    l_reg(L_G, "millis", i_millis);   l_reg(L_G, "sfx", a_sfx);
    l_reg(L_G, "btn", i_btn);         l_reg(L_G, "btnp", i_btnp);       l_reg(L_G, "pads", i_pads);
    l_reg(L_G, "fileexists", f_exists);
    l_reg(L_G, "readfile", f_read);   l_reg(L_G, "writefile", f_write);

    Tab *kt = lib("keys");
    setk(kt, "left", 37);  setk(kt, "up", 38);     setk(kt, "right", 39);  setk(kt, "down", 40);
    setk(kt, "space", 32); setk(kt, "enter", 13);  setk(kt, "escape", 27); setk(kt, "tab", 9);
    setk(kt, "shift", 16); setk(kt, "ctrl", 17);   setk(kt, "backspace", 8);
    for (int c = 'A'; c <= 'Z'; c++) { char nm[2]; nm[0] = (char)(c + 32); nm[1] = 0; setk(kt, nm, c); }
    L_flipbuf = (unsigned char *)l_alloc(65536);
    c93_set_video_pages(3);                     /* every Lua program starts on the same screen: 3 clear pages */
    for (int p = 0; p < 3; p++) c93_clear(p, 0);
    c93_set_layers_visible(0xFF);
    c93_set_buffer_mode(0xFF);
    L_rand ^= c93_millis() * 2654435761u;
    c93_read_keys(L_keys);
    memcpy(L_prev, L_keys, 32);
    l_pads();
    l_pads();
}
