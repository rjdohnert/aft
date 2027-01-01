#define _CRT_SECURE_NO_WARNINGS
#include "fortran_internal.h"

typedef struct {
    const char *p;
    const FortranSymTable *syms;
    const FortranUnit *units;
    int line;
    const char *array_loop_var;
} ExprParser;

bool fortran_is_int_lit(const char *s, int *out_val) {
    if (!s || !*s) return false;
    const char *p = s;
    if (*p == '-' || *p == '+') p++;
    if (!isdigit((unsigned char)*p)) return false;
    while (isdigit((unsigned char)*p)) p++;
    if (*p != '\0') return false;
    if (out_val) *out_val = atoi(s);
    return true;
}

bool fortran_resolve_bound(const char *s, const FortranSymTable *syms,
                                int *out_val) {
    if (fortran_is_int_lit(s, out_val)) return true;
    const FortranSymbol *sym = fortran_sym_find(syms, s);
    if (sym && sym->is_const && sym->has_const_val) {
        if (out_val) *out_val = sym->const_val;
        return true;
    }
    return false;
}

static void expr_skip_ws(ExprParser *ep) {
    while (*ep->p && isspace((unsigned char)*ep->p)) ep->p++;
}

static bool expr_match_dot_op(ExprParser *ep, const char *name) {
    expr_skip_ws(ep);
    if (*ep->p != '.') return false;
    size_t len = strlen(name);
    if (_strnicmp(ep->p + 1, name, len) == 0 && ep->p[1 + len] == '.') {
        ep->p += len + 2;
        return true;
    }
    return false;
}

bool expr_is_string_term(const char *s, const FortranSymTable *syms) {
    while (*s && isspace((unsigned char)*s)) s++;
    if (*s == '\'' || *s == '"') return true;
    if (isalpha((unsigned char)*s) || *s == '_') {
        char ident[128];
        size_t len = 0;
        const char *p = s;
        while ((isalnum((unsigned char)*p) || *p == '_') &&
               len + 1 < sizeof(ident)) {
            ident[len++] = *p++;
        }
        ident[len] = '\0';
        const FortranSymbol *sym = fortran_sym_find(syms, ident);
        if (sym && sym->type == FT_TYPE_CHAR) return true;
        if (_stricmp(ident, "TRIM") == 0 || _stricmp(ident, "CHAR") == 0 ||
            _stricmp(ident, "ADJUSTL") == 0 ||
            _stricmp(ident, "ADJUSTR") == 0)
            return true;
    }
    return false;
}

static void expr_emit_or(ExprParser *ep, Emitter *emitter);

int expr_split_args(const char *start, char args[8][512],
                           const char **after_close) {
    int count = 0;
    int depth = 0;
    bool quoted = false;
    char q = 0;
    const char *arg_start = start;
    for (const char *p = start; *p; p++) {
        if ((*p == '\'' || *p == '"') && (!quoted || *p == q)) {
            if (!quoted) {
                quoted = true;
                q = *p;
            } else {
                quoted = false;
            }
        } else if (!quoted) {
            if (*p == '(') depth++;
            else if (*p == ')') {
                if (depth == 0) {
                    size_t len = (size_t)(p - arg_start);
                    if (len > 0 && count < 8) {
                        if (len >= sizeof(args[0])) len = sizeof(args[0]) - 1;
                        memcpy(args[count], arg_start, len);
                        args[count][len] = '\0';
                        count++;
                    }
                    *after_close = p + 1;
                    return count;
                }
                depth--;
            } else if (*p == ',' && depth == 0) {
                if (count < 8) {
                    size_t len = (size_t)(p - arg_start);
                    if (len >= sizeof(args[0])) len = sizeof(args[0]) - 1;
                    memcpy(args[count], arg_start, len);
                    args[count][len] = '\0';
                    count++;
                }
                arg_start = p + 1;
            }
        }
    }
    *after_close = start + strlen(start);
    return count;
}

void fortran_emit_expr(Emitter *emitter, const char *text,
                              const FortranSymTable *syms,
                              const FortranUnit *units);

static bool expr_emit_intrinsic(ExprParser *ep, Emitter *emitter,
                                const char *ident) {
    char args[8][512];
    const char *after = NULL;
    int nargs = expr_split_args(ep->p, args, &after);
    if (nargs < 1) return false;

    if (_stricmp(ident, "ABS") == 0 && nargs == 1) {
        const FortranSymbol *asym =
            fortran_sym_find(ep->syms, aft_trim(args[0]));
        if (asym && asym->type == FT_TYPE_COMPLEX) {
            aft_emit_text(emitter, "aft_fortran_cabs(");
            fortran_emit_expr(emitter, aft_trim(args[0]), ep->syms, ep->units);
            aft_emit_text(emitter, ")");
        } else {
            aft_emit_text(emitter, "fabs((double)(");
            fortran_emit_expr(emitter, aft_trim(args[0]), ep->syms, ep->units);
            aft_emit_text(emitter, "))");
        }
    } else if (_stricmp(ident, "CABS") == 0 && nargs == 1) {
        aft_emit_text(emitter, "aft_fortran_cabs(");
        fortran_emit_expr(emitter, aft_trim(args[0]), ep->syms, ep->units);
        aft_emit_text(emitter, ")");
    } else if (_stricmp(ident, "CMPLX") == 0 && nargs == 2) {
        aft_emit_text(emitter, "aft_fortran_cmplx((double)(");
        fortran_emit_expr(emitter, aft_trim(args[0]), ep->syms, ep->units);
        aft_emit_text(emitter, "), (double)(");
        fortran_emit_expr(emitter, aft_trim(args[1]), ep->syms, ep->units);
        aft_emit_text(emitter, "))");
    } else if (_stricmp(ident, "AIMAG") == 0 && nargs == 1) {
        aft_emit_text(emitter, "aft_fortran_aimag(");
        fortran_emit_expr(emitter, aft_trim(args[0]), ep->syms, ep->units);
        aft_emit_text(emitter, ")");
    } else if (_stricmp(ident, "CONJG") == 0 && nargs == 1) {
        aft_emit_text(emitter, "aft_fortran_conjg(");
        fortran_emit_expr(emitter, aft_trim(args[0]), ep->syms, ep->units);
        aft_emit_text(emitter, ")");
    } else if ((_stricmp(ident, "SQRT") == 0 || _stricmp(ident, "SIN") == 0 ||
                _stricmp(ident, "COS") == 0 || _stricmp(ident, "TAN") == 0 ||
                _stricmp(ident, "ASIN") == 0 || _stricmp(ident, "ACOS") == 0 ||
                _stricmp(ident, "ATAN") == 0 || _stricmp(ident, "EXP") == 0 ||
                _stricmp(ident, "LOG") == 0 || _stricmp(ident, "LOG10") == 0 ||
                _stricmp(ident, "FLOOR") == 0) &&
               nargs == 1) {
        char lower[16];
        size_t i = 0;
        for (; ident[i] && i + 1 < sizeof(lower); i++)
            lower[i] = (char)tolower((unsigned char)ident[i]);
        lower[i] = '\0';
        aft_emit_text(emitter, "%s((double)(", lower);
        fortran_emit_expr(emitter, aft_trim(args[0]), ep->syms, ep->units);
        aft_emit_text(emitter, "))");
    } else if (_stricmp(ident, "ATAN2") == 0 && nargs == 2) {
        aft_emit_text(emitter, "atan2((double)(");
        fortran_emit_expr(emitter, aft_trim(args[0]), ep->syms, ep->units);
        aft_emit_text(emitter, "), (double)(");
        fortran_emit_expr(emitter, aft_trim(args[1]), ep->syms, ep->units);
        aft_emit_text(emitter, "))");
    } else if (_stricmp(ident, "CEILING") == 0 && nargs == 1) {
        aft_emit_text(emitter, "((int)ceil((double)(");
        fortran_emit_expr(emitter, aft_trim(args[0]), ep->syms, ep->units);
        aft_emit_text(emitter, ")))");
    } else if (_stricmp(ident, "ICHAR") == 0 && nargs == 1) {
        aft_emit_text(emitter, "((int)(unsigned char)(");
        fortran_emit_expr(emitter, aft_trim(args[0]), ep->syms, ep->units);
        aft_emit_text(emitter, ")[0])");
    } else if (_stricmp(ident, "CHAR") == 0 && nargs == 1) {
        aft_emit_text(emitter, "aft_fortran_chr((int)(");
        fortran_emit_expr(emitter, aft_trim(args[0]), ep->syms, ep->units);
        aft_emit_text(emitter, "))");
    } else if (_stricmp(ident, "INDEX") == 0 && nargs == 2) {
        aft_emit_text(emitter, "aft_fortran_index(");
        fortran_emit_expr(emitter, aft_trim(args[0]), ep->syms, ep->units);
        aft_emit_text(emitter, ", ");
        fortran_emit_expr(emitter, aft_trim(args[1]), ep->syms, ep->units);
        aft_emit_text(emitter, ")");
    } else if (_stricmp(ident, "ADJUSTL") == 0 && nargs == 1) {
        aft_emit_text(emitter, "aft_fortran_adjustl(");
        fortran_emit_expr(emitter, aft_trim(args[0]), ep->syms, ep->units);
        aft_emit_text(emitter, ")");
    } else if (_stricmp(ident, "ADJUSTR") == 0 && nargs == 1) {
        aft_emit_text(emitter, "aft_fortran_adjustr(");
        fortran_emit_expr(emitter, aft_trim(args[0]), ep->syms, ep->units);
        aft_emit_text(emitter, ")");
    } else if (_stricmp(ident, "INT") == 0 && nargs == 1) {
        aft_emit_text(emitter, "((int)(");
        fortran_emit_expr(emitter, aft_trim(args[0]), ep->syms, ep->units);
        aft_emit_text(emitter, "))");
    } else if ((_stricmp(ident, "REAL") == 0 || _stricmp(ident, "DBLE") == 0) &&
               nargs == 1) {
        const FortranSymbol *asym =
            fortran_sym_find(ep->syms, aft_trim(args[0]));
        if (asym && asym->type == FT_TYPE_COMPLEX) {
            aft_emit_text(emitter, "aft_fortran_creal(");
            fortran_emit_expr(emitter, aft_trim(args[0]), ep->syms, ep->units);
            aft_emit_text(emitter, ")");
        } else {
            aft_emit_text(emitter, "((double)(");
            fortran_emit_expr(emitter, aft_trim(args[0]), ep->syms, ep->units);
            aft_emit_text(emitter, "))");
        }
    } else if (_stricmp(ident, "NINT") == 0 && nargs == 1) {
        aft_emit_text(emitter, "((int)llround((double)(");
        fortran_emit_expr(emitter, aft_trim(args[0]), ep->syms, ep->units);
        aft_emit_text(emitter, ")))");
    } else if (_stricmp(ident, "MOD") == 0 && nargs == 2) {
        aft_emit_text(emitter, "aft_fortran_mod((double)(");
        fortran_emit_expr(emitter, aft_trim(args[0]), ep->syms, ep->units);
        aft_emit_text(emitter, "), (double)(");
        fortran_emit_expr(emitter, aft_trim(args[1]), ep->syms, ep->units);
        aft_emit_text(emitter, "))");
    } else if ((_stricmp(ident, "MIN") == 0 || _stricmp(ident, "MAX") == 0) &&
               nargs >= 2) {
        const char *fn = _stricmp(ident, "MIN") == 0 ? "fmin" : "fmax";
        for (int i = 0; i < nargs - 1; i++)
            aft_emit_text(emitter, "%s((double)(", fn);
        fortran_emit_expr(emitter, aft_trim(args[0]), ep->syms, ep->units);
        for (int i = 1; i < nargs; i++) {
            aft_emit_text(emitter, "), (double)(");
            fortran_emit_expr(emitter, aft_trim(args[i]), ep->syms, ep->units);
            aft_emit_text(emitter, "))");
        }
    } else if (_stricmp(ident, "LEN") == 0 && nargs == 1) {
        aft_emit_text(emitter, "((int)strlen(");
        fortran_emit_expr(emitter, aft_trim(args[0]), ep->syms, ep->units);
        aft_emit_text(emitter, "))");
    } else if (_stricmp(ident, "LEN_TRIM") == 0 && nargs == 1) {
        aft_emit_text(emitter, "aft_fortran_len_trim(");
        fortran_emit_expr(emitter, aft_trim(args[0]), ep->syms, ep->units);
        aft_emit_text(emitter, ")");
    } else if (_stricmp(ident, "TRIM") == 0 && nargs == 1) {
        aft_emit_text(emitter, "aft_fortran_trim(");
        fortran_emit_expr(emitter, aft_trim(args[0]), ep->syms, ep->units);
        aft_emit_text(emitter, ")");
    } else if ((_stricmp(ident, "SUM") == 0 || _stricmp(ident, "PRODUCT") == 0 ||
                _stricmp(ident, "MINVAL") == 0 || _stricmp(ident, "MAXVAL") == 0) &&
               nargs == 1) {
        const FortranSymbol *asym =
            fortran_sym_find(ep->syms, aft_trim(args[0]));
        if (!asym || asym->dims != 1) return false;
        const char *op = _stricmp(ident, "SUM") == 0 ? "sum"
                       : _stricmp(ident, "PRODUCT") == 0 ? "prod"
                       : _stricmp(ident, "MINVAL") == 0 ? "minval" : "maxval";
        char tsuf = asym->type == FT_TYPE_REAL ? 'f'
                  : asym->type == FT_TYPE_DOUBLE ? 'd' : 'i';
        const char *lb = asym->lower[0][0] ? asym->lower[0] : "1";
        aft_emit_text(emitter, "aft_fortran_%s_%c(%s%s, (", op, tsuf,
                      asym->name, strcmp(lb, "1") == 0 ? " + 1" : "");
        fortran_emit_expr(emitter, asym->upper[0], ep->syms, ep->units);
        aft_emit_text(emitter, ") - (");
        fortran_emit_expr(emitter, lb, ep->syms, ep->units);
        aft_emit_text(emitter, ") + 1)");
    } else if (_stricmp(ident, "DOT_PRODUCT") == 0 && nargs == 2) {
        const FortranSymbol *a1 =
            fortran_sym_find(ep->syms, aft_trim(args[0]));
        const FortranSymbol *a2 =
            fortran_sym_find(ep->syms, aft_trim(args[1]));
        if (!a1 || !a2 || a1->dims != 1 || a2->dims != 1) return false;
        char tsuf = (a1->type == FT_TYPE_DOUBLE || a2->type == FT_TYPE_DOUBLE)
                        ? 'd'
                    : (a1->type == FT_TYPE_REAL || a2->type == FT_TYPE_REAL)
                        ? 'f'
                        : 'i';
        const char *lb1 = a1->lower[0][0] ? a1->lower[0] : "1";
        const char *lb2 = a2->lower[0][0] ? a2->lower[0] : "1";
        aft_emit_text(emitter, "aft_fortran_dot_%c(%s%s, %s%s, (", tsuf,
                      a1->name, strcmp(lb1, "1") == 0 ? " + 1" : "",
                      a2->name, strcmp(lb2, "1") == 0 ? " + 1" : "");
        fortran_emit_expr(emitter, a1->upper[0], ep->syms, ep->units);
        aft_emit_text(emitter, ") - (");
        fortran_emit_expr(emitter, lb1, ep->syms, ep->units);
        aft_emit_text(emitter, ") + 1)");
    } else if ((_stricmp(ident, "COUNT") == 0 || _stricmp(ident, "ANY") == 0 ||
                _stricmp(ident, "ALL") == 0) && nargs == 1) {
        const FortranSymbol *arr =
            fortran_sym_find(ep->syms, aft_trim(args[0]));
        if (!arr || arr->dims != 1) return false;
        const char *fn = _stricmp(ident, "COUNT") == 0 ? "count"
                         : _stricmp(ident, "ANY") == 0 ? "any" : "all";
        const char *lb = arr->lower[0][0] ? arr->lower[0] : "1";
        aft_emit_text(emitter, "aft_fortran_%s_i(%s%s, (", fn, arr->name,
                      strcmp(lb, "1") == 0 ? " + 1" : "");
        fortran_emit_expr(emitter, arr->upper[0], ep->syms, ep->units);
        aft_emit_text(emitter, ") - (");
        fortran_emit_expr(emitter, lb, ep->syms, ep->units);
        aft_emit_text(emitter, ") + 1)");
    } else {
        return false;
    }

    ep->p = after;
    return true;
}

static void expr_emit_primary(ExprParser *ep, Emitter *emitter) {
    expr_skip_ws(ep);
    if (*ep->p == '(') {
        ep->p++;
        aft_emit_text(emitter, "(");
        expr_emit_or(ep, emitter);
        expr_skip_ws(ep);
        if (*ep->p == ')') ep->p++;
        aft_emit_text(emitter, ")");
        return;
    }

    if (*ep->p == '\'' || *ep->p == '"') {
        char q = *ep->p++;
        aft_emit_text(emitter, "\"");
        while (*ep->p && *ep->p != q) {
            if (*ep->p == '"' || *ep->p == '\\') aft_emit_text(emitter, "\\");
            aft_emit_text(emitter, "%c", *ep->p);
            ep->p++;
        }
        if (*ep->p == q) ep->p++;
        aft_emit_text(emitter, "\"");
        return;
    }

    if (expr_match_dot_op(ep, "true")) {
        aft_emit_text(emitter, "1");
        return;
    }
    if (expr_match_dot_op(ep, "false")) {
        aft_emit_text(emitter, "0");
        return;
    }

    if (isdigit((unsigned char)*ep->p) ||
        (*ep->p == '.' && isdigit((unsigned char)ep->p[1]))) {
        while (isdigit((unsigned char)*ep->p) || *ep->p == '.') {
            aft_emit_text(emitter, "%c", *ep->p);
            ep->p++;
        }
        if (*ep->p == 'e' || *ep->p == 'E' || *ep->p == 'd' ||
            *ep->p == 'D') {
            aft_emit_text(emitter, "e");
            ep->p++;
            if (*ep->p == '+' || *ep->p == '-') {
                aft_emit_text(emitter, "%c", *ep->p);
                ep->p++;
            }
            while (isdigit((unsigned char)*ep->p)) {
                aft_emit_text(emitter, "%c", *ep->p);
                ep->p++;
            }
        }
        return;
    }

    if (isalpha((unsigned char)*ep->p) || *ep->p == '_') {
        char ident[128];
        size_t len = 0;
        while ((isalnum((unsigned char)*ep->p) || *ep->p == '_') &&
               len + 1 < sizeof(ident)) {
            ident[len++] = *ep->p++;
        }
        ident[len] = '\0';
        expr_skip_ws(ep);
        const FortranSymbol *sym = fortran_sym_find(ep->syms, ident);
        const char *emit_name = sym ? sym->name : ident;
        if (*ep->p == '(') {
            ep->p++;
            if (sym && sym->dims > 0) {
                char args[8][512];
                const char *after = NULL;
                int nargs = expr_split_args(ep->p, args, &after);
                aft_emit_text(emitter, "%s", emit_name);
                for (int i = 0; i < nargs; i++) {
                    aft_emit_text(emitter, "[");
                    char *colon = strchr(args[i], ':');
                    if (colon && ep->array_loop_var && nargs == 1 &&
                        sym->dims == 1) {
                        *colon = '\0';
                        char *slb = aft_trim(args[i]);
                        aft_emit_text(emitter, "(");
                        fortran_emit_expr(emitter, slb[0] ? slb : sym->lower[0],
                                          ep->syms, ep->units);
                        aft_emit_text(emitter, ") + %s_0", ep->array_loop_var);
                        if (strcmp(sym->lower[0], "1") != 0 &&
                            sym->lower[0][0]) {
                            aft_emit_text(emitter, " - (%s)", sym->lower[0]);
                        }
                    } else {
                        int lb = 0, ub = 0;
                        bool has_const_bounds =
                            i < sym->dims &&
                            fortran_resolve_bound(sym->lower[i], ep->syms, &lb) &&
                            fortran_resolve_bound(sym->upper[i], ep->syms, &ub);
                        if (sym->is_allocatable && i == 0) {
                            if (ep->line > 0) {
                                aft_emit_text(
                                    emitter, "aft_fortran_bounds((int)(");
                                fortran_emit_expr(emitter, aft_trim(args[i]),
                                                  ep->syms, ep->units);
                                aft_emit_text(
                                    emitter, "), %s_lb_0, %s_ub_0, %d)",
                                    emit_name, emit_name, ep->line);
                            } else {
                                fortran_emit_expr(emitter, aft_trim(args[i]),
                                                  ep->syms, ep->units);
                            }
                            aft_emit_text(
                                emitter,
                                " - (%s_lb_0 == 1 ? 0 : %s_lb_0)",
                                emit_name, emit_name);
                        } else if (has_const_bounds && ep->line > 0) {
                            aft_emit_text(emitter, "aft_fortran_bounds((int)(");
                            fortran_emit_expr(emitter, aft_trim(args[i]),
                                              ep->syms, ep->units);
                            aft_emit_text(emitter, "), %d, %d, %d)", lb, ub,
                                          ep->line);
                            if (lb != 1)
                                aft_emit_text(emitter, " - (%d)", lb);
                        } else if (i < sym->dims &&
                                   strcmp(sym->lower[i], "1") != 0 &&
                                   sym->lower[i][0]) {
                            aft_emit_text(emitter, "(");
                            fortran_emit_expr(emitter, aft_trim(args[i]),
                                              ep->syms, ep->units);
                            aft_emit_text(emitter, ") - (%s)", sym->lower[i]);
                        } else {
                            fortran_emit_expr(emitter, aft_trim(args[i]),
                                              ep->syms, ep->units);
                        }
                    }
                    aft_emit_text(emitter, "]");
                }
                ep->p = after;
                return;
            }
            const FortranUnit *callee = fortran_unit_find(ep->units, ident);
            if (!callee && expr_emit_intrinsic(ep, emitter, ident)) {
                return;
            }
            const char *fn_name = callee ? callee->name : emit_name;
            char fargs[8][512];
            const char *fafter = NULL;
            int fnargs = expr_split_args(ep->p, fargs, &fafter);
            aft_emit_text(emitter, "%s(", fn_name);
            for (int i = 0; i < fnargs; i++) {
                if (i > 0) aft_emit_text(emitter, ", ");
                char *farg = aft_trim(fargs[i]);
                bool pass_ptr = false;
                if (callee && i < callee->param_count) {
                    const FortranSymbol *psym = fortran_sym_find(
                        &callee->syms, callee->params[i]);
                    if (psym && psym->is_ptr) pass_ptr = true;
                }
                if (pass_ptr) {
                    const FortranSymbol *asym =
                        fortran_sym_find(ep->syms, farg);
                    if (asym && asym->is_ptr) {
                        aft_emit_text(emitter, "%s", asym->name);
                    } else {
                        aft_emit_text(emitter, "&(");
                        fortran_emit_expr(emitter, farg, ep->syms, ep->units);
                        aft_emit_text(emitter, ")");
                    }
                } else {
                    fortran_emit_expr(emitter, farg, ep->syms, ep->units);
                }
            }
            ep->p = fafter;
            aft_emit_text(emitter, ")");
        } else {
            if (ep->array_loop_var && sym && sym->dims > 0) {
                aft_emit_text(emitter, "%s", emit_name);
                for (int d = 0; d < sym->dims; d++) {
                    if (strcmp(sym->lower[d], "1") == 0)
                        aft_emit_text(emitter, "[%s_%d + 1]",
                                      ep->array_loop_var, d);
                    else
                        aft_emit_text(emitter, "[%s_%d]", ep->array_loop_var, d);
                }
            } else if (sym && sym->is_ptr && sym->dims == 0 &&
                       sym->type != FT_TYPE_CHAR) {
                aft_emit_text(emitter, "(*%s)", emit_name);
            } else {
                aft_emit_text(emitter, "%s", emit_name);
            }
        }
        while (*ep->p == '%') {
            ep->p++;
            aft_emit_text(emitter, (sym && sym->is_ptr) ? "->" : ".");
            sym = NULL;
            while (isalnum((unsigned char)*ep->p) || *ep->p == '_') {
                aft_emit_text(emitter, "%c", *ep->p);
                ep->p++;
            }
        }
        return;
    }

    if (*ep->p) {
        aft_emit_text(emitter, "%c", *ep->p);
        ep->p++;
    }
}

static void expr_emit_power(ExprParser *ep, Emitter *emitter) {
    char lhs_buf[1024];
    Emitter sub;
    aft_emit_init(&sub, lhs_buf, sizeof(lhs_buf), emitter->cpp, NULL);
    expr_emit_primary(ep, &sub);
    expr_skip_ws(ep);
    if (ep->p[0] == '*' && ep->p[1] == '*') {
        ep->p += 2;
        aft_emit_text(emitter, "pow((double)(%s), (double)(", lhs_buf);
        expr_emit_power(ep, emitter);
        aft_emit_text(emitter, "))");
    } else {
        aft_emit_text(emitter, "%s", lhs_buf);
    }
}

static void expr_emit_unary(ExprParser *ep, Emitter *emitter) {
    expr_skip_ws(ep);
    if (*ep->p == '+' || *ep->p == '-') {
        char op = *ep->p++;
        aft_emit_text(emitter, "%c", op);
        expr_emit_unary(ep, emitter);
        return;
    }
    expr_emit_power(ep, emitter);
}

static void expr_emit_mul(ExprParser *ep, Emitter *emitter) {
    expr_emit_unary(ep, emitter);
    for (;;) {
        expr_skip_ws(ep);
        if ((ep->p[0] == '*' && ep->p[1] != '*') ||
            (ep->p[0] == '/' && ep->p[1] != '/' && ep->p[1] != '=')) {
            char op = *ep->p++;
            aft_emit_text(emitter, " %c ", op);
            expr_emit_unary(ep, emitter);
        } else {
            break;
        }
    }
}

static void expr_emit_add(ExprParser *ep, Emitter *emitter) {
    expr_emit_mul(ep, emitter);
    for (;;) {
        expr_skip_ws(ep);
        if (*ep->p == '+' || *ep->p == '-') {
            char op = *ep->p++;
            aft_emit_text(emitter, " %c ", op);
            expr_emit_mul(ep, emitter);
        } else {
            break;
        }
    }
}

static void expr_emit_concat(ExprParser *ep, Emitter *emitter) {
    char lhs_buf[1024];
    Emitter sub;
    aft_emit_init(&sub, lhs_buf, sizeof(lhs_buf), emitter->cpp, NULL);
    expr_emit_add(ep, &sub);
    expr_skip_ws(ep);
    if (ep->p[0] == '/' && ep->p[1] == '/') {
        aft_emit_text(emitter, "aft_fortran_cat(%s, ", lhs_buf);
        ep->p += 2;
        expr_emit_concat(ep, emitter);
        aft_emit_text(emitter, ")");
    } else {
        aft_emit_text(emitter, "%s", lhs_buf);
    }
}

static void expr_emit_rel(ExprParser *ep, Emitter *emitter) {
    const char *lhs_start = ep->p;
    char lhs_buf[1024];
    Emitter sub;
    aft_emit_init(&sub, lhs_buf, sizeof(lhs_buf), emitter->cpp, NULL);
    expr_emit_concat(ep, &sub);
    for (;;) {
        expr_skip_ws(ep);
        const char *c_op = NULL;
        if (expr_match_dot_op(ep, "eq")) c_op = "==";
        else if (expr_match_dot_op(ep, "ne")) c_op = "!=";
        else if (expr_match_dot_op(ep, "lt")) c_op = "<";
        else if (expr_match_dot_op(ep, "le")) c_op = "<=";
        else if (expr_match_dot_op(ep, "gt")) c_op = ">";
        else if (expr_match_dot_op(ep, "ge")) c_op = ">=";
        else if (ep->p[0] == '=' && ep->p[1] == '=') { ep->p += 2; c_op = "=="; }
        else if (ep->p[0] == '/' && ep->p[1] == '=') { ep->p += 2; c_op = "!="; }
        else if (ep->p[0] == '<' && ep->p[1] == '=') { ep->p += 2; c_op = "<="; }
        else if (ep->p[0] == '>' && ep->p[1] == '=') { ep->p += 2; c_op = ">="; }
        else if (ep->p[0] == '<') { ep->p += 1; c_op = "<"; }
        else if (ep->p[0] == '>') { ep->p += 1; c_op = ">"; }
        if (!c_op) {
            aft_emit_text(emitter, "%s", lhs_buf);
            break;
        }
        bool is_str = expr_is_string_term(lhs_start, ep->syms) ||
                      expr_is_string_term(ep->p, ep->syms);
        if (is_str) {
            aft_emit_text(emitter, "(strcmp(%s, ", lhs_buf);
            expr_emit_concat(ep, emitter);
            aft_emit_text(emitter, ") %s 0)", c_op);
            return;
        }
        aft_emit_text(emitter, "%s %s ", lhs_buf, c_op);
        aft_emit_init(&sub, lhs_buf, sizeof(lhs_buf), emitter->cpp, NULL);
        lhs_start = ep->p;
        expr_emit_concat(ep, &sub);
    }
}

static void expr_emit_not(ExprParser *ep, Emitter *emitter) {
    if (expr_match_dot_op(ep, "not")) {
        aft_emit_text(emitter, "!");
        expr_emit_not(ep, emitter);
        return;
    }
    expr_emit_rel(ep, emitter);
}

static void expr_emit_and(ExprParser *ep, Emitter *emitter) {
    expr_emit_not(ep, emitter);
    while (expr_match_dot_op(ep, "and")) {
        aft_emit_text(emitter, " && ");
        expr_emit_not(ep, emitter);
    }
}

static void expr_emit_or(ExprParser *ep, Emitter *emitter) {
    expr_emit_and(ep, emitter);
    while (expr_match_dot_op(ep, "or")) {
        aft_emit_text(emitter, " || ");
        expr_emit_and(ep, emitter);
    }
}

void fortran_emit_expr_ex(Emitter *emitter, const char *text,
                                 const FortranSymTable *syms,
                                 const FortranUnit *units, int line,
                                 const char *array_loop_var) {
    ExprParser ep;
    ep.p = text;
    ep.syms = syms;
    ep.units = units;
    ep.line = line;
    ep.array_loop_var = array_loop_var;
    expr_emit_or(&ep, emitter);
}

void fortran_emit_expr(Emitter *emitter, const char *text,
                              const FortranSymTable *syms,
                              const FortranUnit *units) {
    fortran_emit_expr_ex(emitter, text, syms, units, 0, NULL);
}

/* --- Statement & unit parser --- */


