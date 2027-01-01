#define _CRT_SECURE_NO_WARNINGS
#include "fortran_internal.h"
#include "fortran_runtime_prelude.h"

static void fortran_emit_decl(Emitter *emitter, const FortranNode *node,
                              const FortranSymTable *syms) {
    char copy[512];
    strncpy(copy, node->names, sizeof(copy) - 1);
    copy[sizeof(copy) - 1] = '\0';
    FortranType ftype = fortran_parse_type(node->type, node->kind_bytes);
    const char *ctype =
        ftype == FT_TYPE_DERIVED ? node->derived_type : fortran_ctype(ftype);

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
            char *init_expr = NULL;
            if (eq) {
                *eq = '\0';
                init_expr = aft_trim(eq + 1);
                item = aft_trim(item);
            }
            char base[128];
            strncpy(base, item, sizeof(base) - 1);
            base[sizeof(base) - 1] = '\0';
            char *paren = strchr(base, '(');
            if (paren) *paren = '\0';
            const FortranSymbol *sym = fortran_sym_find(syms, aft_trim(base));
            if (sym && sym->is_param) {
                if (saved == '\0') break;
                start = p + 1;
                continue;
            }
            aft_emit_indent(emitter);
            if (node->is_allocatable) {
                const char *vname = sym ? sym->name : aft_trim(base);
                aft_emit_text(emitter, "%s *%s = NULL;\n", ctype, vname);
                aft_emit_indent(emitter);
                aft_emit_text(emitter, "int %s_lb_0 = 1, %s_ub_0 = 0;\n", vname,
                              vname);
                if (saved == '\0') break;
                start = p + 1;
                continue;
            }
            if (node->is_const_decl) aft_emit_text(emitter, "const ");
            aft_emit_text(emitter, "%s %s", ctype,
                          sym ? sym->name : aft_trim(base));
            if (sym && sym->dims > 0) {
                for (int d = 0; d < sym->dims; d++) {
                    if (strcmp(sym->lower[d], "1") == 0) {
                        aft_emit_text(emitter, "[(%s) + 1]", sym->upper[d]);
                    } else {
                        aft_emit_text(emitter, "[(%s) - (%s) + 1]",
                                      sym->upper[d], sym->lower[d]);
                    }
                }
            }
            if (ftype == FT_TYPE_CHAR) {
                int clen = (sym && sym->char_len > 0) ? sym->char_len : 1;
                aft_emit_text(emitter, "[%d]", clen + 1);
                if (sym && sym->dims > 0) {
                    aft_emit_text(emitter, " = {{0}}");
                } else if (ftype == FT_TYPE_DERIVED && (!sym || sym->dims == 0)) {
                aft_emit_text(emitter, " = {0}");
            } else if (init_expr) {
                    aft_emit_text(emitter, " = ");
                    fortran_emit_expr(emitter, init_expr, syms, NULL);
                } else {
                    aft_emit_text(emitter, " = \"\"");
                }
            } else if (ftype == FT_TYPE_DERIVED && (!sym || sym->dims == 0)) {
                aft_emit_text(emitter, " = {0}");
            } else if (init_expr) {
                aft_emit_text(emitter, " = ");
                fortran_emit_expr(emitter, init_expr, syms, NULL);
            }
            aft_emit_text(emitter, ";\n");
            if (saved == '\0') break;
            start = p + 1;
        }
    }
}

static bool fortran_step_direction(const char *step, int *dir) {
    const char *s = step;
    while (*s && isspace((unsigned char)*s)) s++;
    if (*s == '-') {
        const char *d = s + 1;
        while (*d && isspace((unsigned char)*d)) d++;
        if (isdigit((unsigned char)*d)) {
            while (isdigit((unsigned char)*d) || *d == '.') d++;
            while (*d && isspace((unsigned char)*d)) d++;
            if (*d == '\0') { *dir = -1; return true; }
        }
    } else if (isdigit((unsigned char)*s)) {
        const char *d = s;
        while (isdigit((unsigned char)*d) || *d == '.') d++;
        while (*d && isspace((unsigned char)*d)) d++;
        if (*d == '\0') { *dir = 1; return true; }
    }
    return false;
}

static int fortran_expand_formats(const char *fmt, char out[64][32]) {
    int count = 0;
    const char *fp = fmt;
    while (*fp && count < 64) {
        while (*fp && (*fp == '(' || *fp == ')' || *fp == ',' ||
                       isspace((unsigned char)*fp)))
            fp++;
        if (!*fp) break;
        if (*fp == '/') {
            strcpy(out[count++], "/");
            fp++;
            continue;
        }
        int rep = 1;
        if (isdigit((unsigned char)*fp)) {
            rep = atoi(fp);
            while (isdigit((unsigned char)*fp)) fp++;
            if (*fp == 'X' || *fp == 'x') {
                snprintf(out[count++], 32, "%dX", rep);
                fp++;
                continue;
            }
        }
        char desc[32] = {0};
        int n = 0;
        while (*fp && *fp != ',' && *fp != ')' && *fp != '/' && n + 1 < 31)
            desc[n++] = *fp++;
        desc[n] = '\0';
        for (int r = 0; r < rep && count < 64; r++) {
            strcpy(out[count++], desc);
        }
    }
    return count;
}

static void fortran_emit_nodes(Emitter *emitter, FortranNode *node,
                               bool cpp_output, const FortranUnit *unit,
                               const FortranUnit *all_units) {
    const FortranSymTable *syms = &unit->syms;
    for (; node; node = node->next) {
        aft_emit_map(emitter, node->line, 1,
                     (node->kind == FT_PRINT || node->kind == FT_READ) &&
                             !node->format[0] && node->target_label == 0
                         ? AFT_CONFIDENCE_APPROXIMATE
                         : AFT_CONFIDENCE_SUPPORTED);
        if (node->label > 0) {
            aft_emit_indent(emitter);
            aft_emit_text(emitter, "_aft_lbl_%d:;\n", node->label);
        }
        switch (node->kind) {
            case FT_DECL:
                fortran_emit_decl(emitter, node, syms);
                break;
            case FT_DATA: {
                char lhs_copy[512], rhs_copy[512];
                aft_str_copy(lhs_copy, sizeof(lhs_copy), node->names);
                aft_str_copy(rhs_copy, sizeof(rhs_copy), node->expression);
                /* Expand RHS value list (including repeat counts like 4*0). */
                char vals[256][128];
                int nvals = 0;
                char *rp = rhs_copy;
                while (*rp && nvals < 256) {
                    bool q = false; int depth = 0;
                    char *rc = rp;
                    while (*rc) {
                        if (*rc == '\'' || *rc == '"') q = !q;
                        else if (!q && *rc == '(') depth++;
                        else if (!q && *rc == ')') depth--;
                        else if (!q && depth == 0 && *rc == ',') break;
                        rc++;
                    }
                    char saved = *rc;
                    *rc = '\0';
                    char *rn = aft_trim(rp);
                    int rep = 1;
                    char *star = NULL;
                    if (isdigit((unsigned char)rn[0])) {
                        char *d = rn;
                        while (isdigit((unsigned char)*d)) d++;
                        if (*d == '*') { star = d; rep = atoi(rn); }
                    }
                    const char *val = star ? aft_trim(star + 1) : rn;
                    for (int k = 0; k < rep && nvals < 256; k++)
                        aft_str_copy(vals[nvals++], 128, val);
                    if (!saved) break;
                    rp = rc + 1;
                }
                int vi = 0;
                char *lp = lhs_copy;
                while (*lp && vi < nvals) {
                    bool q = false; int depth = 0;
                    char *lc = lp;
                    while (*lc) {
                        if (*lc == '\'' || *lc == '"') q = !q;
                        else if (!q && *lc == '(') depth++;
                        else if (!q && *lc == ')') depth--;
                        else if (!q && depth == 0 && *lc == ',') break;
                        lc++;
                    }
                    char saved = *lc;
                    *lc = '\0';
                    char *ln = aft_trim(lp);
                    const FortranSymbol *sym = fortran_sym_find(syms, ln);
                    if (sym && sym->dims > 0 && !strchr(ln, '(')) {
                        int lbs[4] = {1, 1, 1, 1}, ubs[4] = {1, 1, 1, 1};
                        bool bounds_ok = true;
                        for (int d = 0; d < sym->dims && d < 4; d++) {
                            if (!fortran_resolve_bound(sym->lower[d], syms, &lbs[d]) ||
                                !fortran_resolve_bound(sym->upper[d], syms, &ubs[d]) ||
                                ubs[d] < lbs[d]) {
                                bounds_ok = false;
                                break;
                            }
                        }
                        if (bounds_ok) {
                            int idx[4] = {lbs[0], lbs[1], lbs[2], lbs[3]};
                            while (vi < nvals) {
                                char elem[256];
                                if (sym->dims == 1)
                                    snprintf(elem, sizeof(elem), "%s(%d)", sym->name, idx[0]);
                                else if (sym->dims == 2)
                                    snprintf(elem, sizeof(elem), "%s(%d,%d)", sym->name, idx[0], idx[1]);
                                else if (sym->dims == 3)
                                    snprintf(elem, sizeof(elem), "%s(%d,%d,%d)", sym->name, idx[0], idx[1], idx[2]);
                                else
                                    snprintf(elem, sizeof(elem), "%s(%d,%d,%d,%d)", sym->name, idx[0], idx[1], idx[2], idx[3]);
                                aft_emit_indent(emitter);
                                if (sym->type == FT_TYPE_CHAR) {
                                    aft_emit_text(emitter, "aft_fortran_assign_str(");
                                    fortran_emit_expr(emitter, elem, syms, all_units);
                                    aft_emit_text(emitter, ", sizeof(");
                                    fortran_emit_expr(emitter, elem, syms, all_units);
                                    aft_emit_text(emitter, "), ");
                                    fortran_emit_expr(emitter, vals[vi++], syms, all_units);
                                    aft_emit_text(emitter, ");\n");
                                } else {
                                    fortran_emit_expr(emitter, elem, syms, all_units);
                                    aft_emit_text(emitter, " = ");
                                    fortran_emit_expr(emitter, vals[vi++], syms, all_units);
                                    aft_emit_text(emitter, ";\n");
                                }
                                int d = 0;
                                while (d < sym->dims) {
                                    idx[d]++;
                                    if (idx[d] <= ubs[d]) break;
                                    idx[d] = lbs[d];
                                    d++;
                                }
                                if (d == sym->dims) break;
                            }
                        }
                    } else {
                        aft_emit_indent(emitter);
                        if (sym && sym->type == FT_TYPE_CHAR) {
                            aft_emit_text(emitter,
                                          "aft_fortran_assign_str(%s, sizeof(%s), ",
                                          sym->name, sym->name);
                            fortran_emit_expr(emitter, vals[vi++], syms, all_units);
                            aft_emit_text(emitter, ");\n");
                        } else {
                            fortran_emit_expr(emitter, ln, syms, all_units);
                            aft_emit_text(emitter, " = ");
                            fortran_emit_expr(emitter, vals[vi++], syms, all_units);
                            aft_emit_text(emitter, ";\n");
                        }
                    }
                    if (!saved) break;
                    lp = lc + 1;
                }
                break;
            }
            case FT_ASSIGN: {
                char base[128];
                strncpy(base, node->names, sizeof(base) - 1);
                base[sizeof(base) - 1] = '\0';
                char *paren = strchr(base, '(');
                char *slice_colon = paren ? strchr(paren + 1, ':') : NULL;
                if (paren) *paren = '\0';
                const FortranSymbol *sym =
                    fortran_sym_find(syms, aft_trim(base));
                if (sym && sym->dims == 1 && slice_colon) {
                    char slice_copy[128];
                    strncpy(slice_copy, paren + 1, sizeof(slice_copy) - 1);
                    slice_copy[sizeof(slice_copy) - 1] = '\0';
                    char *sc_end = strrchr(slice_copy, ')');
                    if (sc_end) *sc_end = '\0';
                    char *sc = strchr(slice_copy, ':');
                    *sc = '\0';
                    char *slb = aft_trim(slice_copy);
                    char *sub = aft_trim(sc + 1);
                    if (!slb[0]) slb = (char *)(sym->lower[0][0] ? sym->lower[0] : "1");
                    if (!sub[0]) sub = (char *)sym->upper[0];
                    aft_emit_indent(emitter);
                    aft_emit_text(emitter, "{ int _aft_ai_0; int _aft_cnt_0 = (");
                    fortran_emit_expr(emitter, sub, syms, all_units);
                    aft_emit_text(emitter, ") - (");
                    fortran_emit_expr(emitter, slb, syms, all_units);
                    aft_emit_text(emitter, "); for (_aft_ai_0 = 0; _aft_ai_0 <= _aft_cnt_0; _aft_ai_0++) { %s[(",
                                  sym->name);
                    fortran_emit_expr(emitter, slb, syms, all_units);
                    aft_emit_text(emitter, ") + _aft_ai_0");
                    if (strcmp(sym->lower[0], "1") != 0 && sym->lower[0][0])
                        aft_emit_text(emitter, " - (%s)", sym->lower[0]);
                    aft_emit_text(emitter, "] = ");
                    fortran_emit_expr_ex(emitter, node->expression, syms,
                                         all_units, node->line, "_aft_ai");
                    aft_emit_text(emitter, "; } }\n");
                    break;
                }
                if (sym && sym->dims == 2 && !paren) {
                    char rhs_t[512]; aft_str_copy(rhs_t, sizeof(rhs_t), aft_trim(node->expression));
                    if (_strnicmp(rhs_t, "TRANSPOSE", 9) == 0 && strchr(rhs_t + 9, '(')) {
                        char *op = strchr(rhs_t + 9, '('), *cl = op ? strrchr(op, ')') : NULL;
                        if (op && cl) {
                            *cl = '\0';
                            const FortranSymbol *b = fortran_sym_find(syms, aft_trim(op + 1));
                            if (b && b->dims == 2) {
                                int oa0 = strcmp(sym->lower[0], "1") == 0 ? 1 : 0;
                                int oa1 = strcmp(sym->lower[1], "1") == 0 ? 1 : 0;
                                int ob0 = strcmp(b->lower[0], "1") == 0 ? 1 : 0;
                                int ob1 = strcmp(b->lower[1], "1") == 0 ? 1 : 0;
                                const char *la0 = sym->lower[0][0] ? sym->lower[0] : "1";
                                const char *la1 = sym->lower[1][0] ? sym->lower[1] : "1";
                                aft_emit_indent(emitter);
                                aft_emit_text(emitter, "{ int _aft_r, _aft_c; for (_aft_r = 0; _aft_r <= (");
                                fortran_emit_expr(emitter, sym->upper[0], syms, all_units);
                                aft_emit_text(emitter, ") - (");
                                fortran_emit_expr(emitter, la0, syms, all_units);
                                aft_emit_text(emitter, "); _aft_r++) for (_aft_c = 0; _aft_c <= (");
                                fortran_emit_expr(emitter, sym->upper[1], syms, all_units);
                                aft_emit_text(emitter, ") - (");
                                fortran_emit_expr(emitter, la1, syms, all_units);
                                aft_emit_text(emitter, "); _aft_c++) %s[_aft_r + %d][_aft_c + %d] = %s[_aft_c + %d][_aft_r + %d]; }\n",
                                              sym->name, oa0, oa1, b->name, ob0, ob1);
                                break;
                            }
                        }
                    } else if (_strnicmp(rhs_t, "MATMUL", 6) == 0 && strchr(rhs_t + 6, '(')) {
                        char *op = strchr(rhs_t + 6, '('), *cl = op ? strrchr(op, ')') : NULL;
                        if (op && cl) {
                            *cl = '\0';
                            char *comma = strchr(op + 1, ',');
                            if (comma) {
                                *comma = '\0';
                                const FortranSymbol *b = fortran_sym_find(syms, aft_trim(op + 1));
                                const FortranSymbol *c = fortran_sym_find(syms, aft_trim(comma + 1));
                                if (b && c && b->dims == 2 && c->dims == 2) {
                                    int oa0 = strcmp(sym->lower[0], "1") == 0 ? 1 : 0;
                                    int oa1 = strcmp(sym->lower[1], "1") == 0 ? 1 : 0;
                                    int ob0 = strcmp(b->lower[0], "1") == 0 ? 1 : 0;
                                    int ob1 = strcmp(b->lower[1], "1") == 0 ? 1 : 0;
                                    int oc0 = strcmp(c->lower[0], "1") == 0 ? 1 : 0;
                                    int oc1 = strcmp(c->lower[1], "1") == 0 ? 1 : 0;
                                    const char *la0 = sym->lower[0][0] ? sym->lower[0] : "1";
                                    const char *la1 = sym->lower[1][0] ? sym->lower[1] : "1";
                                    const char *lb1 = b->lower[1][0] ? b->lower[1] : "1";
                                    const char *acc_t = fortran_ctype(sym->type);
                                    aft_emit_indent(emitter);
                                    aft_emit_text(emitter, "{ int _aft_r, _aft_c, _aft_k; for (_aft_r = 0; _aft_r <= (");
                                    fortran_emit_expr(emitter, sym->upper[0], syms, all_units);
                                    aft_emit_text(emitter, ") - (");
                                    fortran_emit_expr(emitter, la0, syms, all_units);
                                    aft_emit_text(emitter, "); _aft_r++) for (_aft_c = 0; _aft_c <= (");
                                    fortran_emit_expr(emitter, sym->upper[1], syms, all_units);
                                    aft_emit_text(emitter, ") - (");
                                    fortran_emit_expr(emitter, la1, syms, all_units);
                                    aft_emit_text(emitter, "); _aft_c++) { %s _aft_s = 0; for (_aft_k = 0; _aft_k <= (", acc_t);
                                    fortran_emit_expr(emitter, b->upper[1], syms, all_units);
                                    aft_emit_text(emitter, ") - (");
                                    fortran_emit_expr(emitter, lb1, syms, all_units);
                                    aft_emit_text(emitter, "); _aft_k++) _aft_s += %s[_aft_r + %d][_aft_k + %d] * %s[_aft_k + %d][_aft_c + %d]; %s[_aft_r + %d][_aft_c + %d] = _aft_s; } }\n",
                                                  b->name, ob0, ob1, c->name, oc0, oc1, sym->name, oa0, oa1);
                                    break;
                                }
                            }
                        }
                    }
                }
                if (sym && sym->dims > 0 && !paren) {
                    aft_emit_indent(emitter);
                    aft_emit_text(emitter, "{ ");
                    for (int d = 0; d < sym->dims; d++) {
                        const char *lb = sym->lower[d][0] ? sym->lower[d] : "1";
                        aft_emit_text(emitter, "int _aft_ai_%d; int _aft_cnt_%d = (",
                                      d, d);
                        fortran_emit_expr(emitter, sym->upper[d], syms,
                                          all_units);
                        aft_emit_text(emitter, ") - (");
                        fortran_emit_expr(emitter, lb, syms, all_units);
                        aft_emit_text(emitter, "); ");
                    }
                    for (int d = 0; d < sym->dims; d++) {
                        aft_emit_text(emitter,
                                      "for (_aft_ai_%d = 0; _aft_ai_%d <= _aft_cnt_%d; _aft_ai_%d++) { ",
                                      d, d, d, d);
                    }
                    if (sym->type == FT_TYPE_CHAR && sym->dims == 1) {
                        aft_emit_text(emitter, "aft_fortran_assign_str(%s[_aft_ai_0",
                                      sym->name);
                        if (strcmp(sym->lower[0], "1") == 0)
                            aft_emit_text(emitter, " + 1");
                        aft_emit_text(emitter, "], %d, ", sym->char_len + 1);
                        fortran_emit_expr_ex(emitter, node->expression, syms,
                                             all_units, node->line, "_aft_ai");
                        aft_emit_text(emitter, ");");
                    } else {
                        aft_emit_text(emitter, "%s", sym->name);
                        for (int d = 0; d < sym->dims; d++) {
                            if (strcmp(sym->lower[d], "1") == 0)
                                aft_emit_text(emitter, "[_aft_ai_%d + 1]", d);
                            else
                                aft_emit_text(emitter, "[_aft_ai_%d]", d);
                        }
                        aft_emit_text(emitter, " = ");
                        fortran_emit_expr_ex(emitter, node->expression, syms,
                                             all_units, node->line, "_aft_ai");
                        aft_emit_text(emitter, ";");
                    }
                    for (int d = 0; d < sym->dims; d++)
                        aft_emit_text(emitter, " }");
                    aft_emit_text(emitter, " }\n");
                    break;
                }
                aft_emit_indent(emitter);
                if (sym && sym->type == FT_TYPE_CHAR) {
                    aft_emit_text(emitter, "aft_fortran_assign_str(");
                    fortran_emit_expr_ex(emitter, node->names, syms, all_units,
                                         node->line, NULL);
                    aft_emit_text(emitter, ", %d, ", sym->char_len + 1);
                    fortran_emit_expr_ex(emitter, node->expression, syms,
                                         all_units, node->line, NULL);
                    aft_emit_text(emitter, ");\n");
                } else {
                    fortran_emit_expr_ex(emitter, node->names, syms, all_units,
                                         node->line, NULL);
                    aft_emit_text(emitter, " = ");
                    fortran_emit_expr_ex(emitter, node->expression, syms,
                                         all_units, node->line, NULL);
                    aft_emit_text(emitter, ";\n");
                }
                break;
            }
            case FT_CALL: {
                char call_copy[512];
                strncpy(call_copy, node->expression, sizeof(call_copy) - 1);
                call_copy[sizeof(call_copy) - 1] = '\0';
                char *open = strchr(call_copy, '(');
                char *close = open ? fortran_find_matching_paren(open) : NULL;
                if (open && close) {
                    *open = '\0';
                    const char *cname = aft_trim(call_copy);
                    const FortranUnit *callee =
                        fortran_unit_find(all_units, cname);
                    char args[8][512];
                    const char *dummy = NULL;
                    int nargs = expr_split_args(open + 1, args, &dummy);
                    *close = '\0';
                    bool need_tmp_block = false;
                    bool is_lvalue[8] = {0};
                    for (int i = 0; i < nargs; i++) {
                        char *arg = aft_trim(args[i]);
                        bool pass_ptr = false;
                        if (callee && i < callee->param_count) {
                            const FortranSymbol *psym = fortran_sym_find(
                                &callee->syms, callee->params[i]);
                            if (psym && psym->is_ptr) pass_ptr = true;
                        } else if (!callee && fortran_sym_find(syms, arg)) {
                            pass_ptr = true;
                        }
                        if (pass_ptr) {
                            char base[128];
                            strncpy(base, arg, sizeof(base) - 1);
                            base[sizeof(base) - 1] = '\0';
                            char *ap = strchr(base, '(');
                            if (ap) *ap = '\0';
                            const FortranSymbol *asym =
                                fortran_sym_find(syms, aft_trim(base));
                            bool simple_lval =
                                asym != NULL &&
                                (ap == NULL || asym->dims > 0);
                            is_lvalue[i] = simple_lval;
                            if (!simple_lval) need_tmp_block = true;
                        }
                    }
                    if (need_tmp_block) {
                        aft_emit_indent(emitter);
                        aft_emit_text(emitter, "{\n");
                        emitter->indent++;
                        for (int i = 0; i < nargs; i++) {
                            if (callee && i < callee->param_count) {
                                const FortranSymbol *psym = fortran_sym_find(
                                    &callee->syms, callee->params[i]);
                                if (psym && psym->is_ptr && !is_lvalue[i]) {
                                    aft_emit_indent(emitter);
                                    aft_emit_text(emitter, "%s _aft_arg_%d = ",
                                                  fortran_ctype(psym->type), i);
                                    fortran_emit_expr(emitter,
                                                      aft_trim(args[i]), syms,
                                                      all_units);
                                    aft_emit_text(emitter, ";\n");
                                }
                            }
                        }
                    }
                    aft_emit_indent(emitter);
                    aft_emit_text(emitter, "%s(",
                                  callee ? callee->name : cname);
                    for (int i = 0; i < nargs; i++) {
                        if (i > 0) aft_emit_text(emitter, ", ");
                        char *arg = aft_trim(args[i]);
                        bool pass_ptr = false;
                        if (callee && i < callee->param_count) {
                            const FortranSymbol *psym = fortran_sym_find(
                                &callee->syms, callee->params[i]);
                            if (psym && psym->is_ptr) pass_ptr = true;
                        } else if (!callee && fortran_sym_find(syms, arg)) {
                            pass_ptr = true;
                        }
                        if (pass_ptr) {
                            if (!is_lvalue[i]) {
                                aft_emit_text(emitter, "&_aft_arg_%d", i);
                            } else {
                                const FortranSymbol *asym =
                                    fortran_sym_find(syms, arg);
                                if (asym && asym->is_ptr) {
                                    aft_emit_text(emitter, "%s", asym->name);
                                } else {
                                    aft_emit_text(emitter, "&(");
                                    fortran_emit_expr(emitter, arg, syms,
                                                      all_units);
                                    aft_emit_text(emitter, ")");
                                }
                            }
                        } else {
                            fortran_emit_expr(emitter, arg, syms, all_units);
                        }
                    }
                    aft_emit_text(emitter, ");\n");
                    if (need_tmp_block) {
                        emitter->indent--;
                        aft_emit_indent(emitter);
                        aft_emit_text(emitter, "}\n");
                    }
                } else {
                    const FortranUnit *callee =
                        fortran_unit_find(all_units, aft_trim(call_copy));
                    aft_emit_indent(emitter);
                    aft_emit_text(emitter, "%s();\n",
                                  callee ? callee->name : aft_trim(call_copy));
                }
                break;
            }
            case FT_OPEN:
                aft_emit_indent(emitter);
                aft_emit_text(emitter, "aft_fortran_open((int)(");
                fortran_emit_expr(emitter, node->unit_expr, syms, all_units);
                aft_emit_text(emitter, "), ");
                fortran_emit_expr(emitter, node->expression, syms, all_units);
                aft_emit_text(emitter, ", ");
                if (node->status[0] == '\'' || node->status[0] == '"')
                    fortran_emit_expr(emitter, node->status, syms, all_units);
                else
                    aft_emit_text(emitter, "\"%s\"", node->status);
                aft_emit_text(emitter, ");\n");
                break;
            case FT_CLOSE:
                aft_emit_indent(emitter);
                aft_emit_text(emitter, "aft_fortran_close((int)(");
                fortran_emit_expr(emitter, node->unit_expr, syms, all_units);
                aft_emit_text(emitter, "));\n");
                break;
            case FT_PRINT: {
                char expr[512];
                strncpy(expr, node->expression, sizeof(expr) - 1);
                expr[sizeof(expr) - 1] = '\0';
                const char *resolved_fmt = node->format;
                if (!resolved_fmt[0] && node->target_label > 0) {
                    for (int fi = 0; fi < unit->format_count; fi++) {
                        if (unit->formats[fi].label == node->target_label) {
                            resolved_fmt = unit->formats[fi].format;
                            break;
                        }
                    }
                }
                bool has_unit = node->unit_expr[0] != '\0';
                const FortranSymbol *unit_sym =
                    has_unit ? fortran_sym_find(syms, node->unit_expr) : NULL;
                bool internal_io = unit_sym && unit_sym->type == FT_TYPE_CHAR;
                if (internal_io) {
                    char formats[64][32];
                    int format_count =
                        resolved_fmt[0]
                            ? fortran_expand_formats(resolved_fmt, formats)
                            : 0;
                    aft_emit_indent(emitter);
                    aft_emit_text(
                        emitter,
                        "{ char *_aft_wp = %s; size_t _aft_wcap = %d; "
                        "_aft_wp[0] = '\\0'; ",
                        unit_sym->name, unit_sym->char_len + 1);
                    bool in_str = false;
                    char q = 0;
                    int depth = 0, fidx = 0;
                    char *start = expr;
                    for (char *p = expr; ; p++) {
                        if ((*p == '\'' || *p == '"') && (!in_str || *p == q)) {
                            if (!in_str) { in_str = true; q = *p; }
                            else in_str = false;
                        } else if (!in_str) {
                            if (*p == '(') depth++;
                            else if (*p == ')' && depth > 0) depth--;
                        }
                        if ((*p == ',' && !in_str && depth == 0) ||
                            *p == '\0') {
                            char saved = *p;
                            *p = '\0';
                            char *item = aft_trim(start);
                            if (*item) {
                                const char *desc =
                                    fidx < format_count ? formats[fidx] : "";
                                aft_emit_text(
                                    emitter,
                                    "snprintf(_aft_wp + strlen(_aft_wp), "
                                    "_aft_wcap - strlen(_aft_wp), ");
                                if (desc[0] == 'I' || desc[0] == 'i') {
                                    aft_emit_text(emitter, "\"%%*d\", %d, (int)(",
                                                  atoi(desc + 1));
                                    fortran_emit_expr(emitter, item, syms,
                                                      all_units);
                                    aft_emit_text(emitter, ")); ");
                                } else if (desc[0] == 'F' || desc[0] == 'f') {
                                    int w = 0, pr = 0;
                                    sscanf(desc + 1, "%d.%d", &w, &pr);
                                    aft_emit_text(emitter,
                                                  "\"%%*.*f\", %d, %d, (double)(",
                                                  w, pr);
                                    fortran_emit_expr(emitter, item, syms,
                                                      all_units);
                                    aft_emit_text(emitter, ")); ");
                                } else if (expr_is_string_term(item, syms) ||
                                           desc[0] == 'A' || desc[0] == 'a') {
                                    aft_emit_text(emitter, "\"%%s\", ");
                                    fortran_emit_expr(emitter, item, syms,
                                                      all_units);
                                    aft_emit_text(emitter, "); ");
                                } else {
                                    aft_emit_text(emitter, "\"%%g\", (double)(");
                                    fortran_emit_expr(emitter, item, syms,
                                                      all_units);
                                    aft_emit_text(emitter, ")); ");
                                }
                                fidx++;
                            }
                            if (saved == '\0') break;
                            start = p + 1;
                        }
                    }
                    aft_emit_text(emitter, "}\n");
                    break;
                }
                const char *stream_prefix = has_unit ? "aft_fortran_unit((int)(" : "";
                if (resolved_fmt[0]) {
                    char formats[64][32];
                    int format_count =
                        fortran_expand_formats(resolved_fmt, formats);
                    bool in_str = false;
                    char q = 0;
                    int depth = 0;
                    char *start = expr;
                    int fidx = 0;
                    for (char *p = expr; ; p++) {
                        if ((*p == '\'' || *p == '"') && (!in_str || *p == q)) {
                            if (!in_str) { in_str = true; q = *p; }
                            else in_str = false;
                        } else if (!in_str) {
                            if (*p == '(') depth++;
                            else if (*p == ')' && depth > 0) depth--;
                        }
                        if ((*p == ',' && !in_str && depth == 0) ||
                            *p == '\0') {
                            char saved = *p;
                            *p = '\0';
                            char *item = aft_trim(start);
                            while (fidx < format_count &&
                                   (formats[fidx][0] == '/' ||
                                    strchr(formats[fidx], 'X') ||
                                    strchr(formats[fidx], 'x'))) {
                                aft_emit_indent(emitter);
                                if (formats[fidx][0] == '/') {
                                    if (has_unit) {
                                        aft_emit_text(emitter, "fputc('\\n', %s",
                                                      stream_prefix);
                                        fortran_emit_expr(emitter,
                                                          node->unit_expr, syms,
                                                          all_units);
                                        aft_emit_text(emitter, ")));\n");
                                    } else {
                                        aft_emit_text(emitter, "putchar('\\n');\n");
                                    }
                                } else {
                                    int nsp = atoi(formats[fidx]);
                                    aft_emit_text(emitter,
                                                  "aft_fortran_print_spaces(%s",
                                                  has_unit ? stream_prefix : "stdout");
                                    if (has_unit) {
                                        fortran_emit_expr(emitter,
                                                          node->unit_expr, syms,
                                                          all_units);
                                        aft_emit_text(emitter, "))");
                                    }
                                    aft_emit_text(emitter, ", %d);\n", nsp);
                                }
                                fidx++;
                            }
                            if (*item) {
                                const char *descriptor =
                                    fidx < format_count ? formats[fidx] : "";
                                aft_emit_indent(emitter);
                                if (descriptor[0] == 'I' ||
                                    descriptor[0] == 'i') {
                                    aft_emit_text(emitter,
                                                  "aft_fortran_fprint_i(%s",
                                                  has_unit ? stream_prefix
                                                           : "stdout");
                                    if (has_unit) {
                                        fortran_emit_expr(emitter,
                                                          node->unit_expr, syms,
                                                          all_units);
                                        aft_emit_text(emitter, "))");
                                    }
                                    aft_emit_text(emitter, ", %d, (int)(",
                                                  atoi(descriptor + 1));
                                    fortran_emit_expr(emitter, item, syms,
                                                      all_units);
                                    aft_emit_text(emitter, "));\n");
                                } else if (descriptor[0] == 'F' ||
                                           descriptor[0] == 'f' ||
                                           descriptor[0] == 'E' ||
                                           descriptor[0] == 'e' ||
                                           descriptor[0] == 'G' ||
                                           descriptor[0] == 'g') {
                                    int width = 0, precision = 0;
                                    sscanf(descriptor + 1, "%d.%d", &width,
                                           &precision);
                                    const char *fn =
                                        (descriptor[0] == 'E' ||
                                         descriptor[0] == 'e')
                                            ? "aft_fortran_fprint_e"
                                        : (descriptor[0] == 'G' ||
                                           descriptor[0] == 'g')
                                            ? "aft_fortran_fprint_g"
                                            : "aft_fortran_fprint_f";
                                    aft_emit_text(emitter, "%s(%s", fn,
                                                  has_unit ? stream_prefix
                                                           : "stdout");
                                    if (has_unit) {
                                        fortran_emit_expr(emitter,
                                                          node->unit_expr, syms,
                                                          all_units);
                                        aft_emit_text(emitter, "))");
                                    }
                                    aft_emit_text(emitter, ", %d, %d, (double)(",
                                                  width, precision);
                                    fortran_emit_expr(emitter, item, syms,
                                                      all_units);
                                    aft_emit_text(emitter, "));\n");
                                } else {
                                    aft_emit_text(emitter, "fprintf(%s",
                                                  has_unit ? stream_prefix
                                                           : "stdout");
                                    if (has_unit) {
                                        fortran_emit_expr(emitter,
                                                          node->unit_expr, syms,
                                                          all_units);
                                        aft_emit_text(emitter, "))");
                                    }
                                    aft_emit_text(emitter, ", \"%%s\", ");
                                    fortran_emit_expr(emitter, item, syms,
                                                      all_units);
                                    aft_emit_text(emitter, ");\n");
                                }
                                fidx++;
                            }
                            if (saved == '\0') break;
                            start = p + 1;
                        }
                    }
                    aft_emit_indent(emitter);
                    if (has_unit) {
                        aft_emit_text(emitter, "fputc('\\n', %s",
                                      stream_prefix);
                        fortran_emit_expr(emitter, node->unit_expr, syms,
                                          all_units);
                        aft_emit_text(emitter, ")));\n");
                    } else {
                        aft_emit_text(emitter,
                                      cpp_output ? "std::cout << std::endl;\n"
                                                 : "putchar('\\n');\n");
                    }
                } else if (cpp_output && !has_unit && !strchr(expr, '=')) {
                    aft_emit_indent(emitter);
                    aft_emit_text(emitter, "std::cout");
                    bool in_str = false;
                    char q = 0;
                    int depth = 0;
                    char *start = expr;
                    for (char *p = expr; ; p++) {
                        if ((*p == '\'' || *p == '"') && (!in_str || *p == q)) {
                            if (!in_str) { in_str = true; q = *p; }
                            else in_str = false;
                        } else if (!in_str) {
                            if (*p == '(') depth++;
                            else if (*p == ')' && depth > 0) depth--;
                        }
                        if ((*p == ',' && !in_str && depth == 0) ||
                            *p == '\0') {
                            char saved = *p;
                            *p = '\0';
                            aft_emit_text(emitter, " << ");
                            fortran_emit_expr(emitter, aft_trim(start), syms,
                                              all_units);
                            if (saved == '\0') break;
                            start = p + 1;
                        }
                    }
                    aft_emit_text(emitter, " << std::endl;\n");
                } else {
                    bool in_str = false;
                    char q = 0;
                    int depth = 0;
                    char *start = expr;
                    for (char *p = expr; ; p++) {
                        if ((*p == '\'' || *p == '"') && (!in_str || *p == q)) {
                            if (!in_str) { in_str = true; q = *p; }
                            else in_str = false;
                        } else if (!in_str) {
                            if (*p == '(') depth++;
                            else if (*p == ')' && depth > 0) depth--;
                        }
                        if ((*p == ',' && !in_str && depth == 0) ||
                            *p == '\0') {
                            char saved = *p;
                            *p = '\0';
                            char *item = aft_trim(start);
                            size_t ilen = strlen(item);
                            bool handled_implied = false;
                            if (ilen > 4 && item[0] == '(' &&
                                item[ilen - 1] == ')') {
                                char inner[512];
                                memcpy(inner, item + 1, ilen - 2);
                                inner[ilen - 2] = '\0';
                                int d2 = 0;
                                char *comma = NULL;
                                for (char *q2 = inner; *q2; q2++) {
                                    if (*q2 == '(') d2++;
                                    else if (*q2 == ')' && d2 > 0) d2--;
                                    else if (*q2 == ',' && d2 == 0) comma = q2;
                                }
                                /* Check if last top-level clause is var=start,limit */
                                char *eq = NULL;
                                d2 = 0;
                                for (char *q2 = inner; *q2; q2++) {
                                    if (*q2 == '(') d2++;
                                    else if (*q2 == ')' && d2 > 0) d2--;
                                    else if (*q2 == '=' && d2 == 0) eq = q2;
                                }
                                if (eq && comma) {
                                    char *split_c = NULL;
                                    d2 = 0;
                                    for (char *q2 = inner; q2 < eq; q2++) {
                                        if (*q2 == '(') d2++;
                                        else if (*q2 == ')' && d2 > 0) d2--;
                                        else if (*q2 == ',' && d2 == 0)
                                            split_c = q2;
                                    }
                                    if (split_c) {
                                        *split_c = '\0';
                                        *eq = '\0';
                                        char *imp_expr = aft_trim(inner);
                                        char *imp_var = aft_trim(split_c + 1);
                                        char *bounds = aft_trim(eq + 1);
                                        char *bc1 = strchr(bounds, ',');
                                        if (bc1) {
                                            *bc1 = '\0';
                                            char *imp_start = aft_trim(bounds);
                                            char *imp_lim = aft_trim(bc1 + 1);
                                            char *bc2 = strchr(imp_lim, ',');
                                            const char *imp_step = "1";
                                            if (bc2) {
                                                *bc2 = '\0';
                                                imp_step = aft_trim(bc2 + 1);
                                            }
                                            aft_emit_indent(emitter);
                                            aft_emit_text(
                                                emitter,
                                                "for (%s = ", imp_var);
                                            fortran_emit_expr(emitter,
                                                              imp_start, syms,
                                                              all_units);
                                            aft_emit_text(
                                                emitter, "; %s <= (", imp_var);
                                            fortran_emit_expr(emitter, imp_lim,
                                                              syms, all_units);
                                            aft_emit_text(emitter,
                                                          "); %s += ", imp_var);
                                            fortran_emit_expr(emitter, imp_step,
                                                              syms, all_units);
                                            aft_emit_text(emitter, ") ");
                                            bool is_s = expr_is_string_term(
                                                imp_expr, syms);
                                            aft_emit_text(
                                                emitter,
                                                is_s ? "printf(\"%%s\", "
                                                     : "printf(\"%%g\", (double)(");
                                            fortran_emit_expr(emitter, imp_expr,
                                                              syms, all_units);
                                            aft_emit_text(
                                                emitter,
                                                is_s ? ");\n" : "));\n");
                                            handled_implied = true;
                                        }
                                    }
                                }
                            }
                            if (!handled_implied) {
                                aft_emit_indent(emitter);
                                bool is_str = expr_is_string_term(item, syms);
                                aft_emit_text(emitter, "fprintf(%s",
                                              has_unit ? stream_prefix
                                                       : "stdout");
                                if (has_unit) {
                                    fortran_emit_expr(emitter, node->unit_expr,
                                                      syms, all_units);
                                    aft_emit_text(emitter, "))");
                                }
                                if (is_str) {
                                    aft_emit_text(emitter, ", \"%%s\", ");
                                    fortran_emit_expr(emitter, item, syms,
                                                      all_units);
                                    aft_emit_text(emitter, ");\n");
                                } else {
                                    aft_emit_text(emitter,
                                                  ", \"%%g\", (double)(");
                                    fortran_emit_expr(emitter, item, syms,
                                                      all_units);
                                    aft_emit_text(emitter, "));\n");
                                }
                            }
                            if (saved == '\0') break;
                            start = p + 1;
                        }
                    }
                    aft_emit_indent(emitter);
                    if (has_unit) {
                        aft_emit_text(emitter, "fputc('\\n', %s",
                                      stream_prefix);
                        fortran_emit_expr(emitter, node->unit_expr, syms,
                                          all_units);
                        aft_emit_text(emitter, ")));\n");
                    } else {
                        aft_emit_text(emitter, "putchar('\\n');\n");
                    }
                }
                break;
            }
            case FT_READ: {
                char expr[512];
                strncpy(expr, node->expression, sizeof(expr) - 1);
                expr[sizeof(expr) - 1] = '\0';
                bool has_unit = node->unit_expr[0] != '\0';
                const FortranSymbol *unit_sym =
                    has_unit ? fortran_sym_find(syms, node->unit_expr) : NULL;
                bool internal_io = unit_sym && unit_sym->type == FT_TYPE_CHAR;
                const char *resolved_fmt = node->format;
                if (!resolved_fmt[0] && node->target_label > 0) {
                    for (int fi = 0; fi < unit->format_count; fi++) {
                        if (unit->formats[fi].label == node->target_label) {
                            resolved_fmt = unit->formats[fi].format;
                            break;
                        }
                    }
                }
                if (resolved_fmt[0] || internal_io) {
                    char formats[64][32];
                    int format_count =
                        resolved_fmt[0]
                            ? fortran_expand_formats(resolved_fmt, formats)
                            : 0;
                    aft_emit_indent(emitter);
                    if (internal_io) {
                        aft_emit_text(
                            emitter,
                            "{ char _aft_rbuf[512]; int _aft_rpos = 0; "
                            "int _aft_rc = 1; snprintf(_aft_rbuf, "
                            "sizeof(_aft_rbuf), \"%%s\", %s); ",
                            unit_sym->name);
                    } else {
                        aft_emit_text(emitter,
                                      "{ char _aft_rbuf[512]; int _aft_rpos = 0; "
                                      "int _aft_rc = aft_fortran_read_str(");
                        if (has_unit) {
                            aft_emit_text(emitter, "aft_fortran_unit((int)(");
                            fortran_emit_expr(emitter, node->unit_expr, syms,
                                              all_units);
                            aft_emit_text(emitter, "))");
                        } else {
                            aft_emit_text(emitter, "stdin");
                        }
                        aft_emit_text(emitter, ", _aft_rbuf, sizeof(_aft_rbuf)); ");
                    }
                    if (node->iostat_var[0]) {
                        fortran_emit_expr(emitter, node->iostat_var, syms,
                                          all_units);
                        aft_emit_text(emitter,
                                      " = (_aft_rc == EOF ? -1 : 0); ");
                    }
                    if (node->end_label[0]) {
                        aft_emit_text(emitter,
                                      "if (_aft_rc == EOF) goto _aft_lbl_%d; ",
                                      atoi(node->end_label));
                    }
                    int depth = 0, fidx = 0;
                    char *start = expr;
                    for (char *p = expr; ; p++) {
                        if (*p == '(') depth++;
                        else if (*p == ')' && depth > 0) depth--;
                        if ((*p == ',' && depth == 0) || *p == '\0') {
                            char saved = *p;
                            *p = '\0';
                            char *item = aft_trim(start);
                            char base[128];
                            strncpy(base, item, sizeof(base) - 1);
                            base[sizeof(base) - 1] = '\0';
                            char *paren = strchr(base, '(');
                            if (paren) *paren = '\0';
                            const FortranSymbol *sym =
                                fortran_sym_find(syms, aft_trim(base));
                            const char *desc =
                                fidx < format_count ? formats[fidx] : "I10";
                            int w = atoi(desc + 1);
                            if (w <= 0) w = 10;
                            if (sym && sym->type == FT_TYPE_CHAR) {
                                aft_emit_text(emitter,
                                              "aft_fortran_read_fmt_a(_aft_rbuf, "
                                              "&_aft_rpos, %d, ",
                                              w);
                                fortran_emit_expr(emitter, item, syms,
                                                  all_units);
                                aft_emit_text(emitter, ", %d); ",
                                              sym->char_len + 1);
                            } else if (desc[0] == 'F' || desc[0] == 'f' ||
                                       desc[0] == 'E' || desc[0] == 'e' ||
                                       desc[0] == 'G' || desc[0] == 'g' ||
                                       (sym && (sym->type == FT_TYPE_REAL ||
                                                sym->type == FT_TYPE_DOUBLE))) {
                                aft_emit_text(
                                    emitter,
                                    "if (_aft_rc != EOF) ");
                                fortran_emit_expr(emitter, item, syms,
                                                  all_units);
                                aft_emit_text(
                                    emitter,
                                    " = (%s)aft_fortran_read_fmt_f(_aft_rbuf, "
                                    "&_aft_rpos, %d); ",
                                    sym ? fortran_ctype(sym->type) : "double",
                                    w);
                            } else {
                                aft_emit_text(
                                    emitter,
                                    "if (_aft_rc != EOF) ");
                                fortran_emit_expr(emitter, item, syms,
                                                  all_units);
                                aft_emit_text(
                                    emitter,
                                    " = aft_fortran_read_fmt_i(_aft_rbuf, "
                                    "&_aft_rpos, %d); ",
                                    w);
                            }
                            fidx++;
                            if (saved == '\0') break;
                            start = p + 1;
                        }
                    }
                    aft_emit_text(emitter, "}\n");
                    break;
                }
                int depth = 0;
                char *start = expr;
                for (char *p = expr; ; p++) {
                    if (*p == '(') depth++;
                    else if (*p == ')' && depth > 0) depth--;
                    if ((*p == ',' && depth == 0) || *p == '\0') {
                        char saved = *p;
                        *p = '\0';
                        char *item = aft_trim(start);
                        char base[128];
                        strncpy(base, item, sizeof(base) - 1);
                        base[sizeof(base) - 1] = '\0';
                        char *paren = strchr(base, '(');
                        if (paren) *paren = '\0';
                        const FortranSymbol *sym =
                            fortran_sym_find(syms, aft_trim(base));
                        aft_emit_indent(emitter);
                        if (cpp_output && !has_unit && !node->iostat_var[0] &&
                            !node->end_label[0] &&
                            (!sym || (sym->type != FT_TYPE_CHAR &&
                                      sym->type != FT_TYPE_LOGICAL))) {
                            aft_emit_text(emitter, "std::cin >> ");
                            fortran_emit_expr(emitter, item, syms, all_units);
                            aft_emit_text(emitter, ";\n");
                        } else if (sym && sym->type == FT_TYPE_CHAR) {
                            if (node->iostat_var[0] || node->end_label[0])
                                aft_emit_text(emitter, "do { int _aft_rc = ");
                            aft_emit_text(emitter, "aft_fortran_read_tok(");
                            if (has_unit) {
                                aft_emit_text(emitter, "aft_fortran_unit((int)(");
                                fortran_emit_expr(emitter, node->unit_expr,
                                                  syms, all_units);
                                aft_emit_text(emitter, "))");
                            } else {
                                aft_emit_text(emitter, "stdin");
                            }
                            aft_emit_text(emitter, ", ");
                            fortran_emit_expr(emitter, item, syms, all_units);
                            aft_emit_text(emitter, ", %d)", sym->char_len + 1);
                            if (node->iostat_var[0] || node->end_label[0]) {
                                aft_emit_text(emitter, "; ");
                                if (node->iostat_var[0]) {
                                    fortran_emit_expr(emitter, node->iostat_var,
                                                      syms, all_units);
                                    aft_emit_text(
                                        emitter,
                                        " = (_aft_rc == EOF ? -1 : (_aft_rc "
                                        "< 1 ? 1 : 0)); ");
                                }
                                if (node->end_label[0]) {
                                    aft_emit_text(
                                        emitter,
                                        "if (_aft_rc == EOF) goto _aft_lbl_%d; ",
                                        atoi(node->end_label));
                                }
                                aft_emit_text(emitter, "} while (0);\n");
                            } else {
                                aft_emit_text(emitter, ";\n");
                            }
                        } else if (sym && sym->type == FT_TYPE_LOGICAL) {
                            if (node->iostat_var[0] || node->end_label[0])
                                aft_emit_text(emitter, "do { int _aft_rc = ");
                            aft_emit_text(emitter, "aft_fortran_read_logical(");
                            if (has_unit) {
                                aft_emit_text(emitter, "aft_fortran_unit((int)(");
                                fortran_emit_expr(emitter, node->unit_expr,
                                                  syms, all_units);
                                aft_emit_text(emitter, "))");
                            } else {
                                aft_emit_text(emitter, "stdin");
                            }
                            aft_emit_text(emitter, ", &");
                            fortran_emit_expr(emitter, item, syms, all_units);
                            aft_emit_text(emitter, ")");
                            if (node->iostat_var[0] || node->end_label[0]) {
                                aft_emit_text(emitter, "; ");
                                if (node->iostat_var[0]) {
                                    fortran_emit_expr(emitter, node->iostat_var,
                                                      syms, all_units);
                                    aft_emit_text(
                                        emitter,
                                        " = (_aft_rc == EOF ? -1 : (_aft_rc "
                                        "< 1 ? 1 : 0)); ");
                                }
                                if (node->end_label[0]) {
                                    aft_emit_text(
                                        emitter,
                                        "if (_aft_rc == EOF) goto _aft_lbl_%d; ",
                                        atoi(node->end_label));
                                }
                                aft_emit_text(emitter, "} while (0);\n");
                            } else {
                                aft_emit_text(emitter, ";\n");
                            }
                        } else {
                            const char *fmt =
                                (sym && (sym->type == FT_TYPE_INT ||
                                         sym->type == FT_TYPE_LOGICAL))
                                    ? "%d"
                                : (sym && sym->type == FT_TYPE_INT64)
                                    ? "%lld"
                                : (sym && sym->type == FT_TYPE_REAL)
                                    ? "%f"
                                    : "%lf";
                            if (node->iostat_var[0] || node->end_label[0])
                                aft_emit_text(emitter, "do { int _aft_rc = ");
                            if (has_unit) {
                                aft_emit_text(emitter,
                                              "fscanf(aft_fortran_unit((int)(");
                                fortran_emit_expr(emitter, node->unit_expr,
                                                  syms, all_units);
                                aft_emit_text(emitter, ")), \"%s\", %s", fmt,
                                              (sym && sym->type == FT_TYPE_CHAR)
                                                  ? ""
                                                  : "&");
                            } else {
                                aft_emit_text(emitter, "scanf(\"%s\", %s", fmt,
                                              (sym && sym->type == FT_TYPE_CHAR)
                                                  ? ""
                                                  : "&");
                            }
                            fortran_emit_expr(emitter, item, syms, all_units);
                            aft_emit_text(emitter, ")");
                            if (node->iostat_var[0] || node->end_label[0]) {
                                aft_emit_text(emitter, "; ");
                                if (node->iostat_var[0]) {
                                    fortran_emit_expr(emitter, node->iostat_var,
                                                      syms, all_units);
                                    aft_emit_text(
                                        emitter,
                                        " = (_aft_rc == EOF ? -1 : (_aft_rc "
                                        "< 1 ? 1 : 0)); ");
                                }
                                if (node->end_label[0]) {
                                    aft_emit_text(
                                        emitter,
                                        "if (_aft_rc == EOF) goto _aft_lbl_%d; ",
                                        atoi(node->end_label));
                                }
                                aft_emit_text(emitter, "} while (0);\n");
                            } else {
                                aft_emit_text(emitter, ";\n");
                            }
                        }
                        if (saved == '\0') break;
                        start = p + 1;
                    }
                }
                break;
            }
            case FT_IF:
                aft_emit_indent(emitter);
                aft_emit_text(emitter, "%s (",
                              node->is_elseif ? "else if" : "if");
                fortran_emit_expr(emitter, node->expression, syms, all_units);
                aft_emit_text(emitter, ") {\n");
                emitter->indent++;
                fortran_emit_nodes(emitter, node->body, cpp_output, unit,
                                   all_units);
                emitter->indent--;
                aft_emit_indent(emitter);
                aft_emit_text(emitter, "}\n");
                if (node->else_body) {
                    if (node->else_body->kind == FT_IF &&
                        node->else_body->is_elseif) {
                        fortran_emit_nodes(emitter, node->else_body, cpp_output,
                                           unit, all_units);
                    } else {
                        aft_emit_indent(emitter);
                        aft_emit_text(emitter, "else {\n");
                        emitter->indent++;
                        fortran_emit_nodes(emitter, node->else_body, cpp_output,
                                           unit, all_units);
                        emitter->indent--;
                        aft_emit_indent(emitter);
                        aft_emit_text(emitter, "}\n");
                    }
                }
                break;
            case FT_SELECT: {
                aft_emit_indent(emitter);
                aft_emit_text(emitter, "{\n");
                emitter->indent++;
                aft_emit_indent(emitter);
                aft_emit_text(emitter, "int _aft_sel = (int)(");
                fortran_emit_expr(emitter, node->expression, syms, all_units);
                aft_emit_text(emitter, ");\n");
                bool first = true;
                for (FortranNode *c = node->body; c; c = c->next) {
                    aft_emit_indent(emitter);
                    if (c->is_default_case) {
                        aft_emit_text(emitter, "%s{\n",
                                      first ? "" : "else ");
                    } else {
                        aft_emit_text(emitter, "%sif (",
                                      first ? "" : "else ");
                        char cpy[512];
                        strncpy(cpy, c->expression, sizeof(cpy) - 1);
                        cpy[sizeof(cpy) - 1] = '\0';
                        char *tok = strtok(cpy, ",");
                        bool first_val = true;
                        while (tok) {
                            if (!first_val) aft_emit_text(emitter, " || ");
                            char *v = aft_trim(tok);
                            char *colon = strchr(v, ':');
                            if (colon) {
                                *colon = '\0';
                                aft_emit_text(emitter,
                                              "(_aft_sel >= (%s) && _aft_sel <= (%s))",
                                              aft_trim(v), aft_trim(colon + 1));
                            } else {
                                aft_emit_text(emitter, "_aft_sel == (");
                                fortran_emit_expr(emitter, v, syms, all_units);
                                aft_emit_text(emitter, ")");
                            }
                            first_val = false;
                            tok = strtok(NULL, ",");
                        }
                        aft_emit_text(emitter, ") {\n");
                    }
                    first = false;
                    emitter->indent++;
                    fortran_emit_nodes(emitter, c->body, cpp_output, unit,
                                       all_units);
                    emitter->indent--;
                    aft_emit_indent(emitter);
                    aft_emit_text(emitter, "}\n");
                }
                emitter->indent--;
                aft_emit_indent(emitter);
                aft_emit_text(emitter, "}\n");
                break;
            }
            case FT_CASE:
                break;
            case FT_DO: {
                int dir = 0;
                const FortranSymbol *vsym =
                    fortran_sym_find(syms, node->variable);
                const char *vname = vsym ? vsym->name : node->variable;
                aft_emit_indent(emitter);
                aft_emit_text(emitter, "for (%s = ", vname);
                fortran_emit_expr(emitter, node->expression, syms, all_units);
                aft_emit_text(emitter, "; ");
                if (fortran_step_direction(node->step, &dir)) {
                    aft_emit_text(emitter, "%s %s (", vname,
                                  dir < 0 ? ">=" : "<=");
                    fortran_emit_expr(emitter, node->limit, syms, all_units);
                    aft_emit_text(emitter, ")");
                } else {
                    aft_emit_text(emitter, "((");
                    fortran_emit_expr(emitter, node->step, syms, all_units);
                    aft_emit_text(emitter, ") >= 0 ? (%s <= (", vname);
                    fortran_emit_expr(emitter, node->limit, syms, all_units);
                    aft_emit_text(emitter, ")) : (%s >= (", vname);
                    fortran_emit_expr(emitter, node->limit, syms, all_units);
                    aft_emit_text(emitter, ")))");
                }
                aft_emit_text(emitter, "; %s += ", vname);
                fortran_emit_expr(emitter, node->step, syms, all_units);
                aft_emit_text(emitter, ") {\n");
                emitter->indent++;
                fortran_emit_nodes(emitter, node->body, cpp_output, unit,
                                   all_units);
                emitter->indent--;
                aft_emit_indent(emitter);
                aft_emit_text(emitter, "}\n");
                break;
            }
            case FT_WHILE:
                aft_emit_indent(emitter);
                aft_emit_text(emitter, "while (");
                fortran_emit_expr(emitter, node->expression, syms, all_units);
                aft_emit_text(emitter, ") {\n");
                emitter->indent++;
                fortran_emit_nodes(emitter, node->body, cpp_output, unit,
                                   all_units);
                emitter->indent--;
                aft_emit_indent(emitter);
                aft_emit_text(emitter, "}\n");
                break;
            case FT_EXIT:
                aft_emit_indent(emitter);
                aft_emit_text(emitter, "break;\n");
                break;
            case FT_CYCLE:
                aft_emit_indent(emitter);
                aft_emit_text(emitter, "continue;\n");
                break;
            case FT_STOP:
                aft_emit_indent(emitter);
                aft_emit_text(emitter,
                              unit->kind == FT_UNIT_PROGRAM ? "return 0;\n"
                                                            : "exit(0);\n");
                break;
            case FT_RETURN:
                aft_emit_indent(emitter);
                if (unit->kind == FT_UNIT_FUNCTION) {
                    const FortranSymbol *rsym =
                        fortran_sym_find(syms, unit->result_name);
                    aft_emit_text(emitter, "return %s;\n",
                                  rsym ? rsym->name : unit->result_name);
                } else {
                    aft_emit_text(emitter, "return;\n");
                }
                break;
            case FT_GOTO:
                aft_emit_indent(emitter);
                aft_emit_text(emitter, "goto _aft_lbl_%d;\n",
                              node->target_label);
                break;
            case FT_COMPUTED_GOTO: {
                aft_emit_indent(emitter);
                aft_emit_text(emitter, "switch ((int)(");
                fortran_emit_expr(emitter, node->expression, syms, all_units);
                aft_emit_text(emitter, ")) {\n");
                char cpy[512];
                strncpy(cpy, node->names, sizeof(cpy) - 1);
                cpy[sizeof(cpy) - 1] = '\0';
                char *tok = strtok(cpy, ",");
                int idx = 1;
                while (tok) {
                    aft_emit_indent(emitter);
                    aft_emit_text(emitter,
                                  "    case %d: goto _aft_lbl_%d; break;\n",
                                  idx++, atoi(aft_trim(tok)));
                    tok = strtok(NULL, ",");
                }
                aft_emit_indent(emitter);
                aft_emit_text(emitter, "}\n");
                break;
            }
            case FT_ARITH_IF: {
                int l1 = 0, l2 = 0, l3 = 0;
                sscanf(node->names, "%d , %d , %d", &l1, &l2, &l3);
                aft_emit_indent(emitter);
                aft_emit_text(emitter, "{ double _aft_aif = (double)(");
                fortran_emit_expr(emitter, node->expression, syms, all_units);
                aft_emit_text(
                    emitter,
                    "); if (_aft_aif < 0) goto _aft_lbl_%d; "
                    "else if (_aft_aif == 0) goto _aft_lbl_%d; "
                    "else goto _aft_lbl_%d; }\n",
                    l1, l2, l3);
                break;
            }
            case FT_FORMAT:
            case FT_USE:
            case FT_TYPE_DEF:
            case FT_CONTINUE:
                break;
            case FT_ALLOCATE: {
                char copy[512];
                strncpy(copy, node->expression, sizeof(copy) - 1);
                copy[sizeof(copy) - 1] = '\0';
                char *open = strchr(copy, '(');
                char *close = open ? strrchr(open + 1, ')') : NULL;
                if (open && close) {
                    *open = '\0';
                    *close = '\0';
                    const char *vname = aft_trim(copy);
                    const FortranSymbol *sym = fortran_sym_find(syms, vname);
                    const char *ctype =
                        sym ? (sym->type == FT_TYPE_DERIVED
                                   ? sym->derived_type
                                   : fortran_ctype(sym->type))
                            : "int";
                    char *spec = aft_trim(open + 1);
                    char *colon = strchr(spec, ':');
                    const char *lb = "1";
                    const char *ub = spec;
                    if (colon) {
                        *colon = '\0';
                        lb = aft_trim(spec);
                        ub = aft_trim(colon + 1);
                    }
                    aft_emit_indent(emitter);
                    aft_emit_text(emitter, "%s_lb_0 = (int)(",
                                  sym ? sym->name : vname);
                    fortran_emit_expr(emitter, lb, syms, all_units);
                    aft_emit_text(emitter, "); %s_ub_0 = (int)(",
                                  sym ? sym->name : vname);
                    fortran_emit_expr(emitter, ub, syms, all_units);
                    aft_emit_text(
                        emitter,
                        "); %s = (%s *)aft_fortran_alloc((size_t)(%s_ub_0 - (%s_lb_0 == 1 "
                        "? 0 : %s_lb_0) + 1), sizeof(%s), %d);\n",
                        sym ? sym->name : vname, ctype,
                        sym ? sym->name : vname, sym ? sym->name : vname,
                        sym ? sym->name : vname, ctype, node->line);
                }
                break;
            }
            case FT_DEALLOCATE: {
                const FortranSymbol *sym =
                    fortran_sym_find(syms, aft_trim(node->names));
                const char *vname = sym ? sym->name : aft_trim(node->names);
                aft_emit_indent(emitter);
                aft_emit_text(emitter, "free(%s); %s = NULL;\n", vname, vname);
                break;
            }
        }
    }
}

static void fortran_emit_signature(Emitter *emitter, const FortranUnit *unit,
                                   bool is_static) {
    const char *vis = is_static ? "static " : "";
    if (unit->kind == FT_UNIT_SUBROUTINE) {
        aft_emit_text(emitter, "%svoid %s(", vis, unit->name);
    } else {
        const FortranSymbol *rsym =
            fortran_sym_find(&unit->syms, unit->result_name);
        FortranType rtype = rsym ? rsym->type : unit->return_type;
        aft_emit_text(emitter, "%s%s %s(", vis, fortran_ctype(rtype),
                      unit->name);
    }
    if (unit->param_count == 0) {
        aft_emit_text(emitter, "void");
    } else {
        for (int i = 0; i < unit->param_count; i++) {
            if (i > 0) aft_emit_text(emitter, ", ");
            const FortranSymbol *psym =
                fortran_sym_find(&unit->syms, unit->params[i]);
            FortranType pt = psym ? psym->type : FT_TYPE_REAL;
            const char *pname = psym ? psym->name : unit->params[i];
            if (psym && (psym->dims > 0 || psym->type == FT_TYPE_CHAR ||
                         psym->is_ptr)) {
                aft_emit_text(emitter, "%s *%s", fortran_ctype(pt), pname);
            } else {
                aft_emit_text(emitter, "%s %s", fortran_ctype(pt), pname);
            }
        }
    }
    aft_emit_text(emitter, ")");
}

bool aft_transpile_fortran_ex(const char *source, bool cpp_output,
                              char *output, size_t output_size,
                              char *diagnostic, size_t diagnostic_size,
                              AftTranslationMetadata *meta) {
    if (!aft_validate_api_buffers(source, output, output_size, diagnostic,
                                  diagnostic_size, meta))
        return false;

    FortranUnit *units = NULL;
    bool fixed = false;
    AftDiagnostics semantics;
    if (!fortran_parse_and_validate(source, &units, &fixed, &semantics)) {
        int err_col = semantics.items[0].source_column > 0
                          ? semantics.items[0].source_column : 1;
        snprintf(diagnostic, diagnostic_size, "Line %d, column %d: %s",
                 semantics.items[0].source_line, err_col,
                 semantics.items[0].message);
        aft_meta_mark(meta, semantics.items[0].source_line, err_col,
                      AFT_CONFIDENCE_MANUAL);
        free_fortran_units(units);
        return false;
    }

    Emitter emitter;
    aft_emit_init(&emitter, output, output_size, cpp_output, meta);
    aft_emit_text(&emitter, "// Transpiled by AFT from FORTRAN%s\n",
                  fixed ? " (fixed-form)" : "");
    aft_emit_text(
        &emitter,
        cpp_output
            ? "#ifndef _CRT_SECURE_NO_WARNINGS\n#define _CRT_SECURE_NO_WARNINGS\n#endif\n"
              "#include <cmath>\n#include <complex>\n#include <iostream>\n"
              "#include <stdio.h>\n#include <stdlib.h>\n#include <string.h>\n\n"
              "typedef std::complex<double> aft_ftn_complex;\n"
              "static aft_ftn_complex aft_fortran_cmplx(double r, double i) { return aft_ftn_complex(r, i); }\n"
              "static double aft_fortran_creal(aft_ftn_complex z) { return std::real(z); }\n"
              "static double aft_fortran_aimag(aft_ftn_complex z) { return std::imag(z); }\n"
              "static aft_ftn_complex aft_fortran_conjg(aft_ftn_complex z) { return std::conj(z); }\n"
              "static double aft_fortran_cabs(aft_ftn_complex z) { return std::abs(z); }\n\n"
            : "#ifndef _CRT_SECURE_NO_WARNINGS\n#define _CRT_SECURE_NO_WARNINGS\n#endif\n"
              "#include <math.h>\n#include <stdio.h>\n"
              "#include <stdlib.h>\n#include <string.h>\n\n"
              "typedef double _Complex aft_ftn_complex;\n"
              "static aft_ftn_complex aft_fortran_cmplx(double r, double i) { union { aft_ftn_complex c; double v[2]; } u; u.v[0] = r; u.v[1] = i; return u.c; }\n"
              "static double aft_fortran_creal(aft_ftn_complex z) { union { aft_ftn_complex c; double v[2]; } u; u.c = z; return u.v[0]; }\n"
              "static double aft_fortran_aimag(aft_ftn_complex z) { union { aft_ftn_complex c; double v[2]; } u; u.c = z; return u.v[1]; }\n"
              "static aft_ftn_complex aft_fortran_conjg(aft_ftn_complex z) { return aft_fortran_cmplx(aft_fortran_creal(z), -aft_fortran_aimag(z)); }\n"
              "static double aft_fortran_cabs(aft_ftn_complex z) { double r = aft_fortran_creal(z), i = aft_fortran_aimag(z); return sqrt(r * r + i * i); }\n\n");
    aft_emit_lines(&emitter, fortran_runtime_prelude,
                   sizeof(fortran_runtime_prelude) / sizeof(fortran_runtime_prelude[0]));

    bool has_program = false;
    for (FortranUnit *u = units; u; u = u->next) {
        if (u->kind == FT_UNIT_PROGRAM) has_program = true;
    }
    for (FortranUnit *u = units; u; u = u->next) {
        for (FortranNode *n = u->body; n; n = n->next) {
            if (n->kind == FT_TYPE_DEF) {
                aft_emit_text(&emitter, "typedef struct {\n");
                emitter.indent++;
                fortran_emit_nodes(&emitter, n->body, cpp_output, u, units);
                emitter.indent--;
                aft_emit_text(&emitter, "} %s;\n\n", n->names);
            }
        }
    }
    for (FortranUnit *u = units; u; u = u->next) {
        if (u->kind == FT_UNIT_MODULE) {
            fortran_emit_nodes(&emitter, u->body, cpp_output, u, units);
        }
    }
    {
        char emitted_ext[64][128];
        int ext_count = 0;
        for (FortranUnit *u = units; u; u = u->next) {
            for (FortranNode *n = u->body; n; n = n->next) {
                if (n->kind != FT_CALL) continue;
                char call_copy[512];
                strncpy(call_copy, n->expression, sizeof(call_copy) - 1);
                call_copy[sizeof(call_copy) - 1] = '\0';
                char *open = strchr(call_copy, '(');
                if (open) *open = '\0';
                const char *cname = aft_trim(call_copy);
                if (fortran_unit_find(units, cname)) continue;
                bool dup = false;
                for (int e = 0; e < ext_count; e++)
                    if (_stricmp(emitted_ext[e], cname) == 0) dup = true;
                if (dup || ext_count >= 64) continue;
                strncpy(emitted_ext[ext_count++], cname, 127);
                aft_emit_text(&emitter, "extern void %s(", cname);
                if (open) {
                    char *close = strrchr(open + 1, ')');
                    if (close) {
                        char args[8][512];
                        const char *dummy = NULL;
                        int nargs = expr_split_args(open + 1, args, &dummy);
                        if (nargs == 0) aft_emit_text(&emitter, "void");
                        for (int i = 0; i < nargs; i++) {
                            if (i > 0) aft_emit_text(&emitter, ", ");
                            const FortranSymbol *asym =
                                fortran_sym_find(&u->syms, aft_trim(args[i]));
                            if (asym)
                                aft_emit_text(&emitter, "%s *",
                                              fortran_ctype(asym->type));
                            else if (args[i][0] == '\'' || args[i][0] == '"')
                                aft_emit_text(&emitter, "const char *");
                            else if (strchr(args[i], '.'))
                                aft_emit_text(&emitter, "double");
                            else
                                aft_emit_text(&emitter, "int");
                        }
                    } else {
                        aft_emit_text(&emitter, "void");
                    }
                } else {
                    aft_emit_text(&emitter, "void");
                }
                aft_emit_text(&emitter, ");\n");
            }
        }
    }
    for (FortranUnit *u = units; u; u = u->next) {
        if (u->kind != FT_UNIT_PROGRAM && u->kind != FT_UNIT_MODULE) {
            fortran_emit_signature(&emitter, u, has_program);
            aft_emit_text(&emitter, ";\n");
        }
    }
    aft_emit_text(&emitter, "\n");

    for (FortranUnit *u = units; u; u = u->next) {
        if (u->kind == FT_UNIT_MODULE) continue;
        if (u->kind == FT_UNIT_PROGRAM) {
            aft_emit_text(&emitter, "int main(void) {\n");
            emitter.indent++;
            fortran_emit_nodes(&emitter, u->body, cpp_output, u, units);
            aft_emit_indent(&emitter);
            aft_emit_text(&emitter, "return 0;\n");
            emitter.indent--;
            aft_emit_text(&emitter, "}\n\n");
        } else {
            fortran_emit_signature(&emitter, u, has_program);
            aft_emit_text(&emitter, " {\n");
            emitter.indent++;
            if (u->kind == FT_UNIT_FUNCTION) {
                const FortranSymbol *rsym =
                    fortran_sym_find(&u->syms, u->result_name);
                if (!rsym) {
                    aft_emit_indent(&emitter);
                    aft_emit_text(
                        &emitter, "%s %s;\n",
                        fortran_ctype(u->return_type), u->result_name);
                }
            }
            fortran_emit_nodes(&emitter, u->body, cpp_output, u, units);
            if (u->kind == FT_UNIT_FUNCTION) {
                const FortranSymbol *rsym =
                    fortran_sym_find(&u->syms, u->result_name);
                aft_emit_indent(&emitter);
                aft_emit_text(&emitter, "return %s;\n",
                              rsym ? rsym->name : u->result_name);
            }
            emitter.indent--;
            aft_emit_text(&emitter, "}\n\n");
        }
    }

    if (emitter.overflow || emitter.length >= output_size) {
        snprintf(diagnostic, diagnostic_size,
                 "Generated FORTRAN C exceeds output buffer");
        aft_meta_mark(meta, 1, 1, AFT_CONFIDENCE_MANUAL);
        free_fortran_units(units);
        return false;
    }
    free_fortran_units(units);
    return true;
}

bool aft_transpile_fortran(const char *source, bool cpp_output,
                           char *output, size_t output_size,
                           char *diagnostic, size_t diagnostic_size) {
    return aft_transpile_fortran_ex(source, cpp_output, output, output_size,
                                    diagnostic, diagnostic_size, NULL);
}

void aft_collect_fortran_diagnostics(const char *source,
                                     AftDiagnostics *diagnostics) {
    fortran_parse_and_validate(source, NULL, NULL, diagnostics);
}
