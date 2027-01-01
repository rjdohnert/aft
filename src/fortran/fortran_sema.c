#define _CRT_SECURE_NO_WARNINGS
#include "fortran_internal.h"

static bool fortran_is_unit_param(const FortranUnit *unit, const char *name) {
    for (int i = 0; i < unit->param_count; i++) {
        if (_stricmp(unit->params[i], name) == 0) return true;
    }
    return false;
}

static bool fortran_is_intrinsic_name(const char *ident) {
    static const char *intrinsics[] = {
        "ABS", "SQRT", "SIN", "COS", "TAN", "ASIN", "ACOS", "ATAN", "ATAN2",
        "EXP", "LOG", "LOG10", "FLOOR", "CEILING", "INT", "REAL", "DBLE",
        "NINT", "MOD", "MIN", "MAX", "LEN", "LEN_TRIM", "TRIM", "ICHAR",
        "CHAR", "INDEX", "ADJUSTL", "ADJUSTR", "CMPLX", "AIMAG", "CONJG",
        "CABS", "SUM", "PRODUCT", "MINVAL", "MAXVAL", "DOT_PRODUCT",
        "COUNT", "ANY", "ALL", "TRANSPOSE", "MATMUL"
    };
    for (size_t i = 0; i < sizeof(intrinsics) / sizeof(intrinsics[0]); i++) {
        if (_stricmp(ident, intrinsics[i]) == 0) return true;
    }
    return false;
}

static void fortran_check_expr_idents(const char *expr, int line,
                                      const FortranUnit *unit,
                                      const FortranSymTable *syms,
                                      const FortranUnit *all_units,
                                      AftDiagnostics *diagnostics) {
    if (!unit->implicit_none || !expr || !*expr) return;
    bool quoted = false;
    char q = 0;
    for (const char *p = expr; *p; ) {
        if ((*p == '\'' || *p == '"') && (!quoted || *p == q)) {
            if (!quoted) { quoted = true; q = *p; }
            else quoted = false;
            p++;
            continue;
        }
        if (quoted) { p++; continue; }
        if (*p == '%') {
            p++;
            while (isalnum((unsigned char)*p) || *p == '_') p++;
            continue;
        }
        if (*p == '.' && isalpha((unsigned char)p[1])) {
            const char *end = strchr(p + 1, '.');
            if (end && (size_t)(end - p) < 16) {
                p = end + 1;
                continue;
            }
        }
        if (isdigit((unsigned char)*p) ||
            (*p == '.' && isdigit((unsigned char)p[1]))) {
            while (isdigit((unsigned char)*p) || *p == '.') p++;
            if (*p == 'e' || *p == 'E' || *p == 'd' || *p == 'D') {
                p++;
                if (*p == '+' || *p == '-') p++;
                while (isdigit((unsigned char)*p)) p++;
            }
            continue;
        }
        if (isalpha((unsigned char)*p) || *p == '_') {
            char ident[128];
            size_t len = 0;
            while ((isalnum((unsigned char)*p) || *p == '_') &&
                   len + 1 < sizeof(ident)) {
                ident[len++] = *p++;
            }
            ident[len] = '\0';
            const char *ws = p;
            while (*ws && isspace((unsigned char)*ws)) ws++;
            bool is_call = (*ws == '(');
            if (is_call && (fortran_is_intrinsic_name(ident) ||
                            fortran_unit_find(all_units, ident))) {
                continue;
            }
            if (fortran_sym_find(syms, ident)) continue;
            if (unit->kind == FT_UNIT_FUNCTION &&
                _stricmp(ident, unit->result_name) == 0) {
                continue;
            }
            aft_diag_add(diagnostics, AFT_DIAG_ERROR, line, 1,
                         "Undeclared FORTRAN identifier under IMPLICIT NONE.");
            return;
        }
        p++;
    }
}

static void fortran_collect_labels(FortranNode *node, int labels[256],
                                   int *label_count) {
    for (; node; node = node->next) {
        if (node->label > 0 && *label_count < 256)
            labels[(*label_count)++] = node->label;
        if (node->body) fortran_collect_labels(node->body, labels, label_count);
        if (node->else_body)
            fortran_collect_labels(node->else_body, labels, label_count);
    }
}

static bool fortran_has_label(const int labels[256], int label_count, int target) {
    for (int i = 0; i < label_count; i++) {
        if (labels[i] == target) return true;
    }
    return false;
}

static void fortran_validate_labels_and_calls(
    FortranNode *node, const FortranUnit *unit, const FortranUnit *all_units,
    const int labels[256], int label_count, AftDiagnostics *diagnostics) {
    for (; node; node = node->next) {
        if (node->kind == FT_GOTO) {
            if (!fortran_has_label(labels, label_count, node->target_label)) {
                aft_diag_add(diagnostics, AFT_DIAG_ERROR, node->line, 1,
                             "Unresolved FORTRAN GOTO label.");
            }
        } else if (node->kind == FT_COMPUTED_GOTO || node->kind == FT_ARITH_IF) {
            char cpy[512];
            strncpy(cpy, node->names, sizeof(cpy) - 1);
            cpy[sizeof(cpy) - 1] = '\0';
            char *tok = strtok(cpy, ",");
            while (tok) {
                int tgt = atoi(aft_trim(tok));
                if (tgt <= 0 || !fortran_has_label(labels, label_count, tgt)) {
                    aft_diag_add(diagnostics, AFT_DIAG_ERROR, node->line, 1,
                                 "Unresolved FORTRAN branch label.");
                    break;
                }
                tok = strtok(NULL, ",");
            }
        } else if (node->kind == FT_READ && node->end_label[0]) {
            int tgt = atoi(node->end_label);
            if (tgt <= 0 || !fortran_has_label(labels, label_count, tgt)) {
                aft_diag_add(diagnostics, AFT_DIAG_ERROR, node->line, 1,
                             "Unresolved FORTRAN END= label.");
            }
        } else if (node->kind == FT_CALL) {
            char call_copy[512];
            strncpy(call_copy, node->expression, sizeof(call_copy) - 1);
            call_copy[sizeof(call_copy) - 1] = '\0';
            char *open = strchr(call_copy, '(');
            int nargs = 0;
            if (open) {
                *open = '\0';
                char args[8][512];
                const char *dummy = NULL;
                nargs = expr_split_args(open + 1, args, &dummy);
            }
            const FortranUnit *callee =
                fortran_unit_find(all_units, aft_trim(call_copy));
            if (callee && callee->param_count != nargs) {
                aft_diag_add(diagnostics, AFT_DIAG_ERROR, node->line, 1,
                             "FORTRAN CALL argument count mismatch.");
            }
        }
        if (node->body)
            fortran_validate_labels_and_calls(node->body, unit, all_units,
                                              labels, label_count, diagnostics);
        if (node->else_body)
            fortran_validate_labels_and_calls(node->else_body, unit, all_units,
                                              labels, label_count, diagnostics);
    }
    (void)unit;
}

static void fortran_validate_block(FortranNode *program, FortranUnit *unit,
                                   FortranSymTable *syms,
                                   const FortranUnit *all_units,
                                   AftDiagnostics *diagnostics) {
    for (FortranNode *node = program; node; node = node->next) {
        if (node->kind == FT_USE) {
            char mod_name[128];
            strncpy(mod_name, node->names, sizeof(mod_name) - 1);
            mod_name[sizeof(mod_name) - 1] = '\0';
            char *comma = strchr(mod_name, ',');
            if (comma) *comma = '\0';
            const FortranUnit *mod =
                fortran_unit_find(all_units, aft_trim(mod_name));
            if (!mod || mod->kind != FT_UNIT_MODULE) {
                aft_diag_add(diagnostics, AFT_DIAG_ERROR, node->line, 1,
                             "FORTRAN USE module import requires manual "
                             "migration.");
            } else {
                for (int i = 0; i < mod->syms.count; i++) {
                    FortranSymbol imp = mod->syms.items[i];
                    imp.is_param = true; /* suppress re-declaration in caller */
                    if (!fortran_sym_find(syms, imp.name))
                        fortran_sym_add(syms, &imp);
                }
            }
        }
        if (node->kind == FT_FORMAT && unit->format_count < 64) {
            unit->formats[unit->format_count].label = node->label;
            aft_str_copy(unit->formats[unit->format_count].format,
                         sizeof(unit->formats[0].format), node->format);
            unit->format_count++;
        }
        if (node->kind == FT_DECL) {
            char copy[512];
            strncpy(copy, node->names, sizeof(copy) - 1);
            copy[sizeof(copy) - 1] = '\0';
            FortranType ftype = fortran_parse_type(node->type, node->kind_bytes);
            int depth = 0;
            bool quoted = false;
            char q = 0;
            char *start = copy;
            for (char *p = copy; ; p++) {
                if ((*p == '\'' || *p == '"') && (!quoted || *p == q)) {
                    if (!quoted) { quoted = true; q = *p; }
                    else quoted = false;
                } else if (!quoted) {
                    if (*p == '(') depth++;
                    else if (*p == ')' && depth > 0) depth--;
                }
                if ((*p == ',' && !quoted && depth == 0) || *p == '\0') {
                    char saved = *p;
                    *p = '\0';
                    char *item = aft_trim(start);
                    char *eq = strchr(item, '=');
                    char *init_val = NULL;
                    if (eq && depth == 0) {
                        *eq = '\0';
                        init_val = aft_trim(eq + 1);
                    }
                    item = aft_trim(item);

                    FortranSymbol sym;
                    memset(&sym, 0, sizeof(sym));
                    sym.type = ftype;
                    sym.char_len = node->char_len > 0 ? node->char_len : 1;
                    sym.is_const = node->is_const_decl;
                    sym.is_allocatable = node->is_allocatable;
                    sym.intent = node->intent;
                    if (node->derived_type[0])
                        aft_str_copy(sym.derived_type, sizeof(sym.derived_type),
                                     node->derived_type);
                    if (sym.is_const && init_val) {
                        int cv = 0;
                        if (fortran_is_int_lit(init_val, &cv)) {
                            sym.has_const_val = true;
                            sym.const_val = cv;
                        }
                    }

                    char *paren = strchr(item, '(');
                    if (paren) {
                        *paren = '\0';
                        char *close = strrchr(paren + 1, ')');
                        if (close) *close = '\0';
                        char *dim_start = paren + 1;
                        for (char *dp = paren + 1; ; dp++) {
                            if (*dp == ',' || *dp == '\0') {
                                char ds = *dp;
                                *dp = '\0';
                                char *dim = aft_trim(dim_start);
                                if (sym.dims < 4) {
                                    char *colon = strchr(dim, ':');
                                    if (colon) {
                                        *colon = '\0';
                                        strncpy(sym.lower[sym.dims],
                                                aft_trim(dim), 63);
                                        strncpy(sym.upper[sym.dims],
                                                aft_trim(colon + 1), 63);
                                    } else {
                                        strcpy(sym.lower[sym.dims], "1");
                                        strncpy(sym.upper[sym.dims], dim, 63);
                                    }
                                    sym.dims++;
                                }
                                if (ds == '\0') break;
                                dim_start = dp + 1;
                            }
                        }
                    }
                    item = aft_trim(item);
                    strncpy(sym.name, item, sizeof(sym.name) - 1);
                    sym.is_param = fortran_is_unit_param(unit, item);
                    if (sym.is_param && sym.dims == 0 &&
                        sym.type != FT_TYPE_CHAR) {
                        if (unit->kind == FT_UNIT_SUBROUTINE)
                            sym.is_ptr = (sym.intent != FT_INTENT_IN);
                        else if (unit->kind == FT_UNIT_FUNCTION)
                            sym.is_ptr = (sym.intent == FT_INTENT_OUT ||
                                          sym.intent == FT_INTENT_INOUT);
                    }
                    if (!fortran_sym_add(syms, &sym)) {
                        aft_diag_add(diagnostics, AFT_DIAG_ERROR, node->line, 1,
                                     "Duplicate FORTRAN declaration.");
                    }
                    if (saved == '\0') break;
                    start = p + 1;
                }
            }
        }
        if (node->kind == FT_TYPE_DEF) {
            continue;
        }
        if (node->kind == FT_ASSIGN) {
            char lhs[128];
            strncpy(lhs, node->names, sizeof(lhs) - 1);
            lhs[sizeof(lhs) - 1] = '\0';
            char *pct = strchr(lhs, '%');
            bool has_field = (pct != NULL);
            if (pct) *pct = '\0';
            int lhs_dims = 0;
            char *array = strchr(lhs, '(');
            if (array) {
                *array = '\0';
                lhs_dims = 1;
                int d = 0;
                for (const char *p = array + 1; *p && *p != ')'; p++) {
                    if (*p == '(') d++;
                    else if (*p == ')' && d > 0) d--;
                    else if (*p == ',' && d == 0) lhs_dims++;
                }
            }
            const char *lhs_name = aft_trim(lhs);
            const FortranSymbol *sym = fortran_sym_find(syms, lhs_name);
            if (!sym && unit->implicit_none &&
                !(unit->kind == FT_UNIT_FUNCTION &&
                  _stricmp(lhs_name, unit->result_name) == 0)) {
                aft_diag_add(diagnostics, AFT_DIAG_ERROR, node->line, 1,
                             "Undeclared FORTRAN variable under IMPLICIT NONE.");
            } else if (sym && !has_field) {
                if (lhs_dims > 0 && sym->dims != lhs_dims) {
                    aft_diag_add(diagnostics, AFT_DIAG_ERROR, node->line, 1,
                                 "FORTRAN array rank mismatch.");
                }
                bool string_rhs = expr_is_string_term(node->expression, syms);
                bool logical_rhs =
                    strstr(node->expression, ".TRUE.") != NULL ||
                    strstr(node->expression, ".true.") != NULL ||
                    strstr(node->expression, ".FALSE.") != NULL ||
                    strstr(node->expression, ".false.") != NULL ||
                    strstr(node->expression, ".EQ.") != NULL ||
                    strstr(node->expression, ".eq.") != NULL;
                if (sym->type == FT_TYPE_CHAR) {
                    if (logical_rhs) {
                        aft_diag_add(diagnostics, AFT_DIAG_ERROR, node->line,
                                     1,
                                     "FORTRAN assignment has incompatible type.");
                    }
                } else {
                    bool logical_type = (sym->type == FT_TYPE_LOGICAL);
                    if (logical_type != logical_rhs || string_rhs) {
                        aft_diag_add(diagnostics, AFT_DIAG_ERROR, node->line,
                                     1,
                                     "FORTRAN assignment has incompatible type.");
                    }
                }
            }
            fortran_check_expr_idents(node->expression, node->line, unit, syms,
                                      all_units, diagnostics);
        }
        if (node->kind == FT_IF || node->kind == FT_WHILE ||
            node->kind == FT_SELECT || node->kind == FT_ARITH_IF ||
            node->kind == FT_COMPUTED_GOTO) {
            fortran_check_expr_idents(node->expression, node->line, unit, syms,
                                      all_units, diagnostics);
        }
        if (node->kind == FT_DO) {
            if (unit->implicit_none &&
                !fortran_sym_find(syms, node->variable)) {
                aft_diag_add(diagnostics, AFT_DIAG_ERROR, node->line, 1,
                             "Undeclared FORTRAN DO variable under IMPLICIT NONE.");
            }
            fortran_check_expr_idents(node->expression, node->line, unit, syms,
                                      all_units, diagnostics);
            fortran_check_expr_idents(node->limit, node->line, unit, syms,
                                      all_units, diagnostics);
            fortran_check_expr_idents(node->step, node->line, unit, syms,
                                      all_units, diagnostics);
        }
        if (node->body)
            fortran_validate_block(node->body, unit, syms, all_units,
                                   diagnostics);
        if (node->else_body)
            fortran_validate_block(node->else_body, unit, syms, all_units,
                                   diagnostics);
    }
}

bool fortran_parse_and_validate(const char *source,
                                       FortranUnit **out_units,
                                       bool *out_fixed,
                                       AftDiagnostics *diagnostics) {
    memset(diagnostics, 0, sizeof(*diagnostics));
    FortranLine *lines = NULL;
    int count = 0;
    bool fixed = false;
    char error[512] = {0};

    if (!fortran_preprocess_lines(source, &lines, &count, &fixed, error,
                                  sizeof(error))) {
        int line = 1;
        sscanf(error, "Line %d:", &line);
        aft_diag_add(diagnostics, AFT_DIAG_ERROR, line, 1, error);
        return false;
    }

    FortranUnit *units = parse_fortran_units(lines, count, error, sizeof(error));
    fortran_free_lines(lines, count);

    if (error[0]) {
        int line = 1;
        sscanf(error, "Line %d:", &line);
        aft_diag_add(diagnostics, AFT_DIAG_ERROR, line, 1, error);
    } else {
        for (FortranUnit *u = units; u; u = u->next) {
            if (u->kind == FT_UNIT_MODULE)
                fortran_validate_block(u->body, u, &u->syms, units, diagnostics);
        }
        for (FortranUnit *u = units; u; u = u->next) {
            if (u->kind != FT_UNIT_MODULE)
                fortran_validate_block(u->body, u, &u->syms, units, diagnostics);
            int labels[256];
            int label_count = 0;
            fortran_collect_labels(u->body, labels, &label_count);
            fortran_validate_labels_and_calls(u->body, u, units, labels,
                                              label_count, diagnostics);
        }
    }

    if (out_fixed) *out_fixed = fixed;
    if (out_units) {
        *out_units = units;
    } else {
        free_fortran_units(units);
    }
    return diagnostics->errors == 0;
}

/* --- Code emission --- */

