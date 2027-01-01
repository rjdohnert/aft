#define _CRT_SECURE_NO_WARNINGS
#include "transpiler_internal.h"
#include "ada_runtime_prelude.h"

#include <limits.h>

typedef enum {
    ADA_EOF, ADA_WORD, ADA_INT, ADA_REAL, ADA_STR, ADA_CHAR,
    ADA_ASSIGN, ADA_ARROW, ADA_DOTDOT, ADA_POW,
    ADA_EQ, ADA_NE, ADA_LT, ADA_LE, ADA_GT, ADA_GE,
    ADA_PLUS, ADA_MINUS, ADA_STAR, ADA_SLASH, ADA_AMP,
    ADA_LPAREN, ADA_RPAREN, ADA_COMMA, ADA_SEMI, ADA_COLON,
    ADA_DOT, ADA_TICK, ADA_BAR
} AdaTokKind;

typedef struct {
    AdaTokKind kind;
    char text[256];
    int line;
    int col;
} AdaTok;

typedef enum {
    ADAT_INT, ADAT_NAT, ADAT_POS, ADAT_FLOAT, ADAT_BOOL, ADAT_CHAR,
    ADAT_STR, ADAT_ARR, ADAT_ENUM, ADAT_REC, ADAT_FILE, ADAT_EXC, ADAT_ACCESS, ADAT_VOID
} AdaTypeKind;

typedef struct {
    char name[128];
    char c_name[192];
    char type_name[128];
    AdaTypeKind kind;
    int dims;
    int lb[2], ub[2];
    AdaTypeKind elem;
    bool has_range;
    bool is_out;
    bool is_const;
    bool is_type;
    int scope;
} AdaSym;

typedef struct {
    char name[128];
    char c_name[192];
    char pnames[32][128];
    bool pout[32];
    char pdef[32][128];
    bool has_def[32];
    int pcount;
} AdaProc;

typedef struct {
    char name[128];
    char formals[8][128];
    int fcount;
    char body[4096];
} AdaGeneric;

typedef struct {
    const char *src;
    const char *p;
    int line;
    int col;
    AdaTok tok;
    char *diag;
    size_t diag_size;
    bool failed;
    Emitter *out;
    AdaSym syms[1024];
    int sym_count;
    AdaProc procs[128];
    int proc_count;
    AdaGeneric gens[16];
    int gen_count;
    int scope;
    char main_name[128];
    char pkg_prefix[128];
    int loop_depth;
    int next_exc_id;
    char rec_fields[64][32][128];
    char rec_ftypes[64][32][128];
    char rec_types[64][128];
    int rec_fcount[64];
    int rec_count;
    char task_names[16][128];
    int task_count;
} AdaState;

static void ada_fail(AdaState *s, const char *fmt, ...) {
    if (s->failed) return;
    s->failed = true;
    char msg[384];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);
    snprintf(s->diag, s->diag_size, "Line %d, column %d: %s",
             s->tok.line, s->tok.col, msg);
}

static char ada_get(AdaState *s) {
    char c = *s->p;
    if (!c) return '\0';
    s->p++;
    if (c == '\n') { s->line++; s->col = 1; }
    else s->col++;
    return c;
}

static void ada_skip_ws_comments(AdaState *s) {
    for (;;) {
        while (*s->p && isspace((unsigned char)*s->p)) ada_get(s);
        if (s->p[0] == '-' && s->p[1] == '-') {
            while (*s->p && *s->p != '\n') ada_get(s);
            continue;
        }
        break;
    }
}

static void ada_next(AdaState *s) {
    ada_skip_ws_comments(s);
    s->tok.line = s->line;
    s->tok.col = s->col;
    s->tok.text[0] = '\0';
    if (!*s->p) { s->tok.kind = ADA_EOF; return; }

    char c = *s->p;
    if (isalpha((unsigned char)c) || c == '_') {
        size_t n = 0;
        while (*s->p && (isalnum((unsigned char)*s->p) || *s->p == '_')) {
            char ch = ada_get(s);
            if (n + 1 < sizeof(s->tok.text)) s->tok.text[n++] = ch;
        }
        s->tok.text[n] = '\0';
        s->tok.kind = ADA_WORD;
        return;
    }
    if (isdigit((unsigned char)c)) {
        size_t n = 0;
        bool is_real = false;
        while (*s->p && (isdigit((unsigned char)*s->p) || *s->p == '_')) {
            char ch = ada_get(s);
            if (ch != '_' && n + 1 < sizeof(s->tok.text)) s->tok.text[n++] = ch;
        }
        if (s->p[0] == '.' && s->p[1] != '.') {
            is_real = true;
            s->tok.text[n++] = ada_get(s);
            while (*s->p && (isdigit((unsigned char)*s->p) || *s->p == '_')) {
                char ch = ada_get(s);
                if (ch != '_' && n + 1 < sizeof(s->tok.text)) s->tok.text[n++] = ch;
            }
        }
        s->tok.text[n] = '\0';
        s->tok.kind = is_real ? ADA_REAL : ADA_INT;
        return;
    }
    if (c == '"') {
        ada_get(s);
        size_t n = 0;
        while (*s->p) {
            if (s->p[0] == '"' && s->p[1] == '"') {
                ada_get(s); ada_get(s);
                if (n + 1 < sizeof(s->tok.text)) s->tok.text[n++] = '"';
                continue;
            }
            if (*s->p == '"') break;
            char ch = ada_get(s);
            if (n + 1 < sizeof(s->tok.text)) s->tok.text[n++] = ch;
        }
        if (*s->p == '"') ada_get(s);
        else { ada_fail(s, "unterminated string literal"); return; }
        s->tok.text[n] = '\0';
        s->tok.kind = ADA_STR;
        return;
    }
    if (c == '\'' && s->p[1] && s->p[2] == '\'') {
        ada_get(s);
        s->tok.text[0] = ada_get(s);
        s->tok.text[1] = '\0';
        ada_get(s);
        s->tok.kind = ADA_CHAR;
        return;
    }

    ada_get(s);
    s->tok.text[0] = c; s->tok.text[1] = '\0';
    switch (c) {
        case ':':
            if (*s->p == '=') { ada_get(s); s->tok.kind = ADA_ASSIGN; strcpy(s->tok.text, ":="); }
            else s->tok.kind = ADA_COLON;
            break;
        case '=':
            if (*s->p == '>') { ada_get(s); s->tok.kind = ADA_ARROW; strcpy(s->tok.text, "=>"); }
            else s->tok.kind = ADA_EQ;
            break;
        case '/':
            if (*s->p == '=') { ada_get(s); s->tok.kind = ADA_NE; strcpy(s->tok.text, "/="); }
            else s->tok.kind = ADA_SLASH;
            break;
        case '*':
            if (*s->p == '*') { ada_get(s); s->tok.kind = ADA_POW; strcpy(s->tok.text, "**"); }
            else s->tok.kind = ADA_STAR;
            break;
        case '<':
            if (*s->p == '=') { ada_get(s); s->tok.kind = ADA_LE; strcpy(s->tok.text, "<="); }
            else s->tok.kind = ADA_LT;
            break;
        case '>':
            if (*s->p == '=') { ada_get(s); s->tok.kind = ADA_GE; strcpy(s->tok.text, ">="); }
            else s->tok.kind = ADA_GT;
            break;
        case '.':
            if (*s->p == '.') { ada_get(s); s->tok.kind = ADA_DOTDOT; strcpy(s->tok.text, ".."); }
            else s->tok.kind = ADA_DOT;
            break;
        case '+': s->tok.kind = ADA_PLUS; break;
        case '-': s->tok.kind = ADA_MINUS; break;
        case '&': s->tok.kind = ADA_AMP; break;
        case '(': s->tok.kind = ADA_LPAREN; break;
        case ')': s->tok.kind = ADA_RPAREN; break;
        case ',': s->tok.kind = ADA_COMMA; break;
        case ';': s->tok.kind = ADA_SEMI; break;
        case '\'': s->tok.kind = ADA_TICK; break;
        case '|': s->tok.kind = ADA_BAR; break;
        default:
            ada_fail(s, "unexpected character '%c'", c);
            s->tok.kind = ADA_EOF;
            break;
    }
}

static bool ada_is(const AdaState *s, const char *kw) {
    return s->tok.kind == ADA_WORD && _stricmp(s->tok.text, kw) == 0;
}

static bool ada_accept_kw(AdaState *s, const char *kw) {
    if (ada_is(s, kw)) { ada_next(s); return true; }
    return false;
}

static bool ada_expect(AdaState *s, AdaTokKind k, const char *what) {
    if (s->tok.kind == k) { ada_next(s); return true; }
    ada_fail(s, "expected %s, got '%s'", what, s->tok.text);
    return false;
}

static bool ada_expect_kw(AdaState *s, const char *kw) {
    if (ada_is(s, kw)) { ada_next(s); return true; }
    ada_fail(s, "expected '%s', got '%s'", kw, s->tok.text);
    return false;
}

static void ada_make_cname(const AdaState *s, const char *name, char *out, size_t n) {
    if (s->pkg_prefix[0]) snprintf(out, n, "%.94s__%.94s", s->pkg_prefix, name);
    else aft_str_copy(out, n, name);
}

static AdaSym *ada_find(AdaState *s, const char *name) {
    for (int i = s->sym_count - 1; i >= 0; i--)
        if (_stricmp(s->syms[i].name, name) == 0) return &s->syms[i];
    return NULL;
}

static AdaProc *ada_find_proc(AdaState *s, const char *name) {
    for (int i = s->proc_count - 1; i >= 0; i--)
        if (_stricmp(s->procs[i].name, name) == 0) return &s->procs[i];
    return NULL;
}

static AdaProc *ada_find_proc_arity(AdaState *s, const char *name, int argc) {
    AdaProc *fallback = NULL;
    for (int i = s->proc_count - 1; i >= 0; i--) {
        if (_stricmp(s->procs[i].name, name) == 0) {
            if (s->procs[i].pcount == argc) return &s->procs[i];
            if (!fallback && s->procs[i].pcount >= argc) fallback = &s->procs[i];
        }
    }
    return fallback ? fallback : ada_find_proc(s, name);
}

static void ada_add_ex(AdaState *s, const char *name, const char *c_name,
                       const char *type_name, AdaTypeKind kind, int dims,
                       int lb0, int ub0, int lb1, int ub1, AdaTypeKind elem,
                       bool has_range, bool is_out, bool is_const, bool is_type) {
    if (s->sym_count >= 1024) { ada_fail(s, "too many symbols"); return; }
    AdaSym *sym = &s->syms[s->sym_count++];
    memset(sym, 0, sizeof(*sym));
    aft_str_copy(sym->name, sizeof(sym->name), name);
    aft_str_copy(sym->c_name, sizeof(sym->c_name), c_name ? c_name : name);
    if (type_name) aft_str_copy(sym->type_name, sizeof(sym->type_name), type_name);
    sym->kind = kind;
    sym->dims = dims;
    sym->lb[0] = lb0; sym->ub[0] = ub0;
    sym->lb[1] = lb1; sym->ub[1] = ub1;
    sym->elem = elem;
    sym->has_range = has_range;
    sym->is_out = is_out;
    sym->is_const = is_const;
    sym->is_type = is_type;
    sym->scope = s->scope;
}

static const char *ada_ctype(AdaTypeKind k, const char *type_name) {
    if (type_name && type_name[0] && (k == ADAT_REC || k == ADAT_ENUM || k == ADAT_ACCESS))
        return type_name;
    switch (k) {
        case ADAT_INT: case ADAT_NAT: case ADAT_POS: case ADAT_BOOL:
        case ADAT_ENUM: return "int";
        case ADAT_FLOAT: return "double";
        case ADAT_CHAR: return "char";
        case ADAT_STR: return "char";
        case ADAT_FILE: return "FILE *";
        default: return "void";
    }
}

static void ada_emit_cstr(Emitter *e, const char *txt) {
    aft_emit_text(e, "\"");
    for (const char *p = txt; *p; p++) {
        if (*p == '"' || *p == '\\') aft_emit_text(e, "\\%c", *p);
        else if (*p == '\n') aft_emit_text(e, "\\n");
        else aft_emit_text(e, "%c", *p);
    }
    aft_emit_text(e, "\"");
}

static int ada_parse_signed_int(AdaState *s) {
    int sign = 1;
    if (s->tok.kind == ADA_MINUS) { sign = -1; ada_next(s); }
    else if (s->tok.kind == ADA_PLUS) { ada_next(s); }
    int v = atoi(s->tok.text);
    if (s->tok.kind == ADA_INT) ada_next(s);
    else ada_fail(s, "expected integer bound, got '%s'", s->tok.text);
    return sign * v;
}

static AdaTypeKind ada_parse_type(AdaState *s, int *dims, int lb[2], int ub[2],
                                  AdaTypeKind *elem, bool *has_range,
                                  char *type_name, size_t tn_size) {
    if (dims) *dims = 0;
    if (lb) { lb[0] = 0; lb[1] = 0; }
    if (ub) { ub[0] = 0; ub[1] = 0; }
    if (elem) *elem = ADAT_INT;
    if (has_range) *has_range = false;
    if (type_name && tn_size) type_name[0] = '\0';

    if (ada_accept_kw(s, "Integer")) {
        if (ada_accept_kw(s, "range")) {
            int l = ada_parse_signed_int(s);
            ada_expect(s, ADA_DOTDOT, "'..'");
            int u = ada_parse_signed_int(s);
            if (lb) lb[0] = l;
            if (ub) ub[0] = u;
            if (has_range) *has_range = true;
        }
        return ADAT_INT;
    }
    if (ada_accept_kw(s, "Natural")) {
        if (lb) lb[0] = 0;
        if (ub) ub[0] = INT_MAX;
        if (has_range) *has_range = true;
        return ADAT_NAT;
    }
    if (ada_accept_kw(s, "Positive")) {
        if (lb) lb[0] = 1;
        if (ub) ub[0] = INT_MAX;
        if (has_range) *has_range = true;
        return ADAT_POS;
    }
    if (ada_accept_kw(s, "Float") || ada_accept_kw(s, "Long_Float")) return ADAT_FLOAT;
    if (ada_accept_kw(s, "Boolean")) return ADAT_BOOL;
    if (ada_accept_kw(s, "Character")) return ADAT_CHAR;
    if (ada_accept_kw(s, "File_Type")) return ADAT_FILE;
    if (ada_accept_kw(s, "String")) {
        int l = 1, u = 255;
        if (s->tok.kind == ADA_LPAREN) {
            ada_next(s);
            l = ada_parse_signed_int(s);
            ada_expect(s, ADA_DOTDOT, "'..'");
            u = ada_parse_signed_int(s);
            ada_expect(s, ADA_RPAREN, "')'");
        }
        if (lb) lb[0] = l;
        if (ub) ub[0] = u;
        return ADAT_STR;
    }
    if (ada_accept_kw(s, "array")) {
        ada_expect(s, ADA_LPAREN, "'('");
        int d = 0;
        int l0 = 0, u0 = 0, l1 = 0, u1 = 0;
        for (;;) {
            int l = ada_parse_signed_int(s);
            ada_expect(s, ADA_DOTDOT, "'..'");
            int u = ada_parse_signed_int(s);
            if (u < l) { ada_fail(s, "array upper bound < lower bound"); return ADAT_INT; }
            if (d == 0) { l0 = l; u0 = u; }
            else if (d == 1) { l1 = l; u1 = u; }
            d++;
            if (s->tok.kind != ADA_COMMA) break;
            ada_next(s);
        }
        ada_expect(s, ADA_RPAREN, "')'");
        ada_expect_kw(s, "of");
        AdaTypeKind et = ada_parse_type(s, NULL, NULL, NULL, NULL, NULL, NULL, 0);
        if (dims) *dims = d;
        if (lb) { lb[0] = l0; lb[1] = l1; }
        if (ub) { ub[0] = u0; ub[1] = u1; }
        if (elem) *elem = et;
        return ADAT_ARR;
    }
    if (ada_accept_kw(s, "access")) {
        char target_tn[128] = {0};
        AdaTypeKind tk = ada_parse_type(s, NULL, NULL, NULL, NULL, NULL, target_tn, sizeof(target_tn));
        if (elem) *elem = tk;
        if (type_name && tn_size) {
            if (target_tn[0]) aft_str_copy(type_name, tn_size, target_tn);
            else aft_str_copy(type_name, tn_size, ada_ctype(tk, NULL));
        }
        return ADAT_ACCESS;
    }
    if (ada_is(s, "task") || ada_is(s, "generic")) {
        ada_fail(s, "unsupported-by-design Ada type '%s'; requires explicit ABI metadata", s->tok.text);
        return ADAT_INT;
    }
    if (s->tok.kind == ADA_WORD) {
        AdaSym *ts = ada_find(s, s->tok.text);
        if (ts && ts->is_type) {
            if (lb) { lb[0] = ts->lb[0]; lb[1] = ts->lb[1]; }
            if (ub) { ub[0] = ts->ub[0]; ub[1] = ts->ub[1]; }
            if (dims) *dims = ts->dims;
            if (elem) *elem = ts->elem;
            if (has_range) *has_range = ts->has_range;
            if (type_name && tn_size) aft_str_copy(type_name, tn_size, ts->c_name);
            ada_next(s);
            if (ada_accept_kw(s, "range")) {
                int l = ada_parse_signed_int(s);
                ada_expect(s, ADA_DOTDOT, "'..'");
                int u = ada_parse_signed_int(s);
                if (lb) lb[0] = l;
                if (ub) ub[0] = u;
                if (has_range) *has_range = true;
            }
            return ts->kind;
        }
    }
    ada_fail(s, "unknown Ada type '%s'", s->tok.text);
    return ADAT_INT;
}

static AdaTypeKind ada_expr(AdaState *s);

static AdaTypeKind ada_emit_call(AdaState *s, const char *name, const char *cname) {
    AdaProc *pr = ada_find_proc(s, name);
    AdaSym *sym = ada_find(s, name);
    int argc = 0;
    char args[16][512];
    bool provided[16] = {0};
    if (s->tok.kind != ADA_RPAREN) {
        for (;;) {
            if (s->tok.kind == ADA_WORD && s->p[0] != '\0') {
                /* Check for named association: Param => expr */
                const char *saved_p = s->p;
                int saved_line = s->line, saved_col = s->col;
                AdaTok saved_tok = s->tok;
                char pname[128]; aft_str_copy(pname, sizeof(pname), s->tok.text);
                ada_next(s);
                if (s->tok.kind == ADA_ARROW && pr) {
                    ada_next(s);
                    int slot = -1;
                    for (int pi = 0; pi < pr->pcount; pi++)
                        if (_stricmp(pr->pnames[pi], pname) == 0) { slot = pi; break; }
                    if (slot < 0) { ada_fail(s, "unknown parameter '%s'", pname); return ADAT_INT; }
                    Emitter tmp; Emitter *orig = s->out;
                    aft_emit_init(&tmp, args[slot], sizeof(args[slot]), orig->cpp, NULL);
                    s->out = &tmp; ada_expr(s); s->out = orig;
                    provided[slot] = true;
                    if (slot + 1 > argc) argc = slot + 1;
                } else {
                    s->p = saved_p; s->line = saved_line; s->col = saved_col; s->tok = saved_tok;
                    int slot = argc++;
                    if (slot < 16) {
                        Emitter tmp; Emitter *orig = s->out;
                        aft_emit_init(&tmp, args[slot], sizeof(args[slot]), orig->cpp, NULL);
                        s->out = &tmp; ada_expr(s); s->out = orig;
                        provided[slot] = true;
                    }
                }
            } else {
                int slot = argc++;
                if (slot < 16) {
                    Emitter tmp; Emitter *orig = s->out;
                    aft_emit_init(&tmp, args[slot], sizeof(args[slot]), orig->cpp, NULL);
                    s->out = &tmp; ada_expr(s); s->out = orig;
                    provided[slot] = true;
                }
            }
            if (s->tok.kind != ADA_COMMA) break;
            ada_next(s);
        }
    }
    ada_expect(s, ADA_RPAREN, "')'");
    pr = ada_find_proc_arity(s, name, argc);
    const char *callee = pr ? pr->c_name : cname;
    aft_emit_text(s->out, "%s(", callee);
    int total = pr ? pr->pcount : argc;
    for (int i = 0; i < total; i++) {
        if (i > 0) aft_emit_text(s->out, ", ");
        const char *val = provided[i] ? args[i] :
                          (pr && pr->has_def[i] ? pr->pdef[i] : "0");
        if (pr && pr->pout[i]) aft_emit_text(s->out, "&(%s)", val);
        else aft_emit_text(s->out, "%s", val);
    }
    aft_emit_text(s->out, ")");
    return sym ? sym->kind : ADAT_INT;
}

static AdaTypeKind ada_primary(AdaState *s) {
    if (s->failed) return ADAT_INT;
    if (s->tok.kind == ADA_INT) {
        aft_emit_text(s->out, "%s", s->tok.text);
        ada_next(s);
        return ADAT_INT;
    }
    if (s->tok.kind == ADA_REAL) {
        aft_emit_text(s->out, "%s", s->tok.text);
        ada_next(s);
        return ADAT_FLOAT;
    }
    if (s->tok.kind == ADA_STR) {
        ada_emit_cstr(s->out, s->tok.text);
        ada_next(s);
        return ADAT_STR;
    }
    if (s->tok.kind == ADA_CHAR) {
        aft_emit_text(s->out, "'%c'", s->tok.text[0]);
        ada_next(s);
        return ADAT_CHAR;
    }
    if (ada_accept_kw(s, "True")) { aft_emit_text(s->out, "1"); return ADAT_BOOL; }
    if (ada_accept_kw(s, "False")) { aft_emit_text(s->out, "0"); return ADAT_BOOL; }
    if (ada_accept_kw(s, "null")) { aft_emit_text(s->out, "NULL"); return ADAT_ACCESS; }
    if (ada_accept_kw(s, "new")) {
        char tn[128] = {0};
        AdaTypeKind tk = ada_parse_type(s, NULL, NULL, NULL, NULL, NULL, tn, sizeof(tn));
        if (s->tok.kind == ADA_TICK) {
            ada_next(s);
            if (s->tok.kind == ADA_LPAREN) {
                ada_next(s);
                if (tk == ADAT_FLOAT) {
                    aft_emit_text(s->out, "aft_ada_new_float(");
                    ada_expr(s);
                    aft_emit_text(s->out, ")");
                } else {
                    aft_emit_text(s->out, "aft_ada_new_int(");
                    ada_expr(s);
                    aft_emit_text(s->out, ")");
                }
                ada_expect(s, ADA_RPAREN, "')'");
                return ADAT_ACCESS;
            }
        }
        const char *ct = tn[0] ? tn : ada_ctype(tk, NULL);
        aft_emit_text(s->out, "((%s *)aft_ada_alloc(sizeof(%s)))", ct, ct);
        return ADAT_ACCESS;
    }
    if (ada_accept_kw(s, "not")) {
        aft_emit_text(s->out, "!(");
        ada_primary(s);
        aft_emit_text(s->out, ")");
        return ADAT_BOOL;
    }
    if (ada_accept_kw(s, "abs")) {
        aft_emit_text(s->out, "fabs((double)(");
        AdaTypeKind k = ada_primary(s);
        aft_emit_text(s->out, "))");
        return k == ADAT_FLOAT ? ADAT_FLOAT : ADAT_INT;
    }
    if (s->tok.kind == ADA_LPAREN) {
        ada_next(s);
        aft_emit_text(s->out, "(");
        AdaTypeKind k = ada_expr(s);
        aft_emit_text(s->out, ")");
        ada_expect(s, ADA_RPAREN, "')'");
        return k;
    }
    if (s->tok.kind == ADA_WORD) {
        char name[128]; aft_str_copy(name, sizeof(name), s->tok.text);
        ada_next(s);
        /* Qualified name: Pkg.Item or Rec.Field */
        char qual[256]; aft_str_copy(qual, sizeof(qual), name);
        char cname[256]; aft_str_copy(cname, sizeof(cname), name);
        AdaSym *sym = ada_find(s, name);
        if (s->tok.kind == ADA_DOT) {
            ada_next(s);
            char member[128]; aft_str_copy(member, sizeof(member), s->tok.text);
            ada_next(s);
            snprintf(qual, sizeof(qual), "%s.%s", name, member);
            AdaSym *qsym = ada_find(s, qual);
            if (qsym) {
                sym = qsym;
                aft_str_copy(cname, sizeof(cname), qsym->c_name);
            } else if (_stricmp(member, "all") == 0) {
                snprintf(cname, sizeof(cname), "(*%s)", sym ? sym->c_name : name);
            } else if (sym && sym->kind == ADAT_ACCESS) {
                snprintf(cname, sizeof(cname), "%.120s->%.120s", sym->c_name, member);
            } else {
                /* Record field access */
                snprintf(cname, sizeof(cname), "%.120s.%.120s", sym ? sym->c_name : name, member);
            }
        } else if (sym) {
            aft_str_copy(cname, sizeof(cname), sym->c_name);
        }
        if (s->tok.kind == ADA_TICK) {
            ada_next(s);
            if (ada_accept_kw(s, "Image")) {
                ada_expect(s, ADA_LPAREN, "'('");
                aft_emit_text(s->out, "aft_ada_img_int(");
                ada_expr(s);
                aft_emit_text(s->out, ")");
                ada_expect(s, ADA_RPAREN, "')'");
                return ADAT_STR;
            }
            if (ada_accept_kw(s, "Value")) {
                ada_expect(s, ADA_LPAREN, "'('");
                aft_emit_text(s->out, "aft_ada_value_int(");
                ada_expr(s);
                aft_emit_text(s->out, ")");
                ada_expect(s, ADA_RPAREN, "')'");
                return ADAT_INT;
            }
            if (ada_accept_kw(s, "First")) {
                aft_emit_text(s->out, "%d", sym ? sym->lb[0] : 0);
                return ADAT_INT;
            }
            if (ada_accept_kw(s, "Last")) {
                aft_emit_text(s->out, "%d", sym ? sym->ub[0] : 0);
                return ADAT_INT;
            }
            if (ada_accept_kw(s, "Length")) {
                aft_emit_text(s->out, "%d", sym ? (sym->ub[0] - sym->lb[0] + 1) : 0);
                return ADAT_INT;
            }
            if (ada_accept_kw(s, "Pos") || ada_accept_kw(s, "Val")) {
                ada_expect(s, ADA_LPAREN, "'('");
                aft_emit_text(s->out, "(int)(");
                ada_expr(s);
                aft_emit_text(s->out, ")");
                ada_expect(s, ADA_RPAREN, "')'");
                return ADAT_INT;
            }
            ada_fail(s, "unsupported Ada attribute '%s'", s->tok.text);
            return ADAT_INT;
        }
        if (s->tok.kind == ADA_LPAREN) {
            ada_next(s);
            if (sym && sym->kind == ADAT_STR) {
                aft_emit_text(s->out, "aft_ada_slice_str(%s, ", cname);
                ada_expr(s);
                ada_expect(s, ADA_DOTDOT, "'..'");
                aft_emit_text(s->out, ", ");
                ada_expr(s);
                aft_emit_text(s->out, ")");
                ada_expect(s, ADA_RPAREN, "')'");
                return ADAT_STR;
            }
            if (sym && sym->kind == ADAT_ARR) {
                aft_emit_text(s->out, "%s[aft_ada_index(", cname);
                ada_expr(s);
                aft_emit_text(s->out, ", %d, %d, \"%s\")]", sym->lb[0], sym->ub[0], name);
                if (sym->dims == 2 && s->tok.kind == ADA_COMMA) {
                    ada_next(s);
                    aft_emit_text(s->out, "[aft_ada_index(");
                    ada_expr(s);
                    aft_emit_text(s->out, ", %d, %d, \"%s\")]", sym->lb[1], sym->ub[1], name);
                }
                ada_expect(s, ADA_RPAREN, "')'");
                return sym->elem;
            }
            return ada_emit_call(s, qual, cname);
        }
        if (sym && sym->is_out) aft_emit_text(s->out, "(*%s)", cname);
        else aft_emit_text(s->out, "%s", cname);
        return sym ? sym->kind : ADAT_INT;
    }
    ada_fail(s, "unexpected token '%s' in expression", s->tok.text);
    return ADAT_INT;
}

static AdaTypeKind ada_unary(AdaState *s) {
    if (s->tok.kind == ADA_MINUS) {
        ada_next(s);
        aft_emit_text(s->out, "-(");
        AdaTypeKind k = ada_primary(s);
        aft_emit_text(s->out, ")");
        return k;
    }
    if (s->tok.kind == ADA_PLUS) {
        ada_next(s);
        return ada_primary(s);
    }
    return ada_primary(s);
}

static AdaTypeKind ada_power(AdaState *s) {
    char lhs[1024] = {0};
    Emitter tmp; Emitter *orig = s->out;
    aft_emit_init(&tmp, lhs, sizeof(lhs), orig->cpp, NULL);
    s->out = &tmp;
    AdaTypeKind k = ada_unary(s);
    s->out = orig;

    if (!s->failed && s->tok.kind == ADA_POW) {
        ada_next(s);
        char rhs[1024] = {0};
        aft_emit_init(&tmp, rhs, sizeof(rhs), orig->cpp, NULL);
        s->out = &tmp; AdaTypeKind rk = ada_unary(s); s->out = orig;
        char comb[2112];
        if (k == ADAT_FLOAT || rk == ADAT_FLOAT) {
            snprintf(comb, sizeof(comb), "pow((double)(%s), (double)(%s))", lhs, rhs);
            k = ADAT_FLOAT;
        } else {
            snprintf(comb, sizeof(comb), "aft_ada_pow_i(%s, %s)", lhs, rhs);
        }
        aft_str_copy(lhs, sizeof(lhs), comb);
    }
    aft_emit_text(s->out, "%s", lhs);
    return k;
}

static AdaTypeKind ada_term(AdaState *s) {
    char lhs[1024] = {0};
    Emitter tmp; Emitter *orig = s->out;
    aft_emit_init(&tmp, lhs, sizeof(lhs), orig->cpp, NULL);
    s->out = &tmp;
    AdaTypeKind k = ada_power(s);
    s->out = orig;

    while (!s->failed && (s->tok.kind == ADA_STAR || s->tok.kind == ADA_SLASH ||
                          ada_is(s, "mod") || ada_is(s, "rem"))) {
        if (ada_accept_kw(s, "mod")) {
            char rhs[1024] = {0};
            aft_emit_init(&tmp, rhs, sizeof(rhs), orig->cpp, NULL);
            s->out = &tmp; ada_power(s); s->out = orig;
            char comb[2112];
            snprintf(comb, sizeof(comb), "aft_ada_mod(%s, %s)", lhs, rhs);
            aft_str_copy(lhs, sizeof(lhs), comb);
        } else if (ada_accept_kw(s, "rem")) {
            char rhs[1024] = {0};
            aft_emit_init(&tmp, rhs, sizeof(rhs), orig->cpp, NULL);
            s->out = &tmp; ada_power(s); s->out = orig;
            char comb[2112];
            snprintf(comb, sizeof(comb), "aft_ada_rem(%s, %s)", lhs, rhs);
            aft_str_copy(lhs, sizeof(lhs), comb);
        } else {
            char op = s->tok.text[0];
            ada_next(s);
            char rhs[1024] = {0};
            aft_emit_init(&tmp, rhs, sizeof(rhs), orig->cpp, NULL);
            s->out = &tmp; AdaTypeKind rk = ada_power(s); s->out = orig;
            if (rk == ADAT_FLOAT) k = ADAT_FLOAT;
            char comb[2112];
            snprintf(comb, sizeof(comb), "(%s %c %s)", lhs, op, rhs);
            aft_str_copy(lhs, sizeof(lhs), comb);
        }
    }
    aft_emit_text(s->out, "%s", lhs);
    return k;
}

static AdaTypeKind ada_simple(AdaState *s) {
    char lhs[1024] = {0};
    Emitter tmp; Emitter *orig = s->out;
    aft_emit_init(&tmp, lhs, sizeof(lhs), orig->cpp, NULL);
    s->out = &tmp;
    AdaTypeKind k = ada_term(s);
    s->out = orig;

    while (!s->failed && (s->tok.kind == ADA_PLUS || s->tok.kind == ADA_MINUS ||
                          s->tok.kind == ADA_AMP)) {
        AdaTokKind tk = s->tok.kind;
        char op = s->tok.text[0];
        ada_next(s);
        char rhs[1024] = {0};
        aft_emit_init(&tmp, rhs, sizeof(rhs), orig->cpp, NULL);
        s->out = &tmp; AdaTypeKind rk = ada_term(s); s->out = orig;
        char comb[2112];
        if (tk == ADA_AMP) {
            snprintf(comb, sizeof(comb), "aft_ada_cat(%s, %s)", lhs, rhs);
            k = ADAT_STR;
        } else {
            if (rk == ADAT_FLOAT) k = ADAT_FLOAT;
            snprintf(comb, sizeof(comb), "(%s %c %s)", lhs, op, rhs);
        }
        aft_str_copy(lhs, sizeof(lhs), comb);
    }
    aft_emit_text(s->out, "%s", lhs);
    return k;
}

static AdaTypeKind ada_rel(AdaState *s) {
    AdaTypeKind k = ada_simple(s);
    if (!s->failed && s->tok.kind >= ADA_EQ && s->tok.kind <= ADA_GE) {
        char op_buf[8];
        const char *op = s->tok.kind == ADA_EQ ? "==" :
                         s->tok.kind == ADA_NE ? "!=" :
                         (aft_str_copy(op_buf, sizeof(op_buf), s->tok.text), op_buf);
        ada_next(s);
        aft_emit_text(s->out, " %s ", op);
        ada_simple(s);
        return ADAT_BOOL;
    }
    return k;
}

static AdaTypeKind ada_expr(AdaState *s) {
    AdaTypeKind k = ada_rel(s);
    while (!s->failed && (ada_is(s, "and") || ada_is(s, "or") || ada_is(s, "xor"))) {
        if (ada_accept_kw(s, "and")) {
            (void)ada_accept_kw(s, "then");
            aft_emit_text(s->out, " && ");
        } else if (ada_accept_kw(s, "or")) {
            (void)ada_accept_kw(s, "else");
            aft_emit_text(s->out, " || ");
        } else {
            ada_next(s);
            aft_emit_text(s->out, " ^ ");
        }
        ada_rel(s);
        k = ADAT_BOOL;
    }
    return k;
}

static int ada_exc_id(AdaState *s, const char *name);
static bool ada_emit_agg_assign(AdaState *s, AdaSym *sym, const char *cname);
static void ada_stmt_seq(AdaState *s);

static void ada_stmt(AdaState *s) {
    if (s->failed || s->tok.kind == ADA_EOF) return;
    if (ada_is(s, "end") || ada_is(s, "elsif") || ada_is(s, "else") ||
        ada_is(s, "when")) return;

    aft_emit_map(s->out, s->tok.line, s->tok.col, AFT_CONFIDENCE_SUPPORTED);
    if (ada_accept_kw(s, "null")) {
        ada_expect(s, ADA_SEMI, "';'");
        aft_emit_indent(s->out); aft_emit_text(s->out, ";\n");
        return;
    }
    if (ada_accept_kw(s, "if")) {
        aft_emit_indent(s->out);
        aft_emit_text(s->out, "if ("); ada_expr(s); aft_emit_text(s->out, ") {\n");
        ada_expect_kw(s, "then");
        s->out->indent++; ada_stmt_seq(s); s->out->indent--;
        while (!s->failed && ada_accept_kw(s, "elsif")) {
            aft_emit_indent(s->out);
            aft_emit_text(s->out, "} else if ("); ada_expr(s); aft_emit_text(s->out, ") {\n");
            ada_expect_kw(s, "then");
            s->out->indent++; ada_stmt_seq(s); s->out->indent--;
        }
        if (ada_accept_kw(s, "else")) {
            aft_emit_indent(s->out); aft_emit_text(s->out, "} else {\n");
            s->out->indent++; ada_stmt_seq(s); s->out->indent--;
        }
        ada_expect_kw(s, "end"); ada_expect_kw(s, "if"); ada_expect(s, ADA_SEMI, "';'");
        aft_emit_indent(s->out); aft_emit_text(s->out, "}\n");
        return;
    }
    if (ada_accept_kw(s, "while")) {
        aft_emit_indent(s->out);
        aft_emit_text(s->out, "while ("); ada_expr(s); aft_emit_text(s->out, ") {\n");
        ada_expect_kw(s, "loop");
        s->loop_depth++; s->out->indent++; ada_stmt_seq(s); s->out->indent--; s->loop_depth--;
        ada_expect_kw(s, "end"); ada_expect_kw(s, "loop"); ada_expect(s, ADA_SEMI, "';'");
        aft_emit_indent(s->out); aft_emit_text(s->out, "}\n");
        return;
    }
    if (ada_accept_kw(s, "loop")) {
        aft_emit_indent(s->out); aft_emit_text(s->out, "for (;;) {\n");
        s->loop_depth++; s->out->indent++; ada_stmt_seq(s); s->out->indent--; s->loop_depth--;
        ada_expect_kw(s, "end"); ada_expect_kw(s, "loop"); ada_expect(s, ADA_SEMI, "';'");
        aft_emit_indent(s->out); aft_emit_text(s->out, "}\n");
        return;
    }
    if (ada_accept_kw(s, "for")) {
        char var[128]; aft_str_copy(var, sizeof(var), s->tok.text);
        ada_next(s);
        ada_expect_kw(s, "in");
        bool rev = ada_accept_kw(s, "reverse");
        char lo[256] = {0}, hi[256] = {0};
        Emitter tmp; Emitter *orig = s->out;
        aft_emit_init(&tmp, lo, sizeof(lo), orig->cpp, NULL); s->out = &tmp; ada_simple(s); s->out = orig;
        ada_expect(s, ADA_DOTDOT, "'..'");
        aft_emit_init(&tmp, hi, sizeof(hi), orig->cpp, NULL); s->out = &tmp; ada_simple(s); s->out = orig;
        ada_expect_kw(s, "loop");
        aft_emit_indent(s->out);
        int saved_syms = s->sym_count;
        ada_add_ex(s, var, var, NULL, ADAT_INT, 0, 0, 0, 0, 0, ADAT_INT, false, false, true, false);
        if (rev)
            aft_emit_text(s->out, "for (int %s = %s; %s >= %s; %s--) {\n", var, hi, var, lo, var);
        else
            aft_emit_text(s->out, "for (int %s = %s; %s <= %s; %s++) {\n", var, lo, var, hi, var);
        s->loop_depth++; s->out->indent++; ada_stmt_seq(s); s->out->indent--; s->loop_depth--;
        s->sym_count = saved_syms;
        ada_expect_kw(s, "end"); ada_expect_kw(s, "loop"); ada_expect(s, ADA_SEMI, "';'");
        aft_emit_indent(s->out); aft_emit_text(s->out, "}\n");
        return;
    }
    if (ada_accept_kw(s, "exit")) {
        if (s->loop_depth <= 0) { ada_fail(s, "exit outside loop"); return; }
        aft_emit_indent(s->out);
        if (ada_accept_kw(s, "when")) {
            aft_emit_text(s->out, "if ("); ada_expr(s); aft_emit_text(s->out, ") break;\n");
        } else {
            aft_emit_text(s->out, "break;\n");
        }
        ada_expect(s, ADA_SEMI, "';'");
        return;
    }
    if (ada_accept_kw(s, "return")) {
        aft_emit_indent(s->out); aft_emit_text(s->out, "return");
        if (s->tok.kind != ADA_SEMI) { aft_emit_text(s->out, " "); ada_expr(s); }
        aft_emit_text(s->out, ";\n");
        ada_expect(s, ADA_SEMI, "';'");
        return;
    }
    if (ada_accept_kw(s, "case")) {
        aft_emit_indent(s->out);
        aft_emit_text(s->out, "switch ("); ada_expr(s); aft_emit_text(s->out, ") {\n");
        ada_expect_kw(s, "is");
        while (!s->failed && ada_accept_kw(s, "when")) {
            if (ada_accept_kw(s, "others")) {
                aft_emit_indent(s->out); aft_emit_text(s->out, "default:\n");
            } else {
                for (;;) {
                    aft_emit_indent(s->out); aft_emit_text(s->out, "case ");
                    ada_simple(s);
                    aft_emit_text(s->out, ":\n");
                    if (s->tok.kind != ADA_BAR) break;
                    ada_next(s);
                }
            }
            ada_expect(s, ADA_ARROW, "'=>'");
            s->out->indent++; ada_stmt_seq(s);
            aft_emit_indent(s->out); aft_emit_text(s->out, "break;\n");
            s->out->indent--;
        }
        ada_expect_kw(s, "end"); ada_expect_kw(s, "case"); ada_expect(s, ADA_SEMI, "';'");
        aft_emit_indent(s->out); aft_emit_text(s->out, "}\n");
        return;
    }
    if (ada_accept_kw(s, "raise")) {
        aft_emit_indent(s->out);
        if (s->tok.kind == ADA_SEMI) {
            aft_emit_text(s->out, "aft_ada_raise(aft_ada_exc_code, aft_ada_exc_name);\n");
        } else {
            char ename[128]; aft_str_copy(ename, sizeof(ename), s->tok.text);
            int eid = ada_exc_id(s, ename);
            if (eid == 0) { ada_fail(s, "unknown exception '%s'", ename); return; }
            ada_next(s);
            aft_emit_text(s->out, "aft_ada_raise(%d, \"%s\");\n", eid, ename);
        }
        ada_expect(s, ADA_SEMI, "';'");
        return;
    }
    if (ada_accept_kw(s, "delay")) {
        aft_emit_indent(s->out);
        aft_emit_text(s->out, "aft_ada_delay((double)(");
        ada_expr(s);
        aft_emit_text(s->out, "));\n");
        ada_expect(s, ADA_SEMI, "';'");
        return;
    }
    if (ada_accept_kw(s, "pragma")) {
        char pn[128]; aft_str_copy(pn, sizeof(pn), s->tok.text); ada_next(s);
        if (s->tok.kind == ADA_LPAREN) {
            int depth = 1; ada_next(s);
            while (!s->failed && s->tok.kind != ADA_EOF && depth > 0) {
                if (s->tok.kind == ADA_LPAREN) depth++;
                else if (s->tok.kind == ADA_RPAREN) depth--;
                ada_next(s);
            }
        }
        ada_expect(s, ADA_SEMI, "';'");
        aft_emit_indent(s->out);
        aft_emit_text(s->out, "/* pragma %s */\n", pn);
        return;
    }
    if (ada_accept_kw(s, "accept")) {
        char ename[128]; aft_str_copy(ename, sizeof(ename), s->tok.text); ada_next(s);
        if (s->tok.kind == ADA_LPAREN) {
            int d = 1; ada_next(s);
            while (!s->failed && s->tok.kind != ADA_EOF && d > 0) {
                if (s->tok.kind == ADA_LPAREN) d++;
                else if (s->tok.kind == ADA_RPAREN) d--;
                ada_next(s);
            }
        }
        if (ada_accept_kw(s, "do")) {
            ada_stmt_seq(s);
            ada_expect_kw(s, "end");
            if (s->tok.kind == ADA_WORD) ada_next(s);
            ada_expect(s, ADA_SEMI, "';'");
        } else {
            ada_expect(s, ADA_SEMI, "';'");
            aft_emit_indent(s->out);
            aft_emit_text(s->out, "/* accept %s */\n", ename);
        }
        return;
    }
    if (ada_accept_kw(s, "select")) {
        ada_stmt_seq(s);
        ada_expect_kw(s, "end");
        ada_expect_kw(s, "select");
        ada_expect(s, ADA_SEMI, "';'");
        return;
    }
    if (s->tok.kind == ADA_WORD) {
        char name[128]; aft_str_copy(name, sizeof(name), s->tok.text);
        ada_next(s);
        char qual[256]; aft_str_copy(qual, sizeof(qual), name);
        char cname[256]; aft_str_copy(cname, sizeof(cname), name);
        AdaSym *sym = ada_find(s, name);
        if (s->tok.kind == ADA_DOT) {
            ada_next(s);
            char member[128]; aft_str_copy(member, sizeof(member), s->tok.text);
            ada_next(s);
            snprintf(qual, sizeof(qual), "%s.%s", name, member);
            AdaSym *qsym = ada_find(s, qual);
            if (qsym) {
                sym = qsym;
                aft_str_copy(cname, sizeof(cname), qsym->c_name);
            } else if (_stricmp(member, "all") == 0) {
                snprintf(cname, sizeof(cname), "(*%s)", sym ? sym->c_name : name);
            } else if (sym && sym->kind == ADAT_ACCESS) {
                snprintf(cname, sizeof(cname), "%.120s->%.120s", sym->c_name, member);
            } else {
                snprintf(cname, sizeof(cname), "%.120s.%.120s", sym ? sym->c_name : name, member);
            }
        } else if (sym) {
            aft_str_copy(cname, sizeof(cname), sym->c_name);
        }

        if (_stricmp(name, "New_Line") == 0) {
            if (s->tok.kind == ADA_LPAREN) { ada_next(s); ada_expect(s, ADA_RPAREN, "')'"); }
            ada_expect(s, ADA_SEMI, "';'");
            aft_emit_indent(s->out); aft_emit_text(s->out, "aft_ada_new_line();\n");
            return;
        }
        if (_stricmp(name, "Skip_Line") == 0) {
            if (s->tok.kind == ADA_LPAREN) { ada_next(s); ada_expect(s, ADA_RPAREN, "')'"); }
            ada_expect(s, ADA_SEMI, "';'");
            aft_emit_indent(s->out); aft_emit_text(s->out, "aft_ada_skip_line();\n");
            return;
        }
        if (_stricmp(name, "Create") == 0 || _stricmp(name, "Open") == 0) {
            bool is_create = _stricmp(name, "Create") == 0;
            ada_expect(s, ADA_LPAREN, "'('");
            char fvar[128]; aft_str_copy(fvar, sizeof(fvar), s->tok.text); ada_next(s);
            ada_expect(s, ADA_COMMA, "','");
            int wmode = is_create ? 1 : 0;
            if (ada_accept_kw(s, "Out_File")) wmode = 1;
            else if (ada_accept_kw(s, "In_File")) wmode = 0;
            else ada_next(s);
            ada_expect(s, ADA_COMMA, "','");
            aft_emit_indent(s->out);
            if (is_create) aft_emit_text(s->out, "%s = aft_ada_file_create(", fvar);
            else aft_emit_text(s->out, "%s = aft_ada_file_open(", fvar);
            ada_expr(s);
            if (!is_create) aft_emit_text(s->out, ", %d", wmode);
            aft_emit_text(s->out, ");\n");
            ada_expect(s, ADA_RPAREN, "')'");
            ada_expect(s, ADA_SEMI, "';'");
            return;
        }
        if (_stricmp(name, "Close") == 0) {
            ada_expect(s, ADA_LPAREN, "'('");
            aft_emit_indent(s->out);
            aft_emit_text(s->out, "aft_ada_file_close(&");
            ada_expr(s);
            aft_emit_text(s->out, ");\n");
            ada_expect(s, ADA_RPAREN, "')'");
            ada_expect(s, ADA_SEMI, "';'");
            return;
        }
        if (_stricmp(name, "Get") == 0) {
            ada_expect(s, ADA_LPAREN, "'('");
            char first[128]; aft_str_copy(first, sizeof(first), s->tok.text);
            AdaSym *fs = ada_find(s, first); ada_next(s);
            if (s->tok.kind == ADA_COMMA) {
                ada_next(s);
                char vname[128]; aft_str_copy(vname, sizeof(vname), s->tok.text);
                AdaSym *vs = ada_find(s, vname); ada_next(s);
                ada_expect(s, ADA_RPAREN, "')'"); ada_expect(s, ADA_SEMI, "';'");
                aft_emit_indent(s->out);
                if (vs && vs->kind == ADAT_FLOAT)
                    aft_emit_text(s->out, "aft_ada_fget_float(%s, &%s);\n", fs ? fs->c_name : first, vs->c_name);
                else
                    aft_emit_text(s->out, "aft_ada_fget_int(%s, &%s);\n", fs ? fs->c_name : first, vs ? vs->c_name : vname);
                return;
            }
            ada_expect(s, ADA_RPAREN, "')'"); ada_expect(s, ADA_SEMI, "';'");
            aft_emit_indent(s->out);
            if (fs && fs->kind == ADAT_FLOAT)
                aft_emit_text(s->out, "aft_ada_get_float(&%s);\n", fs->c_name);
            else
                aft_emit_text(s->out, "aft_ada_get_int(&%s);\n", fs ? fs->c_name : first);
            return;
        }
        if (_stricmp(name, "Get_Line") == 0) {
            ada_expect(s, ADA_LPAREN, "'('");
            char first[128]; aft_str_copy(first, sizeof(first), s->tok.text); ada_next(s);
            ada_expect(s, ADA_COMMA, "','");
            char second[128]; aft_str_copy(second, sizeof(second), s->tok.text); ada_next(s);
            if (s->tok.kind == ADA_COMMA) {
                ada_next(s);
                char third[128]; aft_str_copy(third, sizeof(third), s->tok.text); ada_next(s);
                ada_expect(s, ADA_RPAREN, "')'"); ada_expect(s, ADA_SEMI, "';'");
                aft_emit_indent(s->out);
                aft_emit_text(s->out, "aft_ada_fget_line(%s, %s, sizeof(%s), &%s);\n", first, second, second, third);
                return;
            }
            ada_expect(s, ADA_RPAREN, "')'"); ada_expect(s, ADA_SEMI, "';'");
            aft_emit_indent(s->out);
            aft_emit_text(s->out, "aft_ada_get_line(%s, sizeof(%s), &%s);\n", first, first, second);
            return;
        }
        if (_stricmp(name, "Put") == 0 || _stricmp(name, "Put_Line") == 0) {
            ada_expect(s, ADA_LPAREN, "'('");
            char first[1024] = {0};
            Emitter tmp; Emitter *orig = s->out;
            aft_emit_init(&tmp, first, sizeof(first), orig->cpp, NULL);
            s->out = &tmp;
            AdaTypeKind k = ada_expr(s);
            s->out = orig;
            if (s->tok.kind == ADA_COMMA) {
                /* Put(File, Expr) OR Put(Expr, Width => N) */
                ada_next(s);
                if (s->tok.kind == ADA_WORD &&
                    (_stricmp(s->tok.text, "Width") == 0 ||
                     _stricmp(s->tok.text, "Base") == 0 ||
                     _stricmp(s->tok.text, "Fore") == 0 ||
                     _stricmp(s->tok.text, "Aft") == 0 ||
                     _stricmp(s->tok.text, "Exp") == 0)) {
                    while (!s->failed && s->tok.kind != ADA_RPAREN && s->tok.kind != ADA_EOF)
                        ada_next(s);
                    ada_expect(s, ADA_RPAREN, "')'");
                    ada_expect(s, ADA_SEMI, "';'");
                    aft_emit_indent(s->out);
                    if (k == ADAT_FLOAT) aft_emit_text(s->out, "aft_ada_put_float(%s);\n", first);
                    else aft_emit_text(s->out, "aft_ada_put_int(%s);\n", first);
                    if (_stricmp(name, "Put_Line") == 0) {
                        aft_emit_indent(s->out); aft_emit_text(s->out, "aft_ada_new_line();\n");
                    }
                    return;
                }
                char val[1024] = {0};
                aft_emit_init(&tmp, val, sizeof(val), orig->cpp, NULL);
                s->out = &tmp;
                k = ada_expr(s);
                s->out = orig;
                ada_expect(s, ADA_RPAREN, "')'"); ada_expect(s, ADA_SEMI, "';'");
                aft_emit_indent(s->out);
                if (k == ADAT_STR) aft_emit_text(s->out, "fprintf(%s, \"%%s\", %s);\n", first, val);
                else if (k == ADAT_FLOAT) aft_emit_text(s->out, "fprintf(%s, \"%%g\", %s);\n", first, val);
                else aft_emit_text(s->out, "fprintf(%s, \"%%d\", %s);\n", first, val);
                if (_stricmp(name, "Put_Line") == 0) {
                    aft_emit_indent(s->out); aft_emit_text(s->out, "fputc('\\n', %s);\n", first);
                }
                return;
            }
            ada_expect(s, ADA_RPAREN, "')'");
            ada_expect(s, ADA_SEMI, "';'");
            aft_emit_indent(s->out);
            if (k == ADAT_STR) aft_emit_text(s->out, "aft_ada_put_str(%s);\n", first);
            else if (k == ADAT_FLOAT) aft_emit_text(s->out, "aft_ada_put_float(%s);\n", first);
            else if (k == ADAT_CHAR) aft_emit_text(s->out, "aft_ada_put_char(%s);\n", first);
            else aft_emit_text(s->out, "aft_ada_put_int(%s);\n", first);
            if (_stricmp(name, "Put_Line") == 0) {
                aft_emit_indent(s->out); aft_emit_text(s->out, "aft_ada_new_line();\n");
            }
            return;
        }
        if (s->tok.kind == ADA_LPAREN) {
            ada_next(s);
            if (sym && sym->kind == ADAT_ARR) {
                aft_emit_indent(s->out);
                aft_emit_text(s->out, "%s[aft_ada_index(", cname);
                ada_expr(s);
                aft_emit_text(s->out, ", %d, %d, \"%s\")]", sym->lb[0], sym->ub[0], name);
                if (sym->dims == 2 && s->tok.kind == ADA_COMMA) {
                    ada_next(s);
                    aft_emit_text(s->out, "[aft_ada_index(");
                    ada_expr(s);
                    aft_emit_text(s->out, ", %d, %d, \"%s\")]", sym->lb[1], sym->ub[1], name);
                }
                ada_expect(s, ADA_RPAREN, "')'");
                ada_expect(s, ADA_ASSIGN, "':='");
                aft_emit_text(s->out, " = ");
                ada_expr(s);
                aft_emit_text(s->out, ";\n");
                ada_expect(s, ADA_SEMI, "';'");
                return;
            }
            aft_emit_indent(s->out);
            (void)ada_emit_call(s, qual, cname);
            aft_emit_text(s->out, ";\n");
            ada_expect(s, ADA_SEMI, "';'");
            return;
        }
        if (s->tok.kind == ADA_ASSIGN) {
            ada_next(s);
            if (s->tok.kind == ADA_LPAREN && sym && (sym->kind == ADAT_ARR || sym->kind == ADAT_REC)) {
                ada_next(s);
                if (ada_emit_agg_assign(s, sym, cname)) {
                    ada_expect(s, ADA_SEMI, "';'");
                    return;
                }
            }
            aft_emit_indent(s->out);
            if (sym && sym->kind == ADAT_STR) {
                aft_emit_text(s->out, "snprintf(%s, sizeof(%s), \"%%s\", ", cname, cname);
                ada_expr(s);
                aft_emit_text(s->out, ");\n");
            } else {
                if (sym && sym->is_out) aft_emit_text(s->out, "(*%s) = ", cname);
                else aft_emit_text(s->out, "%s = ", cname);
                if (sym && sym->has_range && sym->ub[0] < INT_MAX) {
                    aft_emit_text(s->out, "aft_ada_range(");
                    ada_expr(s);
                    aft_emit_text(s->out, ", %d, %d, \"%s\");\n", sym->lb[0], sym->ub[0], name);
                } else {
                    ada_expr(s);
                    aft_emit_text(s->out, ";\n");
                }
            }
            ada_expect(s, ADA_SEMI, "';'");
            return;
        }
        aft_emit_indent(s->out); aft_emit_text(s->out, "%s();\n", cname);
        ada_expect(s, ADA_SEMI, "';'");
        return;
    }
    ada_fail(s, "unexpected statement token '%s'", s->tok.text);
}

static int ada_exc_id(AdaState *s, const char *name) {
    if (_stricmp(name, "Constraint_Error") == 0) return 1;
    if (_stricmp(name, "Numeric_Error") == 0) return 2;
    if (_stricmp(name, "Program_Error") == 0) return 3;
    if (_stricmp(name, "Storage_Error") == 0) return 4;
    if (_stricmp(name, "Tasking_Error") == 0) return 5;
    if (_stricmp(name, "Data_Error") == 0) return 6;
    if (_stricmp(name, "Name_Error") == 0) return 7;
    if (_stricmp(name, "End_Error") == 0) return 8;
    AdaSym *sym = ada_find(s, name);
    if (sym && sym->kind == ADAT_EXC) return sym->lb[0];
    return 0;
}

static int ada_find_rec(const AdaState *s, const char *type_name) {
    for (int i = s->rec_count - 1; i >= 0; i--)
        if (_stricmp(s->rec_types[i], type_name) == 0) return i;
    return -1;
}

static int ada_exc_id(AdaState *s, const char *name);
static bool ada_emit_agg_assign(AdaState *s, AdaSym *sym, const char *cname);
static void ada_stmt_seq(AdaState *s);

static void ada_parse_handled_body(AdaState *s, Emitter *out_e) {
    static char try_buf[65536];
    Emitter try_e;
    aft_emit_init(&try_e, try_buf, sizeof(try_buf), out_e->cpp, out_e->meta);
    try_e.indent = out_e->indent + 1;
    Emitter *orig = s->out;
    s->out = &try_e;
    ada_stmt_seq(s);
    if (!s->failed && ada_accept_kw(s, "exception")) {
        s->out = orig;
        aft_emit_indent(out_e);
        aft_emit_text(out_e, "if (setjmp(*aft_ada_exc_push()) == 0) {\n");
        aft_emit_text(out_e, "%s", try_buf);
        aft_emit_indent(out_e);
        aft_emit_text(out_e, "    aft_ada_exc_pop();\n");
        aft_emit_indent(out_e);
        aft_emit_text(out_e, "} else {\n");
        out_e->indent++;
        aft_emit_indent(out_e);
        aft_emit_text(out_e, "int _aft_exc = aft_ada_exc_code;\n");
        bool first_when = true;
        bool has_others = false;
        while (!s->failed && ada_accept_kw(s, "when")) {
            if (ada_accept_kw(s, "others")) {
                has_others = true;
                aft_emit_indent(out_e);
                aft_emit_text(out_e, "%s{\n", first_when ? "" : "else ");
            } else {
                aft_emit_indent(out_e);
                aft_emit_text(out_e, "%sif (", first_when ? "" : "else ");
                bool first_id = true;
                for (;;) {
                    char ename[128]; aft_str_copy(ename, sizeof(ename), s->tok.text);
                    int eid = ada_exc_id(s, ename);
                    if (eid == 0) { ada_fail(s, "unknown exception '%s'", ename); return; }
                    ada_next(s);
                    aft_emit_text(out_e, "%s_aft_exc == %d", first_id ? "" : " || ", eid);
                    first_id = false;
                    if (s->tok.kind != ADA_BAR) break;
                    ada_next(s);
                }
                aft_emit_text(out_e, ") {\n");
            }
            first_when = false;
            ada_expect(s, ADA_ARROW, "'=>'");
            out_e->indent++;
            s->out = out_e;
            ada_stmt_seq(s);
            out_e->indent--;
            aft_emit_indent(out_e);
            aft_emit_text(out_e, "}\n");
        }
        if (first_when) aft_emit_text(out_e, "(void)_aft_exc;\n");
        else if (!has_others) {
            aft_emit_indent(out_e);
            aft_emit_text(out_e, "else { aft_ada_raise(_aft_exc, aft_ada_exc_name); }\n");
        }
        out_e->indent--;
        aft_emit_indent(out_e);
        aft_emit_text(out_e, "}\n");
    } else {
        s->out = orig;
        /* Re-emit try_buf with out_e->indent (one level less) */
        const char *line = try_buf;
        while (*line) {
            const char *nl = strchr(line, '\n');
            if (strncmp(line, "    ", 4) == 0) line += 4;
            if (nl) {
                aft_emit_text(out_e, "%.*s\n", (int)(nl - line), line);
                line = nl + 1;
            } else {
                aft_emit_text(out_e, "%s", line);
                break;
            }
        }
    }
}

static bool ada_emit_agg_assign(AdaState *s, AdaSym *sym, const char *cname) {
    /* Expects '(' already consumed */
    if (!sym || (sym->kind != ADAT_ARR && sym->kind != ADAT_REC)) return false;
    if (sym->kind == ADAT_ARR && sym->dims == 1) {
        int len = sym->ub[0] - sym->lb[0] + 1;
        int idx = 0;
        while (!s->failed && s->tok.kind != ADA_RPAREN) {
            if (ada_accept_kw(s, "others")) {
                ada_expect(s, ADA_ARROW, "'=>'");
                char val[256] = {0};
                Emitter tmp; Emitter *orig = s->out;
                aft_emit_init(&tmp, val, sizeof(val), orig->cpp, NULL);
                s->out = &tmp; ada_expr(s); s->out = orig;
                aft_emit_indent(s->out);
                aft_emit_text(s->out, "for (int _ai = %d; _ai < %d; _ai++) %s[_ai] = %s;\n", idx, len, cname, val);
                break;
            }
            char val[256] = {0};
            Emitter tmp; Emitter *orig = s->out;
            aft_emit_init(&tmp, val, sizeof(val), orig->cpp, NULL);
            s->out = &tmp; ada_expr(s); s->out = orig;
            if (idx < len) {
                aft_emit_indent(s->out);
                aft_emit_text(s->out, "%s[%d] = %s;\n", cname, idx, val);
            }
            idx++;
            if (s->tok.kind != ADA_COMMA) break;
            ada_next(s);
        }
        ada_expect(s, ADA_RPAREN, "')'");
        return true;
    }
    if (sym->kind == ADAT_REC) {
        int ri = ada_find_rec(s, sym->type_name);
        int idx = 0;
        while (!s->failed && s->tok.kind != ADA_RPAREN) {
            char first[128] = {0};
            if (s->tok.kind == ADA_WORD) {
                aft_str_copy(first, sizeof(first), s->tok.text);
                const char *save_p = s->p; int save_l = s->line, save_c = s->col; AdaTok save_t = s->tok;
                ada_next(s);
                if (s->tok.kind == ADA_ARROW) {
                    ada_next(s);
                    aft_emit_indent(s->out);
                    aft_emit_text(s->out, "%s.%s = ", cname, first);
                    ada_expr(s);
                    aft_emit_text(s->out, ";\n");
                    idx++;
                    if (s->tok.kind != ADA_COMMA) break;
                    ada_next(s);
                    continue;
                }
                s->p = save_p; s->line = save_l; s->col = save_c; s->tok = save_t;
            }
            if (ri >= 0 && idx < s->rec_fcount[ri]) {
                aft_emit_indent(s->out);
                aft_emit_text(s->out, "%s.%s = ", cname, s->rec_fields[ri][idx]);
                ada_expr(s);
                aft_emit_text(s->out, ";\n");
            } else {
                ada_expr(s);
            }
            idx++;
            if (s->tok.kind != ADA_COMMA) break;
            ada_next(s);
        }
        ada_expect(s, ADA_RPAREN, "')'");
        return true;
    }
    return false;
}

static void ada_stmt_seq(AdaState *s) {
    while (!s->failed && s->tok.kind != ADA_EOF &&
           !ada_is(s, "end") && !ada_is(s, "elsif") && !ada_is(s, "else") &&
           !ada_is(s, "when") && !ada_is(s, "exception")) {
        ada_stmt(s);
    }
}

static void ada_parse_decls(AdaState *s, Emitter *decls, Emitter *procs) {
    while (!s->failed && !ada_is(s, "begin") && !ada_is(s, "end") && s->tok.kind != ADA_EOF) {
        if (ada_accept_kw(s, "pragma")) {
            char pn[128]; aft_str_copy(pn, sizeof(pn), s->tok.text); ada_next(s);
            if (s->tok.kind == ADA_LPAREN) {
                int depth = 1; ada_next(s);
                while (!s->failed && s->tok.kind != ADA_EOF && depth > 0) {
                    if (s->tok.kind == ADA_LPAREN) depth++;
                    else if (s->tok.kind == ADA_RPAREN) depth--;
                    ada_next(s);
                }
            }
            ada_expect(s, ADA_SEMI, "';'");
            aft_emit_text(decls, "/* pragma %s */\n", pn);
            continue;
        }
        if (ada_accept_kw(s, "generic")) {
            AdaGeneric *g = s->gen_count < 16 ? &s->gens[s->gen_count++] : NULL;
            if (g) memset(g, 0, sizeof(*g));
            while (!s->failed && s->tok.kind != ADA_EOF &&
                   !ada_is(s, "procedure") && !ada_is(s, "function")) {
                if (ada_accept_kw(s, "type")) {
                    if (g && g->fcount < 8) aft_str_copy(g->formals[g->fcount++], 128, s->tok.text);
                    while (!s->failed && s->tok.kind != ADA_SEMI && s->tok.kind != ADA_EOF) ada_next(s);
                    ada_expect(s, ADA_SEMI, "';'");
                    continue;
                }
                ada_next(s);
            }
            /* Capture raw subprogram text from current token through matching 'end [Name];' */
            const char *start = s->p - strlen(s->tok.text);
            if (start < s->src) start = s->src;
            if (ada_accept_kw(s, "procedure") || ada_accept_kw(s, "function")) {
                if (g) aft_str_copy(g->name, 128, s->tok.text);
                /* Check if this is a separate generic spec ending in ';' before the body */
                bool saw_is = false;
                while (!s->failed && s->tok.kind != ADA_EOF) {
                    if (ada_is(s, "is")) { saw_is = true; break; }
                    if (s->tok.kind == ADA_SEMI) {
                        /* Only treat top-level ';' (outside parens) as end of spec */
                        ada_next(s);
                        break;
                    }
                    if (s->tok.kind == ADA_LPAREN) {
                        int d = 1; ada_next(s);
                        while (!s->failed && s->tok.kind != ADA_EOF && d > 0) {
                            if (s->tok.kind == ADA_LPAREN) d++;
                            else if (s->tok.kind == ADA_RPAREN) d--;
                            ada_next(s);
                        }
                        continue;
                    }
                    ada_next(s);
                }
                if (!saw_is && (ada_is(s, "procedure") || ada_is(s, "function"))) {
                    /* Advance start to the body declaration */
                    start = s->p - strlen(s->tok.text);
                    if (start < s->src) start = s->src;
                    ada_next(s);
                }
                int begin_depth = 0;
                while (!s->failed && s->tok.kind != ADA_EOF) {
                    if (ada_is(s, "begin")) begin_depth++;
                    if (ada_is(s, "end")) {
                        ada_next(s);
                        if (begin_depth > 0) {
                            if (ada_is(s, "if") || ada_is(s, "loop") || ada_is(s, "case")) {
                                while (!s->failed && s->tok.kind != ADA_SEMI && s->tok.kind != ADA_EOF) ada_next(s);
                                ada_expect(s, ADA_SEMI, "';'");
                                continue;
                            }
                            begin_depth--;
                        }
                        if (begin_depth == 0) {
                            if (s->tok.kind == ADA_WORD) ada_next(s);
                            const char *semi_end = s->p;
                            ada_expect(s, ADA_SEMI, "';'");
                            if (g) {
                                size_t len = (size_t)(semi_end - start);
                                if (len >= sizeof(g->body)) len = sizeof(g->body) - 1;
                                memcpy(g->body, start, len);
                                g->body[len] = '\0';
                            }
                            break;
                        }
                    }
                    ada_next(s);
                }
            }
            continue;
        }
        if (ada_accept_kw(s, "task")) {
            if (ada_accept_kw(s, "body")) {
                char tname[128]; aft_str_copy(tname, sizeof(tname), s->tok.text); ada_next(s);
                ada_expect_kw(s, "is");
                if (s->task_count < 16) aft_str_copy(s->task_names[s->task_count++], 128, tname);
                aft_emit_text(procs, "static void %s__task_body(void) {\n", tname);
                procs->indent = 1;
                Emitter *saved = s->out;
                s->out = procs;
                ada_parse_decls(s, procs, NULL);
                ada_expect_kw(s, "begin");
                ada_parse_handled_body(s, procs);
                ada_expect_kw(s, "end");
                if (s->tok.kind == ADA_WORD) ada_next(s);
                ada_expect(s, ADA_SEMI, "';'");
                s->out = saved;
                procs->indent = 0;
                aft_emit_text(procs, "}\n\n");
                continue;
            }
            /* task spec: task Name; OR task Name is entry ...; end Name; */
            if (s->tok.kind == ADA_WORD) ada_next(s);
            if (ada_accept_kw(s, "is")) {
                while (!s->failed && s->tok.kind != ADA_EOF && !ada_is(s, "end")) ada_next(s);
                ada_expect_kw(s, "end");
                if (s->tok.kind == ADA_WORD) ada_next(s);
            }
            ada_expect(s, ADA_SEMI, "';'");
            continue;
        }
        if (ada_accept_kw(s, "type")) {
            char tname[128]; aft_str_copy(tname, sizeof(tname), s->tok.text); ada_next(s);
            char tcname[192]; ada_make_cname(s, tname, tcname, sizeof(tcname));
            char disc_names[8][128]; char disc_types[8][128]; int disc_n = 0;
            if (s->tok.kind == ADA_LPAREN) {
                ada_next(s);
                while (!s->failed && s->tok.kind != ADA_RPAREN) {
                    char dn[128]; aft_str_copy(dn, 128, s->tok.text); ada_next(s);
                    ada_expect(s, ADA_COLON, "':'");
                    char dtn[128] = {0};
                    AdaTypeKind dtk = ada_parse_type(s, NULL, NULL, NULL, NULL, NULL, dtn, sizeof(dtn));
                    if (s->tok.kind == ADA_ASSIGN) {
                        ada_next(s);
                        char dummy[128] = {0};
                        Emitter tmp; Emitter *orig = s->out;
                        aft_emit_init(&tmp, dummy, sizeof(dummy), orig->cpp, NULL);
                        s->out = &tmp; ada_expr(s); s->out = orig;
                    }
                    if (disc_n < 8) {
                        aft_str_copy(disc_names[disc_n], 128, dn);
                        aft_str_copy(disc_types[disc_n], 128, ada_ctype(dtk, dtn));
                        disc_n++;
                    }
                    if (s->tok.kind != ADA_SEMI) break;
                    ada_next(s);
                }
                ada_expect(s, ADA_RPAREN, "')'");
            }
            ada_expect_kw(s, "is");
            if (ada_accept_kw(s, "delta")) {
                while (!s->failed && s->tok.kind != ADA_SEMI && s->tok.kind != ADA_EOF) ada_next(s);
                ada_expect(s, ADA_SEMI, "';'");
                aft_emit_text(decls, "typedef double %s;\n", tcname);
                ada_add_ex(s, tname, tcname, tcname, ADAT_FLOAT, 0, 0, 0, 0, 0, ADAT_FLOAT, false, false, false, true);
                continue;
            }
            if (ada_accept_kw(s, "access")) {
                char target_tn[128] = {0};
                AdaTypeKind tk = ada_parse_type(s, NULL, NULL, NULL, NULL, NULL, target_tn, sizeof(target_tn));
                ada_expect(s, ADA_SEMI, "';'");
                const char *ct = target_tn[0] ? target_tn : ada_ctype(tk, NULL);
                aft_emit_text(decls, "typedef %s *%s;\n", ct, tcname);
                ada_add_ex(s, tname, tcname, ct, ADAT_ACCESS, 0, 0, 0, 0, 0, tk, false, false, false, true);
                continue;
            }
            int parent_ri = -1;
            if (ada_accept_kw(s, "new")) {
                char pname[128]; aft_str_copy(pname, sizeof(pname), s->tok.text); ada_next(s);
                AdaSym *psym = ada_find(s, pname);
                parent_ri = ada_find_rec(s, psym && psym->type_name[0] ? psym->type_name : pname);
                if (parent_ri < 0) { ada_fail(s, "unknown parent tagged type '%s'", pname); return; }
                ada_expect_kw(s, "with");
            }
            (void)ada_accept_kw(s, "tagged");
            if (s->tok.kind == ADA_LPAREN) {
                /* Enumeration */
                ada_next(s);
                aft_emit_text(decls, "typedef enum { ");
                int idx = 0;
                while (!s->failed && s->tok.kind == ADA_WORD) {
                    char lit[128]; aft_str_copy(lit, sizeof(lit), s->tok.text); ada_next(s);
                    if (idx > 0) aft_emit_text(decls, ", ");
                    aft_emit_text(decls, "%s", lit);
                    ada_add_ex(s, lit, lit, tcname, ADAT_ENUM, 0, idx, idx, 0, 0, ADAT_ENUM, false, false, true, false);
                    idx++;
                    if (s->tok.kind != ADA_COMMA) break;
                    ada_next(s);
                }
                ada_expect(s, ADA_RPAREN, "')'"); ada_expect(s, ADA_SEMI, "';'");
                aft_emit_text(decls, " } %s;\n", tcname);
                ada_add_ex(s, tname, tcname, tcname, ADAT_ENUM, 0, 0, idx > 0 ? idx - 1 : 0, 0, 0, ADAT_ENUM, true, false, false, true);
                continue;
            }
            if (ada_accept_kw(s, "range")) {
                int l = ada_parse_signed_int(s);
                ada_expect(s, ADA_DOTDOT, "'..'");
                int u = ada_parse_signed_int(s);
                ada_expect(s, ADA_SEMI, "';'");
                aft_emit_text(decls, "typedef int %s;\n", tcname);
                ada_add_ex(s, tname, tcname, tcname, ADAT_INT, 0, l, u, 0, 0, ADAT_INT, true, false, false, true);
                continue;
            }
            if (ada_accept_kw(s, "record")) {
                int ri = s->rec_count < 64 ? s->rec_count++ : -1;
                if (ri >= 0) {
                    aft_str_copy(s->rec_types[ri], 128, tcname);
                    s->rec_fcount[ri] = 0;
                }
                aft_emit_text(decls, "typedef struct {\n");
                decls->indent++;
                for (int di = 0; di < disc_n; di++) {
                    if (ri >= 0 && s->rec_fcount[ri] < 32) {
                        aft_str_copy(s->rec_fields[ri][s->rec_fcount[ri]], 128, disc_names[di]);
                        aft_str_copy(s->rec_ftypes[ri][s->rec_fcount[ri]], 128, disc_types[di]);
                        s->rec_fcount[ri]++;
                    }
                    aft_emit_indent(decls);
                    aft_emit_text(decls, "%s %s;\n", disc_types[di], disc_names[di]);
                }
                if (parent_ri >= 0) {
                    for (int pi = 0; pi < s->rec_fcount[parent_ri]; pi++) {
                        if (ri >= 0 && s->rec_fcount[ri] < 32) {
                            aft_str_copy(s->rec_fields[ri][s->rec_fcount[ri]], 128, s->rec_fields[parent_ri][pi]);
                            aft_str_copy(s->rec_ftypes[ri][s->rec_fcount[ri]], 128, s->rec_ftypes[parent_ri][pi]);
                            s->rec_fcount[ri]++;
                        }
                        aft_emit_indent(decls);
                        aft_emit_text(decls, "%s %s;\n", s->rec_ftypes[parent_ri][pi], s->rec_fields[parent_ri][pi]);
                    }
                }
                while (!s->failed && !ada_is(s, "end")) {
                    char fnames[8][128]; int fn = 0;
                    for (;;) {
                        aft_str_copy(fnames[fn++], 128, s->tok.text); ada_next(s);
                        if (s->tok.kind != ADA_COMMA) break;
                        ada_next(s);
                    }
                    ada_expect(s, ADA_COLON, "':'");
                    char ftn[128] = {0};
                    AdaTypeKind ftk = ada_parse_type(s, NULL, NULL, NULL, NULL, NULL, ftn, sizeof(ftn));
                    ada_expect(s, ADA_SEMI, "';'");
                    for (int i = 0; i < fn; i++) {
                        const char *fct = ada_ctype(ftk, ftn);
                        if (ri >= 0 && s->rec_fcount[ri] < 32) {
                            aft_str_copy(s->rec_fields[ri][s->rec_fcount[ri]], 128, fnames[i]);
                            aft_str_copy(s->rec_ftypes[ri][s->rec_fcount[ri]], 128, fct);
                            s->rec_fcount[ri]++;
                        }
                        aft_emit_indent(decls);
                        aft_emit_text(decls, "%s %s;\n", fct, fnames[i]);
                    }
                }
                ada_expect_kw(s, "end"); ada_expect_kw(s, "record"); ada_expect(s, ADA_SEMI, "';'");
                decls->indent--;
                aft_emit_text(decls, "} %s;\n", tcname);
                ada_add_ex(s, tname, tcname, tcname, ADAT_REC, 0, 0, 0, 0, 0, ADAT_REC, false, false, false, true);
                continue;
            }
            ada_fail(s, "unsupported Ada type definition for '%s'", tname);
            return;
        }
        if (ada_accept_kw(s, "subtype")) {
            char sname[128]; aft_str_copy(sname, sizeof(sname), s->tok.text); ada_next(s);
            char scname[192]; ada_make_cname(s, sname, scname, sizeof(scname));
            ada_expect_kw(s, "is");
            int lb[2], ub[2], dims = 0; AdaTypeKind elem = ADAT_INT; bool has_range = false;
            char tn[128] = {0};
            AdaTypeKind tk = ada_parse_type(s, &dims, lb, ub, &elem, &has_range, tn, sizeof(tn));
            ada_expect(s, ADA_SEMI, "';'");
            aft_emit_text(decls, "typedef %s %s;\n", ada_ctype(tk, tn), scname);
            ada_add_ex(s, sname, scname, scname, tk, dims, lb[0], ub[0], lb[1], ub[1], elem, has_range, false, false, true);
            continue;
        }
        if (ada_accept_kw(s, "package")) {
            bool is_body = ada_accept_kw(s, "body");
            (void)is_body;
            char pkg[128]; aft_str_copy(pkg, sizeof(pkg), s->tok.text); ada_next(s);
            ada_expect_kw(s, "is");
            char saved_pkg[128]; aft_str_copy(saved_pkg, sizeof(saved_pkg), s->pkg_prefix);
            aft_str_copy(s->pkg_prefix, sizeof(s->pkg_prefix), pkg);
            ada_parse_decls(s, decls, procs);
            ada_expect_kw(s, "end");
            if (s->tok.kind == ADA_WORD) ada_next(s);
            ada_expect(s, ADA_SEMI, "';'");
            aft_str_copy(s->pkg_prefix, sizeof(s->pkg_prefix), saved_pkg);
            continue;
        }
        if (ada_accept_kw(s, "procedure") || ada_accept_kw(s, "function")) {
            if (!procs) { ada_fail(s, "nested subprograms are not supported"); return; }
            char pname[128]; aft_str_copy(pname, sizeof(pname), s->tok.text); ada_next(s);
            char pcname[192]; ada_make_cname(s, pname, pcname, sizeof(pcname));
            char qual[256];
            if (s->pkg_prefix[0]) snprintf(qual, sizeof(qual), "%s.%s", s->pkg_prefix, pname);
            else aft_str_copy(qual, sizeof(qual), pname);
            char params[512] = {0};
            Emitter pbuf; aft_emit_init(&pbuf, params, sizeof(params), s->out->cpp, NULL);
            int saved_syms = s->sym_count;
            int p_idx = s->proc_count < 128 ? s->proc_count++ : -1;
            if (p_idx >= 0) {
                memset(&s->procs[p_idx], 0, sizeof(s->procs[p_idx]));
                aft_str_copy(s->procs[p_idx].name, 128, qual);
                aft_str_copy(s->procs[p_idx].c_name, 192, pcname);
            }
            s->scope++;
            if (s->tok.kind == ADA_LPAREN) {
                ada_next(s);
                int pc = 0;
                while (!s->failed && s->tok.kind != ADA_RPAREN) {
                    char pnames[8][128]; int pn = 0;
                    for (;;) {
                        aft_str_copy(pnames[pn++], 128, s->tok.text); ada_next(s);
                        if (s->tok.kind != ADA_COMMA) break;
                        ada_next(s);
                    }
                    ada_expect(s, ADA_COLON, "':'");
                    bool is_out = false;
                    if (ada_accept_kw(s, "in")) { if (ada_accept_kw(s, "out")) is_out = true; }
                    else if (ada_accept_kw(s, "out")) is_out = true;
                    char ptn[128] = {0};
                    AdaTypeKind ptk = ada_parse_type(s, NULL, NULL, NULL, NULL, NULL, ptn, sizeof(ptn));
                    char pdef[128] = {0}; bool has_def = false;
                    if (s->tok.kind == ADA_ASSIGN) {
                        ada_next(s); has_def = true;
                        Emitter tmp; Emitter *orig = s->out;
                        aft_emit_init(&tmp, pdef, sizeof(pdef), orig->cpp, NULL);
                        s->out = &tmp; ada_expr(s); s->out = orig;
                    }
                    for (int i = 0; i < pn; i++) {
                        if (p_idx >= 0 && pc < 32) {
                            aft_str_copy(s->procs[p_idx].pnames[pc], 128, pnames[i]);
                            s->procs[p_idx].pout[pc] = is_out;
                            s->procs[p_idx].has_def[pc] = has_def;
                            if (has_def) aft_str_copy(s->procs[p_idx].pdef[pc], 128, pdef);
                        }
                        if (pc++) aft_emit_text(&pbuf, ", ");
                        aft_emit_text(&pbuf, "%s %s%s", ada_ctype(ptk, ptn), is_out ? "*" : "", pnames[i]);
                        ada_add_ex(s, pnames[i], pnames[i], ptn, ptk, 0, 0, 0, 0, 0, ADAT_INT, false, is_out, false, false);
                    }
                    if (s->tok.kind != ADA_SEMI) break;
                    ada_next(s);
                }
                if (p_idx >= 0) s->procs[p_idx].pcount = pc;
                ada_expect(s, ADA_RPAREN, "')'");
            }
            if (p_idx >= 0) {
                int arity = s->procs[p_idx].pcount;
                for (int pi = 0; pi < p_idx; pi++) {
                    if (_stricmp(s->procs[pi].name, qual) == 0 && s->procs[pi].pcount != arity) {
                        snprintf(pcname, sizeof(pcname), "%.176s__a%d", s->procs[p_idx].c_name, arity);
                        aft_str_copy(s->procs[p_idx].c_name, 192, pcname);
                        break;
                    }
                }
            }
            AdaTypeKind ret = ADAT_VOID;
            char rtn[128] = {0};
            if (ada_accept_kw(s, "return")) {
                ret = ada_parse_type(s, NULL, NULL, NULL, NULL, NULL, rtn, sizeof(rtn));
            }
            if (s->tok.kind == ADA_SEMI) {
                /* Package specification declaration only */
                ada_next(s);
                aft_emit_text(procs, "static %s %s(%s);\n", ada_ctype(ret, rtn), pcname, params[0] ? params : "void");
                s->scope--;
                s->sym_count = saved_syms;
                continue;
            }
            if (ada_accept_kw(s, "is") && ada_accept_kw(s, "new")) {
                char gname[128]; aft_str_copy(gname, sizeof(gname), s->tok.text); ada_next(s);
                char actuals[8][128]; int ac = 0;
                if (s->tok.kind == ADA_LPAREN) {
                    ada_next(s);
                    while (!s->failed && s->tok.kind != ADA_RPAREN && ac < 8) {
                        aft_str_copy(actuals[ac++], 128, s->tok.text); ada_next(s);
                        if (s->tok.kind != ADA_COMMA) break;
                        ada_next(s);
                    }
                    ada_expect(s, ADA_RPAREN, "')'");
                }
                ada_expect(s, ADA_SEMI, "';'");
                AdaGeneric *g = NULL;
                for (int gi = s->gen_count - 1; gi >= 0; gi--)
                    if (_stricmp(s->gens[gi].name, gname) == 0) { g = &s->gens[gi]; break; }
                if (!g) { ada_fail(s, "unknown generic '%s'", gname); return; }
                char expanded[6144]; size_t ep = 0;
                const char *rp = g->body;
                while (*rp && ep + 1 < sizeof(expanded)) {
                    if (isalpha((unsigned char)*rp) || *rp == '_') {
                        char tok[128]; size_t tn = 0;
                        while (*rp && (isalnum((unsigned char)*rp) || *rp == '_')) {
                            if (tn + 1 < sizeof(tok)) tok[tn++] = *rp;
                            rp++;
                        }
                        tok[tn] = '\0';
                        const char *rep = tok;
                        if (_stricmp(tok, g->name) == 0) rep = pname;
                        else {
                            for (int fi = 0; fi < g->fcount && fi < ac; fi++)
                                if (_stricmp(tok, g->formals[fi]) == 0) { rep = actuals[fi]; break; }
                        }
                        size_t rl = strlen(rep);
                        if (ep + rl < sizeof(expanded)) { memcpy(expanded + ep, rep, rl); ep += rl; }
                    } else {
                        expanded[ep++] = *rp++;
                    }
                }
                expanded[ep] = '\0';
                const char *sv_src = s->src, *sv_p = s->p;
                int sv_l = s->line, sv_c = s->col; AdaTok sv_t = s->tok;
                s->src = expanded; s->p = expanded; s->line = sv_l; s->col = 1;
                ada_next(s);
                ada_parse_decls(s, decls, procs);
                s->src = sv_src; s->p = sv_p; s->line = sv_l; s->col = sv_c; s->tok = sv_t;
                s->scope--;
                s->sym_count = saved_syms;
                continue;
            }
            aft_emit_text(procs, "static %s %s(%s) {\n", ada_ctype(ret, rtn), pcname, params[0] ? params : "void");
            procs->indent = 1;
            Emitter *saved = s->out;
            s->out = procs;
            ada_parse_decls(s, procs, NULL);
            ada_expect_kw(s, "begin");
            ada_parse_handled_body(s, procs);
            ada_expect_kw(s, "end");
            if (s->tok.kind == ADA_WORD) ada_next(s);
            ada_expect(s, ADA_SEMI, "';'");
            s->out = saved;
            procs->indent = 0;
            aft_emit_text(procs, "}\n\n");
            s->scope--;
            s->sym_count = saved_syms;
            if (s->pkg_prefix[0]) {
                ada_add_ex(s, qual, pcname, rtn, ret, 0, 0, 0, 0, 0, ADAT_INT, false, false, false, false);
            }
            continue;
        }
        char names[16][128]; int nc = 0;
        for (;;) {
            if (s->tok.kind != ADA_WORD || nc >= 16) break;
            aft_str_copy(names[nc++], 128, s->tok.text); ada_next(s);
            if (s->tok.kind != ADA_COMMA) break;
            ada_next(s);
        }
        ada_expect(s, ADA_COLON, "':'");
        if (ada_accept_kw(s, "exception")) {
            ada_expect(s, ADA_SEMI, "';'");
            for (int i = 0; i < nc; i++) {
                int eid = 100 + s->next_exc_id++;
                ada_add_ex(s, names[i], names[i], NULL, ADAT_EXC, 0, eid, eid, 0, 0, ADAT_EXC, false, false, true, false);
            }
            continue;
        }
        bool is_const = ada_accept_kw(s, "constant");
        int lb[2], ub[2], dims = 0; AdaTypeKind elem = ADAT_INT; bool has_range = false;
        char tn[128] = {0};
        AdaTypeKind tk = ada_parse_type(s, &dims, lb, ub, &elem, &has_range, tn, sizeof(tn));
        char init[256] = {0};
        if (s->tok.kind == ADA_ASSIGN) {
            ada_next(s);
            Emitter tmp; Emitter *orig = s->out;
            aft_emit_init(&tmp, init, sizeof(init), orig->cpp, NULL);
            s->out = &tmp; ada_expr(s); s->out = orig;
        }
        ada_expect(s, ADA_SEMI, "';'");
        for (int i = 0; i < nc; i++) {
            char vcname[192]; ada_make_cname(s, names[i], vcname, sizeof(vcname));
            aft_emit_indent(decls);
            if (tk == ADAT_ARR) {
                if (dims == 2)
                    aft_emit_text(decls, "%s%s %s[%d][%d];\n", s->scope == 0 ? "static " : "",
                                  ada_ctype(elem, NULL), vcname, ub[0] - lb[0] + 1, ub[1] - lb[1] + 1);
                else
                    aft_emit_text(decls, "%s%s %s[%d];\n", s->scope == 0 ? "static " : "",
                                  ada_ctype(elem, NULL), vcname, ub[0] - lb[0] + 1);
            } else if (tk == ADAT_STR) {
                if (init[0]) aft_emit_text(decls, "%schar %s[%d] = %s;\n", s->scope == 0 ? "static " : "", vcname, ub[0] - lb[0] + 2, init);
                else aft_emit_text(decls, "%schar %s[%d] = \"\";\n", s->scope == 0 ? "static " : "", vcname, ub[0] - lb[0] + 2);
            } else if (tk == ADAT_REC) {
                aft_emit_text(decls, "%s%s %s;\n", s->scope == 0 ? "static " : "", ada_ctype(tk, tn), vcname);
            } else {
                aft_emit_text(decls, "%s%s%s %s = %s;\n",
                              s->scope == 0 ? "static " : "",
                              is_const ? "const " : "",
                              ada_ctype(tk, tn), vcname, init[0] ? init : "0");
            }
            ada_add_ex(s, names[i], vcname, tn, tk, dims, lb[0], ub[0], lb[1], ub[1], elem, has_range, false, is_const, false);
            if (s->pkg_prefix[0]) {
                char qual[256]; snprintf(qual, sizeof(qual), "%.127s.%.127s", s->pkg_prefix, names[i]);
                ada_add_ex(s, qual, vcname, tn, tk, dims, lb[0], ub[0], lb[1], ub[1], elem, has_range, false, is_const, false);
            }
        }
    }
}

static bool ada_try_load_unit_file(AdaState *s, const char *path,
                                   Emitter *decls, Emitter *procs) {
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 0 || sz > 262144) { fclose(f); return false; }
    char *buf = (char *)malloc((size_t)sz + 1);
    if (!buf) { fclose(f); return false; }
    size_t nr = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    buf[nr] = '\0';
    const char *sv_src = s->src, *sv_p = s->p;
    int sv_l = s->line, sv_c = s->col; AdaTok sv_t = s->tok;
    s->src = buf; s->p = buf; s->line = 1; s->col = 1;
    ada_next(s);
    ada_parse_decls(s, decls, procs);
    s->src = sv_src; s->p = sv_p; s->line = sv_l; s->col = sv_c; s->tok = sv_t;
    free(buf);
    return !s->failed;
}

static bool ada_try_load_unit(AdaState *s, const char *unit,
                              Emitter *decls, Emitter *procs) {
    if (!unit || !unit[0] || strchr(unit, '/') || strchr(unit, '\\') ||
        strstr(unit, ".."))
        return false;
    char base[160]; size_t i = 0;
    for (; unit[i] && i + 1 < sizeof(base); i++)
        base[i] = unit[i] == '.' ? '-' : (char)tolower((unsigned char)unit[i]);
    base[i] = '\0';
    const char *dirs[2]; int nd = 0;
    const char *envp = getenv("AFT_ADA_PATH");
    if (envp && envp[0]) dirs[nd++] = envp;
    dirs[nd++] = ".";
    bool loaded = false;
    for (int di = 0; di < nd; di++) {
        char path[512];
        snprintf(path, sizeof(path), "%s/%s.ads", dirs[di], base);
        if (ada_try_load_unit_file(s, path, decls, procs)) loaded = true;
        snprintf(path, sizeof(path), "%s/%s.adb", dirs[di], base);
        if (ada_try_load_unit_file(s, path, decls, procs)) loaded = true;
        if (loaded) return true;
    }
    return false;
}

bool aft_transpile_ada_ex(const char *source, bool cpp_output,
                          char *output, size_t output_size,
                          char *diagnostic, size_t diagnostic_size,
                          AftTranslationMetadata *meta) {
    if (!aft_validate_api_buffers(source, output, output_size, diagnostic,
                                  diagnostic_size, meta))
        return false;

    static char decls_buf[32768], procs_buf[65536], body_buf[65536];
    Emitter decls, procs, body, out;
    aft_emit_init(&decls, decls_buf, sizeof(decls_buf), cpp_output, NULL);
    aft_emit_init(&procs, procs_buf, sizeof(procs_buf), cpp_output, NULL);
    aft_emit_init(&body, body_buf, sizeof(body_buf), cpp_output, meta);
    decls.indent = 0; procs.indent = 0; body.indent = 1;

    AdaState *sp = (AdaState *)calloc(1, sizeof(AdaState));
    if (!sp) {
        snprintf(diagnostic, diagnostic_size, "Out of memory allocating Ada transpiler state");
        return false;
    }
#define s (*sp)
    s.src = source; s.p = source; s.line = 1; s.col = 1;
    s.diag = diagnostic; s.diag_size = diagnostic_size;
    s.out = &body;
    ada_next(&s);

    while (!s.failed && (ada_is(&s, "with") || ada_is(&s, "use"))) {
        bool is_with = ada_accept_kw(&s, "with");
        if (!is_with) ada_next(&s);
        char unit[128] = {0};
        for (;;) {
            if (s.tok.kind == ADA_WORD) {
                size_t used = strlen(unit);
                size_t token_length = strlen(s.tok.text);
                size_t separator_length = unit[0] ? 1 : 0;
                if (used + separator_length + token_length >= sizeof(unit)) {
                    ada_fail(&s, "Ada unit name is too long");
                    break;
                }
                if (separator_length) unit[used++] = '.';
                memcpy(unit + used, s.tok.text, token_length + 1);
                ada_next(&s);
            }
            if (s.tok.kind == ADA_DOT) ada_next(&s);
            else break;
        }
        if (is_with && _stricmp(unit, "Ada.Text_IO") != 0 &&
            _stricmp(unit, "Text_IO") != 0 &&
            _stricmp(unit, "Ada.Integer_Text_IO") != 0 &&
            _stricmp(unit, "Ada.Float_Text_IO") != 0) {
            if (!ada_try_load_unit(&s, unit, &decls, &procs)) {
                ada_fail(&s, "unsupported external Ada package '%s'", unit);
                break;
            }
        }
        ada_expect(&s, ADA_SEMI, "';'");
    }

    if (!s.failed && !ada_accept_kw(&s, "procedure")) {
        ada_fail(&s, "expected top-level procedure");
    }
    if (!s.failed) {
        aft_str_copy(s.main_name, sizeof(s.main_name), s.tok.text);
        ada_next(&s);
        ada_expect_kw(&s, "is");
    }
    if (!s.failed) ada_parse_decls(&s, &decls, &procs);
    if (!s.failed) ada_expect_kw(&s, "begin");
    if (!s.failed) ada_parse_handled_body(&s, &body);
    if (!s.failed) ada_expect_kw(&s, "end");
    if (!s.failed && s.tok.kind == ADA_WORD) ada_next(&s);
    if (!s.failed) ada_expect(&s, ADA_SEMI, "';'");

    if (s.failed) {
        aft_meta_mark(meta, s.tok.line, s.tok.col, AFT_CONFIDENCE_MANUAL);
        free(sp);
        return false;
    }

    aft_emit_init(&out, output, output_size, cpp_output, NULL);
    aft_emit_text(&out, "// Transpiled by AFT from Ada (%s)\n", s.main_name);
    aft_emit_lines(&out, ada_runtime_prelude,
                   sizeof(ada_runtime_prelude) / sizeof(ada_runtime_prelude[0]));
    if (decls.length) aft_emit_text(&out, "%s\n", decls_buf);
    if (procs.length) aft_emit_text(&out, "%s", procs_buf);
    aft_emit_text(&out, "int main(void) {\n");
    for (int ti = 0; ti < s.task_count; ti++)
        aft_emit_text(&out, "    %s__task_body();\n", s.task_names[ti]);
    aft_emit_text(&out, "%s    return 0;\n}\n", body_buf);
    free(sp);
#undef s

    if (out.overflow || out.length >= output_size) {
        snprintf(diagnostic, diagnostic_size, "Generated Ada output exceeds buffer");
        return false;
    }
    return true;
}

bool aft_transpile_ada(const char *source, bool cpp_output,
                       char *output, size_t output_size,
                       char *diagnostic, size_t diagnostic_size) {
    return aft_transpile_ada_ex(source, cpp_output, output, output_size,
                                diagnostic, diagnostic_size, NULL);
}

void aft_collect_ada_diagnostics(const char *source,
                                 AftDiagnostics *diagnostics) {
    if (!diagnostics) return;
    memset(diagnostics, 0, sizeof(*diagnostics));
    static char out[65536];
    char diag[512] = {0};
    if (!aft_transpile_ada(source, true, out, sizeof(out), diag, sizeof(diag))) {
        int line = 1, col = 1;
        sscanf(diag, "Line %d, column %d", &line, &col);
        aft_diag_add(diagnostics, AFT_DIAG_ERROR, line, col, diag);
    }
}
