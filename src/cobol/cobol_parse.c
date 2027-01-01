#define _CRT_SECURE_NO_WARNINGS
#include "cobol_internal.h"

bool cobol_in_linkage_section;
int cobol_parse_column = 1;
char cobol_current_file[128];
char cobol_copy_paths[8][1024];
int cobol_copy_path_count;
char cobol_copy_config_root[1200];
char cobol_program_id[128];
char cobol_procedure_using[16][128];
int cobol_procedure_using_count;
char cobol_preprocessor_symbols[256][128];
int cobol_preprocessor_symbol_count;
char cobol_replace_from[128][128];
char cobol_replace_to[128][128];
int cobol_replace_count;
int cobol_preprocessor_skip_depth;
bool cobol_preprocessor_skip[64];

CobolNode *cobol_node(CobolKind kind, int line) {
    CobolNode *node = calloc(1, sizeof(*node));
    if (node) {
        node->kind = kind;
        node->line = line;
        node->column = cobol_parse_column;
    }
    return node;
}

void free_cobol(CobolNode *node) {
    while (node) {
        CobolNode *next = node->next;
        free(node);
        node = next;
    }
}

char *cobol_name(char *input) {
    for (char *p = input; *p; p++) {
        if (*p == '-') *p = '_';
    }
    return input;
}

bool cobol_word(const char *text, const char *word,
                       const char **following) {
    size_t length = strlen(word);
    if (_strnicmp(text, word, length) != 0 ||
        (text[length] && isalnum((unsigned char)text[length])))
        return false;
    if (following) *following = text + length;
    return true;
}

const char *cobol_find_word(const char *text, const char *word) {
    size_t length = strlen(word);
    for (const char *p = text; *p; p++) {
        if ((p == text || isspace((unsigned char)p[-1])) &&
            _strnicmp(p, word, length) == 0 &&
            (!p[length] || !isalnum((unsigned char)p[length])))
            return p + length;
    }
    return NULL;
}

int cobol_picture_size(const char *picture) {
    int count = 0;
    bool repeat = false;
    int repeat_count = 0;
    for (const char *p = picture; *p; p++) {
        if (*p == '(') {
            repeat = true;
            repeat_count = 0;
        } else if (*p == ')') {
            count += repeat_count ? repeat_count - 1 : 0;
            repeat = false;
        } else if (repeat && isdigit((unsigned char)*p)) {
            repeat_count = repeat_count * 10 + *p - '0';
        } else if (*p == '9' || *p == 'X' || *p == 'A' ||
                   *p == 'Z' || *p == '*') {
            count++;
        }
    }
    return count > 0 ? count : 1;
}

int cobol_picture_storage_size(const char *picture) {
    int count = 0;
    for (const char *p = picture; *p; p++) {
        if (*p == '(') {
            int repeat = atoi(p + 1);
            if (count) count += repeat > 0 ? repeat - 1 : 0;
            while (*p && *p != ')') p++;
        } else if (*p == 'V' || *p == 'S') {
            continue;
        } else {
            count++;
        }
    }
    return count > 0 ? count : 1;
}

int cobol_picture_scale(const char *picture) {
    const char *dot = strchr(picture, 'V');
    if (!dot) {
        dot = strchr(picture, '.');
        if (!dot) return 0;
    }
    if (!dot) return 0;
    dot++;
    int scale = 0;
    for (; *dot; dot++) {
        if (*dot == '9') scale++;
        else if (*dot == '(') {
            scale += atoi(dot + 1) - 1;
            while (*dot && *dot != ')') dot++;
            if (!*dot) break;
        }
    }
    return scale;
}

void append_cobol(CobolNode **head, CobolNode **tail, CobolNode *node) {
    if (*tail) (*tail)->next = node;
    else *head = node;
    *tail = node;
}

void cobol_link_data(CobolNode *head) {
    CobolNode *stack[128] = {0};
    int depth = 0;
    for (CobolNode *node = head; node; node = node->next) {
        if (node->kind != CB_DATA) continue;
        while (depth > 0 && stack[depth - 1]->level >= node->level)
            depth--;
        node->parent = depth > 0 ? stack[depth - 1] : NULL;
        if (node->condition) continue;
        if (node->parent) {
            if (node->parent->last_child)
                node->parent->last_child->sibling = node;
            else
                node->parent->child = node;
            node->parent->last_child = node;
            node->parent->is_group = true;
        }
        stack[depth++] = node;
    }
}

int cobol_layout_item(CobolNode *node) {
    int own = 0;
    if (node->condition) return 0;
    if (node->child) {
        for (CobolNode *child = node->child; child; child = child->sibling) {
            int child_size = cobol_layout_item(child);
            if (!child->redefines && child_size > 0) own += child_size;
        }
    } else {
        own = node->storage_size > 0 ? node->storage_size : 1;
    }
    node->storage_size = own * (node->occurs_max > 0 ? node->occurs_max :
                                node->occurs > 0 ? node->occurs : 1);
    return node->storage_size;
}

bool cobol_overlay_type_supported(const CobolNode *node) {
    return node->is_group || strcmp(node->type, "group") == 0 ||
           strcmp(node->type, "char") == 0 ||
           strcmp(node->type, "edited") == 0 ||
           strcmp(node->type, "long") == 0 ||
           strcmp(node->type, "float") == 0 ||
           strcmp(node->type, "double") == 0 ||
           strcmp(node->type, "decimal") == 0;
}

bool cobol_overlay_compatible(const CobolNode *left,
                                     const CobolNode *right) {
    if (left->storage_size != right->storage_size ||
        !cobol_overlay_type_supported(left) ||
        !cobol_overlay_type_supported(right))
        return false;
    bool left_numeric =
        strcmp(left->type, "long") == 0 ||
        strcmp(left->type, "float") == 0 ||
        strcmp(left->type, "double") == 0 ||
        strcmp(left->type, "decimal") == 0;
    bool right_numeric =
        strcmp(right->type, "long") == 0 ||
        strcmp(right->type, "float") == 0 ||
        strcmp(right->type, "double") == 0 ||
        strcmp(right->type, "decimal") == 0;
    if (left_numeric || right_numeric)
        return left_numeric && right_numeric &&
               strcmp(left->usage, right->usage) == 0 &&
               left->decimal_scale == right->decimal_scale;
    bool left_alpha =
        strcmp(left->type, "char") == 0 ||
        strcmp(left->type, "edited") == 0 || left->is_group;
    bool right_alpha =
        strcmp(right->type, "char") == 0 ||
        strcmp(right->type, "edited") == 0 || right->is_group;
    return left_alpha && right_alpha;
}

void cobol_layout_data(CobolNode *head) {
    int overlay_id = 0;
    for (CobolNode *node = head; node; node = node->next) {
        if (node->kind == CB_DATA && !node->parent)
            cobol_layout_item(node);
    }
    for (CobolNode *node = head; node; node = node->next) {
        if (node->kind != CB_DATA || !node->redefines)
            continue;
        CobolNode *target = NULL;
        for (CobolNode *candidate = head; candidate; candidate = candidate->next)
            if (candidate->kind == CB_DATA &&
                candidate->parent == node->parent &&
                _stricmp(candidate->name, node->redefines_name) == 0) {
                target = candidate;
                break;
            }
        if (!target || !cobol_overlay_compatible(target, node))
            continue;
        int id = target->overlay_id ? target->overlay_id : ++overlay_id;
        target->overlay_id = id;
        target->overlay_primary = true;
        node->overlay_id = id;
    }
}

void cobol_resolve_file_keys(CobolNode *head) {
    for (CobolNode *file = head; file; file = file->next) {
        if (file->kind != CB_FILE || !file->value3[0]) continue;
        for (CobolNode *key = head; key; key = key->next) {
            if (key->kind != CB_DATA ||
                _stricmp(key->name, file->value3) != 0 ||
                !key->file_name[0] ||
                _stricmp(key->file_name, file->name) != 0)
                continue;
            file->key_size = key->storage_size;
            file->key_offset = 0;
            for (CobolNode *child = key->parent ? key->parent->child : NULL;
                 child && child != key; child = child->sibling)
                file->key_offset += child->storage_size;
            break;
        }
    }
}

bool cobol_parse_line(char *line, int number, int column, CobolNode **head,
                             CobolNode **tail, bool *procedure_started,
                             char *diagnostic, size_t diagnostic_size) {
    cobol_parse_column = column > 0 ? column : 1;
    char *text = aft_trim(line);
    if (!*text || text[0] == '*' || text[0] == '/') return true;
    char *period = strchr(text, '.');
    while (period && period[1] && !isspace((unsigned char)period[1]))
        period = strchr(period + 1, '.');

    if (_strnicmp(text, "LINKAGE SECTION", 15) == 0) {
        cobol_in_linkage_section = true;
        return true;
    }
    if (_strnicmp(text, "WORKING-STORAGE SECTION", 23) == 0) {
        cobol_in_linkage_section = false;
        cobol_current_file[0] = '\0';
        return true;
    }
    if (_strnicmp(text, "PROCEDURE DIVISION", 18) == 0) {
        cobol_in_linkage_section = false;
        cobol_procedure_using_count = 0;
        const char *using = cobol_find_word(text, "USING");
        while (using && cobol_procedure_using_count < 16) {
            char item[128] = {0};
            sscanf(aft_trim((char *)using), "%127s", item);
            if (!item[0]) break;
            char *dot = strrchr(item, '.');
            if (dot) *dot = '\0';
            cobol_name(item);
            snprintf(cobol_procedure_using[cobol_procedure_using_count++],
                     sizeof(cobol_procedure_using[0]), "%s", item);
            const char *next = using + strcspn(using, " \t");
            while (isspace((unsigned char)*next)) next++;
            if (!*next || *next == '.') break;
            using = next;
        }
        *procedure_started = true;
        return true;
    }
    if (_strnicmp(text, "IDENTIFICATION DIVISION", 23) == 0 ||
        _strnicmp(text, "ENVIRONMENT DIVISION", 20) == 0 ||
        _strnicmp(text, "DATA DIVISION", 13) == 0 ||
        _strnicmp(text, "FILE SECTION", 12) == 0 ||
        _strnicmp(text, "INPUT-OUTPUT SECTION", 20) == 0 ||
        _strnicmp(text, "FILE-CONTROL", 12) == 0) return true;
    if (_strnicmp(text, "PROGRAM-ID", 10) == 0) {
        char *id = aft_trim(text + 10);
        if (*id == '.') id = aft_trim(id + 1);
        sscanf(id, "%127s", cobol_program_id);
        char *dot = strrchr(cobol_program_id, '.');
        if (dot) *dot = '\0';
        cobol_name(cobol_program_id);
        return true;
    }

    if (!*procedure_started &&
        (_strnicmp(text, "ORGANIZATION ", 13) == 0 ||
         _strnicmp(text, "RECORD KEY ", 10) == 0 ||
         _strnicmp(text, "RELATIVE KEY ", 12) == 0 ||
         _strnicmp(text, "ACCESS MODE ", 12) == 0 ||
         _strnicmp(text, "FILE STATUS ", 12) == 0)) {
        CobolNode *file = NULL;
        for (CobolNode *candidate = *head; candidate;
             candidate = candidate->next)
            if (candidate->kind == CB_FILE) file = candidate;
        if (!file) {
            aft_format_error(diagnostic, diagnostic_size, number,
                             "COBOL indexed/relative file clause requires "
                             "a preceding SELECT");
            return false;
        }
        if (_strnicmp(text, "ORGANIZATION ", 13) == 0) {
            if (cobol_find_word(text, "INDEXED"))
                strcpy(file->organization, "INDEXED");
            else if (cobol_find_word(text, "RELATIVE"))
                strcpy(file->organization, "RELATIVE");
            else if (cobol_find_word(text, "SEQUENTIAL"))
                strcpy(file->organization, "SEQUENTIAL");
            else {
                aft_format_error(diagnostic, diagnostic_size, number,
                                 "unsupported COBOL file organization");
                return false;
            }
            return true;
        }
        if (_strnicmp(text, "ACCESS MODE ", 12) == 0) {
            if (!cobol_find_word(text, "SEQUENTIAL") &&
                !cobol_find_word(text, "RANDOM") &&
                !cobol_find_word(text, "DYNAMIC")) {
                aft_format_error(diagnostic, diagnostic_size, number,
                                 "unsupported COBOL ACCESS MODE");
                return false;
            }
            return true;
        }
        const char *value = cobol_find_word(text, "IS");
        if (!value) value = text + strcspn(text, " \t");
        value = aft_trim((char *)value);
        if (_strnicmp(text, "FILE STATUS ", 12) == 0) {
            sscanf(value, "%127s", file->name2);
            cobol_name(file->name2);
        } else {
            sscanf(value, "%511s", file->value3);
            cobol_name(file->value3);
        }
        return true;
    }

    const char *organization = cobol_find_word(text, "ORGANIZATION");
    if (organization && !*procedure_started &&
        _strnicmp(text, "SELECT ", 7) != 0) {
        CobolNode *file = *tail;
        while (file && file->kind != CB_FILE) file = file->next;
        if (file && *tail) {
            CobolNode *target = *head;
            file = NULL;
            while (target) {
                if (target->kind == CB_FILE) file = target;
                target = target->next;
            }
            if (file) {
                if (_strnicmp(organization, "IS INDEXED", 10) == 0)
                    strcpy(file->organization, "INDEXED");
                else if (_strnicmp(organization, "IS RELATIVE", 11) == 0)
                    strcpy(file->organization, "RELATIVE");
                else {
                    aft_format_error(diagnostic, diagnostic_size, number,
                                     "unsupported COBOL file organization");
                    return false;
                }
                if (!*procedure_started &&
                    (_strnicmp(text, "RECORD KEY", 10) == 0 ||
                     _strnicmp(text, "RELATIVE KEY", 12) == 0 ||
                     _strnicmp(text, "ACCESS MODE", 11) == 0 ||
                     _strnicmp(text, "FILE STATUS", 11) == 0)) {
                    CobolNode *file = NULL;
                    for (CobolNode *candidate = *head; candidate;
                         candidate = candidate->next)
                        if (candidate->kind == CB_FILE) file = candidate;
                    if (!file) {
                        aft_format_error(diagnostic, diagnostic_size, number,
                                         "COBOL file clause requires a preceding SELECT");
                        return false;
                    }
                    if (_strnicmp(text, "ACCESS MODE", 11) == 0) return true;
                    const char *is = cobol_find_word(text, "IS");
                    if (!is) is = text + strcspn(text, " \t");
                    if (_strnicmp(text, "FILE STATUS", 11) == 0)
                        sscanf(aft_trim((char *)is), "%127s", file->name2);
                    else {
                        if (_strnicmp(aft_trim((char *)is), "IS ", 3) == 0) is += 3;
                        sscanf(aft_trim((char *)is), "%511s", file->value3);
                    }
                    return true;
                }
            }
        }
        if (cobol_find_word(text, "KEY")) {
            const char *key = cobol_find_word(text, "RECORD KEY");
            if (!key) key = cobol_find_word(text, "RELATIVE KEY");
            if (file && key) {
                key = aft_trim((char *)key);
                if (_strnicmp(key, "IS ", 3) == 0) key += 3;
                sscanf(key, "%127s", file->value3);
            }
        }
        if (file) return true;
        aft_format_error(diagnostic, diagnostic_size, number,
                         "COBOL indexed/relative ORGANIZATION requires a preceding SELECT");
        return false;
    }
    if (_strnicmp(text, "SELECT ", 7) == 0) {
        CobolNode *file = cobol_node(CB_FILE, number);
        sscanf(text + 7, "%127s", file->name);
        char *file_dot = strrchr(file->name, '.');
        if (file_dot && !file_dot[1]) *file_dot = '\0';
        const char *assign = cobol_find_word(text + 7, "ASSIGN");
        if (assign) {
            assign = aft_trim((char *)assign);
            if ((_strnicmp(assign, "TO ", 3) == 0)) assign += 3;
            char path[256] = {0};
            sscanf(aft_trim((char *)assign), "%255s", path);
            snprintf(file->value, sizeof(file->value), "%s", path);
        }
        const char *status = cobol_find_word(text, "FILE STATUS");
        if (status) {
            status = aft_trim((char *)status);
            if (_strnicmp(status, "IS ", 3) == 0) status += 3;
            sscanf(status, "%127s", file->name2);
        }
        if (cobol_find_word(text, "INDEXED"))
            strcpy(file->organization, "INDEXED");
        else if (cobol_find_word(text, "RELATIVE"))
            strcpy(file->organization, "RELATIVE");
        const char *key = cobol_find_word(text, "RECORD KEY");
        if (!key) key = cobol_find_word(text, "RELATIVE KEY");
        if (key) {
            key = aft_trim((char *)key);
            if (_strnicmp(key, "IS ", 3) == 0) key += 3;
            sscanf(key, "%511s", file->value3);
        }
        char *dot = strrchr(file->value, '.');
        if (dot && !dot[1]) *dot = '\0';
        cobol_name(file->name);
        append_cobol(head, tail, file);
        return true;
    }
    if (_strnicmp(text, "FD ", 3) == 0 || _strnicmp(text, "SD ", 3) == 0) {
        sscanf(text + 3, "%127s", cobol_current_file);
        char *dot = strrchr(cobol_current_file, '.');
        if (dot && !dot[1]) *dot = '\0';
        cobol_name(cobol_current_file);
        return true;
    }

    if (!*procedure_started && isdigit((unsigned char)text[0])) {
        int level = atoi(text);
        char *name_end = text;
        while (isdigit((unsigned char)*name_end)) name_end++;
        if (!*name_end) return true;
        char *name = aft_trim(name_end);
        char *end_name = name;
        while (*end_name && !isspace((unsigned char)*end_name) &&
               *end_name != '.')
            end_name++;
        char saved = *end_name;
        *end_name = '\0';
        CobolNode *node = cobol_node(CB_DATA, number);
        snprintf(node->file_name, sizeof(node->file_name), "%s",
                 cobol_current_file);
        node->linkage = cobol_in_linkage_section;
        node->level = level;
        strncpy(node->name, name, sizeof(node->name) - 1);
        cobol_name(node->name);
        if (_stricmp(node->name, "FILLER") == 0)
            snprintf(node->name, sizeof(node->name), "FILLER_%d", number);
        *end_name = saved;
        char *rest = aft_trim(end_name);
        char *pic_keyword = (char *)cobol_find_word(rest, "PIC");
        if (!pic_keyword) pic_keyword = (char *)cobol_find_word(rest, "PICTURE");
        if (level == 88) {
            node->condition = true;
            strcpy(node->type, "condition");
            const char *value_keyword = cobol_find_word(rest, "VALUE");
            if (!value_keyword) value_keyword =
                cobol_find_word(rest, "VALUES");
            if (value_keyword)
                strncpy(node->value, aft_trim((char *)value_keyword),
                        sizeof(node->value) - 1);
            char *value_period = strrchr(node->value, '.');
            if (value_period && !value_period[1]) *value_period = '\0';
            cobol_name(node->name);
            append_cobol(head, tail, node);
            return true;
        }
        const char *occurs = cobol_find_word(rest, "OCCURS");
        if (occurs) {
            char *occurs_text = aft_trim((char *)occurs);
            char *first_end = NULL;
            long first = strtol(occurs_text, &first_end, 10);
            node->occurs_min = (int)first;
            const char *to = first_end ? cobol_find_word(first_end, "TO") : NULL;
            const char *depending =
                cobol_find_word(occurs_text, "DEPENDING ON");
            if (to && depending) {
                char *max_end = NULL;
                long maximum = strtol(aft_trim((char *)to), &max_end, 10);
                if (maximum < 1 || maximum < first || first < 0 || !max_end) {
                    aft_format_error(diagnostic, diagnostic_size, number,
                                     "COBOL variable/ranged OCCURS DEPENDING ON range must have "
                                     "an integer minimum and a finite maximum");
                    free(node);
                    return false;
                }
                node->occurs_min = (int)first;
                node->occurs_max = (int)maximum;
                node->occurs = node->occurs_max;
                sscanf(aft_trim((char *)depending), "%127s", node->value3);
                char *dot = strrchr(node->value3, '.');
                if (dot) *dot = '\0';
                cobol_name(node->value3);
                node->variable_occurs = true;
                if (!node->value3[0]) {
                    aft_format_error(diagnostic, diagnostic_size, number,
                                     "COBOL OCCURS DEPENDING ON requires a "
                                     "numeric control item");
                    free(node);
                    return false;
                }
            } else if (depending) {
                aft_format_error(
                    diagnostic, diagnostic_size, number,
                    "COBOL variable/ranged OCCURS DEPENDING ON without a finite upper bound "
                    "cannot be represented by portable C/C++ storage");
                free(node);
                return false;
            } else {
                node->occurs = (int)first;
                node->occurs_min = node->occurs;
                node->occurs_max = node->occurs;
            }
            if (node->occurs < 1 && !node->variable_occurs) {
                aft_format_error(diagnostic, diagnostic_size, number,
                                 "COBOL OCCURS count must be a positive integer");
                free(node);
                return false;
            }
            if (!first_end || first_end == occurs_text || first != (long)(int)first) {
                aft_format_error(diagnostic, diagnostic_size, number,
                                 "COBOL OCCURS count must be an integer");
                free(node);
                return false;
            }
        }
        const char *indexed_by = cobol_find_word(rest, "INDEXED BY");
        if (indexed_by) sscanf(aft_trim((char *)indexed_by), "%127s",
                               node->name2);
        const char *redefines = cobol_find_word(rest, "REDEFINES");
        if (redefines) {
            node->redefines = true;
            sscanf(aft_trim((char *)redefines), "%127s",
                   node->redefines_name);
            char *redefines_end = strrchr(node->redefines_name, '.');
            if (redefines_end && !redefines_end[1]) *redefines_end = '\0';
            cobol_name(node->redefines_name);
        }
        if (!pic_keyword) {
            bool is_comp1 = cobol_find_word(rest, "COMP-1") != NULL;
            bool is_comp2 = cobol_find_word(rest, "COMP-2") != NULL;
            if (is_comp1 || is_comp2) {
                strcpy(node->usage, is_comp1 ? "COMP-1" : "COMP-2");
                strcpy(node->type, is_comp1 ? "float" : "double");
                node->storage_size = is_comp1 ? 4 : 8;
                char *val = NULL;
                for (char *p = rest; *p; p++) {
                    if (_strnicmp(p, "VALUE", 5) == 0 &&
                        (p == rest || isspace((unsigned char)p[-1]))) {
                        val = p;
                        break;
                    }
                }
                if (val) {
                    char *text = aft_trim(val + 5);
                    if (_strnicmp(text, "IS ", 3) == 0)
                        text = aft_trim(text + 3);
                    size_t tl = strlen(text);
                    if (tl && text[tl - 1] == '.') text[tl - 1] = '\0';
                    strncpy(node->value, text, sizeof(node->value) - 1);
                }
                append_cobol(head, tail, node);
                return true;
            }
            node->is_group = true;
            strcpy(node->type, "group");
            append_cobol(head, tail, node);
            return true;
        }
        char *picture = aft_trim(pic_keyword);
        char *end = picture;
        while (*end && !isspace((unsigned char)*end)) end++;
        char *clauses = end;
        if (*end) {
            *end = '\0';
            clauses = aft_trim(end + 1);
        } else {
            clauses = end;
        }
        size_t picture_length = strlen(picture);
        if (picture_length && picture[picture_length - 1] == '.')
            picture[picture_length - 1] = '\0';
        strncpy(node->picture, picture, sizeof(node->picture) - 1);
        if (strchr(picture, 'E') || strchr(picture, 'e') ||
            (strchr(picture, '+') && strchr(picture, 'E'))) {
            aft_format_error(
                diagnostic, diagnostic_size, number,
                "unsupported COBOL PIC category: floating-point PIC "
                "(E/exponent) is not representable by "
                "the bounded fixed-decimal runtime; define an explicit "
                "binary/fixed conversion manually");
            free(node);
            return false;
        }
        if (strchr(picture, 'P') || strchr(picture, 'p')) {
            aft_format_error(
                diagnostic, diagnostic_size, number,
                "COBOL assumed-position scaling (P in PIC) requires manual "
                "conversion because it has no declared physical digits");
            free(node);
            return false;
        }
        if (strchr(picture, 'N') || strchr(picture, 'n')) {
            aft_format_error(
                diagnostic, diagnostic_size, number,
                "COBOL NATIONAL/DBCS PIC (N) is unsupported: no encoding and "
                "collating sequence can be selected portably; migrate using an "
                "explicit UTF-16/UTF-32 ABI policy");
            free(node);
            return false;
        }
        int currency_symbols = 0, plus_symbols = 0, minus_symbols = 0;
        for (const char *symbol = picture; *symbol; symbol++) {
            int copies = symbol[1] == '(' ? atoi(symbol + 2) : 1;
            if (copies < 1) copies = 1;
            if (*symbol == '$') currency_symbols += copies;
            if (*symbol == '+') plus_symbols += copies;
            if (*symbol == '-') minus_symbols += copies;
        }
        if (currency_symbols > 1 || plus_symbols > 1 || minus_symbols > 1) {
            aft_format_error(
                diagnostic, diagnostic_size, number,
                "COBOL floating insertion PIC uses implementation-sensitive "
                "replacement/currency placement; convert to an explicit edited "
                "layout or implement a checked locale policy manually");
            free(node);
            return false;
        }
        for (const char *usage = clauses; *usage; usage++) {
            if (cobol_word(usage, "PACKED-DECIMAL", NULL)) {
                strcpy(node->usage, "PACKED-DECIMAL");
                break;
            }
            if (cobol_word(usage, "COMP-3", NULL)) {
                strcpy(node->usage, "COMP-3");
                break;
            }
            if (cobol_word(usage, "COMP", NULL)) {
                strcpy(node->usage, "COMP");
                break;
            }
            if (cobol_word(usage, "BINARY", NULL)) {
                strcpy(node->usage, "BINARY");
                break;
            }
            if (cobol_word(usage, "DISPLAY", NULL)) {
                strcpy(node->usage, "DISPLAY");
                break;
            }
        }
        if (!node->usage[0]) strcpy(node->usage, "DISPLAY");
        node->blank_when_zero =
            cobol_find_word(clauses, "BLANK WHEN ZERO") != NULL;
        node->sign_leading =
            cobol_find_word(clauses, "SIGN LEADING") != NULL ||
            (cobol_find_word(clauses, "SIGN") &&
             cobol_find_word(clauses, "LEADING"));
        node->sign_trailing =
            cobol_find_word(clauses, "SIGN TRAILING") != NULL ||
            (cobol_find_word(clauses, "SIGN") &&
             cobol_find_word(clauses, "TRAILING"));
        if ((node->sign_leading || node->sign_trailing) &&
            !cobol_find_word(clauses, "SEPARATE")) {
            aft_format_error(
                diagnostic, diagnostic_size, number,
                "COBOL embedded/overpunched SIGN encoding is machine- and "
                "collation-dependent; use SIGN ... SEPARATE or an explicit "
                "manual conversion");
            free(node);
            return false;
        }
        if ((cobol_find_word(clauses, "NATIONAL") ||
             cobol_find_word(clauses, "NATIONAL-OF")) &&
            strcmp(node->usage, "DISPLAY") == 0) {
            aft_format_error(
                diagnostic, diagnostic_size, number,
                "COBOL NATIONAL USAGE encoding is unsupported without an "
                "explicit portable code-page/ABI contract");
            free(node);
            return false;
        }
        if ((strpbrk(picture, "Z*+-$,./B0") != NULL ||
             strstr(picture, "CR") != NULL ||
             strstr(picture, "DB") != NULL) &&
            strchr(picture, 'X') == NULL && strchr(picture, 'A') == NULL) {
            strcpy(node->type, "edited");
            node->is_edited = true;
            node->size = cobol_picture_storage_size(picture) + 1;
            node->storage_size = node->size - 1;
            node->decimal_scale = cobol_picture_scale(picture);
            node->picture_digits = cobol_picture_size(picture);
        } else if (strchr(picture, 'X') || strchr(picture, 'A')) {
            strcpy(node->type, "char");
            node->size = cobol_picture_size(picture) + 1;
            node->storage_size = node->size - 1;
        } else if (strchr(picture, 'V')) {
            strcpy(node->type, "decimal");
            node->decimal_scale = cobol_picture_scale(picture);
            node->picture_digits = cobol_picture_size(picture);
            node->storage_size =
                cobol_picture_storage_size(picture) +
                (node->sign_leading || node->sign_trailing ? 1 : 0);
        } else {
            strcpy(node->type, "long");
            node->picture_digits = cobol_picture_size(picture);
            node->storage_size =
                cobol_picture_storage_size(picture) +
                (node->sign_leading || node->sign_trailing ? 1 : 0);
        }
        if (strcmp(node->usage, "PACKED-DECIMAL") == 0 ||
            strcmp(node->usage, "COMP-3") == 0)
            node->storage_size = (node->picture_digits + 2) / 2;
        else if (strcmp(node->usage, "COMP") == 0 ||
                 strcmp(node->usage, "BINARY") == 0)
            node->storage_size = node->picture_digits <= 4 ? 2 :
                                 node->picture_digits <= 9 ? 4 : 8;
        char *index_period = strrchr(node->name2, '.');
        if (index_period && !index_period[1]) *index_period = '\0';
        cobol_name(node->name2);
        char *value = NULL;
        for (char *p = clauses; *p; p++) {
            if (_strnicmp(p, "VALUE", 5) == 0 &&
                (p == clauses || isspace((unsigned char)p[-1]))) {
                value = p;
                break;
            }
        }
        if (value) {
            strncpy(node->value, aft_trim(value + 5),
                    sizeof(node->value) - 1);
            char *value_end = strrchr(node->value, '.');
            if (value_end && !value_end[1]) *value_end = '\0';
        }
        append_cobol(head, tail, node);
        return true;
    }

    if (!_strnicmp(text, "STOP RUN", 8)) {
        append_cobol(head, tail, cobol_node(CB_STOP, number));
        return true;
    }
    if (_stricmp(text, "ELSE") == 0) {
        append_cobol(head, tail, cobol_node(CB_ELSE, number));
        return true;
    }
    if (_stricmp(text, "END-IF") == 0 || _stricmp(text, "END-IF.") == 0) {
        append_cobol(head, tail, cobol_node(CB_ENDIF, number));
        return true;
    }
    if (_strnicmp(text, "END-READ", 8) == 0 ||
        _strnicmp(text, "END-WRITE", 9) == 0 ||
        _strnicmp(text, "END-REWRITE", 11) == 0 ||
        _strnicmp(text, "END-CALL", 8) == 0 ||
        _strnicmp(text, "END-START", 9) == 0 ||
        _strnicmp(text, "END-DELETE", 10) == 0 ||
        _strnicmp(text, "END-UNSTRING", 12) == 0 ||
        _strnicmp(text, "END-RETURN", 10) == 0 ||
        _stricmp(text, "END-SEARCH") == 0 ||
        _stricmp(text, "END-SEARCH.") == 0) {
        CobolKind kind =
            _strnicmp(text, "END-READ", 8) == 0 ? CB_ENDREAD :
            _strnicmp(text, "END-WRITE", 9) == 0 ? CB_ENDWRITE :
            _strnicmp(text, "END-REWRITE", 11) == 0 ? CB_ENDREWRITE :
            _strnicmp(text, "END-CALL", 8) == 0 ? CB_ENDCALL :
            _strnicmp(text, "END-START", 9) == 0 ? CB_ENDSTART :
            _strnicmp(text, "END-DELETE", 10) == 0 ? CB_ENDDELETE :
            _strnicmp(text, "END-UNSTRING", 12) == 0 ? CB_ENDUNSTRING :
            _strnicmp(text, "END-RETURN", 10) == 0 ? CB_ENDRETURN :
            CB_ENDSEARCH;
        append_cobol(head, tail, cobol_node(kind, number));
        return true;
    }
    if (_stricmp(text, "AT END") == 0 || _stricmp(text, "AT END.") == 0 ||
        _stricmp(text, "NOT AT END") == 0 ||
        _stricmp(text, "NOT AT END.") == 0) {
        if (*tail && (((*tail)->kind == CB_READ ||
                        (*tail)->kind == CB_START ||
                        (*tail)->kind == CB_RETURN) ||
                       (*tail)->kind == CB_DELETE)) {
            (*tail)->condition = true;
            (*tail)->condition_not = _strnicmp(text, "NOT ", 4) == 0;
            return true;
        }
        append_cobol(head, tail, cobol_node(CB_AT_END, number));
        return true;
    }
    if (_stricmp(text, "ON OVERFLOW") == 0 ||
        _stricmp(text, "ON OVERFLOW.") == 0 ||
        _stricmp(text, "NOT ON OVERFLOW") == 0 ||
        _stricmp(text, "NOT ON OVERFLOW.") == 0) {
        if (*tail && (*tail)->kind == CB_UNSTRING) {
            (*tail)->condition = true;
            (*tail)->condition_not = _strnicmp(text, "NOT ", 4) == 0;
            return true;
        }
    }
    if (_stricmp(text, "NOT INVALID KEY") == 0 ||
        _stricmp(text, "NOT INVALID KEY.") == 0 ||
        _stricmp(text, "INVALID KEY") == 0 ||
        _stricmp(text, "INVALID KEY.") == 0 ||
        _stricmp(text, "ON EXCEPTION") == 0 ||
        _stricmp(text, "ON EXCEPTION.") == 0 ||
        _stricmp(text, "NOT ON EXCEPTION") == 0 ||
        _stricmp(text, "NOT ON EXCEPTION.") == 0) {
        if (*tail && ((*tail)->kind == CB_READ ||
                      (*tail)->kind == CB_WRITE ||
                      (*tail)->kind == CB_REWRITE ||
                      (*tail)->kind == CB_START ||
                      (*tail)->kind == CB_DELETE ||
                      (*tail)->kind == CB_CALL)) {
            (*tail)->condition = true;
            (*tail)->condition_not = _strnicmp(text, "NOT ", 4) == 0;
            return true;
        }
    }
    if (_strnicmp(text, "CONTINUE", 8) == 0) {
        append_cobol(head, tail, cobol_node(CB_CONTINUE, number));
        return true;
    }
    if (_strnicmp(text, "GOBACK", 6) == 0) {
        append_cobol(head, tail, cobol_node(CB_GOBACK, number));
        return true;
    }
    if (_strnicmp(text, "EXIT", 4) == 0) {
        CobolNode *exit = cobol_node(CB_EXIT, number);
        strncpy(exit->value, aft_trim(text + 4), sizeof(exit->value) - 1);
        append_cobol(head, tail, exit);
        return true;
    }
    if (_strnicmp(text, "GO TO ", 6) == 0) {
        CobolNode *go = cobol_node(CB_GOTO, number);
        strncpy(go->name, aft_trim(text + 6), sizeof(go->name) - 1);
        char *end = strrchr(go->name, '.');
        if (end && !end[1]) *end = '\0';
        cobol_name(go->name);
        append_cobol(head, tail, go);
        return true;
    }
    if (_strnicmp(text, "OPEN ", 5) == 0 ||
        _strnicmp(text, "CLOSE ", 6) == 0 ||
        _strnicmp(text, "READ ", 5) == 0 ||
        _strnicmp(text, "WRITE ", 6) == 0 ||
        _strnicmp(text, "REWRITE ", 8) == 0 ||
        _strnicmp(text, "DELETE ", 7) == 0 ||
        _strnicmp(text, "START ", 6) == 0) {
        CobolKind kind = _strnicmp(text, "OPEN", 4) == 0 ? CB_OPEN :
                         _strnicmp(text, "CLOSE", 5) == 0 ? CB_CLOSE :
                         _strnicmp(text, "READ", 4) == 0 ? CB_READ :
                         _strnicmp(text, "WRITE", 5) == 0 ? CB_WRITE :
                         _strnicmp(text, "REWRITE", 7) == 0 ? CB_REWRITE :
                         _strnicmp(text, "DELETE", 6) == 0 ? CB_DELETE :
                         CB_START;
        char *rest = strchr(text, ' ');
        CobolNode *fileop = cobol_node(kind, number);
        strncpy(fileop->value, rest ? aft_trim(rest) : "",
                sizeof(fileop->value) - 1);
        char *end = strrchr(fileop->value, '.');
        if (end && !end[1]) *end = '\0';
        fileop->condition = cobol_find_word(fileop->value, "AT END") != NULL ||
                            cobol_find_word(fileop->value, "INVALID KEY") != NULL;
        if (fileop->condition) {
            fileop->condition_not =
                cobol_find_word(fileop->value, "NOT AT END") != NULL ||
                cobol_find_word(fileop->value, "NOT INVALID KEY") != NULL;
            char *scope = (char *)cobol_find_word(fileop->value, "AT END");
            int keyword_length = 6;
            if (!scope) {
                scope = (char *)cobol_find_word(fileop->value, "INVALID KEY");
                keyword_length = 11;
            }
            if (scope) scope -= keyword_length;
            if (scope && fileop->condition_not) {
                while (scope > fileop->value &&
                       isspace((unsigned char)scope[-1])) scope--;
                if (scope >= fileop->value + 3 &&
                    _strnicmp(scope - 3, "NOT", 3) == 0)
                    scope -= 3;
            }
            if (scope) {
                while (scope > fileop->value &&
                       isspace((unsigned char)scope[-1])) scope--;
                *scope = '\0';
            }
        }
        append_cobol(head, tail, fileop);
        return true;
    }

    CobolNode *node = NULL;
    if (_strnicmp(text, "SEARCH ALL ", 11) == 0) {
        node = cobol_node(CB_SEARCH_ALL, number);
        strncpy(node->value, aft_trim(text + 11), sizeof(node->value) - 1);
    } else if (_strnicmp(text, "SEARCH ", 7) == 0) {
        node = cobol_node(CB_SEARCH, number);
        strncpy(node->value, aft_trim(text + 7), sizeof(node->value) - 1);
    } else if (_strnicmp(text, "SORT ", 5) == 0) {
        node = cobol_node(CB_SORT, number);
        strncpy(node->value, aft_trim(text + 5), sizeof(node->value) - 1);
    } else if (_strnicmp(text, "MERGE ", 6) == 0) {
        node = cobol_node(CB_MERGE, number);
        strncpy(node->value, aft_trim(text + 6), sizeof(node->value) - 1);
    } else if (_strnicmp(text, "RELEASE ", 8) == 0) {
        node = cobol_node(CB_RELEASE, number);
        strncpy(node->value, aft_trim(text + 8), sizeof(node->value) - 1);
    } else if (_strnicmp(text, "RETURN ", 7) == 0) {
        node = cobol_node(CB_RETURN, number);
        strncpy(node->value, aft_trim(text + 7), sizeof(node->value) - 1);
        node->condition = cobol_find_word(node->value, "AT END") != NULL;
        node->condition_not =
            cobol_find_word(node->value, "NOT AT END") != NULL;
    } else if (_strnicmp(text, "EVALUATE ", 9) == 0) {
        node = cobol_node(CB_EVALUATE, number);
        strncpy(node->value, aft_trim(text + 9), sizeof(node->value) - 1);
    } else if (_strnicmp(text, "WHEN OTHER", 10) == 0) {
        node = cobol_node(CB_WHEN_OTHER, number);
        char *rest = aft_trim(text + 10);
        if (*rest && *rest != '.') {
            append_cobol(head, tail, node);
            return cobol_parse_line(rest, number, column, head, tail,
                                    procedure_started, diagnostic, diagnostic_size);
        }
    } else if (_strnicmp(text, "WHEN ", 5) == 0) {
        node = cobol_node(CB_WHEN, number);
        char *rest = aft_trim(text + 5);
        static const char *const verbs[] = {
            "MOVE ", "DISPLAY ", "ADD ", "SUBTRACT ", "MULTIPLY ", "DIVIDE ",
            "COMPUTE ", "PERFORM ", "SET ", "INITIALIZE ", "STRING ",
            "UNSTRING ", "INSPECT ", "CALL ", "GO ", "STOP ", "EXIT ",
            "CONTINUE", "IF "
        };
        char *inline_stmt = NULL;
        bool in_q = false;
        for (char *p = rest; *p && !inline_stmt; p++) {
            if (*p == '\'' || *p == '"') { in_q = !in_q; continue; }
            if (in_q || p == rest || !isspace((unsigned char)p[-1])) continue;
            for (size_t vi = 0; vi < sizeof(verbs) / sizeof(verbs[0]); vi++) {
                size_t vl = strlen(verbs[vi]);
                if (_strnicmp(p, verbs[vi], vl) == 0) {
                    inline_stmt = p;
                    break;
                }
            }
        }
        if (inline_stmt) {
            char saved_cond[256] = {0};
            size_t clen = (size_t)(inline_stmt - rest);
            if (clen >= sizeof(saved_cond)) clen = sizeof(saved_cond) - 1;
            memcpy(saved_cond, rest, clen);
            saved_cond[clen] = '\0';
            strncpy(node->value, aft_trim(saved_cond), sizeof(node->value) - 1);
            append_cobol(head, tail, node);
            return cobol_parse_line(inline_stmt, number, column, head, tail,
                                    procedure_started, diagnostic, diagnostic_size);
        }
        strncpy(node->value, rest, sizeof(node->value) - 1);
    } else if (_strnicmp(text, "END-EVALUATE", 12) == 0) {
        node = cobol_node(CB_END_EVALUATE, number);
    } else if (_strnicmp(text, "END-PERFORM", 11) == 0) {
        node = cobol_node(CB_ENDPERFORM, number);
    } else if (_strnicmp(text, "CALL ", 5) == 0) {
        node = cobol_node(CB_CALL, number);
        strncpy(node->value, aft_trim(text + 5), sizeof(node->value) - 1);
        node->condition =
            cobol_find_word(node->value, "ON EXCEPTION") != NULL;
        node->condition_not =
            cobol_find_word(node->value, "NOT ON EXCEPTION") != NULL;
    } else if (_strnicmp(text, "STRING ", 7) == 0) {
        node = cobol_node(CB_STRING, number);
        strncpy(node->value, aft_trim(text + 7), sizeof(node->value) - 1);
    } else if (_strnicmp(text, "UNSTRING ", 9) == 0) {
        node = cobol_node(CB_UNSTRING, number);
        strncpy(node->value, aft_trim(text + 9), sizeof(node->value) - 1);
        node->condition = cobol_find_word(node->value, "ON OVERFLOW") != NULL;
        node->condition_not =
            cobol_find_word(node->value, "NOT ON OVERFLOW") != NULL;
        if (node->condition) {
            const char *scope = cobol_find_word(node->value, "ON OVERFLOW");
            if (scope) {
                char *at = (char *)scope - 11;
                if (node->condition_not && at >= node->value + 4) at -= 4;
                while (at > node->value &&
                       isspace((unsigned char)at[-1])) at--;
                if (at >= node->value) *at = '\0';
            }
        }
    } else if (_strnicmp(text, "INSPECT ", 8) == 0) {
        node = cobol_node(CB_INSPECT, number);
        strncpy(node->value, aft_trim(text + 8), sizeof(node->value) - 1);
    } else if (_strnicmp(text, "INITIALIZE ", 11) == 0) {
        node = cobol_node(CB_INITIALIZE, number);
        strncpy(node->value, aft_trim(text + 11), sizeof(node->value) - 1);
    } else if (_strnicmp(text, "SET ", 4) == 0) {
        node = cobol_node(CB_SET, number);
        strncpy(node->value, aft_trim(text + 4), sizeof(node->value) - 1);
    } else if (_strnicmp(text, "DISPLAY ", 8) == 0) {
        node = cobol_node(CB_DISPLAY, number);
        strncpy(node->value, aft_trim(text + 8), sizeof(node->value) - 1);
        const char *upon = cobol_find_word(node->value, "UPON");
        if (upon) {
            strncpy(node->name, aft_trim((char *)upon),
                    sizeof(node->name) - 1);
            char *at = (char *)cobol_find_word(node->value, "UPON");
            if (at) {
                at -= 4;
                while (at > node->value && isspace((unsigned char)at[-1])) at--;
                *at = '\0';
            }
        }
        char *no_advance = node->value;
        while ((no_advance = strstr(no_advance, "WITH NO ADVANCING")) != NULL) {
            if (no_advance == node->value ||
                isspace((unsigned char)no_advance[-1])) {
                *no_advance = '\0';
                node->no_advance = true;
                break;
            }
            no_advance++;
        }
    } else if (_strnicmp(text, "ACCEPT ", 7) == 0) {
        node = cobol_node(CB_ACCEPT, number);
        if (!node) {
            aft_format_error(diagnostic, diagnostic_size, number, "out of memory");
            return false;
        }
        strncpy(node->name, aft_trim(text + 7), sizeof(node->name) - 1);
        const char *from = cobol_find_word(node->name, "FROM");
        if (from) {
            char *at = (char *)cobol_find_word(node->name, "FROM") - 4;
            while (at > node->name && isspace((unsigned char)at[-1])) at--;
            strncpy(node->value, aft_trim((char *)from),
                    sizeof(node->value) - 1);
            *at = '\0';
        }
    } else if (_strnicmp(text, "MOVE ", 5) == 0) {
        char *to = NULL;
        for (char *p = text + 5; *p; p++)
            if (_strnicmp(p, " TO ", 4) == 0) to = p;
        if (!to) {
            aft_format_error(diagnostic, diagnostic_size, number,
                             "MOVE requires TO");
            return false;
        }
        *to = '\0';
        node = cobol_node(_strnicmp(text + 5, "CORRESPONDING ", 14) == 0
                              ? CB_MOVE_CORRESPONDING : CB_MOVE, number);
        if (node->kind == CB_MOVE_CORRESPONDING) {
            char *corr = aft_trim(text + 5 + 14);
            strncpy(node->value, aft_trim(corr), sizeof(node->value) - 1);
            strncpy(node->name, aft_trim(to + 4), sizeof(node->name) - 1);
        } else {
        strncpy(node->value, aft_trim(text + 5), sizeof(node->value) - 1);
        strncpy(node->name, aft_trim(to + 4), sizeof(node->name) - 1);
        }
    } else if (_strnicmp(text, "COMPUTE ", 8) == 0) {
        char *equals = strchr(text + 8, '=');
        if (!equals) {
            aft_format_error(diagnostic, diagnostic_size, number,
                             "COMPUTE requires '='");
            return false;
        }
        *equals = '\0';
        node = cobol_node(CB_COMPUTE, number);
        strncpy(node->name, aft_trim(text + 8), sizeof(node->name) - 1);
        strncpy(node->value, aft_trim(equals + 1), sizeof(node->value) - 1);
    } else if (_strnicmp(text, "ADD ", 4) == 0) {
        char *to = NULL;
        for (char *p = text + 4; *p; p++)
            if (_strnicmp(p, " TO ", 4) == 0) {
                to = p;
                break;
            }
        if (!to) {
            aft_format_error(diagnostic, diagnostic_size, number,
                             "ADD requires TO");
            return false;
        }
        *to = '\0';
        node = cobol_node(CB_ADD, number);
        strncpy(node->value, aft_trim(text + 4), sizeof(node->value) - 1);
        strncpy(node->name, aft_trim(to + 4), sizeof(node->name) - 1);
    } else if (_strnicmp(text, "SUBTRACT ", 9) == 0) {
        char *from = NULL;
        for (char *p = text + 9; *p; p++)
            if (_strnicmp(p, " FROM ", 6) == 0) {
                from = p;
                break;
            }
        if (!from) {
            aft_format_error(diagnostic, diagnostic_size, number,
                             "SUBTRACT requires FROM");
            return false;
        }
        *from = '\0';
        node = cobol_node(CB_SUBTRACT, number);
        strncpy(node->value, aft_trim(text + 9), sizeof(node->value) - 1);
        strncpy(node->name, aft_trim(from + 6), sizeof(node->name) - 1);
    } else if (_strnicmp(text, "MULTIPLY ", 9) == 0) {
        char *by = NULL;
        for (char *p = text + 9; *p; p++)
            if (_strnicmp(p, " BY ", 4) == 0) {
                by = p;
                break;
            }
        if (!by) {
            aft_format_error(diagnostic, diagnostic_size, number,
                             "MULTIPLY requires BY");
            return false;
        }
        *by = '\0';
        node = cobol_node(CB_MULTIPLY, number);
        strncpy(node->value, aft_trim(text + 9), sizeof(node->value) - 1);
        strncpy(node->name, aft_trim(by + 4), sizeof(node->name) - 1);
    } else if (_strnicmp(text, "DIVIDE ", 7) == 0) {
        char *into = NULL;
        for (char *p = text + 7; *p; p++)
            if (_strnicmp(p, " INTO ", 6) == 0) {
                into = p;
                break;
            }
        if (!into) {
            aft_format_error(diagnostic, diagnostic_size, number,
                             "DIVIDE requires INTO");
            return false;
        }
        *into = '\0';
        node = cobol_node(CB_DIVIDE, number);
        strncpy(node->value, aft_trim(text + 7), sizeof(node->value) - 1);
        strncpy(node->name, aft_trim(into + 6), sizeof(node->name) - 1);
    } else if (_strnicmp(text, "PERFORM VARYING ", 15) == 0) {
        node = cobol_node(CB_PERFORM_VARYING, number);
        strncpy(node->value, aft_trim(text + 15), sizeof(node->value) - 1);
        node->test_after = cobol_find_word(text, "TEST AFTER") != NULL;
    } else if (_strnicmp(text, "PERFORM UNTIL ", 14) == 0) {
        node = cobol_node(CB_PERFORM_UNTIL, number);
        strncpy(node->value, aft_trim(text + 14), sizeof(node->value) - 1);
        node->test_after = cobol_find_word(text, "TEST AFTER") != NULL;
    } else if (_strnicmp(text, "PERFORM WITH TEST ", 18) == 0) {
        node = cobol_node(CB_PERFORM_UNTIL, number);
        char *rest = aft_trim(text + 18);
        node->test_after = _strnicmp(rest, "AFTER ", 6) == 0;
        if (_strnicmp(rest, "BEFORE ", 7) == 0) rest += 7;
        else if (_strnicmp(rest, "AFTER ", 6) == 0) rest += 6;
        if (_strnicmp(rest, "VARYING ", 8) == 0) {
            node->kind = CB_PERFORM_VARYING;
            rest += 8;
            strncpy(node->value, aft_trim(rest), sizeof(node->value) - 1);
        } else {
            if (_strnicmp(rest, "UNTIL ", 6) == 0) rest += 6;
            strncpy(node->value, aft_trim(rest), sizeof(node->value) - 1);
        }
    } else if (_strnicmp(text, "PERFORM TEST ", 13) == 0) {
        node = cobol_node(CB_PERFORM_UNTIL, number);
        char *rest = aft_trim(text + 13);
        node->test_after = _strnicmp(rest, "AFTER ", 6) == 0;
        if (_strnicmp(rest, "BEFORE ", 7) == 0) rest += 7;
        else if (_strnicmp(rest, "AFTER ", 6) == 0) rest += 6;
        if (_strnicmp(rest, "UNTIL ", 6) == 0) rest += 6;
        strncpy(node->value, aft_trim(rest), sizeof(node->value) - 1);
    } else if (_strnicmp(text, "PERFORM ", 8) == 0) {
        node = cobol_node(CB_PERFORM, number);
        char *rest = aft_trim(text + 8);
        char *dot = strrchr(rest, '.');
        if (dot) *dot = '\0';
        char para[128] = {0};
        int times = 1;
        const char *thru = cobol_find_word(rest, "THRU");
        if (!thru) thru = cobol_find_word(rest, "THROUGH");
        if (thru) {
            sscanf(rest, "%127s", para);
            sscanf(aft_trim((char *)thru), "%127s", node->name2);
        }
        if (sscanf(rest, "%127s %d", para, &times) >= 1) {
            aft_str_copy(node->name, sizeof(node->name), para);
            node->repeat_count = times > 1 ? times : 1;
        }
        const char *times_word = cobol_find_word(rest, "TIMES");
        if (times_word) {
            char *number = (char *)times_word - 5;
            while (number > rest && isspace((unsigned char)number[-1])) number--;
            while (number > rest && isdigit((unsigned char)number[-1])) number--;
            int repeated = atoi(aft_trim(number));
            if (repeated > 0) node->repeat_count = repeated;
        }
        const char *test = cobol_find_word(rest, "TEST");
        const char *until = cobol_find_word(rest, "UNTIL");
        if (until) {
            strncpy(node->value, aft_trim((char *)until),
                    sizeof(node->value) - 1);
            node->test_after = test &&
                _strnicmp(aft_trim((char *)test), "AFTER", 5) == 0;
            char *cut = (char *)cobol_find_word(rest, "UNTIL") - 5;
            while (cut > rest && isspace((unsigned char)cut[-1])) cut--;
            *cut = '\0';
            if (node->name[0] && !node->name2[0]) {
                char *space = strchr(rest, ' ');
                if (space) *space = '\0';
            }
        }
    } else if (_strnicmp(text, "IF ", 3) == 0) {
        node = cobol_node(CB_IF, number);
        strncpy(node->value, aft_trim(text + 3), sizeof(node->value) - 1);
    } else if (*text &&
               ((strchr(text, ' ') == NULL && period && period[1] == '\0') ||
                cobol_find_word(text, "SECTION") != NULL)) {
        if (_stricmp(text, "MAIN.") == 0) return true;
        node = cobol_node(CB_PARAGRAPH, number);
        strncpy(node->name, text, sizeof(node->name) - 1);
        char *section = strstr(node->name, " SECTION");
        if (!section) section = strstr(node->name, " section");
        if (section) {
            node->is_section = true;
            *section = '\0';
        }
        char *dot = strrchr(node->name, '.');
        if (dot) *dot = '\0';
        cobol_name(node->name);
        append_cobol(head, tail, node);
        return true;
    }

    if (!node) {
        char message[256];
        snprintf(message, sizeof(message), "unsupported COBOL statement: %.180s",
                 text);
        aft_format_error(diagnostic, diagnostic_size, number, message);
        return false;
    }
    if (node->kind == CB_ADD || node->kind == CB_SUBTRACT ||
        node->kind == CB_MULTIPLY || node->kind == CB_DIVIDE) {
        char *size_error = (char *)cobol_find_word(node->name, "ON SIZE ERROR");
        if (size_error) {
            strncpy(node->value3, aft_trim(size_error),
                    sizeof(node->value3) - 1);
            char *at = size_error - (sizeof("ON SIZE ERROR") - 1);
            while (at > node->name && isspace((unsigned char)at[-1])) at--;
            *at = '\0';
        }
        char *remainder = (char *)cobol_find_word(node->name, "REMAINDER");
        if (remainder) {
            strncpy(node->value2, aft_trim(remainder),
                    sizeof(node->value2) - 1);
            char *at = remainder - (sizeof("REMAINDER") - 1);
            while (at > node->name && isspace((unsigned char)at[-1])) at--;
            *at = '\0';
        }
        char *giving = (char *)cobol_find_word(node->name, "GIVING");
        if (giving) {
            char *dest = aft_trim(giving);
            char *space = strchr(dest, ' ');
            if (space) *space = '\0';
            strncpy(node->name2, dest, sizeof(node->name2) - 1);
            char *at = giving - (sizeof("GIVING") - 1);
            while (at > node->name && isspace((unsigned char)at[-1])) at--;
            *at = '\0';
        }
        if (cobol_find_word(node->name, "ROUNDED")) {
            node->rounded = true;
            char *at = (char *)cobol_find_word(node->name, "ROUNDED");
            at -= (sizeof("ROUNDED") - 1);
            while (at > node->name && isspace((unsigned char)at[-1])) at--;
            *at = '\0';
        }
    }
    if (node->kind == CB_COMPUTE) {
        char *rounded = (char *)cobol_find_word(node->name, "ROUNDED");
        if (rounded) {
            node->rounded = true;
            char *at = rounded - (sizeof("ROUNDED") - 1);
            while (at > node->name && isspace((unsigned char)at[-1])) at--;
            *at = '\0';
        }
        char *size_error = (char *)cobol_find_word(node->value,
                                                    "ON SIZE ERROR");
        if (size_error) {
            strncpy(node->value3, aft_trim(size_error),
                    sizeof(node->value3) - 1);
            char *at = size_error - (sizeof("ON SIZE ERROR") - 1);
            while (at > node->value && isspace((unsigned char)at[-1])) at--;
            *at = '\0';
        }
    }
    char *end = strrchr(node->value, '.');
    if (end && end[1] == '\0' && end != node->value) *end = '\0';
    end = strrchr(node->name, '.');
    if (end) *end = '\0';
    end = strrchr(node->name2, '.');
    if (end) *end = '\0';
    cobol_name(node->name2);
    end = strrchr(node->value2, '.');
    if (end && !end[1]) *end = '\0';
    end = strrchr(node->value3, '.');
    if (end && !end[1]) *end = '\0';
    cobol_name(node->name);
    append_cobol(head, tail, node);
    return true;
}


