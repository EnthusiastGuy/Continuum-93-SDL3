// Continuum 93 Lua compiler (see lua.h). Not in the reference: a new build interrupt (INT 0 0xC3, D-46).
//
// Lexer -> parser (AST, with scopes and upvalues resolved) -> C generator. The C keeps every Lua local and
// temporary in the runtime's value stack (R[i]), so the collector sees them; values are tagged 32-bit words
// (luart.c). Locals that inner functions capture live in boxes (one per declaration, so loops get fresh ones).
// Calls are always statements that leave their result in a register, which keeps the collector's safe points
// (function entry, loop ends) clear of half-built C expressions.
#include "lua.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace c93 {
namespace {

struct LuaError { std::string msg; int line; };

// ------------------------------------------------------------------------------------------------ lexer

enum Tk { T_EOF, T_NAME, T_INT, T_STR, T_OP };

struct Token { Tk k = T_EOF; std::string s; long long i = 0; int line = 1; };

const char* const kKeywords[] = {"and", "break", "do", "else", "elseif", "end", "false", "for", "function", "goto", "if",
                                 "in", "local", "nil", "not", "or", "repeat", "return", "then", "true", "until", "while"};

struct Lexer {
    std::string_view src;
    size_t p = 0;
    int line = 1;

    [[noreturn]] void fail(const std::string& m) { throw LuaError{m, line}; }
    int peek(size_t o = 0) const { return p + o < src.size() ? (unsigned char)src[p + o] : -1; }

    // [[...]], [==[...]==]: returns false if not at a long bracket
    bool longBracket(std::string* out) {
        size_t q = p + 1;
        int level = 0;
        while (q < src.size() && src[q] == '=') { level++; q++; }
        if (q >= src.size() || src[q] != '[') return false;
        p = q + 1;
        if (peek() == '\r') p++;
        if (peek() == '\n') { p++; line++; }
        for (;;) {
            if (p >= src.size()) fail("unfinished long string or comment");
            if (src[p] == ']') {
                size_t r = p + 1;
                int l = 0;
                while (r < src.size() && src[r] == '=') { l++; r++; }
                if (l == level && r < src.size() && src[r] == ']') { p = r + 1; return true; }
            }
            if (src[p] == '\n') line++;
            if (out) *out += src[p];
            p++;
        }
    }

    static void utf8(std::string& s, unsigned c) {
        if (c < 0x80) s += char(c);
        else if (c < 0x800) { s += char(0xC0 | c >> 6); s += char(0x80 | (c & 63)); }
        else if (c < 0x10000) { s += char(0xE0 | c >> 12); s += char(0x80 | (c >> 6 & 63)); s += char(0x80 | (c & 63)); }
        else { s += char(0xF0 | c >> 18); s += char(0x80 | (c >> 12 & 63)); s += char(0x80 | (c >> 6 & 63)); s += char(0x80 | (c & 63)); }
    }

    Token next() {
        for (;;) {
            int c = peek();
            if (c == '\n') { line++; p++; continue; }
            if (c == ' ' || c == '\t' || c == '\r' || c == '\f' || c == '\v') { p++; continue; }
            if (c == '-' && peek(1) == '-') {
                p += 2;
                if (peek() == '[' && longBracket(nullptr)) continue;
                while (p < src.size() && src[p] != '\n') p++;
                continue;
            }
            break;
        }
        Token t;
        t.line = line;
        int c = peek();
        if (c < 0) return t;
        if (isalpha(c) || c == '_') {
            size_t b = p;
            while (p < src.size() && (isalnum((unsigned char)src[p]) || src[p] == '_')) p++;
            t.s = std::string(src.substr(b, p - b));
            t.k = T_NAME;
            for (const char* k : kKeywords) if (t.s == k) t.k = T_OP;
            return t;
        }
        if (isdigit(c) || (c == '.' && isdigit(peek(1)))) {
            size_t b = p;
            long long v = 0;
            if (c == '0' && (peek(1) == 'x' || peek(1) == 'X')) {
                p += 2;
                if (!isxdigit(peek())) fail("malformed number");
                while (isxdigit(peek())) { int d = peek(); v = v * 16 + (isdigit(d) ? d - '0' : (tolower(d) - 'a' + 10)); p++; if (v > 0xFFFFFFFFLL) fail("number too big"); }
            } else {
                while (isdigit(peek())) { v = v * 10 + (peek() - '0'); p++; if (v > 0xFFFFFFFFLL) fail("number too big"); }
            }
            if (peek() == '.' || peek() == 'e' || peek() == 'E' || isalpha(peek()))
                fail("this Lua has integers only: '" + std::string(src.substr(b, p - b + 1)) + "...'");
            t.k = T_INT;
            t.i = v;
            return t;
        }
        if (c == '"' || c == '\'') {
            p++;
            t.k = T_STR;
            for (;;) {
                int d = peek();
                if (d < 0 || d == '\n') fail("unfinished string");
                p++;
                if (d == c) break;
                if (d != '\\') { t.s += char(d); continue; }
                int e = peek();
                p++;
                switch (e) {
                    case 'n': t.s += '\n'; break;
                    case 't': t.s += '\t'; break;
                    case 'r': t.s += '\r'; break;
                    case 'a': t.s += '\a'; break;
                    case 'b': t.s += '\b'; break;
                    case 'f': t.s += '\f'; break;
                    case 'v': t.s += '\v'; break;
                    case '\\': t.s += '\\'; break;
                    case '"': t.s += '"'; break;
                    case '\'': t.s += '\''; break;
                    case '\n': t.s += '\n'; line++; break;
                    case 'x': {
                        int v = 0;
                        for (int k = 0; k < 2; k++) {
                            int h = peek();
                            if (!isxdigit(h)) fail("hexadecimal digit expected");
                            v = v * 16 + (isdigit(h) ? h - '0' : tolower(h) - 'a' + 10);
                            p++;
                        }
                        t.s += char(v);
                        break;
                    }
                    case 'z':
                        while (isspace(peek())) { if (peek() == '\n') line++; p++; }
                        break;
                    case 'u': {
                        if (peek() != '{') fail("missing '{' in \\u{xxxx}");
                        p++;
                        unsigned v = 0;
                        while (isxdigit(peek())) { int h = peek(); v = v * 16 + (isdigit(h) ? h - '0' : tolower(h) - 'a' + 10); p++; }
                        if (peek() != '}') fail("missing '}' in \\u{xxxx}");
                        p++;
                        utf8(t.s, v);
                        break;
                    }
                    default:
                        if (isdigit(e)) {
                            int v = e - '0';
                            for (int k = 0; k < 2 && isdigit(peek()); k++) v = v * 10 + (peek() - '0'), p++;
                            if (v > 255) fail("decimal escape too large");
                            t.s += char(v);
                        } else fail("invalid escape sequence");
                }
            }
            return t;
        }
        if (c == '[' && (peek(1) == '[' || peek(1) == '=')) {
            t.k = T_STR;
            if (longBracket(&t.s)) return t;
        }
        static const char* const ops[] = {"...", "..", "==", "~=", "<=", ">=", "//", "<<", ">>", "::", "+", "-", "*", "/", "%",
                                          "^", "#", "&", "~", "|", "<", ">", "=", "(", ")", "{", "}", "[", "]", ";", ":", ",", "."};
        for (const char* o : ops) {
            size_t n = strlen(o);
            if (src.substr(p, n) == o) { p += n; t.k = T_OP; t.s = o; return t; }
        }
        fail(std::string("unexpected symbol '") + char(c) + "'");
    }
};

// ------------------------------------------------------------------------------------------------ AST

struct Func;
struct Expr;
struct Stat;
using EP = Expr*;
using SP = Stat*;

struct Var { std::string name; bool captured = false; int reg = -1; };

enum class EK { Nil, True, False, Int, Str, Vararg, Function, Table, Bin, Un, And, Or, Local, Upval, Global, Index, Call, Method, Paren };

struct Expr {
    EK k;
    int line = 0;
    long long ival = 0;
    std::string s;                           // Str value, Global/Method name, operator
    EP a = nullptr, b = nullptr;             // operands; Index: object, key; Call: function; Method: object
    std::vector<EP> args;                    // call arguments
    std::vector<std::pair<EP, EP>> items;    // table constructor: key (null = positional), value
    Func* fn = nullptr;
    Var* var = nullptr;
    int up = -1;
};

struct Block { std::vector<SP> stats; };

enum class SK { Local, Assign, Call, Do, While, Repeat, If, NumFor, GenFor, LocalFunc, Return, Break };

struct Stat {
    SK k;
    int line = 0;
    std::vector<Var*> vars;
    std::vector<EP> lhs, exprs;
    EP e = nullptr;
    Block body;
    std::vector<std::pair<EP, Block>> arms;  // if / elseif
    Block els;
    Func* fn = nullptr;
};

struct UpDesc { std::string name; bool parentLocal; Var* var; int parentUp; };

struct Func {
    Func* parent = nullptr;
    std::string name;
    int line = 0, id = 0;
    std::vector<Var*> params;
    bool vararg = false;
    Block body;
    std::vector<UpDesc> ups;
};

// ------------------------------------------------------------------------------------------------ parser

struct Parser {
    Lexer lx;
    Token t, ahead;
    bool hasAhead = false;
    std::vector<std::unique_ptr<Expr>> exprs;
    std::vector<std::unique_ptr<Stat>> stats;
    std::vector<std::unique_ptr<Var>> vars;
    std::vector<std::unique_ptr<Func>> funcs;
    struct Scope { Func* f; std::vector<std::vector<Var*>> blocks; };
    std::vector<Scope> scopes;
    int loopDepth = 0;

    [[noreturn]] void fail(const std::string& m) { throw LuaError{m, t.line}; }
    void advance() { if (hasAhead) { t = ahead; hasAhead = false; } else t = lx.next(); }
    const Token& peekTok() { if (!hasAhead) { ahead = lx.next(); hasAhead = true; } return ahead; }
    bool is(const char* s) const { return t.k == T_OP && t.s == s; }
    bool accept(const char* s) { if (is(s)) { advance(); return true; } return false; }
    void expect(const char* s, const char* what = nullptr) {
        if (!accept(s)) fail(std::string("'") + s + "' expected" + (what ? std::string(" ") + what : "") + " near " + near());
    }
    std::string near() const { return t.k == T_EOF ? "<eof>" : "'" + (t.k == T_STR ? t.s.substr(0, 20) : t.k == T_INT ? std::to_string(t.i) : t.s) + "'"; }
    std::string name() {
        if (t.k != T_NAME) fail("name expected near " + near());
        std::string s = t.s;
        advance();
        return s;
    }

    EP mk(EK k, int line) { exprs.push_back(std::make_unique<Expr>()); EP e = exprs.back().get(); e->k = k; e->line = line; return e; }
    SP mks(SK k, int line) { stats.push_back(std::make_unique<Stat>()); SP s = stats.back().get(); s->k = k; s->line = line; return s; }
    Var* newVar(const std::string& n) { vars.push_back(std::make_unique<Var>()); vars.back()->name = n; return vars.back().get(); }
    void declare(Var* v) { scopes.back().blocks.back().push_back(v); }

    // ---- name resolution
    static Var* findLocal(Scope& s, const std::string& n) {
        for (auto b = s.blocks.rbegin(); b != s.blocks.rend(); ++b)
            for (auto v = b->rbegin(); v != b->rend(); ++v)
                if ((*v)->name == n) return *v;
        return nullptr;
    }
    int upIndex(int level, const std::string& n) {
        if (level == 0) return -1;
        Func* f = scopes[level].f;
        Var* v = findLocal(scopes[level - 1], n);
        int pu = -1;
        if (v) v->captured = true;
        else if ((pu = upIndex(level - 1, n)) < 0) return -1;
        for (size_t i = 0; i < f->ups.size(); i++)
            if (v ? f->ups[i].parentLocal && f->ups[i].var == v : !f->ups[i].parentLocal && f->ups[i].parentUp == pu) return int(i);
        f->ups.push_back({n, v != nullptr, v, pu});
        return int(f->ups.size() - 1);
    }
    EP resolve(const std::string& n, int line) {
        if (Var* v = findLocal(scopes.back(), n)) { EP e = mk(EK::Local, line); e->var = v; e->s = n; return e; }
        int u = upIndex(int(scopes.size()) - 1, n);
        if (u >= 0) { EP e = mk(EK::Upval, line); e->up = u; e->s = n; return e; }
        EP e = mk(EK::Global, line);
        e->s = n;
        return e;
    }

    // ---- expressions
    EP primary() {
        int line = t.line;
        if (t.k == T_NAME) return resolve(name(), line);
        if (accept("(")) {
            EP e = expr();
            expect(")");
            EP p = mk(EK::Paren, line);
            p->a = e;
            return p;
        }
        fail("unexpected symbol near " + near());
    }

    void callArgs(EP call) {
        if (t.k == T_STR) { EP s = mk(EK::Str, t.line); s->s = t.s; advance(); call->args.push_back(s); return; }
        if (is("{")) { call->args.push_back(table()); return; }
        expect("(", "for the call");
        if (!is(")")) do call->args.push_back(expr()); while (accept(","));
        expect(")");
    }

    EP suffixed() {
        EP e = primary();
        for (;;) {
            int line = t.line;
            if (accept(".")) {
                EP k = mk(EK::Str, line);
                k->s = name();
                EP ix = mk(EK::Index, line);
                ix->a = e;
                ix->b = k;
                e = ix;
            } else if (accept("[")) {
                EP ix = mk(EK::Index, line);
                ix->a = e;
                ix->b = expr();
                expect("]");
                e = ix;
            } else if (accept(":")) {
                EP m = mk(EK::Method, line);
                m->a = e;
                m->s = name();
                callArgs(m);
                e = m;
            } else if (is("(") || is("{") || t.k == T_STR) {
                EP c = mk(EK::Call, line);
                c->a = e;
                callArgs(c);
                e = c;
            } else return e;
        }
    }

    EP table() {
        EP tb = mk(EK::Table, t.line);
        expect("{");
        while (!is("}")) {
            if (is("[")) {
                advance();
                EP k = expr();
                expect("]");
                expect("=");
                tb->items.push_back({k, expr()});
            } else if (t.k == T_NAME && peekTok().k == T_OP && peekTok().s == "=") {
                EP k = mk(EK::Str, t.line);
                k->s = name();
                advance();
                tb->items.push_back({k, expr()});
            } else tb->items.push_back({nullptr, expr()});
            if (!accept(",") && !accept(";")) break;
        }
        expect("}", "to close the table");
        return tb;
    }

    EP simple() {
        int line = t.line;
        if (t.k == T_INT) {
            if (t.i > 0x3FFFFFFF + 1LL) fail("integer out of range (31-bit integers: -1073741824 .. 1073741823)");
            EP e = mk(EK::Int, line);
            e->ival = t.i;
            advance();
            return e;
        }
        if (t.k == T_STR) { EP e = mk(EK::Str, line); e->s = t.s; advance(); return e; }
        if (accept("nil")) return mk(EK::Nil, line);
        if (accept("true")) return mk(EK::True, line);
        if (accept("false")) return mk(EK::False, line);
        if (accept("...")) {
            if (!scopes.back().f->vararg) fail("cannot use '...' outside a vararg function");
            return mk(EK::Vararg, line);
        }
        if (is("{")) return table();
        if (accept("function")) { EP e = mk(EK::Function, line); e->fn = body(false, "anonymous function", line); return e; }
        return suffixed();
    }

    static int lprio(const std::string& o) {
        static const std::unordered_map<std::string, int> m = {{"or", 1}, {"and", 2}, {"<", 3}, {">", 3}, {"<=", 3}, {">=", 3},
            {"~=", 3}, {"==", 3}, {"|", 4}, {"~", 5}, {"&", 6}, {"<<", 7}, {">>", 7}, {"..", 9}, {"+", 10}, {"-", 10},
            {"*", 11}, {"/", 11}, {"//", 11}, {"%", 11}, {"^", 14}};
        auto i = m.find(o);
        return i == m.end() ? -1 : i->second;
    }
    static int rprio(const std::string& o) { return o == ".." ? 8 : o == "^" ? 13 : lprio(o); }

    EP sub(int limit) {
        EP e;
        int line = t.line;
        if (t.k == T_OP && (t.s == "not" || t.s == "-" || t.s == "#" || t.s == "~")) {
            std::string op = t.s;
            advance();
            EP a = sub(12);
            if (op == "-" && a->k == EK::Int) { a->ival = -a->ival; e = a; }
            else { e = mk(EK::Un, line); e->s = op; e->a = a; }
        } else e = simple();
        while (t.k == T_OP && lprio(t.s) > limit) {
            std::string op = t.s;
            line = t.line;
            advance();
            EP b = sub(rprio(op));
            EP n = mk(op == "and" ? EK::And : op == "or" ? EK::Or : EK::Bin, line);
            n->s = op;
            n->a = e;
            n->b = b;
            e = n;
        }
        return e;
    }
    EP expr() { return sub(0); }

    std::vector<EP> exprList() { std::vector<EP> v{expr()}; while (accept(",")) v.push_back(expr()); return v; }

    // ---- functions and blocks
    Func* body(bool method, const std::string& nm, int line) {
        funcs.push_back(std::make_unique<Func>());
        Func* f = funcs.back().get();
        f->parent = scopes.back().f;
        f->name = nm;
        f->line = line;
        f->id = int(funcs.size()) - 1;
        scopes.push_back({f, {{}}});
        int savedLoop = loopDepth;
        loopDepth = 0;
        if (method) { Var* v = newVar("self"); f->params.push_back(v); declare(v); }
        expect("(", "for the parameters");
        if (!is(")")) {
            do {
                if (accept("...")) { f->vararg = true; break; }
                Var* v = newVar(name());
                f->params.push_back(v);
                declare(v);
            } while (accept(","));
        }
        expect(")");
        block(f->body);
        expect("end", ("to close the function at line " + std::to_string(line)).c_str());
        loopDepth = savedLoop;
        scopes.pop_back();
        return f;
    }

    bool blockEnd() const { return t.k == T_EOF || (t.k == T_OP && (t.s == "end" || t.s == "else" || t.s == "elseif" || t.s == "until")); }

    void block(Block& b) {
        while (!blockEnd()) {
            if (is("return")) {
                SP s = mks(SK::Return, t.line);
                advance();
                if (!blockEnd() && !is(";")) s->exprs = exprList();
                accept(";");
                b.stats.push_back(s);
                if (!blockEnd()) fail("'end' expected after return near " + near());
                return;
            }
            if (SP s = statement()) b.stats.push_back(s);
        }
    }

    void scopedBlock(Block& b) {
        scopes.back().blocks.emplace_back();
        block(b);
        scopes.back().blocks.pop_back();
    }

    SP statement() {
        int line = t.line;
        if (accept(";")) return nullptr;
        if (accept("if")) {
            SP s = mks(SK::If, line);
            do {
                EP c = expr();
                expect("then");
                s->arms.push_back({c, Block{}});
                scopedBlock(s->arms.back().second);
            } while (accept("elseif"));
            if (accept("else")) scopedBlock(s->els);
            expect("end", ("to close 'if' at line " + std::to_string(line)).c_str());
            return s;
        }
        if (accept("while")) {
            SP s = mks(SK::While, line);
            s->e = expr();
            expect("do");
            loopDepth++;
            scopedBlock(s->body);
            loopDepth--;
            expect("end", ("to close 'while' at line " + std::to_string(line)).c_str());
            return s;
        }
        if (accept("do")) {
            SP s = mks(SK::Do, line);
            scopedBlock(s->body);
            expect("end", ("to close 'do' at line " + std::to_string(line)).c_str());
            return s;
        }
        if (accept("for")) {
            std::string n1 = name();
            if (accept("=")) {
                SP s = mks(SK::NumFor, line);
                s->exprs.push_back(expr());
                expect(",");
                s->exprs.push_back(expr());
                if (accept(",")) s->exprs.push_back(expr());
                expect("do");
                scopes.back().blocks.emplace_back();
                Var* v = newVar(n1);
                declare(v);
                s->vars.push_back(v);
                loopDepth++;
                block(s->body);
                loopDepth--;
                scopes.back().blocks.pop_back();
                expect("end", ("to close 'for' at line " + std::to_string(line)).c_str());
                return s;
            }
            SP s = mks(SK::GenFor, line);
            std::vector<std::string> names{n1};
            while (accept(",")) names.push_back(name());
            expect("in");
            s->exprs = exprList();
            expect("do");
            scopes.back().blocks.emplace_back();
            for (auto& n : names) { Var* v = newVar(n); declare(v); s->vars.push_back(v); }
            loopDepth++;
            block(s->body);
            loopDepth--;
            scopes.back().blocks.pop_back();
            expect("end", ("to close 'for' at line " + std::to_string(line)).c_str());
            return s;
        }
        if (accept("repeat")) {
            SP s = mks(SK::Repeat, line);
            scopes.back().blocks.emplace_back();
            loopDepth++;
            block(s->body);
            loopDepth--;
            expect("until", ("to close 'repeat' at line " + std::to_string(line)).c_str());
            s->e = expr();                                  // sees the body's locals
            scopes.back().blocks.pop_back();
            return s;
        }
        if (accept("function")) {
            std::string n = name(), full = n;
            EP target = resolve(n, line);
            bool method = false;
            while (is(".") || is(":")) {
                method = is(":");
                advance();
                EP k = mk(EK::Str, t.line);
                k->s = name();
                full += (method ? ":" : ".") + k->s;
                EP ix = mk(EK::Index, line);
                ix->a = target;
                ix->b = k;
                target = ix;
                if (method) break;
            }
            SP s = mks(SK::Assign, line);
            EP f = mk(EK::Function, line);
            f->fn = body(method, full, line);
            s->lhs.push_back(target);
            s->exprs.push_back(f);
            return s;
        }
        if (accept("local")) {
            if (accept("function")) {
                SP s = mks(SK::LocalFunc, line);
                Var* v = newVar(name());
                declare(v);                                 // visible in its own body (recursion)
                s->vars.push_back(v);
                s->fn = body(false, v->name, line);
                return s;
            }
            SP s = mks(SK::Local, line);
            std::vector<Var*> vs;
            do {
                vs.push_back(newVar(name()));
                if (accept("<")) {                          // <const> / <close>: accepted, not enforced
                    std::string a = name();
                    if (a != "const" && a != "close") fail("unknown attribute '" + a + "'");
                    expect(">");
                }
            } while (accept(","));
            if (accept("=")) s->exprs = exprList();
            for (Var* v : vs) declare(v);                   // after the values: "local x = x" reads the outer x
            s->vars = vs;
            return s;
        }
        if (accept("return")) fail("'return' must be the last statement of a block");
        if (accept("break")) {
            if (!loopDepth) fail("break outside a loop");
            return mks(SK::Break, line);
        }
        if (is("goto") || is("::")) fail("goto and labels are not supported");
        EP e = suffixed();
        if (is("=") || is(",")) {
            SP s = mks(SK::Assign, line);
            s->lhs.push_back(e);
            while (accept(",")) s->lhs.push_back(suffixed());
            expect("=");
            s->exprs = exprList();
            for (EP x : s->lhs)
                if (x->k != EK::Local && x->k != EK::Upval && x->k != EK::Global && x->k != EK::Index) fail("cannot assign to this expression");
            return s;
        }
        if (e->k != EK::Call && e->k != EK::Method) fail("syntax error near " + near());
        SP s = mks(SK::Call, line);
        s->e = e;
        return s;
    }

    Func* chunk() {
        funcs.push_back(std::make_unique<Func>());
        Func* f = funcs.back().get();
        f->name = "main chunk";
        f->vararg = true;
        scopes.push_back({f, {{}}});
        advance();
        block(f->body);
        if (t.k != T_EOF) fail("'<eof>' expected near " + near());
        return f;
    }
};

// ------------------------------------------------------------------------------------------------ C generator

std::string cstr(const std::string& s) {
    std::string o = "\"";
    for (unsigned char c : s) {
        if (c >= 32 && c < 127 && c != '"' && c != '\\' && c != '?') o += char(c);
        else { char b[8]; snprintf(b, sizeof b, "\\%03o", c); o += b; }
    }
    return o + "\"";
}

bool hasCall(EP e) {
    if (!e) return false;
    switch (e->k) {
        case EK::Call: case EK::Method: return true;
        case EK::Table:
            for (auto& it : e->items) if (hasCall(it.first) || hasCall(it.second)) return true;
            return false;
        default: return hasCall(e->a) || hasCall(e->b);
    }
}

bool isMulti(EP e) { return e->k == EK::Call || e->k == EK::Method || e->k == EK::Vararg; }

struct Val { std::string c; bool simple = false; bool konst = false; };

struct Gen {
    std::string protos, code;
    std::unordered_map<std::string, int> kmap;
    std::vector<std::string> kstr;
    // per function
    Func* f = nullptr;
    std::string* out = nullptr;
    int freereg = 0, maxreg = 0, nactive = 0, ind = 1, tmp = 0, lastLine = -1;

    void emit(const std::string& s) { out->append(size_t(ind) * 4, ' '); *out += s; *out += '\n'; }
    static std::string R(int r) { return "R[" + std::to_string(r) + "]"; }
    int alloc() { int r = freereg++; if (freereg > maxreg) maxreg = freereg; return r; }
    void reserve(int top) { if (freereg < top) freereg = top; if (freereg > maxreg) maxreg = freereg; }
    std::string K(const std::string& s) {
        auto it = kmap.find(s);
        if (it != kmap.end()) return "K[" + std::to_string(it->second) + "]";
        kmap[s] = int(kstr.size());
        kstr.push_back(s);
        return "K[" + std::to_string(kstr.size() - 1) + "]";
    }
    std::string simple(const Val& v) {
        if (v.simple) return v.c;
        int r = alloc();
        emit(R(r) + " = " + v.c + ";");
        return R(r);
    }
    Val spill(const Val& v) { return v.konst ? v : Val{simple(v), true}; }
    std::string newC(const char* p) { return p + std::to_string(++tmp); }

    static std::string callName(EP c) {
        EP fn = c->k == EK::Method ? nullptr : c->a;
        if (c->k == EK::Method) return "method '" + c->s + "'";
        switch (fn->k) {
            case EK::Global: return "global '" + fn->s + "'";
            case EK::Local: return "local '" + fn->s + "'";
            case EK::Upval: return "upvalue '" + fn->s + "'";
            case EK::Index: if (fn->b->k == EK::Str) return "field '" + fn->b->s + "'"; break;
            default: break;
        }
        return "";
    }

    // ---- calls: function at R[base], arguments after; want < 0 returns the C name of the result count
    std::string call(EP c, int base, int want) {
        reserve(base + 1);
        int first = base + 1;
        if (c->k == EK::Method) {
            reserve(base + 2);
            Val o = ex(c->a);
            emit(R(base + 1) + " = " + o.c + ";");
            emit(R(base) + " = l_index(" + R(base + 1) + ", " + K(c->s) + ");");
            first = base + 2;
        } else {
            Val fv = ex(c->a);
            emit(R(base) + " = " + fv.c + ";");
        }
        std::string nargs = std::to_string(first - base - 1 + int(c->args.size()));
        for (size_t i = 0; i < c->args.size(); i++) {
            int slot = first + int(i);
            reserve(slot + 1);
            EP a = c->args[i];
            if (i + 1 == c->args.size() && isMulti(a)) {
                std::string n = multi(a, slot);
                nargs = "(" + std::to_string(slot - base - 1) + " + " + n + ")";
            } else store(a, slot);
            freereg = slot + 1;
        }
        std::string nm = callName(c);
        std::string cnt;
        std::string callc = "l_call(R + " + std::to_string(base) + ", " + nargs + ", " + std::to_string(want) + ", " + (nm.empty() ? "0" : cstr(nm)) + ")";
        if (want < 0) { cnt = newC("n"); emit("int " + cnt + " = " + callc + ";"); }
        else emit(callc + ";");
        emit("CHK");
        lastLine = -1;
        freereg = base + (want > 0 ? want : 0);
        return cnt;
    }

    // all values of a call or ... from R[base] on; returns the C name of their count
    std::string multi(EP e, int base) {
        if (e->k == EK::Vararg) {
            std::string n = newC("n");
            emit("int " + n + " = NVA;");
            emit("{ int i_; for (i_ = 0; i_ < NVA; i_++) R[" + std::to_string(base) + " + i_] = VA[i_]; }");
            reserve(base + 1);
            return n;
        }
        return call(e, base, -1);
    }

    // value of e into R[r]; a call goes straight to r only when every register above r is scratch
    void store(EP e, int r, bool above_free = true) {
        if ((e->k == EK::Call || e->k == EK::Method) && !above_free) {
            int t = alloc();
            call(e, t, 1);
            emit(R(r) + " = " + R(t) + ";");
            return;
        }
        if (e->k == EK::Call || e->k == EK::Method) {
            int save = freereg;
            reserve(r + 1);
            freereg = r;
            call(e, r, 1);
            freereg = save > r + 1 ? save : r + 1;
            return;
        }
        Val v = ex(e);
        if (v.c != R(r)) emit(R(r) + " = " + v.c + ";");
    }

    static const char* macro(const std::string& op) {
        static const std::unordered_map<std::string, const char*> m = {{"+", "ADD"}, {"-", "SUB"}, {"&", "BAND"}, {"|", "BOR"},
            {"~", "BXOR"}, {"<", "LT"}, {"<=", "LE"}, {">", "LT"}, {">=", "LE"}};
        auto i = m.find(op);
        return i == m.end() ? nullptr : i->second;
    }
    static const char* func(const std::string& op) {
        static const std::unordered_map<std::string, const char*> m = {{"*", "l_mul"}, {"/", "l_div"}, {"//", "l_div"},
            {"%", "l_mod"}, {"..", "l_concat"}};
        auto i = m.find(op);
        return i == m.end() ? nullptr : i->second;
    }

    // ---- expressions (one value)
    Val ex(EP e) {
        switch (e->k) {
            case EK::Nil: return {"0", true, true};
            case EK::True: return {"4", true, true};
            case EK::False: return {"2", true, true};
            case EK::Int:
                if (e->ival > 0x3FFFFFFF || e->ival < -0x40000000) throw LuaError{"integer out of range (31-bit integers: -1073741824 .. 1073741823)", e->line};
                return {std::to_string(e->ival * 2 + 1), true, true};
            case EK::Str: return {K(e->s), true, true};
            case EK::Vararg: return {"(NVA > 0 ? VA[0] : 0)", false};
            case EK::Paren: return ex(e->a);
            case EK::Local: return {e->var->captured ? "BV(" + R(e->var->reg) + ")" : R(e->var->reg), true};
            case EK::Upval: return {"BV(UP(cl, " + std::to_string(e->up) + "))", true};
            case EK::Global: return {"l_getg(" + K(e->s) + ")", false};
            case EK::Index: {
                Val o = ex(e->a);
                if (hasCall(e->b)) o = spill(o);
                Val k = ex(e->b);
                return {"l_index(" + o.c + ", " + k.c + ")", false};
            }
            case EK::Call: case EK::Method: {
                int r = alloc();
                call(e, r, 1);
                freereg = r + 1;
                return {R(r), true};
            }
            case EK::Function: return {closure(e->fn), true};
            case EK::Table: return {table(e), true};
            case EK::And: case EK::Or: {
                int r = alloc();
                store(e->a, r);
                emit(std::string("if (") + (e->k == EK::And ? "" : "!") + "TRUTHY(" + R(r) + ")) {");
                ind++;
                int save = freereg;
                store(e->b, r);
                freereg = save;
                ind--;
                emit("}");
                return {R(r), true};
            }
            case EK::Un: {
                Val a = ex(e->a);
                if (e->s == "not") return {"NOT(" + a.c + ")", false};
                if (e->s == "#") return {"l_len(" + a.c + ")", false};
                return {std::string(e->s == "-" ? "UNM(" : "BNOT(") + simple(a) + ")", false};
            }
            case EK::Bin: {
                Val a = ex(e->a);
                if (hasCall(e->b)) a = spill(a);
                Val b = ex(e->b);
                const std::string& op = e->s;
                if (op == "==") return {"EQ(" + a.c + ", " + b.c + ")", false};
                if (op == "~=") return {"NE(" + a.c + ", " + b.c + ")", false};
                if (op == "^") return {"POW(" + a.c + ", " + b.c + ")", false};
                if (op == "<<") return {"SHL(" + a.c + ", " + b.c + ")", false};
                if (op == ">>") return {"SHR(" + a.c + ", " + b.c + ")", false};
                if (const char* fn = func(op)) return {std::string(fn) + "(" + a.c + ", " + b.c + ")", false};
                const char* m = macro(op);
                std::string x = simple(a), y = simple(b);
                if (op == ">" || op == ">=") std::swap(x, y);
                return {std::string(m) + "(" + x + ", " + y + ")", false};
            }
        }
        return {"0", true, true};
    }

    // ---- conditions: a C truth value
    std::string cond(EP e) {
        switch (e->k) {
            case EK::True: return "1";
            case EK::False: case EK::Nil: return "0";
            case EK::Paren: return cond(e->a);
            case EK::Un:
                if (e->s == "not") return "!(" + cond(e->a) + ")";
                break;
            case EK::Bin: {
                const std::string& op = e->s;
                if (op != "==" && op != "~=" && op != "<" && op != "<=" && op != ">" && op != ">=") break;
                Val a = ex(e->a);
                if (hasCall(e->b)) a = spill(a);
                Val b = ex(e->b);
                if (op == "==") return "(" + a.c + " == " + b.c + ")";
                if (op == "~=") return "(" + a.c + " != " + b.c + ")";
                std::string x = simple(a), y = simple(b);
                if (op == ">" || op == ">=") std::swap(x, y);
                return std::string(op == "<" || op == ">" ? "CLT(" : "CLE(") + x + ", " + y + ")";
            }
            case EK::And: case EK::Or: {
                std::string ca = cond(e->a);
                // try the right side as a plain C expression (no statements): C's && / || then short-circuits it
                if (!hasFunction(e->b)) {
                    size_t mark = out->size();
                    int save = freereg, saveMax = maxreg;
                    std::string cb = cond(e->b);
                    if (out->size() == mark) return "(" + ca + (e->k == EK::And ? " && " : " || ") + cb + ")";
                    out->resize(mark);
                    freereg = save;
                    maxreg = saveMax;
                }
                std::string v = newC("c");
                emit("int " + v + " = " + ca + ";");
                emit("if (" + std::string(e->k == EK::And ? "" : "!") + v + ") {");
                ind++;
                int save = freereg;
                std::string cb = cond(e->b);
                emit(v + " = " + cb + ";");
                freereg = save;
                ind--;
                emit("}");
                return v;
            }
            default: break;
        }
        return "TRUTHY(" + ex(e).c + ")";
    }
    static bool hasFunction(EP e) {
        if (!e) return false;
        if (e->k == EK::Function) return true;
        for (auto& it : e->items) if (hasFunction(it.first) || hasFunction(it.second)) return true;
        for (EP a : e->args) if (hasFunction(a)) return true;
        return hasFunction(e->a) || hasFunction(e->b);
    }

    std::string table(EP e) {
        int r = alloc();
        int na = 0, nh = 0;
        for (auto& it : e->items) (it.first ? nh : na)++;
        emit(R(r) + " = l_newtab(" + std::to_string(na) + ", " + std::to_string(nh) + ");");
        int k = 1;
        for (size_t i = 0; i < e->items.size(); i++) {
            auto& it = e->items[i];
            int save = freereg;
            if (!it.first) {
                if (i + 1 == e->items.size() && isMulti(it.second)) {
                    int b = alloc();
                    std::string n = multi(it.second, b);
                    emit("l_setlist(" + R(r) + ", " + std::to_string(k) + ", R + " + std::to_string(b) + ", " + n + ");");
                } else {
                    Val v = ex(it.second);
                    emit("l_rawset((Tab *)" + R(r) + ", " + std::to_string(k * 2 + 1) + ", " + v.c + ");");
                    k++;
                }
            } else {
                Val key = ex(it.first);
                if (hasCall(it.second)) key = spill(key);
                Val v = ex(it.second);
                emit("l_rawset((Tab *)" + R(r) + ", " + key.c + ", " + v.c + ");");
            }
            freereg = save;
        }
        return R(r);
    }

    std::string closure(Func* fn) {
        genFunction(fn);
        int r = alloc();
        emit(R(r) + " = l_closure(F" + std::to_string(fn->id) + ", " + std::to_string(fn->ups.size()) + ", " + cstr(fn->name) + ");");
        for (size_t i = 0; i < fn->ups.size(); i++) {
            const UpDesc& u = fn->ups[i];
            emit("UP(" + R(r) + ", " + std::to_string(i) + ") = " + (u.parentLocal ? R(u.var->reg) : "UP(cl, " + std::to_string(u.parentUp) + ")") + ";");
        }
        return R(r);
    }

    // ---- assignment targets
    void assignTo(EP target, const std::string& v) {
        switch (target->k) {
            case EK::Local: emit((target->var->captured ? "BV(" + R(target->var->reg) + ")" : R(target->var->reg)) + " = " + v + ";"); break;
            case EK::Upval: emit("BV(UP(cl, " + std::to_string(target->up) + ")) = " + v + ";"); break;
            case EK::Global: emit("l_setg(" + K(target->s) + ", " + v + ");"); break;
            default: break;
        }
    }

    // ---- statements
    void line(int l) {
        if (l != lastLine) { emit("L_line = " + std::to_string(l) + ";"); lastLine = l; }
    }

    void declareLocal(Var* v) { v->reg = nactive++; reserve(nactive); }
    void boxIfCaptured(Var* v) { if (v->captured) emit(R(v->reg) + " = l_box(" + R(v->reg) + ");"); }

    void blockCode(const Block& b) {
        int saveActive = nactive;
        for (SP s : b.stats) { stat(s); freereg = nactive; }
        nactive = saveActive;
        freereg = nactive;
    }

    // values of exprs into R[base .. base + n - 1] (nil padded, extra values evaluated and dropped)
    void adjust(const std::vector<EP>& es, int base, int n) {
        reserve(base + n);
        for (size_t i = 0; i < es.size(); i++) {
            int slot = base + int(i);
            freereg = std::max(base + n, slot + 1);
            if (i + 1 == es.size() && isMulti(es[i]) && int(i) < n) {
                int want = n - int(i);
                if (es[i]->k == EK::Vararg) {
                    for (int k = 0; k < want; k++) emit(R(slot + k) + " = NVA > " + std::to_string(k) + " ? VA[" + std::to_string(k) + "] : 0;");
                } else {
                    freereg = slot;
                    call(es[i], slot, want);
                }
                return;
            }
            if (int(i) < n) store(es[i], slot);
            else {                                          // evaluated for its side effects only
                int t = alloc();
                store(es[i], t);
            }
        }
        for (int i = int(es.size()); i < n; i++) emit(R(base + i) + " = 0;");
    }

    void stat(SP s) {
        line(s->line);
        switch (s->k) {
            case SK::Local: {
                int base = nactive, n = int(s->vars.size());
                adjust(s->exprs, base, n);
                for (Var* v : s->vars) { declareLocal(v); boxIfCaptured(v); }
                break;
            }
            case SK::LocalFunc: {
                Var* v = s->vars[0];
                declareLocal(v);
                if (v->captured) emit(R(v->reg) + " = l_box(0);");
                std::string c = closure(s->fn);
                emit((v->captured ? "BV(" + R(v->reg) + ")" : R(v->reg)) + " = " + c + ";");
                break;
            }
            case SK::Assign: {
                if (s->lhs.size() == 1 && s->exprs.size() == 1) {
                    EP t = s->lhs[0];
                    if (t->k == EK::Index) {
                        Val o = ex(t->a);
                        bool later = hasCall(t->b) || hasCall(s->exprs[0]);
                        if (later) o = spill(o);
                        Val k = ex(t->b);
                        if (hasCall(s->exprs[0])) k = spill(k);
                        Val v = ex(s->exprs[0]);
                        emit("l_setindex(" + o.c + ", " + k.c + ", " + v.c + ");");
                    } else if (t->k == EK::Local && !t->var->captured) store(s->exprs[0], t->var->reg, false);
                    else assignTo(t, ex(s->exprs[0]).c);
                    break;
                }
                // general form: targets' tables and keys, then every value, then the stores
                std::vector<std::pair<std::string, std::string>> tk(s->lhs.size());
                for (size_t i = 0; i < s->lhs.size(); i++)
                    if (s->lhs[i]->k == EK::Index) {
                        tk[i].first = simple(spill(ex(s->lhs[i]->a)));
                        tk[i].second = simple(spill(ex(s->lhs[i]->b)));
                    }
                int base = freereg, n = int(s->lhs.size());
                adjust(s->exprs, base, n);
                for (size_t i = 0; i < s->lhs.size(); i++) {
                    std::string v = R(base + int(i));
                    if (s->lhs[i]->k == EK::Index) emit("l_setindex(" + tk[i].first + ", " + tk[i].second + ", " + v + ");");
                    else assignTo(s->lhs[i], v);
                }
                break;
            }
            case SK::Call: {
                int base = freereg;
                call(s->e, base, 0);
                break;
            }
            case SK::Do: emit("{"); ind++; blockCode(s->body); ind--; emit("}"); break;
            case SK::While: {
                emit("for (;;) {");
                ind++;
                lastLine = -1;
                std::string c = cond(s->e);
                emit("if (!(" + c + ")) break;");
                freereg = nactive;
                blockCode(s->body);
                emit("GCSTEP");
                ind--;
                emit("}");
                lastLine = -1;
                break;
            }
            case SK::Repeat: {
                emit("for (;;) {");
                ind++;
                lastLine = -1;
                int saveActive = nactive;
                for (SP x : s->body.stats) { stat(x); freereg = nactive; }
                emit("GCSTEP");
                std::string c = cond(s->e);
                emit("if (" + c + ") break;");
                nactive = saveActive;
                freereg = nactive;
                ind--;
                emit("}");
                lastLine = -1;
                break;
            }
            case SK::If: {
                int depth = 0;
                for (size_t i = 0; i < s->arms.size(); i++) {
                    if (i) { emit("else {"); ind++; depth++; lastLine = -1; }
                    std::string c = cond(s->arms[i].first);
                    freereg = nactive;
                    emit("if (" + c + ") {");
                    ind++;
                    blockCode(s->arms[i].second);
                    lastLine = -1;
                    ind--;
                    emit("}");
                }
                if (!s->els.stats.empty()) {
                    lastLine = -1;
                    emit("else {");
                    ind++;
                    blockCode(s->els);
                    ind--;
                    emit("}");
                }
                while (depth--) { ind--; emit("}"); }
                lastLine = -1;
                break;
            }
            case SK::NumFor: {
                std::string i = newC("fi"), lim = newC("fl"), st = newC("fs");
                emit("{");
                ind++;
                Val a = ex(s->exprs[0]);
                emit("int " + i + " = l_forint(" + a.c + ", \"initial value\");");
                Val b = ex(s->exprs[1]);
                emit("int " + lim + " = l_forint(" + b.c + ", \"limit\");");
                if (s->exprs.size() > 2) {
                    Val c = ex(s->exprs[2]);
                    emit("int " + st + " = l_forint(" + c.c + ", \"step\");");
                    emit("if (!" + st + ") l_error(\"'for' step is zero\", 0);");
                } else emit("int " + st + " = 1;");
                emit("CHK");
                emit("for (; " + st + " > 0 ? " + i + " <= " + lim + " : " + i + " >= " + lim + "; " + i + " += " + st + ") {");
                ind++;
                lastLine = -1;
                int saveActive = nactive;
                freereg = nactive;
                Var* v = s->vars[0];
                declareLocal(v);
                emit(R(v->reg) + " = INT(" + i + ");");
                boxIfCaptured(v);
                for (SP x : s->body.stats) { stat(x); freereg = nactive; }
                emit("GCSTEP");
                nactive = saveActive;
                freereg = nactive;
                ind--;
                emit("}");
                ind--;
                emit("}");
                lastLine = -1;
                break;
            }
            case SK::GenFor: {
                int saveActive = nactive;
                int base = nactive;
                int nv = int(s->vars.size());
                EP e0 = s->exprs.size() == 1 ? s->exprs[0] : nullptr;
                bool fast = e0 && e0->k == EK::Call && e0->a->k == EK::Global && e0->args.size() == 1 &&
                            (e0->a->s == "pairs" || e0->a->s == "ipairs");
                emit("{");
                ind++;
                if (fast) {
                    // shortcut: pairs/ipairs in a for loop are compiled inline (a redefined global pairs is not seen)
                    bool ip = e0->a->s == "ipairs";
                    reserve(base + 2);
                    store(e0->args[0], base);                       // the table
                    emit("if (!ISTYPE(" + R(base) + ", T_TAB)) l_error(\"bad argument to '" + e0->a->s + "' (table expected)\", 0);");
                    emit("CHK");
                    emit(R(base + 1) + " = " + (ip ? "1" : "0") + ";");   // control: index or key
                    nactive = base + 2;
                    int vb = nactive;
                    reserve(vb + std::max(nv, 2));
                    emit("for (;;) {");
                    ind++;
                    lastLine = -1;
                    if (ip) {
                        emit(R(base + 1) + " += 2;");
                        emit(R(vb + 1) + " = l_index(" + R(base) + ", " + R(base + 1) + ");");
                        emit("if (" + R(vb + 1) + " == 0) break;");
                        emit(R(vb) + " = " + R(base + 1) + ";");
                    } else {
                        emit("if (!l_next((Tab *)" + R(base) + ", " + R(base + 1) + ", R + " + std::to_string(vb) + ")) break;");
                        emit(R(base + 1) + " = " + R(vb) + ";");
                    }
                    emit("CHK");
                    for (int k = 0; k < nv; k++) { s->vars[k]->reg = vb + k; boxIfCaptured(s->vars[k]); }
                    nactive = vb + std::max(nv, 2);
                } else {
                    adjust(s->exprs, base, 3);
                    nactive = base + 3;
                    int vb = nactive;
                    reserve(vb + std::max(nv, 3));
                    emit("for (;;) {");
                    ind++;
                    lastLine = -1;
                    emit(R(vb) + " = " + R(base) + "; " + R(vb + 1) + " = " + R(base + 1) + "; " + R(vb + 2) + " = " + R(base + 2) + ";");
                    emit("l_call(R + " + std::to_string(vb) + ", 2, " + std::to_string(nv) + ", \"for iterator\");");
                    emit("CHK");
                    emit("if (" + R(vb) + " == 0) break;");
                    emit(R(base + 2) + " = " + R(vb) + ";");
                    for (int k = 0; k < nv; k++) { s->vars[k]->reg = vb + k; boxIfCaptured(s->vars[k]); }
                    nactive = vb + std::max(nv, 3);
                }
                freereg = nactive;
                for (SP x : s->body.stats) { stat(x); freereg = nactive; }
                emit("GCSTEP");
                ind--;
                emit("}");
                ind--;
                emit("}");
                nactive = saveActive;
                freereg = nactive;
                lastLine = -1;
                break;
            }
            case SK::Return: {
                size_t n = s->exprs.size();
                if (n == 0) { emit("L_top = T0; return 0;"); break; }
                if (n == 1 && !isMulti(s->exprs[0])) {
                    Val v = ex(s->exprs[0]);
                    emit("B[0] = " + v.c + "; L_top = T0; return 1;");
                    break;
                }
                int base = freereg;
                reserve(base + int(n));
                std::string cnt = std::to_string(n);
                for (size_t i = 0; i < n; i++) {
                    int slot = base + int(i);
                    freereg = slot + 1;
                    if (i + 1 == n && isMulti(s->exprs[i])) {
                        freereg = slot;
                        std::string m = multi(s->exprs[i], slot);
                        cnt = "(" + std::to_string(n - 1) + " + " + m + ")";
                    } else store(s->exprs[i], slot);
                }
                emit("{ int i_, n_ = " + cnt + "; for (i_ = 0; i_ < n_; i_++) B[i_] = R[" + std::to_string(base) + " + i_]; L_top = T0; return n_; }");
                break;
            }
            case SK::Break: emit("break;"); break;
        }
    }

    void genFunction(Func* fn) {
        Func* sf = f;
        std::string* so = out;
        int sfree = freereg, smax = maxreg, sact = nactive, sind = ind, sline = lastLine;
        std::string body;
        f = fn;
        out = &body;
        freereg = maxreg = nactive = 0;
        ind = 1;
        lastLine = -1;
        int np = int(fn->params.size());
        for (Var* v : fn->params) declareLocal(v);
        for (Var* v : fn->params) boxIfCaptured(v);
        blockCode(fn->body);
        emit("L_top = T0; return 0;");
        int fs = maxreg + 1;
        std::string head = "static int F" + std::to_string(fn->id) + "(V *R, int nargs, Clo *cl)\n{\n    V *B = R;\n";
        if (fn->vararg) {
            head += "    V *VA = R + " + std::to_string(np) + ";\n";
            head += "    int NVA = nargs > " + std::to_string(np) + " ? nargs - " + std::to_string(np) + " : 0;\n";
            head += "    R = R + (nargs > " + std::to_string(np) + " ? nargs : " + std::to_string(np) + ");\n";
            head += "    { int i_; for (i_ = 0; i_ < " + std::to_string(np) + "; i_++) R[i_] = i_ < nargs ? B[i_] : 0; }\n";
            head += "    nargs = " + std::to_string(np) + ";\n";
        }
        head += "    ENTER(" + std::to_string(fs) + ")\n";
        protos += "static int F" + std::to_string(fn->id) + "(V *R, int nargs, Clo *cl);\n";
        code += "\n/* " + fn->name + (fn->line ? " (line " + std::to_string(fn->line) + ")" : "") + " */\n" + head + body + "}\n";
        f = sf;
        out = so;
        freereg = sfree;
        maxreg = smax;
        nactive = sact;
        ind = sind;
        lastLine = sline;
    }
};

} // namespace

LuaResult compileLua(std::string_view source, const std::string& fileName) {
    LuaResult r;
    if (source.starts_with("\xEF\xBB\xBF")) source.remove_prefix(3);
    if (source.starts_with("#")) { size_t e = source.find('\n'); source.remove_prefix(e == std::string_view::npos ? source.size() : e); }
    Parser p;
    p.lx.src = source;
    try {
        Func* main = p.chunk();
        r.lines = p.lx.line;
        Gen g;
        g.genFunction(main);
        std::string c = "\n/* ---------------------------------------------------------------- " + fileName + " */\n";
        c += "static V K[" + std::to_string(g.kstr.size() + 1) + "];\n" + g.protos + g.code;
        c += "\nint main(void)\n{\n    l_init(K, " + std::to_string(g.kstr.size()) + ");\n";
        for (size_t i = 0; i < g.kstr.size(); i++)
            c += "    K[" + std::to_string(i) + "] = l_newstr(" + cstr(g.kstr[i]) + ", " + std::to_string(g.kstr[i].size()) + ");\n";
        c += "    L_top[0] = l_closure(F0, 0, \"main chunk\");\n    l_call(L_top, 0, 0, 0);\n    l_report();\n    return 0;\n}\n";
        r.cText = std::move(c);
    } catch (const LuaError& e) {
        r.error = fileName + ":" + std::to_string(e.line) + ": " + e.msg;
    }
    return r;
}

} // namespace c93
