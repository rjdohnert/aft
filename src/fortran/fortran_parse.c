#define _CRT_SECURE_NO_WARNINGS
#include "fortran_internal.h"

FortranNode *fortran_node(FortranKind kind, int line) {
    FortranNode *node = calloc(1, sizeof(*node));
    if (node) {
        node->kind = kind;
        node->line = line;
    }
    return node;
}

void free_fortran_nodes(FortranNode *node) {
    while (node) {
        FortranNode *next = node->next;
        free_fortran_nodes(node->body);
        free_fortran_nodes(node->else_body);
        free(node);
        node = next;
    }
}

void free_fortran_units(FortranUnit *unit) {
    while (unit) {
        FortranUnit *next = unit->next;
        free_fortran_nodes(unit->body);
        free(unit);
        unit = next;
    }
}

bool fortran_copy_checked(char *dst, size_t dst_size, const char *src,
                                 int line, char *diagnostic,
                                 size_t diagnostic_size) {
    size_t len = strlen(src);
    if (len >= dst_size) {
        aft_format_error(diagnostic, diagnostic_size, line,
                         "FORTRAN construct exceeds bounded buffer");
        return false;
    }
    memcpy(dst, src, len + 1);
    return true;
}

const FortranSymbol *fortran_sym_find(const FortranSymTable *syms,
                                             const char *name) {
    if (!syms || !name) return NULL;
    for (int i = 0; i < syms->count; i++) {
        if (_stricmp(syms->items[i].name, name) == 0) return &syms->items[i];
    }
    return NULL;
}

const FortranUnit *fortran_unit_find(const FortranUnit *units,
                                            const char *name) {
    for (const FortranUnit *u = units; u; u = u->next) {
        if (_stricmp(u->name, name) == 0) return u;
    }
    return NULL;
}

const char *fortran_ctype(FortranType type) {
    switch (type) {
        case FT_TYPE_INT: return "int";
        case FT_TYPE_INT64: return "long long";
        case FT_TYPE_LOGICAL: return "int";
        case FT_TYPE_CHAR: return "char";
        case FT_TYPE_COMPLEX: return "aft_ftn_complex";
        case FT_TYPE_REAL: return "float";
        case FT_TYPE_DOUBLE:
        default:
            return "double";
    }
}

FortranType fortran_parse_type(const char *type_name, int kind_bytes) {
    if (_stricmp(type_name, "INTEGER") == 0)
        return kind_bytes == 8 ? FT_TYPE_INT64 : FT_TYPE_INT;
    if (_stricmp(type_name, "LOGICAL") == 0) return FT_TYPE_LOGICAL;
    if (_stricmp(type_name, "CHARACTER") == 0) return FT_TYPE_CHAR;
    if (_stricmp(type_name, "DOUBLE PRECISION") == 0) return FT_TYPE_DOUBLE;
    if (_stricmp(type_name, "COMPLEX") == 0 ||
        _stricmp(type_name, "DOUBLE COMPLEX") == 0)
        return FT_TYPE_COMPLEX;
    if (_stricmp(type_name, "TYPE") == 0) return FT_TYPE_DERIVED;
    if (_stricmp(type_name, "REAL") == 0)
        return kind_bytes == 8 ? FT_TYPE_DOUBLE : FT_TYPE_REAL;
    return FT_TYPE_REAL;
}

bool fortran_sym_add(FortranSymTable *syms, const FortranSymbol *sym) {
    if (!syms || !sym || !sym->name[0]) return false;
    if (fortran_sym_find(syms, sym->name)) return false;
    if (syms->count >= 512) return true;
    syms->items[syms->count++] = *sym;
    return true;
}

bool fortran_starts_with_kw(const char *text, const char *kw) {
    size_t len = strlen(kw);
    if (_strnicmp(text, kw, len) != 0) return false;
    char next = text[len];
    return next == '\0' || isspace((unsigned char)next) || next == '(' ||
           next == ':' || next == '*';
}

char *fortran_find_matching_paren(char *open_paren) {
    int depth = 0;
    bool quoted = false;
    char q = 0;
    for (char *p = open_paren; *p; p++) {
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
                depth--;
                if (depth == 0) return p;
            }
        }
    }
    return NULL;
}

char *fortran_source(char *line, bool *fixed, bool *is_fixed_cont,
                            int *out_label) {
    *is_fixed_cont = false;
    *out_label = 0;
    size_t raw_len = strlen(line);
    while (raw_len > 0 &&
           (line[raw_len - 1] == '\r' || line[raw_len - 1] == '\n')) {
        line[--raw_len] = '\0';
    }
    if (raw_len == 0) return NULL;

    if (line[0] == '*' || line[0] == '!' ||
        ((line[0] == 'C' || line[0] == 'c') &&
         !isalpha((unsigned char)line[1])))
        return NULL;

    char *body = line;
    if (raw_len >= 7) {
        bool cols_1_to_5_valid = true;
        bool has_digit = false;
        for (int i = 0; i < 5; i++) {
            if (isdigit((unsigned char)line[i])) {
                has_digit = true;
            } else if (line[i] != ' ') {
                cols_1_to_5_valid = false;
                break;
            }
        }
        if (cols_1_to_5_valid) {
            char col6 = line[5];
            if (has_digit && (col6 == ' ' || col6 == '0')) {
                *fixed = true;
                char lbl_buf[6] = {0};
                memcpy(lbl_buf, line, 5);
                *out_label = atoi(lbl_buf);
                body = line + 6;
            } else if (!has_digit && col6 != ' ' && col6 != '0') {
                *fixed = true;
                *is_fixed_cont = true;
                body = line + 6;
            }
        }
    }

    char *clean = aft_trim(body);
    if (!*clean || *clean == '!') return NULL;

    bool quoted = false;
    char quote_char = 0;
    for (char *comment = clean; *comment; comment++) {
        if ((*comment == '\'' || *comment == '"') &&
            (!quoted || *comment == quote_char)) {
            if (!quoted) {
                quoted = true;
                quote_char = *comment;
            } else {
                quoted = false;
            }
        } else if (*comment == '!' && !quoted) {
            *comment = '\0';
            break;
        }
    }
    clean = aft_trim(clean);
    if (!*clean) return NULL;

    if (*out_label == 0 && isdigit((unsigned char)clean[0])) {
        char *p = clean;
        while (isdigit((unsigned char)*p)) p++;
        if (isspace((unsigned char)*p)) {
            *out_label = atoi(clean);
            clean = aft_trim(p);
        }
    }
    return *clean ? clean : NULL;
}

bool fortran_preprocess_into(const char *source, FortranLine *lines,
                                    int *count, bool *fixed, int depth,
                                    char *diagnostic, size_t diagnostic_size) {
    char *copy = aft_strdup(source);
    if (!copy) {
        aft_format_error(diagnostic, diagnostic_size, 1,
                         "Out of memory reading FORTRAN.");
        return false;
    }

    char *cursor = copy;
    char continued[2048] = {0};
    bool has_cont = false;
    int cont_line = 1;
    int cont_label = 0;
    int line_no = 1;

    while (*cursor) {
        char *end = strchr(cursor, '\n');
        if (end) *end = '\0';
        bool is_fixed_cont = false;
        int lbl = 0;
        char *clean = fortran_source(cursor, fixed, &is_fixed_cont, &lbl);
        if (clean && *clean) {
            if (!has_cont && fortran_starts_with_kw(clean, "INCLUDE")) {
                char *p = aft_trim(clean + 7);
                if (*p == '\'' || *p == '"') {
                    char q = *p++;
                    char *close = strchr(p, q);
                    if (close) *close = '\0';
                    if (depth >= 4) {
                        aft_format_error(diagnostic, diagnostic_size, line_no,
                                         "FORTRAN INCLUDE nesting exceeds 4");
                        free(copy);
                        return false;
                    }
                    FILE *inc = fopen(p, "rb");
                    if (!inc) {
                        aft_format_error(diagnostic, diagnostic_size, line_no,
                                         "Cannot open FORTRAN INCLUDE file");
                        free(copy);
                        return false;
                    }
                    fseek(inc, 0, SEEK_END);
                    long sz = ftell(inc);
                    fseek(inc, 0, SEEK_SET);
                    char *inc_buf = sz >= 0 ? malloc((size_t)sz + 1) : NULL;
                    if (!inc_buf) {
                        fclose(inc);
                        free(copy);
                        aft_format_error(diagnostic, diagnostic_size, line_no,
                                         "Out of memory reading INCLUDE file");
                        return false;
                    }
                    size_t nread = fread(inc_buf, 1, (size_t)sz, inc);
                    inc_buf[nread] = '\0';
                    fclose(inc);
                    bool ok = fortran_preprocess_into(
                        inc_buf, lines, count, fixed, depth + 1, diagnostic,
                        diagnostic_size);
                    free(inc_buf);
                    if (!ok) {
                        free(copy);
                        return false;
                    }
                    if (!end) break;
                    cursor = end + 1;
                    line_no++;
                    continue;
                }
            }
            if (is_fixed_cont && *count > 0 && !has_cont) {
                size_t prev_len = strlen(lines[*count - 1].text);
                size_t add_len = strlen(clean);
                char *merged = malloc(prev_len + add_len + 2);
                if (merged) {
                    memcpy(merged, lines[*count - 1].text, prev_len);
                    merged[prev_len] = ' ';
                    memcpy(merged + prev_len + 1, clean, add_len + 1);
                    free(lines[*count - 1].text);
                    lines[*count - 1].text = merged;
                }
            } else {
                if (has_cont && clean[0] == '&') clean = aft_trim(clean + 1);
                size_t len = strlen(clean);
                if (len > 0 && clean[len - 1] == '&') {
                    clean[len - 1] = '\0';
                    char *part = aft_trim(clean);
                    if (!has_cont) {
                        cont_line = line_no;
                        cont_label = lbl;
                    }
                    if (strlen(continued) + strlen(part) + 2 >=
                        sizeof(continued)) {
                        aft_format_error(diagnostic, diagnostic_size, line_no,
                                         "FORTRAN continued line exceeds "
                                         "bounded buffer");
                        free(copy);
                        return false;
                    }
                    strcat(continued, part);
                    strcat(continued, " ");
                    has_cont = true;
                } else if (has_cont) {
                    if (strlen(continued) + strlen(clean) + 1 >=
                        sizeof(continued)) {
                        aft_format_error(diagnostic, diagnostic_size, line_no,
                                         "FORTRAN continued line exceeds "
                                         "bounded buffer");
                        free(copy);
                        return false;
                    }
                    strcat(continued, clean);
                    if (*count >= 5000) {
                        aft_format_error(diagnostic, diagnostic_size, line_no,
                                         "FORTRAN source exceeds 5000 lines");
                        free(copy);
                        return false;
                    }
                    lines[*count].text = aft_strdup(continued);
                    lines[*count].line = cont_line;
                    lines[*count].label = cont_label;
                    (*count)++;
                    continued[0] = '\0';
                    has_cont = false;
                } else {
                    if (*count >= 5000) {
                        aft_format_error(diagnostic, diagnostic_size, line_no,
                                         "FORTRAN source exceeds 5000 lines");
                        free(copy);
                        return false;
                    }
                    lines[*count].text = aft_strdup(clean);
                    lines[*count].line = line_no;
                    lines[*count].label = lbl;
                    (*count)++;
                }
            }
        }
        if (!end) break;
        cursor = end + 1;
        line_no++;
    }
    if (has_cont) {
        if (*count >= 5000) {
            aft_format_error(diagnostic, diagnostic_size, cont_line,
                             "FORTRAN source exceeds 5000 lines");
            free(copy);
            return false;
        }
        lines[*count].text = aft_strdup(continued);
        lines[*count].line = cont_line;
        lines[*count].label = cont_label;
        (*count)++;
    }
    free(copy);
    return true;
}

bool fortran_preprocess_lines(const char *source,
                                     FortranLine **out_lines, int *out_count,
                                     bool *out_fixed, char *diagnostic,
                                     size_t diagnostic_size) {
    *out_lines = NULL;
    *out_count = 0;
    *out_fixed = false;

    FortranLine *lines = calloc(5000, sizeof(*lines));
    if (!lines) {
        aft_format_error(diagnostic, diagnostic_size, 1,
                         "Out of memory reading FORTRAN.");
        return false;
    }

    int count = 0;
    bool fixed = false;
    if (!fortran_preprocess_into(source, lines, &count, &fixed, 0, diagnostic,
                                 diagnostic_size)) {
        for (int i = 0; i < count; i++) free(lines[i].text);
        free(lines);
        return false;
    }

    *out_lines = lines;
    *out_count = count;
    *out_fixed = fixed;
    return true;
}

void fortran_free_lines(FortranLine *lines, int count) {
    if (!lines) return;
    for (int i = 0; i < count; i++) free(lines[i].text);
    free(lines);
}

/* --- Expression parser & emitter --- */


const char *fortran_unsupported_reason(const char *text) {
    if (fortran_starts_with_kw(text, "COMMON"))
        return "FORTRAN COMMON storage blocks require manual migration.";
    if (fortran_starts_with_kw(text, "EQUIVALENCE"))
        return "FORTRAN EQUIVALENCE aliasing requires manual migration.";
    if (fortran_starts_with_kw(text, "INTERFACE") ||
        fortran_starts_with_kw(text, "END INTERFACE"))
        return "FORTRAN INTERFACE blocks require manual migration.";
    return NULL;
}

bool fortran_parse_io_unit_stmt(char *text, int line, bool is_write,
                                       FortranNode **out_node,
                                       char *diagnostic,
                                       size_t diagnostic_size) {
    char *open = strchr(text, '(');
    char *close = open ? fortran_find_matching_paren(open) : NULL;
    if (!open || !close) return false;
    *close = '\0';
    char *rest = aft_trim(close + 1);
    char *ctrl = aft_trim(open + 1);

    FortranNode *node = fortran_node(is_write ? FT_PRINT : FT_READ, line);
    int depth = 0;
    bool quoted = false;
    char q = 0;
    char *start = ctrl;
    int pos = 0;
    for (char *p = ctrl; ; p++) {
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
            char *part = aft_trim(start);
            char *eq = strchr(part, '=');
            if (eq) {
                *eq = '\0';
                char *k = aft_trim(part);
                char *v = aft_trim(eq + 1);
                if (_stricmp(k, "UNIT") == 0) {
                    if (strcmp(v, "*") != 0)
                        fortran_copy_checked(node->unit_expr,
                                             sizeof(node->unit_expr), v, line,
                                             diagnostic, diagnostic_size);
                } else if (_stricmp(k, "FMT") == 0) {
                    if (v[0] == '\'' || v[0] == '"') {
                        v++;
                        size_t vl = strlen(v);
                        if (vl > 0 && (v[vl - 1] == '\'' || v[vl - 1] == '"'))
                            v[vl - 1] = '\0';
                        fortran_copy_checked(node->format, sizeof(node->format),
                                             v, line, diagnostic,
                                             diagnostic_size);
                    }
                } else if (_stricmp(k, "IOSTAT") == 0) {
                    fortran_copy_checked(node->iostat_var,
                                         sizeof(node->iostat_var), v, line,
                                         diagnostic, diagnostic_size);
                } else if (_stricmp(k, "END") == 0) {
                    fortran_copy_checked(node->end_label,
                                         sizeof(node->end_label), v, line,
                                         diagnostic, diagnostic_size);
                }
            } else if (pos == 0) {
                if (strcmp(part, "*") != 0)
                    fortran_copy_checked(node->unit_expr,
                                         sizeof(node->unit_expr), part, line,
                                         diagnostic, diagnostic_size);
            } else if (pos == 1) {
                if (part[0] == '\'' || part[0] == '"') {
                    part++;
                    size_t pl = strlen(part);
                    if (pl > 0 &&
                        (part[pl - 1] == '\'' || part[pl - 1] == '"'))
                        part[pl - 1] = '\0';
                    fortran_copy_checked(node->format, sizeof(node->format),
                                         part, line, diagnostic,
                                         diagnostic_size);
                } else if (isdigit((unsigned char)part[0])) {
                    node->target_label = atoi(part);
                }
            }
            pos++;
            if (saved == '\0') break;
            start = p + 1;
        }
    }
    if (diagnostic[0]) {
        free_fortran_nodes(node);
        return true;
    }
    if (!fortran_copy_checked(node->expression, sizeof(node->expression), rest,
                              line, diagnostic, diagnostic_size)) {
        free_fortran_nodes(node);
        return true;
    }
    *out_node = node;
    return true;
}

FortranNode *parse_fortran_statement(char *text, int line, int label,
                                            char *diagnostic,
                                            size_t diagnostic_size) {
    while (*text == ' ' || *text == '\t') text++;
    if (!*text) return NULL;

    const char *unsupported = fortran_unsupported_reason(text);
    if (unsupported) {
        aft_format_error(diagnostic, diagnostic_size, line, unsupported);
        return NULL;
    }

    if (_stricmp(text, "CONTINUE") == 0) {
        FortranNode *node = fortran_node(FT_CONTINUE, line);
        node->label = label;
        return node;
    }
    if (_stricmp(text, "EXIT") == 0) {
        FortranNode *node = fortran_node(FT_EXIT, line);
        node->label = label;
        return node;
    }
    if (_stricmp(text, "CYCLE") == 0) {
        FortranNode *node = fortran_node(FT_CYCLE, line);
        node->label = label;
        return node;
    }
    if (fortran_starts_with_kw(text, "STOP")) {
        FortranNode *node = fortran_node(FT_STOP, line);
        node->label = label;
        return node;
    }
    if (_stricmp(text, "RETURN") == 0) {
        FortranNode *node = fortran_node(FT_RETURN, line);
        node->label = label;
        return node;
    }
    if (fortran_starts_with_kw(text, "FORMAT")) {
        char *open = strchr(text, '(');
        char *close = open ? fortran_find_matching_paren(open) : NULL;
        if (!open || !close || label <= 0) {
            aft_format_error(diagnostic, diagnostic_size, line,
                             "FORMAT requires a line label and (...)");
            return NULL;
        }
        *close = '\0';
        FortranNode *node = fortran_node(FT_FORMAT, line);
        node->label = label;
        if (!fortran_copy_checked(node->format, sizeof(node->format),
                                  aft_trim(open + 1), line, diagnostic,
                                  diagnostic_size)) {
            free_fortran_nodes(node);
            return NULL;
        }
        return node;
    }
    if (fortran_starts_with_kw(text, "GO TO") ||
        fortran_starts_with_kw(text, "GOTO")) {
        const char *p = _strnicmp(text, "GO TO", 5) == 0 ? text + 5 : text + 4;
        while (*p && isspace((unsigned char)*p)) p++;
        if (*p == '(') {
            char *open = (char *)p;
            char *close = fortran_find_matching_paren(open);
            char *comma = close ? strchr(close + 1, ',') : NULL;
            if (!close || !comma) {
                aft_format_error(diagnostic, diagnostic_size, line,
                                 "computed GOTO requires (labels), index");
                return NULL;
            }
            *close = '\0';
            FortranNode *node = fortran_node(FT_COMPUTED_GOTO, line);
            node->label = label;
            if (!fortran_copy_checked(node->names, sizeof(node->names),
                                      aft_trim(open + 1), line, diagnostic,
                                      diagnostic_size) ||
                !fortran_copy_checked(node->expression,
                                      sizeof(node->expression),
                                      aft_trim(comma + 1), line, diagnostic,
                                      diagnostic_size)) {
                free_fortran_nodes(node);
                return NULL;
            }
            return node;
        }
        FortranNode *node = fortran_node(FT_GOTO, line);
        node->label = label;
        node->target_label = atoi(p);
        if (node->target_label <= 0) {
            free_fortran_nodes(node);
            aft_format_error(diagnostic, diagnostic_size, line,
                             "GOTO requires a numeric label");
            return NULL;
        }
        return node;
    }

    if (fortran_starts_with_kw(text, "TYPE") && text[4] != '(') {
        char *rest = aft_trim(text + 4);
        char *colons = strstr(rest, "::");
        if (colons) rest = aft_trim(colons + 2);
        FortranNode *node = fortran_node(FT_TYPE_DEF, line);
        node->label = label;
        if (!fortran_copy_checked(node->names, sizeof(node->names), rest, line,
                                  diagnostic, diagnostic_size)) {
            free_fortran_nodes(node);
            return NULL;
        }
        return node;
    }
    if (fortran_starts_with_kw(text, "ALLOCATE")) {
        char *open = strchr(text, '(');
        char *close = open ? fortran_find_matching_paren(open) : NULL;
        if (!open || !close) {
            aft_format_error(diagnostic, diagnostic_size, line,
                             "ALLOCATE requires (var(size))");
            return NULL;
        }
        *close = '\0';
        FortranNode *node = fortran_node(FT_ALLOCATE, line);
        node->label = label;
        if (!fortran_copy_checked(node->expression, sizeof(node->expression),
                                  aft_trim(open + 1), line, diagnostic,
                                  diagnostic_size)) {
            free_fortran_nodes(node);
            return NULL;
        }
        return node;
    }
    if (fortran_starts_with_kw(text, "DEALLOCATE")) {
        char *open = strchr(text, '(');
        char *close = open ? fortran_find_matching_paren(open) : NULL;
        if (!open || !close) {
            aft_format_error(diagnostic, diagnostic_size, line,
                             "DEALLOCATE requires (var)");
            return NULL;
        }
        *close = '\0';
        FortranNode *node = fortran_node(FT_DEALLOCATE, line);
        node->label = label;
        if (!fortran_copy_checked(node->names, sizeof(node->names),
                                  aft_trim(open + 1), line, diagnostic,
                                  diagnostic_size)) {
            free_fortran_nodes(node);
            return NULL;
        }
        return node;
    }

    const char *types[] = {"DOUBLE PRECISION", "DOUBLE COMPLEX", "INTEGER",
                           "REAL", "COMPLEX", "LOGICAL", "CHARACTER", "TYPE"};
    for (size_t i = 0; i < sizeof(types) / sizeof(types[0]); i++) {
        size_t length = strlen(types[i]);
        if (_strnicmp(text, types[i], length) == 0 &&
            (isspace((unsigned char)text[length]) || text[length] == ':' ||
             text[length] == '(' || text[length] == '*' ||
             text[length] == ',')) {
            FortranNode *node = fortran_node(FT_DECL, line);
            node->label = label;
            strncpy(node->type, types[i], sizeof(node->type) - 1);
            char *rest = aft_trim(text + length);
            if (_stricmp(types[i], "TYPE") == 0) {
                if (*rest == '(') {
                    char *close = fortran_find_matching_paren(rest);
                    if (close) {
                        *close = '\0';
                        strncpy(node->derived_type, aft_trim(rest + 1),
                                sizeof(node->derived_type) - 1);
                        rest = aft_trim(close + 1);
                    }
                }
            } else if (_stricmp(types[i], "CHARACTER") == 0) {
                node->char_len = 1;
                if (*rest == '*') {
                    rest++;
                    node->char_len = atoi(rest);
                    while (isdigit((unsigned char)*rest)) rest++;
                    rest = aft_trim(rest);
                } else if (*rest == '(') {
                    char *close = fortran_find_matching_paren(rest);
                    if (close) {
                        *close = '\0';
                        char *spec = aft_trim(rest + 1);
                        char *eq = strchr(spec, '=');
                        node->char_len = atoi(eq ? eq + 1 : spec);
                        if (node->char_len <= 0) node->char_len = 1;
                        rest = aft_trim(close + 1);
                    }
                }
            } else if (*rest == '*') {
                rest++;
                node->kind_bytes = atoi(rest);
                while (isdigit((unsigned char)*rest)) rest++;
                rest = aft_trim(rest);
            } else if (*rest == '(') {
                char *close = fortran_find_matching_paren(rest);
                if (close) {
                    *close = '\0';
                    char *spec = aft_trim(rest + 1);
                    char *eq = strchr(spec, '=');
                    node->kind_bytes = atoi(eq ? eq + 1 : spec);
                    rest = aft_trim(close + 1);
                }
            }

            char *colons = strstr(rest, "::");
            if (colons) {
                *colons = '\0';
                char *attrs = rest;
                if (strstr(attrs, "PARAMETER") || strstr(attrs, "parameter"))
                    node->is_const_decl = true;
                if (strstr(attrs, "ALLOCATABLE") || strstr(attrs, "allocatable"))
                    node->is_allocatable = true;
                if (strstr(attrs, "INOUT") || strstr(attrs, "inout"))
                    node->intent = FT_INTENT_INOUT;
                else if (strstr(attrs, "OUT") || strstr(attrs, "out"))
                    node->intent = FT_INTENT_OUT;
                else if (strstr(attrs, "IN") || strstr(attrs, "in"))
                    node->intent = FT_INTENT_IN;
                rest = aft_trim(colons + 2);
            }
            if (!fortran_copy_checked(node->names, sizeof(node->names), rest,
                                      line, diagnostic, diagnostic_size)) {
                free_fortran_nodes(node);
                return NULL;
            }
            return node;
        }
    }

    if (fortran_starts_with_kw(text, "DATA")) {
        char *rest = aft_trim(text + 4);
        char *slash1 = strchr(rest, '/');
        char *slash2 = slash1 ? strchr(slash1 + 1, '/') : NULL;
        if (!slash1 || !slash2) {
            aft_format_error(diagnostic, diagnostic_size, line,
                             "DATA requires / value list /");
            return NULL;
        }
        *slash1 = '\0';
        *slash2 = '\0';
        FortranNode *node = fortran_node(FT_DATA, line);
        node->label = label;
        if (!fortran_copy_checked(node->names, sizeof(node->names),
                                  aft_trim(rest), line, diagnostic,
                                  diagnostic_size) ||
            !fortran_copy_checked(node->expression, sizeof(node->expression),
                                  aft_trim(slash1 + 1), line, diagnostic,
                                  diagnostic_size)) {
            free_fortran_nodes(node);
            return NULL;
        }
        return node;
    }

    if (fortran_starts_with_kw(text, "USE")) {
        FortranNode *node = fortran_node(FT_USE, line);
        node->label = label;
        if (!fortran_copy_checked(node->names, sizeof(node->names),
                                  aft_trim(text + 3), line, diagnostic,
                                  diagnostic_size)) {
            free_fortran_nodes(node);
            return NULL;
        }
        return node;
    }
    if (fortran_starts_with_kw(text, "CALL")) {
        FortranNode *node = fortran_node(FT_CALL, line);
        node->label = label;
        if (!fortran_copy_checked(node->expression, sizeof(node->expression),
                                  aft_trim(text + 4), line, diagnostic,
                                  diagnostic_size)) {
            free_fortran_nodes(node);
            return NULL;
        }
        return node;
    }

    if (fortran_starts_with_kw(text, "OPEN")) {
        char *open = strchr(text, '(');
        char *close = open ? fortran_find_matching_paren(open) : NULL;
        if (!open || !close) {
            aft_format_error(diagnostic, diagnostic_size, line,
                             "OPEN requires (...)");
            return NULL;
        }
        *close = '\0';
        FortranNode *node = fortran_node(FT_OPEN, line);
        node->label = label;
        strcpy(node->status, "UNKNOWN");
        char *ctrl = aft_trim(open + 1);
        int pos = 0;
        bool quoted = false;
        char q = 0;
        char *start = ctrl;
        for (char *p = ctrl; ; p++) {
            if ((*p == '\'' || *p == '"') && (!quoted || *p == q)) {
                if (!quoted) { quoted = true; q = *p; }
                else quoted = false;
            }
            if ((*p == ',' && !quoted) || *p == '\0') {
                char saved = *p;
                *p = '\0';
                char *part = aft_trim(start);
                char *eq = strchr(part, '=');
                if (eq) {
                    *eq = '\0';
                    char *k = aft_trim(part);
                    char *v = aft_trim(eq + 1);
                    if (_stricmp(k, "UNIT") == 0)
                        fortran_copy_checked(node->unit_expr,
                                             sizeof(node->unit_expr), v, line,
                                             diagnostic, diagnostic_size);
                    else if (_stricmp(k, "FILE") == 0)
                        fortran_copy_checked(node->expression,
                                             sizeof(node->expression), v, line,
                                             diagnostic, diagnostic_size);
                    else if (_stricmp(k, "STATUS") == 0)
                        fortran_copy_checked(node->status, sizeof(node->status),
                                             v, line, diagnostic,
                                             diagnostic_size);
                } else if (pos == 0) {
                    fortran_copy_checked(node->unit_expr,
                                         sizeof(node->unit_expr), part, line,
                                         diagnostic, diagnostic_size);
                }
                pos++;
                if (saved == '\0') break;
                start = p + 1;
            }
        }
        if (diagnostic[0] || !node->unit_expr[0] || !node->expression[0]) {
            if (!diagnostic[0])
                aft_format_error(diagnostic, diagnostic_size, line,
                                 "OPEN requires UNIT and FILE");
            free_fortran_nodes(node);
            return NULL;
        }
        return node;
    }

    if (fortran_starts_with_kw(text, "CLOSE")) {
        char *open = strchr(text, '(');
        char *close = open ? fortran_find_matching_paren(open) : NULL;
        if (!open || !close) {
            aft_format_error(diagnostic, diagnostic_size, line,
                             "CLOSE requires (unit)");
            return NULL;
        }
        *close = '\0';
        char *arg = aft_trim(open + 1);
        char *eq = strchr(arg, '=');
        if (eq) arg = aft_trim(eq + 1);
        FortranNode *node = fortran_node(FT_CLOSE, line);
        node->label = label;
        if (!fortran_copy_checked(node->unit_expr, sizeof(node->unit_expr), arg,
                                  line, diagnostic, diagnostic_size)) {
            free_fortran_nodes(node);
            return NULL;
        }
        return node;
    }

    if (_strnicmp(text, "WRITE", 5) == 0 &&
        (isspace((unsigned char)text[5]) || text[5] == '(')) {
        FortranNode *node = NULL;
        if (fortran_parse_io_unit_stmt(text, line, true, &node, diagnostic,
                                       diagnostic_size)) {
            if (node) node->label = label;
            return node;
        }
    }
    if (_strnicmp(text, "READ", 4) == 0 &&
        (isspace((unsigned char)text[4]) || text[4] == '(')) {
        if (strchr(text, '(')) {
            FortranNode *node = NULL;
            if (fortran_parse_io_unit_stmt(text, line, false, &node, diagnostic,
                                           diagnostic_size)) {
                if (node) node->label = label;
                return node;
            }
        }
    }

    if (_strnicmp(text, "PRINT ", 6) == 0 &&
        (text[6] == '\'' || text[6] == '"')) {
        char quote = text[6];
        char *close = strchr(text + 7, quote);
        char *comma = close ? strchr(close + 1, ',') : NULL;
        if (!close || !comma) {
            aft_format_error(diagnostic, diagnostic_size, line,
                             "formatted PRINT requires a format and value list");
            return NULL;
        }
        *close = '\0';
        FortranNode *node = fortran_node(FT_PRINT, line);
        node->label = label;
        if (!fortran_copy_checked(node->format, sizeof(node->format),
                                  text + 7, line, diagnostic,
                                  diagnostic_size) ||
            !fortran_copy_checked(node->expression, sizeof(node->expression),
                                  aft_trim(comma + 1), line, diagnostic,
                                  diagnostic_size)) {
            free_fortran_nodes(node);
            return NULL;
        }
        return node;
    }
    if (_strnicmp(text, "PRINT *,", 8) == 0) {
        FortranNode *node = fortran_node(FT_PRINT, line);
        node->label = label;
        if (!fortran_copy_checked(node->expression, sizeof(node->expression),
                                  aft_trim(text + 8), line, diagnostic,
                                  diagnostic_size)) {
            free_fortran_nodes(node);
            return NULL;
        }
        return node;
    }
    if (_strnicmp(text, "PRINT ", 6) == 0 &&
        isdigit((unsigned char)aft_trim(text + 6)[0])) {
        char *p = aft_trim(text + 6);
        int fmt_lbl = atoi(p);
        char *comma = strchr(p, ',');
        FortranNode *node = fortran_node(FT_PRINT, line);
        node->label = label;
        node->target_label = fmt_lbl;
        if (comma &&
            !fortran_copy_checked(node->expression, sizeof(node->expression),
                                  aft_trim(comma + 1), line, diagnostic,
                                  diagnostic_size)) {
            free_fortran_nodes(node);
            return NULL;
        }
        return node;
    }
    if (_strnicmp(text, "READ *,", 7) == 0) {
        FortranNode *node = fortran_node(FT_READ, line);
        node->label = label;
        if (!fortran_copy_checked(node->expression, sizeof(node->expression),
                                  aft_trim(text + 7), line, diagnostic,
                                  diagnostic_size)) {
            free_fortran_nodes(node);
            return NULL;
        }
        return node;
    }

    if (_strnicmp(text, "IF (", 4) == 0 || _strnicmp(text, "IF(", 3) == 0) {
        char *open = strchr(text, '(');
        char *condition_end = open ? fortran_find_matching_paren(open) : NULL;
        if (!condition_end) {
            aft_format_error(diagnostic, diagnostic_size, line,
                             "IF requires closing ')'");
            return NULL;
        }
        *condition_end = '\0';
        char *after = aft_trim(condition_end + 1);
        FortranNode *node = fortran_node(FT_IF, line);
        node->label = label;
        if (!fortran_copy_checked(node->expression, sizeof(node->expression),
                                  aft_trim(open + 1), line, diagnostic,
                                  diagnostic_size)) {
            free_fortran_nodes(node);
            return NULL;
        }
        if (_stricmp(after, "THEN") != 0) {
            if (!*after) {
                free_fortran_nodes(node);
                aft_format_error(diagnostic, diagnostic_size, line,
                                 "block IF requires THEN");
                return NULL;
            }
            if (isdigit((unsigned char)after[0])) {
                node->kind = FT_ARITH_IF;
                if (!fortran_copy_checked(node->names, sizeof(node->names),
                                          after, line, diagnostic,
                                          diagnostic_size)) {
                    free_fortran_nodes(node);
                    return NULL;
                }
                return node;
            }
            /* Single-line IF (cond) stmt */
            node->body = parse_fortran_statement(after, line, 0, diagnostic,
                                                 diagnostic_size);
            if (!node->body) {
                free_fortran_nodes(node);
                return NULL;
            }
            node->is_elseif = true; /* mark single-line so block parser skips END IF */
        }
        return node;
    }

    if (fortran_starts_with_kw(text, "SELECT CASE")) {
        char *open = strchr(text, '(');
        char *end = open ? fortran_find_matching_paren(open) : NULL;
        if (!open || !end) {
            aft_format_error(diagnostic, diagnostic_size, line,
                             "SELECT CASE requires (expression)");
            return NULL;
        }
        *end = '\0';
        FortranNode *node = fortran_node(FT_SELECT, line);
        node->label = label;
        if (!fortran_copy_checked(node->expression, sizeof(node->expression),
                                  aft_trim(open + 1), line, diagnostic,
                                  diagnostic_size)) {
            free_fortran_nodes(node);
            return NULL;
        }
        return node;
    }

    if (_strnicmp(text, "DO WHILE", 8) == 0 &&
        (isspace((unsigned char)text[8]) || text[8] == '(')) {
        char *open = strchr(text + 8, '(');
        char *end = open ? fortran_find_matching_paren(open) : NULL;
        if (!open || !end) {
            aft_format_error(diagnostic, diagnostic_size, line,
                             "DO WHILE requires closing ')'");
            return NULL;
        }
        *end = '\0';
        FortranNode *node = fortran_node(FT_WHILE, line);
        node->label = label;
        if (!fortran_copy_checked(node->expression, sizeof(node->expression),
                                  aft_trim(open + 1), line, diagnostic,
                                  diagnostic_size)) {
            free_fortran_nodes(node);
            return NULL;
        }
        return node;
    }

    if (_strnicmp(text, "DO ", 3) == 0) {
        char *p = aft_trim(text + 3);
        int do_target = 0;
        if (isdigit((unsigned char)*p)) {
            do_target = atoi(p);
            while (isdigit((unsigned char)*p)) p++;
            p = aft_trim(p);
            if (*p == ',') p = aft_trim(p + 1);
        }
        char *equals = strchr(p, '=');
        char *comma = strchr(equals ? equals + 1 : p, ',');
        if (!equals || !comma) {
            aft_format_error(diagnostic, diagnostic_size, line,
                             "DO requires variable=start, limit [, step]");
            return NULL;
        }
        *equals = '\0';
        *comma = '\0';
        FortranNode *node = fortran_node(FT_DO, line);
        node->label = label;
        node->target_label = do_target;
        if (!fortran_copy_checked(node->variable, sizeof(node->variable),
                                  aft_trim(p), line, diagnostic,
                                  diagnostic_size) ||
            !fortran_copy_checked(node->expression, sizeof(node->expression),
                                  aft_trim(equals + 1), line, diagnostic,
                                  diagnostic_size)) {
            free_fortran_nodes(node);
            return NULL;
        }
        char *limit = aft_trim(comma + 1);
        char *second_comma = strchr(limit, ',');
        if (second_comma) {
            *second_comma = '\0';
            if (!fortran_copy_checked(node->step, sizeof(node->step),
                                      aft_trim(second_comma + 1), line,
                                      diagnostic, diagnostic_size)) {
                free_fortran_nodes(node);
                return NULL;
            }
        } else {
            strcpy(node->step, "1");
        }
        if (!fortran_copy_checked(node->limit, sizeof(node->limit),
                                  aft_trim(limit), line, diagnostic,
                                  diagnostic_size)) {
            free_fortran_nodes(node);
            return NULL;
        }
        return node;
    }

    char *equals = strchr(text, '=');
    if (equals) {
        *equals = '\0';
        FortranNode *node = fortran_node(FT_ASSIGN, line);
        node->label = label;
        if (!fortran_copy_checked(node->names, sizeof(node->names),
                                  aft_trim(text), line, diagnostic,
                                  diagnostic_size) ||
            !fortran_copy_checked(node->expression, sizeof(node->expression),
                                  aft_trim(equals + 1), line, diagnostic,
                                  diagnostic_size)) {
            free_fortran_nodes(node);
            return NULL;
        }
        return node;
    }

    aft_format_error(diagnostic, diagnostic_size, line,
                     "unsupported FORTRAN statement");
    return NULL;
}

FortranNode *parse_fortran_block(
    FortranLine *lines, int count, int *index, const char *closing,
    int closing_label, int parent_closing_label,
    bool *hit_else, bool *hit_elseif,
    char *diagnostic, size_t diagnostic_size) {
    FortranNode *head = NULL;
    FortranNode **tail = &head;
    if (hit_else) *hit_else = false;
    if (hit_elseif) *hit_elseif = false;

    while (*index < count) {
        char *text = aft_trim(lines[*index].text);
        int lbl = lines[*index].label;

        if (closing_label > 0 && lbl == closing_label) {
            if (parent_closing_label == closing_label) {
                return head;
            }
            int source_line = lines[*index].line;
            FortranNode *last = parse_fortran_statement(
                text, source_line, lbl, diagnostic, diagnostic_size);
            (*index)++;
            if (last) {
                *tail = last;
                tail = &last->next;
            }
            return head;
        }

        if (closing && _stricmp(closing, "END IF") == 0) {
            if (_stricmp(text, "ELSE") == 0) {
                if (hit_else) *hit_else = true;
                (*index)++;
                return head;
            }
            if (_strnicmp(text, "ELSE IF", 7) == 0 ||
                _strnicmp(text, "ELSEIF", 6) == 0) {
                if (hit_elseif) *hit_elseif = true;
                return head;
            }
        }

        if (closing && _stricmp(closing, "END SELECT") == 0 &&
            (_stricmp(text, "END SELECT") == 0 ||
             _stricmp(text, "ENDSELECT") == 0)) {
            (*index)++;
            return head;
        }

        if (closing && _stricmp(closing, "CASE") == 0 &&
            (fortran_starts_with_kw(text, "CASE") ||
             _stricmp(text, "END SELECT") == 0 ||
             _stricmp(text, "ENDSELECT") == 0)) {
            return head;
        }

        if (closing &&
            (_stricmp(text, closing) == 0 ||
             (_stricmp(closing, "END IF") == 0 &&
              _stricmp(text, "ENDIF") == 0) ||
             (_stricmp(closing, "END TYPE") == 0 &&
              (_strnicmp(text, "END TYPE", 8) == 0 ||
               _stricmp(text, "ENDTYPE") == 0)) ||
             (_stricmp(closing, "END DO") == 0 &&
              (_strnicmp(text, "END DO", 6) == 0 ||
               _stricmp(text, "ENDDO") == 0)))) {
            (*index)++;
            return head;
        }

        if (closing && _stricmp(closing, "END UNIT") == 0 &&
            (_stricmp(text, "END") == 0 ||
             _strnicmp(text, "END PROGRAM", 11) == 0 ||
             _strnicmp(text, "END SUBROUTINE", 14) == 0 ||
             _strnicmp(text, "END FUNCTION", 12) == 0 ||
             _strnicmp(text, "END MODULE", 10) == 0 ||
             _stricmp(text, "CONTAINS") == 0)) {
            (*index)++;
            return head;
        }

        if (!closing &&
            (_stricmp(text, "END") == 0 ||
             _strnicmp(text, "END PROGRAM", 11) == 0)) {
            (*index)++;
            continue;
        }

        if (_strnicmp(text, "IMPLICIT NONE", 13) == 0 ||
            _strnicmp(text, "PROGRAM ", 8) == 0) {
            (*index)++;
            continue;
        }

        int source_line = lines[*index].line;
        FortranNode *node = parse_fortran_statement(
            text, source_line, lbl, diagnostic, diagnostic_size);
        (*index)++;
        if (!node && diagnostic[0]) return head;
        if (!node) continue;
        *tail = node;
        tail = &node->next;

        if (node->kind == FT_IF && !node->is_elseif) {
            bool has_else = false;
            bool has_elseif = false;
            node->body = parse_fortran_block(
                lines, count, index, "END IF", 0, parent_closing_label,
                &has_else, &has_elseif, diagnostic, diagnostic_size);
            if (has_elseif && !diagnostic[0]) {
                char *ei_text = aft_trim(lines[*index].text);
                int ei_line = lines[*index].line;
                char *open = strchr(ei_text, '(');
                char *end = open ? fortran_find_matching_paren(open) : NULL;
                char *after = end ? aft_trim(end + 1) : NULL;
                if (!open || !end || !after || _stricmp(after, "THEN") != 0) {
                    aft_format_error(diagnostic, diagnostic_size, ei_line,
                                     "ELSE IF requires (condition) THEN");
                    return head;
                }
                *end = '\0';
                (*index)++;
                FortranNode *ei_node = fortran_node(FT_IF, ei_line);
                ei_node->is_elseif = true;
                fortran_copy_checked(ei_node->expression,
                                     sizeof(ei_node->expression),
                                     aft_trim(open + 1), ei_line, diagnostic,
                                     diagnostic_size);
                node->else_body = ei_node;
                /* Recursively parse remaining ELSE IF / ELSE / END IF chain */
                FortranNode *cur = ei_node;
                while (!diagnostic[0]) {
                    bool sub_else = false, sub_elseif = false;
                    cur->body = parse_fortran_block(
                        lines, count, index, "END IF", 0, parent_closing_label,
                        &sub_else, &sub_elseif, diagnostic, diagnostic_size);
                    if (sub_elseif && !diagnostic[0]) {
                        char *nt = aft_trim(lines[*index].text);
                        int nl = lines[*index].line;
                        char *o2 = strchr(nt, '(');
                        char *e2 = o2 ? fortran_find_matching_paren(o2) : NULL;
                        char *a2 = e2 ? aft_trim(e2 + 1) : NULL;
                        if (!o2 || !e2 || !a2 || _stricmp(a2, "THEN") != 0) {
                            aft_format_error(diagnostic, diagnostic_size, nl,
                                             "ELSE IF requires (condition) THEN");
                            return head;
                        }
                        *e2 = '\0';
                        (*index)++;
                        FortranNode *next_ei = fortran_node(FT_IF, nl);
                        next_ei->is_elseif = true;
                        fortran_copy_checked(next_ei->expression,
                                             sizeof(next_ei->expression),
                                             aft_trim(o2 + 1), nl, diagnostic,
                                             diagnostic_size);
                        cur->else_body = next_ei;
                        cur = next_ei;
                    } else if (sub_else && !diagnostic[0]) {
                        cur->else_body = parse_fortran_block(
                            lines, count, index, "END IF", 0,
                            parent_closing_label, NULL, NULL, diagnostic,
                            diagnostic_size);
                        break;
                    } else {
                        break;
                    }
                }
            } else if (has_else && !diagnostic[0]) {
                node->else_body = parse_fortran_block(
                    lines, count, index, "END IF", 0, parent_closing_label,
                    NULL, NULL, diagnostic, diagnostic_size);
            }
        } else if (node->kind == FT_IF && node->is_elseif) {
            node->is_elseif = false; /* single-line IF already parsed */
        } else if (node->kind == FT_SELECT) {
            FortranNode **case_tail = &node->body;
            while (*index < count && !diagnostic[0]) {
                char *ct = aft_trim(lines[*index].text);
                int cl = lines[*index].line;
                if (_stricmp(ct, "END SELECT") == 0 ||
                    _stricmp(ct, "ENDSELECT") == 0) {
                    (*index)++;
                    break;
                }
                if (fortran_starts_with_kw(ct, "CASE")) {
                    FortranNode *cnode = fortran_node(FT_CASE, cl);
                    char *rest = aft_trim(ct + 4);
                    if (_strnicmp(rest, "DEFAULT", 7) == 0) {
                        cnode->is_default_case = true;
                    } else if (*rest == '(') {
                        char *ce = fortran_find_matching_paren(rest);
                        if (!ce) {
                            free_fortran_nodes(cnode);
                            aft_format_error(diagnostic, diagnostic_size, cl,
                                             "CASE requires closing ')'");
                            return head;
                        }
                        *ce = '\0';
                        fortran_copy_checked(cnode->expression,
                                             sizeof(cnode->expression),
                                             aft_trim(rest + 1), cl, diagnostic,
                                             diagnostic_size);
                    } else {
                        free_fortran_nodes(cnode);
                        aft_format_error(diagnostic, diagnostic_size, cl,
                                         "CASE requires (values) or DEFAULT");
                        return head;
                    }
                    (*index)++;
                    cnode->body = parse_fortran_block(
                        lines, count, index, "CASE", 0, parent_closing_label,
                        NULL, NULL, diagnostic, diagnostic_size);
                    *case_tail = cnode;
                    case_tail = &cnode->next;
                } else {
                    aft_format_error(diagnostic, diagnostic_size, cl,
                                     "SELECT CASE expects CASE or END SELECT");
                    return head;
                }
            }
        } else if (node->kind == FT_TYPE_DEF) {
            node->body = parse_fortran_block(
                lines, count, index, "END TYPE", 0, closing_label, NULL, NULL,
                diagnostic, diagnostic_size);
        } else if (node->kind == FT_DO || node->kind == FT_WHILE) {
            if (node->kind == FT_DO && node->target_label > 0) {
                node->body = parse_fortran_block(
                    lines, count, index, NULL, node->target_label,
                    closing_label, NULL, NULL, diagnostic, diagnostic_size);
            } else {
                node->body = parse_fortran_block(
                    lines, count, index, "END DO", 0, closing_label, NULL,
                    NULL, diagnostic, diagnostic_size);
            }
        }
    }

    if (closing && _stricmp(closing, "END UNIT") != 0) {
        int err_line = count > 0 ? lines[count - 1].line + 1 : 1;
        snprintf(diagnostic, diagnostic_size, "Line %d: missing %s",
                 err_line, closing);
    }
    return head;
}

bool fortran_parse_unit_header(char *text, int line,
                                      FortranUnit **out_unit,
                                      char *diagnostic,
                                      size_t diagnostic_size) {
    FortranUnitKind kind = FT_UNIT_PROGRAM;
    FortranType ret_type = FT_TYPE_REAL;
    int ret_char_len = 1;
    char *rest = NULL;

    if (fortran_starts_with_kw(text, "PROGRAM")) {
        kind = FT_UNIT_PROGRAM;
        rest = aft_trim(text + 7);
    } else if (fortran_starts_with_kw(text, "MODULE")) {
        kind = FT_UNIT_MODULE;
        rest = aft_trim(text + 6);
    } else if (fortran_starts_with_kw(text, "SUBROUTINE")) {
        kind = FT_UNIT_SUBROUTINE;
        rest = aft_trim(text + 10);
    } else {
        /* Check [type] FUNCTION name(...) */
        const char *types[] = {"DOUBLE PRECISION", "INTEGER", "REAL",
                               "LOGICAL", "CHARACTER"};
        char *p = text;
        for (size_t i = 0; i < sizeof(types) / sizeof(types[0]); i++) {
            size_t len = strlen(types[i]);
            if (_strnicmp(p, types[i], len) == 0 &&
                (isspace((unsigned char)p[len]) || p[len] == '*' ||
                 p[len] == '(')) {
                ret_type = fortran_parse_type(types[i], 0);
                p = aft_trim(p + len);
                if (ret_type == FT_TYPE_CHAR && *p == '*') {
                    ret_char_len = atoi(p + 1);
                    if (ret_char_len <= 0) ret_char_len = 1;
                    p++;
                    while (isdigit((unsigned char)*p)) p++;
                    p = aft_trim(p);
                }
                break;
            }
        }
        if (!fortran_starts_with_kw(p, "FUNCTION")) return false;
        kind = FT_UNIT_FUNCTION;
        rest = aft_trim(p + 8);
    }

    FortranUnit *unit = calloc(1, sizeof(*unit));
    if (!unit) return false;
    unit->kind = kind;
    unit->return_type = ret_type;
    unit->return_char_len = ret_char_len;
    unit->line = line;

    char *open = strchr(rest, '(');
    if (open) {
        *open = '\0';
        fortran_copy_checked(unit->name, sizeof(unit->name), aft_trim(rest),
                             line, diagnostic, diagnostic_size);
        char *close = fortran_find_matching_paren(open + 1);
        if (!close) close = strchr(open + 1, ')');
        if (close) {
            *close = '\0';
            char *plist = aft_trim(open + 1);
            if (*plist) {
                char *tok = strtok(plist, ",");
                while (tok && unit->param_count < 32) {
                    tok = aft_trim(tok);
                    strncpy(unit->params[unit->param_count++], tok, 127);
                    tok = strtok(NULL, ",");
                }
            }
            char *after = aft_trim(close + 1);
            if (_strnicmp(after, "RESULT", 6) == 0) {
                char *ro = strchr(after, '(');
                char *rc = ro ? strchr(ro + 1, ')') : NULL;
                if (ro && rc) {
                    *rc = '\0';
                    strncpy(unit->result_name, aft_trim(ro + 1),
                            sizeof(unit->result_name) - 1);
                }
            }
        }
    } else {
        fortran_copy_checked(unit->name, sizeof(unit->name), aft_trim(rest),
                             line, diagnostic, diagnostic_size);
    }
    if (!unit->result_name[0])
        aft_str_copy(unit->result_name, sizeof(unit->result_name), unit->name);

    *out_unit = unit;
    return true;
}

FortranUnit *parse_fortran_units(FortranLine *lines, int count,
                                        char *diagnostic,
                                        size_t diagnostic_size) {
    FortranUnit *head = NULL;
    FortranUnit **tail = &head;
    int index = 0;

    while (index < count && !diagnostic[0]) {
        char *text = aft_trim(lines[index].text);
        if (_strnicmp(text, "END MODULE", 10) == 0 ||
            _stricmp(text, "END") == 0) {
            index++;
            continue;
        }
        FortranUnit *unit = NULL;
        if (fortran_parse_unit_header(text, lines[index].line, &unit,
                                      diagnostic, diagnostic_size)) {
            index++;
            if (diagnostic[0]) {
                free_fortran_units(unit);
                break;
            }
            while (index < count &&
                   _strnicmp(aft_trim(lines[index].text), "IMPLICIT NONE", 13) == 0) {
                unit->implicit_none = true;
                index++;
            }
            unit->body = parse_fortran_block(
                lines, count, &index, "END UNIT", 0, 0, NULL, NULL,
                diagnostic, diagnostic_size);
            *tail = unit;
            tail = &unit->next;
        } else {
            /* Implicit main program without PROGRAM header */
            unit = calloc(1, sizeof(*unit));
            unit->kind = FT_UNIT_PROGRAM;
            strcpy(unit->name, "MAIN");
            unit->line = lines[index].line;
            while (index < count &&
                   _strnicmp(aft_trim(lines[index].text), "IMPLICIT NONE", 13) == 0) {
                unit->implicit_none = true;
                index++;
            }
            unit->body = parse_fortran_block(
                lines, count, &index, "END UNIT", 0, 0, NULL, NULL,
                diagnostic, diagnostic_size);
            *tail = unit;
            tail = &unit->next;
        }
    }
    return head;
}

/* --- Validation --- */

