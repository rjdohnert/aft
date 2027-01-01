#define _CRT_SECURE_NO_WARNINGS
#include "cobol_internal.h"
#include "cobol_runtime_prelude.h"

static void cobol_emit_stmt(Emitter *emitter, CobolNode *node,
                            const CobolNode *data_list, bool cpp_output);

static void cobol_emit_size_error(Emitter *emitter, CobolNode *node,
                                  const CobolNode *data_list,
                                  bool cpp_output) {
    if (!node->value3[0]) return;
    const char *dest_name = node->name2[0] ? node->name2 : node->name;
    const CobolNode *dest = cobol_find_data(data_list, dest_name);
    if (!dest) return;
    aft_emit_indent(emitter);
    aft_emit_text(emitter, "if (aft_cobol_size_error(");
    cobol_emit_data_ref(emitter, dest);
    aft_emit_text(emitter, ", %d)) {\n", dest->picture_digits);
    emitter->indent++;
    aft_emit_indent(emitter);
    cobol_emit_data_ref(emitter, dest);
    aft_emit_text(emitter, " = _aft_old_%d;\n", node->line);
    CobolNode *handler = NULL, *tail = NULL;
    bool procedure = true;
    char diagnostic[512] = {0};
    char text[512] = {0};
    snprintf(text, sizeof(text), "%s", node->value3);
    if (cobol_parse_line(text, node->line, node->column,
                         &handler, &tail, &procedure,
                         diagnostic, sizeof(diagnostic)) && handler)
        cobol_emit_stmt(emitter, handler, data_list, cpp_output);
    free_cobol(handler);
    emitter->indent--;
    aft_emit_indent(emitter);
    aft_emit_text(emitter, "}\n");
}

static void cobol_emit_search(Emitter *emitter, CobolNode *node,
                              const CobolNode *data_list, bool cpp_output) {
    char table_name[128] = {0}, index_name[128] = {0};
    sscanf(node->value, "%127s", table_name);
    const char *varying = cobol_find_word(node->value, "VARYING");
    if (varying) sscanf(aft_trim((char *)varying), "%127s", index_name);
    const CobolNode *table = cobol_find_data(data_list, table_name);
    if (table && !index_name[0] && table->name2[0])
        snprintf(index_name, sizeof(index_name), "%s", table->name2);
    CobolNode *end = node->next;
    while (end && end->kind != CB_ENDSEARCH) end = end->next;
    if (!table || (table->occurs <= 1 && !table->variable_occurs) ||
        !end || !index_name[0]) return;
    aft_emit_indent(emitter);
    aft_emit_text(emitter,
                  "{ int _aft_search_found = 0; for (");
    cobol_emit_ref(emitter, data_list, index_name);
    aft_emit_text(emitter,
                  " = 1; ");
    cobol_emit_ref(emitter, data_list, index_name);
    aft_emit_text(emitter, " <= %d && !_aft_search_found; ",
                  table->occurs);
    cobol_emit_ref(emitter, data_list, index_name);
    aft_emit_text(emitter, "++) {\n");
    emitter->indent++;
    bool first = true;
    for (CobolNode *clause = node->next; clause && clause != end;
         clause = clause->next) {
        if (clause->kind != CB_WHEN) continue;
        CobolNode *body_end = clause->next;
        while (body_end && body_end != end && body_end->kind != CB_WHEN &&
               body_end->kind != CB_AT_END)
            body_end = body_end->next;
        aft_emit_indent(emitter);
        aft_emit_text(emitter, first ? "if (" : "else if (");
        cobol_emit_condition(emitter, clause->value, data_list);
        aft_emit_text(emitter, ") { _aft_search_found = 1;\n");
        emitter->indent++;
        for (CobolNode *body = clause->next; body && body != body_end;
             body = body->next)
            if (body->kind != CB_DATA) cobol_emit_stmt(emitter, body,
                                                       data_list, cpp_output);
        emitter->indent--;
        aft_emit_indent(emitter);
        aft_emit_text(emitter, "}\n");
        first = false;
        if (body_end == end) break;
    }
    emitter->indent--;
    aft_emit_indent(emitter);
    aft_emit_text(emitter, "}\n");
    CobolNode *at_end = node->next;
    while (at_end && at_end != end && at_end->kind != CB_AT_END)
        at_end = at_end->next;
    if (at_end) {
        aft_emit_indent(emitter);
        aft_emit_text(emitter, "if (!_aft_search_found) {\n");
        emitter->indent++;
        CobolNode *body = at_end->next;
        while (body && body != end && body->kind != CB_WHEN) {
            cobol_emit_stmt(emitter, body, data_list, cpp_output);
            body = body->next;
        }
        emitter->indent--;
        aft_emit_indent(emitter);
        aft_emit_text(emitter, "}\n");
    }
    aft_emit_indent(emitter);
    aft_emit_text(emitter, "}\n");
    search_skip_until = end;
}

static void cobol_emit_stmt(Emitter *emitter, CobolNode *node,
                            const CobolNode *data_list, bool cpp_output) {
    if (search_skip_until) {
        if (node == search_skip_until)
            search_skip_until = NULL;
        else
            return;
    }
    bool arithmetic = node->kind == CB_MOVE || node->kind == CB_COMPUTE ||
                      node->kind == CB_ADD || node->kind == CB_SUBTRACT ||
                      node->kind == CB_MULTIPLY || node->kind == CB_DIVIDE;
    bool bounded_runtime =
        arithmetic || node->kind == CB_CALL || node->kind == CB_UNSTRING ||
        node->kind == CB_OPEN || node->kind == CB_CLOSE ||
        node->kind == CB_READ || node->kind == CB_WRITE ||
        node->kind == CB_REWRITE || node->kind == CB_START ||
        node->kind == CB_DELETE || node->kind == CB_SORT ||
        node->kind == CB_MERGE || node->kind == CB_SEARCH ||
        node->kind == CB_SEARCH_ALL;
    aft_emit_map(emitter, node->line, node->column,
                 bounded_runtime ? AFT_CONFIDENCE_APPROXIMATE
                                 : AFT_CONFIDENCE_SUPPORTED);
    if (arithmetic && node->value3[0]) {
        const char *dest_name =
            node->name2[0] ? node->name2 : node->name;
        const CobolNode *dest = cobol_find_data(data_list, dest_name);
        if (dest) {
            aft_emit_indent(emitter);
            aft_emit_text(emitter, "long long _aft_old_%d = ",
                          node->line);
            cobol_emit_data_ref(emitter, dest);
            aft_emit_text(emitter, ";\n");
        }
    }
    switch (node->kind) {
        case CB_SORT:
        case CB_MERGE: {
            char first[128] = {0}, second[128] = {0}, output[128] = {0};
            char key[128] = {0};
            const char *using = cobol_find_word(node->value, "USING");
            const char *giving = cobol_find_word(node->value, "GIVING");
            const char *key_at = cobol_find_word(node->value, "KEY");
            if (using) {
                sscanf(aft_trim((char *)using), "%127s %127s", first, second);
                if (_stricmp(second, "GIVING") == 0) second[0] = '\0';
            }
            if (giving) sscanf(aft_trim((char *)giving), "%127s", output);
            if (key_at) {
                sscanf(aft_trim((char *)key_at), "%127s", key);
                if (_stricmp(key, "IS") == 0)
                    sscanf(aft_trim((char *)key_at + 3), "%127s", key);
            }
            cobol_name(first);
            cobol_name(second);
            cobol_name(output);
            const CobolNode *key_data = cobol_find_data(data_list, key);
            const CobolNode *in_file = NULL, *in_file2 = NULL, *out_file = NULL;
            for (const CobolNode *f = data_list; f; f = f->next) {
                if (f->kind != CB_FILE) continue;
                if (_stricmp(f->name, first) == 0) in_file = f;
                if (second[0] && _stricmp(f->name, second) == 0) in_file2 = f;
                if (_stricmp(f->name, output) == 0) out_file = f;
            }
            int offset = 0;
            if (key_data) {
                for (const CobolNode *child = key_data->parent ?
                     key_data->parent->child : NULL;
                     child && child != key_data; child = child->sibling)
                    offset += child->storage_size;
            }
            const char *input_procedure =
                cobol_find_word(node->value, "INPUT PROCEDURE");
            const char *output_procedure =
                cobol_find_word(node->value, "OUTPUT PROCEDURE");
            char input_start[128] = {0}, input_end[128] = {0};
            char output_start[128] = {0}, output_end[128] = {0};
            if (input_procedure) {
                const char *p = aft_trim((char *)input_procedure);
                if (_strnicmp(p, "IS ", 3) == 0) p += 3;
                sscanf(p, "%127s", input_start);
                const char *thru = cobol_find_word(p, "THRU");
                if (thru) sscanf(aft_trim((char *)thru), "%127s", input_end);
            }
            if (output_procedure) {
                const char *p = aft_trim((char *)output_procedure);
                if (_strnicmp(p, "IS ", 3) == 0) p += 3;
                sscanf(p, "%127s", output_start);
                const char *thru = cobol_find_word(p, "THRU");
                if (thru) sscanf(aft_trim((char *)thru), "%127s", output_end);
            }
            cobol_name(input_start); cobol_name(input_end);
            cobol_name(output_start); cobol_name(output_end);
            aft_emit_indent(emitter);
            aft_emit_text(emitter, "char _aft_sort_input_%d[1200], "
                                  "_aft_sort_output_%d[1200];\n",
                          node->line, node->line);
            if (input_procedure) {
                aft_emit_indent(emitter);
                aft_emit_text(emitter, "snprintf(_aft_sort_input_%d, "
                                      "sizeof(_aft_sort_input_%d), \"%%s.aft-input\", ",
                              node->line, node->line);
                cobol_emit_file_path(emitter, out_file, data_list);
                aft_emit_text(emitter, ");\n");
                aft_emit_indent(emitter);
                aft_emit_text(emitter,
                              "_aft_sort_procedure_file = fopen("
                              "_aft_sort_input_%d, \"w\");\n", node->line);
                bool active = false;
                for (const CobolNode *p = data_list; p; p = p->next) {
                    if (p->kind != CB_PARAGRAPH) continue;
                    if (_stricmp(p->name, input_start) == 0) active = true;
                    if (active) {
                        aft_emit_indent(emitter);
                        aft_emit_text(emitter, "%s(0);\n", p->name);
                    }
                    if (active &&
                        (_stricmp(p->name, input_end[0] ? input_end :
                                           input_start) == 0)) break;
                }
                aft_emit_indent(emitter);
                aft_emit_text(emitter, "if (_aft_sort_procedure_file) "
                                      "fclose(_aft_sort_procedure_file); "
                                      "_aft_sort_procedure_file = 0;\n");
            }
            if (output_procedure) {
                aft_emit_indent(emitter);
                aft_emit_text(emitter, "snprintf(_aft_sort_output_%d, "
                                      "sizeof(_aft_sort_output_%d), \"%%s.aft-sort\", ",
                              node->line, node->line);
                cobol_emit_file_path(emitter, out_file, data_list);
                aft_emit_text(emitter, ");\n");
            }
            aft_emit_indent(emitter);
            aft_emit_text(emitter, "aft_cobol_sort_files(");
            if (input_procedure)
                aft_emit_text(emitter, "_aft_sort_input_%d", node->line);
            else cobol_emit_file_path(emitter, in_file, data_list);
            aft_emit_text(emitter, ", ");
            if (in_file2) cobol_emit_file_path(emitter, in_file2, data_list);
            else aft_emit_text(emitter, "0");
            aft_emit_text(emitter, ", ");
            if (output_procedure)
                aft_emit_text(emitter, "_aft_sort_output_%d", node->line);
            else cobol_emit_file_path(emitter, out_file, data_list);
            aft_emit_text(emitter, ", %d, %d, %d);\n", offset,
                          key_data ? key_data->storage_size : 1024,
                          cobol_find_word(node->value, "DESCENDING") != NULL);
            if (output_procedure) {
                aft_emit_indent(emitter);
                aft_emit_text(emitter,
                              "_aft_sort_procedure_file = fopen("
                              "_aft_sort_output_%d, \"r\");\n", node->line);
                bool active = false;
                for (const CobolNode *p = data_list; p; p = p->next) {
                    if (p->kind != CB_PARAGRAPH) continue;
                    if (_stricmp(p->name, output_start) == 0) active = true;
                    if (active) {
                        aft_emit_indent(emitter);
                        aft_emit_text(emitter, "%s(0);\n", p->name);
                    }
                    if (active &&
                        (_stricmp(p->name, output_end[0] ? output_end :
                                           output_start) == 0)) break;
                }
                aft_emit_indent(emitter);
                aft_emit_text(emitter, "if (_aft_sort_procedure_file) "
                                      "fclose(_aft_sort_procedure_file); "
                                      "_aft_sort_procedure_file = 0;\n");
            }
            break;
        }
        case CB_SEARCH:
        case CB_SEARCH_ALL:
            cobol_emit_search(emitter, node, data_list, cpp_output);
            break;
        case CB_ENDSEARCH:
            break;
        case CB_OPEN: {
            char mode[32] = {0}, file_name[128] = {0};
            sscanf(node->value, "%31s %127s", mode, file_name);
            cobol_name(file_name);
            const CobolNode *file = cobol_find_data(data_list, file_name);
            for (const CobolNode *f = data_list; f; f = f->next)
                if (f->kind == CB_FILE && _stricmp(f->name, file_name) == 0) {
                    file = f;
                    break;
                }
            aft_emit_indent(emitter);
            if (file && file->kind == CB_FILE) {
                aft_emit_text(emitter, "_aft_file_%s = fopen(", file->name);
                if (file->value[0] && (file->value[0] == '\'' ||
                                       file->value[0] == '"'))
                    cobol_emit_value(emitter, file->value);
                else if (file->value[0])
                    cobol_emit_ref(emitter, data_list, file->value);
                else aft_emit_text(emitter, "\"%s.dat\"", file->name);
                aft_emit_text(emitter, ", \"%s\");\n",
                              _stricmp(mode, "INPUT") == 0 ? "r" :
                              _stricmp(mode, "EXTEND") == 0 ? "a" :
                              _stricmp(mode, "I-O") == 0 ? "r+" : "w");
                aft_emit_indent(emitter);
                aft_emit_text(emitter, "if (_aft_file_%s && aft_cobol_lock("
                                      "_aft_file_%s, %d)) { fclose(_aft_file_%s); "
                                      "_aft_file_%s = 0; }\n",
                              file->name, file->name,
                              _stricmp(mode, "INPUT") == 0 ? 0 : 1,
                              file->name, file->name);
                aft_emit_indent(emitter);
                cobol_emit_file_status(emitter, file, data_list, "00");
                aft_emit_indent(emitter);
                aft_emit_text(emitter, "if (!_aft_file_%s) {",
                              file->name);
                cobol_emit_file_status(emitter, file, data_list, "35");
                aft_emit_text(emitter, "}\n");
            }
            break;
        }
        case CB_CLOSE: {
            char name[128] = {0};
            sscanf(node->value, "%127s", name);
            cobol_name(name);
            aft_emit_indent(emitter);
            aft_emit_text(emitter, "if (_aft_file_%s) { aft_cobol_unlock("
                                  "_aft_file_%s); fclose(_aft_file_%s); "
                                  "_aft_file_%s = 0; }\n",
                              name, name, name, name);
            for (const CobolNode *f = data_list; f; f = f->next)
                if (f->kind == CB_FILE && _stricmp(f->name, name) == 0) {
                    cobol_emit_file_status(emitter, f, data_list, "00");
                    break;
                }
            break;
        }
        case CB_RELEASE: {
            char record[128] = {0};
            sscanf(node->value, "%127s", record);
            aft_emit_indent(emitter);
            aft_emit_text(emitter, "if (!_aft_sort_procedure_file || "
                                  "fprintf(_aft_sort_procedure_file, \"%%s\\n\", ");
            cobol_emit_ref(emitter, data_list, record);
            aft_emit_text(emitter, ") < 0) RETURN_CODE = 30;\n");
            break;
        }
        case CB_RETURN: {
            char work[128] = {0}, into[128] = {0};
            sscanf(node->value, "%127s", work);
            const char *into_at = cobol_find_word(node->value, "INTO");
            if (into_at) sscanf(aft_trim((char *)into_at), "%127s", into);
            aft_emit_indent(emitter);
            aft_emit_text(emitter, "if (%saft_cobol_read_record(_aft_sort_procedure_file, ",
                          node->condition_not ? "" : "!");
            if (into[0]) cobol_emit_ref(emitter, data_list, into);
            else aft_emit_text(emitter, "_aft_record_%s", work);
            aft_emit_text(emitter, ", ");
            if (into[0]) {
                const CobolNode *target = cobol_find_data(data_list, into);
                aft_emit_text(emitter, "%d",
                              target ? target->parent ? target->storage_size :
                                                       target->size :
                                       1024);
            } else {
                aft_emit_text(emitter, "1024");
            }
            const CobolNode *return_target =
                into[0] ? cobol_find_data(data_list, into) : NULL;
            aft_emit_text(emitter, ", %d)) {\n",
                          return_target && return_target->parent ? 0 : 1);
            emitter->indent++;
            if (!node->condition) {
                aft_emit_indent(emitter);
                aft_emit_text(emitter, "RETURN_CODE = 10;\n");
                emitter->indent--;
                aft_emit_indent(emitter);
                aft_emit_text(emitter, "} \n");
            }
            break;
        }
        case CB_READ: {
            char file_name[128] = {0}, into[128] = {0};
            sscanf(node->value, "%127s", file_name);
            cobol_name(file_name);
            const char *into_at = cobol_find_word(node->value, "INTO");
            if (into_at) sscanf(aft_trim((char *)into_at), "%127s", into);
            cobol_name(into);
            const CobolNode *file = cobol_first_file(data_list);
            for (const CobolNode *f = data_list; f; f = f->next)
                if (f->kind == CB_FILE && _stricmp(f->name, file_name) == 0) {
                    file = f;
                    break;
                }
            if (file) {
                aft_emit_indent(emitter);
                if (node->condition) cobol_emit_file_status(emitter, file,
                                                            data_list, "00");
                bool keyed_read =
                    file->organization[0] &&
                    !cobol_find_word(node->value, "NEXT");
                if (keyed_read) {
                    const char *key_at = cobol_find_word(node->value, "KEY IS");
                    const char *key_expr = key_at ? aft_trim((char *)key_at) :
                                                     file->value3;
                    aft_emit_text(emitter, "int _aft_keyed_read_%d = "
                                          "aft_cobol_start(_aft_file_%s, ",
                                  node->line, file->name);
                    const CobolNode *key_data =
                        key_expr ? cobol_find_data(data_list, key_expr) : NULL;
                    if (key_data && strcmp(key_data->type, "char") != 0)
                        aft_emit_text(emitter, "aft_cobol_decimal_text(");
                    if (key_expr && *key_expr)
                        cobol_emit_ref(emitter, data_list, key_expr);
                    else aft_emit_text(emitter, "\"\"");
                    if (key_data && strcmp(key_data->type, "char") != 0)
                        aft_emit_text(emitter, ", %d)",
                                      key_data->decimal_scale);
                    aft_emit_text(emitter, ", 0, %d, %d);\n",
                                  file->key_offset, file->key_size);
                    aft_emit_indent(emitter);
                }
                aft_emit_text(emitter, "if (");
                if (keyed_read)
                    aft_emit_text(emitter, node->condition_not
                                               ? "_aft_keyed_read_%d && "
                                               : "!_aft_keyed_read_%d || !",
                                  node->line);
                else if (!node->condition_not)
                    aft_emit_text(emitter, "!");
                aft_emit_text(emitter, "aft_cobol_read_record(_aft_file_%s, ",
                              file->name);
                if (into[0]) cobol_emit_ref(emitter, data_list, into);
                else aft_emit_text(emitter, "_aft_record_%s", file->name);
                aft_emit_text(emitter, ", ");
                if (into[0]) {
                    const CobolNode *target = cobol_find_data(data_list, into);
                    aft_emit_text(emitter, "%d",
                                  target ? target->parent
                                               ? target->storage_size
                                               : target->size
                                         : 1024);
                } else aft_emit_text(emitter, "1024");
                {
                    const CobolNode *target =
                        into[0] ? cobol_find_data(data_list, into) : NULL;
                    aft_emit_text(emitter, ", %d)) ",
                                  target && target->parent ? 0 : 1);
                }
                aft_emit_text(emitter, "{\n");
                emitter->indent++;
                cobol_emit_file_status(
                    emitter, file, data_list,
                    node->condition_not ? "00" :
                    keyed_read ? "23" : "10");
                if (node->condition) {
                    /* The scoped AT END phrase owns this block until END-READ. */
                } else {
                    emitter->indent--;
                    aft_emit_indent(emitter);
                    aft_emit_text(emitter, "} else { ");
                    cobol_emit_file_status(emitter, file, data_list, "00");
                    aft_emit_text(emitter, " }\n");
                }
            }
            break;
        }
        case CB_WRITE:
        case CB_REWRITE: {
            char record[128] = {0};
            sscanf(node->value, "%127s", record);
            cobol_name(record);
            const CobolNode *file = cobol_first_file(data_list);
            const CobolNode *record_data = cobol_find_data(data_list, record);
            if (record_data && record_data->file_name[0])
                for (const CobolNode *candidate = data_list; candidate;
                     candidate = candidate->next)
                    if (candidate->kind == CB_FILE &&
                        _stricmp(candidate->name, record_data->file_name) == 0)
                        file = candidate;
            if (file) {
                if (node->condition)
                    cobol_emit_file_status(emitter, file, data_list, "00");
                aft_emit_indent(emitter);
                if (node->kind == CB_REWRITE)
                    aft_emit_text(emitter, "fseek(_aft_file_%s, -_aft_last_%s, SEEK_CUR); ",
                                  file->name, file->name);
                if (file->organization[0] && node->condition_not) {
                    cobol_emit_file_status(emitter, file, data_list, "00");
                } else if (file->organization[0]) {
                    aft_emit_text(emitter,
                                  "_aft_last_%s = aft_cobol_write_keyed("
                                  "_aft_file_%s, ",
                                  file->name, file->name);
                    cobol_emit_ref(emitter, data_list, record);
                    aft_emit_text(emitter, ", %d, %d);\n",
                                  file->key_offset, file->key_size);
                } else {
                    aft_emit_text(emitter, "_aft_last_%s = fprintf(_aft_file_%s, "
                                          "\"%%s\\n\", ",
                                  file->name, file->name);
                    cobol_emit_ref(emitter, data_list, record);
                    aft_emit_text(emitter, ");\n");
                }
                aft_emit_indent(emitter);
                aft_emit_text(emitter, "if (_aft_last_%s %s 0) {\n",
                              file->name, node->condition_not ? ">=" : "<");
                emitter->indent++;
                if (file->organization[0]) {
                    aft_emit_indent(emitter);
                    aft_emit_text(emitter, "if (_aft_last_%s == -2) ",
                                  file->name);
                    cobol_emit_file_status(emitter, file, data_list, "22");
                    aft_emit_indent(emitter);
                    aft_emit_text(emitter, "else ");
                    cobol_emit_file_status(emitter, file, data_list, "30");
                } else {
                    cobol_emit_file_status(emitter, file, data_list,
                                           node->condition_not ? "00" : "30");
                }
                if (node->condition) {
                    aft_emit_text(emitter, "");
                } else {
                    emitter->indent--;
                    aft_emit_indent(emitter);
                    aft_emit_text(emitter, "} else {");
                    cobol_emit_file_status(emitter, file, data_list, "00");
                    aft_emit_text(emitter, " }\n");
                }
            }
            break;
        }
        case CB_DELETE: {
            char file_name[128] = {0};
            sscanf(node->value, "%127s", file_name);
            cobol_name(file_name);
            const CobolNode *file = NULL;
            for (const CobolNode *f = data_list; f; f = f->next)
                if (f->kind == CB_FILE &&
                    _stricmp(f->name, file_name) == 0) file = f;
            if (file && file->organization[0]) {
                const char *key = cobol_find_word(node->value, "IS");
                if (!key && file->value3[0]) key = file->value3;
                if (node->condition)
                    cobol_emit_file_status(emitter, file, data_list, "00");
                aft_emit_indent(emitter);
                aft_emit_text(emitter,
                              "if (_aft_file_%s) { aft_cobol_unlock(_aft_file_%s); "
                              "fclose(_aft_file_%s); "
                              "_aft_file_%s = 0; }\n",
                              file->name, file->name, file->name, file->name);
                aft_emit_indent(emitter);
                aft_emit_text(emitter, "int _aft_delete_%d = "
                                      "aft_cobol_delete_key(", node->line);
                cobol_emit_file_path(emitter, file, data_list);
                aft_emit_text(emitter, ", ");
                if (key) {
                    const char *key_expression = aft_trim((char *)key);
                    const CobolNode *key_data =
                        cobol_find_data(data_list, key_expression);
                    if (key_data && strcmp(key_data->type, "char") != 0)
                        aft_emit_text(emitter, "aft_cobol_decimal_text(");
                    cobol_emit_ref(emitter, data_list, key_expression);
                    if (key_data && strcmp(key_data->type, "char") != 0)
                        aft_emit_text(emitter, ", %d)", key_data->decimal_scale);
                }
                else aft_emit_text(emitter, "\"\"");
                        aft_emit_text(emitter, ", %d, %d);\n",
                                      file->key_offset, file->key_size);
                aft_emit_indent(emitter);
                aft_emit_text(emitter, "if (_aft_delete_%d) _aft_file_%s = "
                                      "fopen(", node->line, file->name);
                cobol_emit_file_path(emitter, file, data_list);
                aft_emit_text(emitter, ", \"r+\");\n");
                aft_emit_indent(emitter);
                aft_emit_text(emitter, "if (%s_aft_delete_%d) {\n",
                              node->condition_not ? "" : "!",
                              node->line);
                emitter->indent++;
                cobol_emit_file_status(emitter, file, data_list,
                                       node->condition_not ? "00" : "23");
                if (!node->condition) {
                    emitter->indent--;
                    aft_emit_indent(emitter);
                    aft_emit_text(emitter, "} else { ");
                    cobol_emit_file_status(emitter, file, data_list, "00");
                    aft_emit_text(emitter, " }\n");
                }
            }
            break;
        }
        case CB_START: {
            char file_name[128] = {0};
            sscanf(node->value, "%127s", file_name);
            cobol_name(file_name);
            const CobolNode *file = NULL;
            for (const CobolNode *f = data_list; f; f = f->next)
                if (f->kind == CB_FILE &&
                    _stricmp(f->name, file_name) == 0) file = f;
            const char *key = cobol_find_word(node->value, "IS");
            if (!key) key = cobol_find_word(node->value, "EQUAL");
            if (file && key) {
                int comparison = 1;
                const char *key_expression = aft_trim((char *)key);
                if (_strnicmp(key_expression, "NOT <", 5) == 0) {
                    key_expression += 5;
                    comparison = 1;
                } else if (key_expression[0] == '=') {
                    key_expression++;
                    comparison = 0;
                } else if (key_expression[0] == '>') {
                    key_expression++;
                    if (*key_expression == '=') key_expression++;
                    else comparison = 2;
                }
                key_expression = aft_trim((char *)key_expression);
                if (node->condition)
                    cobol_emit_file_status(emitter, file, data_list, "00");
                aft_emit_indent(emitter);
                aft_emit_text(emitter, "if (%saft_cobol_start(_aft_file_%s, ",
                              node->condition_not ? "" : "!", file->name);
                const CobolNode *key_data = cobol_find_data(data_list,
                                                            key_expression);
                if (key_data && strcmp(key_data->type, "char") != 0)
                    aft_emit_text(emitter, "aft_cobol_decimal_text(");
                cobol_emit_ref(emitter, data_list, key_expression);
                if (key_data && strcmp(key_data->type, "char") != 0)
                    aft_emit_text(emitter, ", %d)", key_data->decimal_scale);
                aft_emit_text(emitter, ", %d, %d, %d)) {\n", comparison,
                              file->key_offset, file->key_size);
                emitter->indent++;
                cobol_emit_file_status(emitter, file, data_list,
                                       node->condition_not ? "00" : "23");
                if (!node->condition) {
                    emitter->indent--;
                    aft_emit_indent(emitter);
                    aft_emit_text(emitter, "} else { ");
                    cobol_emit_file_status(emitter, file, data_list, "00");
                    aft_emit_text(emitter, " }\n");
                }
            }
            break;
        }
        case CB_ENDREAD:
        case CB_ENDWRITE:
        case CB_ENDREWRITE:
        case CB_ENDSTART:
        case CB_ENDDELETE:
            emitter->indent--;
            aft_emit_indent(emitter);
            aft_emit_text(emitter, "}\n");
            break;
        case CB_ENDRETURN:
            emitter->indent--;
            aft_emit_indent(emitter);
            aft_emit_text(emitter, "}\n");
            break;
        case CB_ENDUNSTRING:
            emitter->indent--;
            aft_emit_indent(emitter);
            aft_emit_text(emitter, "}\n");
            emitter->indent--;
            aft_emit_indent(emitter);
            aft_emit_text(emitter, "}\n");
            break;
        case CB_ENDCALL:
            emitter->indent--;
            aft_emit_indent(emitter);
            aft_emit_text(emitter, "}\n");
            break;
        case CB_GOTO:
            aft_emit_indent(emitter);
            aft_emit_text(emitter, cobol_emit_main ?
                          "%s(1); return 0;\n" : "%s(1); return;\n",
                          node->name);
            break;
        case CB_EXIT:
            aft_emit_indent(emitter);
            if (_strnicmp(node->value, "PROGRAM", 7) == 0) {
                aft_emit_text(emitter, cobol_emit_main ?
                              "return 0;\n" : "return;\n");
            } else if (cobol_exit_continuation[0]) {
                if (cobol_emit_main)
                    aft_emit_text(emitter, "%s(1); return 0;\n",
                                  cobol_exit_continuation);
                else
                    aft_emit_text(emitter,
                                  "if (_aft_fallthrough) %s(1); return;\n",
                                  cobol_exit_continuation);
            } else {
                aft_emit_text(emitter, cobol_emit_main ?
                              "return 0;\n" : "return;\n");
            }
            break;
        case CB_CONTINUE:
            aft_emit_indent(emitter);
            aft_emit_text(emitter, ";\n");
            break;
        case CB_STRING: {
            const char *into = cobol_find_word(node->value, "INTO");
            if (into) {
                char target[128] = {0}, pointer[128] = {0};
                sscanf(aft_trim((char *)into), "%127s", target);
                const char *ptr_at = cobol_find_word(into, "POINTER");
                if (ptr_at) sscanf(aft_trim((char *)ptr_at), "%127s", pointer);
                const CobolNode *dest = cobol_find_data(data_list, target);
                char operands[8][256] = {{0}};
                char delims[8][128] = {{0}};
                int operand_count = 0;
                const char *p = node->value;
                const char *end = into - 4;
                bool expect_delim = false;
                while (p < end && operand_count < 8) {
                    while (p < end && isspace((unsigned char)*p)) p++;
                    if (p >= end) break;
                    const char *start = p;
                    if (*p == '\'' || *p == '"') {
                        char quote = *p++;
                        while (p < end && !(*p == quote &&
                               (quote != '\'' || p[1] != quote))) p++;
                        if (p < end) p++;
                    } else {
                        while (p < end && !isspace((unsigned char)*p)) p++;
                    }
                    size_t len = (size_t)(p - start);
                    char tok[256] = {0};
                    if (len >= sizeof(tok)) continue;
                    memcpy(tok, start, len);
                    if (_stricmp(tok, "DELIMITED") == 0 ||
                        _stricmp(tok, "BY") == 0) {
                        if (_stricmp(tok, "BY") == 0) expect_delim = true;
                        continue;
                    }
                    if (expect_delim) {
                        if (operand_count > 0 && _stricmp(tok, "SIZE") != 0)
                            aft_str_copy(delims[operand_count - 1], sizeof(delims[0]), tok);
                        expect_delim = false;
                        continue;
                    }
                    memcpy(operands[operand_count], tok, sizeof(tok));
                    operand_count++;
                }
                aft_emit_indent(emitter);
                aft_emit_text(emitter, "{ char *_aft_sp = ");
                if (dest && !strchr(target, '('))
                    cobol_emit_data_ref(emitter, dest);
                else cobol_emit_ref(emitter, data_list, target);
                aft_emit_text(emitter, "; size_t _aft_sc = ");
                if (strchr(target, '(')) {
                    const char *colon = strchr(target, ':');
                    aft_emit_text(emitter, "%d; ", colon ? atoi(colon + 1) + 1 : 2);
                } else {
                    aft_emit_text(emitter, "sizeof(");
                    cobol_emit_ref(emitter, data_list, target);
                    aft_emit_text(emitter, "); ");
                }
                if (pointer[0]) {
                    aft_emit_text(emitter, "size_t _aft_ptr = (size_t)(");
                    cobol_emit_ref(emitter, data_list, pointer);
                    aft_emit_text(emitter, " > 0 ? ");
                    cobol_emit_ref(emitter, data_list, pointer);
                    aft_emit_text(emitter, " - 1 : 0); ");
                } else {
                    aft_emit_text(emitter, "_aft_sp[0] = '\\0'; ");
                }
                for (int i = 0; i < operand_count; i++) {
                    aft_emit_text(emitter, "{ const char *_aft_part = ");
                    if (operands[i][0] == '\'' || operands[i][0] == '"') {
                        cobol_emit_value(emitter, operands[i]);
                    } else {
                        const CobolNode *arg =
                            cobol_find_data(data_list, operands[i]);
                        if (arg && strcmp(arg->type, "char") != 0)
                            aft_emit_text(emitter, "aft_cobol_decimal_text(");
                        cobol_emit_ref(emitter, data_list, operands[i]);
                        if (arg && strcmp(arg->type, "char") != 0)
                            aft_emit_text(emitter, ", %d)", arg->decimal_scale);
                    }
                    aft_emit_text(emitter, "; size_t _aft_plen = strlen(_aft_part); ");
                    if (delims[i][0]) {
                        aft_emit_text(emitter, "const char *_aft_dl = ");
                        if (_stricmp(delims[i], "SPACE") == 0 ||
                            _stricmp(delims[i], "SPACES") == 0)
                            aft_emit_text(emitter, "\" \"");
                        else
                            cobol_emit_value(emitter, delims[i]);
                        aft_emit_text(emitter,
                                      "; const char *_aft_hit = strstr(_aft_part, _aft_dl); "
                                      "if (_aft_hit) _aft_plen = (size_t)(_aft_hit - _aft_part); ");
                    }
                    if (pointer[0]) {
                        aft_emit_text(
                            emitter,
                            "if (_aft_ptr + 1 < _aft_sc) { "
                            "size_t _aft_take = _aft_plen < (_aft_sc - _aft_ptr - 1) ? _aft_plen : (_aft_sc - _aft_ptr - 1); "
                            "memcpy(_aft_sp + _aft_ptr, _aft_part, _aft_take); "
                            "_aft_ptr += _aft_take; _aft_sp[_aft_ptr] = '\\0'; } } ");
                    } else {
                        aft_emit_text(
                            emitter,
                            "size_t _aft_cur = strlen(_aft_sp); "
                            "if (_aft_cur + 1 < _aft_sc) { "
                            "size_t _aft_take = _aft_plen < (_aft_sc - _aft_cur - 1) ? _aft_plen : (_aft_sc - _aft_cur - 1); "
                            "memcpy(_aft_sp + _aft_cur, _aft_part, _aft_take); "
                            "_aft_sp[_aft_cur + _aft_take] = '\\0'; } } ");
                    }
                }
                if (pointer[0]) {
                    cobol_emit_ref(emitter, data_list, pointer);
                    aft_emit_text(emitter, " = (long)(_aft_ptr + 1); ");
                }
                aft_emit_text(emitter, "}\n");
            }
            break;
        }
        case CB_UNSTRING: {
            const char *into = cobol_find_word(node->value, "INTO");
            if (into) {
                char source[128] = {0};
                sscanf(node->value, "%127s", source);
                char targets[8][128] = {{0}};
                char delimiters[8][128] = {{0}};
                char counts[8][128] = {{0}};
                int target_count = 0;
                const char *p = aft_trim((char *)into);
                while (*p && target_count < 8) {
                    char token[128] = {0};
                    sscanf(p, "%127s", token);
                    if (_stricmp(token, "TALLYING") == 0 ||
                        _stricmp(token, "WITH") == 0 ||
                        _stricmp(token, "POINTER") == 0) break;
                    strcpy(targets[target_count++], token);
                    p += strlen(token);
                    while (isspace((unsigned char)*p)) p++;
                    if (_strnicmp(p, "DELIMITER IN ", 13) == 0) {
                        p += 13;
                        sscanf(p, "%127s", delimiters[target_count - 1]);
                        p += strlen(delimiters[target_count - 1]);
                        while (isspace((unsigned char)*p)) p++;
                    } else if (_strnicmp(p, "DELIMITER ", 10) == 0) {
                        const char *in = cobol_find_word(p, "IN");
                        if (in) {
                            sscanf(aft_trim((char *)in),
                                   "%127s", delimiters[target_count - 1]);
                            p = in + strlen(delimiters[target_count - 1]);
                        }
                    }
                    if (_strnicmp(p, "COUNT IN ", 9) == 0) {
                        p += 9;
                        sscanf(p, "%127s", counts[target_count - 1]);
                        p += strlen(counts[target_count - 1]);
                        while (isspace((unsigned char)*p)) p++;
                    }
                }
                char delimiter[128] = {0};
                const char *delimited = cobol_find_word(node->value, "DELIMITED BY");
                if (delimited) sscanf(aft_trim((char *)delimited), "%127s", delimiter);
                if (!delimiter[0]) strcpy(delimiter, "\" ,\\t\\n\"");
                char pointer[128] = {0}, tally[128] = {0};
                const char *pointer_at = cobol_find_word(node->value,
                                                        "POINTER");
                const char *tally_at = cobol_find_word(node->value, "TALLYING IN");
                if (pointer_at) sscanf(aft_trim((char *)pointer_at),
                                       "%127s", pointer);
                if (tally_at) sscanf(aft_trim((char *)tally_at),
                                     "%127s", tally);
                const CobolNode *source_data =
                    cobol_find_data(data_list, source);
                aft_emit_indent(emitter);
                aft_emit_text(emitter,
                              "{ char _aft_unstring[1024]; snprintf("
                              "_aft_unstring, sizeof(_aft_unstring), \"%%s\", ");
                cobol_emit_ref(emitter, data_list, source);
                aft_emit_text(emitter, "); char *_aft_cursor = _aft_unstring + (");
                if (pointer[0])
                    cobol_emit_ref(emitter, data_list, pointer);
                else aft_emit_text(emitter, "1");
                aft_emit_text(emitter, " > 1 ? ");
                if (pointer[0])
                    cobol_emit_ref(emitter, data_list, pointer);
                else aft_emit_text(emitter, "1");
                aft_emit_text(emitter, " - 1 : 0);\n");
                emitter->indent++;
                aft_emit_indent(emitter);
                aft_emit_text(emitter, "int _aft_unstring_overflow = 0;\n");
                for (int i = 0; i < target_count; i++) {
                    aft_emit_indent(emitter);
                    aft_emit_text(emitter, "int _aft_unstring_step_%d = "
                                  "aft_cobol_unstring_step(&_aft_cursor, ", i);
                    cobol_emit_value(emitter, delimiter);
                    aft_emit_text(emitter, ", ");
                    cobol_emit_ref(emitter, data_list, targets[i]);
                    aft_emit_text(emitter, ", sizeof(");
                    cobol_emit_ref(emitter, data_list, targets[i]);
                    aft_emit_text(emitter, ")");
                    if (counts[i][0]) {
                        aft_emit_text(emitter, ", &");
                        cobol_emit_ref(emitter, data_list, counts[i]);
                    } else {
                        aft_emit_text(emitter, ", 0");
                    }
                    if (delimiters[i][0]) {
                        aft_emit_text(emitter, ", ");
                        cobol_emit_ref(emitter, data_list, delimiters[i]);
                        aft_emit_text(emitter, ", sizeof(");
                        cobol_emit_ref(emitter, data_list, delimiters[i]);
                        aft_emit_text(emitter, ")");
                    } else {
                        aft_emit_text(emitter, ", 0, 0");
                    }
                    aft_emit_text(emitter, ");\n");
                    aft_emit_indent(emitter);
                    aft_emit_text(emitter, "if (_aft_unstring_step_%d == 1) {\n", i);
                    emitter->indent++;
                    if (tally[0]) {
                        aft_emit_indent(emitter);
                        cobol_emit_ref(emitter, data_list, tally);
                        aft_emit_text(emitter, "++;\n");
                    }
                    emitter->indent--;
                    aft_emit_indent(emitter);
                    aft_emit_text(emitter, "}\n");
                    aft_emit_indent(emitter);
                    aft_emit_text(emitter,
                                  "else if (_aft_unstring_step_%d < 0) "
                                  "_aft_unstring_overflow = 1;\n", i);
                }
                if (pointer[0]) {
                    aft_emit_indent(emitter);
                    cobol_emit_ref(emitter, data_list, pointer);
                    aft_emit_text(emitter,
                                  " = (int)(_aft_cursor - _aft_unstring) + 1;\n");
                }
                if (node->condition) {
                    aft_emit_indent(emitter);
                    aft_emit_text(emitter, "if (%s_aft_unstring_overflow) {\n",
                                  node->condition_not ? "!" : "");
                    emitter->indent++;
                }
                if (!node->condition) emitter->indent--;
                aft_emit_indent(emitter);
                if (!node->condition) aft_emit_text(emitter, "}\n");
                (void)source_data;
            }
            break;
        }
        case CB_INSPECT: {
            char item[128] = {0};
            sscanf(node->value, "%127s", item);
            char old_text[128] = {0}, new_text[128] = {0};
            const char *tally = cobol_find_word(node->value, "TALLYING");
            const char *conv = cobol_find_word(node->value, "CONVERTING");
            const char *all = cobol_find_word(node->value, "ALL");
            const char *by = cobol_find_word(node->value, "BY");
            if (tally) {
                char count_var[128] = {0};
                sscanf(aft_trim((char *)tally), "%127s", count_var);
                const char *for_chars = cobol_find_word(tally, "CHARACTERS");
                const char *for_all = cobol_find_word(tally, "ALL");
                if (for_chars) {
                    aft_emit_indent(emitter);
                    cobol_emit_ref(emitter, data_list, count_var);
                    aft_emit_text(emitter, " += (long)strlen(");
                    cobol_emit_ref(emitter, data_list, item);
                    aft_emit_text(emitter, ");\n");
                } else if (for_all) {
                    sscanf(aft_trim((char *)for_all), "%127s", old_text);
                    aft_emit_indent(emitter);
                    aft_emit_text(emitter, "{ const char *_p = ");
                    cobol_emit_ref(emitter, data_list, item);
                    aft_emit_text(emitter, "; const char *_s = ");
                    cobol_emit_value(emitter, old_text);
                    aft_emit_text(
                        emitter,
                        "; size_t _sl = strlen(_s); "
                        "if (_sl > 0) while ((_p = strstr(_p, _s)) != NULL) { ");
                    cobol_emit_ref(emitter, data_list, count_var);
                    aft_emit_text(emitter, "++; _p += _sl; } }\n");
                }
            } else if (conv) {
                const char *to_kw = cobol_find_word(conv, "TO");
                if (to_kw) {
                    sscanf(aft_trim((char *)conv), "%127s", old_text);
                    sscanf(aft_trim((char *)to_kw), "%127s", new_text);
                    aft_emit_indent(emitter);
                    aft_emit_text(emitter, "{ char *_p = ");
                    cobol_emit_ref(emitter, data_list, item);
                    aft_emit_text(emitter, "; const char *_f = ");
                    cobol_emit_value(emitter, old_text);
                    aft_emit_text(emitter, ", *_t = ");
                    cobol_emit_value(emitter, new_text);
                    aft_emit_text(
                        emitter,
                        "; size_t _fl = strlen(_f), _tl = strlen(_t); "
                        "for (; *_p; ++_p) for (size_t _i = 0; _i < _fl && _i < _tl; _i++) "
                        "if (*_p == _f[_i]) { *_p = _t[_i]; break; } }\n");
                }
            } else if (all && by) {
                sscanf(aft_trim((char *)all), "%127s", old_text);
                sscanf(aft_trim((char *)by), "%127s", new_text);
                aft_emit_indent(emitter);
                aft_emit_text(emitter, "{ char *_p = ");
                cobol_emit_ref(emitter, data_list, item);
                aft_emit_text(emitter, "; char _o = ");
                cobol_emit_value(emitter, old_text);
                aft_emit_text(emitter, "[0], _n = ");
                cobol_emit_value(emitter, new_text);
                aft_emit_text(emitter,
                              "[0]; for (; *_p; ++_p) "
                              "if (*_p == _o) *_p = _n; }\n");
            }
            break;
        }
        case CB_INITIALIZE: {
            char target[128] = {0}, num_val[128] = {0}, alpha_val[128] = {0};
            sscanf(node->value, "%127s", target);
            const char *rep = cobol_find_word(node->value, "REPLACING");
            if (rep) {
                const char *p = aft_trim((char *)rep);
                while (*p) {
                    bool is_num = false, is_alpha = false;
                    if (aft_starts_with_kw(p, "NUMERIC")) {
                        is_num = true;
                        p += 7;
                    } else if (aft_starts_with_kw(p, "ALPHANUMERIC")) {
                        is_alpha = true;
                        p += 12;
                    } else if (aft_starts_with_kw(p, "ALPHABETIC")) {
                        is_alpha = true;
                        p += 10;
                    } else {
                        break;
                    }
                    while (isspace((unsigned char)*p)) p++;
                    if (aft_starts_with_kw(p, "DATA")) { p += 4; while (isspace((unsigned char)*p)) p++; }
                    if (aft_starts_with_kw(p, "BY")) { p += 2; while (isspace((unsigned char)*p)) p++; }
                    char val[128] = {0};
                    size_t vi = 0;
                    if (*p == '\'' || *p == '"') {
                        char q = *p++;
                        if (vi + 1 < sizeof(val)) val[vi++] = q;
                        while (*p && *p != q && vi + 2 < sizeof(val)) val[vi++] = *p++;
                        if (*p == q) { val[vi++] = q; p++; }
                    } else {
                        while (*p && !isspace((unsigned char)*p) && *p != '.' && vi + 1 < sizeof(val))
                            val[vi++] = *p++;
                    }
                    val[vi] = '\0';
                    if (is_num) snprintf(num_val, sizeof(num_val), "%s", val);
                    if (is_alpha) snprintf(alpha_val, sizeof(alpha_val), "%s", val);
                    while (isspace((unsigned char)*p)) p++;
                }
            }
            const CobolNode *item = cobol_find_data(data_list, target);
            if (item) {
                if (rep) cobol_emit_initialize_ex(emitter, item, num_val, alpha_val);
                else cobol_emit_initialize(emitter, item);
            }
            break;
        }
        case CB_SET: {
            char target[128] = {0}, verb[32] = {0}, source[128] = {0};
            sscanf(node->value, "%127s %31s %127s", target, verb, source);
            if (_stricmp(verb, "TO") == 0) {
                aft_emit_indent(emitter);
                const CobolNode *condition =
                    cobol_find_data(data_list, target);
                if (condition && condition->condition) {
                    if (condition->parent) {
                        if (strcmp(condition->parent->type, "char") == 0) {
                            aft_emit_text(emitter, "snprintf(");
                            cobol_emit_data_ref(emitter, condition->parent);
                            aft_emit_text(emitter, ", sizeof(");
                            cobol_emit_data_ref(emitter, condition->parent);
                            aft_emit_text(emitter, "), \"%%s\", ");
                            cobol_emit_value(emitter, condition->value);
                            aft_emit_text(emitter, ");\n");
                        } else {
                            cobol_emit_data_ref(emitter, condition->parent);
                            aft_emit_text(emitter, " = ");
                            cobol_emit_value(emitter, condition->value);
                            aft_emit_text(emitter, ";\n");
                        }
                    }
                    break;
                }
                cobol_emit_ref(emitter, data_list, target);
                aft_emit_text(emitter, " = ");
                if (_stricmp(source, "TRUE") == 0) aft_emit_text(emitter, "1");
                else if (_stricmp(source, "FALSE") == 0) aft_emit_text(emitter, "0");
                else cobol_emit_ref(emitter, data_list, source);
                aft_emit_text(emitter, ";\n");
            } else if (_stricmp(verb, "UP") == 0 ||
                       _stricmp(verb, "DOWN") == 0) {
                aft_emit_indent(emitter);
                cobol_emit_ref(emitter, data_list, target);
                aft_emit_text(emitter, " %s= ",
                              _stricmp(verb, "UP") == 0 ? "+" : "-");
                const char *by = cobol_find_word(node->value, "BY");
                if (by) cobol_emit_ref(emitter, data_list,
                                       aft_trim((char *)by));
                else aft_emit_text(emitter, "1");
                aft_emit_text(emitter, ";\n");
            }
            break;
        }
        case CB_MOVE_CORRESPONDING: {
            const CobolNode *source = cobol_find_data(data_list, node->value);
            const CobolNode *dest = cobol_find_data(data_list, node->name);
            if (source && dest) {
                for (const CobolNode *s = source->child; s; s = s->sibling) {
                    for (const CobolNode *d = dest->child; d; d = d->sibling) {
                        if (_stricmp(s->name, d->name) == 0) {
                            aft_emit_indent(emitter);
                            if (strcmp(d->type, "char") == 0 ||
                                strcmp(d->type, "edited") == 0) {
                                aft_emit_text(emitter, "snprintf(");
                                cobol_emit_data_ref(emitter, d);
                                aft_emit_text(emitter, ", sizeof(");
                                cobol_emit_data_ref(emitter, d);
                                aft_emit_text(emitter, "), \"%%s\", ");
                                cobol_emit_data_ref(emitter, s);
                                aft_emit_text(emitter, ");\n");
                            } else {
                                cobol_emit_data_ref(emitter, d);
                                aft_emit_text(emitter, " = ");
                                cobol_emit_data_ref(emitter, s);
                                aft_emit_text(emitter, ";\n");
                            }
                        }
                    }
                }
            }
            break;
        }
        case CB_CALL: {
            aft_emit_indent(emitter);
            char program[128] = {0};
            sscanf(node->value, "%127s", program);
            const CobolNode *program_data =
                cobol_find_data(data_list, program);
            char clean[128];
            snprintf(clean, sizeof(clean), "%s", program);
            cobol_name(clean);
            if (clean[0] == '\'' || clean[0] == '"') {
                char *quote = strrchr(clean, clean[0]);
                if (quote) *quote = '\0';
                memmove(clean, clean + 1, strlen(clean));
                cobol_name(clean);
            }
            const char *returning = cobol_find_word(node->value, "RETURNING");
            const char *on_exception =
                cobol_find_word(node->value, "ON EXCEPTION");
            char return_target[128] = {0};
            if (returning) {
                sscanf(aft_trim((char *)returning), "%127s", return_target);
            }
            const char *using = cobol_find_word(node->value, "USING");
            bool first = true;
            char args[16][128], modes[16][16];
            const CobolNode *arg_data[16];
            int argc = 0;
            if (using) {
                const char *p = aft_trim((char *)using);
                const char *limit = returning ? returning :
                    (on_exception ? on_exception : node->value + strlen(node->value));
                int current_mode = 0;
                while (p && p < limit && argc < 16) {
                    while (p < limit && isspace((unsigned char)*p)) p++;
                    if (p >= limit) break;
                    char token[128] = {0};
                    bool by_value = _strnicmp(p, "BY VALUE ", 9) == 0;
                    bool by_content = _strnicmp(p, "BY CONTENT ", 11) == 0;
                    bool by_ref = _strnicmp(p, "BY REFERENCE ", 13) == 0;
                    if (by_value) { p += 9; current_mode = 1; }
                    else if (by_content) { p += 11; current_mode = 2; }
                    else if (by_ref) { p += 13; current_mode = 0; }
                    while (p && isspace((unsigned char)*p)) p++;
                    if (!p || !*p) break;
                    sscanf(p, "%127s", token);
                    if (_stricmp(token, "RETURNING") == 0) break;
                    aft_str_copy(args[argc], sizeof(args[argc]), token);
                    strcpy(modes[argc], current_mode == 1 ? "value" :
                           current_mode == 2 ? "content" : "reference");
                    arg_data[argc] = cobol_find_data(data_list, token);
                    argc++;
                    p += strlen(token);
                }
            }
            for (int i = 0; i < argc; i++) {
                if (strcmp(modes[i], "content") != 0) continue;
                if (arg_data[i] &&
                    (strcmp(arg_data[i]->type, "char") == 0 ||
                     strcmp(arg_data[i]->type, "edited") == 0)) {
                    aft_emit_text(emitter, "{ char _aft_content_%d[%d]; memcpy("
                                  "_aft_content_%d, ", i,
                                  arg_data[i]->storage_size,
                                  i);
                    cobol_emit_ref(emitter, data_list, args[i]);
                    aft_emit_text(emitter, ", %d);\n",
                                  arg_data[i]->storage_size);
                } else {
                    aft_emit_text(emitter, "{ long long _aft_content_%d = ",
                                  i);
                    if (arg_data[i])
                        cobol_emit_ref(emitter, data_list, args[i]);
                    else cobol_emit_value(emitter, args[i]);
                    aft_emit_text(emitter, ";\n");
                }
            }
            if (program_data) {
                aft_emit_text(emitter, "if (aft_cobol_alpha_equal(");
                cobol_emit_data_ref(emitter, program_data);
                aft_emit_text(emitter, ", %d, \"abs\")) {\n",
                              program_data->storage_size);
                emitter->indent++;
                aft_emit_indent(emitter);
            }
            if (return_target[0]) {
                cobol_emit_ref(emitter, data_list, return_target);
                aft_emit_text(emitter, " = ");
            }
            aft_emit_text(emitter, "%s(", program_data ? "abs" : clean);
            bool paragraph_call = false;
            for (const CobolNode *p = data_list; p; p = p->next)
                if (p->kind == CB_PARAGRAPH &&
                    _stricmp(p->name, clean) == 0) paragraph_call = true;
            if (paragraph_call && argc == 0) aft_emit_text(emitter, "0");
            for (int i = 0; i < argc; i++) {
                if (!first) aft_emit_text(emitter, ", ");
                if (strcmp(modes[i], "content") == 0) {
                    aft_emit_text(emitter,
                                  arg_data[i] &&
                                      (strcmp(arg_data[i]->type, "char") == 0 ||
                                       strcmp(arg_data[i]->type, "edited") == 0)
                                      ? " _aft_content_%d"
                                      : " &_aft_content_%d", i);
                } else {
                    if (strcmp(modes[i], "reference") == 0 &&
                        args[i][0] != '\'' && args[i][0] != '"' &&
                        (!arg_data[i] ||
                         (strcmp(arg_data[i]->type, "char") != 0 &&
                          strcmp(arg_data[i]->type, "edited") != 0)))
                        aft_emit_text(emitter, "&");
                    cobol_emit_ref(emitter, data_list, args[i]);
                }
                first = false;
            }
            aft_emit_text(emitter, ");\n");
            if (program_data && node->condition && !node->condition_not) {
                emitter->indent--;
                aft_emit_indent(emitter);
                aft_emit_text(emitter, "} else {\n");
                emitter->indent++;
            }
            else if (program_data && node->condition) {
                /* NOT ON EXCEPTION executes inside the successful branch. */
            }
            else if (program_data) {
                emitter->indent--;
                aft_emit_indent(emitter);
                aft_emit_text(emitter, "} ");
                aft_emit_indent(emitter);
                aft_emit_text(emitter,
                              "else { fprintf(stderr, "
                              "\"AFT: unsupported dynamic COBOL program name\\n\"); "
                              "RETURN_CODE = 71; }\n");
            }
            for (int i = argc - 1; i >= 0; i--)
                if (strcmp(modes[i], "content") == 0 && arg_data[i]) {
                    aft_emit_text(emitter, "}\n");
                }
            break;
        }
        case CB_GOBACK:
            aft_emit_indent(emitter);
            aft_emit_text(emitter, cobol_emit_main
                ? "return (int)RETURN_CODE;\n" : "return;\n");
            break;
        case CB_DISPLAY:
            cobol_emit_display(emitter, node->value, data_list, cpp_output,
                               node->no_advance,
                               _stricmp(node->name, "STDERR") == 0 ||
                               _stricmp(node->name, "SYSERR") == 0);
            break;
        case CB_ACCEPT:
            aft_emit_indent(emitter);
            {
                const CobolNode *target = cobol_find_data(
                    data_list, node->name2[0] ? node->name2 : node->name);
                if (target && strcmp(target->type, "decimal") == 0) {
                    aft_emit_text(emitter, "{ long double _aft_in = 0; ");
                    aft_emit_text(emitter, cpp_output
                                               ? "std::cin >> _aft_in; "
                                               : "scanf(\"%%Lf\", &_aft_in); ");
                    cobol_emit_data_ref(emitter, target);
                    aft_emit_text(emitter,
                                  " = aft_cobol_assign_decimal(_aft_in, %d); }\n",
                                  target->decimal_scale);
                } else if (target && strcmp(target->type, "char") == 0) {
                    if (cpp_output) {
                        aft_emit_text(emitter, "std::cin >> ");
                        cobol_emit_data_ref(emitter, target);
                        aft_emit_text(emitter, ";\n");
                    } else {
                        aft_emit_text(emitter, "scanf(\"%%%ds\", ",
                                      target->size - 1);
                        cobol_emit_data_ref(emitter, target);
                        aft_emit_text(emitter, ");\n");
                    }
                } else {
                    aft_emit_text(emitter, cpp_output ? "std::cin >> "
                                                      : "scanf(\"%%ld\", &");
                    cobol_emit_data_ref(emitter, target);
                    aft_emit_text(emitter, cpp_output ? ";\n" : ");\n");
                }
            }
            break;
        case CB_MOVE: {
            const CobolNode *target = cobol_find_data(data_list, node->name);
            aft_emit_indent(emitter);
            if (target && target->is_group) {
                const CobolNode *source =
                    cobol_find_data(data_list, node->value);
                aft_emit_text(emitter, "memmove(&");
                cobol_emit_ref(emitter, data_list, node->name);
                aft_emit_text(emitter, ", &");
                cobol_emit_ref(emitter, data_list, node->value);
                aft_emit_text(emitter, ", %d)",
                              source && source->storage_size <
                              target->storage_size
                                  ? source->storage_size
                                  : target->storage_size);
            } else if (target && strcmp(target->type, "edited") == 0) {
                const CobolNode *source =
                    cobol_find_data(data_list, node->value);
                int scale = source ? source->decimal_scale : 0;
                const char *literal_decimal = source ? NULL :
                    strchr(node->value, '.');
                if (literal_decimal) {
                    const char *fraction = literal_decimal + 1;
                    scale = (int)strspn(fraction, "0123456789");
                }
                char source_name[128];
                strncpy(source_name, node->value, sizeof(source_name) - 1);
                source_name[sizeof(source_name) - 1] = '\0';
                aft_trim(source_name);
                cobol_name(source_name);
                aft_emit_text(emitter, "aft_cobol_format_edited(");
                cobol_emit_ref(emitter, data_list, node->name);
                aft_emit_text(emitter, ", sizeof(");
                cobol_emit_ref(emitter, data_list, node->name);
                aft_emit_text(emitter, "), ");
                if (source) cobol_emit_ref(emitter, data_list, node->value);
                else if (literal_decimal) {
                    aft_emit_text(emitter, "aft_cobol_assign_decimal(");
                    cobol_emit_value(emitter, source_name);
                    aft_emit_text(emitter, ", %d)", scale);
                } else cobol_emit_value(emitter, source_name);
                aft_emit_text(emitter, ", %d, \"%s\", %d", scale,
                              target->picture, target->blank_when_zero);
                aft_emit_text(emitter, ")");
            } else if (target && strcmp(target->type, "decimal") == 0) {
                cobol_emit_ref(emitter, data_list, node->name);
                aft_emit_text(emitter, " = ");
                aft_emit_text(emitter, "aft_cobol_store("
                                      "aft_cobol_assign_decimal(");
                cobol_emit_decimal_expr(emitter, node->value, data_list);
                aft_emit_text(emitter, ", %d), %d)",
                              target->decimal_scale, target->picture_digits);
            } else if (target && strcmp(target->type, "char") == 0) {
                char *ref = strchr(node->name, '(');
                int length = ref ? atoi(strchr(ref, ':') ? strchr(ref, ':') + 1 :
                       ref + 1) : target->size - 1;
                bool alpha_view = (ref && strchr(ref, ':')) || target->parent;
                aft_emit_text(emitter, alpha_view
                                  ? "aft_cobol_move_alpha_view("
                                  : "aft_cobol_move_alpha(");
                cobol_emit_ref(emitter, data_list, node->name);
                if (alpha_view) {
                    aft_emit_text(emitter, ", %d, ",
                                  ref && strchr(ref, ':')
                                      ? length : target->storage_size);
                } else aft_emit_text(emitter, ", sizeof(");
                if (!alpha_view) {
                    cobol_emit_ref(emitter, data_list, node->name);
                    aft_emit_text(emitter, "), ");
                }
                const CobolNode *source =
                    cobol_find_data(data_list, node->value);
                bool numeric_text = source &&
                    strcmp(source->type, "char") != 0;
                if (numeric_text) aft_emit_text(emitter,
                                                "aft_cobol_decimal_text(");
                if (node->value[0] == '\'' || node->value[0] == '"')
                    cobol_emit_value(emitter, node->value);
                else cobol_emit_ref(emitter, data_list, node->value);
                if (numeric_text)
                    aft_emit_text(emitter, ", %d)", source->decimal_scale);
                aft_emit_text(emitter, ")");
            } else {
                if (target) cobol_emit_ref(emitter, data_list, node->name);
                else aft_emit_text(emitter, "%s", node->name);
                aft_emit_text(emitter, " = ");
                if (target &&
                    strcmp(target->type, "long") == 0) {
                    aft_emit_text(emitter, "aft_cobol_store(");
                    cobol_emit_decimal_expr(emitter, node->value, data_list);
                    aft_emit_text(emitter, ", %d)", target->picture_digits);
                }
                else cobol_emit_value(emitter, node->value);
            }
            aft_emit_text(emitter, ";\n");
            break;
        }
        case CB_COMPUTE: {
            const CobolNode *target = cobol_find_data(data_list, node->name);
            aft_emit_indent(emitter);
            if (target) cobol_emit_ref(emitter, data_list, node->name);
            else aft_emit_text(emitter, "%s", node->name);
            aft_emit_text(emitter, " = ");
            if (target && strcmp(target->type, "decimal") == 0) {
                if (!node->value3[0]) aft_emit_text(emitter, "aft_cobol_store(");
                aft_emit_text(emitter, node->rounded
                                      ? "aft_cobol_round_decimal("
                                      : "aft_cobol_assign_decimal(");
                cobol_emit_decimal_expr(emitter, node->value, data_list);
                if (node->value3[0])
                    aft_emit_text(emitter, ", %d)", target->decimal_scale);
                else
                    aft_emit_text(emitter, ", %d), %d)",
                                  target->decimal_scale,
                                  target->picture_digits);
            } else {
                if (target && strcmp(target->type, "long") == 0 &&
                    !node->value3[0])
                    aft_emit_text(emitter, "aft_cobol_store(");
                cobol_emit_decimal_expr(emitter, node->value, data_list);
                if (target && strcmp(target->type, "long") == 0 &&
                    !node->value3[0])
                    aft_emit_text(emitter, ", %d)", target->picture_digits);
            }
            aft_emit_text(emitter, ";\n");
            cobol_emit_size_error(emitter, node, data_list, cpp_output);
            break;
        }
        case CB_ADD:
            aft_emit_indent(emitter);
            {
            const CobolNode *target = cobol_find_data(
                data_list, node->name2[0] ? node->name2 : node->name);
            cobol_emit_ref(emitter, data_list,
                           node->name2[0] ? node->name2 : node->name);
            if (node->name2[0]) {
                aft_emit_text(emitter, " = ");
                cobol_emit_ref(emitter, data_list, node->name);
                aft_emit_text(emitter, " + ");
                cobol_emit_decimal_expr(emitter, node->value, data_list);
                aft_emit_text(emitter, ";\n");
                cobol_emit_size_error(emitter, node, data_list, cpp_output);
                break;
            }
            if (target && strcmp(target->type, "decimal") == 0) {
                aft_emit_text(emitter, " = %s((long double)",
                              node->rounded ? "aft_cobol_round_decimal"
                                            : "aft_cobol_assign_decimal");
                cobol_emit_ref(emitter, data_list, node->name);
                aft_emit_text(emitter,
                              " / aft_cobol_divisor(%d) + (",
                              target->decimal_scale);
                cobol_emit_decimal_expr(emitter, node->value, data_list);
                aft_emit_text(emitter, "), %d)", target->decimal_scale);
            } else {
                aft_emit_text(emitter, " += ");
                cobol_emit_value(emitter, node->value);
            }
            aft_emit_text(emitter, ";\n");
            cobol_emit_size_error(emitter, node, data_list, cpp_output);
            }
            break;
        case CB_SUBTRACT:
            aft_emit_indent(emitter);
            {
            const CobolNode *target = cobol_find_data(
                data_list, node->name2[0] ? node->name2 : node->name);
            cobol_emit_ref(emitter, data_list,
                           node->name2[0] ? node->name2 : node->name);
            if (node->name2[0]) {
                aft_emit_text(emitter, " = ");
                cobol_emit_ref(emitter, data_list, node->name);
                aft_emit_text(emitter, " - ");
                cobol_emit_decimal_expr(emitter, node->value, data_list);
                aft_emit_text(emitter, ";\n");
                cobol_emit_size_error(emitter, node, data_list, cpp_output);
                break;
            }
            if (target && strcmp(target->type, "decimal") == 0) {
                aft_emit_text(emitter, " = %s((long double)",
                              node->rounded ? "aft_cobol_round_decimal"
                                            : "aft_cobol_assign_decimal");
                cobol_emit_ref(emitter, data_list, node->name);
                aft_emit_text(emitter,
                              " / aft_cobol_divisor(%d) - (",
                              target->decimal_scale);
                cobol_emit_decimal_expr(emitter, node->value, data_list);
                aft_emit_text(emitter, "), %d)", target->decimal_scale);
            } else {
                aft_emit_text(emitter, " -= ");
                cobol_emit_value(emitter, node->value);
            }
            aft_emit_text(emitter, ";\n");
            cobol_emit_size_error(emitter, node, data_list, cpp_output);
            }
            break;
        case CB_MULTIPLY:
            aft_emit_indent(emitter);
            {
            const CobolNode *target = cobol_find_data(data_list, node->name);
            cobol_emit_ref(emitter, data_list,
                           node->name2[0] ? node->name2 : node->name);
            if (node->name2[0]) {
                aft_emit_text(emitter, " = ");
                cobol_emit_ref(emitter, data_list, node->name);
                aft_emit_text(emitter, " * ");
                cobol_emit_decimal_expr(emitter, node->value, data_list);
                aft_emit_text(emitter, ";\n");
                cobol_emit_size_error(emitter, node, data_list, cpp_output);
                break;
            }
            if (target && strcmp(target->type, "decimal") == 0) {
                aft_emit_text(emitter,
                              " = %s(((long double)",
                              node->rounded ? "aft_cobol_round_decimal"
                                            : "aft_cobol_assign_decimal");
                cobol_emit_data_ref(emitter, target);
                aft_emit_text(emitter, " / ");
                aft_emit_text(emitter,
                              "aft_cobol_divisor(%d)) * (",
                              target->decimal_scale);
                cobol_emit_decimal_expr(emitter, node->value, data_list);
                aft_emit_text(emitter, "), %d)", target->decimal_scale);
            } else {
                aft_emit_text(emitter, " *= ");
                cobol_emit_value(emitter, node->value);
            }
            aft_emit_text(emitter, ";\n");
            cobol_emit_size_error(emitter, node, data_list, cpp_output);
            }
            break;
        case CB_DIVIDE:
            aft_emit_indent(emitter);
            {
            const CobolNode *target = cobol_find_data(
                data_list, node->name2[0] ? node->name2 : node->name);
            cobol_emit_ref(emitter, data_list,
                           node->name2[0] ? node->name2 : node->name);
            if (node->name2[0]) {
                aft_emit_text(emitter, " = ");
                if (node->rounded) {
                    aft_emit_text(emitter, "aft_cobol_round_div(");
                    cobol_emit_ref(emitter, data_list, node->name);
                    aft_emit_text(emitter, ", ");
                    cobol_emit_decimal_expr(emitter, node->value, data_list);
                    aft_emit_text(emitter, ")");
                } else {
                    cobol_emit_ref(emitter, data_list, node->name);
                    aft_emit_text(emitter, " / ");
                    cobol_emit_decimal_expr(emitter, node->value, data_list);
                }
                aft_emit_text(emitter, ";\n");
                if (node->value2[0]) {
                    const CobolNode *rem = cobol_find_data(data_list, node->value2);
                    aft_emit_indent(emitter);
                    if (rem) cobol_emit_data_ref(emitter, rem);
                    else aft_emit_text(emitter, "%s", node->value2);
                    aft_emit_text(emitter, " = ");
                    cobol_emit_ref(emitter, data_list, node->name);
                    aft_emit_text(emitter, " %% ");
                    cobol_emit_decimal_expr(emitter, node->value, data_list);
                    aft_emit_text(emitter, ";\n");
                }
                cobol_emit_size_error(emitter, node, data_list, cpp_output);
                break;
            }
            if (target && strcmp(target->type, "decimal") == 0) {
                aft_emit_text(emitter,
                              " = %s(((long double)",
                              node->rounded ? "aft_cobol_round_decimal"
                                            : "aft_cobol_assign_decimal");
                cobol_emit_data_ref(emitter, target);
                aft_emit_text(emitter, " / ");
                aft_emit_text(emitter,
                              "aft_cobol_divisor(%d)) / (",
                              target->decimal_scale);
                cobol_emit_decimal_expr(emitter, node->value, data_list);
                aft_emit_text(emitter, "), %d)", target->decimal_scale);
            } else {
                aft_emit_text(emitter, " /= ");
                cobol_emit_value(emitter, node->value);
            }
            aft_emit_text(emitter, ";\n");
            cobol_emit_size_error(emitter, node, data_list, cpp_output);
            }
            break;
        case CB_PERFORM_UNTIL:
            aft_emit_indent(emitter);
            perform_group_count[perform_depth] = 1;
            perform_increments[perform_depth][0] = '\0';
            if (node->test_after) {
                snprintf(perform_conditions[perform_depth],
                         sizeof(perform_conditions[perform_depth]), "%s",
                         node->value);
                perform_post_test[perform_depth++] = true;
                aft_emit_text(emitter, "do {\n");
            } else {
                aft_emit_text(emitter, "while (!(");
                cobol_emit_condition(emitter, node->value, data_list);
                aft_emit_text(emitter, ")) {\n");
                perform_post_test[perform_depth++] = false;
                perform_conditions[perform_depth - 1][0] = '\0';
            }
            emitter->indent++;
            break;
        case CB_PERFORM_VARYING: {
            char vcopy[512];
            aft_str_copy(vcopy, sizeof(vcopy), node->value);
            char *clauses[8];
            int nclauses = 0;
            char *cur = vcopy;
            while (cur && *cur && nclauses < 8) {
                clauses[nclauses++] = aft_trim(cur);
                char *after = (char *)cobol_find_word(cur, "AFTER");
                if (!after) break;
                char *cut = after - 5;
                while (cut > cur && isspace((unsigned char)cut[-1])) cut--;
                *cut = '\0';
                cur = aft_trim(after);
            }
            for (int c = 0; c < nclauses && perform_depth < 16; c++) {
                char var[128] = {0}, from[128] = {0}, by[128] = {"1"};
                char *until = (char *)cobol_find_word(clauses[c], "UNTIL");
                if (until) {
                    snprintf(perform_conditions[perform_depth],
                             sizeof(perform_conditions[perform_depth]), "%s",
                             aft_trim(until));
                } else {
                    perform_conditions[perform_depth][0] = '\0';
                }
                char *from_at = (char *)cobol_find_word(clauses[c], "FROM");
                char *by_at = (char *)cobol_find_word(clauses[c], "BY");
                sscanf(clauses[c], "%127s", var);
                if (from_at) sscanf(aft_trim(from_at), "%127s", from);
                if (by_at) sscanf(aft_trim(by_at), "%127s", by);
                aft_emit_indent(emitter);
                char increment_var[128] = {0};
                snprintf(increment_var, sizeof(increment_var), "%s", var);
                cobol_name(increment_var);
                snprintf(perform_increments[perform_depth],
                         sizeof(perform_increments[perform_depth]),
                         "%.120s += %.120s", increment_var, by);
                perform_post_test[perform_depth] = node->test_after;
                perform_group_count[perform_depth] = (c == nclauses - 1) ? nclauses : 1;
                if (node->test_after) {
                    cobol_emit_ref(emitter, data_list, var);
                    aft_emit_text(emitter, " = %s;\n", from);
                    aft_emit_indent(emitter);
                    aft_emit_text(emitter, "do {\n");
                } else {
                    aft_emit_text(emitter, "for (");
                    cobol_emit_ref(emitter, data_list, var);
                    aft_emit_text(emitter, " = %s; !(", from);
                    cobol_emit_condition(emitter, until ? aft_trim(until) : "0",
                                         data_list);
                    aft_emit_text(emitter, "); ");
                    cobol_emit_ref(emitter, data_list, var);
                    aft_emit_text(emitter, " += %s) {\n", by);
                }
                perform_depth++;
                emitter->indent++;
            }
            break;
        }
        case CB_ENDPERFORM: {
            int closes = (perform_depth > 0 && perform_group_count[perform_depth - 1] > 0)
                             ? perform_group_count[perform_depth - 1] : 1;
            for (int c = 0; c < closes; c++) {
                emitter->indent--;
                aft_emit_indent(emitter);
                if (perform_depth > 0) perform_depth--;
                if (perform_depth >= 0 && perform_depth < 16 &&
                    perform_post_test[perform_depth]) {
                    if (perform_increments[perform_depth][0]) {
                        aft_emit_text(emitter, "%s;\n",
                                      perform_increments[perform_depth]);
                        aft_emit_indent(emitter);
                    }
                    aft_emit_text(emitter, "} while (!(");
                    cobol_emit_condition(emitter,
                                         perform_conditions[perform_depth],
                                         data_list);
                    aft_emit_text(emitter, "));\n");
                } else {
                    aft_emit_text(emitter, "}\n");
                }
            }
            break;
        }
        case CB_EVALUATE:
            if (evaluate_depth >= (int)(sizeof(evaluate_subjects) /
                                       sizeof(evaluate_subjects[0]))) break;
            snprintf(evaluate_subjects[evaluate_depth],
                     sizeof(evaluate_subjects[evaluate_depth]), "%.255s",
                     node->value);
            cobol_name(evaluate_subjects[evaluate_depth]);
            evaluate_subject_data[evaluate_depth] =
                cobol_find_data(data_list, node->value);
            if (evaluate_subject_data[evaluate_depth])
                evaluate_subjects[evaluate_depth][0] = '\0';
            evaluate_has_when[evaluate_depth] = false;
            evaluate_depth++;
            break;
        case CB_WHEN:
        case CB_WHEN_OTHER:
            if (evaluate_depth == 0) {
                aft_emit_indent(emitter);
                aft_emit_text(emitter, "/* unmatched COBOL WHEN */\n");
                break;
            }
            if (evaluate_has_when[evaluate_depth - 1]) {
                emitter->indent--;
                aft_emit_indent(emitter);
                aft_emit_text(emitter, "}\n");
            }
            aft_emit_indent(emitter);
            if (node->kind == CB_WHEN_OTHER) {
                aft_emit_text(emitter, "else {\n");
            } else {
                const CobolNode *subject_data =
                    evaluate_subject_data[evaluate_depth - 1];
                aft_emit_text(emitter,
                              evaluate_has_when[evaluate_depth - 1]
                                  ? "else if (" : "if (");
                if (cobol_find_word(evaluate_subjects[evaluate_depth - 1],
                                    "ALSO") ||
                    cobol_find_word(node->value, "ALSO")) {
                    cobol_emit_evaluate_match(
                        emitter, evaluate_subjects[evaluate_depth - 1],
                        node->value, data_list);
                    aft_emit_text(emitter, ") {\n");
                    evaluate_has_when[evaluate_depth - 1] = true;
                    emitter->indent++;
                    break;
                }
                if (subject_data && strcmp(subject_data->type, "char") == 0) {
                    aft_emit_text(emitter, "aft_cobol_alpha_equal(");
                    cobol_emit_data_ref(emitter, subject_data);
                    aft_emit_text(emitter, ", %d, ",
                                  subject_data->parent
                                      ? subject_data->storage_size
                                      : subject_data->size - 1);
                    cobol_emit_value(emitter, node->value);
                    aft_emit_text(emitter, ")) {\n");
                } else {
                    if (subject_data) cobol_emit_data_ref(emitter, subject_data);
                    else aft_emit_text(emitter, "%s",
                                      evaluate_subjects[evaluate_depth - 1]);
                    aft_emit_text(emitter, " == ");
                    cobol_emit_value(emitter, node->value);
                    aft_emit_text(emitter, ") {\n");
                }
            }
            evaluate_has_when[evaluate_depth - 1] = true;
            emitter->indent++;
            break;
        case CB_END_EVALUATE:
            if (evaluate_depth > 0) {
                if (evaluate_has_when[evaluate_depth - 1]) {
                    emitter->indent--;
                    aft_emit_indent(emitter);
                    aft_emit_text(emitter, "}\n");
                }
                evaluate_depth--;
            }
            break;
        case CB_PERFORM:
            if (node->name2[0]) {
                aft_emit_indent(emitter);
                if (node->repeat_count > 1) {
                    aft_emit_text(emitter,
                                  "for (int _aft_thru = 0; _aft_thru < %d; "
                                  "_aft_thru++) {\n", node->repeat_count);
                    emitter->indent++;
                }
                bool active = false;
                for (const CobolNode *p = data_list; p; p = p->next) {
                    if (p->kind == CB_PARAGRAPH) {
                        if (_stricmp(p->name, node->name) == 0) active = true;
                        if (active) {
                            aft_emit_indent(emitter);
                            aft_emit_text(emitter, "%s(0);\n", p->name);
                        }
                        if (active && _stricmp(p->name, node->name2) == 0)
                            break;
                    }
                }
                if (node->repeat_count > 1) {
                    emitter->indent--;
                    aft_emit_indent(emitter);
                    aft_emit_text(emitter, "}\n");
                }
            } else if (node->repeat_count > 1) {
                aft_emit_indent(emitter);
                aft_emit_text(emitter,
                              "for (int _i = 0; _i < %d; _i++) %s(0);\n",
                              node->repeat_count, node->name);
            } else {
                aft_emit_indent(emitter);
                if (node->value[0] && node->test_after) {
                    aft_emit_text(emitter, "do { %s(0); } while (!(",
                                  node->name);
                    cobol_emit_condition(emitter, node->value, data_list);
                    aft_emit_text(emitter, "));\n");
                } else if (node->value[0]) {
                    aft_emit_text(emitter, "while (!(");
                    cobol_emit_condition(emitter, node->value, data_list);
                    aft_emit_text(emitter, ")) %s(0);\n", node->name);
                } else {
                    aft_emit_text(emitter, "%s(0);\n", node->name);
                }
            }
            break;
        case CB_IF:
            aft_emit_indent(emitter);
            aft_emit_text(emitter, "if (");
            cobol_emit_condition(emitter, node->value, data_list);
            aft_emit_text(emitter, ") {\n");
            emitter->indent++;
            break;
        case CB_ELSE:
            emitter->indent--;
            aft_emit_indent(emitter);
            aft_emit_text(emitter, "} else {\n");
            emitter->indent++;
            break;
        case CB_ENDIF:
            emitter->indent--;
            aft_emit_indent(emitter);
            aft_emit_text(emitter, "}\n");
            break;
        case CB_STOP:
            aft_emit_indent(emitter);
            aft_emit_text(emitter, cobol_emit_main ? "return 0;\n"
                                                   : "return;\n");
            break;
        default:
            break;
    }
}


bool aft_transpile_cobol_path_ex(const char *source, const char *source_path,
                                 bool cpp_output, char *output,
                                 size_t output_size, char *diagnostic,
                                 size_t diagnostic_size,
                                 AftTranslationMetadata *meta) {
    if (!aft_validate_api_buffers(source, output, output_size, diagnostic,
                                  diagnostic_size, meta))
        return false;
    cobol_in_linkage_section = false;
    cobol_current_file[0] = '\0';
    cobol_program_id[0] = '\0';
    cobol_procedure_using_count = 0;
    cobol_preprocessor_symbol_count = 0;
    cobol_replace_count = 0;
    cobol_preprocessor_skip_depth = 0;
    char base[2048] = {0};
    if (source_path) {
        strncpy(base, source_path, sizeof(base) - 1);
        char *slash = strrchr(base, '\\');
        char *forward = strrchr(base, '/');
        if (forward > slash) slash = forward;
        if (slash) *slash = '\0';
        else base[0] = '\0';
    }
    cobol_load_copy_paths(base);
    CobolBuffer preprocessed = {0};
    if (!cobol_preprocess(source, base, &preprocessed, diagnostic,
                          diagnostic_size, 0)) {
        int line = 1;
        sscanf(diagnostic, "Line %d", &line);
        aft_meta_mark(meta, line, 1, AFT_CONFIDENCE_MANUAL);
        return false;
    }
    CobolNode *head = NULL;
    CobolNode *tail = NULL;
    bool procedure = false;
    if (!cobol_parse_source(preprocessed.text ? preprocessed.text : "",
                            &head, &tail, &procedure, diagnostic,
                            diagnostic_size)) {
        int line = 1;
        sscanf(diagnostic, "Line %d", &line);
        aft_meta_mark(meta, line, 1, AFT_CONFIDENCE_MANUAL);
        free(preprocessed.text);
        free_cobol(head);
        return false;
    }
    free(preprocessed.text);
    AftDiagnostics *semantics = calloc(1, sizeof(*semantics));
    if (!semantics) {
        snprintf(diagnostic, diagnostic_size,
                 "Out of memory validating COBOL.");
        free_cobol(head);
        return false;
    }
    cobol_validate(head, semantics);
    if (semantics->errors) {
        snprintf(diagnostic, diagnostic_size, "Line %d: %s",
                 semantics->items[0].source_line,
                 semantics->items[0].message);
        aft_meta_mark(meta, semantics->items[0].source_line,
                      semantics->items[0].source_column,
                      AFT_CONFIDENCE_MANUAL);
        free(semantics);
        free_cobol(head);
        return false;
    }
    free(semantics);

    Emitter emitter;
    aft_emit_init(&emitter, output, output_size, cpp_output, meta);
    evaluate_depth = 0;
    perform_depth = 0;
    search_skip_until = NULL;
    cobol_exit_continuation[0] = '\0';
    memset(perform_conditions, 0, sizeof(perform_conditions));
    memset(perform_increments, 0, sizeof(perform_increments));
    memset(perform_post_test, 0, sizeof(perform_post_test));
    memset(evaluate_has_when, 0, sizeof(evaluate_has_when));
    memset(evaluate_subjects, 0, sizeof(evaluate_subjects));
    memset(evaluate_subject_data, 0, sizeof(evaluate_subject_data));
    aft_emit_text(&emitter,
                  "// Transpiled by AFT from COBOL\n"
                  "#define _CRT_SECURE_NO_WARNINGS\n");
    aft_emit_text(&emitter, cpp_output
                            ? "#include <iostream>\n#include <stdio.h>\n#include <stdlib.h>\n#include <string.h>\n"
                              "#if defined(_WIN32)\n#include <io.h>\n#include <sys/locking.h>\n"
                              "#else\n#include <sys/file.h>\n#include <unistd.h>\n#endif\n\n"
                            : "#include <stdio.h>\n#include <stdlib.h>\n#include <string.h>\n"
                              "#if defined(_WIN32)\n#include <io.h>\n#include <sys/locking.h>\n"
                              "#else\n#include <sys/file.h>\n#include <unistd.h>\n#endif\n\n");
    aft_emit_lines(&emitter, cobol_runtime_prelude,
                   sizeof(cobol_runtime_prelude) / sizeof(cobol_runtime_prelude[0]));

    emitter.indent = 0;
    aft_emit_text(&emitter, "#pragma pack(push, 1)\n");
    for (CobolNode *d = head; d; d = d->next) {
        if (d->kind != CB_DATA) continue;
        if (d->name2[0] && (d->occurs > 1 || d->variable_occurs))
            aft_emit_text(&emitter, "static long %s = 1;\n", d->name2);
        if (d->parent) continue;
        if (d->overlay_id) {
            if (!d->overlay_primary) continue;
            aft_emit_text(&emitter, "static union {\n");
            emitter.indent++;
            for (CobolNode *member = head; member; member = member->next)
                if (member->kind == CB_DATA && !member->parent &&
                    member->overlay_id == d->overlay_id)
                    cobol_emit_data_declaration(&emitter, member, false);
            emitter.indent--;
            aft_emit_text(&emitter, "} _aft_overlay_%d;\n", d->overlay_id);
        } else {
            cobol_emit_data_declaration(&emitter, d, true);
        }
    }
    aft_emit_text(&emitter, "#pragma pack(pop)\n");
    aft_emit_text(&emitter, "static long RETURN_CODE = 0;\n");
    aft_emit_text(&emitter, "static FILE *_aft_sort_procedure_file = 0;\n");
    for (CobolNode *f = head; f; f = f->next) {
        if (f->kind == CB_FILE) {
            aft_emit_text(&emitter,
                          "static FILE *_aft_file_%s = 0;\n"
                          "static char _aft_record_%s[1024];\n"
                          "static long _aft_last_%s = 0;\n",
                          f->name, f->name, f->name);
        }
    }
    aft_emit_text(&emitter, "\n");

    for (CobolNode *call = head; call; call = call->next) {
        if (call->kind != CB_PARAGRAPH ||
            _stricmp(call->name, "MAIN_LOGIC") == 0 ||
            _stricmp(call->name, "MAIN") == 0)
            continue;
        aft_emit_text(&emitter, "void %s(int _aft_fallthrough);\n", call->name);
    }
    for (CobolNode *call = head; call; call = call->next) {
        if (call->kind != CB_CALL)
            continue;
        char target[128] = {0};
        sscanf(call->value, "%127s", target);
        if (cobol_find_data(head, target)) continue;
        if (target[0] == '\'' || target[0] == '"') {
            char *end = strrchr(target, target[0]);
            if (end) *end = '\0';
            memmove(target, target + 1, strlen(target));
        }
        cobol_name(target);
        if (!target[0]) continue;
        bool duplicate = false;
        bool paragraph = false;
        for (CobolNode *other = head; other && other != call;
             other = other->next) {
            if (other->kind != CB_CALL) continue;
            char prior[128] = {0};
            sscanf(other->value, "%127s", prior);
            cobol_name(prior);
            if (_stricmp(prior, target) == 0) duplicate = true;
        }
        for (CobolNode *p = head; p; p = p->next)
            if (p->kind == CB_PARAGRAPH &&
                _stricmp(p->name, target) == 0)
                paragraph = true;
        if (target[0] &&
            !duplicate && !paragraph &&
            _stricmp(target, cobol_program_id) != 0 &&
            _stricmp(target, "abs") != 0 &&
            _stricmp(target, "memset") != 0)
        {
            aft_emit_text(&emitter, "extern long %s(", target);
            const char *using = cobol_find_word(call->value, "USING");
            const char *returning = cobol_find_word(call->value, "RETURNING");
            const char *on_exception =
                cobol_find_word(call->value, "ON EXCEPTION");
            const char *p = using ? aft_trim((char *)using) : NULL;
            const char *limit = returning ? returning :
                on_exception ? on_exception :
                call->value + strlen(call->value);
            int count = 0, mode = 0;
            while (p && p < limit && count < 16) {
                while (p < limit && isspace((unsigned char)*p)) p++;
                if (_strnicmp(p, "BY VALUE ", 9) == 0) {
                    mode = 1; p += 9;
                } else if (_strnicmp(p, "BY CONTENT ", 11) == 0) {
                    mode = 2; p += 11;
                } else if (_strnicmp(p, "BY REFERENCE ", 13) == 0) {
                    mode = 0; p += 13;
                }
                while (p < limit && isspace((unsigned char)*p)) p++;
                char name[128] = {0};
                sscanf(p, "%127s", name);
                if (!name[0] || _stricmp(name, "RETURNING") == 0) break;
                const CobolNode *arg = cobol_find_data(head, name);
                if (count++) aft_emit_text(&emitter, ", ");
                bool alpha = arg &&
                    (strcmp(arg->type, "char") == 0 ||
                     strcmp(arg->type, "edited") == 0);
                if (mode == 1)
                    aft_emit_text(&emitter, "long long");
                else if (alpha)
                    aft_emit_text(&emitter, "%schar *",
                                  mode == 2 ? "const " : "");
                else
                    aft_emit_text(&emitter, "%svoid *",
                                  mode == 2 ? "const " : "");
                p += strlen(name);
            }
            aft_emit_text(&emitter, count ? ");\n" : "void);\n");
        }
    }
    if (cobol_program_id[0]) {
        aft_emit_text(&emitter, "long %s(", cobol_program_id);
        for (int i = 0; i < cobol_procedure_using_count; i++) {
            if (i) aft_emit_text(&emitter, ", ");
            aft_emit_text(&emitter, "void *");
        }
        aft_emit_text(&emitter, "%s);\n",
                      cobol_procedure_using_count ? "" : "void");
    }
    aft_emit_text(&emitter, "\n");

    /* Emit secondary paragraphs as static functions */
    CobolNode *cur = head;
    while (cur) {
        if (cur->kind == CB_PARAGRAPH &&
            (_stricmp(cur->name, "MAIN_LOGIC") == 0 ||
             _stricmp(cur->name, "MAIN") == 0)) {
            cur = cur->next;
            while (cur && cur->kind != CB_PARAGRAPH) cur = cur->next;
            continue;
        }
        if (cur->kind == CB_PARAGRAPH) {
            aft_emit_text(&emitter, "void %s(int _aft_fallthrough) {\n", cur->name);
            emitter.indent = 1;
            cobol_emit_main = false;
            CobolNode *next_paragraph = cur->next;
            while (next_paragraph && next_paragraph->kind != CB_PARAGRAPH)
                next_paragraph = next_paragraph->next;
            snprintf(cobol_exit_continuation,
                     sizeof(cobol_exit_continuation), "%s",
                     next_paragraph ? next_paragraph->name : "");
            cur = cur->next;
            while (cur && cur->kind != CB_PARAGRAPH) {
                if (cur->kind != CB_DATA)
                    cobol_emit_stmt(&emitter, cur, head, cpp_output);
                cur = cur->next;
            }
            if (cur && cur->kind == CB_PARAGRAPH) {
                aft_emit_indent(&emitter);
                aft_emit_text(&emitter,
                              "if (_aft_fallthrough) %s(1);\n", cur->name);
            }
            aft_emit_text(&emitter, "}\n\n");
            continue;
        }
        cur = cur->next;
    }

    aft_emit_text(&emitter, "static int aft_cobol_entry(void) {\n");
    emitter.indent = 1;
    cobol_emit_main = true;
    for (CobolNode *d = head; d; d = d->next) {
        if (d->kind != CB_DATA || d->condition || !d->value[0] ||
            (strcmp(d->type, "decimal") != 0 &&
             strcmp(d->type, "char") != 0 &&
             strcmp(d->type, "long") != 0))
            continue;
        aft_emit_text(&emitter, "    ");
        if (strcmp(d->type, "decimal") == 0) {
            cobol_emit_data_ref(&emitter, d);
            aft_emit_text(&emitter, " = aft_cobol_assign_decimal(");
            cobol_emit_value(&emitter, d->value);
            aft_emit_text(&emitter, ", %d);\n", d->decimal_scale);
        } else if (strcmp(d->type, "char") == 0) {
            if (d->parent) {
                aft_emit_text(&emitter, "aft_cobol_move_alpha_view(");
                cobol_emit_data_ref(&emitter, d);
                aft_emit_text(&emitter, ", %d, ", d->storage_size);
            } else {
                aft_emit_text(&emitter, "snprintf(");
                cobol_emit_data_ref(&emitter, d);
                aft_emit_text(&emitter, ", sizeof(");
                cobol_emit_data_ref(&emitter, d);
                aft_emit_text(&emitter, "), \"%%s\", ");
            }
            cobol_emit_value(&emitter, d->value);
            aft_emit_text(&emitter, ");\n");
        } else if (d->parent) {
            cobol_emit_data_ref(&emitter, d);
            aft_emit_text(&emitter, " = ");
            cobol_emit_value(&emitter, d->value);
            aft_emit_text(&emitter, ";\n");
        }
    }
    bool emitted_procedure = false;
    CobolNode *main_next_paragraph = NULL;
    for (CobolNode *n = head; n; n = n->next) {
        if (n->kind == CB_PARAGRAPH &&
            (_stricmp(n->name, "MAIN_LOGIC") == 0 ||
             _stricmp(n->name, "MAIN") == 0)) {
            emitted_procedure = true;
            CobolNode *next = n->next;
            while (next && next->kind != CB_PARAGRAPH) next = next->next;
            snprintf(cobol_exit_continuation,
                     sizeof(cobol_exit_continuation), "%s",
                     next ? next->name : "");
            continue;
        }
        if (n->kind == CB_PARAGRAPH) {
            if (emitted_procedure) {
                main_next_paragraph = n;
                break;
            }
            continue;
        }

        if (emitted_procedure && n->kind != CB_DATA)
            cobol_emit_stmt(&emitter, n, head, cpp_output);
        else if (!emitted_procedure && n->kind != CB_DATA)
            cobol_emit_stmt(&emitter, n, head, cpp_output);
    }
    if (main_next_paragraph) {
        aft_emit_indent(&emitter);
        aft_emit_text(&emitter, "%s(1);\n", main_next_paragraph->name);
    }
    aft_emit_text(&emitter, "    return 0;\n}\n");
    aft_emit_text(&emitter, "int main(void) { return aft_cobol_entry(); }\n");
    if (cobol_program_id[0]) {
        aft_emit_text(&emitter, "long %s(", cobol_program_id);
        for (int i = 0; i < cobol_procedure_using_count; i++) {
            if (i) aft_emit_text(&emitter, ", ");
            aft_emit_text(&emitter, "void *_aft_arg_%d", i);
        }
        aft_emit_text(&emitter, "%s) {\n",
                      cobol_procedure_using_count ? "" : "void");
        emitter.indent = 1;
        for (int i = 0; i < cobol_procedure_using_count; i++) {
            const CobolNode *arg =
                cobol_find_data(head, cobol_procedure_using[i]);
            if (!arg) continue;
            aft_emit_indent(&emitter);
            if (strcmp(arg->type, "char") == 0 ||
                strcmp(arg->type, "edited") == 0) {
                aft_emit_text(&emitter, "memcpy(");
                cobol_emit_data_ref(&emitter, arg);
                aft_emit_text(&emitter, ", _aft_arg_%d, %d);\n",
                              i, arg->storage_size);
            } else if (arg->is_group) {
                aft_emit_text(&emitter, "memcpy(&");
                cobol_emit_data_ref(&emitter, arg);
                aft_emit_text(&emitter, ", _aft_arg_%d, %d);\n",
                              i, arg->storage_size);
            } else {
                aft_emit_text(&emitter, "memcpy(&");
                cobol_emit_data_ref(&emitter, arg);
                aft_emit_text(&emitter, ", _aft_arg_%d, sizeof(",
                              i);
                cobol_emit_data_ref(&emitter, arg);
                aft_emit_text(&emitter, "));\n");
            }
        }
        aft_emit_indent(&emitter);
        aft_emit_text(&emitter, "long _aft_result = (long)aft_cobol_entry();\n");
        for (int i = 0; i < cobol_procedure_using_count; i++) {
            const CobolNode *arg =
                cobol_find_data(head, cobol_procedure_using[i]);
            if (!arg) continue;
            aft_emit_indent(&emitter);
            if (strcmp(arg->type, "char") == 0 ||
                strcmp(arg->type, "edited") == 0) {
                aft_emit_text(&emitter, "memcpy(_aft_arg_%d, ", i);
                cobol_emit_data_ref(&emitter, arg);
                aft_emit_text(&emitter, ", %d);\n", arg->storage_size);
            } else if (arg->is_group) {
                aft_emit_text(&emitter, "memcpy(_aft_arg_%d, &", i);
                cobol_emit_data_ref(&emitter, arg);
                aft_emit_text(&emitter, ", %d);\n", arg->storage_size);
            } else {
                aft_emit_text(&emitter, "memcpy(_aft_arg_%d, &", i);
                cobol_emit_data_ref(&emitter, arg);
                aft_emit_text(&emitter, ", sizeof(");
                cobol_emit_data_ref(&emitter, arg);
                aft_emit_text(&emitter, "));\n");
            }
        }
        aft_emit_text(&emitter, "    return _aft_result;\n}\n");
    }
    if (emitter.overflow || emitter.length >= output_size) {
        snprintf(diagnostic, diagnostic_size,
                 "Generated COBOL C exceeds output buffer");
        aft_meta_mark(meta, 1, 1, AFT_CONFIDENCE_MANUAL);
        free_cobol(head);
        return false;
    }
    free_cobol(head);
    return true;
}

bool aft_transpile_cobol_ex(const char *source, bool cpp_output,
                            char *output, size_t output_size,
                            char *diagnostic, size_t diagnostic_size,
                            AftTranslationMetadata *meta) {
    return aft_transpile_cobol_path_ex(source, NULL, cpp_output, output,
                                       output_size, diagnostic,
                                       diagnostic_size, meta);
}

bool aft_transpile_cobol(const char *source, bool cpp_output,
                         char *output, size_t output_size,
                         char *diagnostic, size_t diagnostic_size) {
    return aft_transpile_cobol_ex(source, cpp_output, output, output_size,
                                  diagnostic, diagnostic_size, NULL);
}

void aft_collect_cobol_diagnostics(const char *source,
                                   AftDiagnostics *diagnostics) {
    memset(diagnostics, 0, sizeof(*diagnostics));
    cobol_preprocessor_symbol_count = 0;
    cobol_replace_count = 0;
    cobol_preprocessor_skip_depth = 0;
    cobol_procedure_using_count = 0;
    char error[512] = {0};
    CobolNode *head = NULL, *tail = NULL;
    bool procedure = false;
    CobolBuffer preprocessed = {0};
    if (!cobol_preprocess(source, NULL, &preprocessed, error, sizeof(error),
                          0) ||
        !cobol_parse_source(preprocessed.text ? preprocessed.text : "",
                            &head, &tail, &procedure, error, sizeof(error))) {
        int line = 1;
        sscanf(error, "Line %d", &line);
        aft_diag_add(diagnostics, AFT_DIAG_ERROR, line, 1, error);
    } else {
        cobol_validate(head, diagnostics);
    }
    free(preprocessed.text);
    free_cobol(head);
}
