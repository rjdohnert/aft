#define _CRT_SECURE_NO_WARNINGS
#include "cobol_internal.h"

const CobolNode *cobol_find_data(const CobolNode *list,
                                        const char *name) {
    char clean[256] = {0};
    char parts[8][128] = {{0}};
    int part_count = 0;
    strncpy(clean, name, sizeof(clean) - 1);
    char *paren = clean;
    while ((paren = strchr(paren, '(')) != NULL) {
        int depth = 1;
        char *end = paren + 1;
        while (*end && depth) {
            if (*end == '(') depth++;
            else if (*end == ')') depth--;
            end++;
        }
        if (depth) break;
        memmove(paren, end, strlen(end) + 1);
    }
    for (char *p = clean; *p; p++) {
        if (*p == ',') *p = ' ';
        if (*p == '.') *p = ' ';
    }
    cobol_name(clean);
    char *p = clean;
    while (*p && part_count < 8) {
        while (isspace((unsigned char)*p)) p++;
        if (!*p) break;
        char *start = p;
        while (*p && !isspace((unsigned char)*p)) p++;
        size_t length = (size_t)(p - start);
        if (length == 2 && _strnicmp(start, "OF", 2) == 0) continue;
        if (length == 2 && _strnicmp(start, "IN", 2) == 0) continue;
        if (length >= sizeof(parts[part_count])) length =
            sizeof(parts[part_count]) - 1;
        memcpy(parts[part_count], start, length);
        parts[part_count][length] = '\0';
        part_count++;
    }
    if (!part_count) return NULL;
    const CobolNode *first = NULL;
    for (const CobolNode *node = list; node; node = node->next) {
        if (node->kind != CB_DATA ||
            _stricmp(node->name, parts[0]) != 0)
            continue;
        const CobolNode *ancestor = node->parent;
        int qi = 1;
        while (qi < part_count && ancestor) {
            if (_stricmp(ancestor->name, parts[qi]) == 0) qi++;
            ancestor = ancestor->parent;
        }
        if (qi == part_count) {
            if (!first) first = node;
            else return NULL;
        }
    }
    return first;
}

bool cobol_is_occurs_index(const CobolNode *list, const char *name) {
    for (const CobolNode *node = list; node; node = node->next)
        if (node->kind == CB_DATA &&
            (node->occurs > 1 || node->variable_occurs) &&
            node->name2[0] && _stricmp(node->name2, name) == 0)
            return true;
    return false;
}


void cobol_validate_subscripts(const char *reference,
                                      const CobolNode *list,
                                      int line,
                                      AftDiagnostics *diagnostics) {
    const CobolNode *item = cobol_find_data(list, reference);
    if (!item) return;
    int expected = 0;
    for (const CobolNode *q = item; q; q = q->parent)
        if (q->occurs > 1 || q->variable_occurs) expected++;
    const char *p = reference;
    int actual = 0;
    while ((p = strchr(p, '(')) != NULL) {
        const char *close = strchr(p + 1, ')');
        if (!close) break;
        if (strchr(p + 1, ':') &&
            (!close || strchr(p + 1, ':') < close)) {
            p = close + 1;
            continue;
        }
        actual++;
        for (const char *comma = strchr(p + 1, ',');
             comma && comma < close; comma = strchr(comma + 1, ','))
            actual++;
        p = close + 1;
    }
    if (actual != expected) {
        char message[256];
        snprintf(message, sizeof(message),
                 "Reference '%s' requires %d subscript%s, found %d.",
                 reference, expected, expected == 1 ? "" : "s", actual);
        aft_diag_add(diagnostics, AFT_DIAG_ERROR, line, 1, message);
        return;
    }
    if (actual) {
        const char *paren = strchr(reference, '(');
        const CobolNode *occurring = item;
        while (occurring && occurring->occurs <= 1 &&
               !occurring->variable_occurs)
            occurring = occurring->parent;
        while (paren && occurring) {
            char value[64] = {0};
            const char *end = strchr(paren + 1, ',');
            const char *close = strchr(paren + 1, ')');
            if (!end || (close && close < end)) end = close;
            if (!end) break;
            size_t n = (size_t)(end - (paren + 1));
            if (n < sizeof(value)) {
                memcpy(value, paren + 1, n);
                value[n] = '\0';
                char *q = aft_trim(value), *trailing = NULL;
                long literal = strtol(q, &trailing, 10);
                if (trailing == q + strlen(q) &&
                    (literal < 1 || literal > occurring->occurs)) {
                    aft_diag_add(diagnostics, AFT_DIAG_ERROR, line, 1,
                                 "COBOL subscript is outside its OCCURS range.");
                    return;
                }
            }
            occurring = occurring->parent;
            while (occurring && occurring->occurs <= 1 &&
                   !occurring->variable_occurs)
                occurring = occurring->parent;
            paren = *end == ',' ? strchr(end, '(') : strchr(end + 1, '(');
        }
    }
}

void cobol_validate(CobolNode *head, AftDiagnostics *diagnostics) {
    int if_depth = 0;
    int evaluate_depth = 0;
    int perform_depth = 0;
    int search_depth = 0, read_depth = 0, write_depth = 0;
    int rewrite_depth = 0, call_depth = 0, start_depth = 0, delete_depth = 0;
    int unstring_depth = 0;
    int return_depth = 0;
    for (CobolNode *node = head; node; node = node->next) {
        if (node->kind == CB_IF &&
            (cobol_find_word(node->value, "IS NUMERIC") ||
             cobol_find_word(node->value, "IS NOT NUMERIC"))) {
            char first[128] = {0};
            sscanf(node->value, "%127s", first);
            const CobolNode *subject = cobol_find_data(head, first);
            if (!subject || strcmp(subject->type, "char") == 0)
                aft_diag_add(
                    diagnostics, AFT_DIAG_ERROR, node->line, node->column,
                    "IS NUMERIC on alphanumeric data requires manual "
                    "migration in this bounded numeric model.");
        }
        if (node->kind == CB_FILE && node->name2[0] &&
            !cobol_find_data(head, node->name2))
            aft_diag_add(diagnostics, AFT_DIAG_ERROR, node->line,
                         node->column,
                         "FILE STATUS item is not declared in DATA DIVISION.");
        if (node->kind == CB_FILE && node->value3[0] &&
            !cobol_find_data(head, node->value3))
            aft_diag_add(diagnostics, AFT_DIAG_ERROR, node->line,
                         node->column,
                         "RECORD/RELATIVE KEY item is not declared in the "
                         "file record description.");
        if (node->kind == CB_DATA && node->redefines && !node->overlay_id)
            aft_diag_add(diagnostics, AFT_DIAG_ERROR, node->line, 1,
                         "COBOL REDEFINES has an incompatible or unsupported physical layout.");
        if (node->kind == CB_DATA && node->variable_occurs) {
            const CobolNode *depending =
                cobol_find_data(head, node->value3);
            if (!depending) {
                aft_diag_add(diagnostics, AFT_DIAG_ERROR, node->line,
                             node->column,
                             "OCCURS DEPENDING ON control item is not declared.");
            } else if (strcmp(depending->type, "long") != 0 &&
                       strcmp(depending->type, "decimal") != 0) {
                aft_diag_add(
                    diagnostics, AFT_DIAG_ERROR, node->line, node->column,
                    "OCCURS DEPENDING ON control item must be numeric.");
            } else if (depending->decimal_scale != 0) {
                aft_diag_add(
                    diagnostics, AFT_DIAG_ERROR, node->line, node->column,
                    "OCCURS DEPENDING ON control item must be integer-valued.");
            }
        }
        if (node->kind == CB_DATA || node->kind == CB_PARAGRAPH) {
            for (CobolNode *other = node->next; other; other = other->next) {
                if (other->kind == node->kind &&
                    other->parent == node->parent &&
                    _stricmp(other->name, node->name) == 0) {
                    aft_diag_add(diagnostics, AFT_DIAG_ERROR,
                                 other->line, 1,
                                 node->kind == CB_DATA
                                     ? "Duplicate COBOL data name."
                                     : "Duplicate COBOL paragraph.");
                    break;
                }
            }
        }
        if (node->kind == CB_PERFORM) {
            bool found = false;
            for (CobolNode *candidate = head; candidate;
                 candidate = candidate->next)
                if (candidate->kind == CB_PARAGRAPH &&
                    _stricmp(candidate->name, node->name) == 0) found = true;
            if (!found)
                aft_diag_add(diagnostics, AFT_DIAG_WARNING, node->line, 1,
                             "PERFORM target is external or not resolved in this source.");
            if (node->name2[0]) {
                bool found_thru = false;
                bool start_seen = false, end_before_start = false;
                for (CobolNode *candidate = head; candidate;
                     candidate = candidate->next) {
                    if (candidate->kind != CB_PARAGRAPH) continue;
                    if (_stricmp(candidate->name, node->name) == 0)
                        start_seen = true;
                    if (_stricmp(candidate->name, node->name2) == 0) {
                        if (!start_seen) end_before_start = true;
                        found_thru = true;
                    }
                }
                if (!found_thru)
                    aft_diag_add(diagnostics, AFT_DIAG_ERROR, node->line, 1,
                                 "PERFORM THRU target paragraph does not exist.");
                else if (end_before_start)
                    aft_diag_add(diagnostics, AFT_DIAG_ERROR, node->line, 1,
                                 "PERFORM THRU range is reversed.");
            }
        } else if (node->kind == CB_GOTO) {
            bool found = false;
            for (CobolNode *candidate = head; candidate;
                 candidate = candidate->next)
                if (candidate->kind == CB_PARAGRAPH &&
                    _stricmp(candidate->name, node->name) == 0) found = true;
            if (!found)
                aft_diag_add(diagnostics, AFT_DIAG_ERROR, node->line, 1,
                             "GO TO target paragraph does not exist.");
        } else if (node->kind == CB_IF) {
            if_depth++;
        } else if (node->kind == CB_ELSE && if_depth == 0) {
            aft_diag_add(diagnostics, AFT_DIAG_ERROR, node->line, 1,
                         "ELSE without matching IF.");
        } else if (node->kind == CB_ENDIF) {
            if (if_depth == 0)
                aft_diag_add(diagnostics, AFT_DIAG_ERROR, node->line, 1,
                             "END-IF without matching IF.");
            else if_depth--;
        } else if (node->kind == CB_EVALUATE) {
            evaluate_depth++;
        } else if (node->kind == CB_END_EVALUATE) {
            if (evaluate_depth == 0)
                aft_diag_add(diagnostics, AFT_DIAG_ERROR, node->line, 1,
                             "END-EVALUATE without matching EVALUATE.");
            else evaluate_depth--;
        } else if (node->kind == CB_PERFORM_UNTIL ||
                   node->kind == CB_PERFORM_VARYING) {
            perform_depth++;
        } else if (node->kind == CB_ENDPERFORM) {
            if (perform_depth == 0)
                aft_diag_add(diagnostics, AFT_DIAG_ERROR, node->line, 1,
                             "END-PERFORM without matching inline PERFORM.");
            else perform_depth--;
        } else if (node->kind == CB_SEARCH || node->kind == CB_SEARCH_ALL) {
            search_depth++;
            char table_name[128] = {0}, index_name[128] = {0};
            sscanf(node->value, "%127s", table_name);
            const char *varying = cobol_find_word(node->value, "VARYING");
            if (varying) sscanf(aft_trim((char *)varying), "%127s", index_name);
            const CobolNode *table = cobol_find_data(head, table_name);
            if (!table || (table->occurs <= 1 && !table->variable_occurs) ||
                (!index_name[0] && !table->name2[0]))
                aft_diag_add(diagnostics, AFT_DIAG_ERROR, node->line, 1,
                             "SEARCH requires an OCCURS item and a representable VARYING index.");
        } else if (node->kind == CB_ENDSEARCH) {
            if (!search_depth)
                aft_diag_add(diagnostics, AFT_DIAG_ERROR, node->line, 1,
                             "END-SEARCH without matching SEARCH.");
            else search_depth--;
        } else if (node->kind == CB_READ && node->condition) {
            read_depth++;
        } else if (node->kind == CB_ENDREAD) {
            if (!read_depth)
                aft_diag_add(diagnostics, AFT_DIAG_ERROR, node->line, 1,
                             "END-READ without scoped READ.");
            else read_depth--;
        } else if (node->kind == CB_WRITE && node->condition) {
            write_depth++;
        } else if (node->kind == CB_ENDWRITE) {
            if (!write_depth)
                aft_diag_add(diagnostics, AFT_DIAG_ERROR, node->line, 1,
                             "END-WRITE without scoped WRITE.");
            else write_depth--;
        } else if (node->kind == CB_REWRITE && node->condition) {
            rewrite_depth++;
        } else if (node->kind == CB_ENDREWRITE) {
            if (!rewrite_depth)
                aft_diag_add(diagnostics, AFT_DIAG_ERROR, node->line, 1,
                             "END-REWRITE without scoped REWRITE.");
            else rewrite_depth--;
        } else if (node->kind == CB_CALL && node->condition) {
            call_depth++;
            if (!cobol_find_data(head, node->value)) {
                char target[128] = {0};
                sscanf(node->value, "%127s", target);
                if (!cobol_find_data(head, target))
                    aft_diag_add(diagnostics, AFT_DIAG_ERROR, node->line, 1,
                                 "CALL ON EXCEPTION is only representable with a dynamic program name.");
            }
        } else if (node->kind == CB_ENDCALL) {
            if (!call_depth)
                aft_diag_add(diagnostics, AFT_DIAG_ERROR, node->line, 1,
                             "END-CALL without scoped CALL.");
            else call_depth--;
        } else if (node->kind == CB_START && node->condition) {
            start_depth++;
        } else if (node->kind == CB_ENDSTART) {
            if (!start_depth)
                aft_diag_add(diagnostics, AFT_DIAG_ERROR, node->line, 1,
                             "END-START without scoped START.");
            else start_depth--;
        } else if (node->kind == CB_DELETE && node->condition) {
            delete_depth++;
        } else if (node->kind == CB_ENDDELETE) {
            if (!delete_depth)
                aft_diag_add(diagnostics, AFT_DIAG_ERROR, node->line, 1,
                             "END-DELETE without scoped DELETE.");
            else delete_depth--;
        } else if (node->kind == CB_UNSTRING && node->condition) {
            unstring_depth++;
        } else if (node->kind == CB_ENDUNSTRING) {
            if (!unstring_depth)
                aft_diag_add(diagnostics, AFT_DIAG_ERROR, node->line, 1,
                             "END-UNSTRING without scoped UNSTRING.");
            else unstring_depth--;
        } else if (node->kind == CB_RETURN && node->condition) {
            return_depth++;
        } else if (node->kind == CB_ENDRETURN) {
            if (!return_depth)
                aft_diag_add(diagnostics, AFT_DIAG_ERROR, node->line, 1,
                             "END-RETURN without scoped RETURN.");
            else return_depth--;
        }
        if (node->kind == CB_SORT || node->kind == CB_MERGE) {
            bool input_procedure =
                cobol_find_word(node->value, "INPUT PROCEDURE") != NULL;
            bool output_procedure =
                cobol_find_word(node->value, "OUTPUT PROCEDURE") != NULL;
            if ((!cobol_find_word(node->value, "USING") &&
                 !input_procedure) ||
                (!cobol_find_word(node->value, "GIVING") &&
                 !output_procedure) ||
                !cobol_find_word(node->value, "KEY"))
                aft_diag_add(diagnostics, AFT_DIAG_ERROR, node->line, 1,
                             "SORT/MERGE requires KEY plus either USING or "
                             "INPUT PROCEDURE, and GIVING or OUTPUT PROCEDURE.");
            char first[128] = {0}, second[128] = {0};
            char output[128] = {0}, key[128] = {0};
            const char *using = cobol_find_word(node->value, "USING");
            const char *giving = cobol_find_word(node->value, "GIVING");
            const char *key_at = cobol_find_word(node->value, "KEY");
            if (using)
                sscanf(aft_trim((char *)using), "%127s %127s", first, second);
            if (giving) sscanf(aft_trim((char *)giving), "%127s", output);
            if (key_at) sscanf(aft_trim((char *)key_at), "%127s", key);
            cobol_name(first);
            cobol_name(output);
            bool input_file = false, output_file = false;
            for (CobolNode *file = head; file; file = file->next)
                if (file->kind == CB_FILE) {
                    if (_stricmp(file->name, first) == 0) input_file = true;
                    if (_stricmp(file->name, output) == 0) output_file = true;
                }
            if ((!input_file && !input_procedure) ||
                (!output_file && !output_procedure) ||
                !cobol_find_data(head, key))
                aft_diag_add(diagnostics, AFT_DIAG_ERROR, node->line, 1,
                             "SORT/MERGE files and key item must be declared.");
            if (node->kind == CB_MERGE) {
                cobol_name(second);
                bool second_file = false;
                for (CobolNode *file = head; file; file = file->next)
                    if (file->kind == CB_FILE &&
                        _stricmp(file->name, second) == 0) second_file = true;
                if (!second_file && !input_procedure)
                    aft_diag_add(diagnostics, AFT_DIAG_ERROR, node->line, 1,
                                 "MERGE requires two declared USING files.");
            }
            const char *procedure_phrases[] = {
                input_procedure ? cobol_find_word(node->value,
                                                      "INPUT PROCEDURE") : NULL,
                output_procedure ? cobol_find_word(node->value,
                                                       "OUTPUT PROCEDURE") : NULL
            };
            for (int procedure_index = 0; procedure_index < 2;
                 procedure_index++) {
                const char *phrase = procedure_phrases[procedure_index];
                if (!phrase) continue;
                char names[2][128] = {{0}};
                while (isspace((unsigned char)*phrase)) phrase++;
                if (_strnicmp(phrase, "IS ", 3) == 0) phrase += 3;
                sscanf(phrase, "%127s", names[0]);
                const char *thru = cobol_find_word(phrase, "THRU");
                if (thru) sscanf(aft_trim((char *)thru), "%127s", names[1]);
                for (int name_index = 0; name_index < 2; name_index++) {
                    if (!names[name_index][0]) continue;
                    bool found = false;
                    for (CobolNode *paragraph = head; paragraph;
                         paragraph = paragraph->next)
                        if (paragraph->kind == CB_PARAGRAPH &&
                            _stricmp(paragraph->name,
                                         cobol_name(names[name_index])) == 0)
                            found = true;
                    if (!found)
                        aft_diag_add(
                            diagnostics, AFT_DIAG_ERROR, node->line, 1,
                            "SORT/MERGE procedure paragraph is not declared "
                            "in this program.");
                }
            }
        }
        if (node->kind == CB_UNSTRING &&
            (cobol_find_word(node->value, "DELIMITED BY ALL") ||
             cobol_find_word(node->value, " OR "))) {
            aft_diag_add(diagnostics, AFT_DIAG_ERROR, node->line, 1,
                         "UNSTRING OR/ALL delimiter alternatives have no bounded "
                         "single-scan mapping in the portable runtime; list a "
                         "single DELIMITED BY value.");
        }
        if (node->kind == CB_EVALUATE &&
            cobol_find_word(node->value, "TRUE"))
            aft_diag_add(diagnostics, AFT_DIAG_ERROR, node->line, 1,
                         "EVALUATE TRUE is outside the bounded subject form.");
        if ((node->kind == CB_START || node->kind == CB_DELETE) &&
            (!cobol_find_word(node->value, "KEY") &&
             !cobol_find_word(node->value, "RECORD")))
            aft_diag_add(diagnostics, AFT_DIAG_ERROR, node->line, 1,
                         "START/DELETE requires an explicit representable key or current RECORD.");
        if (node->kind == CB_DELETE) {
            char file_name[128] = {0};
            sscanf(node->value, "%127s", file_name);
            bool indexed = false;
            for (CobolNode *file = head; file; file = file->next)
                if (file->kind == CB_FILE &&
                    _stricmp(file->name, file_name) == 0)
                    indexed = file->organization[0] != '\0';
            if (!indexed)
                aft_diag_add(diagnostics, AFT_DIAG_ERROR, node->line, 1,
                             "DELETE is only representable for indexed or relative keyed files.");
        }
        if (node->kind == CB_MOVE || node->kind == CB_COMPUTE ||
            node->kind == CB_ADD || node->kind == CB_SUBTRACT ||
            node->kind == CB_MULTIPLY || node->kind == CB_DIVIDE ||
            node->kind == CB_ACCEPT) {
            const CobolNode *target = cobol_find_data(head, node->name);
            if (!target && _stricmp(node->name, "RETURN-CODE") != 0) {
                char message[256];
                snprintf(message, sizeof(message),
                         "Undeclared COBOL data item '%s'.", node->name);
                aft_diag_add(diagnostics, AFT_DIAG_ERROR, node->line, 1,
                             message);
            } else if (target && strcmp(target->type, "char") == 0 &&
                       (node->kind == CB_COMPUTE || node->kind == CB_ADD ||
                        node->kind == CB_SUBTRACT || node->kind == CB_MULTIPLY ||
                        node->kind == CB_DIVIDE)) {
                aft_diag_add(diagnostics, AFT_DIAG_ERROR, node->line, 1,
                             "Arithmetic operation requires numeric PIC.");
            }
            cobol_validate_subscripts(node->name, head, node->line, diagnostics);
            if (node->kind == CB_MOVE && target && target->is_group) {
                const CobolNode *source =
                    cobol_find_data(head, node->value);
                if (!source || !source->is_group ||
                    source->storage_size != target->storage_size)
                    aft_diag_add(diagnostics, AFT_DIAG_ERROR, node->line, 1,
                                     "COBOL group MOVE requires equally sized group items.");
            }
        }
        if (node->kind == CB_DISPLAY || node->kind == CB_MOVE ||
            node->kind == CB_COMPUTE || node->kind == CB_ADD ||
            node->kind == CB_SUBTRACT || node->kind == CB_MULTIPLY ||
            node->kind == CB_DIVIDE || node->kind == CB_IF) {
            const char *p = node->value;
            while (*p) {
                if (*p == '\'' || *p == '"') {
                    char quote = *p++;
                    while (*p && *p != quote) p++;
                    if (*p) p++;
                    continue;
                }
                if (!(isalpha((unsigned char)*p) || *p == '_')) {
                    p++;
                    continue;
                }
                char name[128] = {0};
                size_t length = 0;
                while ((isalnum((unsigned char)p[length]) ||
                        p[length] == '_' || p[length] == '-') &&
                       length + 1 < sizeof(name)) {
                    name[length] = p[length];
                    length++;
                }
                name[length] = '\0';
                char qualified[256] = {0};
                memcpy(qualified, p, length);
                const char *q = p + length;
                if (*q == '(') {
                    int depth = 1;
                    q++;
                    while (*q && depth) {
                        if (*q == '(') depth++;
                        else if (*q == ')') depth--;
                        q++;
                    }
                }
                for (;;) {
                    const char *space = q;
                    while (isspace((unsigned char)*q)) q++;
                    if (_strnicmp(q, "OF", 2) != 0 &&
                        _strnicmp(q, "IN", 2) != 0) {
                        q = space;
                        break;
                    }
                    q += 2;
                    while (isspace((unsigned char)*q)) q++;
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
                }
                size_t qualified_length = (size_t)(q - p);
                if (qualified_length >= sizeof(qualified))
                    qualified_length = sizeof(qualified) - 1;
                memcpy(qualified, p, qualified_length);
                qualified[qualified_length] = '\0';
                p += qualified_length;
                if (_stricmp(name, "AND") == 0 ||
                    _stricmp(name, "OR") == 0 ||
                    _stricmp(name, "NOT") == 0 ||
                    _stricmp(name, "OF") == 0 ||
                    _stricmp(name, "IN") == 0 ||
                    _stricmp(name, "IS") == 0 ||
                    _stricmp(name, "EQUAL") == 0 ||
                    _stricmp(name, "GREATER") == 0 ||
                    _stricmp(name, "LESS") == 0 ||
                    _stricmp(name, "THAN") == 0 ||
                    _stricmp(name, "TO") == 0 ||
                    _stricmp(name, "ZERO") == 0 ||
                    _stricmp(name, "ZEROS") == 0 ||
                    _stricmp(name, "ZEROES") == 0 ||
                    _stricmp(name, "SPACE") == 0 ||
                    _stricmp(name, "SPACES") == 0)
                    continue;
                if (_stricmp(name, "RETURN-CODE") != 0 &&
                    !cobol_find_data(head, qualified) &&
                    !cobol_is_occurs_index(head, name)) {
                    char message[256];
                    snprintf(message, sizeof(message),
                             "Undeclared COBOL data item '%.200s'.", qualified);
                    aft_diag_add(diagnostics, AFT_DIAG_ERROR, node->line, 1,
                                 message);
                }
            }
        }
    }
    if (if_depth > 0)
        aft_diag_add(diagnostics, AFT_DIAG_ERROR, head ? head->line : 1, 1,
                     "COBOL IF is missing END-IF.");
    if (evaluate_depth > 0)
        aft_diag_add(diagnostics, AFT_DIAG_ERROR, head ? head->line : 1, 1,
                     "COBOL EVALUATE is missing END-EVALUATE.");
    if (perform_depth > 0)
        aft_diag_add(diagnostics, AFT_DIAG_ERROR, head ? head->line : 1, 1,
                     "Inline PERFORM is missing END-PERFORM.");
    if (search_depth > 0)
        aft_diag_add(diagnostics, AFT_DIAG_ERROR, head ? head->line : 1, 1,
                     "COBOL SEARCH is missing END-SEARCH.");
    if (read_depth || write_depth || rewrite_depth || call_depth ||
        start_depth || delete_depth || unstring_depth || return_depth)
        aft_diag_add(diagnostics, AFT_DIAG_ERROR, head ? head->line : 1, 1,
                     "COBOL scoped file/CALL statement is missing its END-* terminator.");
}

