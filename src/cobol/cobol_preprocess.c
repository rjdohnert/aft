#define _CRT_SECURE_NO_WARNINGS
#include "cobol_internal.h"

bool cobol_buffer_append(CobolBuffer *buffer, const char *text,
                                size_t length) {
    if (buffer->length + length + 1 > buffer->capacity) {
        size_t capacity = (buffer->length + length + 1) * 2;
        char *grown = realloc(buffer->text, capacity);
        if (!grown) return false;
        buffer->text = grown;
        buffer->capacity = capacity;
    }
    memcpy(buffer->text + buffer->length, text, length);
    buffer->length += length;
    buffer->text[buffer->length] = '\0';
    return true;
}

char *cobol_read_file(const char *path) {
    FILE *file = fopen(path, "rb");
    if (!file) return NULL;
    if (fseek(file, 0, SEEK_END) != 0) {
        fclose(file);
        return NULL;
    }
    long length = ftell(file);
    rewind(file);
    if (length < 0 || length > 16 * 1024 * 1024) {
        fclose(file);
        return NULL;
    }
    char *text = malloc((size_t)length + 1);
    if (!text) {
        fclose(file);
        return NULL;
    }
    size_t read = fread(text, 1, (size_t)length, file);
    text[read] = '\0';
    fclose(file);
    return text;
}

char *cobol_copybook_path(const char *base_dir, const char *name) {
    static const char *suffixes[] = {"", ".cpy", ".CPY", ".cbl", ".COB"};
    static const char *copies[] = {"", "copy", "copybooks"};
    char path[2048];
#ifdef _WIN32
    const char separator = '\\';
#else
    const char separator = '/';
#endif
    bool path_ok = true;
    size_t path_length = 0;
#define APPEND_COPY_PATH(part)                                                \
    do {                                                                      \
        const char *append_part_ = (part);                                    \
        size_t append_length_ = strlen(append_part_);                         \
        if (append_length_ >= sizeof(path) - path_length) {                   \
            path_ok = false;                                                   \
        } else {                                                              \
            memcpy(path + path_length, append_part_, append_length_ + 1);      \
            path_length += append_length_;                                      \
        }                                                                     \
    } while (0)
    for (size_t path_index = 0;
         path_index < (size_t)cobol_copy_path_count + 1; path_index++) {
        const char *configured = path_index < (size_t)cobol_copy_path_count
                                     ? cobol_copy_paths[path_index] : NULL;
    for (size_t i = 0; i < sizeof(copies) / sizeof(copies[0]); i++) {
        for (size_t j = 0; j < sizeof(suffixes) / sizeof(suffixes[0]); j++) {
            path[0] = '\0';
            path_length = 0;
            path_ok = true;
            if (configured && configured[0]) {
                if (configured[0] == '/' || configured[0] == '\\' ||
                    (configured[1] == ':')) {
                    APPEND_COPY_PATH(configured);
                } else if (cobol_copy_config_root[0]) {
                    APPEND_COPY_PATH(cobol_copy_config_root);
                    if (path_ok && path_length + 1 < sizeof(path)) {
                        path[path_length] = separator;
                        path[++path_length] = '\0';
                    } else path_ok = false;
                    APPEND_COPY_PATH(configured);
                } else if (base_dir && base_dir[0]) {
                    APPEND_COPY_PATH(base_dir);
                    if (path_ok && path_length + 1 < sizeof(path)) {
                        path[path_length] = separator;
                        path[++path_length] = '\0';
                    } else path_ok = false;
                    APPEND_COPY_PATH(configured);
                } else {
                    APPEND_COPY_PATH(configured);
                }
                if (path_ok && path_length + 1 < sizeof(path)) {
                    path[path_length] = separator;
                    path[++path_length] = '\0';
                } else path_ok = false;
                APPEND_COPY_PATH(name);
            } else {
                if (base_dir && base_dir[0]) {
                    APPEND_COPY_PATH(base_dir);
                    if (path_ok && path_length + 1 < sizeof(path)) {
                        path[path_length] = separator;
                        path[++path_length] = '\0';
                    } else path_ok = false;
                }
                if (copies[i][0]) {
                    APPEND_COPY_PATH(copies[i]);
                    if (path_ok && path_length + 1 < sizeof(path)) {
                        path[path_length] = separator;
                        path[++path_length] = '\0';
                    } else path_ok = false;
                }
                APPEND_COPY_PATH(name);
            }
            APPEND_COPY_PATH(suffixes[j]);
            if (!path_ok) continue;
            FILE *file = fopen(path, "rb");
            if (file) {
                fclose(file);
                return aft_strdup(path);
            }
        }
    }
    }
#undef APPEND_COPY_PATH
    return NULL;
}


void cobol_load_copy_paths(const char *base_dir) {
    cobol_copy_path_count = 0;
    cobol_copy_config_root[0] = '\0';
    if (!base_dir || !base_dir[0]) return;
    char search_root[1200], manifest[1200];
    snprintf(search_root, sizeof(search_root), "%s", base_dir);
    char *text = NULL;
    for (int depth = 0; depth < 16; depth++) {
        snprintf(manifest, sizeof(manifest), "%.1150s%c.aftproject", search_root,
#ifdef _WIN32
             '\\'
#else
             '/'
#endif
        );
        text = cobol_read_file(manifest);
        if (text) {
            snprintf(cobol_copy_config_root, sizeof(cobol_copy_config_root),
                     "%s", search_root);
            break;
        }
        char *slash = strrchr(search_root, '\\');
        char *forward = strrchr(search_root, '/');
        if (forward > slash) slash = forward;
        if (!slash) return;
        if (slash == search_root || (slash == search_root + 2 &&
                                    search_root[1] == ':')) return;
        *slash = '\0';
    }
    if (!text) return;
    const char *keys[] = {"copy_paths", "copy_path", "copybooks",
                          "cobol_copy_paths"};
    for (size_t k = 0; k < sizeof(keys) / sizeof(keys[0]); k++) {
        const char *at = cobol_find_ci(text, keys[k]);
        if (!at) continue;
        const char *after_key = at + strlen(keys[k]);
        at = strchr(after_key, '=');
        if (!at)
            at = strchr(after_key, ':');
        if (!at) continue;
        at++;
        while (*at && (isspace((unsigned char)*at) || *at == '[' ||
                       *at == '"' || *at == '\'')) at++;
        char *line = aft_strdup(at);
        if (!line) break;
        char *end = strpbrk(line, "\r\n]");
        if (end) *end = '\0';
        char *p = line;
        while (p && cobol_copy_path_count < 8) {
            while (*p && (*p == ' ' || *p == ',' || *p == ';' ||
                          *p == '"' || *p == '\'')) p++;
            if (!*p) break;
            char *next = strpbrk(p, ",;\n\r");
            if (next) *next = '\0';
            char *value_end = p + strlen(p);
            while (value_end > p &&
                   (isspace((unsigned char)value_end[-1]) ||
                    value_end[-1] == '"' || value_end[-1] == '\'' ||
                    value_end[-1] == ']')) value_end--;
            *value_end = '\0';
            if (*p) {
                snprintf(cobol_copy_paths[cobol_copy_path_count++],
                         sizeof(cobol_copy_paths[0]), "%s", p);
            }
            if (!next) break;
            p = next + 1;
        }
        free(line);
        break;
    }
    free(text);
}

static bool cobol_has_sentence_period(const char *text) {
    char quote = 0;
    for (const char *p = text; *p; p++) {
        if (quote) {
            if (*p == quote &&
                (*p != '\'' || p[1] != '\'')) quote = 0;
        } else if (*p == '\'' || *p == '"') {
            quote = *p;
        } else if (*p == '.' &&
                   (!p[1] || isspace((unsigned char)p[1]))) {
            return true;
        }
    }
    return false;
}

const char *cobol_find_ci(const char *text, const char *needle) {
    size_t length = strlen(needle);
    if (!length) return NULL;
    for (const char *at = text; *at; at++)
        if (_strnicmp(at, needle, length) == 0)
            return at;
    return NULL;
}

static bool cobol_apply_replacing(CobolBuffer *copy, const char *clauses,
                                  char *diagnostic, size_t diagnostic_size,
                                  int line_number) {
    if (!clauses || !*clauses) return true;
    const char *p = clauses;
    while (isspace((unsigned char)*p)) p++;
    if (_strnicmp(p, "REPLACING", 9) != 0) return true;
    p += 9;
    for (;;) {
        while (isspace((unsigned char)*p)) p++;
        if (!*p || *p == '.') break;
        char old_token[256] = {0}, new_token[256] = {0};
        const char *end;
        if (p[0] == '=' && p[1] == '=') {
            p += 2;
            end = strstr(p, "==");
            if (!end) goto malformed;
            size_t length = (size_t)(end - p);
            if (length >= sizeof(old_token)) goto malformed;
            memcpy(old_token, p, length);
            p = end + 2;
        } else {
            end = p;
            while (*end && !isspace((unsigned char)*end) && *end != '.')
                end++;
            size_t length = (size_t)(end - p);
            if (!length || length >= sizeof(old_token)) goto malformed;
            memcpy(old_token, p, length);
            p = end;
        }
        while (isspace((unsigned char)*p)) p++;
        if (_strnicmp(p, "BY", 2) != 0 ||
            (p[2] && !isspace((unsigned char)p[2])))
            goto malformed;
        p += 2;
        while (isspace((unsigned char)*p)) p++;
        if (p[0] == '=' && p[1] == '=') {
            p += 2;
            end = strstr(p, "==");
            if (!end) goto malformed;
            size_t length = (size_t)(end - p);
            if (length >= sizeof(new_token)) goto malformed;
            memcpy(new_token, p, length);
            p = end + 2;
        } else {
            end = p;
            while (*end && !isspace((unsigned char)*end) && *end != '.')
                end++;
            size_t length = (size_t)(end - p);
            if (!length || length >= sizeof(new_token)) goto malformed;
            memcpy(new_token, p, length);
            p = end;
        }
        if (!old_token[0]) goto malformed;
        CobolBuffer replaced = {0};
        const char *at = copy->text;
        const char *next = copy->text;
        const size_t old_length = strlen(old_token);
        while ((at = cobol_find_ci(next, old_token)) != NULL) {
            if (!cobol_buffer_append(&replaced, next,
                                     (size_t)(at - next)) ||
                !cobol_buffer_append(&replaced, new_token,
                                     strlen(new_token))) {
                free(replaced.text);
                goto memory;
            }
            next = at + old_length;
        }
        if (next != copy->text &&
            !cobol_buffer_append(&replaced, next, strlen(next))) {
            free(replaced.text);
            goto memory;
        }
        if (next != copy->text) {
            free(copy->text);
            copy->text = replaced.text;
            copy->length = replaced.length;
            copy->capacity = replaced.capacity;
        } else {
            free(replaced.text);
        }
    }
    return true;
malformed:
    aft_format_error(diagnostic, diagnostic_size, line_number,
                     "Malformed COPY REPLACING clause");
    return false;
memory:
    aft_format_error(diagnostic, diagnostic_size, line_number,
                     "Out of memory during COPY REPLACING");
    return false;
}

static void cobol_normalize_line(char *line, bool *fixed, bool *continued,
                                 char *code, size_t code_size,
                                 int format_mode) {
    char *cr = strchr(line, '\r');
    if (cr) *cr = '\0';
    size_t length = strlen(line);
    char *trimmed = aft_trim(line);
    *continued = false;
    bool sequence = length >= 7;
    for (size_t i = 0; sequence && i < 6; i++)
        if (!isdigit((unsigned char)line[i]))
            sequence = false;
    char indicator = sequence ? line[6] : ' ';
    if ((sequence || format_mode == 1) &&
        (indicator == ' ' || indicator == '-' || indicator == '*' ||
         indicator == '/' || indicator == 'D' || indicator == 'd')) {
        *fixed = true;
        if (indicator == '*' || indicator == '/' ||
            indicator == 'D' || indicator == 'd') {
            code[0] = '\0';
            return;
        }

        *continued = indicator == '-';
        size_t end = length < 72 ? length : 72;
        size_t start = 7;
        size_t used = 0;
        while (start < end && used + 1 < code_size)
            code[used++] = line[start++];
        code[used] = '\0';
        return;
    }
    if (format_mode != 2 &&
        (trimmed != line || *trimmed == '*' || *trimmed == '/')) {
        snprintf(code, code_size, "%s", trimmed);
        return;
    }
    snprintf(code, code_size, "%s", line);
}

static bool cobol_symbol_defined(const char *name) {
    for (int i = 0; i < cobol_preprocessor_symbol_count; i++)
        if (_stricmp(cobol_preprocessor_symbols[i], name) == 0)
            return true;
    return false;
}

static bool cobol_preprocessor_active(void) {
    for (int i = 0; i < cobol_preprocessor_skip_depth; i++)
        if (cobol_preprocessor_skip[i]) return false;
    return true;
}

static bool cobol_apply_active_replace(CobolBuffer *line,
                                       char *diagnostic, size_t diagnostic_size,
                                       int source_line) {
    for (int i = 0; i < cobol_replace_count; i++) {
        size_t old_length = strlen(cobol_replace_from[i]);
        if (!old_length) continue;
        CobolBuffer replaced = {0};
        const char *cursor = line->text, *at = NULL;
        while ((at = cobol_find_ci(cursor, cobol_replace_from[i])) != NULL) {
            bool word_start =
                isalnum((unsigned char)cobol_replace_from[i][0]) ||
                cobol_replace_from[i][0] == '_' ||
                cobol_replace_from[i][0] == '-';
            bool word_end =
                isalnum((unsigned char)
                            cobol_replace_from[i][old_length - 1]) ||
                cobol_replace_from[i][old_length - 1] == '_' ||
                cobol_replace_from[i][old_length - 1] == '-';
            if ((word_start && at > line->text &&
                 (isalnum((unsigned char)at[-1]) || at[-1] == '_' ||
                  at[-1] == '-')) ||
                (word_end && at[old_length] &&
                 (isalnum((unsigned char)at[old_length]) ||
                  at[old_length] == '_' || at[old_length] == '-'))) {
                if (!cobol_buffer_append(&replaced, cursor,
                                         (size_t)(at - cursor) + 1)) return false;
                cursor = at + 1;
                continue;
            }
            if (!cobol_buffer_append(&replaced, cursor,
                                     (size_t)(at - cursor)) ||
                !cobol_buffer_append(&replaced, cobol_replace_to[i],
                                     strlen(cobol_replace_to[i]))) {
                free(replaced.text);
                aft_format_error(diagnostic, diagnostic_size, source_line,
                                 "Out of memory during COBOL REPLACE");
                return false;
            }
            cursor = at + old_length;
        }
        if (cursor != line->text) {
            if (!cobol_buffer_append(&replaced, cursor, strlen(cursor))) {
                free(replaced.text);
                return false;
            }
            free(line->text);
            *line = replaced;
        } else {
            free(replaced.text);
        }
    }
    return true;
}

bool cobol_preprocess(const char *source, const char *base_dir,
                             CobolBuffer *output, char *diagnostic,
                             size_t diagnostic_size, int depth) {
    if (depth > 16) {
        snprintf(diagnostic, diagnostic_size,
                 "Line 1: COPY nesting is too deep");
        return false;
    }
    int condition_entry_depth = cobol_preprocessor_skip_depth;
    char *copy = aft_strdup(source);
    if (!copy) return false;
    CobolBuffer normalized = {0};
    int line_number = 1;
    bool fixed = false;
    int format_mode = 0;
    char *cursor = copy;
    while (*cursor) {
        char *end = strchr(cursor, '\n');
        if (end) *end = '\0';
        char code[2048];
        bool this_fixed = false, continued = false;
        char *directive = aft_trim(cursor);
        if (_strnicmp(directive, ">>DEFINE ", 9) == 0) {
            char symbol[128] = {0};
            sscanf(aft_trim(directive + 9), "%127s", symbol);
            if (symbol[0] && !cobol_symbol_defined(symbol) &&
                cobol_preprocessor_symbol_count < 256)
                snprintf(cobol_preprocessor_symbols[
                             cobol_preprocessor_symbol_count++],
                         128, "%s", symbol);
            goto next_preprocessor_line;
        }
        if (_strnicmp(directive, ">>UNDEFINE ", 11) == 0) {
            char symbol[128] = {0};
            sscanf(aft_trim(directive + 11), "%127s", symbol);
            for (int i = 0; i < cobol_preprocessor_symbol_count; i++)
                if (_stricmp(cobol_preprocessor_symbols[i], symbol) == 0) {
                    memmove(cobol_preprocessor_symbols[i],
                            cobol_preprocessor_symbols[i + 1],
                            (size_t)(cobol_preprocessor_symbol_count - i - 1) *
                                sizeof(cobol_preprocessor_symbols[0]));
                    cobol_preprocessor_symbol_count--;
                    break;
                }
            goto next_preprocessor_line;
        }
        if (_strnicmp(directive, ">>IF ", 5) == 0) {
            if (cobol_preprocessor_skip_depth >= 64) {
                aft_format_error(diagnostic, diagnostic_size, line_number,
                                 "COBOL conditional compilation nesting exceeds "
                                 "the portable bound of 64");
                goto preprocess_failure;
            }
            char symbol[128] = {0};
            char *condition = aft_trim(directive + 5);
            bool negate = _strnicmp(condition, "NOT ", 4) == 0;
            if (negate) condition = aft_trim(condition + 4);
            sscanf(condition, "%127s", symbol);
            bool result = cobol_symbol_defined(symbol) != negate;
            if (_strnicmp(condition, symbol, strlen(symbol)) == 0) {
                const char *suffix = aft_trim(condition + strlen(symbol));
                if (_stricmp(suffix, "IS NOT DEFINED") == 0)
                    result = !cobol_symbol_defined(symbol);
                else if (_stricmp(suffix, "IS DEFINED") == 0 ||
                         _stricmp(suffix, "DEFINED") == 0)
                    result = cobol_symbol_defined(symbol);
                else if (*suffix) {
                    aft_format_error(
                        diagnostic, diagnostic_size, line_number,
                        "Unsupported COBOL >>IF expression; supported form is "
                        ">>IF [NOT] symbol [IS] DEFINED");
                    goto preprocess_failure;
                }
            }
            bool parent_active = cobol_preprocessor_active();
            int depth = cobol_preprocessor_skip_depth++;
            cobol_preprocessor_skip[depth] = !parent_active || !result;
            goto next_preprocessor_line;
        }
        if (_stricmp(directive, ">>ELSE") == 0) {
            if (!cobol_preprocessor_skip_depth) {
                aft_format_error(diagnostic, diagnostic_size, line_number,
                                 "COBOL >>ELSE has no matching >>IF");
                goto preprocess_failure;
            }
            int depth = cobol_preprocessor_skip_depth - 1;
            cobol_preprocessor_skip[depth] =
                !cobol_preprocessor_skip[depth];
            bool parent_active = true;
            for (int i = 0; i < depth; i++)
                if (cobol_preprocessor_skip[i]) parent_active = false;
            if (!parent_active) cobol_preprocessor_skip[depth] = true;
            goto next_preprocessor_line;
        }
        if (_stricmp(directive, ">>END-IF") == 0) {
            if (!cobol_preprocessor_skip_depth) {
                aft_format_error(diagnostic, diagnostic_size, line_number,
                                 "COBOL >>END-IF has no matching >>IF");
                goto preprocess_failure;
            }
            cobol_preprocessor_skip_depth--;
            goto next_preprocessor_line;
        }
        if (_strnicmp(directive, ">>SOURCE FORMAT", 15) == 0) {
            if (cobol_find_word(directive, "FIXED"))
                format_mode = 1;
            else if (cobol_find_word(directive, "FREE"))
                format_mode = 2;
            else {
                aft_format_error(diagnostic, diagnostic_size, line_number,
                                 "unsupported COBOL >>SOURCE FORMAT directive");
                free(copy);
                free(normalized.text);
                return false;
            }
            if (!end) break;
            cursor = end + 1;
            line_number++;
            continue;
        }
        if (_stricmp(directive, "REPLACE OFF.") == 0) {
            cobol_replace_count = 0;
            goto next_preprocessor_line;
        }
        if (_strnicmp(directive, "REPLACE ", 8) == 0) {
            CobolBuffer replacing = {0};
            cobol_buffer_append(&replacing, directive + 8,
                                strlen(directive + 8));
            const char *p = replacing.text;
            cobol_replace_count = 0;
            while (p && *p && *p != '.') {
                char old_value[128] = {0}, new_value[128] = {0};
                while (isspace((unsigned char)*p)) p++;
                if (p[0] == '=' && p[1] == '=') {
                    p += 2;
                    const char *end = strstr(p, "==");
                    if (!end) goto malformed_replace;
                    size_t n = (size_t)(end - p);
                    if (n >= sizeof(old_value)) goto malformed_replace;
                    memcpy(old_value, p, n); p = end + 2;
                } else {
                    aft_format_error(diagnostic, diagnostic_size, line_number,
                                     "COBOL REPLACE requires ==old== BY "
                                     "==new== pseudo-text");
                    free(replacing.text);
                    goto preprocess_failure;
                }
                while (isspace((unsigned char)*p)) p++;
                if (_strnicmp(p, "BY", 2) != 0) goto malformed_replace;
                p += 2;
                while (isspace((unsigned char)*p)) p++;
                if (p[0] != '=' || p[1] != '=') goto malformed_replace;
                p += 2;
                const char *end = strstr(p, "==");
                if (!end) goto malformed_replace;
                size_t n = (size_t)(end - p);
                if (n >= sizeof(new_value) || cobol_replace_count >= 128)
                    goto malformed_replace;
                memcpy(new_value, p, n);
                snprintf(cobol_replace_from[cobol_replace_count], 128,
                         "%s", old_value);
                snprintf(cobol_replace_to[cobol_replace_count++], 128,
                         "%s", new_value);
                p = end + 2;
            }
            free(replacing.text);
            goto next_preprocessor_line;
malformed_replace:
            free(replacing.text);
            aft_format_error(diagnostic, diagnostic_size, line_number,
                             "Malformed COBOL REPLACE directive");
            goto preprocess_failure;
        }
        if (directive[0] == '>' && directive[1] == '>') {
            aft_format_error(diagnostic, diagnostic_size, line_number,
                             "unsupported COBOL compiler directive");
            free(copy);
            free(normalized.text);
            return false;
        }
        if (!cobol_preprocessor_active()) {
            goto next_preprocessor_line;
        }
        size_t raw_length = strlen(cursor);
        bool sequence_digits = raw_length >= 7;
        for (size_t i = 0; sequence_digits && i < 6; i++)
            if (!isdigit((unsigned char)cursor[i])) sequence_digits = false;
        if (format_mode == 1 && !sequence_digits) {
            aft_format_error(diagnostic, diagnostic_size, line_number,
                             "COBOL fixed format requires a six-column sequence area");
            free(copy);
            free(normalized.text);
            return false;
        }
        if (sequence_digits && raw_length >= 7 &&
            cursor[6] != ' ' && cursor[6] != '-' && cursor[6] != '*' &&
            cursor[6] != '/' && cursor[6] != 'D' && cursor[6] != 'd') {
            aft_format_error(diagnostic, diagnostic_size, line_number,
                             "invalid COBOL fixed-format indicator");
            free(copy);
            free(normalized.text);
            return false;
        }
        if (sequence_digits && (cursor[6] == 'D' || cursor[6] == 'd')) {
            aft_format_error(diagnostic, diagnostic_size, line_number,
                             "COBOL debugging lines require an unsupported directive");
            free(copy);
            free(normalized.text);
            return false;
        }
        if (sequence_digits && raw_length > 72) {
            for (size_t i = 72; i < raw_length; i++) {
                if (!isspace((unsigned char)cursor[i])) {
                    aft_format_error(diagnostic, diagnostic_size, line_number,
                                     "COBOL fixed-format text extends beyond column 72");
                    free(copy);
                    free(normalized.text);
                    return false;
                }
            }
        }
        cobol_normalize_line(cursor, &this_fixed, &continued,
                             code, sizeof(code), format_mode);
        fixed = fixed || this_fixed;
        char *trimmed = aft_trim(code);
        if (*trimmed && trimmed[0] != '*' && trimmed[0] != '/') {
            if (continued && normalized.length > 0 &&
                normalized.text[normalized.length - 1] == '\n')
                normalized.length--;
            else if (normalized.length > 0 &&
                     normalized.text[normalized.length - 1] != '\n')
                cobol_buffer_append(&normalized, " ", 1);
            if (continued && (*trimmed == '\'' || *trimmed == '"')) {
                char quote = *trimmed;
                int count = 0;
                for (size_t i = 0; i < normalized.length; i++)
                    if (normalized.text[i] == quote &&
                        (i + 1 == normalized.length ||
                         normalized.text[i + 1] != quote))
                        count++;
                if (count % 2) trimmed++;
            }
            if (this_fixed && !continued &&
                !cobol_buffer_append(&normalized, "       ", 7)) {
                free(copy);
                free(normalized.text);
                return false;
            }
            const char *append_text =
                this_fixed && !continued ? code : trimmed;
            CobolBuffer replaced = {0};
            if (!cobol_buffer_append(&replaced, append_text,
                                     strlen(append_text)) ||
                !cobol_apply_active_replace(
                    &replaced, diagnostic, diagnostic_size, line_number)) {
                free(replaced.text);
                free(copy);
                free(normalized.text);
                return false;
            }
            if (!cobol_buffer_append(&normalized, replaced.text,
                                     replaced.length) ||
                !cobol_buffer_append(&normalized, "\n", 1)) {
                free(replaced.text);
                free(copy);
                free(normalized.text);
                return false;
            }
            free(replaced.text);
        }
next_preprocessor_line:
        if (!end) break;
        cursor = end + 1;
        line_number++;
        continue;
preprocess_failure:
        free(copy);
        free(normalized.text);
        return false;
    }
    free(copy);
    if (cobol_preprocessor_skip_depth != condition_entry_depth) {
        aft_format_error(diagnostic, diagnostic_size, line_number,
                         "COBOL conditional directive is missing >>END-IF");
        cobol_preprocessor_skip_depth = condition_entry_depth;
        free(normalized.text);
        return false;
    }
    if (!normalized.text) normalized.text = aft_strdup("");
    char *lines = normalized.text;
    cursor = lines;
    line_number = 1;
    while (*cursor) {
        char *end = strchr(cursor, '\n');
        if (end) *end = '\0';
        char *text = aft_trim(cursor);
        if (_strnicmp(text, "COPY", 4) == 0 &&
            (!text[4] || isspace((unsigned char)text[4]))) {
            CobolBuffer statement = {0};
            if (!cobol_buffer_append(&statement, text, strlen(text))) {
                free(normalized.text);
                return false;
            }
            char *scan = end + 1;
            while (!cobol_has_sentence_period(statement.text) &&
                   scan && *scan) {
                char *next = strchr(scan, '\n');
                if (next) *next = '\0';
                if (!cobol_buffer_append(&statement, " ", 1) ||
                    !cobol_buffer_append(&statement, aft_trim(scan),
                                          strlen(aft_trim(scan)))) {
                    free(statement.text);
                    free(normalized.text);
                    return false;
                }
                scan = next ? next + 1 : NULL;
            }
            char *name_at = aft_trim(statement.text + 4);
            char name[256] = {0};
            char quote = *name_at;
            char *rest = name_at;
            if (quote == '\'' || quote == '"') {
                rest = strchr(name_at + 1, quote);
                if (!rest) goto malformed_copy;
                size_t length = (size_t)(rest - name_at - 1);
                if (length >= sizeof(name)) goto malformed_copy;
                memcpy(name, name_at + 1, length);
                rest++;
            } else {
                char *name_end = name_at;
                while (*name_end && !isspace((unsigned char)*name_end) &&
                       *name_end != '.')
                    name_end++;
                size_t length = (size_t)(name_end - name_at);
                if (!length || length >= sizeof(name)) goto malformed_copy;
                memcpy(name, name_at, length);
                rest = name_end;
            }
            char *dot = strchr(rest, '.');
            if (dot) *dot = '\0';
            char *path = cobol_copybook_path(base_dir, name);
            if (!path) {
                aft_format_error(diagnostic, diagnostic_size, line_number,
                                 "COPY copybook not found");
                char detail[512];
                snprintf(detail, sizeof(detail), "%s: '%s'",
                         diagnostic, name);
                strncpy(diagnostic, detail, diagnostic_size - 1);
                diagnostic[diagnostic_size - 1] = '\0';
                free(statement.text);
                free(normalized.text);
                return false;
            }
            char *included = cobol_read_file(path);
            CobolBuffer expanded = {0};
            const char *include_dir = path;
            char include_base[2048];
            strncpy(include_base, path, sizeof(include_base) - 1);
            include_base[sizeof(include_base) - 1] = '\0';
            char *slash = strrchr(include_base, '\\');
            char *forward = strrchr(include_base, '/');
            if (forward > slash) slash = forward;
            if (slash) *slash = '\0';
            else include_base[0] = '\0';
            (void)include_dir;
            bool ok = included &&
                cobol_preprocess(included, include_base, &expanded,
                                 diagnostic, diagnostic_size, depth + 1);
            if (ok) ok = cobol_apply_replacing(&expanded, aft_trim(rest),
                                               diagnostic, diagnostic_size,
                                               line_number);
            free(included);
            free(path);
            if (ok)
                ok = cobol_buffer_append(output, expanded.text,
                                         expanded.length);
            free(expanded.text);
            free(statement.text);
            if (!ok) {
                free(normalized.text);
                return false;
            }
            cursor = scan && *scan ? scan : cursor + strlen(cursor);
            if (!*cursor) break;
            line_number++;
            continue;
malformed_copy:
            aft_format_error(diagnostic, diagnostic_size, line_number,
                             "Malformed COPY statement");
            free(statement.text);
            free(normalized.text);
            return false;
        }
        if (!cobol_buffer_append(output, cursor, strlen(cursor)) ||
            !cobol_buffer_append(output, "\n", 1)) {
            free(normalized.text);
            return false;
        }
        if (!end) break;
        cursor = end + 1;
        line_number++;
        continue;
    }
    free(normalized.text);
    return true;
}

static bool cobol_starts_statement(const char *text) {
    static const char *starts[] = {
        "IDENTIFICATION DIVISION", "ENVIRONMENT DIVISION", "DATA DIVISION",
        "WORKING-STORAGE SECTION", "PROGRAM-ID", "PROCEDURE DIVISION",
        "STOP RUN", "DISPLAY ", "ACCEPT ", "MOVE ", "COMPUTE ", "ADD ",
        "SUBTRACT ", "MULTIPLY ", "DIVIDE ", "PERFORM", "END-PERFORM",
        "EVALUATE ", "WHEN ", "END-EVALUATE", "IF ", "ELSE", "END-IF",
        "GO TO ", "EXIT", "CONTINUE", "GOBACK", "STRING ", "UNSTRING ",
        "INSPECT ", "INITIALIZE ", "SET ", "CALL ", "OPEN ", "CLOSE ",
        "READ ", "WRITE ", "REWRITE ", "DELETE ", "START ", "SORT ", "MERGE ",
        "SEARCH ", "END-SEARCH", "AT END", "NOT AT END", "INVALID KEY",
        "RELEASE ", "RETURN ",
        "NOT INVALID KEY", "ON EXCEPTION", "NOT ON EXCEPTION",
        "END-READ", "END-WRITE", "END-UNSTRING",
        "END-REWRITE", "END-CALL", "END-START", "END-DELETE", "END-RETURN",
        "ON OVERFLOW", "NOT ON OVERFLOW"
    };
    if (isdigit((unsigned char)*text)) return true;
    for (size_t i = 0; i < sizeof(starts) / sizeof(starts[0]); i++) {
        size_t length = strlen(starts[i]);
        if (_strnicmp(text, starts[i], length) == 0) return true;
    }
    return false;
}

bool cobol_parse_source(const char *source, CobolNode **head,
                               CobolNode **tail, bool *procedure,
                               char *diagnostic, size_t diagnostic_size) {
    CobolBuffer pending = {0};
    int pending_line = 1, pending_column = 1, line_number = 1;
    char *copy = aft_strdup(source);
    if (!copy) return false;
    char *cursor = copy;
    while (*cursor) {
        char *end = strchr(cursor, '\n');
        if (end) *end = '\0';
        char *text = aft_trim(cursor);
        if (*text && (cobol_starts_statement(text) ||
                      strchr(text, '.') != NULL)) {
            if (pending.length &&
                cobol_starts_statement(text)) {
                if (!cobol_parse_line(pending.text, pending_line, pending_column,
                                      head, tail,
                                      procedure, diagnostic,
                                      diagnostic_size)) {
                    free(pending.text);
                    free(copy);
                    return false;
                }
                pending.length = 0;
                pending.text[0] = '\0';
                pending_line = line_number;
                pending_column = (int)(text - cursor) + 1;
            }
            char *at = text;
            while (*at) {
                char quote = 0;
                char *period_at = NULL;
                bool program_id_line =
                    _strnicmp(at, "PROGRAM-ID", 10) == 0;
                for (char *p = at; *p; p++) {
                    if (quote) {
                        if (*p == quote &&
                            (quote == '"' || p[1] != quote)) quote = 0;
                    } else if (*p == '\'' || *p == '"') {
                        quote = *p;
                    } else if (*p == '.' &&
                               (!p[1] || isspace((unsigned char)p[1]))) {
                        period_at = p;
                        if (!program_id_line) break;
                    }
                }
                if (period_at) {
                    if (!pending.length) {
                        pending_line = line_number;
                        pending_column = (int)(at - cursor) + 1;
                    }
                    char saved = period_at[1];
                    char *part_end = period_at + 1;
                    *part_end = '\0';
                    if (pending.length &&
                        !cobol_buffer_append(&pending, " ", 1))
                        goto parse_memory;
                    if (!cobol_buffer_append(&pending, at,
                                             strlen(at))) goto parse_memory;
                    if (!cobol_parse_line(pending.text,
                                          pending_line ? pending_line
                                                       : line_number,
                                          pending_column,
                                          head, tail, procedure, diagnostic,
                                          diagnostic_size)) goto parse_error;
                    pending.length = 0;
                    pending.text[0] = '\0';
                    *part_end = saved;
                    at = aft_trim(part_end);
                    pending_line = line_number;
                    pending_column = (int)(at - cursor) + 1;
                    continue;
                }
                bool was_empty = pending.length == 0;
                if (!cobol_buffer_append(&pending, at, strlen(at)))
                    goto parse_memory;
                if (was_empty) {
                    pending_line = line_number;
                    pending_column = (int)(at - cursor) + 1;
                }
                break;
            }
        } else if (*text) {
            if (pending.length &&
                !cobol_buffer_append(&pending, " ", 1))
                goto parse_memory;
            if (!pending.length) {
                pending_line = line_number;
                pending_column = (int)(text - cursor) + 1;
            }
            if (!cobol_buffer_append(&pending, text, strlen(text)))
                goto parse_memory;
        }
        if (!end) break;
        cursor = end + 1;
        line_number++;
    }
    if (pending.length &&
        !cobol_parse_line(pending.text, pending_line, pending_column,
                          head, tail, procedure,
                          diagnostic, diagnostic_size))
        goto parse_error;
    free(pending.text);
    free(copy);
    cobol_link_data(*head);
    cobol_layout_data(*head);
    cobol_resolve_file_keys(*head);
    return true;
parse_memory:
    snprintf(diagnostic, diagnostic_size, "Out of memory parsing COBOL");
parse_error:
    free(pending.text);
    free(copy);
    return false;
}

