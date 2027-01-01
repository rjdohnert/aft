#define _CRT_SECURE_NO_WARNINGS
#include "cobol_internal.h"

void cobol_emit_value(Emitter *emitter, const char *value) {
    while (*value == ' ' || *value == '\t') value++;
    if (_stricmp(value, "SPACE") == 0) {
        aft_emit_text(emitter, "\" \"");
        return;
    }
    if (_stricmp(value, "SPACES") == 0) {
        aft_emit_text(emitter, "\"\"");
        return;
    }
    if (_stricmp(value, "ZERO") == 0 || _stricmp(value, "ZEROS") == 0 ||
        _stricmp(value, "ZEROES") == 0) {
        aft_emit_text(emitter, "0");
        return;
    }
    if (_stricmp(value, "HIGH-VALUES") == 0 ||
        _stricmp(value, "HIGH-VALUE") == 0) {
        aft_emit_text(emitter, "\"\\xff\"");
        return;
    }
    if (_stricmp(value, "LOW-VALUES") == 0 ||
        _stricmp(value, "LOW-VALUE") == 0) {
        aft_emit_text(emitter, "\"\\0\"");
        return;
    }
    if (_stricmp(value, "NULL") == 0 || _stricmp(value, "NULLS") == 0) {
        aft_emit_text(emitter, "0");
        return;
    }
    if (_stricmp(value, "TRUE") == 0) {
        aft_emit_text(emitter, "1");
        return;
    }
    if (_stricmp(value, "FALSE") == 0) {
        aft_emit_text(emitter, "0");
        return;
    }
    if (_strnicmp(value, "ALL ", 4) == 0) {
        cobol_emit_value(emitter, aft_trim((char *)value + 4));
        return;
    }
    if (_stricmp(value, "QUOTE") == 0 || _stricmp(value, "QUOTES") == 0) {
        aft_emit_text(emitter, "\"\\\"\"");
        return;
    }
    if (*value == '\'' || *value == '"') {
        char quote = *value++;
        aft_emit_text(emitter, "\"");
        while (*value && *value != quote) {
            if (*value == '\\' || *value == '"') aft_emit_text(emitter, "\\");
            aft_emit_text(emitter, "%c", *value++);
        }

        aft_emit_text(emitter, "\"");
    } else {
        if ((*value == '-' || *value == '+') &&
            isdigit((unsigned char)value[1])) {
            aft_emit_text(emitter, "%s", value);
            return;
        }
        for (const char *p = value; *p; p++) {
            if (*p == '-') aft_emit_text(emitter, "_");
            else aft_emit_text(emitter, "%c", *p);
        }
    }
}


void cobol_emit_data_ref(Emitter *emitter, const CobolNode *node) {
    if (node->parent) {
        cobol_emit_data_ref(emitter, node->parent);
        aft_emit_text(emitter, ".");
    }
    if (node->overlay_id) {
        aft_emit_text(emitter, "_aft_overlay_%d.", node->overlay_id);
    }
    aft_emit_text(emitter, "%s", node->name);
}

void cobol_emit_data_declaration(Emitter *emitter,
                                        const CobolNode *node,
                                        bool root) {
    if (node->condition) return;
    aft_emit_map(emitter, node->line, node->column,
                 node->redefines || node->occurs > 1 ||
                     node->variable_occurs
                     ? AFT_CONFIDENCE_APPROXIMATE
                     : AFT_CONFIDENCE_SUPPORTED);
    aft_emit_indent(emitter);
    if (root) aft_emit_text(emitter, "static ");
    if (node->redefines)
        aft_emit_text(emitter, "/* REDEFINES %s */ ", node->redefines_name);
    if (node->is_group || node->child) {
        aft_emit_text(emitter, "struct {\n");
        emitter->indent++;
        for (const CobolNode *child = node->child; child;
             child = child->sibling) {
            if (!child->overlay_id) {
                cobol_emit_data_declaration(emitter, child, false);
                continue;
            }
            if (!child->overlay_primary) continue;
            aft_emit_indent(emitter);
            aft_emit_text(emitter, "union {\n");
            emitter->indent++;
            for (const CobolNode *member = node->child; member;
                 member = member->sibling)
                if (member->overlay_id == child->overlay_id)
                    cobol_emit_data_declaration(emitter, member, false);
            emitter->indent--;
            aft_emit_indent(emitter);
            aft_emit_text(emitter, "} _aft_overlay_%d;\n", child->overlay_id);
        }
        emitter->indent--;
        aft_emit_indent(emitter);
        aft_emit_text(emitter, "} %s", node->name);
    } else if (strcmp(node->type, "decimal") == 0) {
        if (node->parent && node->occurs <= 1 && !node->variable_occurs &&
            node->storage_size > 0 && node->storage_size <= 8)
            aft_emit_text(emitter, "long long %s : %d", node->name,
                          node->storage_size * 8);
        else aft_emit_text(emitter, "long long %s", node->name);
    } else if (strcmp(node->type, "edited") == 0 ||
               strcmp(node->type, "char") == 0) {
        aft_emit_text(emitter, "char %s[%d]", node->name,
                      node->parent ? node->storage_size : node->size);
    } else {
        if (node->parent && node->occurs <= 1 && !node->variable_occurs &&
            strcmp(node->type, "long") == 0 &&
            node->storage_size > 0 && node->storage_size <= 8)
            aft_emit_text(emitter, "long long %s : %d", node->name,
                          node->storage_size * 8);
        else aft_emit_text(emitter, "%s %s", node->type, node->name);
    }
    if (node->occurs > 1 || node->variable_occurs)
        aft_emit_text(emitter, "[%d]", node->occurs);
    if (!node->child && root && node->value[0] &&
        strcmp(node->type, "decimal") != 0 &&
        strcmp(node->type, "edited") != 0) {
        aft_emit_text(emitter, " = ");
        cobol_emit_value(emitter, node->value);
    }
    aft_emit_text(emitter, ";\n");
}

void cobol_emit_ref(Emitter *emitter, const CobolNode *list,
                           const char *text);

void cobol_emit_decimal_expr(Emitter *emitter, const char *text,
                                    const CobolNode *data_list) {
    for (const char *p = text; *p;) {
        if (isalpha((unsigned char)*p) || *p == '_') {
            char name[128] = {0};
            size_t length = 0;
            while ((isalnum((unsigned char)p[length]) ||
                    p[length] == '_' || p[length] == '-' ||
                    p[length] == '.') &&
                   length + 1 < sizeof(name)) {
                name[length] = p[length];
                length++;
            }
            name[length] = '\0';
            char qualified[256] = {0};
            size_t qualified_length = length;
            snprintf(qualified, sizeof(qualified), "%s", name);
            const char *q = p + length;
            if (*q == '(') {
                int depth = 1;
                q++;
                while (*q && depth) {
                    if (*q == '(') depth++;
                    else if (*q == ')') depth--;
                    q++;
                }
                memcpy(qualified, p, (size_t)(q - p));
                qualified[(size_t)(q - p)] = '\0';
                qualified_length = (size_t)(q - p);
            }
            if (*q == '(') {
                int depth = 1;
                q++;
                while (*q && depth) {
                    if (*q == '(') depth++;
                    else if (*q == ')') depth--;
                    q++;
                }
                memcpy(qualified, p, (size_t)(q - p));
                qualified[(size_t)(q - p)] = '\0';
                qualified_length = (size_t)(q - p);
            }
            for (;;) {
                while (isspace((unsigned char)*q)) q++;
                const char *qualifier = q;
                if (_strnicmp(q, "OF", 2) != 0 &&
                    _strnicmp(q, "IN", 2) != 0) break;
                q += 2;
                while (isspace((unsigned char)*q)) q++;
                while ((isalnum((unsigned char)*q) || *q == '_' ||
                        *q == '-' || *q == '(' || *q == ')' ||
                        *q == ',' || *q == '+' || *q == ' ') &&
                       q - p + 1 < (int)sizeof(qualified)) {
                    const char *stop = q;
                    if (isspace((unsigned char)*q)) {
                        while (isspace((unsigned char)*q)) q++;
                        if (_strnicmp(q, "OF", 2) == 0 ||
                            _strnicmp(q, "IN", 2) == 0) {
                            q = stop;
                            break;
                        }
                        q = stop;
                    }
                    q++;
                }
                if ((size_t)(q - p) >= sizeof(qualified)) break;
                memset(qualified, 0, sizeof(qualified));
                memcpy(qualified, p, (size_t)(q - p));
                qualified_length = (size_t)(q - p);
                (void)qualifier;
            }
            const CobolNode *data = cobol_find_data(data_list, qualified);
            if (data && strcmp(data->type, "decimal") == 0) {
                cobol_emit_ref(emitter, data_list, qualified);
                aft_emit_text(emitter, " / (long double)%lld",
                              (long long)(data->decimal_scale == 0 ? 1 :
                                (data->decimal_scale == 1 ? 10 :
                                 data->decimal_scale == 2 ? 100 :
                                 data->decimal_scale == 3 ? 1000 : 10000)));
            } else if (data && strcmp(data->type, "char") == 0) {
                aft_emit_text(emitter, "strtold(");
                cobol_emit_ref(emitter, data_list, qualified);
                aft_emit_text(emitter, ", 0)");
            } else if (_stricmp(name, "AND") == 0) {
                aft_emit_text(emitter, "&&");
            } else if (_stricmp(name, "OR") == 0) {
                aft_emit_text(emitter, "||");
            } else if (_stricmp(name, "NOT") == 0) {
                aft_emit_text(emitter, "!");
            } else {
                if (data) cobol_emit_ref(emitter, data_list, qualified);
                else cobol_emit_value(emitter, name);
            }
            p += qualified_length;
        } else if (*p == '\'' || *p == '"') {
            char quote = *p++;
            aft_emit_text(emitter, "strtold(\"");
            while (*p && *p != quote) {
                if (*p == '\\' || *p == '"') aft_emit_text(emitter, "\\");
                aft_emit_text(emitter, "%c", *p++);
            }
            if (*p == quote) p++;
            aft_emit_text(emitter, "\", 0)");
        } else {
            aft_emit_text(emitter, "%c", *p++);
        }
    }
}

void cobol_emit_condition(Emitter *emitter, const char *cond,
                                 const CobolNode *data_list) {
    for (const char *p = cond; *p; p++) {
        if (isalpha((unsigned char)*p) || *p == '_') {
            static const struct {
                const char *cobol;
                const char *c;
            } relations[] = {
                {"IS GREATER THAN OR EQUAL TO", ">="},
                {"IS LESS THAN OR EQUAL TO", "<="},
                {"GREATER THAN OR EQUAL TO", ">="},
                {"LESS THAN OR EQUAL TO", "<="},
                {"IS NOT EQUAL TO", "!="},
                {"NOT EQUAL TO", "!="},
                {"IS GREATER THAN", ">"},
                {"IS LESS THAN", "<"},
                {"IS NOT POSITIVE", "<= 0"},
                {"IS NOT NEGATIVE", ">= 0"},
                {"IS NOT ZERO", "!= 0"},
                {"IS POSITIVE", "> 0"},
                {"IS NEGATIVE", "< 0"},
                {"IS ZERO", "== 0"},
                {"IS NOT NUMERIC", "< -9223372036854775807LL"},
                {"IS NUMERIC", ">= -9223372036854775807LL"},
                {"GREATER THAN", ">"},
                {"LESS THAN", "<"},
                {"IS EQUAL TO", "=="},
                {"EQUAL TO", "=="}
            };
            bool relation = false;
            for (size_t i = 0; i < sizeof(relations) / sizeof(relations[0]);
                 i++) {
                size_t n = strlen(relations[i].cobol);
                if (_strnicmp(p, relations[i].cobol, n) == 0 &&
                    (!p[n] || isspace((unsigned char)p[n]))) {
                    aft_emit_text(emitter, "%s", relations[i].c);
                    p += n - 1;
                    relation = true;
                    break;
                }
            }
            if (relation) continue;
            char name[128] = {0};
            size_t length = 0;
            while ((isalnum((unsigned char)p[length]) ||
                    p[length] == '_' || p[length] == '-' ||
                    p[length] == '.') &&
                   length + 1 < sizeof(name)) {
                name[length] = p[length];
                length++;
            }
            name[length] = '\0';
            char qualified[256] = {0};
            size_t qualified_length = length;
            snprintf(qualified, sizeof(qualified), "%s", name);
            const char *q = p + length;
            if (*q == '(') {
                int depth = 1;
                q++;
                while (*q && depth) {
                    if (*q == '(') depth++;
                    else if (*q == ')') depth--;
                    q++;
                }
                size_t ref_length = (size_t)(q - p);
                if (ref_length >= sizeof(qualified))
                    ref_length = sizeof(qualified) - 1;
                memcpy(qualified, p, ref_length);
                qualified[ref_length] = '\0';
                qualified_length = ref_length;
            }
            while (isspace((unsigned char)*q)) {
                const char *space = q;
                while (isspace((unsigned char)*q)) q++;
                if (_strnicmp(q, "OF", 2) != 0 &&
                    _strnicmp(q, "IN", 2) != 0) {
                    q = space;
                    break;
                }
                q += 2;
                while (isspace((unsigned char)*q)) q++;
                if (!(isalpha((unsigned char)*q) || *q == '_')) break;
                while (isalnum((unsigned char)*q) || *q == '_' ||
                       *q == '-') q++;
                if (*q == '(') {
                    int depth = 1;
                    q++;
                    while (*q && depth) {
                        if (*q == '(') depth++;
                        else if (*q == ')') depth--;
                        q++;
                    }
                }
                if ((size_t)(q - p) >= sizeof(qualified)) break;
                memcpy(qualified, p, (size_t)(q - p));
                qualified[(size_t)(q - p)] = '\0';
                qualified_length = (size_t)(q - p);
            }
            const CobolNode *data =
                cobol_find_data(data_list, qualified);
            if (_stricmp(name, "AND") == 0) {
                aft_emit_text(emitter, "&&");
                p += length - 1;
            } else if (_stricmp(name, "OR") == 0) {
                aft_emit_text(emitter, "||");
                p += length - 1;
            } else if (_stricmp(name, "NOT") == 0) {
                aft_emit_text(emitter, "!");
                p += length - 1;
            } else if (data && strcmp(data->type, "char") == 0) {
                const char *after = p + qualified_length;
                while (isspace((unsigned char)*after)) after++;
                bool equal = *after == '=' && after[1] != '=';
                if (equal) {
                    after++;
                    while (isspace((unsigned char)*after)) after++;
                }
                if (equal && (*after == '\'' || *after == '"')) {
                    char quote = *after++;
                    const char *end = strchr(after, quote);
                    aft_emit_text(emitter, "aft_cobol_alpha_equal(");
                    cobol_emit_ref(emitter, data_list, qualified);
                    aft_emit_text(emitter, ", %d, \"",
                                  data->parent ? data->storage_size :
                                                 data->size - 1);
                    for (const char *v = after; v && v != end; v++)
                        aft_emit_text(emitter, "%c", *v);
                    aft_emit_text(emitter, "\")");
                    p = end ? end : after - 1;
                } else {
                    cobol_emit_ref(emitter, data_list, qualified);
                    p += qualified_length - 1;
                }
            } else if (data && data->condition) {
                char parent_reference[256] = {0};
                const char *of_parent = strstr(qualified, " OF ");
                const char *in_parent = strstr(qualified, " IN ");
                const char *parent_at = of_parent ? of_parent + 4 :
                                        in_parent ? in_parent + 4 : NULL;
                if (parent_at)
                    snprintf(parent_reference, sizeof(parent_reference),
                             "%s OF %s", data->parent->name, parent_at);
                else
                    snprintf(parent_reference, sizeof(parent_reference), "%s",
                             data->parent->name);
                const char *thru =
                    cobol_find_word(data->value, "THRU");
                if (thru && data->parent &&
                    strcmp(data->parent->type, "char") != 0) {
                    char low[128] = {0};
                    size_t low_length = (size_t)(thru - 4 - data->value);
                    if (low_length >= sizeof(low)) low_length = sizeof(low) - 1;
                    memcpy(low, data->value, low_length);
                    cobol_emit_ref(emitter, data_list, parent_reference);
                    aft_emit_text(emitter, " >= ");
                    cobol_emit_value(emitter, aft_trim(low));
                    aft_emit_text(emitter, " && ");
                    cobol_emit_ref(emitter, data_list, parent_reference);
                    aft_emit_text(emitter, " <= ");
                    cobol_emit_value(emitter, aft_trim((char *)thru));
                } else if (data->parent &&
                    strcmp(data->parent->type, "char") == 0) {
                    char values[512];
                    snprintf(values, sizeof(values), "%s", data->value);
                    char *value = aft_trim(values);
                    const char *is = cobol_find_word(value, "IS");
                    if (is) value = aft_trim((char *)is);
                    char *also = strstr(value, " ");
                    bool multiple = _strnicmp(value, "ARE ", 4) == 0;
                    if (multiple) value += 4;
                    if (multiple && also) (void)also;
                    aft_emit_text(emitter, "aft_cobol_alpha_equal(");
                    cobol_emit_ref(emitter, data_list, parent_reference);
                    aft_emit_text(emitter, ", %d, ",
                                  data->parent->storage_size);
                    cobol_emit_value(emitter, value);
                    aft_emit_text(emitter, ")");
                } else {
                    cobol_emit_ref(emitter, data_list, parent_reference);
                    aft_emit_text(emitter, " == ");
                    cobol_emit_value(emitter, data->value);
                }
                p += qualified_length - 1;
            } else if (data && strcmp(data->type, "decimal") == 0) {
                cobol_emit_ref(emitter, data_list, qualified);
                aft_emit_text(emitter, " / (long double)aft_cobol_divisor(%d)",
                              data->decimal_scale);
                p += qualified_length - 1;
            } else {
                if (data) cobol_emit_ref(emitter, data_list, qualified);
                else cobol_emit_value(emitter, name);
                p += qualified_length - 1;
            }
        } else if (*p == '=' &&
                   (p == cond || (p[-1] != '<' && p[-1] != '>')) &&
                   p[1] != '=') {
            aft_emit_text(emitter, "==");
        } else if (*p == '-') {
            aft_emit_text(emitter, "_");
        } else {
            aft_emit_text(emitter, "%c", *p);
        }
    }
}

void cobol_emit_display(Emitter *emitter, const char *expr,
                               const CobolNode *data_list, bool cpp_output,
                               bool no_advance, bool error_stream) {
    const char *p = expr;
    if (cpp_output) {
        const CobolNode *only_data = NULL;
        (void)only_data;
        aft_emit_indent(emitter);
        aft_emit_text(emitter, error_stream ? "std::cerr" : "std::cout");
    }
    while (*p) {
        while (*p && isspace((unsigned char)*p)) p++;
        if (!*p) break;
        char token[256] = {0};
        size_t len = 0;
        bool is_lit = false;
        if (*p == '\'' || *p == '"') {
            is_lit = true;
            char q = *p++;
            token[len++] = '"';
            while (*p && *p != q && len + 3 < sizeof(token)) {
                if (*p == '\\' || *p == '"') token[len++] = '\\';
                token[len++] = *p++;
            }
            if (*p == q) p++;
            token[len++] = '"';
            token[len] = '\0';
        } else {
            while (*p && !isspace((unsigned char)*p) && len + 1 < sizeof(token)) {
                token[len++] = (*p == '-') ? '_' : *p;
                p++;
            }
            for (;;) {
                const char *space = p;
                while (isspace((unsigned char)*p)) p++;
                if (_strnicmp(p, "OF", 2) != 0 &&
                    _strnicmp(p, "IN", 2) != 0) {
                    p = space;
                    break;
                }
                if (len + 1 < sizeof(token)) token[len++] = ' ';
                size_t word_length = 2;
                while (word_length-- && len + 1 < sizeof(token))
                    token[len++] = *p++;
                while (isspace((unsigned char)*p) &&
                       len + 1 < sizeof(token))
                    token[len++] = *p++;
                if (len + 1 < sizeof(token)) token[len++] = ' ';
                while (*p && (isalnum((unsigned char)*p) ||
                              *p == '_' || *p == '-') &&
                       len + 1 < sizeof(token)) {
                    token[len++] = (*p == '-') ? '_' : *p;
                    p++;
                }
                if (*p == '(') {
                    int depth = 0;
                    do {
                        if (*p == '(') depth++;
                        else if (*p == ')') depth--;
                        if (len + 1 < sizeof(token)) token[len++] = *p;
                    } while (*++p && depth);
                }
            }
            token[len] = '\0';
        }
        if (cpp_output) {
            const CobolNode *d = is_lit ? NULL :
                cobol_find_data(data_list, token);
            if (d && strcmp(d->type, "char") != 0 &&
                strcmp(d->type, "edited") != 0 &&
                d->picture_digits > 0 &&
                !d->sign_leading && !d->sign_trailing) {
                aft_emit_text(emitter, " << aft_cobol_decimal_text_pic(");
                if (strchr(token, '('))
                    cobol_emit_ref(emitter, data_list, token);
                else
                    cobol_emit_data_ref(emitter, d);
                aft_emit_text(emitter, ", %d, %d)",
                              d->decimal_scale, d->picture_digits);
            } else if (d && (d->sign_leading || d->sign_trailing)) {
                aft_emit_text(emitter, " << aft_cobol_signed_text(");
                cobol_emit_ref(emitter, data_list, token);
                aft_emit_text(emitter, ", %d)", d->sign_trailing);
            } else if (d && d->parent &&
                       (strcmp(d->type, "char") == 0 ||
                        strcmp(d->type, "edited") == 0)) {
                aft_emit_text(emitter, " << aft_cobol_fixed_text(");
                cobol_emit_ref(emitter, data_list, token);
                aft_emit_text(emitter, ", %d)", d->storage_size);
            } else {
                aft_emit_text(emitter, " << ");
                if (d && strchr(token, '('))
                    cobol_emit_ref(emitter, data_list, token);
                else if (d) cobol_emit_data_ref(emitter, d);
                else cobol_emit_value(emitter, token);
            }
        } else {
            const char *fmt = "%s";
            const CobolNode *data = NULL;
            bool numeric_literal = false;
            if (!is_lit) {
                data = cobol_find_data(data_list, token);
                numeric_literal =
                    (_stricmp(token, "ZERO") == 0 ||
                     _stricmp(token, "ZEROS") == 0 ||
                     _stricmp(token, "ZEROES") == 0 ||
                     token[0] == '-' || token[0] == '+' ||
                     isdigit((unsigned char)token[0]));
                if (!data && numeric_literal) fmt = "%lld";
                if (data && strcmp(data->type, "long") == 0) fmt = "%ld";
                if (data && (strcmp(data->type, "float") == 0 ||
                             strcmp(data->type, "double") == 0))
                    fmt = "%g";
                if (data && (data->sign_leading || data->sign_trailing)) {
                    aft_emit_indent(emitter);
                    aft_emit_text(emitter, "fprintf(%s, \"%%s\", "
                                           "aft_cobol_signed_text(",
                                  error_stream ? "stderr" : "stdout");
                    cobol_emit_ref(emitter, data_list, token);
                    aft_emit_text(emitter, ", %d));\n", data->sign_trailing);
                    goto next_display_item;
                }
                else if (data &&
                         strcmp(data->type, "char") != 0 &&
                         strcmp(data->type, "edited") != 0 &&
                         data->picture_digits > 0) {
                    aft_emit_indent(emitter);
                    aft_emit_text(emitter, "aft_cobol_display_decimal(");
                    cobol_emit_ref(emitter, data_list, token);
                    aft_emit_text(emitter, ", %d, %d);\n",
                                  data->decimal_scale, data->picture_digits);
                    goto next_display_item;
                }
                else if (data && data->parent &&
                         strcmp(data->type, "long") == 0) {
                    aft_emit_indent(emitter);
                    aft_emit_text(emitter, "fprintf(%s, \"%%lld\", (long long)",
                                  error_stream ? "stderr" : "stdout");
                    cobol_emit_ref(emitter, data_list, token);
                    aft_emit_text(emitter, ");\n");
                    goto next_display_item;
                }
                else if (data && strcmp(data->type, "edited") == 0) fmt = "%s";
                else if (data && data->parent &&
                         (strcmp(data->type, "char") == 0 ||
                          strcmp(data->type, "edited") == 0)) {
                    aft_emit_indent(emitter);
                    aft_emit_text(emitter, "fprintf(%s, \"%%.*s\", %d, ",
                                  error_stream ? "stderr" : "stdout",
                                  data->storage_size);
                    cobol_emit_ref(emitter, data_list, token);
                    aft_emit_text(emitter, ");\n");
                    goto next_display_item;
                }
            }
            aft_emit_indent(emitter);
            aft_emit_text(emitter, "fprintf(%s, \"%s\", ",
                          error_stream ? "stderr" : "stdout", fmt);
            if (!data && numeric_literal) aft_emit_text(emitter, "(long long)");
            if (data && strchr(token, '('))
                cobol_emit_ref(emitter, data_list, token);
            else if (data) cobol_emit_data_ref(emitter, data);
            else cobol_emit_value(emitter, token);
            aft_emit_text(emitter, ");\n");
        }
next_display_item:
        continue;
    }
    if (cpp_output && !no_advance) {
        aft_emit_text(emitter, " << std::endl;\n");
    } else if (cpp_output) {
        aft_emit_text(emitter, ";\n");
    } else if (!no_advance) {
        aft_emit_indent(emitter);
        aft_emit_text(emitter, "fputc('\\n', %s);\n",
                      error_stream ? "stderr" : "stdout");
    }
}

char evaluate_subjects[8][256];
bool evaluate_has_when[8];
const CobolNode *evaluate_subject_data[8];
int evaluate_depth;
bool cobol_emit_main;
char cobol_exit_continuation[128];
const CobolNode *search_skip_until;
char perform_conditions[16][512];
char perform_increments[16][256];
bool perform_post_test[16];
int perform_group_count[16];
int perform_depth;

const char *cobol_find_data_cursor(const char *text) {
    const char *p = text;
    while (isspace((unsigned char)*p)) p++;
    return p;
}

void cobol_emit_index_expr(Emitter *emitter, const CobolNode *list,
                                  const char *begin, const char *end) {
    const char *p = begin;
    while (p < end && isspace((unsigned char)*p)) p++;
    if (p >= end) {
        aft_emit_text(emitter, "0");
        return;
    }
    for (; p < end;) {
        if (isalpha((unsigned char)*p) || *p == '_') {
            char word[128] = {0};
            size_t n = 0;
            while (p < end && (isalnum((unsigned char)*p) ||
                               *p == '_' || *p == '-') &&
                   n + 1 < sizeof(word))
                word[n++] = *p++;
            const CobolNode *data = cobol_find_data(list, word);
            if (data) cobol_emit_data_ref(emitter, data);
            else {
                cobol_name(word);
                aft_emit_text(emitter, "%s", word);
            }
        } else {
            aft_emit_text(emitter, "%c", *p++);
        }
    }
}

void cobol_emit_ref_path(Emitter *emitter, const CobolNode *node,
                                const char *subscript_text,
                                const CobolNode *list) {
    if (node->parent) {
        cobol_emit_ref_path(emitter, node->parent, subscript_text, list);
        aft_emit_text(emitter, ".");
    }
    if (node->overlay_id) {
        aft_emit_text(emitter, "_aft_overlay_%d.", node->overlay_id);
    }
    aft_emit_text(emitter, "%s", node->name);
    if (node->occurs > 1 || node->variable_occurs) {
        const char *p = subscript_text;
        int occurrence_depth = 0;
        for (const CobolNode *q = node->parent; q; q = q->parent)
            if (q->occurs > 1 || q->variable_occurs) occurrence_depth++;
        for (int skip = 0; skip < occurrence_depth && p; skip++) {
            const char *comma = strchr(p, ',');
            if (!comma) break;
            p = comma + 1;
        }
        const char *close = p ? strchr(p, ')') : NULL;
        if (p && close) {
            const char *end = strchr(p, ',');
            if (!end || end > close) end = close;
            aft_emit_text(emitter, "[");
            if (node->variable_occurs) {
                aft_emit_text(emitter, "aft_cobol_odo_index(");
                cobol_emit_index_expr(emitter, list, p + (*p == '('), end);
                aft_emit_text(emitter, ", ");
                const CobolNode *depending =
                    cobol_find_data(list, node->value3);
                if (depending) cobol_emit_data_ref(emitter, depending);
                else aft_emit_text(emitter, "0");
                aft_emit_text(emitter, ", %d, %d)",
                              node->occurs_min, node->occurs_max);
            } else {
                aft_emit_text(emitter, "(");
                cobol_emit_index_expr(emitter, list, p + (*p == '('), end);
                aft_emit_text(emitter, ")");
            }
            aft_emit_text(emitter, " - 1]");
        } else {
            aft_emit_text(emitter, "[0]");
        }
    }
}

void cobol_emit_ref(Emitter *emitter, const CobolNode *list,
                           const char *text) {
    char clean[256] = {0};
    const char *p = cobol_find_data_cursor(text);
    const char *first_paren = strchr(p, '(');
    const char *end = first_paren ? first_paren : p + strcspn(p, " \t\r\n");
    size_t used = (size_t)(end - p);
    if (first_paren) {
        const char *qualified = p;
        while (qualified < first_paren && isspace((unsigned char)*qualified))
            qualified++;
        used = (size_t)(first_paren - qualified);
        if (used >= sizeof(clean)) used = sizeof(clean) - 1;
        memcpy(clean, qualified, used);
    } else if (used >= sizeof(clean)) {
        used = sizeof(clean) - 1;
        memcpy(clean, p, used);
    } else {
        memcpy(clean, p, used);
    }
    if (!first_paren) {
        const char *of = cobol_find_word(p, "OF");
        const char *in = cobol_find_word(p, "IN");
        if (of || in) {
            const char *limit = of ? of : in;
            const char *tail = limit + strcspn(limit, " \t");
            while (*tail && (isalnum((unsigned char)*tail) ||
                             *tail == '_' || *tail == '-')) tail++;
            size_t length = (size_t)(tail - p);
            if (length < sizeof(clean)) {
                memset(clean, 0, sizeof(clean));
                memcpy(clean, p, length);
                end = tail;
                first_paren = strchr(p, '(');
            }
        }
    }
    const CobolNode *item = cobol_find_data(list, clean);
    if (!item) item = cobol_find_data(list, p);
    bool refmod = false;
    const char *refmod_colon = first_paren ? strchr(first_paren, ':') : NULL;
    if (refmod_colon) {
        const char *close = strchr(refmod_colon, ')');
        if (close && close < p + strlen(p)) refmod = true;
    }
    if (item) {
        if (refmod && !item->occurs) {
            cobol_emit_ref_path(emitter, item, "", list);
            aft_emit_text(emitter, " + (");
            const char *close = strchr(first_paren + 1, ':');
            cobol_emit_index_expr(emitter, list, first_paren + 1, close);
            aft_emit_text(emitter, ") - 1");
        } else {
            cobol_emit_ref_path(emitter, item, first_paren, list);
        }
    } else if (!(isalpha((unsigned char)clean[0]) || clean[0] == '_')) {
        cobol_emit_value(emitter, clean);
    } else {
        cobol_name(clean);
        aft_emit_text(emitter, "%s", clean);
    }
}

void cobol_emit_initialize_ex(Emitter *emitter, const CobolNode *item,
                                     const char *num_val,
                                     const char *alpha_val) {
    if (item->child) {
        for (const CobolNode *child = item->child; child;
             child = child->sibling)
            cobol_emit_initialize_ex(emitter, child, num_val, alpha_val);
        return;
    }
    aft_emit_indent(emitter);
    if (strcmp(item->type, "char") == 0 ||
        strcmp(item->type, "edited") == 0) {
        if (alpha_val && alpha_val[0]) {
            aft_emit_text(emitter, "aft_cobol_move_alpha(");
            cobol_emit_data_ref(emitter, item);
            aft_emit_text(emitter, ", sizeof(");
            cobol_emit_data_ref(emitter, item);
            aft_emit_text(emitter, "), ");
            cobol_emit_value(emitter, alpha_val);
            aft_emit_text(emitter, ");\n");
        } else {
            cobol_emit_data_ref(emitter, item);
            aft_emit_text(emitter, "[0] = 0;\n");
        }
    } else {
        cobol_emit_data_ref(emitter, item);
        if (num_val && num_val[0]) {
            if (item->decimal_scale > 0) {
                aft_emit_text(emitter, " = aft_cobol_assign_decimal(");
                cobol_emit_value(emitter, num_val);
                aft_emit_text(emitter, ", %d);\n", item->decimal_scale);
            } else {
                aft_emit_text(emitter, " = ");
                cobol_emit_value(emitter, num_val);
                aft_emit_text(emitter, ";\n");
            }
        } else {
            aft_emit_text(emitter, " = 0;\n");
        }
    }
}

void cobol_emit_initialize(Emitter *emitter, const CobolNode *item) {
    cobol_emit_initialize_ex(emitter, item, NULL, NULL);
}

void cobol_emit_evaluate_match(Emitter *emitter,
                                      const char *subjects,
                                      const char *values,
                                      const CobolNode *data_list) {
    char subjects_copy[512], values_copy[512];
    snprintf(subjects_copy, sizeof(subjects_copy), "%s", subjects);
    snprintf(values_copy, sizeof(values_copy), "%s", values);
    char *sc = subjects_copy, *vc = values_copy;
    bool any = false;
    for (;;) {
        char *sn = (char *)cobol_find_word(sc, "ALSO");
        char *vn = (char *)cobol_find_word(vc, "ALSO");
        char *subject_end = sn ? sn - 4 : sc + strlen(sc);
        char *value_end = vn ? vn - 4 : vc + strlen(vc);
        *subject_end = '\0';
        *value_end = '\0';
        char *subject = aft_trim(sc), *value = aft_trim(vc);
        if (any) aft_emit_text(emitter, " && ");
        const CobolNode *data = cobol_find_data(data_list, subject);
        if (data && strcmp(data->type, "char") == 0) {
            aft_emit_text(emitter, "aft_cobol_alpha_equal(");
            cobol_emit_ref(emitter, data_list, subject);
            aft_emit_text(emitter, ", %d, ",
                          data->parent ? data->storage_size : data->size - 1);
            cobol_emit_value(emitter, value);
            aft_emit_text(emitter, ")");
        } else {
            cobol_emit_ref(emitter, data_list, subject);
            aft_emit_text(emitter, " == ");
            cobol_emit_ref(emitter, data_list, value);
        }
        any = true;
        if (!sn || !vn) break;
        sc = subject_end + 4;
        vc = value_end + 4;
    }
}

const CobolNode *cobol_first_file(const CobolNode *list) {
    for (const CobolNode *n = list; n; n = n->next)
        if (n->kind == CB_FILE) return n;
    return NULL;
}

void cobol_emit_file_status(Emitter *emitter, const CobolNode *file,
                                   const CobolNode *data_list,
                                   const char *value) {
    if (!file || !file->name2[0]) return;
    const CobolNode *status = cobol_find_data(data_list, file->name2);
    if (!status) return;
    aft_emit_indent(emitter);
    aft_emit_text(emitter, "snprintf(");
    cobol_emit_data_ref(emitter, status);
    aft_emit_text(emitter, ", sizeof(");
    cobol_emit_data_ref(emitter, status);
    aft_emit_text(emitter, "), \"%%s\", \"%s\");\n", value);
}

void cobol_emit_file_path(Emitter *emitter, const CobolNode *file,
                                 const CobolNode *data_list) {
    if (!file || !file->value[0]) {
        aft_emit_text(emitter, "\"%s.dat\"", file ? file->name : "aft");
    } else if (file->value[0] == '\'' || file->value[0] == '"') {
        cobol_emit_value(emitter, file->value);
    } else {
        cobol_emit_ref(emitter, data_list, file->value);
    }
}

