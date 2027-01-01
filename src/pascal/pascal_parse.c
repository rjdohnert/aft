#define _CRT_SECURE_NO_WARNINGS
#include "pascal_internal.h"

static PascalAst *pas_new(PascalNodeKind kind, PascalToken token) {
    PascalAst *n = calloc(1, sizeof(*n));
    if (!n) return NULL;
    n->kind = kind;
    n->token = token;
    n->line = token.line;
    n->column = token.column;
    return n;
}

void pas_free(PascalAst *n) {
    if (!n) return;
    pas_free(n->a); pas_free(n->b); pas_free(n->c); pas_free(n->d);
    pas_free(n->next);
    free(n);
}

static void pas_fail(PascalParser *p, const char *fmt, ...) {
    if (p->failed) return;
    p->failed = true;
    char text[700];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof(text), fmt, ap);
    va_end(ap);
    if (p->diagnostic && p->diagnostic_size)
        snprintf(p->diagnostic, p->diagnostic_size, "Line %d, column %d: %s",
                 p->token.line, p->token.column, text);
}

static char pas_peek(PascalParser *p, int n) { return p->cursor[n]; }
static char pas_take(PascalParser *p) {
    char c = *p->cursor++;
    if (c == '\n') { p->line++; p->column = 1; }
    else p->column++;
    return c;
}

static bool pas_word(const PascalParser *p, const char *word) {
    return p->token.kind == TK_WORD && _stricmp(p->token.text, word) == 0;
}

static bool pas_directive_supported(const char *text) {
    return _stricmp(text, "$h-") == 0 ||
           _stricmp(text, "$r+") == 0 ||
           _stricmp(text, "$i-") == 0 ||
           _stricmp(text, "$i+") == 0 ||
           _stricmp(text, "$mode delphi") == 0 ||
           _stricmp(text, "$mode objfpc") == 0;
}

void pas_next(PascalParser *p) {
    for (;;) {
        while (isspace((unsigned char)pas_peek(p, 0))) pas_take(p);
        if (pas_peek(p, 0) == '{') {
            int directive_line = p->line, directive_column = p->column;
            pas_take(p);
            bool directive = pas_peek(p, 0) == '$';
            char text[128] = {0};
            size_t used = 0;
            while (*p->cursor && pas_peek(p, 0) != '}') {
                if (directive && used + 1 < sizeof(text))
                    text[used++] = pas_peek(p, 0);
                pas_take(p);
            }
            text[used] = '\0';
            if (*p->cursor) pas_take(p);
            else {
                pas_fail(p, "unterminated { ... } comment");
                continue;
            }
            if (directive) {
                char *q = aft_trim(text);
                if (!pas_directive_supported(q)) {
                    p->token.line = directive_line;
                    p->token.column = directive_column;
                    pas_fail(p, "compiler directive '%s' is unsupported-by-design",
                             q);
                } else if (_stricmp(q, "$i-") == 0) {
                    p->io_check_off = true;
                } else if (_stricmp(q, "$i+") == 0) {
                    p->io_check_off = false;
                }
            }
            continue;
        }
        if (pas_peek(p, 0) == '(' && pas_peek(p, 1) == '*') {
            int directive_line = p->line, directive_column = p->column;
            pas_take(p); pas_take(p);
            bool directive = pas_peek(p, 0) == '$';
            char text[128] = {0};
            size_t used = 0;
            while (*p->cursor && !(pas_peek(p, 0) == '*' &&
                                   pas_peek(p, 1) == ')')) {
                if (directive && used + 1 < sizeof(text))
                    text[used++] = pas_peek(p, 0);
                pas_take(p);
            }
            text[used] = '\0';
            if (*p->cursor) { pas_take(p); pas_take(p); }
            else {
                pas_fail(p, "unterminated (* ... *) comment");
                continue;
            }
            if (directive) {
                char *q = aft_trim(text);
                if (!pas_directive_supported(q)) {
                    p->token.line = directive_line;
                    p->token.column = directive_column;
                    pas_fail(p, "compiler directive '%s' is unsupported-by-design",
                             q);
                } else if (_stricmp(q, "$i-") == 0) {
                    p->io_check_off = true;
                } else if (_stricmp(q, "$i+") == 0) {
                    p->io_check_off = false;
                }
            }
            continue;
        }
        if (pas_peek(p, 0) == '/' && pas_peek(p, 1) == '/') {
            while (*p->cursor && pas_peek(p, 0) != '\n') pas_take(p);
            continue;
        }
        break;
    }

    PascalToken t = {.kind = TK_EOF, .line = p->line, .column = p->column};
    if (!*p->cursor) { p->token = t; return; }
    if (isalpha((unsigned char)pas_peek(p, 0)) || pas_peek(p, 0) == '_') {
        size_t n = 0;
        while ((isalnum((unsigned char)pas_peek(p, 0)) ||
                pas_peek(p, 0) == '_') && n + 1 < sizeof(t.text))
            t.text[n++] = pas_take(p);
        t.text[n] = '\0';
        t.kind = TK_WORD;
        p->token = t;
        return;
    }
    if (isdigit((unsigned char)pas_peek(p, 0))) {
        size_t n = 0;
        bool exponent = false;
        while ((isdigit((unsigned char)pas_peek(p, 0)) ||
                (pas_peek(p, 0) == '.' && pas_peek(p, 1) != '.') ||
                (pas_peek(p, 0) == 'e' || pas_peek(p, 0) == 'E') ||
                ((pas_peek(p, 0) == '+' || pas_peek(p, 0) == '-') &&
                 exponent)) && n + 1 < sizeof(t.text)) {
            char c = pas_take(p);
            if (c == 'e' || c == 'E') exponent = true;
            else if (c != '+' && c != '-') exponent = false;
            t.text[n++] = c;
        }
        t.text[n] = '\0';
        t.kind = TK_NUMBER;
        p->token = t;
        return;
    }
    if (pas_peek(p, 0) == '\'') {
        pas_take(p);
        size_t n = 0;
        bool closed = false;
        while (*p->cursor) {
            char c = pas_take(p);
            if (c == '\'' && pas_peek(p, 0) == '\'') {
                pas_take(p);
                if (n + 1 < sizeof(t.text)) t.text[n++] = '\'';
                continue;
            }
            if (c == '\'') { closed = true; break; }
            if ((unsigned char)c >= 0x80) {
                pas_fail(p, "non-ASCII string literals are unsupported-by-design; provide an explicit 8-bit encoding conversion");
            }
            if (c == '\n' || c == '\r') {
                pas_fail(p, "Pascal string literal is not terminated before end of line");
                break;
            }
            if (n + 1 < sizeof(t.text)) t.text[n++] = c;
        }
        if (!closed && !p->failed)
            pas_fail(p, "unterminated Pascal string literal");
        t.text[n] = '\0';
        t.kind = n == 1 ? TK_CHAR : TK_STRING;
        if (!n) t.kind = TK_STRING;
        p->token = t;
        return;
    }
    char c = pas_take(p);
    t.text[0] = c; t.text[1] = '\0';
    switch (c) {
        case '+': t.kind = TK_PLUS; break;
        case '-': t.kind = TK_MINUS; break;
        case '*': t.kind = TK_STAR; break;
        case '/': t.kind = TK_SLASH; break;
        case '(': t.kind = TK_LPAREN; break;
        case ')': t.kind = TK_RPAREN; break;
        case '[': t.kind = TK_LBRACKET; break;
        case ']': t.kind = TK_RBRACKET; break;
        case ',': t.kind = TK_COMMA; break;
        case ';': t.kind = TK_SEMI; break;
        case ':':
            if (pas_peek(p, 0) == '=') {
                pas_take(p); strcpy(t.text, ":="); t.kind = TK_ASSIGN;
            } else t.kind = TK_COLON;
            break;
        case '.':
            if (pas_peek(p, 0) == '.') {
                pas_take(p); strcpy(t.text, ".."); t.kind = TK_DOTDOT;
            } else t.kind = TK_DOT;
            break;
        case '^': t.kind = TK_CARET; break;
        case '@': t.kind = TK_AT; break;
        case '=': t.kind = TK_EQ; break;
        case '<':
            if (pas_peek(p, 0) == '=') {
                pas_take(p); strcpy(t.text, "<="); t.kind = TK_LE;
            } else if (pas_peek(p, 0) == '>') {
                pas_take(p); strcpy(t.text, "<>"); t.kind = TK_NE;
            } else t.kind = TK_LT;
            break;
        case '>':
            if (pas_peek(p, 0) == '=') {
                pas_take(p); strcpy(t.text, ">="); t.kind = TK_GE;
            } else t.kind = TK_GT;
            break;
        default: pas_fail(p, "unsupported token '%c'", c); break;
    }
    p->token = t;
}

static bool pas_accept(PascalParser *p, PascalTokenKind kind) {
    if (p->token.kind != kind) return false;
    pas_next(p); return true;
}

static bool pas_accept_word(PascalParser *p, const char *word) {
    if (!pas_word(p, word)) return false;
    pas_next(p); return true;
}

static bool pas_expect(PascalParser *p, PascalTokenKind kind, const char *what) {
    if (pas_accept(p, kind)) return true;
    pas_fail(p, "expected %s, found '%s'", what, p->token.text);
    return false;
}

static bool pas_expect_word(PascalParser *p, const char *word) {
    if (pas_accept_word(p, word)) return true;
    pas_fail(p, "expected '%s', found '%s'", word, p->token.text);
    return false;
}

static bool pas_take_name(PascalParser *p, char *out, size_t size) {
    if (p->token.kind != TK_WORD) {
        pas_fail(p, "expected identifier, found '%s'", p->token.text);
        return false;
    }

    snprintf(out, size, "%s", p->token.text);
    pas_next(p);
    return true;
}

static bool pas_take_label(PascalParser *p, char *out, size_t size) {
    if (p->token.kind != TK_WORD && p->token.kind != TK_NUMBER)
        return pas_take_name(p, out, size);
    snprintf(out, size, "%s", p->token.text);
    pas_next(p);
    return true;
}

static PascalAst *pas_expr(PascalParser *p);
static PascalAst *pas_statement(PascalParser *p);
static PascalAst *pas_type(PascalParser *p);

static int pas_const_int(PascalParser *p) {
    int sign = 1;
    if (pas_accept(p, TK_MINUS)) sign = -1;
    else pas_accept(p, TK_PLUS);
    if (p->token.kind != TK_NUMBER || strchr(p->token.text, '.')) {
        pas_fail(p, "only an ordinal compile-time integer is valid here");
        return 0;
    }
    int n = (int)strtol(p->token.text, NULL, 0) * sign;
    pas_next(p);
    return n;
}

static PascalAst *pas_primary(PascalParser *p) {
    PascalToken t = p->token;
    PascalAst *n = NULL;
    if (t.kind == TK_NUMBER || t.kind == TK_STRING || t.kind == TK_CHAR) {
        pas_next(p);
        n = pas_new(P_LITERAL, t);
        strcpy(n->value, t.text);
    } else if (pas_accept_word(p, "nil")) {
        n = pas_new(P_LITERAL, t);
        strcpy(n->value, "nil");
    } else if (pas_accept_word(p, "true") || pas_accept_word(p, "false")) {
        n = pas_new(P_LITERAL, t);
        strcpy(n->value, _stricmp(t.text, "true") == 0 ? "1" : "0");
    } else if (p->token.kind == TK_WORD) {
        pas_next(p);
        n = pas_new(P_NAME, t);
        strcpy(n->name, t.text);
        if (pas_accept(p, TK_LPAREN)) {
            n->kind = P_CALL;
            PascalAst **tail = &n->a;
            if (p->token.kind != TK_RPAREN) {
                do {
                    *tail = pas_expr(p);
                    if (!*tail) break;
                    tail = &(*tail)->next;
                } while (pas_accept(p, TK_COMMA));
            }
            pas_expect(p, TK_RPAREN, "')'");
        }
    } else if (pas_accept(p, TK_LPAREN)) {
        n = pas_expr(p);
        pas_expect(p, TK_RPAREN, "')'");
        return n;
    } else if (pas_accept(p, TK_LBRACKET)) {
        n = pas_new(P_SET, t);
        PascalAst **tail = &n->a;
        if (p->token.kind != TK_RBRACKET) {
            do {
                PascalAst *item = pas_expr(p);
                if (pas_accept(p, TK_DOTDOT)) {
                    PascalAst *range = pas_new(P_BINARY, item ? item->token : p->token);
                    strcpy(range->op, "..");
                    range->a = item;
                    range->b = pas_expr(p);
                    item = range;
                }
                *tail = item;
                tail = item ? &item->next : tail;
            } while (pas_accept(p, TK_COMMA));
        }
        pas_expect(p, TK_RBRACKET, "']'");
        return n;
    } else {
        pas_fail(p, "expected expression");
        return NULL;
    }

    for (;;) {
        if (pas_accept(p, TK_LBRACKET)) {
            PascalAst *base = n;
            n = pas_new(P_INDEX, t);
            n->a = base;
            PascalAst **tail = &n->b;
            do {
                *tail = pas_expr(p);
                tail = *tail ? &(*tail)->next : tail;
            } while (pas_accept(p, TK_COMMA));
            pas_expect(p, TK_RBRACKET, "']'");
        } else if (pas_accept(p, TK_DOT)) {
            PascalAst *base = n;
            n = pas_new(P_FIELD, t);
            n->a = base;
            pas_take_name(p, n->name, sizeof(n->name));
        } else if (pas_accept(p, TK_CARET)) {
            PascalAst *base = n;
            n = pas_new(P_DEREF, t);
            n->a = base;
        } else break;
    }
    return n;
}

static PascalAst *pas_unary(PascalParser *p) {
    if (p->token.kind == TK_PLUS || p->token.kind == TK_MINUS ||
        pas_word(p, "not") || p->token.kind == TK_AT) {
        PascalToken t = p->token;
        pas_next(p);
        PascalAst *n = pas_new(P_UNARY, t);
        strcpy(n->op, t.text);
        n->a = pas_unary(p);
        return n;
    }
    return pas_primary(p);
}

static PascalAst *pas_product(PascalParser *p) {
    PascalAst *left = pas_unary(p);
    while (p->token.kind == TK_STAR || p->token.kind == TK_SLASH ||
           pas_word(p, "div") || pas_word(p, "mod") || pas_word(p, "and") ||
           pas_word(p, "shl") || pas_word(p, "shr")) {
        PascalToken t = p->token;
        pas_next(p);
        PascalAst *n = pas_new(P_BINARY, t);
        strcpy(n->op, t.text);
        n->a = left; n->b = pas_unary(p); left = n;
    }
    return left;
}

static PascalAst *pas_sum(PascalParser *p) {
    PascalAst *left = pas_product(p);
    while (p->token.kind == TK_PLUS || p->token.kind == TK_MINUS ||
           pas_word(p, "or") || pas_word(p, "xor")) {
        PascalToken t = p->token;
        pas_next(p);
        PascalAst *n = pas_new(P_BINARY, t);
        strcpy(n->op, t.text); n->a = left; n->b = pas_product(p); left = n;
    }
    return left;
}

static PascalAst *pas_expr(PascalParser *p) {
    PascalAst *left = pas_sum(p);
    if (p->token.kind >= TK_EQ && p->token.kind <= TK_GT) {
        PascalToken t = p->token;
        pas_next(p);
        PascalAst *n = pas_new(P_BINARY, t);
        strcpy(n->op, t.text); n->a = left; n->b = pas_sum(p); left = n;
    } else if (pas_accept_word(p, "in")) {
        PascalAst *n = pas_new(P_BINARY, p->token);
        strcpy(n->op, "in"); n->a = left;
        n->b = pas_sum(p); left = n;
    }
    return left;
}

static PascalAst *pas_statement(PascalParser *p) {
    if (p->failed) return NULL;
    if (pas_word(p, "break") || pas_word(p, "continue")) {
        PascalToken t = p->token;
        pas_next(p);
        if (!p->loop_depth) {
            pas_fail(p, "BREAK and CONTINUE require an enclosing loop");
            return NULL;
        }
        PascalAst *n = pas_new(P_CALL, t);
        strcpy(n->name, t.text);
        if (pas_accept(p, TK_LPAREN))
            pas_expect(p, TK_RPAREN, "')'");
        return n;
    }
    if (pas_accept_word(p, "begin")) {
        PascalToken begin = p->token;
        PascalAst *b = pas_new(P_BLOCK, begin);
        PascalAst **tail = &b->a;
        while (!p->failed && !pas_word(p, "end") && p->token.kind != TK_EOF) {
            *tail = pas_statement(p);
            tail = *tail ? &(*tail)->next : tail;
            if (!pas_accept(p, TK_SEMI) && !pas_word(p, "end")) {
                pas_fail(p, "expected ';' or 'end'"); break;
            }
        }
        pas_expect_word(p, "end");
        return b;
    }
    if (pas_accept_word(p, "if")) {
        PascalAst *n = pas_new(P_IF, p->token);
        n->a = pas_expr(p); pas_expect_word(p, "then");
        n->b = pas_statement(p);
        if (pas_accept_word(p, "else")) n->c = pas_statement(p);
        return n;
    }
    if (pas_accept_word(p, "while")) {
        PascalAst *n = pas_new(P_WHILE, p->token);
        n->a = pas_expr(p); pas_expect_word(p, "do");
        p->loop_depth++; n->b = pas_statement(p); p->loop_depth--;
        return n;
    }
    if (pas_accept_word(p, "repeat")) {
        PascalAst *n = pas_new(P_REPEAT, p->token);
        PascalAst **tail = &n->a;
        p->loop_depth++;
        while (!p->failed && !pas_word(p, "until")) {
            *tail = pas_statement(p);
            tail = *tail ? &(*tail)->next : tail;
            if (!pas_accept(p, TK_SEMI) && !pas_word(p, "until")) {
                pas_fail(p, "expected ';' or 'until'"); break;
            }
        }
        p->loop_depth--;
        pas_expect_word(p, "until"); n->b = pas_expr(p);
        return n;
    }
    if (pas_accept_word(p, "for")) {
        PascalAst *n = pas_new(P_FOR, p->token);
        pas_take_name(p, n->name, sizeof(n->name));
        pas_expect(p, TK_ASSIGN, "':='"); n->a = pas_expr(p);
        if (pas_accept_word(p, "downto")) n->downto = true;
        else pas_expect_word(p, "to");
        n->b = pas_expr(p); pas_expect_word(p, "do");
        p->loop_depth++; n->c = pas_statement(p); p->loop_depth--;
        return n;
    }
    if (pas_accept_word(p, "case")) {
        PascalAst *n = pas_new(P_CASE, p->token);
        n->a = pas_expr(p); pas_expect_word(p, "of");
        PascalAst **tail = &n->b;
        while (!p->failed && !pas_word(p, "end") && !pas_word(p, "else")) {
            PascalAst *item = pas_new(P_CASE_ITEM, p->token);
            PascalAst **values = &item->a;
            do {
                *values = pas_expr(p);
                PascalAst *value = *values;
                values = value ? &value->next : values;
                if (pas_accept(p, TK_DOTDOT)) {
                    PascalAst *range = pas_new(P_BINARY, p->token);
                    strcpy(range->op, ".."); range->a = value;
                    range->b = pas_expr(p);
                    if (value == item->a) item->a = range;
                    else {
                        PascalAst *prior = item->a;
                        while (prior && prior->next != value) prior = prior->next;
                        if (prior) prior->next = range;
                    }
                    values = &range->next;
                    break;
                }
            } while (pas_accept(p, TK_COMMA));
            pas_expect(p, TK_COLON, "':'"); item->b = pas_statement(p);
            *tail = item; tail = &item->next;
            pas_accept(p, TK_SEMI);
        }
        if (pas_accept_word(p, "else")) {
            PascalAst *other = pas_new(P_CASE_ITEM, p->token);
            other->otherwise = true; other->b = pas_statement(p);
            *tail = other; tail = &other->next; pas_accept(p, TK_SEMI);
        }
        pas_expect_word(p, "end");
        return n;
    }
    if (pas_accept_word(p, "with")) {
        PascalAst *n = pas_new(P_WITH, p->token);
        n->a = pas_expr(p);
        PascalAst *cur = n;
        while (pas_accept(p, TK_COMMA)) {
            PascalAst *inner = pas_new(P_WITH, p->token);
            inner->a = pas_expr(p);
            cur->b = inner;
            cur = inner;
        }
        pas_expect_word(p, "do");
        cur->b = pas_statement(p);
        return n;
    }
    if (pas_accept_word(p, "goto")) {
        PascalAst *n = pas_new(P_GOTO, p->token);
        pas_take_label(p, n->name, sizeof(n->name));
        return n;
    }
    if (pas_accept_word(p, "new")) {
        PascalAst *n = pas_new(P_NEW, p->token);
        if (pas_accept(p, TK_LPAREN)) {
            n->a = pas_expr(p); pas_expect(p, TK_RPAREN, "')'");
        } else n->a = pas_expr(p);
        return n;
    }
    if (pas_accept_word(p, "dispose")) {
        PascalAst *n = pas_new(P_DISPOSE, p->token);
        if (pas_accept(p, TK_LPAREN)) {
            n->a = pas_expr(p); pas_expect(p, TK_RPAREN, "')'");
        } else n->a = pas_expr(p);
        return n;
    }
    if (pas_word(p, "try") || pas_word(p, "raise")) {
        pas_fail(p, "'%s' exception semantics are unsupported-by-design for portable C/C++",
                 p->token.text);
        return NULL;
    }
    if (pas_word(p, "exit") || pas_word(p, "halt")) {
        bool halt = pas_word(p, "halt");
        PascalToken t = p->token;
        pas_next(p);
        PascalAst *n = pas_new(P_EXIT, t);
        n->otherwise = halt;
        if (pas_accept(p, TK_LPAREN)) {
            n->a = pas_expr(p); pas_expect(p, TK_RPAREN, "')'");
        }
        return n;
    }
    if (pas_word(p, "writeln") || pas_word(p, "write") ||
        pas_word(p, "readln") || pas_word(p, "read") ||
        pas_word(p, "assign") || pas_word(p, "reset") ||
        pas_word(p, "rewrite") || pas_word(p, "append") ||
        pas_word(p, "close") || pas_word(p, "seek") ||
        pas_word(p, "truncate")) {
        PascalToken t = p->token;
        pas_next(p);
        PascalAst *n = pas_new(P_IO, t);
        n->otherwise = p->io_check_off;
        strcpy(n->name, t.text);
        PascalAst **tail = &n->a;
        if (pas_accept(p, TK_LPAREN)) {
            if (p->token.kind != TK_RPAREN) {
                do {
                    *tail = pas_expr(p);
                    tail = *tail ? &(*tail)->next : tail;
                } while (pas_accept(p, TK_COMMA));
            }
            pas_expect(p, TK_RPAREN, "')'");
        }
        return n;
    }
    if (p->token.kind == TK_NUMBER &&
        p->cursor[strspn(p->cursor, " \t")] == ':') {
        PascalAst *n = pas_new(P_LABEL, p->token);
        strcpy(n->name, p->token.text);
        pas_next(p);
        pas_expect(p, TK_COLON, "':'");
        n->a = pas_statement(p);
        return n;
    }
    if (p->token.kind != TK_WORD) {
        pas_fail(p, "expected statement");
        return NULL;
    }
    PascalToken t = p->token;
    PascalAst *target = pas_primary(p);
    if (pas_accept(p, TK_ASSIGN)) {
        PascalAst *n = pas_new(P_ASSIGN, t);
        n->a = target; n->b = pas_expr(p);
        return n;
    }
    if (target && target->kind == P_CALL) return target;
    if (target && target->kind == P_NAME) {
        target->kind = P_CALL;
        return target;
    }
    pas_fail(p, "procedure call or assignment expected after '%s'", t.text);
    return target;
}

static PascalAst *pas_type(PascalParser *p) {
    PascalAst *t = pas_new(P_TYPE, p->token);
    if (pas_accept_word(p, "array")) {
        t->type_kind = PT_ARRAY;
        if (pas_accept(p, TK_LBRACKET)) {
            do {
                if (t->dimensions >= 8) {
                    pas_fail(p, "array type exceeds 8 dimensions"); break;
                }
                if (!pas_word(p, "integer") &&
                    !(p->token.kind == TK_NUMBER || p->token.kind == TK_WORD) ) {
                    pas_fail(p, "expected array range");
                }
                t->low[t->dimensions] = pas_const_int(p);
                pas_expect(p, TK_DOTDOT, "'..'");
                t->high[t->dimensions] = pas_const_int(p);
                t->dimensions++;
            } while (pas_accept(p, TK_COMMA));
            pas_expect(p, TK_RBRACKET, "']'");
        } else {
            t->type_kind = PT_OPEN_ARRAY;
            t->dimensions = 1;
        }
        if (!pas_expect_word(p, "of")) return t;
        if (pas_word(p, "const")) {
            pas_fail(p, "array-of-const is unsupported-by-design; emit a typed variadic wrapper with explicit category metadata");
            return t;
        }
        t->a = pas_type(p);
        return t;
    }
    if (pas_accept_word(p, "packed")) {
        pas_fail(p, "packed types are unsupported-by-design; record packing and bit layout require explicit ABI metadata");
        return t;
    }
    if (pas_accept_word(p, "set")) {
        t->type_kind = PT_SET; pas_expect_word(p, "of"); t->a = pas_type(p);
        if (t->a && (t->a->type_kind == PT_INTEGER ||
                     t->a->type_kind == PT_CHAR))
            pas_fail(p, "set base type must have an explicitly bounded ordinal domain");
        else if (t->a && t->a->type_kind == PT_SUBRANGE &&
                 ((long long)t->a->high[0] < (long long)t->a->low[0] ||
                  (long long)t->a->high[0] - (long long)t->a->low[0] > 4095))
            pas_fail(p, "set subrange is empty or exceeds the verified 4096-ordinal bounded storage model");
        else if (t->a && t->a->type_kind == PT_ENUM) {
            int count = 0;
            for (const PascalAst *x = t->a->a; x; x = x->next) count++;
            if (count > 4096)
                pas_fail(p, "set enumeration exceeds the verified 4096-ordinal bounded storage model");
        }
        return t;
    }
    if (pas_word(p, "object") || pas_word(p, "class") ||
        pas_word(p, "interface")) {
        pas_fail(p, "'%s' declarations are unsupported-by-design; "
                    "portable object layout, dispatch and property semantics are unavailable",
                 p->token.text);
        return t;
    }
    if (pas_accept_word(p, "file")) {
        t->type_kind = PT_FILE;
        if (pas_accept_word(p, "of")) t->a = pas_type(p);
        return t;
    }
    if (pas_accept_word(p, "record")) {
        t->type_kind = PT_RECORD;
        PascalAst **tail = &t->a;
        while (!p->failed && !pas_word(p, "end")) {
            if (pas_accept_word(p, "case")) {
                PascalAst *tag = pas_new(P_DECL, p->token);
                PascalAst *tname = pas_new(P_NAME, p->token);
                pas_take_name(p, tname->name, sizeof(tname->name));
                if (pas_accept(p, TK_COLON)) {
                    tag->a = tname;
                    tag->b = pas_type(p);
                    *tail = tag; tail = &tag->next;
                } else {
                    pas_free(tag);
                    pas_free(tname);
                }
                pas_expect_word(p, "of");
                while (!p->failed && !pas_word(p, "end")) {
                    while (!p->failed && p->token.kind != TK_COLON &&
                           !pas_word(p, "end")) {
                        pas_next(p);
                    }
                    pas_expect(p, TK_COLON, "':'");
                    pas_expect(p, TK_LPAREN, "'('");
                    while (!p->failed && p->token.kind != TK_RPAREN) {
                        PascalAst *vdecl = pas_new(P_DECL, p->token);
                        vdecl->otherwise = true;
                        PascalAst **vnames = &vdecl->a;
                        do {
                            PascalAst *nm = pas_new(P_NAME, p->token);
                            pas_take_name(p, nm->name, sizeof(nm->name));
                            *vnames = nm; vnames = &nm->next;
                        } while (pas_accept(p, TK_COMMA));
                        pas_expect(p, TK_COLON, "':'");
                        vdecl->b = pas_type(p);
                        *tail = vdecl; tail = &vdecl->next;
                        pas_accept(p, TK_SEMI);
                    }
                    pas_expect(p, TK_RPAREN, "')'");
                    pas_accept(p, TK_SEMI);
                }
                break;
            }
            PascalAst **names = NULL;
            PascalAst *decl = pas_new(P_DECL, p->token);
            names = &decl->a;
            do {
                PascalAst *nm = pas_new(P_NAME, p->token);
                pas_take_name(p, nm->name, sizeof(nm->name));
                *names = nm; names = &nm->next;
            } while (pas_accept(p, TK_COMMA));
            pas_expect(p, TK_COLON, "':'"); decl->b = pas_type(p);
            *tail = decl; tail = &decl->next;
            pas_expect(p, TK_SEMI, "';'");
        }
        pas_expect_word(p, "end");
        return t;
    }
    if (pas_accept(p, TK_CARET)) {
        t->type_kind = PT_POINTER; t->a = pas_type(p); return t;
    }
    if (p->token.kind == TK_MINUS || p->token.kind == TK_PLUS) {
        PascalToken sign = p->token;
        pas_next(p);
        if (p->token.kind != TK_NUMBER || strchr(p->token.text, '.')) {
            pas_fail(p, "expected integer after '%s' in ordinal subrange",
                     sign.text);
            return t;
        }
        int first = (sign.kind == TK_MINUS ? -1 : 1) *
                    (int)strtol(p->token.text, NULL, 10);
        pas_next(p);
        if (!pas_expect(p, TK_DOTDOT, "'..'")) return t;
        t->type_kind = PT_SUBRANGE;
        t->low[0] = first;
        t->high[0] = pas_const_int(p);
        return t;
    }
    if (p->token.kind == TK_NUMBER || p->token.kind == TK_WORD) {
        PascalToken first = p->token;
        pas_next(p);
        if (pas_accept(p, TK_DOTDOT)) {
            t->type_kind = PT_SUBRANGE;
            strcpy(t->name, first.text);
            t->low[0] = atoi(first.text);
            t->high[0] = pas_const_int(p);
            return t;
        }
        strcpy(t->name, first.text);
        if (_stricmp(t->name, "integer") == 0) t->type_kind = PT_INTEGER;
        else if (_stricmp(t->name, "real") == 0 ||
                 _stricmp(t->name, "double") == 0) t->type_kind = PT_REAL;
        else if (_stricmp(t->name, "boolean") == 0) t->type_kind = PT_BOOLEAN;
        else if (_stricmp(t->name, "char") == 0) t->type_kind = PT_CHAR;
        else if (_stricmp(t->name, "string") == 0) t->type_kind = PT_STRING;
        else if (_stricmp(t->name, "shortstring") == 0) {
            pas_fail(p, "shortstring length-prefix, assignment truncation and byte layout are unsupported-by-design; use an explicitly bounded string[n] byte representation");
            return t;
        }
        else if (_stricmp(t->name, "ansistring") == 0 ||
                 _stricmp(t->name, "unicodestring") == 0 ||
                 _stricmp(t->name, "widestring") == 0) {
            pas_fail(p, "'%s' ownership, reference counting and/or Unicode code-unit semantics cannot be represented exactly; use bounded byte string[n]",
                     t->name);
            return t;
        }
        else if (_stricmp(t->name, "text") == 0 ||
                 _stricmp(t->name, "textfile") == 0) t->type_kind = PT_FILE;
        else t->type_kind = PT_NAMED;
        if (pas_accept(p, TK_LBRACKET) && t->type_kind == PT_STRING) {
            t->high[0] = pas_const_int(p);
            if (t->high[0] < 1 || t->high[0] > 255)
                pas_fail(p, "bounded string length must be between 1 and 255 bytes");
            pas_expect(p, TK_RBRACKET, "']'");
        }
        return t;
    }
    if (pas_accept(p, TK_LPAREN)) {
        t->type_kind = PT_ENUM;
        PascalAst **tail = &t->a;
        do {
            PascalAst *e = pas_new(P_NAME, p->token);
            pas_take_name(p, e->name, sizeof(e->name));
            *tail = e; tail = &e->next;
        } while (pas_accept(p, TK_COMMA));
        pas_expect(p, TK_RPAREN, "')'");
        return t;
    }
    pas_fail(p, "expected type");
    return t;
}

static PascalAst *pas_declarations(PascalParser *p);
static PascalAst *pas_routine(PascalParser *p, bool is_function);

static PascalAst *pas_declarations(PascalParser *p) {
    PascalAst *head = NULL, **tail = &head;
    while (!p->failed) {
        if (pas_word(p, "constructor") || pas_word(p, "destructor") ||
            pas_word(p, "property") || pas_word(p, "private") ||
            pas_word(p, "protected") || pas_word(p, "public") ||
            pas_word(p, "published") || pas_word(p, "operator")) {
            pas_fail(p, "'%s' is unsupported-by-design; object/property ABI semantics are not represented",
                     p->token.text);
            break;
        }
        if (pas_accept_word(p, "const")) {
            while (p->token.kind == TK_WORD && !pas_word(p, "type") &&
                   !pas_word(p, "var") && !pas_word(p, "procedure") &&
                   !pas_word(p, "function") && !pas_word(p, "begin")) {
                PascalAst *n = pas_new(P_CONST, p->token);
                pas_take_name(p, n->name, sizeof(n->name));
                if (pas_accept(p, TK_COLON)) n->b = pas_type(p);
                pas_expect(p, TK_EQ, "'='"); n->a = pas_expr(p);
                pas_expect(p, TK_SEMI, "';'"); *tail = n; tail = &n->next;
            }
            continue;
        }
        if (pas_accept_word(p, "type")) {
            while (p->token.kind == TK_WORD && !pas_word(p, "const") &&
                   !pas_word(p, "var") && !pas_word(p, "procedure") &&
                   !pas_word(p, "function") && !pas_word(p, "begin")) {
                PascalAst *n = pas_new(P_TYPEDECL, p->token);
                pas_take_name(p, n->name, sizeof(n->name));
                pas_expect(p, TK_EQ, "'='"); n->a = pas_type(p);
                pas_expect(p, TK_SEMI, "';'"); *tail = n; tail = &n->next;
            }
            continue;
        }
        if (pas_accept_word(p, "var")) {
            while (p->token.kind == TK_WORD && !pas_word(p, "const") &&
                   !pas_word(p, "type") && !pas_word(p, "procedure") &&
                   !pas_word(p, "function") && !pas_word(p, "begin")) {
                PascalAst *n = pas_new(P_DECL, p->token);
                PascalAst **names = &n->a;
                do {
                    PascalAst *nm = pas_new(P_NAME, p->token);
                    pas_take_name(p, nm->name, sizeof(nm->name));
                    *names = nm; names = &nm->next;
                } while (pas_accept(p, TK_COMMA));
                pas_expect(p, TK_COLON, "':'"); n->b = pas_type(p);
                pas_expect(p, TK_SEMI, "';'"); *tail = n; tail = &n->next;
            }
            continue;
        }
        if (pas_accept_word(p, "label")) {
            /* Labels remain numeric in C.  Declarations are checked in
             * parse_statement, so no storage is needed. */
            while (p->token.kind != TK_SEMI && !p->failed) pas_next(p);
            pas_expect(p, TK_SEMI, "';'");
            continue;
        }
        if (pas_word(p, "procedure") || pas_word(p, "function")) {
            bool fn = pas_word(p, "function");
            pas_next(p);
            *tail = pas_routine(p, fn);
            tail = &(*tail)->next;
            continue;
        }
        break;
    }
    return head;
}

static PascalAst *pas_routine(PascalParser *p, bool is_function) {
    PascalAst *r = pas_new(P_ROUTINE, p->token);
    r->is_function = is_function;
    pas_take_name(p, r->name, sizeof(r->name));
    if (pas_accept(p, TK_LPAREN)) {
        PascalAst **tail = &r->a;
        do {
            bool by_ref = pas_accept_word(p, "var");
            PascalAst *group = pas_new(P_PARAM, p->token);
            group->by_ref = by_ref;
            PascalAst **names = &group->a;
            do {
                PascalAst *nm = pas_new(P_NAME, p->token);
                pas_take_name(p, nm->name, sizeof(nm->name));
                *names = nm; names = &nm->next;
            } while (pas_accept(p, TK_COMMA));
            pas_expect(p, TK_COLON, "':'"); group->b = pas_type(p);
            if (pas_word(p, "of") &&
                group->b && group->b->type_kind == PT_NAMED &&
                _stricmp(group->b->name, "array") == 0)
                pas_fail(p, "array-of-const is unsupported-by-design because variadic categories need explicit ABI metadata");
            if (pas_accept(p, TK_EQ)) {
                if (group->by_ref)
                    pas_fail(p, "VAR parameters cannot have default values");
                group->c = pas_expr(p);
            }
            *tail = group; tail = &group->next;
            if (!pas_accept(p, TK_SEMI)) break;
        } while (p->token.kind != TK_RPAREN && !p->failed);
        pas_expect(p, TK_RPAREN, "')'");
    }
    if (is_function) {
        pas_expect(p, TK_COLON, "':'"); r->b = pas_type(p);
    }
    while (pas_accept(p, TK_SEMI)) {
        if (pas_accept_word(p, "forward")) {
            r->forward = true;
            pas_accept(p, TK_SEMI);
            return r;
        }
        if (pas_word(p, "external")) {
            pas_next(p);
            r->external = true;
            if (p->token.kind == TK_STRING) {
                snprintf(r->external_name, sizeof(r->external_name), "%s",
                         p->token.text);
                pas_next(p);
                if (pas_accept_word(p, "name"))
                    (void)pas_take_name(p, r->external_name,
                                        sizeof(r->external_name));
            }
            continue;
        }
        if (pas_word(p, "cdecl")) {
            pas_next(p); strcpy(r->calling, "cdecl"); continue;
        }
        if (pas_word(p, "stdcall") || pas_word(p, "register") ||
            pas_word(p, "pascal") || pas_word(p, "inline"))
            pas_fail(p, "calling convention/directive '%s' is unsupported-by-design; only the portable C ABI is emitted",
                     p->token.text);
        if (pas_word(p, "overload"))
            pas_fail(p, "overloading is unsupported-by-design because generated C has no overload set");
        break;
    }
    if (r->external) {
        if (!r->external_name[0]) strcpy(r->external_name, r->name);
        return r;
    }
    r->c = pas_declarations(p);
    pas_expect_word(p, "begin");
    r->d = pas_new(P_BLOCK, p->token);
    PascalAst **tail = &r->d->a;
    while (!p->failed && !pas_word(p, "end")) {
        *tail = pas_statement(p);
        tail = *tail ? &(*tail)->next : tail;
        if (!pas_accept(p, TK_SEMI) && !pas_word(p, "end")) {
            pas_fail(p, "expected ';' or 'end'"); break;
        }
    }
    pas_expect_word(p, "end"); pas_expect(p, TK_SEMI, "';'");
    return r;
}

PascalAst *pas_program(PascalParser *p) {
    if (pas_word(p, "unit")) {
        pas_fail(p, "unit interface/implementation visibility, uses symbol import, and initialization/finalization lifecycle are unsupported-by-design; project these as explicit C/C++ headers and translation units");
        return NULL;
    }
    pas_expect_word(p, "program");
    PascalAst *root = pas_new(P_PROGRAM, p->token);
    pas_take_name(p, root->name, sizeof(root->name));
    if (pas_accept(p, TK_LPAREN)) {
        do { pas_next(p); } while (!pas_accept(p, TK_RPAREN) && !p->failed);
    }
    pas_expect(p, TK_SEMI, "';'");
    if (pas_accept_word(p, "uses")) {
        PascalAst **tail = &root->b;
        do {
            PascalAst *u = pas_new(P_NAME, p->token);
            pas_take_name(p, u->name, sizeof(u->name));
            *tail = u; tail = &u->next;
        } while (pas_accept(p, TK_COMMA));
        pas_expect(p, TK_SEMI, "';'");
        pas_fail(p, "uses/unit symbol and lifecycle resolution is unsupported-by-design; the project dependency graph is not a Pascal linker, so supply linked C/C++ headers and translation units explicitly");
    }
    root->a = pas_declarations(p);
    pas_expect_word(p, "begin");
    root->c = pas_new(P_BLOCK, p->token);
    PascalAst **tail = &root->c->a;
    while (!p->failed && !pas_word(p, "end")) {
        *tail = pas_statement(p);
        tail = *tail ? &(*tail)->next : tail;
        if (!pas_accept(p, TK_SEMI) && !pas_word(p, "end")) {
            pas_fail(p, "expected ';' or 'end'"); break;
        }
    }
    pas_expect_word(p, "end"); pas_expect(p, TK_DOT, "'.'");
    pas_expect(p, TK_EOF, "end of file");
    return root;
}
