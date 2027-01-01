#include "aft_linux_internal.h"
#include "aft_platform.h"
#include "aft_config.h"

void put_output(const char *output) {
    char path[1024];
    if (!target.path[0] || strcmp(target.path, "output.cpp") == 0 ||
        strcmp(target.path, "output.c") == 0)
        strcpy(path, cpp_output ? "output.cpp" : "output.c");
    else
        strcpy(path, target.path);
    reset_buffer(&target);
    target.count = 0;
    target.language = cpp_output ? LANG_CPP : LANG_C;
    { size_t _n = strlen(path); if (_n >= sizeof(target.path)) _n = sizeof(target.path) - 1; memcpy(target.path, path, _n); target.path[_n] = '\0'; }
    const char *line = output;
    while (*line) {
        const char *end = strpbrk(line, "\r\n");
        size_t length = end ? (size_t)(end - line) : strlen(line);
        char *copy = malloc(length + 1);
        if (!copy) return;
        memcpy(copy, line, length);
        copy[length] = '\0';
        append_line(&target, copy);
        free(copy);
        if (!end) break;
        line = end + 1;
        if (*end == '\r' && *line == '\n') line++;
    }
    if (!target.count) append_line(&target, "");
}

void add_failure_diagnostic(const char *message) {
    memset(&diagnostics, 0, sizeof(diagnostics));
    AftDiagnostic *item = &diagnostics.items[diagnostics.count++];
    item->level = AFT_DIAG_ERROR;
    item->source_line = 1;
    item->source_column = 1;
    if (sscanf(message, "Line %d:", &item->source_line) != 1)
        item->source_line = 1;
    size_t message_length = strlen(message);
    if (message_length >= sizeof(item->message))
        message_length = sizeof(item->message) - 1;
    memcpy(item->message, message, message_length);
    item->message[message_length] = '\0';
    diagnostics.errors = 1;
}

void transpile(void) {
    char *input = join_buffer(&source);
    char *output = malloc(1024 * 1024);
    char diagnostic[512] = {0};
    if (!input || !output) {
        free(input);
        free(output);
        strcpy(status, "Out of memory during translation.");
        return;
    }
    memset(&metadata, 0, sizeof(metadata));
    memset(&diagnostics, 0, sizeof(diagnostics));
    bool ok;
    if (source.language == LANG_PASCAL)
        ok = aft_transpile_pascal_ex(input, cpp_output, output, 1024 * 1024,
                                     diagnostic, sizeof(diagnostic), &metadata);
    else if (source.language == LANG_BASIC)
        ok = aft_transpile_basic_ex(input, cpp_output, output, 1024 * 1024,
                                    diagnostic, sizeof(diagnostic), &metadata);
    else if (source.language == LANG_FORTRAN)
        ok = aft_transpile_fortran_ex(input, cpp_output, output, 1024 * 1024,
                                      diagnostic, sizeof(diagnostic), &metadata);
    else
        ok = aft_transpile_cobol_ex(input, cpp_output, output, 1024 * 1024,
                                    diagnostic, sizeof(diagnostic), &metadata);
    if (source.language == LANG_PASCAL) {
        aft_collect_pascal_diagnostics(input, &diagnostics);
        if (diagnostics.errors) ok = false;
    } else if (source.language == LANG_BASIC) {
        aft_collect_basic_diagnostics(input, &diagnostics);
        if (diagnostics.errors) ok = false;
    } else if (source.language == LANG_FORTRAN) {
        aft_collect_fortran_diagnostics(input, &diagnostics);
        if (diagnostics.errors) ok = false;
    } else if (source.language == LANG_COBOL) {
        aft_collect_cobol_diagnostics(input, &diagnostics);
        if (diagnostics.errors) ok = false;
    } else if (!ok) {
        add_failure_diagnostic(diagnostic);
    }
    free(input);
    if (!ok) {
        put_output(diagnostic);
        snprintf(status, sizeof(status), "Translation stopped: %.210s",
                 diagnostic);
    } else {
        put_output(output);
        snprintf(status, sizeof(status), "Translated %s to %s.",
                 language_name(source.language), language_name(target.language));
    }
    diagnostic_index = 0;
    free(output);
}

bool validate_target(void) {
    char path[1200];
    config_path(path, sizeof(path), "validate-source");
    if (!save_file(&target, path, true)) return false;
    const char *argv[] = {
        "cc", "-fsyntax-only", "-x", cpp_output ? "c++" : "c", path, NULL
    };
    char compiler_output[8192] = {0};
    int result = aft_run_process(argv, compiler_output, sizeof(compiler_output));
    unlink(path);
    if (result != 0) {
        char line[600] = "compiler validation failed";
        if (compiler_output[0]) {
            size_t len = strcspn(compiler_output, "\r\n");
            if (len >= sizeof(line)) len = sizeof(line) - 1;
            memcpy(line, compiler_output, len);
            line[len] = '\0';
        }
        add_failure_diagnostic(line);
        show_diagnostics = true;
    } else {
        memset(&diagnostics, 0, sizeof(diagnostics));
        strcpy(status, "Validation passed.");
    }
    return result == 0;
}

bool open_project(const char *folder) {
    DIR *directory = opendir(folder);
    if (!directory) {
        snprintf(status, sizeof(status), "Cannot open project: %s", folder);
        return false;
    }
    project_count = 0;
    struct dirent *entry;
    while ((entry = readdir(directory)) != NULL &&
           project_count < (int)(sizeof(project_files) / sizeof(project_files[0]))) {
        if (aft_source_language(entry->d_name) != SOURCE_UNKNOWN) {
            struct stat info;
            char full[1024];
            snprintf(full, sizeof(full), "%s/%s", folder, entry->d_name);
            if (stat(full, &info) == 0 && S_ISREG(info.st_mode))
                snprintf(project_files[project_count++], 1024, "%s", full);
        }
    }
    closedir(directory);
    if (!project_count) {
        strcpy(status, "No supported source files in project.");
        return false;
    }
    qsort(project_files, (size_t)project_count, sizeof(project_files[0]),
          compare_project_path);
    strncpy(project_path, folder, sizeof(project_path) - 1);
    ProjectConfig cfg;
    aft_config_default(&cfg);
    if (aft_config_load_manifest(folder, &cfg))
        cpp_output = cfg.cpp_output;
    project_index = 0;
    load_file(project_files[project_index], &source, false);
    transpile();
    snprintf(status, sizeof(status), "Project: %d files, %.200s",
             project_count, project_path);
    return true;
}

void project_step(int direction) {
    if (project_count == 0) {
        strcpy(status, "Open a project with Ctrl+P first.");
        return;
    }
    if (source.dirty && !save_file(&source, source.path, false)) return;
    project_index = (project_index + direction + project_count) % project_count;
    load_file(project_files[project_index], &source, false);
    transpile();
}

bool write_json_string(FILE *file, const char *text) {
    fputc('"', file);
    for (const unsigned char *p = (const unsigned char *)text; *p; p++) {
        if (*p == '"' || *p == '\\') fprintf(file, "\\%c", *p);
        else if (*p < 32) fprintf(file, "\\u%04x", *p);
        else fputc(*p, file);
    }
    fputc('"', file);
    return true;
}

void export_report(void) {
    char path[1024] = "aft-report.json";
    if (!prompt(" Report path: ", path, sizeof(path))) return;
    FILE *file = fopen(path, "w");
    if (!file) {
        snprintf(status, sizeof(status), "Cannot write report: %.220s", path);
        return;
    }
    fprintf(file, "{\n  \"source\": ");
    write_json_string(file, source.path);
    fprintf(file, ",\n  \"sourceLanguage\": ");
    write_json_string(file, language_name(source.language));
    fprintf(file, ",\n  \"targetLanguage\": ");
    write_json_string(file, language_name(target.language));
    fprintf(file, ",\n  \"sourceLines\": %d,\n  \"generatedLines\": %d,"
            "\n  \"errors\": %d,\n  \"warnings\": %d,"
            "\n  \"supportedStatements\": %d,"
            "\n  \"approximateStatements\": %d,"
            "\n  \"manualStatements\": %d,\n  \"mappedLines\": %d\n}\n",
            source.count, target.count, diagnostics.errors,
            diagnostics.warnings, metadata.supported_statements,
            metadata.approximate_statements, metadata.manual_statements,
            metadata.count);
    fclose(file);
    snprintf(status, sizeof(status), "Report saved: %.230s", path);
}

void jump_diagnostic(void) {
    if (diagnostics.count == 0) return;
    AftDiagnostic *item = &diagnostics.items[diagnostic_index];
    active = 0;
    source.editor.row = item->source_line > 0 &&
        item->source_line <= source.count ? item->source_line - 1 : 0;
    source.editor.col = item->source_column > 0 &&
        item->source_column <= (int)strlen(source.lines[source.editor.row]) + 1 ?
        item->source_column - 1 : 0;
    aft_editor_clear_selection(&source.editor);
    show_diagnostics = false;
}

void jump_target_map(void) {
    if (active != 1) return;
    int best = -1;
    for (int i = 0; i < metadata.count; i++) {
        if (metadata.items[i].target_line <= target.editor.row + 1 &&
            (best < 0 ||
             metadata.items[i].target_line > metadata.items[best].target_line))
            best = i;
    }
    if (best >= 0) {
        source.editor.row = metadata.items[best].source_line - 1;
        if (source.editor.row >= source.count) source.editor.row = source.count - 1;
        source.editor.col = metadata.items[best].source_column - 1;
        if (source.editor.col > (int)strlen(source.lines[source.editor.row]))
            source.editor.col = (int)strlen(source.lines[source.editor.row]);
        active = 0;
        strcpy(status, "Jumped to mapped source.");
    } else {
        strcpy(status, "No source map for this target line.");
    }
}


void save_recovery(void) {
    if (!source.dirty) return;
    char path[1200];
    config_path(path, sizeof(path), "recovery");
    FILE *file = fopen(path, "w");
    if (!file) return;
    fprintf(file, "%s\n", source.path);
    for (int i = 0; i < source.count; i++)
        fprintf(file, "%s\n", source.lines[i]);
    fclose(file);
    last_autosave = time(NULL);
    strcpy(status, "Recovery snapshot saved.");
}

void recover_file(void) {
    char path[1200];
    config_path(path, sizeof(path), "recovery");
    FILE *file = fopen(path, "r");
    if (!file) return;
    char original[1024];
    if (!fgets(original, sizeof(original), file)) {
        fclose(file);
        return;
    }
    original[strcspn(original, "\r\n")] = '\0';
    char *line = NULL;
    size_t capacity = 0;
    reset_buffer(&source);
    source.count = 0;
    while (getline(&line, &capacity, file) >= 0) {
        size_t length = strlen(line);
        while (length && (line[length - 1] == '\r' ||
                          line[length - 1] == '\n'))
            line[--length] = '\0';
        append_line(&source, line);
    }
    free(line);
    fclose(file);
    if (!source.count) append_line(&source, "");
    { size_t _n = strlen(original); if (_n >= sizeof(source.path)) _n = sizeof(source.path) - 1; memcpy(source.path, original, _n); source.path[_n] = '\0'; }
    source.language = language_from_path(source.path);
    source.dirty = true;
    add_recent(original);
    strcpy(status, "Recovered unsaved buffer. Ctrl+S keeps it; Ctrl+N discards.");
}

void save_session(void) {
    char path[1200];
    config_path(path, sizeof(path), "session");
    FILE *file = fopen(path, "w");
    if (!file) return;
    fprintf(file, "last=%s\n", source.path);
    fprintf(file, "row=%d\ncol=%d\nactive=%d\n",
            source.editor.row, source.editor.col, active);
    for (int i = 0; i < recent_count; i++)
        fprintf(file, "recent=%s\n", recent_files[i]);
    fclose(file);
}

void load_session(void) {
    char path[1200], key[32], value[1024];
    config_path(path, sizeof(path), "session");
    FILE *file = fopen(path, "r");
    if (!file) return;
    char *last = NULL;
    int row = 0, col = 0;
    while (fscanf(file, "%31[^=]=%1023[^\n]\n", key, value) == 2) {
        if (strcmp(key, "recent") == 0) {
            if (recent_count < 8) {
                char *dst = recent_files[recent_count++];
                size_t _n = strlen(value);
                if (_n >= sizeof(recent_files[0])) _n = sizeof(recent_files[0]) - 1;
                memcpy(dst, value, _n);
                dst[_n] = '\0';
            }
        }
        else if (strcmp(key, "last") == 0) {
            free(last);
            last = strdup(value);
        } else if (strcmp(key, "row") == 0) row = atoi(value);
        else if (strcmp(key, "col") == 0) col = atoi(value);
        else if (strcmp(key, "active") == 0) active = atoi(value);
    }
    fclose(file);
    if (last && *last && strncmp(last, "untitled", 8) != 0 &&
        load_file(last, &source, false)) {
        if (row >= 0 && row < source.count) source.editor.row = row;
        if (col >= 0 &&
            col <= (int)strlen(source.lines[source.editor.row]))
            source.editor.col = col;
        transpile();
    }
    free(last);
}

void clear_recovery(void) {
    char path[1200];
    config_path(path, sizeof(path), "recovery");
    unlink(path);
}


void autosave_if_needed(void) {
    time_t now = time(NULL);
    if (source.dirty && last_edit && now - last_edit >= 15 &&
        now - last_autosave >= 15)
        save_recovery();
}

