#define _CRT_SECURE_NO_WARNINGS
#include "transpiler_internal.h"
#include "modula2_runtime_prelude.h"

#include <limits.h>

typedef enum {
    M2_EOF, M2_WORD, M2_INT, M2_REAL, M2_STR, M2_CHAR,
    M2_ASSIGN, M2_EQ, M2_NE, M2_LT, M2_LE, M2_GT, M2_GE,
    M2_PLUS, M2_MINUS, M2_STAR, M2_SLASH,
    M2_LPAREN, M2_RPAREN, M2_LBRACK, M2_RBRACK,
    M2_COMMA, M2_SEMI, M2_COLON, M2_DOT, M2_DOTDOT, M2_BAR
} M2TokKind;

typedef struct {
    M2TokKind kind;
    char text[256];
    int line;
    int col;
} M2Tok;

typedef enum {
    M2T_INT, M2T_CARD, M2T_REAL, M2T_BOOL, M2T_CHAR, M2T_STR, M2T_ARR, M2T_REC, M2T_VOID
} M2TypeKind;

typedef struct {
    char name[128];
    M2TypeKind kind;
    int lb, ub;
    M2TypeKind elem;
    bool is_var;
    bool is_const;
    char const_val[128];
    int scope;
} M2Sym;

typedef struct {
    const char *src;
    const char *p;
    int line;
    int col;
    M2Tok tok;
    char *diag;
    size_t diag_size;
    bool failed;
    Emitter *out;
    M2Sym syms[256];
    int sym_count;
    int scope;
    char mod_name[128];
    int loop_depth;
    char proc_names[32][128];
    bool proc_var[32][16];
    int proc_count;
} M2State;

static void m2_fail(M2State *s, const char *fmt, ...) {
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

static char m2_get(M2State *s) {
    char c = *s->p;
    if (!c) return '\0';
    s->p++;
    if (c == '\n') { s->line++; s->col = 1; }
    else s->col++;
    return c;
}

static void m2_skip_ws_comments(M2State *s) {
    for (;;) {
        while (*s->p && isspace((unsigned char)*s->p)) m2_get(s);
        if (s->p[0] == '(' && s->p[1] == '*') {
            m2_get(s); m2_get(s);
            int depth = 1;
            while (*s->p && depth > 0) {
                if (s->p[0] == '(' && s->p[1] == '*') { m2_get(s); m2_get(s); depth++; }
                else if (s->p[0] == '*' && s->p[1] == ')') { m2_get(s); m2_get(s); depth--; }
                else m2_get(s);
            }
            if (depth > 0) { m2_fail(s, "unterminated comment"); return; }
            continue;
        }
        break;
    }
}

static void m2_next(M2State *s) {
    m2_skip_ws_comments(s);
    s->tok.line = s->line;
    s->tok.col = s->col;
    s->tok.text[0] = '\0';
    if (!*s->p) { s->tok.kind = M2_EOF; return; }

    char c = *s->p;
    if (isalpha((unsigned char)c) || c == '_') {
        size_t n = 0;
        while (*s->p && (isalnum((unsigned char)*s->p) || *s->p == '_')) {
            char ch = m2_get(s);
            if (n + 1 < sizeof(s->tok.text)) s->tok.text[n++] = ch;
        }
        s->tok.text[n] = '\0';
        s->tok.kind = M2_WORD;
        return;
    }
    if (isdigit((unsigned char)c)) {
        size_t n = 0;
        bool is_real = false;
        while (*s->p && isdigit((unsigned char)*s->p)) {
            char ch = m2_get(s);
            if (n + 1 < sizeof(s->tok.text)) s->tok.text[n++] = ch;
        }
        if (s->p[0] == '.' && s->p[1] != '.') {
            is_real = true;
            s->tok.text[n++] = m2_get(s);
            while (*s->p && isdigit((unsigned char)*s->p)) {
                char ch = m2_get(s);
                if (n + 1 < sizeof(s->tok.text)) s->tok.text[n++] = ch;
            }
        }
        s->tok.text[n] = '\0';
        s->tok.kind = is_real ? M2_REAL : M2_INT;
        return;
    }
    if (c == '"' || c == '\'') {
        char q = m2_get(s);
        size_t n = 0;
        while (*s->p && *s->p != q) {
            char ch = m2_get(s);
            if (n + 1 < sizeof(s->tok.text)) s->tok.text[n++] = ch;
        }
        if (*s->p == q) m2_get(s);
        else { m2_fail(s, "unterminated string literal"); return; }
        s->tok.text[n] = '\0';
        s->tok.kind = (q == '\'' && n == 1) ? M2_CHAR : M2_STR;
        return;
    }

    m2_get(s);
    s->tok.text[0] = c; s->tok.text[1] = '\0';
    switch (c) {
        case ':':
            if (*s->p == '=') { m2_get(s); s->tok.kind = M2_ASSIGN; strcpy(s->tok.text, ":="); }
            else s->tok.kind = M2_COLON;
            break;
        case '=': s->tok.kind = M2_EQ; break;
        case '#': s->tok.kind = M2_NE; break;
        case '<':
            if (*s->p == '=') { m2_get(s); s->tok.kind = M2_LE; strcpy(s->tok.text, "<="); }
            else if (*s->p == '>') { m2_get(s); s->tok.kind = M2_NE; strcpy(s->tok.text, "<>"); }
            else s->tok.kind = M2_LT;
            break;
        case '>':
            if (*s->p == '=') { m2_get(s); s->tok.kind = M2_GE; strcpy(s->tok.text, ">="); }
            else s->tok.kind = M2_GT;
            break;
        case '+': s->tok.kind = M2_PLUS; break;
        case '-': s->tok.kind = M2_MINUS; break;
        case '*': s->tok.kind = M2_STAR; break;
        case '/': s->tok.kind = M2_SLASH; break;
        case '(': s->tok.kind = M2_LPAREN; break;
        case ')': s->tok.kind = M2_RPAREN; break;
        case '[': s->tok.kind = M2_LBRACK; break;
        case ']': s->tok.kind = M2_RBRACK; break;
        case ',': s->tok.kind = M2_COMMA; break;
        case ';': s->tok.kind = M2_SEMI; break;
        case '|': s->tok.kind = M2_BAR; break;
        case '.':
            if (*s->p == '.') { m2_get(s); s->tok.kind = M2_DOTDOT; strcpy(s->tok.text, ".."); }
            else s->tok.kind = M2_DOT;
            break;
        default:
            m2_fail(s, "unexpected character '%c'", c);
            s->tok.kind = M2_EOF;
            break;
    }
}

static bool m2_is(const M2State *s, const char *kw) {
    return s->tok.kind == M2_WORD && strcmp(s->tok.text, kw) == 0;
}

static bool m2_accept_kw(M2State *s, const char *kw) {
    if (m2_is(s, kw)) { m2_next(s); return true; }
    return false;
}

static bool m2_expect(M2State *s, M2TokKind k, const char *what) {
    if (s->tok.kind == k) { m2_next(s); return true; }
    m2_fail(s, "expected %s, got '%s'", what, s->tok.text);
    return false;
}

static bool m2_expect_kw(M2State *s, const char *kw) {
    if (m2_is(s, kw)) { m2_next(s); return true; }
    m2_fail(s, "expected '%s', got '%s'", kw, s->tok.text);
    return false;
}

static M2Sym *m2_find(M2State *s, const char *name) {
    for (int i = s->sym_count - 1; i >= 0; i--)
        if (strcmp(s->syms[i].name, name) == 0) return &s->syms[i];
    return NULL;
}

static void m2_add(M2State *s, const char *name, M2TypeKind kind, int lb, int ub,
                   M2TypeKind elem, bool is_var, bool is_const, const char *cval) {
    if (s->sym_count >= 256) { m2_fail(s, "too many symbols"); return; }
    M2Sym *sym = &s->syms[s->sym_count++];
    memset(sym, 0, sizeof(*sym));
    aft_str_copy(sym->name, sizeof(sym->name), name);
    sym->kind = kind;
    sym->lb = lb;
    sym->ub = ub;
    sym->elem = elem;
    sym->is_var = is_var;
    sym->is_const = is_const;
    if (cval) aft_str_copy(sym->const_val, sizeof(sym->const_val), cval);
    sym->scope = s->scope;
}

static const char *m2_ctype(M2TypeKind k) {
    switch (k) {
        case M2T_INT: return "int";
        case M2T_CARD: return "unsigned int";
        case M2T_REAL: return "double";
        case M2T_BOOL: return "int";
        case M2T_CHAR: return "char";
        case M2T_STR: return "const char *";
        default: return "void";
    }
}

static M2TypeKind m2_parse_type(M2State *s, int *lb, int *ub, M2TypeKind *elem) {
    if (lb) *lb = 0;
    if (ub) *ub = 0;
    if (elem) *elem = M2T_INT;
    if (m2_accept_kw(s, "INTEGER")) return M2T_INT;
    if (m2_accept_kw(s, "CARDINAL")) return M2T_CARD;
    if (m2_accept_kw(s, "REAL") || m2_accept_kw(s, "LONGREAL")) return M2T_REAL;
    if (m2_accept_kw(s, "BOOLEAN")) return M2T_BOOL;
    if (m2_accept_kw(s, "CHAR")) return M2T_CHAR;
    if (m2_accept_kw(s, "ARRAY")) {
        if (!m2_expect(s, M2_LBRACK, "'['")) return M2T_INT;
        int l = atoi(s->tok.text);
        if (s->tok.kind == M2_INT) m2_next(s);
        else { m2_fail(s, "expected integer lower bound"); return M2T_INT; }
        if (!m2_expect(s, M2_DOTDOT, "'..'")) return M2T_INT;
        int u = atoi(s->tok.text);
        if (s->tok.kind == M2_INT) m2_next(s);
        else { m2_fail(s, "expected integer upper bound"); return M2T_INT; }
        if (!m2_expect(s, M2_RBRACK, "']'")) return M2T_INT;
        if (!m2_expect_kw(s, "OF")) return M2T_INT;
        M2TypeKind et = m2_parse_type(s, NULL, NULL, NULL);
        if (u < l) { m2_fail(s, "array upper bound < lower bound"); return M2T_INT; }
        if (lb) *lb = l;
        if (ub) *ub = u;
        if (elem) *elem = et;
        return M2T_ARR;
    }
    if (m2_is(s, "POINTER") || m2_is(s, "SET") || m2_is(s, "PROCEDURE")) {
        m2_fail(s, "unsupported-by-design Modula-2 type '%s'; requires explicit ABI metadata", s->tok.text);
        return M2T_INT;
    }
    m2_fail(s, "unknown Modula-2 type '%s'", s->tok.text);
    return M2T_INT;
}

static void m2_emit_cstr(Emitter *e, const char *txt) {
    aft_emit_text(e, "\"");
    for (const char *p = txt; *p; p++) {
        if (*p == '"' || *p == '\\') aft_emit_text(e, "\\%c", *p);
        else if (*p == '\n') aft_emit_text(e, "\\n");
        else aft_emit_text(e, "%c", *p);
    }
    aft_emit_text(e, "\"");
}

static void m2_expr(M2State *s);

static void m2_emit_designator(M2State *s, const char *name) {
    M2Sym *sym = m2_find(s, name);
    if (s->tok.kind == M2_LBRACK) {
        m2_next(s);
        aft_emit_text(s->out, "%s[aft_m2_index(", name);
        m2_expr(s);
        aft_emit_text(s->out, ", %d, %d, \"%s\")]",
                      sym ? sym->lb : 0, sym ? sym->ub : 0, name);
        m2_expect(s, M2_RBRACK, "']'");
    } else if (sym && sym->is_var) {
        aft_emit_text(s->out, "(*%s)", name);
    } else {
        aft_emit_text(s->out, "%s", name);
    }
}

static void m2_primary(M2State *s) {
    if (s->failed) return;
    if (s->tok.kind == M2_INT || s->tok.kind == M2_REAL) {
        aft_emit_text(s->out, "%s", s->tok.text);
        m2_next(s);
    } else if (s->tok.kind == M2_STR) {
        m2_emit_cstr(s->out, s->tok.text);
        m2_next(s);
    } else if (s->tok.kind == M2_CHAR) {
        aft_emit_text(s->out, "'%c'", s->tok.text[0]);
        m2_next(s);
    } else if (m2_accept_kw(s, "TRUE")) {
        aft_emit_text(s->out, "1");
    } else if (m2_accept_kw(s, "FALSE")) {
        aft_emit_text(s->out, "0");
    } else if (m2_accept_kw(s, "NOT")) {
        aft_emit_text(s->out, "!(");
        m2_primary(s);
        aft_emit_text(s->out, ")");
    } else if (s->tok.kind == M2_LPAREN) {
        m2_next(s);
        aft_emit_text(s->out, "(");
        m2_expr(s);
        aft_emit_text(s->out, ")");
        m2_expect(s, M2_RPAREN, "')'");
    } else if (s->tok.kind == M2_WORD) {
        char name[128];
        aft_str_copy(name, sizeof(name), s->tok.text);
        m2_next(s);
        if (s->tok.kind == M2_LPAREN) {
            m2_next(s);
            if (strcmp(name, "ABS") == 0) aft_emit_text(s->out, "fabs(");
            else if (strcmp(name, "ORD") == 0) aft_emit_text(s->out, "(int)(");
            else if (strcmp(name, "CHR") == 0) aft_emit_text(s->out, "(char)(");
            else aft_emit_text(s->out, "%s(", name);
            int argc = 0;
            if (s->tok.kind != M2_RPAREN) {
                for (;;) {
                    if (argc++) aft_emit_text(s->out, ", ");
                    m2_expr(s);
                    if (s->tok.kind != M2_COMMA) break;
                    m2_next(s);
                }
            }
            m2_expect(s, M2_RPAREN, "')'");
            aft_emit_text(s->out, ")");
        } else {
            m2_emit_designator(s, name);
        }
    } else {
        m2_fail(s, "unexpected token '%s' in expression", s->tok.text);
    }
}

static void m2_unary(M2State *s) {
    if (s->tok.kind == M2_MINUS) {
        m2_next(s);
        aft_emit_text(s->out, "-(");
        m2_primary(s);
        aft_emit_text(s->out, ")");
    } else if (s->tok.kind == M2_PLUS) {
        m2_next(s);
        m2_primary(s);
    } else {
        m2_primary(s);
    }
}

static void m2_term(M2State *s) {
    if (s->failed) return;
    char lhs[1024] = {0};
    Emitter tmp;
    char *saved_out = s->out->output;
    size_t saved_cap = s->out->capacity, saved_len = s->out->length;
    int saved_line = s->out->current_line;
    bool saved_ovf = s->out->overflow;
    aft_emit_init(&tmp, lhs, sizeof(lhs), s->out->cpp, NULL);
    Emitter *orig = s->out;
    s->out = &tmp;
    m2_unary(s);
    s->out = orig;
    (void)saved_out; (void)saved_cap; (void)saved_len; (void)saved_line; (void)saved_ovf;

    while (!s->failed && (s->tok.kind == M2_STAR || s->tok.kind == M2_SLASH ||
                          m2_is(s, "DIV") || m2_is(s, "MOD"))) {
        if (m2_accept_kw(s, "DIV")) {
            char rhs[1024] = {0};
            aft_emit_init(&tmp, rhs, sizeof(rhs), orig->cpp, NULL);
            s->out = &tmp; m2_unary(s); s->out = orig;
            char comb[2112];
            snprintf(comb, sizeof(comb), "aft_m2_div(%s, %s)", lhs, rhs);
            aft_str_copy(lhs, sizeof(lhs), comb);
        } else if (m2_accept_kw(s, "MOD")) {
            char rhs[1024] = {0};
            aft_emit_init(&tmp, rhs, sizeof(rhs), orig->cpp, NULL);
            s->out = &tmp; m2_unary(s); s->out = orig;
            char comb[2112];
            snprintf(comb, sizeof(comb), "aft_m2_mod(%s, %s)", lhs, rhs);
            aft_str_copy(lhs, sizeof(lhs), comb);
        } else {
            char op = s->tok.text[0];
            m2_next(s);
            char rhs[1024] = {0};
            aft_emit_init(&tmp, rhs, sizeof(rhs), orig->cpp, NULL);
            s->out = &tmp; m2_unary(s); s->out = orig;
            char comb[2112];
            snprintf(comb, sizeof(comb), "(%s %c %s)", lhs, op, rhs);
            aft_str_copy(lhs, sizeof(lhs), comb);
        }
    }
    aft_emit_text(s->out, "%s", lhs);
}

static void m2_simple_expr(M2State *s) {
    m2_term(s);
    while (!s->failed && (s->tok.kind == M2_PLUS || s->tok.kind == M2_MINUS ||
                          m2_is(s, "OR"))) {
        if (m2_accept_kw(s, "OR")) {
            aft_emit_text(s->out, " || ");
            m2_term(s);
        } else {
            char op = s->tok.text[0];
            m2_next(s);
            aft_emit_text(s->out, " %c ", op);
            m2_term(s);
        }
    }
}

static void m2_and_expr(M2State *s) {
    m2_simple_expr(s);
    while (!s->failed && m2_accept_kw(s, "AND")) {
        aft_emit_text(s->out, " && ");
        m2_simple_expr(s);
    }
}

static void m2_expr(M2State *s) {
    m2_and_expr(s);
    if (!s->failed && s->tok.kind >= M2_EQ && s->tok.kind <= M2_GE) {
        char op_buf[8];
        const char *op = s->tok.kind == M2_EQ ? "==" :
                         s->tok.kind == M2_NE ? "!=" :
                         (aft_str_copy(op_buf, sizeof(op_buf), s->tok.text), op_buf);
        m2_next(s);
        aft_emit_text(s->out, " %s ", op);
        m2_and_expr(s);
    }
}

static void m2_stmt_seq(M2State *s);

static void m2_stmt(M2State *s) {
    if (s->failed || s->tok.kind == M2_SEMI || s->tok.kind == M2_EOF) return;
    if (m2_is(s, "END") || m2_is(s, "ELSIF") || m2_is(s, "ELSE") ||
        m2_is(s, "UNTIL") || s->tok.kind == M2_BAR) return;

    aft_emit_map(s->out, s->tok.line, s->tok.col, AFT_CONFIDENCE_SUPPORTED);
    if (m2_accept_kw(s, "IF")) {
        aft_emit_indent(s->out);
        aft_emit_text(s->out, "if ("); m2_expr(s); aft_emit_text(s->out, ") {\n");
        m2_expect_kw(s, "THEN");
        s->out->indent++; m2_stmt_seq(s); s->out->indent--;
        while (!s->failed && m2_accept_kw(s, "ELSIF")) {
            aft_emit_indent(s->out);
            aft_emit_text(s->out, "} else if ("); m2_expr(s); aft_emit_text(s->out, ") {\n");
            m2_expect_kw(s, "THEN");
            s->out->indent++; m2_stmt_seq(s); s->out->indent--;
        }
        if (m2_accept_kw(s, "ELSE")) {
            aft_emit_indent(s->out); aft_emit_text(s->out, "} else {\n");
            s->out->indent++; m2_stmt_seq(s); s->out->indent--;
        }
        m2_expect_kw(s, "END");
        aft_emit_indent(s->out); aft_emit_text(s->out, "}\n");
        return;
    }
    if (m2_accept_kw(s, "WHILE")) {
        aft_emit_indent(s->out);
        aft_emit_text(s->out, "while ("); m2_expr(s); aft_emit_text(s->out, ") {\n");
        m2_expect_kw(s, "DO");
        s->loop_depth++; s->out->indent++; m2_stmt_seq(s); s->out->indent--; s->loop_depth--;
        m2_expect_kw(s, "END");
        aft_emit_indent(s->out); aft_emit_text(s->out, "}\n");
        return;
    }
    if (m2_accept_kw(s, "REPEAT")) {
        aft_emit_indent(s->out); aft_emit_text(s->out, "do {\n");
        s->loop_depth++; s->out->indent++; m2_stmt_seq(s); s->out->indent--; s->loop_depth--;
        m2_expect_kw(s, "UNTIL");
        aft_emit_indent(s->out); aft_emit_text(s->out, "} while (!(");
        m2_expr(s); aft_emit_text(s->out, "));\n");
        return;
    }
    if (m2_accept_kw(s, "LOOP")) {
        aft_emit_indent(s->out); aft_emit_text(s->out, "for (;;) {\n");
        s->loop_depth++; s->out->indent++; m2_stmt_seq(s); s->out->indent--; s->loop_depth--;
        m2_expect_kw(s, "END");
        aft_emit_indent(s->out); aft_emit_text(s->out, "}\n");
        return;
    }
    if (m2_accept_kw(s, "EXIT")) {
        if (s->loop_depth <= 0) { m2_fail(s, "EXIT outside loop"); return; }
        aft_emit_indent(s->out); aft_emit_text(s->out, "break;\n");
        return;
    }
    if (m2_accept_kw(s, "FOR")) {
        char var[128]; aft_str_copy(var, sizeof(var), s->tok.text);
        if (s->tok.kind != M2_WORD) { m2_fail(s, "expected loop variable"); return; }
        m2_next(s);
        m2_expect(s, M2_ASSIGN, "':='");
        char start[256] = {0}, end[256] = {0}, step[256] = "1";
        Emitter tmp; Emitter *orig = s->out;
        aft_emit_init(&tmp, start, sizeof(start), orig->cpp, NULL); s->out = &tmp; m2_expr(s); s->out = orig;
        m2_expect_kw(s, "TO");
        aft_emit_init(&tmp, end, sizeof(end), orig->cpp, NULL); s->out = &tmp; m2_expr(s); s->out = orig;
        if (m2_accept_kw(s, "BY")) {
            aft_emit_init(&tmp, step, sizeof(step), orig->cpp, NULL); s->out = &tmp; m2_expr(s); s->out = orig;
        }
        m2_expect_kw(s, "DO");
        aft_emit_indent(s->out);
        bool neg = step[0] == '-';
        aft_emit_text(s->out, "for (%s = %s; %s %s %s; %s += (%s)) {\n",
                      var, start, var, neg ? ">=" : "<=", end, var, step);
        s->loop_depth++; s->out->indent++; m2_stmt_seq(s); s->out->indent--; s->loop_depth--;
        m2_expect_kw(s, "END");
        aft_emit_indent(s->out); aft_emit_text(s->out, "}\n");
        return;
    }
    if (m2_accept_kw(s, "RETURN")) {
        aft_emit_indent(s->out);
        aft_emit_text(s->out, "return");
        if (s->tok.kind != M2_SEMI && !m2_is(s, "END") && !m2_is(s, "ELSE") &&
            !m2_is(s, "ELSIF") && !m2_is(s, "UNTIL")) {
            aft_emit_text(s->out, " ");
            m2_expr(s);
        }
        aft_emit_text(s->out, ";\n");
        return;
    }
    if (m2_accept_kw(s, "HALT")) {
        aft_emit_indent(s->out); aft_emit_text(s->out, "exit(0);\n");
        return;
    }
    if (s->tok.kind == M2_WORD) {
        char name[128]; aft_str_copy(name, sizeof(name), s->tok.text);
        m2_next(s);
        if (strcmp(name, "WriteLn") == 0) {
            if (s->tok.kind == M2_LPAREN) { m2_next(s); m2_expect(s, M2_RPAREN, "')'"); }
            aft_emit_indent(s->out); aft_emit_text(s->out, "aft_m2_write_ln();\n");
            return;
        }
        if (strcmp(name, "WriteString") == 0 || strcmp(name, "WriteInt") == 0 ||
            strcmp(name, "WriteCard") == 0 || strcmp(name, "WriteReal") == 0 ||
            strcmp(name, "WriteChar") == 0) {
            m2_expect(s, M2_LPAREN, "'('");
            aft_emit_indent(s->out);
            if (strcmp(name, "WriteString") == 0) aft_emit_text(s->out, "aft_m2_write_str(");
            else if (strcmp(name, "WriteInt") == 0) aft_emit_text(s->out, "aft_m2_write_int(");
            else if (strcmp(name, "WriteCard") == 0) aft_emit_text(s->out, "aft_m2_write_card(");
            else if (strcmp(name, "WriteReal") == 0) aft_emit_text(s->out, "aft_m2_write_real(");
            else aft_emit_text(s->out, "aft_m2_write_char(");
            m2_expr(s);
            if ((strcmp(name, "WriteInt") == 0 || strcmp(name, "WriteCard") == 0)) {
                if (s->tok.kind == M2_COMMA) {
                    m2_next(s); aft_emit_text(s->out, ", "); m2_expr(s);
                } else {
                    aft_emit_text(s->out, ", 0");
                }
            }
            m2_expect(s, M2_RPAREN, "')'");
            aft_emit_text(s->out, ");\n");
            return;
        }
        if (strcmp(name, "INC") == 0 || strcmp(name, "DEC") == 0) {
            m2_expect(s, M2_LPAREN, "'('");
            char v[128]; aft_str_copy(v, sizeof(v), s->tok.text); m2_next(s);
            aft_emit_indent(s->out);
            aft_emit_text(s->out, "%s %s= ", v, strcmp(name, "INC") == 0 ? "+" : "-");
            if (s->tok.kind == M2_COMMA) { m2_next(s); m2_expr(s); }
            else aft_emit_text(s->out, "1");
            m2_expect(s, M2_RPAREN, "')'");
            aft_emit_text(s->out, ";\n");
            return;
        }
        if (s->tok.kind == M2_LBRACK || s->tok.kind == M2_ASSIGN) {
            aft_emit_indent(s->out);
            m2_emit_designator(s, name);
            m2_expect(s, M2_ASSIGN, "':='");
            aft_emit_text(s->out, " = ");
            m2_expr(s);
            aft_emit_text(s->out, ";\n");
            return;
        }
        if (s->tok.kind == M2_LPAREN) {
            m2_next(s);
            aft_emit_indent(s->out);
            aft_emit_text(s->out, "%s(", name);
            int p_idx = -1;
            for (int pi = 0; pi < s->proc_count; pi++)
                if (strcmp(s->proc_names[pi], name) == 0) { p_idx = pi; break; }
            int argc = 0;
            if (s->tok.kind != M2_RPAREN) {
                for (;;) {
                    if (argc > 0) aft_emit_text(s->out, ", ");
                    if (p_idx >= 0 && argc < 16 && s->proc_var[p_idx][argc]) {
                        aft_emit_text(s->out, "&(");
                        m2_expr(s);
                        aft_emit_text(s->out, ")");
                    } else {
                        m2_expr(s);
                    }
                    argc++;
                    if (s->tok.kind != M2_COMMA) break;
                    m2_next(s);
                }
            }
            m2_expect(s, M2_RPAREN, "')'");
            aft_emit_text(s->out, ");\n");
            return;
        }
        aft_emit_indent(s->out);
        aft_emit_text(s->out, "%s();\n", name);
        return;
    }
    m2_fail(s, "unexpected statement token '%s'", s->tok.text);
}

static void m2_stmt_seq(M2State *s) {
    while (!s->failed && s->tok.kind != M2_EOF &&
           !m2_is(s, "END") && !m2_is(s, "ELSIF") && !m2_is(s, "ELSE") &&
           !m2_is(s, "UNTIL") && s->tok.kind != M2_BAR) {
        m2_stmt(s);
        if (s->tok.kind == M2_SEMI) m2_next(s);
    }
}

static void m2_parse_decls(M2State *s, Emitter *decls, Emitter *procs) {
    while (!s->failed && (m2_is(s, "CONST") || m2_is(s, "VAR") || m2_is(s, "PROCEDURE") || m2_is(s, "TYPE"))) {
        if (m2_accept_kw(s, "CONST")) {
            while (!s->failed && s->tok.kind == M2_WORD &&
                   !m2_is(s, "VAR") && !m2_is(s, "BEGIN") && !m2_is(s, "PROCEDURE") && !m2_is(s, "CONST") && !m2_is(s, "TYPE")) {
                char cname[128]; aft_str_copy(cname, sizeof(cname), s->tok.text); m2_next(s);
                m2_expect(s, M2_EQ, "'='");
                aft_emit_indent(decls);
                if (s->tok.kind == M2_STR) {
                    aft_emit_text(decls, "static const char *%s = ", cname);
                    m2_emit_cstr(decls, s->tok.text);
                    aft_emit_text(decls, ";\n");
                    m2_add(s, cname, M2T_STR, 0, 0, M2T_CHAR, false, true, s->tok.text);
                } else {
                    aft_emit_text(decls, "static const int %s = %s;\n", cname, s->tok.text);
                    m2_add(s, cname, M2T_INT, 0, 0, M2T_INT, false, true, s->tok.text);
                }
                m2_next(s);
                m2_expect(s, M2_SEMI, "';'");
            }
        } else if (m2_accept_kw(s, "VAR")) {
            while (!s->failed && s->tok.kind == M2_WORD &&
                   !m2_is(s, "VAR") && !m2_is(s, "BEGIN") && !m2_is(s, "PROCEDURE") && !m2_is(s, "CONST") && !m2_is(s, "TYPE")) {
                char names[16][128]; int nc = 0;
                for (;;) {
                    if (s->tok.kind != M2_WORD || nc >= 16) break;
                    aft_str_copy(names[nc++], 128, s->tok.text); m2_next(s);
                    if (s->tok.kind != M2_COMMA) break;
                    m2_next(s);
                }
                m2_expect(s, M2_COLON, "':'");
                int lb = 0, ub = 0; M2TypeKind elem = M2T_INT;
                M2TypeKind tk = m2_parse_type(s, &lb, &ub, &elem);
                m2_expect(s, M2_SEMI, "';'");
                for (int i = 0; i < nc; i++) {
                    aft_emit_indent(decls);
                    if (tk == M2T_ARR)
                        aft_emit_text(decls, "%s%s %s[%d];\n", s->scope == 0 ? "static " : "", m2_ctype(elem), names[i], ub - lb + 1);
                    else
                        aft_emit_text(decls, "%s%s %s = 0;\n", s->scope == 0 ? "static " : "", m2_ctype(tk), names[i]);
                    m2_add(s, names[i], tk, lb, ub, elem, false, false, NULL);
                }
            }
        } else if (m2_accept_kw(s, "PROCEDURE")) {
            if (!procs) { m2_fail(s, "nested procedures are not supported"); return; }
            char pname[128]; aft_str_copy(pname, sizeof(pname), s->tok.text);
            if (s->tok.kind != M2_WORD) { m2_fail(s, "expected procedure name"); return; }
            m2_next(s);
            char params[512] = {0};
            Emitter pbuf; aft_emit_init(&pbuf, params, sizeof(params), s->out->cpp, NULL);
            int saved_syms = s->sym_count;
            int p_idx = s->proc_count < 32 ? s->proc_count++ : -1;
            if (p_idx >= 0) {
                aft_str_copy(s->proc_names[p_idx], 128, pname);
                memset(s->proc_var[p_idx], 0, sizeof(s->proc_var[p_idx]));
            }
            s->scope++;
            if (s->tok.kind == M2_LPAREN) {
                m2_next(s);
                int pc = 0;
                while (!s->failed && s->tok.kind != M2_RPAREN) {
                    bool is_var = m2_accept_kw(s, "VAR");
                    char pnames[8][128]; int pn = 0;
                    for (;;) {
                        aft_str_copy(pnames[pn++], 128, s->tok.text); m2_next(s);
                        if (s->tok.kind != M2_COMMA) break;
                        m2_next(s);
                    }
                    m2_expect(s, M2_COLON, "':'");
                    M2TypeKind ptk = m2_parse_type(s, NULL, NULL, NULL);
                    for (int i = 0; i < pn; i++) {
                        if (p_idx >= 0 && pc < 16) s->proc_var[p_idx][pc] = is_var;
                        if (pc++) aft_emit_text(&pbuf, ", ");
                        aft_emit_text(&pbuf, "%s %s%s", m2_ctype(ptk), is_var ? "*" : "", pnames[i]);
                        m2_add(s, pnames[i], ptk, 0, 0, M2T_INT, is_var, false, NULL);
                    }
                    if (s->tok.kind != M2_SEMI) break;
                    m2_next(s);
                }
                m2_expect(s, M2_RPAREN, "')'");
            }
            M2TypeKind ret = M2T_VOID;
            if (s->tok.kind == M2_COLON) {
                m2_next(s);
                ret = m2_parse_type(s, NULL, NULL, NULL);
            }
            m2_expect(s, M2_SEMI, "';'");
            aft_emit_text(procs, "static %s %s(%s) {\n", m2_ctype(ret), pname, params[0] ? params : "void");
            procs->indent = 1;
            Emitter *saved = s->out;
            s->out = procs;
            m2_parse_decls(s, procs, NULL);
            if (m2_accept_kw(s, "BEGIN")) m2_stmt_seq(s);
            m2_expect_kw(s, "END");
            if (s->tok.kind == M2_WORD) m2_next(s);
            m2_expect(s, M2_SEMI, "';'");
            s->out = saved;
            procs->indent = 0;
            aft_emit_text(procs, "}\n\n");
            s->scope--;
            s->sym_count = saved_syms;
        } else {
            m2_fail(s, "unsupported-by-design Modula-2 TYPE section; use scalar/array VAR declarations");
            return;
        }
    }
}

bool aft_transpile_modula2_ex(const char *source, bool cpp_output,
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

    M2State s;
    memset(&s, 0, sizeof(s));
    s.src = source; s.p = source; s.line = 1; s.col = 1;
    s.diag = diagnostic; s.diag_size = diagnostic_size;
    s.out = &body;
    m2_next(&s);

    if (!m2_accept_kw(&s, "MODULE")) {
        m2_fail(&s, "expected MODULE declaration");
        aft_meta_mark(meta, s.tok.line, s.tok.col, AFT_CONFIDENCE_MANUAL);
        return false;
    }
    if (s.tok.kind != M2_WORD) {
        m2_fail(&s, "expected module name");
        aft_meta_mark(meta, s.tok.line, s.tok.col, AFT_CONFIDENCE_MANUAL);
        return false;
    }
    aft_str_copy(s.mod_name, sizeof(s.mod_name), s.tok.text);
    m2_next(&s);
    m2_expect(&s, M2_SEMI, "';'");

    while (!s.failed && m2_accept_kw(&s, "FROM")) {
        char mod[128]; aft_str_copy(mod, sizeof(mod), s.tok.text); m2_next(&s);
        if (strcmp(mod, "InOut") != 0 && strcmp(mod, "RealInOut") != 0 &&
            strcmp(mod, "Terminal") != 0) {
            m2_fail(&s, "unsupported external Modula-2 module '%s'", mod);
            break;
        }
        m2_expect_kw(&s, "IMPORT");
        while (!s.failed && s.tok.kind == M2_WORD) {
            m2_next(&s);
            if (s.tok.kind == M2_COMMA) m2_next(&s);
            else break;
        }
        m2_expect(&s, M2_SEMI, "';'");
    }

    if (!s.failed) m2_parse_decls(&s, &decls, &procs);
    if (!s.failed && m2_accept_kw(&s, "BEGIN")) m2_stmt_seq(&s);
    if (!s.failed) m2_expect_kw(&s, "END");
    if (!s.failed && s.tok.kind == M2_WORD) m2_next(&s);
    if (!s.failed) m2_expect(&s, M2_DOT, "'.'");

    if (s.failed) {
        aft_meta_mark(meta, s.tok.line, s.tok.col, AFT_CONFIDENCE_MANUAL);
        return false;
    }

    aft_emit_init(&out, output, output_size, cpp_output, NULL);
    aft_emit_text(&out, "// Transpiled by AFT from Modula-2 (%s)\n", s.mod_name);
    aft_emit_lines(&out, m2_runtime_prelude,
                   sizeof(m2_runtime_prelude) / sizeof(m2_runtime_prelude[0]));
    if (decls.length) aft_emit_text(&out, "%s\n", decls_buf);
    if (procs.length) aft_emit_text(&out, "%s", procs_buf);
    aft_emit_text(&out, "int main(void) {\n%s    return 0;\n}\n", body_buf);

    if (out.overflow || out.length >= output_size) {
        snprintf(diagnostic, diagnostic_size, "Generated Modula-2 output exceeds buffer");
        return false;
    }
    return true;
}

bool aft_transpile_modula2(const char *source, bool cpp_output,
                           char *output, size_t output_size,
                           char *diagnostic, size_t diagnostic_size) {
    return aft_transpile_modula2_ex(source, cpp_output, output, output_size,
                                    diagnostic, diagnostic_size, NULL);
}

void aft_collect_modula2_diagnostics(const char *source,
                                     AftDiagnostics *diagnostics) {
    if (!diagnostics) return;
    memset(diagnostics, 0, sizeof(*diagnostics));
    static char out[65536];
    char diag[512] = {0};
    if (!aft_transpile_modula2(source, true, out, sizeof(out), diag, sizeof(diag))) {
        int line = 1, col = 1;
        sscanf(diag, "Line %d, column %d", &line, &col);
        aft_diag_add(diagnostics, AFT_DIAG_ERROR, line, col, diag);
    }
}
