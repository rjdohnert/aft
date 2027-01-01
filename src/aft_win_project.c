#define _CRT_SECURE_NO_WARNINGS
#include "aft_win_internal.h"
#include "aft_config.h"

bool supported_source_path(const char *path) {
    return aft_source_language(path) != SOURCE_UNKNOWN;
}

bool load_project(const char *folder) {
    char pattern[MAX_PATH];
    snprintf(pattern, sizeof(pattern), "%s\\*", folder);
    WIN32_FIND_DATAA found;
    HANDLE search = FindFirstFileA(pattern, &found);
    if (search == INVALID_HANDLE_VALUE) {
        snprintf(status, sizeof(status), "Cannot open project: %s", folder);
        return false;
    }

    project_file_count = 0;
    do {
        if (!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
            supported_source_path(found.cFileName) &&
            project_file_count < MAX_PROJECT_FILES) {
            snprintf(project_files[project_file_count++], MAX_PATH,
                     "%s\\%s", folder, found.cFileName);
        }
    } while (FindNextFileA(search, &found));
    FindClose(search);
    if (project_file_count == 0) {
        snprintf(status, sizeof(status), "No legacy source files in %s", folder);
        return false;
    }
    strncpy(project_path, folder, MAX_PATH - 1);
    project_path[MAX_PATH - 1] = '\0';
    project_mode = true;
    project_index = 0;
    ProjectConfig cfg;
    aft_config_default(&cfg);
    if (aft_config_load_manifest(folder, &cfg))
        output_lang = cfg.cpp_output ? LANG_CPP : LANG_C;
    snprintf(status, sizeof(status), "Project loaded: %d source file%s.",
             project_file_count, project_file_count == 1 ? "" : "s");
    return true;
}

bool open_project_file(int index) {
    if (!project_mode || index < 0 || index >= project_file_count) return false;
    project_index = index;
    return true;
}

bool validate_target(void) {
    if (target.line_count == 0) {
        strcpy(status, "Validation failed: target is empty. Press F4 first.");
        return false;
    }

    char temp_path[MAX_PATH];
    char log_path[MAX_PATH];
    char compiler_output[64 * 1024] = {0};
    GetTempPathA(MAX_PATH, temp_path);
    strncat(temp_path, output_lang == LANG_CPP ? "aft-validate.cpp"
                                             : "aft-validate.c",
            MAX_PATH - strlen(temp_path) - 1);
    GetTempPathA(MAX_PATH, log_path);
    strncat(log_path, "aft-validate.log",
            MAX_PATH - strlen(log_path) - 1);

    FILE *file = fopen(temp_path, "w");
    if (!file) {
        snprintf(status, sizeof(status), "Cannot create validation file: %s",
                 temp_path);
        return false;
    }

    for (int i = 0; i < target.line_count; i++)
        fprintf(file, "%s\n", target.lines[i]);
    fclose(file);

    int result = aft_run_compiler(temp_path, output_lang == LANG_CPP,
                                  compiler_output, sizeof(compiler_output));
    FILE *captured = fopen(log_path, "w");
    if (captured) {
        fputs(compiler_output, captured);
        fclose(captured);
    }
    FILE *log = fopen(log_path, "r");
    if (result == 0) {
        if (log) fclose(log);
        DeleteFileA(temp_path);
        DeleteFileA(log_path);
        strcpy(status, "Validation passed: generated target compiles cleanly.");
        return true;
    }

    char first[512] = "Compiler validation failed.";
    int target_error_line = 0;
    if (log) {
        char line[512];
        while (fgets(line, sizeof(line), log)) {
            if (strstr(line, ": error:")) {
                const char *colon = strchr(line, ':');
                if (colon) target_error_line = atoi(colon + 1);
                strncpy(first, line, sizeof(first) - 1);
                first[sizeof(first) - 1] = '\0';
                first[strcspn(first, "\r\n")] = '\0';
                break;
            }
        }
        fclose(log);
    }

    reset_buffer(&target);
    free(target.lines[0]); target.lines[0] = NULL;
    target.line_count = 0;
    target.lang = output_lang;
    strcpy(target.filename, "validation-diagnostics.txt");
    FILE *diagnostics = fopen(log_path, "r");
    if (diagnostics) {
        char *line;
        while ((line = read_dynamic_line(diagnostics)) != NULL) {
            append_line(&target, line);
            free(line);
        }
        fclose(diagnostics);
    }
    int source_line = 0;
    for (int i = 0; i < last_meta.count; i++) {
        if (last_meta.items[i].target_line <= target_error_line &&
            (!source_line || last_meta.items[i].target_line <= target_error_line))
            source_line = last_meta.items[i].source_line;
    }
    if (source_line > 0)
        snprintf(status, sizeof(status),
                 "Validation failed at source line %d: %s", source_line, first);
    else
        snprintf(status, sizeof(status), "Validation failed: %s", first);
    DeleteFileA(temp_path);
    DeleteFileA(log_path);
    return false;
}

bool export_conversion_report(void) {
    char report_path[MAX_PATH] = "aft-report.json";
    path_prompt(" Report path: ", report_path, sizeof(report_path));
    FILE *report = fopen(report_path, "w");
    if (!report) {
        snprintf(status, sizeof(status), "Cannot create report: %s", report_path);
        return false;
    }
    int target_count = target.line_count;
    int source_count = source.line_count;
    bool validation = validate_target();
    fprintf(report, "{\n  \"source\": \"");
    aft_print_json_escaped(report, source.filename);
    fprintf(report,
            "\",\n"
            "  \"sourceLanguage\": \"%s\",\n"
            "  \"targetLanguage\": \"%s\",\n"
            "  \"sourceLines\": %d,\n"
            "  \"generatedLines\": %d,\n"
            "  \"supportedStatements\": %d,\n"
            "  \"approximateStatements\": %d,\n"
            "  \"manualStatements\": %d,\n"
            "  \"mappedLines\": %d,\n"
            "  \"validationPassed\": %s,\n"
            "  \"manualReviewRequired\": %s\n"
            "}\n",
            language_name(source.lang),
            language_name(output_lang), source_count, target_count,
            last_meta.supported_statements,
            last_meta.approximate_statements,
            last_meta.manual_statements,
            last_meta.count,
            validation ? "true" : "false",
            last_meta.manual_statements > 0 ? "true" : "false");
    fclose(report);
    snprintf(status, sizeof(status), "Report saved: %s", report_path);
    return true;
}

void load_pascal_sample(void) {
    reset_buffer(&source);
    free(source.lines[0]); source.lines[0] = NULL;
    source.line_count = 0;
    source.lang = LANG_PASCAL;
    strcpy(source.filename, "sample.pas");
    append_line(&source, "program FactorialCalc;");
    append_line(&source, "var");
    append_line(&source, "  n, fact : integer;");
    append_line(&source, "begin");
    append_line(&source, "  n := 5;");
    append_line(&source, "  fact := 120;");
    append_line(&source, "  writeln('Calculated Factorial: ', fact);");
    append_line(&source, "end.");
}

char *buffer_text(const Buffer *buffer) {
    size_t size = 1;
    for (int i = 0; i < buffer->line_count; i++)
        size += strlen(buffer->lines[i]) + 1;
    char *text = malloc(size);
    if (!text) return NULL;
    size_t offset = 0;
    for (int i = 0; i < buffer->line_count; i++) {
        size_t length = strlen(buffer->lines[i]);
        memcpy(text + offset, buffer->lines[i], length);
        offset += length;
        text[offset++] = '\n';
    }
    text[offset] = '\0';
    return text;
}

void target_from_text(const char *text) {
    for (int i = 0; i < target.line_count; i++) {
        free(target.lines[i]);
        target.lines[i] = NULL;
    }
    target.line_count = 0;
    char *copy = _strdup(text);
    if (!copy) return;
    char *line = strtok(copy, "\n");
    while (line) {
        append_line(&target, line);
        line = strtok(NULL, "\n");
    }
    free(copy);
}

void transpile(void) {
    memset(&diagnostics, 0, sizeof(diagnostics));
    memset(&last_meta, 0, sizeof(last_meta));
    if (source.lang == LANG_COBOL) {
        char *input = buffer_text(&source);
        char *output = malloc(MAX_OUTPUT_BYTES);
        char diagnostic[512] = {0};
        if (!input || !output) {
            free(input);
            free(output);
            strcpy(status, "Out of memory during COBOL transpilation.");
            return;
        }
        bool ok = aft_transpile_cobol_ex(
            input, output_lang == LANG_CPP, output, MAX_OUTPUT_BYTES,
            diagnostic, sizeof(diagnostic), &last_meta);
        aft_collect_cobol_diagnostics(input, &diagnostics);
        free(input);
        reset_buffer(&target);
        free(target.lines[0]); target.lines[0] = NULL;
        target.line_count = 0;
        target.lang = output_lang;
        strcpy(target.filename, output_lang == LANG_CPP ? "output.cpp" : "output.c");
        if (!ok) {
            char error[1024];
            snprintf(error, sizeof(error),
                     "// COBOL translation stopped: %s", diagnostic);
            append_line(&target, error);
            snprintf(status, sizeof(status), "COBOL error: %s", diagnostic);
            free(output);
            return;
        }
        target_from_text(output);
        free(output);
        snprintf(status, sizeof(status),
                 "COBOL AST transpiled successfully: %d output lines.",
                 target.line_count);
        return;
    }

    if (source.lang == LANG_FORTRAN) {
        char *input = buffer_text(&source);
        char *output = malloc(MAX_OUTPUT_BYTES);
        char diagnostic[512] = {0};
        if (!input || !output) {
            free(input);
            free(output);
            strcpy(status, "Out of memory during FORTRAN transpilation.");
            return;
        }
        bool ok = aft_transpile_fortran_ex(
            input, output_lang == LANG_CPP, output, MAX_OUTPUT_BYTES,
            diagnostic, sizeof(diagnostic), &last_meta);
        aft_collect_fortran_diagnostics(input, &diagnostics);
        free(input);
        reset_buffer(&target);
        free(target.lines[0]); target.lines[0] = NULL;
        target.line_count = 0;
        target.lang = output_lang;
        strcpy(target.filename, output_lang == LANG_CPP ? "output.cpp" : "output.c");
        if (!ok) {
            char error[1024];
            snprintf(error, sizeof(error),
                     "// FORTRAN translation stopped: %s", diagnostic);
            append_line(&target, error);
            snprintf(status, sizeof(status), "FORTRAN error: %s", diagnostic);
            free(output);
            return;
        }
        target_from_text(output);
        free(output);
        snprintf(status, sizeof(status),
                 "FORTRAN AST transpiled successfully: %d output lines.",
                 target.line_count);
        return;
    }

    if (source.lang == LANG_BASIC) {
        char *input = buffer_text(&source);
        char *output = malloc(MAX_OUTPUT_BYTES);
        char diagnostic[512] = {0};
        if (!input || !output) {
            free(input);
            free(output);
            strcpy(status, "Out of memory during BASIC transpilation.");
            return;
        }

        bool ok = aft_transpile_basic_ex(
            input, output_lang == LANG_CPP, output, MAX_OUTPUT_BYTES,
            diagnostic, sizeof(diagnostic), &last_meta);
        aft_collect_basic_diagnostics(input, &diagnostics);
        free(input);
        reset_buffer(&target);
        free(target.lines[0]); target.lines[0] = NULL;
        target.line_count = 0;
        target.lang = output_lang;
        strcpy(target.filename, output_lang == LANG_CPP ? "output.cpp" : "output.c");
        if (!ok) {
            char error[1024];
            snprintf(error, sizeof(error),
                     "// BASIC translation stopped: %s", diagnostic);
            append_line(&target, error);
            snprintf(status, sizeof(status), "BASIC error: %s", diagnostic);
            free(output);
            return;
        }
        target_from_text(output);
        free(output);
        snprintf(status, sizeof(status),
                 "BASIC AST transpiled successfully: %d output lines.",
                 target.line_count);
        return;
    }

    if (source.lang == LANG_PASCAL) {
        char *input = buffer_text(&source);
        char *output = malloc(MAX_OUTPUT_BYTES);
        char diagnostic[512];
        if (!input || !output) {
            free(input);
            free(output);
            strcpy(status, "Out of memory during transpilation.");
            return;
        }

        reset_buffer(&target);
        free(target.lines[0]); target.lines[0] = NULL;
        target.line_count = 0;
        target.lang = output_lang;
        strcpy(target.filename, output_lang == LANG_CPP ? "output.cpp" : "output.c");
        bool ok = aft_transpile_pascal_ex(
            input, output_lang == LANG_CPP, output, MAX_OUTPUT_BYTES,
            diagnostic, sizeof(diagnostic), &last_meta);
        aft_collect_pascal_diagnostics(input, &diagnostics);
        if (diagnostics.errors > 0) ok = false;
        free(input);
        if (!ok) {
            char error[1024];
            snprintf(error, sizeof(error),
                     "// Translation stopped: %s", diagnostic);
            append_line(&target, error);
            snprintf(status, sizeof(status), "Pascal error: %s", diagnostic);
            free(output);
            return;
        }
        target_from_text(output);
        free(output);
        snprintf(status, sizeof(status),
                 "Pascal AST transpiled successfully: %d output lines.",
                 target.line_count);
        return;
    }

    reset_buffer(&target);
    free(target.lines[0]); target.lines[0] = NULL;
    target.line_count = 0;
    target.lang = output_lang;
    strcpy(target.filename, output_lang == LANG_CPP ? "output.cpp" : "output.c");
    for (int i = 0; i < source.line_count; i++)
        append_line(&target, source.lines[i]);
    strcpy(status, "C/C++ source opened unchanged; use a legacy file to transpile.");
}
