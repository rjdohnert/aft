#define _CRT_SECURE_NO_WARNINGS
#include "pascal_internal.h"


const PascalAst *pas_resolve_type(const PascalSymbols *s,
                                         const PascalAst *t);
const PascalSymbol *pas_find(const PascalSymbols *s, const char *name);
const PascalAst *pas_record_field_type(const PascalSymbols *s,
                                              const PascalAst *base,
                                              const char *field) {
    const PascalAst *record = NULL;
    if (base && base->kind == P_NAME) {
        const PascalSymbol *v = pas_find(s, base->name);
        record = v ? pas_resolve_type(s, v->type) : NULL;
    } else if (base && base->kind == P_FIELD) {
        const PascalAst *parent = pas_record_field_type(s, base->a, base->name);
        record = parent ? pas_resolve_type(s, parent) : NULL;
    } else if (base && base->kind == P_INDEX) {
        if (base->a && base->a->kind == P_NAME) {
            const PascalSymbol *v = pas_find(s, base->a->name);
            const PascalAst *array = v ? pas_resolve_type(s, v->type) : NULL;
            record = array && array->type_kind == PT_ARRAY
                ? pas_resolve_type(s, array->a) : NULL;
        }
    }
    if (!record || record->type_kind != PT_RECORD) return NULL;
    for (const PascalAst *decl = record->a; decl; decl = decl->next)
        for (const PascalAst *name = decl->a; name; name = name->next)
            if (_stricmp(name->name, field) == 0) return decl->b;
    return NULL;
}

PascalTypeKind pas_type_kind(const PascalSymbols *s, const PascalAst *t) {
    if (!t) return PT_INVALID;
    if (t->type_kind != PT_NAMED) return t->type_kind;
    for (int i = 0; i < s->count; i++)
        if (s->items[i].node && s->items[i].node->kind == P_TYPEDECL &&
            _stricmp(s->items[i].name, t->name) == 0)
            return pas_type_kind(s, s->items[i].node->a);
    return PT_INVALID;
}

const PascalAst *pas_resolve_type(const PascalSymbols *s,
                                         const PascalAst *t) {
    if (!t || t->type_kind != PT_NAMED) return t;
    for (int i = 0; i < s->count; i++)
        if (s->items[i].node && s->items[i].node->kind == P_TYPEDECL &&
            _stricmp(s->items[i].name, t->name) == 0)
            return pas_resolve_type(s, s->items[i].node->a);
    return t;
}

bool pas_set_limits(const PascalSymbols *s, const PascalAst *t,
                           int *low, int *high) {
    const PascalAst *set = pas_resolve_type(s, t);
    if (!set || set->type_kind != PT_SET) return false;
    const PascalAst *base = pas_resolve_type(s, set->a);
    if (!base) return false;
    if (base->type_kind == PT_SUBRANGE) {
        *low = base->low[0];
        *high = base->high[0];
        return true;
    }
    if (base->type_kind == PT_BOOLEAN) {
        *low = 0; *high = 1; return true;
    }
    if (base->type_kind == PT_ENUM) {
        int count = 0;
        for (const PascalAst *x = base->a; x; x = x->next) count++;
        if (!count) return false;
        *low = 0; *high = count - 1; return true;
    }
    return false;
}

const PascalSymbol *pas_find(const PascalSymbols *s, const char *name) {
    for (int i = s->count - 1; i >= 0; i--)
        if (_stricmp(s->items[i].name, name) == 0) return &s->items[i];
    return NULL;
}

void pas_add_symbol(PascalSymbols *s, const char *name,
                           const PascalAst *node, const PascalAst *type,
                           int scope) {
    if (s->count >= 256) return;
    PascalSymbol *v = &s->items[s->count++];
    memset(v, 0, sizeof(*v));
    snprintf(v->name, sizeof(v->name), "%s", name);
    v->node = node; v->type = type; v->scope = scope;
    v->kind = pas_type_kind(s, type);
    if (v->kind == PT_ARRAY || v->kind == PT_OPEN_ARRAY) {
        const PascalAst *r = pas_resolve_type(s, type);
        v->array = true;
        if (r) {
            v->dimensions = r->dimensions;
            for (int i = 0; i < r->dimensions && i < 8; i++) {
                v->low[i] = r->low[i]; v->high[i] = r->high[i];
            }
        }
    }
    v->file = v->kind == PT_FILE;
    v->record = v->kind == PT_RECORD;
    v->function = node && node->kind == P_ROUTINE;
}

void pas_collect_scope(PascalSymbols *s, const PascalAst *decls,
                              int scope) {
    for (const PascalAst *n = decls; n; n = n->next) {
        if (n->kind == P_TYPEDECL) {
            pas_add_symbol(s, n->name, n, n->a, scope);
            if (n->a->type_kind == PT_ENUM)
                for (const PascalAst *member = n->a->a; member;
                     member = member->next)
                    pas_add_symbol(s, member->name, member, n->a, scope);
        }
        else if (n->kind == P_CONST)
            pas_add_symbol(s, n->name, n, n->b, scope);
        else if (n->kind == P_DECL) {
            for (const PascalAst *name = n->a; name; name = name->next)
                pas_add_symbol(s, name->name, name, n->b, scope);
        } else if (n->kind == P_ROUTINE) {
            pas_add_symbol(s, n->name, n, n->b, scope);
        }
    }
}

PascalTypeKind pas_expr_type(const PascalSymbols *s,
                                    const PascalAst *n) {
    if (!n) return PT_INVALID;
    if (n->kind == P_LITERAL) {
        if (n->token.kind == TK_STRING || !strcmp(n->value, "nil"))
            return strcmp(n->value, "nil") ? PT_STRING : PT_POINTER;
        if (n->token.kind == TK_CHAR) return PT_CHAR;
        if (strchr(n->value, '.') || strchr(n->value, 'e') ||
            strchr(n->value, 'E')) return PT_REAL;
        return PT_INTEGER;
    }
    if (n->kind == P_NAME) {
        const PascalSymbol *v = pas_find(s, n->name);
        return v ? v->kind : PT_INVALID;
    }
    if (n->kind == P_FIELD) {
        const PascalAst *t = pas_record_field_type(s, n->a, n->name);
        return pas_type_kind(s, t);
    }
    if (n->kind == P_INDEX) {
        const PascalAst *base = n->a;
        if (base && base->kind == P_NAME) {
            const PascalSymbol *v = pas_find(s, base->name);
            if (v && (v->kind == PT_ARRAY || v->kind == PT_OPEN_ARRAY)) {
                const PascalAst *t = pas_resolve_type(s, v->type);
                return t && t->a ? pas_type_kind(s, t->a) : PT_INVALID;
            }
        }
        return PT_INVALID;
    }
    if (n->kind == P_DEREF) {
        const PascalAst *base = n->a;
        if (base && base->kind == P_NAME) {
            const PascalSymbol *v = pas_find(s, base->name);
            const PascalAst *t = v ? pas_resolve_type(s, v->type) : NULL;
            if (t && t->type_kind == PT_POINTER)
                return pas_type_kind(s, t->a);
        }
        return PT_INVALID;
    }
    if (n->kind == P_CALL) {
        const PascalSymbol *f = pas_find(s, n->name);
        if (f && f->function) return pas_type_kind(s, f->type);
        if (!_stricmp(n->name, "length") || !_stricmp(n->name, "pos") ||
            !_stricmp(n->name, "ord") || !_stricmp(n->name, "sizeof") ||
            !_stricmp(n->name, "low") || !_stricmp(n->name, "high"))
            return PT_INTEGER;
        if (!_stricmp(n->name, "abs") || !_stricmp(n->name, "sqr") ||
            !_stricmp(n->name, "sqrt") || !_stricmp(n->name, "sin") ||
            !_stricmp(n->name, "cos") || !_stricmp(n->name, "exp") ||
            !_stricmp(n->name, "ln") || !_stricmp(n->name, "random"))
            return pas_expr_type(s, n->a) == PT_REAL ? PT_REAL : PT_INTEGER;
        if (!_stricmp(n->name, "copy") || !_stricmp(n->name, "upcase") ||
            !_stricmp(n->name, "lowercase") || !_stricmp(n->name, "trim"))
            return PT_STRING;
        return PT_INVALID;
    }
    if (n->kind == P_UNARY) {
        if (!_stricmp(n->op, "not")) return PT_BOOLEAN;
        return pas_expr_type(s, n->a);
    }
    if (n->kind == P_SET) return PT_SET;
    if (n->kind == P_BINARY) {
        PascalTypeKind a = pas_expr_type(s, n->a);
        PascalTypeKind b = pas_expr_type(s, n->b);
        if (!strcmp(n->op, "+") &&
            (a == PT_STRING || a == PT_CHAR ||
             b == PT_STRING || b == PT_CHAR))
            return PT_STRING;
        if (a == PT_SET && b == PT_SET &&
            (!strcmp(n->op, "+") || !strcmp(n->op, "-") ||
             !strcmp(n->op, "*")))
            return PT_SET;
        if ((n->token.kind >= TK_EQ && n->token.kind <= TK_GT) ||
            !_stricmp(n->op, "in") || !_stricmp(n->op, "and") ||
            !_stricmp(n->op, "or") || !_stricmp(n->op, "xor"))
            return PT_BOOLEAN;
        if (_stricmp(n->op, "/") == 0 || a == PT_REAL || b == PT_REAL)
            return PT_REAL;
        return PT_INTEGER;
    }
    return PT_INVALID;
}

static void pas_diag(AftDiagnostics *d, const PascalAst *n, const char *msg) {
    aft_diag_add(d, AFT_DIAG_ERROR, n ? n->line : 1, n ? n->column : 1, msg);
}

static bool pas_is_builtin(const char *name) {
    static const char *names[] = {
        "abs","sqr","sqrt","sin","cos","tan","arctan","exp","ln",
        "round","trunc","frac","odd","pred","succ","ord","chr","random",
        "length","copy","concat","pos","delete","insert","val","str",
        "upcase","lowercase","trim","copy","inc","dec","break","continue",
        "fillchar","sizeof","low","high","length","exit","halt"
    };
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
        if (_stricmp(name, names[i]) == 0) return true;
    return false;
}

static void pas_check_expr(const PascalAst *n, const PascalSymbols *s,
                           AftDiagnostics *d) {
    if (!n) return;
    if (n->kind == P_NAME) {
        if (_stricmp(n->name, "IOResult") == 0)
            return;
        else if (!pas_find(s, n->name) &&
            !(s->with_base &&
              pas_record_field_type(s, s->with_base, n->name))) {
            char msg[560]; snprintf(msg, sizeof(msg),
                "Undeclared identifier '%s'.", n->name);
            pas_diag(d, n, msg);
        }
    } else if (n->kind == P_CALL && !pas_is_builtin(n->name) &&
               !pas_find(s, n->name)) {
        char msg[560]; snprintf(msg, sizeof(msg),
            "Undeclared procedure or function '%s'.", n->name);
        pas_diag(d, n, msg);
    }
    if (n->kind == P_CALL) {
        const PascalSymbol *routine = pas_find(s, n->name);
        if (routine && routine->node && routine->node->kind == P_ROUTINE) {
            int expected = 0, required = 0;
            const PascalAst *formal = routine->node->a;
            const PascalAst *actuals = n->a;
            const PascalAst *name = formal ? formal->a : NULL;
            bool saw_default = false;
            while (formal || actuals) {
                if (name) {
                    expected++;
                    if (formal->c) saw_default = true;
                    else {
                        required++;
                        if (saw_default)
                            pas_diag(d, name,
                                     "A required parameter cannot follow a parameter with a default value.");
                    }
                    if (actuals) {
                        PascalTypeKind ft = pas_type_kind(s, formal->b);
                        PascalTypeKind at = pas_expr_type(s, actuals);
                        bool open_array = ft == PT_OPEN_ARRAY &&
                            (at == PT_ARRAY || at == PT_OPEN_ARRAY);
                        if (ft == PT_SET && actuals->kind == P_SET)
                            pas_diag(d, actuals,
                                     "Set-literal call temporaries are unsupported-by-design; assign the literal to a bounded set variable first");
                        if (ft == PT_OPEN_ARRAY && !open_array &&
                            actuals->kind == P_SET)
                            pas_diag(d, actuals,
                                     "Open-array temporaries and array-of-const category payloads are unsupported-by-design; pass an addressable fixed array");
                        bool numeric = (ft == PT_INTEGER || ft == PT_REAL) &&
                                       (at == PT_INTEGER || at == PT_REAL);
                        if (ft != at && !numeric && !open_array &&
                            ft != PT_NAMED &&
                            ft != PT_INVALID && at != PT_INVALID) {
                            char msg[560];
                            snprintf(msg, sizeof(msg),
                                "Argument for parameter '%s' has incompatible type.",
                                name->name);
                            pas_diag(d, actuals, msg);
                        }
                        if (formal->by_ref && actuals->kind != P_NAME &&
                            actuals->kind != P_INDEX && actuals->kind != P_FIELD &&
                            actuals->kind != P_DEREF)
                            pas_diag(d, actuals,
                                     "VAR parameter requires an assignable lvalue.");
                    }
                    name = name->next;
                }
                if (!name && formal) {
                    formal = formal->next;
                    name = formal ? formal->a : NULL;
                }
                if (actuals) actuals = actuals->next;
            }
            const PascalAst *x = n->a;
            int count = 0;
            for (; x; x = x->next) count++;
            if (count < required || count > expected) {
                char msg[560];
                if (required == expected)
                    snprintf(msg, sizeof(msg),
                             "Routine '%s' expects %d arguments, found %d.",
                             n->name, expected, count);
                else
                    snprintf(msg, sizeof(msg),
                             "Routine '%s' expects %d..%d arguments, found %d.",
                             n->name, required, expected, count);
                pas_diag(d, n, msg);
            }
        }
    }
    if (n->kind == P_INDEX) {
        const PascalSymbol *v = n->a && n->a->kind == P_NAME
            ? pas_find(s, n->a->name) : NULL;
        if (!v || !v->array)
            pas_diag(d, n, "Indexed expression does not denote an array.");
        else {
            int count = 0;
            for (const PascalAst *x = n->b; x; x = x->next) {
                if (pas_expr_type(s, x) != PT_INTEGER)
                    pas_diag(d, x, "Array index must have ordinal integer type.");
                count++;
            }
            if (count != v->dimensions) {
                char msg[560]; snprintf(msg, sizeof(msg),
                    "Array '%s' requires %d index expressions, found %d.",
                    v->name, v->dimensions, count);
                pas_diag(d, n, msg);
            }
        }
    }
    if (n->kind == P_BINARY) {
        PascalTypeKind a = pas_expr_type(s, n->a);
        PascalTypeKind b = pas_expr_type(s, n->b);
        if ((a == PT_SET || b == PT_SET) &&
            _stricmp(n->op, "in") != 0) {
            if (a != b || (strcmp(n->op, "+") && strcmp(n->op, "-") &&
                           strcmp(n->op, "*") && strcmp(n->op, "=") &&
                           strcmp(n->op, "<>")) ||
                n->a->kind != P_NAME || n->b->kind != P_NAME)
                pas_diag(d, n,
                         "Binary set algebra supports only named sets and union (+), difference (-), intersection (*), or equality in this portable profile");
        }
        if ((_stricmp(n->op, "and") == 0 || _stricmp(n->op, "or") == 0 ||
             _stricmp(n->op, "xor") == 0) &&
            (a != PT_BOOLEAN || b != PT_BOOLEAN))
            pas_diag(d, n, "Logical operators require boolean operands.");
        if ((_stricmp(n->op, "div") == 0 ||
             _stricmp(n->op, "mod") == 0 || _stricmp(n->op, "shl") == 0 ||
             _stricmp(n->op, "shr") == 0) &&
            (a != PT_INTEGER || b != PT_INTEGER))
            pas_diag(d, n, "DIV, MOD, SHL and SHR require integer operands.");
        if (!_stricmp(n->op, "in") && b != PT_SET) {
            pas_diag(d, n, "The right operand of IN must be a set or ordinal range set.");
        }
    }
    if (n->kind == P_SET) {
        for (const PascalAst *item = n->a; item; item = item->next) {
            const PascalAst *lo = item->kind == P_BINARY &&
                !_stricmp(item->op, "..") ? item->a : item;
            const PascalAst *hi = item->kind == P_BINARY &&
                !_stricmp(item->op, "..") ? item->b : item;
            if ((lo && lo->kind == P_LITERAL && lo->token.kind == TK_NUMBER &&
                 (strtol(lo->value, NULL, 10) < INT_MIN ||
                  strtol(lo->value, NULL, 10) > INT_MAX)) ||
                (hi && hi->kind == P_LITERAL && hi->token.kind == TK_NUMBER &&
                 (strtol(hi->value, NULL, 10) < INT_MIN ||
                  strtol(hi->value, NULL, 10) > INT_MAX)))
                pas_diag(d, item,
                         "Set ordinal exceeds the target integer representation.");
        }
    }
    pas_check_expr(n->a, s, d); pas_check_expr(n->b, s, d);
    pas_check_expr(n->c, s, d); pas_check_expr(n->d, s, d);
}

static bool pas_string_type(PascalTypeKind k) {
    return k == PT_STRING || k == PT_CHAR;
}

const PascalAst *pas_lvalue_type(const PascalSymbols *s,
                                        const PascalAst *n);

static void pas_check_stmt(const PascalAst *n, PascalSymbols *s,
                           AftDiagnostics *d) {
    if (!n) return;
    if (n->kind == P_WITH) {
        const PascalAst *outer = s->with_base;
        pas_check_expr(n->a, s, d);
        if (n->a && n->a->kind != P_NAME && n->a->kind != P_INDEX &&
            n->a->kind != P_FIELD && n->a->kind != P_DEREF)
            pas_diag(d, n->a,
                     "WITH requires a stable record lvalue; temporary or side-effecting bases are unsupported-by-design.");
        s->with_base = n->a;
        pas_check_stmt(n->b, s, d);
        s->with_base = outer;
        pas_check_stmt(n->next, s, d);
        return;
    }
    if (n->kind == P_ASSIGN) {
        PascalTypeKind left = pas_expr_type(s, n->a);
        PascalTypeKind right = pas_expr_type(s, n->b);
        if (n->a && n->a->kind == P_NAME &&
            pas_string_type(left) && !pas_string_type(right) &&
            right != PT_INVALID)
            pas_diag(d, n, "Character/string assignment has incompatible type.");
        if ((left == PT_BOOLEAN) != (right == PT_BOOLEAN) &&
            right != PT_INVALID && left != PT_INVALID)
            pas_diag(d, n, "Assignment expression is incompatible with target type.");
        if (left == PT_INTEGER && right == PT_REAL)
            pas_diag(d, n, "A real expression cannot be assigned to integer.");
        if ((left == PT_SET && right != PT_SET) ||
            (right == PT_SET && left != PT_SET))
            pas_diag(d, n, "Set assignment requires compatible set values.");
        if (left == PT_SET && n->b && n->b->kind == P_SET) {
            int low = 0, high = 0;
            if (pas_set_limits(s, pas_lvalue_type(s, n->a), &low, &high)) {
                for (const PascalAst *item = n->b->a; item; item = item->next) {
                    const PascalAst *first = item->kind == P_BINARY ? item->a :
                                             item;
                    const PascalAst *last = item->kind == P_BINARY ? item->b :
                                            item;
                    if (!first || !last ||
                        first->token.kind != TK_NUMBER ||
                        last->token.kind != TK_NUMBER)
                        continue;
                    long from = strtol(first->value, NULL, 10);
                    long to = strtol(last->value, NULL, 10);
                    if (from < low || to > high || from > to)
                        pas_diag(d, item,
                                 "Set literal is outside the declared bounded ordinal domain.");
                }
            }
        }
        pas_check_expr(n->a, s, d); pas_check_expr(n->b, s, d);
    } else if (n->kind == P_IF || n->kind == P_WHILE ||
               n->kind == P_REPEAT) {
        const PascalAst *cond = n->kind == P_REPEAT ? n->b : n->a;
        if (pas_expr_type(s, cond) != PT_BOOLEAN &&
            pas_expr_type(s, cond) != PT_INVALID)
            pas_diag(d, cond, "Control-flow condition must be boolean.");
        pas_check_expr(cond, s, d);
    } else if (n->kind == P_FOR) {
        const PascalSymbol *v = pas_find(s, n->name);
        if (!v || (v->kind != PT_INTEGER && v->kind != PT_ENUM &&
                   v->kind != PT_SUBRANGE))
            pas_diag(d, n, "FOR control variable must be ordinal.");
        pas_check_expr(n->a, s, d); pas_check_expr(n->b, s, d);
    } else if (n->kind == P_CASE) {
        PascalTypeKind k = pas_expr_type(s, n->a);
        if (k != PT_INTEGER && k != PT_ENUM && k != PT_SUBRANGE &&
            k != PT_CHAR && k != PT_BOOLEAN && k != PT_INVALID)
            pas_diag(d, n->a, "CASE selector must have an ordinal type.");
        pas_check_expr(n->a, s, d);
    } else if (n->kind == P_IO) {
        int count = 0;
        for (const PascalAst *x = n->a; x; x = x->next) {
            pas_check_expr(x, s, d);
            count++;
        }
        if (!_stricmp(n->name, "truncate") && count != 1)
            pas_diag(d, n, "TRUNCATE requires exactly one file argument.");
        else if ((!_stricmp(n->name, "assign") && count != 2) ||
                 ((!_stricmp(n->name, "reset") ||
                   !_stricmp(n->name, "rewrite") ||
                   !_stricmp(n->name, "append") ||
                   !_stricmp(n->name, "close")) && count != 1) ||
                 (!_stricmp(n->name, "seek") && count != 2))
            pas_diag(d, n, "File operation has the wrong number of arguments.");
        else if ((!_stricmp(n->name, "read") ||
                  !_stricmp(n->name, "write")) && !count)
            pas_diag(d, n, "I/O operation requires at least one argument.");
    } else if (n->kind == P_NEW || n->kind == P_DISPOSE) {
        if (pas_expr_type(s, n->a) != PT_POINTER &&
            !(n->a && n->a->kind == P_NAME &&
              pas_find(s, n->a->name) &&
              pas_find(s, n->a->name)->kind == PT_POINTER))
            pas_diag(d, n, "NEW and DISPOSE require a pointer variable.");
    } else if (n->kind == P_CALL) {
        pas_check_expr(n, s, d);
    }
    pas_check_stmt(n->a, s, d); pas_check_stmt(n->b, s, d);
    pas_check_stmt(n->c, s, d); pas_check_stmt(n->d, s, d);
    pas_check_stmt(n->next, s, d);
}

static bool pas_find_local_label(const PascalAst *n, const char *name) {
    if (!n) return false;
    if (n->kind == P_LABEL && _stricmp(n->name, name) == 0) return true;
    return pas_find_local_label(n->a, name) ||
           pas_find_local_label(n->b, name) ||
           pas_find_local_label(n->c, name) ||
           pas_find_local_label(n->d, name) ||
           pas_find_local_label(n->next, name);
}

static void pas_check_gotos(const PascalAst *block, const PascalAst *root,
                            AftDiagnostics *d) {
    for (const PascalAst *n = block; n; n = n->next) {
        if (n->kind == P_GOTO && !pas_find_local_label(root, n->name))
            pas_diag(d, n,
                     "GOTO target is outside the current routine; non-local jumps are unsupported-by-design.");
        pas_check_gotos(n->a, root, d);
        pas_check_gotos(n->b, root, d);
        pas_check_gotos(n->c, root, d);
        pas_check_gotos(n->d, root, d);
    }
}

static void pas_check_set_type(const PascalAst *type, const PascalSymbols *s,
                               AftDiagnostics *d) {
    if (!type) return;
    const PascalAst *resolved = pas_resolve_type(s, type);
    if (resolved && resolved->type_kind == PT_SET) {
        const PascalAst *base = pas_resolve_type(s, resolved->a);
        bool valid = base && (base->type_kind == PT_BOOLEAN ||
                              base->type_kind == PT_SUBRANGE ||
                              base->type_kind == PT_ENUM);
        if (base && base->type_kind == PT_SUBRANGE &&
            ((long long)base->high[0] < (long long)base->low[0] ||
             (long long)base->high[0] - (long long)base->low[0] > 4095))
            valid = false;
        if (base && base->type_kind == PT_ENUM) {
            int count = 0;
            for (const PascalAst *x = base->a; x; x = x->next) count++;
            valid = count <= 4096;
        }
        if (!valid)
            pas_diag(d, type,
                     "Set base must resolve to an explicit ordinal domain of at most 4096 members.");
    }
    pas_check_set_type(type->a, s, d);
    pas_check_set_type(type->b, s, d);
}

static void pas_check_file_type(const PascalAst *type, const PascalSymbols *s,
                                AftDiagnostics *d) {
    if (!type) return;
    const PascalAst *file = pas_resolve_type(s, type);
    if (file && file->type_kind == PT_FILE && file->a) {
        const PascalAst *record = pas_resolve_type(s, file->a);
        PascalTypeKind kind = record ? record->type_kind : PT_INVALID;
        if (kind != PT_INTEGER && kind != PT_REAL && kind != PT_BOOLEAN &&
            kind != PT_CHAR && kind != PT_SUBRANGE && kind != PT_ENUM &&
            kind != PT_STRING && kind != PT_RECORD)
            pas_diag(d, file,
                     "Typed file records are limited to documented AFT host representations; pointer and vendor ABI codecs require an explicit format description");
    }
    pas_check_file_type(type->a, s, d);
    pas_check_file_type(type->b, s, d);
}

static bool pas_same_routine_signature(const PascalAst *left,
                                       const PascalAst *right) {
    if (!left || !right || left->is_function != right->is_function)
        return false;
    const char *left_return = left->is_function ? left->b->name : "";
    const char *right_return = right->is_function ? right->b->name : "";
    if (left->is_function &&
        (left->b->type_kind != right->b->type_kind ||
         (left->b->type_kind == PT_NAMED &&
          _stricmp(left_return, right_return) != 0)))
        return false;
    const PascalAst *a = left->a, *b = right->a;
    while (a || b) {
        if (!a || !b || a->by_ref != b->by_ref)
            return false;
        const PascalAst *an = a->a, *bn = b->a;
        while (an || bn) {
            if (!an || !bn) return false;
            an = an->next; bn = bn->next;
        }
        if (a->b->type_kind != b->b->type_kind ||
            (a->b->type_kind == PT_NAMED &&
             _stricmp(a->b->name, b->b->name) != 0))
            return false;
        a = a->next; b = b->next;
    }
    return true;
}

void pas_build_semantics(PascalAst *root, AftDiagnostics *d) {
    PascalSymbols all = {0};
    pas_collect_scope(&all, root->a, 0);
    for (int i = 0; i < all.count; i++) {
        for (int j = 0; j < i; j++) {
            if (_stricmp(all.items[i].name, all.items[j].name) != 0)
                continue;
            const PascalAst *previous = all.items[j].node;
            const PascalAst *current = all.items[i].node;
            bool forward_pair =
                previous && current &&
                previous->kind == P_ROUTINE && current->kind == P_ROUTINE &&
                ((previous->forward && !current->forward) ||
                 (current->forward && !previous->forward)) &&
                pas_same_routine_signature(previous, current);
            if (previous && current &&
                previous->kind == P_ROUTINE && current->kind == P_ROUTINE &&
                ((previous->forward && !current->forward) ||
                 (current->forward && !previous->forward)) &&
                !forward_pair)
                pas_diag(d, current,
                         "Forward declaration and implementation have different parameter or result signatures.");
            if (!forward_pair) {
                char message[560];
                snprintf(message, sizeof(message),
                         "Duplicate declaration '%s'; Pascal overloading requires an explicit supported C++ API and is disabled.",
                         all.items[i].name);
                pas_diag(d, current, message);
            }
        }
    }
    for (const PascalAst *routine = root->a; routine; routine = routine->next) {
        if (routine->kind != P_ROUTINE || !routine->forward)
            continue;
        bool implemented = false;
        for (const PascalAst *candidate = root->a; candidate;
             candidate = candidate->next) {
            if (candidate->kind == P_ROUTINE && candidate != routine &&
                !candidate->forward &&
                _stricmp(candidate->name, routine->name) == 0 &&
                pas_same_routine_signature(routine, candidate)) {
                implemented = true;
                break;
            }
        }
        if (!implemented)
            pas_diag(d, routine,
                     "Forward declaration has no matching implementation in this translation unit.");
    }
    for (const PascalAst *n = root->a; n; n = n->next)
        pas_check_set_type(n->kind == P_TYPEDECL ? n->a :
                           n->kind == P_DECL || n->kind == P_CONST ? n->b :
                           n->kind == P_ROUTINE ? n->b : NULL, &all, d);
    for (const PascalAst *n = root->a; n; n = n->next)
        pas_check_file_type(n->kind == P_TYPEDECL ? n->a :
                            n->kind == P_DECL || n->kind == P_CONST ? n->b :
                            n->kind == P_ROUTINE ? n->b : NULL, &all, d);
    pas_check_stmt(root->c, &all, d);
    pas_check_gotos(root->c, root->c, d);
    for (PascalAst *r = root->a; r; r = r->next) {
        if (r->kind != P_ROUTINE) continue;
        for (PascalAst *nested = r->c; nested; nested = nested->next)
            if (nested->kind == P_ROUTINE)
                pas_diag(d, nested,
                         "Nested routines with lexical closures are unsupported-by-design; emit an explicit module-level context parameter");
        if (r->external) {
            for (PascalAst *g = r->a; g; g = g->next)
                if (g->by_ref &&
                    pas_type_kind(&all, g->b) == PT_STRING)
                    pas_diag(d, g,
                             "VAR fixed-string external parameters need an explicit byte-array ABI, not a generated string pointer");
            continue;
        }
        if (r->forward) continue;
        pas_check_gotos(r->d, r->d, d);
        PascalSymbols local = all;
        local.depth = 1;
        pas_collect_scope(&local, r->c, 1);
        for (PascalAst *group = r->a; group; group = group->next)
            for (PascalAst *name = group->a; name; name = name->next)
                pas_add_symbol(&local, name->name, group, group->b, 1);
        if (r->is_function)
            pas_add_symbol(&local, r->name, r, r->b, 1);
        if (r->is_function)
            pas_add_symbol(&local, "Result", r, r->b, 1);
        for (const PascalAst *n = r->c; n; n = n->next)
            pas_check_set_type(n->kind == P_TYPEDECL ? n->a :
                               n->kind == P_DECL || n->kind == P_CONST ? n->b :
                               NULL, &local, d);
        for (const PascalAst *n = r->c; n; n = n->next)
            pas_check_file_type(n->kind == P_TYPEDECL ? n->a :
                                n->kind == P_DECL || n->kind == P_CONST ?
                                n->b : NULL, &local, d);
        for (const PascalAst *g = r->a; g; g = g->next)
            pas_check_set_type(g->b, &local, d);
        for (const PascalAst *g = r->a; g; g = g->next)
            if (g->by_ref && pas_type_kind(&local, g->b) == PT_STRING)
                pas_diag(d, g,
                         "VAR fixed-string parameters are unsupported-by-design; use an explicit byte-array ABI");
        if (r->is_function && pas_type_kind(&local, r->b) == PT_STRING)
            pas_diag(d, r,
                     "Fixed-string function results are unsupported-by-design because portable C cannot return Pascal string storage by value");
        pas_check_stmt(r->d, &local, d);
    }
}

