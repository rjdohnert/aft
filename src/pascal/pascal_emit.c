#define _CRT_SECURE_NO_WARNINGS
#include "pascal_internal.h"
#include "pascal_runtime_prelude.h"

static void pas_emit_type(Emitter *e, const PascalSymbols *s, const PascalAst *t,
                          const char *name, bool declaration, bool parameter);

static const char *pas_scalar_c(const PascalSymbols *s, const PascalAst *t) {
    switch (pas_type_kind(s, t)) {
        case PT_INTEGER: case PT_SUBRANGE: case PT_ENUM: return "int";
        case PT_REAL: return "double";
        case PT_BOOLEAN: return "int";
        case PT_CHAR: return "char";
        case PT_SET: return "uint64_t";
        case PT_STRING: return "char";
        case PT_FILE: return "FILE *";
        case PT_POINTER: return NULL;
        default: return NULL;
    }
}

static void pas_emit_record(Emitter *e, const PascalSymbols *s,
                            const PascalAst *t) {
    aft_emit_text(e, "struct {\n");
    e->indent++;
    bool has_variants = false;
    for (const PascalAst *d = t->a; d; d = d->next) {
        if (d->otherwise) { has_variants = true; continue; }
        aft_emit_indent(e);
        const PascalAst *dt = d->b;
        const char *base = pas_scalar_c(s, dt);
        if (base) aft_emit_text(e, "%s ", base);
        else if (dt && dt->type_kind == PT_NAMED)
            aft_emit_text(e, "%s ", dt->name);
        else if (pas_type_kind(s, dt) == PT_RECORD) {
            pas_emit_record(e, s, pas_resolve_type(s, dt));
            aft_emit_text(e, " ");
        } else aft_emit_text(e, "int ");
        for (const PascalAst *n = d->a; n; n = n->next) {
            aft_emit_text(e, "%s", n->name);
            if (pas_type_kind(s, dt) == PT_STRING) aft_emit_text(e, "[256]");
            aft_emit_text(e, "%s", n->next ? ", " : "");
        }
        aft_emit_text(e, ";\n");
    }
    if (has_variants) {
        aft_emit_indent(e); aft_emit_text(e, "union {\n");
        e->indent++;
        for (const PascalAst *d = t->a; d; d = d->next) {
            if (!d->otherwise) continue;
            aft_emit_indent(e);
            const PascalAst *dt = d->b;
            const char *base = pas_scalar_c(s, dt);
            if (base) aft_emit_text(e, "%s ", base);
            else if (dt && dt->type_kind == PT_NAMED)
                aft_emit_text(e, "%s ", dt->name);
            else if (pas_type_kind(s, dt) == PT_RECORD) {
                pas_emit_record(e, s, pas_resolve_type(s, dt));
                aft_emit_text(e, " ");
            } else aft_emit_text(e, "int ");
            for (const PascalAst *n = d->a; n; n = n->next) {
                aft_emit_text(e, "%s", n->name);
                if (pas_type_kind(s, dt) == PT_STRING) aft_emit_text(e, "[256]");
                aft_emit_text(e, "%s", n->next ? ", " : "");
            }
            aft_emit_text(e, ";\n");
        }
        e->indent--;
        aft_emit_indent(e); aft_emit_text(e, "};\n");
    }
    e->indent--;
    aft_emit_indent(e); aft_emit_text(e, "}");
}

static void pas_emit_type(Emitter *e, const PascalSymbols *s,
                          const PascalAst *t, const char *name,
                          bool declaration, bool parameter) {
    (void)declaration;
    const PascalAst *r = pas_resolve_type(s, t);
    if (!r) { aft_emit_text(e, "int %s", name); return; }
    if (r->type_kind == PT_ARRAY || r->type_kind == PT_OPEN_ARRAY) {
        if (r->type_kind == PT_OPEN_ARRAY) {
            pas_emit_type(e, s, r->a, "", false, true);
            aft_emit_text(e, " *%s", name);
        } else {
            pas_emit_type(e, s, r->a, "", false, false);
            aft_emit_text(e, " %s", name);
            for (int i = 0; i < r->dimensions; i++)
                aft_emit_text(e, "[%d]", r->high[i] - r->low[i] + 1);
        }
    } else if (r->type_kind == PT_SET) {
        if (t->type_kind == PT_NAMED) {
            aft_emit_text(e, "%s %s", t->name, name);
        } else {
            int low = 0, high = 0;
            (void)pas_set_limits(s, t, &low, &high);
            int words = (high - low + 64) / 64;
            aft_emit_text(e, "struct { uint64_t words[%d]; } %s",
                          words > 0 ? words : 1, name);
        }
    } else if (r->type_kind == PT_POINTER) {
        pas_emit_type(e, s, r->a, "", false, false);
        aft_emit_text(e, "* %s", name);
    } else if (r->type_kind == PT_RECORD) {
        pas_emit_record(e, s, r);
        aft_emit_text(e, " %s", name);
    } else if (r->type_kind == PT_STRING) {
        if (parameter) aft_emit_text(e, "const char *%s", name);
        else aft_emit_text(e, "char %s[%d]", name,
                           r->high[0] > 0 ? r->high[0] + 1 : 256);
    } else {
        const char *base = pas_scalar_c(s, r);
        aft_emit_text(e, "%s %s", base ? base : (t->type_kind == PT_NAMED
                                                   ? t->name : "int"), name);
    }
}

static void pas_expr_emit(PascalEmit *pe, const PascalAst *n);

static void pas_string_literal(Emitter *e, const char *s, bool character) {
    if (character) {
        aft_emit_text(e, "'");
        for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
            if (*p == '\\' || *p == '\'') aft_emit_text(e, "\\");
            aft_emit_text(e, "%c", *p);
        }
        aft_emit_text(e, "'");
    } else {
        aft_emit_text(e, "\"");
        for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
            if (*p == '\\' || *p == '"') aft_emit_text(e, "\\");
            if (*p == '\n') aft_emit_text(e, "\\n");
            else aft_emit_text(e, "%c", *p);
        }
        aft_emit_text(e, "\"");
    }
}

static void pas_call_emit(PascalEmit *pe, const PascalAst *n) {
    Emitter *e = pe->out;
    const char *name = n->name;
    const PascalSymbol *named_routine = pas_find(pe->symbols, n->name);
    if (named_routine && named_routine->node &&
        named_routine->node->kind == P_ROUTINE &&
        named_routine->node->external && named_routine->node->external_name[0])
        name = named_routine->node->external_name;
    if (!_stricmp(name, "abs")) name = "aft_pas_abs";
    else if (!_stricmp(name, "sqr")) {
        aft_emit_text(e, "aft_pas_sqr("); pas_expr_emit(pe, n->a);
        aft_emit_text(e, ")"); return;
    } else if (!_stricmp(name, "sqrt")) name = "sqrt";
    else if (!_stricmp(name, "sin")) name = "sin";
    else if (!_stricmp(name, "cos")) name = "cos";
    else if (!_stricmp(name, "ln")) name = "log";
    else if (!_stricmp(name, "exp")) name = "exp";
    else if (!_stricmp(name, "arctan")) name = "atan";
    else if (!_stricmp(name, "round")) name = "aft_pas_round";
    else if (!_stricmp(name, "trunc")) name = "aft_pas_trunc";
    else if (!_stricmp(name, "odd")) name = "aft_pas_odd";
    else if (!_stricmp(name, "pred")) name = "aft_pas_pred";
    else if (!_stricmp(name, "succ")) name = "aft_pas_succ";
    else if (!_stricmp(name, "ord")) {
        aft_emit_text(e, "(int)("); pas_expr_emit(pe, n->a);
        aft_emit_text(e, ")"); return;
    } else if (!_stricmp(name, "chr")) {
        aft_emit_text(e, "(char)("); pas_expr_emit(pe, n->a);
        aft_emit_text(e, ")"); return;
    } else if (!_stricmp(name, "length")) {
        aft_emit_text(e, "(int)strlen("); pas_expr_emit(pe, n->a);
        aft_emit_text(e, ")"); return;
    } else if (!_stricmp(name, "pos") && n->a && n->a->next) {
        aft_emit_text(e, "aft_pas_pos(");
        if (n->a->kind == P_LITERAL && n->a->token.kind == TK_CHAR)
            pas_string_literal(e, n->a->value, false);
        else pas_expr_emit(pe, n->a);
        aft_emit_text(e, ", ");
        if (n->a->next->kind == P_LITERAL && n->a->next->token.kind == TK_CHAR)
            pas_string_literal(e, n->a->next->value, false);
        else pas_expr_emit(pe, n->a->next);
        aft_emit_text(e, ")");
        return;
    }
    else if (!_stricmp(name, "copy")) name = "aft_pas_copy";
    else if (!_stricmp(name, "concat") && n->a && n->a->next) {
        aft_emit_text(e, "aft_pas_concat2(");
        if (n->a->kind == P_LITERAL && n->a->token.kind == TK_CHAR)
            pas_string_literal(e, n->a->value, false);
        else pas_expr_emit(pe, n->a);
        aft_emit_text(e, ", ");
        if (n->a->next->kind == P_LITERAL && n->a->next->token.kind == TK_CHAR)
            pas_string_literal(e, n->a->next->value, false);
        else pas_expr_emit(pe, n->a->next);
        aft_emit_text(e, ")");
        return;
    }
    else if (!_stricmp(name, "upcase")) name = "aft_pas_upcase";
    else if (!_stricmp(name, "lowercase")) name = "aft_pas_lowercase";
    else if (!_stricmp(name, "trim")) name = "aft_pas_trim";
    else if (!_stricmp(name, "sizeof")) {
        aft_emit_text(e, "sizeof("); pas_expr_emit(pe, n->a);
        aft_emit_text(e, ")"); return;
    } else if (!_stricmp(name, "low") || !_stricmp(name, "high")) {
        const PascalSymbol *v = n->a && n->a->kind == P_NAME
            ? pas_find(pe->symbols, n->a->name) : NULL;
        if (v && v->kind == PT_OPEN_ARRAY) {
            if (!_stricmp(name, "low")) aft_emit_text(e, "0");
            else aft_emit_text(e, "aft_high_%s", v->name);
        } else if (v && v->array) {
            aft_emit_text(e, "%d", !_stricmp(name, "low") ? v->low[0] : v->high[0]);
        } else {
            int lo = 0, hi = 0;
            const PascalAst *t = v ? (v->type ? v->type : v->node) : NULL;
            if (t && t->kind == P_TYPEDECL) t = t->a;
            const PascalAst *rt = t ? pas_resolve_type(pe->symbols, t) : NULL;
            if (rt && rt->type_kind == PT_SUBRANGE) {
                aft_emit_text(e, "%d", !_stricmp(name, "low") ? rt->low[0] : rt->high[0]);
            } else if (rt && rt->type_kind == PT_ENUM) {
                int count = 0;
                for (const PascalAst *x = rt->a; x; x = x->next) count++;
                aft_emit_text(e, "%d", !_stricmp(name, "low") ? 0 : (count > 0 ? count - 1 : 0));
            } else if (rt && rt->type_kind == PT_BOOLEAN) {
                aft_emit_text(e, "%d", !_stricmp(name, "low") ? 0 : 1);
            } else if (rt && pas_set_limits(pe->symbols, rt, &lo, &hi)) {
                aft_emit_text(e, "%d", !_stricmp(name, "low") ? lo : hi);
            } else {
                aft_emit_text(e, "%d", v ? (!_stricmp(name, "low") ? v->low[0]
                                                                     : v->high[0]) : 0);
            }
        }
        return;
    } else if (!_stricmp(name, "random")) name = "aft_pas_random";
    else if (!_stricmp(name, "inc") || !_stricmp(name, "dec")) {
        pas_expr_emit(pe, n->a);
        aft_emit_text(e, " %s= ", !_stricmp(name, "inc") ? "+" : "-");
        if (n->a->next) pas_expr_emit(pe, n->a->next);
        else aft_emit_text(e, "1");
        return;
    } else if (!_stricmp(name, "str") && n->a && n->a->next) {
        aft_emit_text(e, "aft_pas_str_i(");
        pas_expr_emit(pe, n->a);
        aft_emit_text(e, ", ");
        pas_expr_emit(pe, n->a->next);
        aft_emit_text(e, ", sizeof(");
        pas_expr_emit(pe, n->a->next);
        aft_emit_text(e, "))");
        return;
    } else if (!_stricmp(name, "val") && n->a && n->a->next && n->a->next->next) {
        aft_emit_text(e, "aft_pas_val_i(");
        pas_expr_emit(pe, n->a);
        aft_emit_text(e, ", &(");
        pas_expr_emit(pe, n->a->next);
        aft_emit_text(e, "), &(");
        pas_expr_emit(pe, n->a->next->next);
        aft_emit_text(e, "))");
        return;
    } else if (!_stricmp(name, "delete") && n->a && n->a->next && n->a->next->next) {
        aft_emit_text(e, "aft_pas_delete(");
        pas_expr_emit(pe, n->a);
        aft_emit_text(e, ", ");
        pas_expr_emit(pe, n->a->next);
        aft_emit_text(e, ", ");
        pas_expr_emit(pe, n->a->next->next);
        aft_emit_text(e, ")");
        return;
    } else if (!_stricmp(name, "insert") && n->a && n->a->next && n->a->next->next) {
        aft_emit_text(e, "aft_pas_insert(");
        if (n->a->kind == P_LITERAL && n->a->token.kind == TK_CHAR)
            pas_string_literal(e, n->a->value, false);
        else
            pas_expr_emit(pe, n->a);
        aft_emit_text(e, ", ");
        pas_expr_emit(pe, n->a->next);
        aft_emit_text(e, ", sizeof(");
        pas_expr_emit(pe, n->a->next);
        aft_emit_text(e, "), ");
        pas_expr_emit(pe, n->a->next->next);
        aft_emit_text(e, ")");
        return;
    }
    const PascalSymbol *routine = pas_find(pe->symbols, n->name);
    const PascalAst *params = routine && routine->node
        ? routine->node->a : NULL;
    aft_emit_text(e, "%s(", name);
    const PascalAst *a = n->a;
    bool first_arg = true;
    for (; params; params = params->next) {
        for (const PascalAst *formal = params->a; formal; formal = formal->next) {
        const PascalAst *value = a ? a : params->c;
        if (!value) continue;
        if (!first_arg) aft_emit_text(e, ", ");
        first_arg = false;
        bool ref = params && params->by_ref;
        if (ref && !e->cpp) {
            if (value->kind == P_NAME && pas_find(pe->symbols, value->name) &&
                pas_find(pe->symbols, value->name)->by_ref)
                pas_expr_emit(pe, value);
            else { aft_emit_text(e, "&("); pas_expr_emit(pe, value); aft_emit_text(e, ")"); }
        } else pas_expr_emit(pe, value);
        if (pas_type_kind(pe->symbols, params->b) == PT_OPEN_ARRAY) {
            aft_emit_text(e, ", ");
            const PascalSymbol *actual = value->kind == P_NAME
                ? pas_find(pe->symbols, value->name) : NULL;
            if (actual && actual->kind == PT_OPEN_ARRAY)
                aft_emit_text(e, "aft_high_%s", actual->name);
            else {
                aft_emit_text(e, "(int)(sizeof("); pas_expr_emit(pe, value);
                aft_emit_text(e, ")/sizeof(("); pas_expr_emit(pe, value);
                aft_emit_text(e, ")[0])) - 1");
            }
        }
        if (a) a = a->next;
        }
    }
    if (!routine || !routine->node || !routine->node->a) {
        for (const PascalAst *extra = n->a; extra; extra = extra->next) {
            if (!first_arg) aft_emit_text(e, ", ");
            first_arg = false;
            pas_expr_emit(pe, extra);
        }
    }
    aft_emit_text(e, ")");
}

static void pas_expr_emit(PascalEmit *pe, const PascalAst *n) {
    if (!n) return;
    Emitter *e = pe->out;
    if (n->kind == P_LITERAL) {
        if (n->token.kind == TK_STRING || n->token.kind == TK_CHAR)
            pas_string_literal(e, n->value, n->token.kind == TK_CHAR);
        else if (!strcmp(n->value, "nil")) aft_emit_text(e, "NULL");
        else aft_emit_text(e, "%s", n->value);
        return;
    }
    if (n->kind == P_NAME) {
        const PascalSymbol *v = pas_find(pe->symbols, n->name);
        if (_stricmp(n->name, "IOResult") == 0)
            aft_emit_text(e, "aft_pas_ioresult()");
        else if (pe->scope && pe->scope->is_function &&
            (_stricmp(n->name, pe->scope->name) == 0 ||
             _stricmp(n->name, "result") == 0))
            aft_emit_text(e, "aft_result_%s", n->name);
        else if (v && v->by_ref && !e->cpp) aft_emit_text(e, "(*%s)", n->name);
        else if (!v && pe->with_expr) {
            aft_emit_text(e, "("); pas_expr_emit(pe, pe->with_expr);
            aft_emit_text(e, ").%s", n->name);
        }
        else aft_emit_text(e, "%s", n->name);
        return;
    }
    if (n->kind == P_CALL) { pas_call_emit(pe, n); return; }
    if (n->kind == P_UNARY) {
        if (!_stricmp(n->op, "not")) aft_emit_text(e, "!(");
        else if (!_stricmp(n->op, "@")) aft_emit_text(e, "&(");
        else aft_emit_text(e, "(%s(", n->op);
        pas_expr_emit(pe, n->a); aft_emit_text(e, ")");
        if (_stricmp(n->op, "not") != 0 && _stricmp(n->op, "@") != 0)
            aft_emit_text(e, ")");
        return;
    }
    if (n->kind == P_SET) {
        if (!n->a) { aft_emit_text(e, "UINT64_C(0)"); return; }
        aft_emit_text(e, "(");
        for (const PascalAst *item = n->a; item; item = item->next) {
            if (item != n->a) aft_emit_text(e, " | ");
            if (item->kind == P_BINARY && !_stricmp(item->op, "..")) {
                aft_emit_text(e, "aft_pas_set_range(");
                pas_expr_emit(pe, item->a); aft_emit_text(e, ", ");
                pas_expr_emit(pe, item->b); aft_emit_text(e, ")");
            } else {
                aft_emit_text(e, "aft_pas_set_bit(");
                pas_expr_emit(pe, item); aft_emit_text(e, ")");
            }
        }
        aft_emit_text(e, ")");
        return;
    }
    if (n->kind == P_BINARY) {
        const char *op = n->op;
        if (pas_expr_type(pe->symbols, n->a) == PT_SET &&
            pas_expr_type(pe->symbols, n->b) == PT_SET) {
            const char *function = strcmp(n->op, "<>") == 0
                ? "aft_pas_set_not_equal"
                : "aft_pas_set_equal";
            int low = 0, high = 0;
            (void)pas_set_limits(pe->symbols,
                                 pas_lvalue_type(pe->symbols, n->a),
                                 &low, &high);
            aft_emit_text(e, "%s(", function);
            pas_expr_emit(pe, n->a);
            aft_emit_text(e, ".words, ");
            pas_expr_emit(pe, n->b);
            aft_emit_text(e, ".words, %d)",
                          (high - low + 64) / 64);
            return;
        }
        if (!strcmp(op, "=")) op = "==";
        else if (!strcmp(op, "<>")) op = "!=";
        else if (!_stricmp(op, "and")) op = "&&";
        else if (!_stricmp(op, "or")) op = "||";
        else if (!_stricmp(op, "xor")) op = "^";
        else if (!_stricmp(op, "div")) {
            aft_emit_text(e, "aft_pas_div(");
            pas_expr_emit(pe, n->a); aft_emit_text(e, ", ");
            pas_expr_emit(pe, n->b); aft_emit_text(e, ")");
            return;
        } else if (!_stricmp(op, "mod")) {
            aft_emit_text(e, "aft_pas_mod(");
            pas_expr_emit(pe, n->a); aft_emit_text(e, ", ");
            pas_expr_emit(pe, n->b); aft_emit_text(e, ")");
            return;
        }
        else if (!_stricmp(op, "shl")) op = "<<";
        else if (!_stricmp(op, "shr")) op = ">>";
        if ((pas_expr_type(pe->symbols, n->a) == PT_STRING ||
             pas_expr_type(pe->symbols, n->b) == PT_STRING) &&
            (strcmp(n->op, "+") == 0 ||
             (n->token.kind >= TK_EQ && n->token.kind <= TK_GT))) {
            if (strcmp(n->op, "+") == 0) {
                aft_emit_text(e, "aft_pas_concat2(");
                if (n->a->kind == P_LITERAL && n->a->token.kind == TK_CHAR)
                    pas_string_literal(e, n->a->value, false);
                else pas_expr_emit(pe, n->a);
                aft_emit_text(e, ", ");
                if (n->b->kind == P_LITERAL && n->b->token.kind == TK_CHAR)
                    pas_string_literal(e, n->b->value, false);
                else pas_expr_emit(pe, n->b);
                aft_emit_text(e, ")");
                return;
            }
            aft_emit_text(e, "(strcmp("); pas_expr_emit(pe, n->a);
            aft_emit_text(e, ", "); pas_expr_emit(pe, n->b);
            aft_emit_text(e, ") %s 0)", op);
            return;
        }
        if (!_stricmp(n->op, "in")) {
            if (n->b && n->b->kind == P_SET) {
                aft_emit_text(e, "(");
                bool first = true;
                for (const PascalAst *item = n->b->a; item; item = item->next) {
                    if (!first) aft_emit_text(e, " || ");
                    first = false;
                    aft_emit_text(e, "(");
                    pas_expr_emit(pe, n->a);
                    if (item->kind == P_BINARY &&
                        !_stricmp(item->op, "..")) {
                        aft_emit_text(e, " >= "); pas_expr_emit(pe, item->a);
                        aft_emit_text(e, " && ");
                        pas_expr_emit(pe, n->a);
                        aft_emit_text(e, " <= "); pas_expr_emit(pe, item->b);
                    } else {
                        aft_emit_text(e, " == "); pas_expr_emit(pe, item);
                    }
                    aft_emit_text(e, ")");
                }
                aft_emit_text(e, "%s)", first ? "0" : "");
            } else {
                const PascalSymbol *set_symbol = n->b && n->b->kind == P_NAME
                    ? pas_find(pe->symbols, n->b->name) : NULL;
                const PascalAst *set_type = set_symbol ? set_symbol->type : NULL;
                int low = 0, high = 0;
                (void)pas_set_limits(pe->symbols, set_type, &low, &high);
                aft_emit_text(e, "aft_pas_in((int)(");
                pas_expr_emit(pe, n->a);
                aft_emit_text(e, "), ");
                pas_expr_emit(pe, n->b);
                aft_emit_text(e, ".words, %d, %d)", low, high);
            }
        } else {
            aft_emit_text(e, "("); pas_expr_emit(pe, n->a);
            aft_emit_text(e, " %s ", op); pas_expr_emit(pe, n->b);
            aft_emit_text(e, ")");
        }
        return;
    }
    if (n->kind == P_INDEX) {
        pas_expr_emit(pe, n->a);
        const PascalSymbol *v = n->a && n->a->kind == P_NAME
            ? pas_find(pe->symbols, n->a->name) : NULL;
        int i = 0;
        for (const PascalAst *x = n->b; x; x = x->next, i++) {
            if (v && v->kind == PT_OPEN_ARRAY)
                aft_emit_text(e, "[aft_pas_index((int)("), pas_expr_emit(pe, x),
                aft_emit_text(e, "), 0, aft_high_%s, \"%s\")]", v->name, v->name);
            else
                aft_emit_text(e, "[aft_pas_index((int)("), pas_expr_emit(pe, x),
                aft_emit_text(e, "), %d, %d, \"%s\")]",
                v ? v->low[i] : 0, v ? v->high[i] : 0,
                v ? v->name : "array");
        }
        return;
    }
    if (n->kind == P_FIELD) {
        pas_expr_emit(pe, n->a); aft_emit_text(e, ".%s", n->name); return;
    }
    if (n->kind == P_DEREF) {
        aft_emit_text(e, "(*"); pas_expr_emit(pe, n->a); aft_emit_text(e, ")");
        return;
    }
}

static void pas_emit_statement(PascalEmit *pe, const PascalAst *n);

static void pas_emit_list(PascalEmit *pe, const PascalAst *n) {
    for (; n; n = n->next) pas_emit_statement(pe, n);
}

static const PascalSymbol *pas_lvalue_symbol(const PascalSymbols *s,
                                             const PascalAst *n) {
    while (n && (n->kind == P_INDEX || n->kind == P_FIELD ||
                 n->kind == P_DEREF)) n = n->a;
    return n && n->kind == P_NAME ? pas_find(s, n->name) : NULL;
}

const PascalAst *pas_lvalue_type(const PascalSymbols *s,
                                        const PascalAst *n) {
    if (!n) return NULL;
    if (n->kind == P_NAME) {
        const PascalSymbol *v = pas_find(s, n->name);
        return v ? v->type : NULL;
    }
    if (n->kind == P_FIELD)
        return pas_record_field_type(s, n->a, n->name);
    if (n->kind == P_INDEX) {
        const PascalAst *array = pas_resolve_type(s, pas_lvalue_type(s, n->a));
        return array && (array->type_kind == PT_ARRAY ||
                         array->type_kind == PT_OPEN_ARRAY) ? array->a : NULL;
    }
    if (n->kind == P_DEREF) {
        const PascalAst *pointer = pas_resolve_type(s, pas_lvalue_type(s, n->a));
        return pointer && pointer->type_kind == PT_POINTER ? pointer->a : NULL;
    }
    return NULL;
}

static void pas_emit_io(PascalEmit *pe, const PascalAst *n) {
    Emitter *e = pe->out;
    const char *name = n->name;
    aft_emit_map(e, n->line, n->column, AFT_CONFIDENCE_SUPPORTED);
    aft_emit_indent(e); aft_emit_text(e, "aft_pas_io_check = %d;\n", n->otherwise ? 0 : 1);
    bool out = !_stricmp(name, "write") || !_stricmp(name, "writeln");
    bool in = !_stricmp(name, "read") || !_stricmp(name, "readln");
    bool nl = !_stricmp(name, "writeln");
    const PascalAst *first = n->a;
    const PascalSymbol *file = first && first->kind == P_NAME
        ? pas_find(pe->symbols, first->name) : NULL;
    const PascalAst *args = file && file->file ? first->next : first;
    if (!_stricmp(name, "assign")) {
        aft_emit_indent(e); aft_emit_text(e, "aft_pas_assign_name(");
        pas_expr_emit(pe, n->a); aft_emit_text(e, "_name, ");
        pas_expr_emit(pe, n->a->next); aft_emit_text(e, ");\n");
        return;
    }
    if (!_stricmp(name, "reset") || !_stricmp(name, "rewrite") ||
        !_stricmp(name, "append")) {
        const PascalAst *ft = file ? pas_resolve_type(pe->symbols, file->type)
                                   : NULL;
        bool text_file = ft && !ft->a;
        const char *mode = !_stricmp(name, "reset")
            ? (text_file ? "r" : "rb")
            : !_stricmp(name, "rewrite") ? (text_file ? "w" : "wb")
                                        : (text_file ? "a" : "ab");
        aft_emit_indent(e); pas_expr_emit(pe, first);
        aft_emit_text(e, " = aft_pas_fopen("); pas_expr_emit(pe, first);
        aft_emit_text(e, "_name, \"%s\", \"%s\");\n", mode, first && first->kind == P_NAME
                    ? first->name : "file");
        return;
    }
    if (!_stricmp(name, "close")) {
        aft_emit_indent(e); aft_emit_text(e, "aft_pas_io(");
        pas_expr_emit(pe, first); aft_emit_text(e, " ? fclose(");
        pas_expr_emit(pe, first); aft_emit_text(e, ") == 0 : 1, \"%s\");\n",
                     first && first->kind == P_NAME ? first->name : "file");
        aft_emit_indent(e); pas_expr_emit(pe, first); aft_emit_text(e, " = NULL;\n");
        return;
    }
    if (!_stricmp(name, "seek")) {
        const PascalAst *ft = file ? pas_resolve_type(pe->symbols, file->type)
                                   : NULL;
        aft_emit_indent(e);
        if (ft && ft->a) {
            aft_emit_text(e, "aft_pas_seek(");
            pas_expr_emit(pe, first);
            aft_emit_text(e, ", (long)(");
            pas_expr_emit(pe, first->next);
            aft_emit_text(e, "), (size_t)sizeof(");
            pas_emit_type(e, pe->symbols, ft->a, "", false, false);
            aft_emit_text(e, "), \"%s\");\n",
                          first && first->kind == P_NAME
                              ? first->name : "file");
        } else {
            aft_emit_text(e, "aft_pas_io(fseek(");
            pas_expr_emit(pe, first); aft_emit_text(e, ", (long)(");
            pas_expr_emit(pe, first->next);
            aft_emit_text(e, "), SEEK_SET) == 0, \"%s\");\n",
                          first && first->kind == P_NAME
                              ? first->name : "file");
        }
        return;
    }
    if (!_stricmp(name, "truncate")) {
        aft_emit_indent(e); aft_emit_text(e, "aft_pas_truncate(");
        pas_expr_emit(pe, first); aft_emit_text(e, ", \"%s\");\n",
                     first && first->kind == P_NAME ? first->name : "file");
        return;
    }
    if (out) {
        if (file && file->file) {
            for (const PascalAst *x = args; x; x = x->next) {
                PascalTypeKind k = pas_expr_type(pe->symbols, x);
                aft_emit_indent(e);
                const PascalSymbol *lv = pas_lvalue_symbol(pe->symbols, x);
                const PascalAst *ft = pas_resolve_type(pe->symbols, file->type);
                if (ft && ft->a && k == PT_RECORD && lv) {
                    aft_emit_text(e, "aft_pas_io(fwrite(");
                    if (!lv->by_ref) aft_emit_text(e, "&(");
                    pas_expr_emit(pe, x);
                    if (!lv->by_ref) aft_emit_text(e, ")");
                    aft_emit_text(e, ", sizeof("); pas_expr_emit(pe, x);
                    aft_emit_text(e, "), 1, %s) == 1, \"%s\");\n",
                                  file->name, file->name);
                } else if (ft && ft->a) {
                    int temporary = ++pe->label_counter;
                    aft_emit_text(e, "{ ");
                    const PascalAst *resolved_elem =
                        pas_resolve_type(pe->symbols, ft->a);
                    if (ft->a->name[0] && resolved_elem &&
                        resolved_elem->type_kind == PT_RECORD) {
                        aft_emit_text(e, "%s ", ft->a->name);
                    } else {
                        pas_emit_type(e, pe->symbols, ft->a, "", false, false);
                    }
                    aft_emit_text(e, "aft_file_value_%d = ", temporary);
                    pas_expr_emit(pe, x);
                    aft_emit_text(e, "; aft_pas_io(fwrite(&aft_file_value_%d, "
                                      "sizeof(aft_file_value_%d), 1, %s) == 1, "
                                      "\"%s\"); }\n",
                                  temporary, temporary,
                                  file->name, file->name);
                } else if (k == PT_STRING) {
                    aft_emit_text(e, "aft_pas_io(fprintf(%s, \"%%s\", ",
                                  file->name);
                    pas_expr_emit(pe, x); aft_emit_text(e, ") >= 0, \"%s\");\n",
                                          file->name);
                } else {
                    aft_emit_text(e, "aft_pas_io(fprintf(%s, \"%s\", ",
                                  file->name, k == PT_REAL ? "%g" :
                                  k == PT_CHAR ? "%c" : "%d");
                    pas_expr_emit(pe, x); aft_emit_text(e, ") >= 0, \"%s\");\n",
                                          file->name);
                }
            }
            if (nl) {
                aft_emit_indent(e);
                aft_emit_text(e, "aft_pas_io(fprintf(%s, \"\\n\") >= 0, \"%s\");\n",
                              file->name, file->name);
            }
            return;
        }
        if (e->cpp && !(file && file->file)) {
            aft_emit_indent(e); aft_emit_text(e, "std::cout");
            for (const PascalAst *x = args; x; x = x->next) {
                aft_emit_text(e, " << "); pas_expr_emit(pe, x);
            }
            if (nl) aft_emit_text(e, " << std::endl");
            aft_emit_text(e, ";\n");
        } else {
            for (const PascalAst *x = args; x; x = x->next) {
                aft_emit_indent(e); aft_emit_text(e, "fprintf(%s, ",
                              file && file->file ? file->name : "stdout");
                PascalTypeKind k = pas_expr_type(pe->symbols, x);
                aft_emit_text(e, "\"%s\", ",
                    k == PT_STRING ? "%s" : k == PT_REAL ? "%g" :
                    k == PT_CHAR ? "%c" : "%d");
                pas_expr_emit(pe, x); aft_emit_text(e, ");\n");
            }
            if (nl) { aft_emit_indent(e); aft_emit_text(e, "fprintf(%s, \"\\n\");\n",
                                     file && file->file ? file->name : "stdout"); }
        }
    } else if (in) {
        for (const PascalAst *x = args; x; x = x->next) {
            PascalTypeKind k = pas_expr_type(pe->symbols, x);
            const PascalSymbol *lv = pas_lvalue_symbol(pe->symbols, x);
            const PascalAst *ft = file
                ? pas_resolve_type(pe->symbols, file->type) : NULL;
            aft_emit_indent(e);
            if (file && ft && ft->a) {
                aft_emit_text(e, "aft_pas_io(fread(");
                if (!lv || !lv->by_ref) aft_emit_text(e, "&(");
                pas_expr_emit(pe, x);
                if (!lv || !lv->by_ref) aft_emit_text(e, ")");
                aft_emit_text(e, ", sizeof("); pas_expr_emit(pe, x);
                aft_emit_text(e, "), 1, %s) == 1, \"%s\");\n",
                              file->name, file->name);
                continue;
            }
            const char *format = k == PT_STRING ? "%255s" :
                                 k == PT_REAL ? "%lf" :
                                 k == PT_CHAR ? " %c" : "%d";
            char string_format[24];
            if (k == PT_STRING && lv) {
                const PascalAst *lt = pas_resolve_type(pe->symbols, lv->type);
                int capacity = lt && lt->high[0] > 0 ? lt->high[0] : 255;
                snprintf(string_format, sizeof(string_format), "%%%ds", capacity);
                format = string_format;
            }
            aft_emit_text(e, "aft_pas_io(fscanf(%s, \"%s\", ",
                              file && file->file ? file->name : "stdin",
                              format);
            if (k != PT_STRING) aft_emit_text(e, lv && lv->by_ref ? "" : "&");
            pas_expr_emit(pe, x); aft_emit_text(e, ") == 1, \"%s\");\n",
                                          file && file->file ? file->name : "stdin");
        }
        if (!_stricmp(name, "readln")) {
            aft_emit_indent(e); aft_emit_text(e, "while (fgetc(%s) != '\\n') { "
                              "if (feof(%s)) break; }\n",
                              file && file->file ? file->name : "stdin",
                              file && file->file ? file->name : "stdin");
        }
    }
}

static void pas_emit_case(PascalEmit *pe, const PascalAst *n) {
    Emitter *e = pe->out;
    aft_emit_map(e, n->line, n->column, AFT_CONFIDENCE_SUPPORTED);
    int label = ++pe->label_counter;
    aft_emit_indent(e); aft_emit_text(e, "{ long long aft_case_%d = (long long)(",
                                      label);
    pas_expr_emit(pe, n->a); aft_emit_text(e, ");\n"); e->indent++;
    bool first = true;
    for (const PascalAst *item = n->b; item; item = item->next) {
        if (item->otherwise) {
            aft_emit_indent(e); aft_emit_text(e, "else {\n");
            e->indent++;
            pas_emit_statement(pe, item->b);
            e->indent--; aft_emit_indent(e); aft_emit_text(e, "}\n");
            continue;
        }
        aft_emit_indent(e); aft_emit_text(e, "%s (", first ? "if" : "else if");
        first = false;
        for (const PascalAst *v = item->a; v; v = v->next) {
            if (v != item->a) aft_emit_text(e, " || ");
            if (v->kind == P_BINARY && !_stricmp(v->op, "..")) {
                aft_emit_text(e, "(aft_case_%d >= (long long)(", label);
                pas_expr_emit(pe, v->a);
                aft_emit_text(e, ") && aft_case_%d <= (long long)(", label);
                pas_expr_emit(pe, v->b); aft_emit_text(e, "))");
            } else {
                aft_emit_text(e, "aft_case_%d == (long long)(", label);
                pas_expr_emit(pe, v); aft_emit_text(e, ")");
            }
        }
        aft_emit_text(e, ") {\n");
        e->indent++; pas_emit_statement(pe, item->b);
        e->indent--; aft_emit_indent(e); aft_emit_text(e, "}\n");
    }
    e->indent--; aft_emit_indent(e); aft_emit_text(e, "}\n");
}

static void pas_emit_statement(PascalEmit *pe, const PascalAst *n) {
    if (!n) return;
    Emitter *e = pe->out;
    switch (n->kind) {
        case P_BLOCK:
            aft_emit_indent(e); aft_emit_text(e, "{\n"); e->indent++;
            pas_emit_list(pe, n->a); e->indent--; aft_emit_indent(e);
            aft_emit_text(e, "}\n"); break;
        case P_ASSIGN: {
            aft_emit_map(e, n->line, n->column, AFT_CONFIDENCE_SUPPORTED);
            PascalTypeKind k = pas_expr_type(pe->symbols, n->a);
            aft_emit_indent(e);
            if (k == PT_SET && n->b && n->b->kind == P_BINARY) {
                const PascalAst *target_type = pas_lvalue_type(
                    pe->symbols, n->a);
                int low = 0, high = 0;
                (void)pas_set_limits(pe->symbols, target_type, &low, &high);
                int words = (high - low + 64) / 64;
                const char *function = !strcmp(n->b->op, "+")
                    ? "aft_pas_set_union"
                    : !strcmp(n->b->op, "-")
                    ? "aft_pas_set_difference"
                    : "aft_pas_set_intersection";
                aft_emit_text(e, "%s(", function);
                pas_expr_emit(pe, n->a);
                aft_emit_text(e, ".words, ");
                pas_expr_emit(pe, n->b->a);
                aft_emit_text(e, ".words, ");
                pas_expr_emit(pe, n->b->b);
                aft_emit_text(e, ".words, %d);\n", words);
            } else if (k == PT_SET && n->b && n->b->kind == P_SET) {
                const PascalAst *target_type = pas_lvalue_type(
                    pe->symbols, n->a);
                int low = 0, high = 0;
                (void)pas_set_limits(pe->symbols, target_type, &low, &high);
                int words = (high - low + 64) / 64;
                aft_emit_text(e, "aft_pas_set_clear(");
                pas_expr_emit(pe, n->a);
                aft_emit_text(e, ".words, %d);\n", words > 0 ? words : 1);
                for (const PascalAst *item = n->b->a; item; item = item->next) {
                    aft_emit_indent(e);
                    aft_emit_text(e, item->kind == P_BINARY &&
                                  !_stricmp(item->op, "..")
                                      ? "aft_pas_set_put_range("
                                      : "aft_pas_set_put(");
                    pas_expr_emit(pe, n->a);
                    aft_emit_text(e, ".words, ");
                    if (item->kind == P_BINARY &&
                        !_stricmp(item->op, "..")) {
                        pas_expr_emit(pe, item->a);
                        aft_emit_text(e, ", ");
                        pas_expr_emit(pe, item->b);
                    } else pas_expr_emit(pe, item);
                    aft_emit_text(e, ", %d, %d);\n", low, high);
                }
            } else if (k == PT_SET) {
                const PascalAst *target_type = pas_lvalue_type(
                    pe->symbols, n->a);
                int low = 0, high = 0;
                (void)pas_set_limits(pe->symbols, target_type, &low, &high);
                int words = (high - low + 64) / 64;
                aft_emit_text(e, "aft_pas_set_copy(");
                pas_expr_emit(pe, n->a);
                aft_emit_text(e, ".words, ");
                pas_expr_emit(pe, n->b);
                aft_emit_text(e, ".words, %d);\n", words);
            } else if (k == PT_STRING) {
                const PascalAst *target_type = pas_lvalue_type(pe->symbols, n->a);
                target_type = pas_resolve_type(pe->symbols, target_type);
                int capacity = target_type && target_type->high[0] > 0
                    ? target_type->high[0] + 1 : 256;
                aft_emit_text(e, "aft_pas_assign_n("); pas_expr_emit(pe, n->a);
                aft_emit_text(e, ", %d", capacity);
                aft_emit_text(e, ", "); pas_expr_emit(pe, n->b);
                aft_emit_text(e, ");\n");
            } else {
                pas_expr_emit(pe, n->a);
                aft_emit_text(e, " = ");
                const PascalSymbol *target = pas_lvalue_symbol(pe->symbols, n->a);
                const PascalAst *target_type = pas_resolve_type(
                    pe->symbols, pas_lvalue_type(pe->symbols, n->a));
                if (target_type && target_type->type_kind == PT_SUBRANGE) {
                    aft_emit_text(e, "aft_pas_range(");
                    pas_expr_emit(pe, n->b);
                    aft_emit_text(e, ", %d, %d, \"%s\")",
                                  target_type->low[0], target_type->high[0],
                                  target ? target->name : "subrange");
                } else pas_expr_emit(pe, n->b);
                aft_emit_text(e, ";\n");
            }
            break;
        }
        case P_CALL:
            aft_emit_map(e, n->line, n->column, AFT_CONFIDENCE_SUPPORTED);
            aft_emit_indent(e);
            if (!_stricmp(n->name, "break")) {
                if (pe->loop_label) aft_emit_text(e, "goto aft_loop_break_%d;\n",
                                                  pe->loop_label);
                else aft_emit_text(e, "/* invalid BREAK omitted */\n");
            } else if (!_stricmp(n->name, "continue")) {
                if (pe->loop_label) aft_emit_text(e, "goto aft_loop_continue_%d;\n",
                                                  pe->loop_label);
                else aft_emit_text(e, "/* invalid CONTINUE omitted */\n");
            } else {
                pas_call_emit(pe, n); aft_emit_text(e, ";\n");
            }
            break;
        case P_IO: pas_emit_io(pe, n); break;
        case P_IF:
            aft_emit_map(e, n->line, n->column, AFT_CONFIDENCE_SUPPORTED);
            aft_emit_indent(e); aft_emit_text(e, "if (");
            if (n->a && n->a->kind == P_BINARY && strcmp(n->a->op, "=") == 0 &&
                pas_expr_type(pe->symbols, n->a->a) != PT_SET &&
                pas_expr_type(pe->symbols, n->a->a) != PT_STRING &&
                pas_expr_type(pe->symbols, n->a->b) != PT_STRING) {
                pas_expr_emit(pe, n->a->a); aft_emit_text(e, " == ");
                pas_expr_emit(pe, n->a->b);
            } else {
                pas_expr_emit(pe, n->a);
            }
            aft_emit_text(e, ") {\n"); e->indent++; pas_emit_statement(pe, n->b);
            e->indent--; aft_emit_indent(e); aft_emit_text(e, "}\n");
            if (n->c) {
                aft_emit_indent(e); aft_emit_text(e, "else {\n"); e->indent++;
                pas_emit_statement(pe, n->c); e->indent--; aft_emit_indent(e);
                aft_emit_text(e, "}\n");
            }
            break;
        case P_WHILE:
            aft_emit_map(e, n->line, n->column, AFT_CONFIDENCE_SUPPORTED);
            {
            int outer = pe->loop_label;
            pe->loop_label = ++pe->label_counter;
            int label = pe->loop_label;
            aft_emit_indent(e); aft_emit_text(e, "aft_loop_continue_%d:\n", label);
            aft_emit_indent(e); aft_emit_text(e, "while (");
            if (n->a && n->a->kind == P_BINARY && strcmp(n->a->op, "=") == 0 &&
                pas_expr_type(pe->symbols, n->a->a) != PT_SET &&
                pas_expr_type(pe->symbols, n->a->a) != PT_STRING &&
                pas_expr_type(pe->symbols, n->a->b) != PT_STRING) {
                pas_expr_emit(pe, n->a->a); aft_emit_text(e, " == ");
                pas_expr_emit(pe, n->a->b);
            } else {
                pas_expr_emit(pe, n->a);
            }
            aft_emit_text(e, ") {\n"); e->indent++; pas_emit_statement(pe, n->b);
            e->indent--; aft_emit_indent(e); aft_emit_text(e, "}\n");
            aft_emit_indent(e); aft_emit_text(e, "aft_loop_break_%d: ;\n", label);
            pe->loop_label = outer;
            }
            break;
        case P_REPEAT:
            aft_emit_map(e, n->line, n->column, AFT_CONFIDENCE_SUPPORTED);
            {
            int outer = pe->loop_label;
            pe->loop_label = ++pe->label_counter;
            int label = pe->loop_label;
            aft_emit_indent(e); aft_emit_text(e, "do {\n"); e->indent++;
            pas_emit_list(pe, n->a); e->indent--; aft_emit_indent(e);
            aft_emit_text(e, "aft_loop_continue_%d: ;\n", label);
            aft_emit_text(e, "} while (!("); pas_expr_emit(pe, n->b);
            aft_emit_text(e, "));\n");
            aft_emit_indent(e); aft_emit_text(e, "aft_loop_break_%d: ;\n", label);
            pe->loop_label = outer;
            }
            break;
        case P_FOR:
            aft_emit_map(e, n->line, n->column, AFT_CONFIDENCE_SUPPORTED);
            {
            int outer = pe->loop_label;
            pe->loop_label = ++pe->label_counter;
            int label = pe->loop_label;
            aft_emit_indent(e); aft_emit_text(e, "for (%s = ", n->name);
            pas_expr_emit(pe, n->a); aft_emit_text(e, "; %s %s= ", n->name,
                n->downto ? ">" : "<"); pas_expr_emit(pe, n->b);
            aft_emit_text(e, "; %s%s) {\n", n->name, n->downto ? "--" : "++");
            e->indent++; pas_emit_statement(pe, n->c); e->indent--;
            aft_emit_indent(e); aft_emit_text(e, "aft_loop_continue_%d: ;\n", label);
            aft_emit_text(e, "}\n");
            aft_emit_indent(e); aft_emit_text(e, "aft_loop_break_%d: ;\n", label);
            pe->loop_label = outer;
            }
            break;
        case P_CASE: pas_emit_case(pe, n); break;
        case P_WITH: {
            const PascalAst *outer_with = pe->with_expr;
            aft_emit_map(e, n->line, n->column, AFT_CONFIDENCE_SUPPORTED);
            aft_emit_indent(e); aft_emit_text(e, "{ /* with ");
            pas_expr_emit(pe, n->a); aft_emit_text(e, " */\n");
            e->indent++; pe->with_expr = n->a; pas_emit_statement(pe, n->b);
            pe->with_expr = outer_with; e->indent--; aft_emit_indent(e);
            aft_emit_text(e, "}\n"); break;
        }
        case P_LABEL:
            aft_emit_map(e, n->line, n->column, AFT_CONFIDENCE_SUPPORTED);
            aft_emit_indent(e); aft_emit_text(e, "aft_label_%s: ;\n", n->name);
            pas_emit_statement(pe, n->a); break;
        case P_GOTO:
            aft_emit_map(e, n->line, n->column, AFT_CONFIDENCE_SUPPORTED);
            aft_emit_indent(e); aft_emit_text(e, "goto aft_label_%s;\n", n->name);
            break;
        case P_NEW:
            aft_emit_map(e, n->line, n->column, AFT_CONFIDENCE_SUPPORTED);
            aft_emit_indent(e); pas_expr_emit(pe, n->a);
            aft_emit_text(e, " = ");
            if (e->cpp) {
                aft_emit_text(e, "static_cast<decltype(");
                pas_expr_emit(pe, n->a); aft_emit_text(e, ")>(");
            }
            aft_emit_text(e, "aft_pas_alloc(sizeof(*("); pas_expr_emit(pe, n->a);
            aft_emit_text(e, ")), \"%s\")%s;\n",
                          n->a && n->a->kind == P_NAME ? n->a->name : "pointer",
                          e->cpp ? ")" : ""); break;
        case P_DISPOSE:
            aft_emit_map(e, n->line, n->column, AFT_CONFIDENCE_SUPPORTED);
            aft_emit_indent(e); aft_emit_text(e, "free(");
            pas_expr_emit(pe, n->a); aft_emit_text(e, "); "); pas_expr_emit(pe, n->a);
            aft_emit_text(e, " = NULL;\n"); break;
        case P_EXIT:
            aft_emit_map(e, n->line, n->column, AFT_CONFIDENCE_SUPPORTED);
            aft_emit_indent(e);
            if (!n->otherwise && pe->scope) {
                if (pe->scope->is_function) {
                    if (n->a) {
                        aft_emit_text(e, "aft_result_%s = ", pe->scope->name);
                        pas_expr_emit(pe, n->a); aft_emit_text(e, "; ");
                    }
                    aft_emit_text(e, "goto aft_exit_%s;\n", pe->scope->name);
                } else aft_emit_text(e, "return;\n");
            } else if (n->a) {
                aft_emit_text(e, "exit("); pas_expr_emit(pe, n->a);
                aft_emit_text(e, ");\n");
            } else aft_emit_text(e, "exit(0);\n");
            break;
        default: break;
    }
}

static void pas_emit_declarations(PascalEmit *pe, const PascalAst *decls,
                                  bool routines) {
    Emitter *e = pe->out;
    for (const PascalAst *n = decls; n; n = n->next) {
        if (routines != (n->kind == P_ROUTINE)) continue;
        if (n->kind == P_CONST) {
            aft_emit_indent(e); aft_emit_text(e, "static const ");
            PascalAst inferred_type = {.type_kind=PT_INTEGER};
            if (pas_expr_type(pe->symbols, n->a) == PT_STRING)
                inferred_type.type_kind = PT_STRING;
            else if (pas_expr_type(pe->symbols, n->a) == PT_CHAR)
                inferred_type.type_kind = PT_CHAR;
            else if (pas_expr_type(pe->symbols, n->a) == PT_REAL)
                inferred_type.type_kind = PT_REAL;
            else if (pas_expr_type(pe->symbols, n->a) == PT_BOOLEAN)
                inferred_type.type_kind = PT_BOOLEAN;
            pas_emit_type(e, pe->symbols,
                          n->b ? n->b : &inferred_type, n->name, true, false);
            aft_emit_text(e, " = "); pas_expr_emit(pe, n->a); aft_emit_text(e, ";\n");
        } else if (n->kind == P_TYPEDECL) {
            aft_emit_indent(e);
            if (n->a->type_kind == PT_RECORD) {
                aft_emit_text(e, "typedef "); pas_emit_type(e, pe->symbols, n->a,
                              "", true, false); aft_emit_text(e, " %s;\n", n->name);
            } else if (n->a->type_kind == PT_ENUM) {
                aft_emit_text(e, "typedef enum {");
                for (const PascalAst *x = n->a->a; x; x = x->next)
                    aft_emit_text(e, "%s%s", x->name, x->next ? ", " : "");
                aft_emit_text(e, "} %s;\n", n->name);
            } else if (n->a->type_kind == PT_ARRAY) {
                aft_emit_text(e, "typedef "); pas_emit_type(e, pe->symbols, n->a,
                              n->name, true, false); aft_emit_text(e, ";\n");
            } else {
                aft_emit_text(e, "typedef "); pas_emit_type(e, pe->symbols, n->a,
                              n->name, true, false); aft_emit_text(e, ";\n");
            }
        } else if (n->kind == P_DECL) {
            aft_emit_map(e, n->line, n->column, AFT_CONFIDENCE_SUPPORTED);
            for (const PascalAst *name = n->a; name; name = name->next) {
                aft_emit_indent(e); pas_emit_type(e, pe->symbols, n->b,
                              name->name, true, false);
                aft_emit_text(e, ";\n");
                if (pas_type_kind(pe->symbols, n->b) == PT_FILE) {
                    aft_emit_indent(e); aft_emit_text(e, "char %s_name[1024];\n",
                                                       name->name);
                }
            }
        }
    }
}

static void pas_emit_signature(PascalEmit *pe, const PascalAst *r,
                               bool prototype) {
    Emitter *e = pe->out;
    if (prototype) aft_emit_map(e, r->line, r->column, AFT_CONFIDENCE_SUPPORTED);
    if (prototype && r->external && e->cpp) aft_emit_text(e, "extern \"C\" ");
    if (r->is_function) pas_emit_type(e, pe->symbols, r->b, "", false, false);
    else aft_emit_text(e, "void");
    aft_emit_text(e, " %s(", r->external && r->external_name[0]
                           ? r->external_name : r->name);
    bool any = false;
    for (const PascalAst *g = r->a; g; g = g->next) {
        for (const PascalAst *p = g->a; p; p = p->next) {
            if (any) aft_emit_text(e, ", ");
            any = true;
            PascalTypeKind k = pas_type_kind(pe->symbols, g->b);
            if (g->by_ref) {
                if (e->cpp) {
                    pas_emit_type(e, pe->symbols, g->b, "", false, true);
                    aft_emit_text(e, " &%s", p->name);
                } else {
                    pas_emit_type(e, pe->symbols, g->b, "", false, true);
                    aft_emit_text(e, " *%s", p->name);
                }
            } else {
                pas_emit_type(e, pe->symbols, g->b, p->name, false, true);
                if (k == PT_OPEN_ARRAY)
                    aft_emit_text(e, ", int aft_high_%s", p->name);
            }
        }
    }
    if (!any) aft_emit_text(e, "void");
    aft_emit_text(e, ")");
    (void)prototype;
}

static void pas_emit_routine(PascalEmit *pe, const PascalAst *r) {
    if (r->forward || r->external) return;
    Emitter *e = pe->out;
    PascalSymbols local = *pe->symbols;
    pas_collect_scope(&local, r->c, 1);
    for (const PascalAst *group = r->a; group; group = group->next) {
        for (const PascalAst *name = group->a; name; name = name->next) {
            pas_add_symbol(&local, name->name, name, group->b, 1);
            local.items[local.count - 1].by_ref = group->by_ref;
        }
    }
    if (r->is_function) pas_add_symbol(&local, r->name, r, r->b, 1);
    if (r->is_function) pas_add_symbol(&local, "Result", r, r->b, 1);
    PascalEmit local_emit = *pe;
    local_emit.symbols = &local;
    e->indent = 0;
    pas_emit_signature(pe, r, false); aft_emit_text(e, " {\n"); e->indent = 1;
    pas_emit_declarations(&local_emit, r->c, false);
    if (r->is_function) {
        char result_name[280];
        snprintf(result_name, sizeof(result_name), "aft_result_%s", r->name);
        aft_emit_indent(e);
        pas_emit_type(e, pe->symbols, r->b, result_name, true, false);
        aft_emit_text(e, ";\n");
    }
    local_emit.scope = r;
    pas_emit_list(&local_emit, r->d->a);
    if (r->is_function) {
        aft_emit_indent(e); aft_emit_text(e, "aft_exit_%s: ;\n", r->name);
        aft_emit_indent(e); aft_emit_text(e, "return aft_result_%s;\n", r->name);
    }
    e->indent = 0; aft_emit_text(e, "}\n\n");
}

static void pas_emit_runtime(Emitter *e) {
    aft_emit_text(e, "#define _CRT_SECURE_NO_WARNINGS\n");
    aft_emit_text(e, "#define _POSIX_C_SOURCE 200809L\n");
    if (e->cpp) {
        aft_emit_text(e, "#include <iostream>\n#include <cmath>\n#include <cctype>\n");
    }
    aft_emit_lines(e, pas_runtime_prelude,
                   sizeof(pas_runtime_prelude) / sizeof(pas_runtime_prelude[0]));
}

static bool pas_translate(const char *source, const char *source_path,
                           bool cpp_output, char *output, size_t output_size,
                           char *diagnostic, size_t diagnostic_size,
                           AftTranslationMetadata *meta) {
    if (meta) memset(meta, 0, sizeof(*meta));
    if (!aft_validate_api_buffers(source, output, output_size, diagnostic,
                                  diagnostic_size, meta))
        return false;
    PascalParser p = {.input=source, .cursor=source, .line=1, .column=1,
                      .diagnostic=diagnostic, .diagnostic_size=diagnostic_size};
    pas_next(&p);
    PascalAst *root = pas_program(&p);
    if (p.failed || !root) {
        aft_meta_mark(meta, p.token.line, p.token.column, AFT_CONFIDENCE_MANUAL);
        pas_free(root); return false;
    }
    (void)source_path;
    AftDiagnostics *d = calloc(1, sizeof(*d));
    PascalSymbols *symbols = calloc(1, sizeof(*symbols));
    if (!d || !symbols) {
        free(d); free(symbols);
        snprintf(diagnostic, diagnostic_size, "Out of memory translating Pascal");
        pas_free(root); return false;
    }
    pas_build_semantics(root, d);
    if (d->errors) {
        snprintf(diagnostic, diagnostic_size, "Line %d, column %d: %s",
                 d->items[0].source_line, d->items[0].source_column,
                 d->items[0].message);
        aft_meta_mark(meta, d->items[0].source_line, d->items[0].source_column,
                      AFT_CONFIDENCE_MANUAL);
        free(d); free(symbols);
        pas_free(root); return false;
    }
    pas_collect_scope(symbols, root->a, 0);
    Emitter e; aft_emit_init(&e, output, output_size, cpp_output, meta);
    PascalEmit pe = {.out=&e, .symbols=symbols, .scope=NULL};
    aft_emit_text(&e, "// Transpiled by AFT from Pascal (verified bounded-ordinal ABI profile)\n");
    aft_emit_text(&e, "// confidence: portable statements supported; unsupported source fails before emission\n");
    pas_emit_runtime(&e);
    pas_emit_declarations(&pe, root->a, false);
    for (const PascalAst *r = root->a; r; r = r->next)
        if (r->kind == P_ROUTINE) {
            pas_emit_signature(&pe, r, true); aft_emit_text(&e, ";\n");
        }
    aft_emit_text(&e, "\n");
    for (const PascalAst *r = root->a; r; r = r->next)
        if (r->kind == P_ROUTINE) pas_emit_routine(&pe, r);
    aft_emit_text(&e, "int main(void) {\n"); e.indent = 1;
    pas_emit_list(&pe, root->c->a); aft_emit_text(&e, "    return 0;\n}\n");
    if (e.overflow || e.length >= output_size) {
        snprintf(diagnostic, diagnostic_size,
                 "Generated Pascal C exceeds output buffer");
        aft_meta_mark(meta, 1, 1, AFT_CONFIDENCE_MANUAL);
        free(d); free(symbols);
        pas_free(root);
        return false;
    }
    bool ok = !d->errors;
    free(d); free(symbols);
    pas_free(root);
    return ok;
}

bool aft_transpile_pascal_ex(const char *source, bool cpp_output,
                             char *output, size_t output_size,
                             char *diagnostic, size_t diagnostic_size,
                             AftTranslationMetadata *meta) {
    return pas_translate(source, NULL, cpp_output, output, output_size,
                          diagnostic, diagnostic_size, meta);
}

bool aft_transpile_pascal_path_ex(const char *source, const char *source_path,
                                  bool cpp_output, char *output,
                                  size_t output_size, char *diagnostic,
                                  size_t diagnostic_size,
                                  AftTranslationMetadata *meta) {
    return pas_translate(source, source_path, cpp_output, output, output_size,
                          diagnostic, diagnostic_size, meta);
}

bool aft_transpile_pascal(const char *source, bool cpp_output,
                          char *output, size_t output_size,
                          char *diagnostic, size_t diagnostic_size) {
    return aft_transpile_pascal_ex(source, cpp_output, output, output_size,
                                   diagnostic, diagnostic_size, NULL);
}

void aft_collect_pascal_diagnostics(const char *source,
                                    AftDiagnostics *diagnostics) {
    memset(diagnostics, 0, sizeof(*diagnostics));
    PascalParser p = {.input=source, .cursor=source, .line=1, .column=1};
    char error[1024] = {0};
    p.diagnostic = error; p.diagnostic_size = sizeof(error);
    pas_next(&p);
    PascalAst *root = pas_program(&p);
    if (p.failed || !root) {
        int line = 1, column = 1;
        sscanf(error, "Line %d, column %d:", &line, &column);
        aft_diag_add(diagnostics, AFT_DIAG_ERROR, line, column,
                     error[0] ? error : "Pascal parse failed");
        pas_free(root); return;
    }
    pas_build_semantics(root, diagnostics);
    pas_free(root);
}
