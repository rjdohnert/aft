#define _POSIX_C_SOURCE 200809L
#define _CRT_SECURE_NO_WARNINGS
#include "aft_transpiler.h"
#include "aft_platform.h"
#include "aft_config.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <direct.h>
#include <windows.h>
#define mkdir_path(path) _mkdir(path)
#define PATH_SEP '\\'
#define strncasecmp _strnicmp
#else
#include <dirent.h>
#include <strings.h>
#include <sys/stat.h>
#define mkdir_path(path) mkdir(path, 0755)
#define PATH_SEP '/'
#define _stricmp strcasecmp
#endif

static void ensure_dirs(const char *file_path) {
    char tmp[1200];
    aft_config_copy_setting(tmp, sizeof(tmp), file_path);
    for (char *position = tmp + 1; *position; position++) {
        if (*position == '/' || *position == '\\') {
            char saved = *position;
            *position = '\0';
            mkdir_path(tmp);
            *position = saved;
        }
    }
}

static bool transpile_source_text(const char *source, const char *input_path,
                                  SourceLanguage language, bool cpp_output,
                                  char *output, size_t output_size,
                                  char *diagnostic, size_t diagnostic_size,
                                  AftTranslationMetadata *meta) {
    if (language == SOURCE_UNKNOWN) {
        snprintf(diagnostic, diagnostic_size, "Unsupported source format");
        return false;
    }
    if (language == SOURCE_PASCAL)
        return aft_transpile_pascal_path_ex(source, input_path, cpp_output,
                                            output, output_size, diagnostic,
                                            diagnostic_size, meta);
    if (language == SOURCE_BASIC)
        return aft_transpile_basic_ex(source, cpp_output, output, output_size,
                                      diagnostic, diagnostic_size, meta);
    if (language == SOURCE_FORTRAN)
        return aft_transpile_fortran_ex(source, cpp_output, output, output_size,
                                        diagnostic, diagnostic_size, meta);
    if (language == SOURCE_COBOL)
        return aft_transpile_cobol_path_ex(source, input_path, cpp_output,
                                           output, output_size, diagnostic,
                                           diagnostic_size, meta);
    if (language == SOURCE_MODULA2)
        return aft_transpile_modula2_ex(source, cpp_output, output, output_size,
                                        diagnostic, diagnostic_size, meta);
    if (language == SOURCE_ADA)
        return aft_transpile_ada_ex(source, cpp_output, output, output_size,
                                    diagnostic, diagnostic_size, meta);
    snprintf(diagnostic, diagnostic_size, "Unsupported source format");
    return false;
}

static bool transpile_file_to(const char *input_path, SourceLanguage override_lang,
                              bool cpp_output,
                              char *output, size_t output_size,
                              char *diagnostic, size_t diagnostic_size,
                              AftTranslationMetadata *meta) {
    bool is_stdin = strcmp(input_path, "-") == 0;
    SourceLanguage language = override_lang != SOURCE_UNKNOWN
                                  ? override_lang
                                  : (is_stdin ? SOURCE_UNKNOWN
                                              : aft_source_language(input_path));
    if (language == SOURCE_UNKNOWN) {
        snprintf(diagnostic, diagnostic_size,
                 is_stdin ? "Reading from stdin requires --dialect"
                          : "Unsupported source format");
        return false;
    }
    char *source = is_stdin ? aft_read_all_stdin() : aft_read_all_file(input_path);
    if (!source) {
        snprintf(diagnostic, diagnostic_size, "Cannot read source file");
        return false;
    }
    bool ok = transpile_source_text(source, is_stdin ? "<stdin>" : input_path,
                                    language, cpp_output, output, output_size,
                                    diagnostic, diagnostic_size, meta);
    free(source);
    return ok;
}

enum { MAX_PROJECT_FILES = 2048 };

typedef struct {
    char input[1200];
    char output[1200];
    char relative[1200];
    char cmake_path[1200];
    char compiler[256];
    bool cpp_output;
    bool has_main;
    bool is_support_file;
    int parent;
    char *source;
} ProjectFile;

typedef struct {
    int total;
    int passed;
    int failed;
    bool dry_run;
    bool strict;
    int strict_violations;
    const char *root_in;
    const char *root_out;
    ProjectFile files[MAX_PROJECT_FILES];
    int file_count;
} ProjectContext;

static void make_target_name(const char *rel_path, char *out, size_t size) {
    size_t used = 0;
    for (size_t i = 0; rel_path[i] && used + 1 < size; i++) {
        unsigned char c = (unsigned char)rel_path[i];
        out[used++] = isalnum(c) ? (char)c : '_';
    }
    if (used > 0 && isdigit((unsigned char)out[0]) && used + 2 < size) {
        memmove(out + 1, out, used + 1);
        out[0] = 'x';
        used++;
    }
    out[used] = '\0';
}

static void process_project_file(ProjectContext *ctx, const char *full_in,
                                 const char *rel_path,
                                 const ProjectConfig *config) {
    SourceLanguage language = aft_source_language(full_in);
    if (language == SOURCE_UNKNOWN ||
        (config->dialect != SOURCE_UNKNOWN && config->dialect != language))
        return;
    ctx->total++;
    if (ctx->dry_run) {
        printf("[dry-run] %s (%s -> %s.%s)\n", rel_path,
               aft_language_name(language), rel_path,
               config->cpp_output ? "cpp" : "c");
        ctx->passed++;
        return;
    }
    if (ctx->file_count >= MAX_PROJECT_FILES) {
        fprintf(stderr, "Project exceeds %d files\n", MAX_PROJECT_FILES);
        ctx->failed++;
        return;
    }
    ProjectFile *item = &ctx->files[ctx->file_count];
    memset(item, 0, sizeof(*item));
    item->source = aft_read_all_file(full_in);
    aft_config_copy_setting(item->input, sizeof(item->input), full_in);
    aft_config_copy_setting(item->relative, sizeof(item->relative), rel_path);
    snprintf(item->output, sizeof(item->output), "%s%c%s.%s", ctx->root_out,
             PATH_SEP, rel_path, config->cpp_output ? "cpp" : "c");
    ensure_dirs(item->output);

    char *output = malloc(1024 * 1024);
    char diagnostic[1024] = {0};
    AftTranslationMetadata meta;
    memset(&meta, 0, sizeof(meta));
    if (!output || !item->source) {
        free(item->source);
        free(output);
        item->source = NULL;
        ctx->failed++;
        return;
    }
    bool ok = transpile_file_to(full_in, language, config->cpp_output, output,
                                1024 * 1024, diagnostic,
                                sizeof(diagnostic), &meta);
    if (ok) {
        if (ctx->strict && (meta.approximate_statements > 0 || meta.manual_statements > 0)) {
            ctx->strict_violations++;
            fprintf(stderr, "%s: strict mode failed (approximate=%d, manual=%d)\n",
                    full_in, meta.approximate_statements, meta.manual_statements);
        }
        FILE *file = fopen(item->output, "w");
        if (file) {
            fputs(output, file);
            fclose(file);
            snprintf(item->cmake_path, sizeof(item->cmake_path), "%s.%s",
                     rel_path, config->cpp_output ? "cpp" : "c");
            for (char *p = item->cmake_path; *p; p++)
                if (*p == '\\') *p = '/';
            aft_config_copy_setting(item->compiler, sizeof(item->compiler),
                                    config->compiler);
            item->cpp_output = config->cpp_output;
            item->has_main = strstr(output, "int main") != NULL;
            item->parent = ctx->file_count;
            ctx->file_count++;
            ctx->passed++;
        } else {
            fprintf(stderr, "Cannot write %s\n", item->output);
            ctx->failed++;
            free(item->source);
            item->source = NULL;
        }
    } else {
        fprintf(stderr, "%s: %s\n", full_in, diagnostic);
        ctx->failed++;
        free(item->source);
        item->source = NULL;
    }
    free(output);
}

static int project_find(ProjectContext *ctx, int index) {
    if (ctx->files[index].parent != index)
        ctx->files[index].parent =
            project_find(ctx, ctx->files[index].parent);
    return ctx->files[index].parent;
}

static void project_union(ProjectContext *ctx, int left, int right) {
    left = project_find(ctx, left);
    right = project_find(ctx, right);
    if (left != right) ctx->files[right].parent = left;
}

static void walk_project(ProjectContext *ctx, const char *dir_in,
                         const char *rel_prefix, const ProjectConfig *parent) {
    ProjectConfig config = *parent;
    (void)aft_config_load_manifest(dir_in, &config);
#ifdef _WIN32
    char pattern[1200];
    snprintf(pattern, sizeof(pattern), "%s\\*", dir_in);
    WIN32_FIND_DATAA found;
    HANDLE handle = FindFirstFileA(pattern, &found);
    if (handle == INVALID_HANDLE_VALUE) return;
    do {
        if (strcmp(found.cFileName, ".") == 0 ||
            strcmp(found.cFileName, "..") == 0) continue;
        char full_in[1200], rel[1200];
        snprintf(full_in, sizeof(full_in), "%s\\%s", dir_in, found.cFileName);
        if (rel_prefix[0])
            snprintf(rel, sizeof(rel), "%s\\%s", rel_prefix, found.cFileName);
        else
            snprintf(rel, sizeof(rel), "%s", found.cFileName);
        if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            walk_project(ctx, full_in, rel, &config);
        } else {
            process_project_file(ctx, full_in, rel, &config);
        }
    } while (FindNextFileA(handle, &found));
    FindClose(handle);
#else
    DIR *directory = opendir(dir_in);
    if (!directory) return;
    struct dirent *entry;
    while ((entry = readdir(directory)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 ||
            strcmp(entry->d_name, "..") == 0) continue;
        char full_in[1200], rel[1200];
        snprintf(full_in, sizeof(full_in), "%s/%s", dir_in, entry->d_name);
        if (rel_prefix[0])
            snprintf(rel, sizeof(rel), "%s/%s", rel_prefix, entry->d_name);
        else
            snprintf(rel, sizeof(rel), "%s", entry->d_name);
        struct stat st;
        if (stat(full_in, &st) == 0 && S_ISDIR(st.st_mode))
            walk_project(ctx, full_in, rel, &config);
        else
            process_project_file(ctx, full_in, rel, &config);
    }
    closedir(directory);
#endif
}

static bool source_references_file(const char *source, const char *stem) {
    char unit[160], use_mod[160], include[180], include_double[180];
    char include_f[200], include_f90[200], include_fd[200], include_f90d[200];
    char call[180], call_single[180], call_double[180], copy[180], perform[180];
    snprintf(unit, sizeof(unit), "uses %s", stem);
    snprintf(use_mod, sizeof(use_mod), "use %s", stem);
    snprintf(include, sizeof(include), "include '%s'", stem);
    snprintf(include_double, sizeof(include_double), "include \"%s\"", stem);
    snprintf(include_f, sizeof(include_f), "include '%s.f", stem);
    snprintf(include_f90, sizeof(include_f90), "include '%s.f90", stem);
    snprintf(include_fd, sizeof(include_fd), "include \"%s.f", stem);
    snprintf(include_f90d, sizeof(include_f90d), "include \"%s.f90", stem);
    snprintf(call, sizeof(call), "call %s", stem);
    snprintf(call_single, sizeof(call_single), "call '%s'", stem);
    snprintf(call_double, sizeof(call_double), "call \"%s\"", stem);
    snprintf(copy, sizeof(copy), "copy %s", stem);
    snprintf(perform, sizeof(perform), "perform %s", stem);
    for (const char *uses_at = source; *uses_at; uses_at++) {
        if (strncasecmp(uses_at, "uses", 4) != 0 ||
            (uses_at != source && (isalnum((unsigned char)uses_at[-1]) ||
                                   uses_at[-1] == '_')) ||
            (isalnum((unsigned char)uses_at[4]) || uses_at[4] == '_'))
            continue;
        const char *item = uses_at + 4;
        while (*item && *item != ';') {
            while (*item && (isspace((unsigned char)*item) || *item == ','))
                item++;
            const char *start = item;
            while (*item && (isalnum((unsigned char)*item) || *item == '_'))
                item++;
            if ((size_t)(item - start) == strlen(stem) &&
                strncasecmp(start, stem, (size_t)(item - start)) == 0)
                return true;
            while (*item && *item != ',' && *item != ';') item++;
        }
    }
    for (const char *at = source; *at; at++) {
        if (strncasecmp(at, unit, strlen(unit)) == 0 ||
            strncasecmp(at, use_mod, strlen(use_mod)) == 0 ||
            strncasecmp(at, include, strlen(include)) == 0 ||
            strncasecmp(at, include_double, strlen(include_double)) == 0 ||
            strncasecmp(at, include_f, strlen(include_f)) == 0 ||
            strncasecmp(at, include_f90, strlen(include_f90)) == 0 ||
            strncasecmp(at, include_fd, strlen(include_fd)) == 0 ||
            strncasecmp(at, include_f90d, strlen(include_f90d)) == 0 ||
            strncasecmp(at, call, strlen(call)) == 0 ||
            strncasecmp(at, call_single, strlen(call_single)) == 0 ||
            strncasecmp(at, call_double, strlen(call_double)) == 0 ||
            strncasecmp(at, copy, strlen(copy)) == 0 ||
            strncasecmp(at, perform, strlen(perform)) == 0)
            return true;
    }
    return false;
}

static const char *source_find_ci(const char *text, const char *needle) {
    size_t n = strlen(needle);
    if (!n) return text;
    for (const char *at = text; *at; at++)
        if (strncasecmp(at, needle, n) == 0) return at;
    return NULL;
}

static void source_dependencies(ProjectContext *ctx) {
    for (int left = 0; left < ctx->file_count; left++) {
        for (int right = left + 1; right < ctx->file_count; right++) {
            char left_stem[512], right_stem[512];
            aft_config_copy_setting(left_stem, sizeof(left_stem), ctx->files[left].relative);
            aft_config_copy_setting(right_stem, sizeof(right_stem),
                         ctx->files[right].relative);
            char *dot;
            if ((dot = strrchr(left_stem, '.'))) *dot = '\0';
            if ((dot = strrchr(right_stem, '.'))) *dot = '\0';
            char *slash = strrchr(left_stem, '/');
            char *backslash = strrchr(left_stem, '\\');
            if (backslash > slash) slash = backslash;
            if (slash) memmove(left_stem, slash + 1, strlen(slash + 1) + 1);
            slash = strrchr(right_stem, '/');
            backslash = strrchr(right_stem, '\\');
            if (backslash > slash) slash = backslash;
            if (slash) memmove(right_stem, slash + 1, strlen(slash + 1) + 1);
            bool left_uses_right = strlen(right_stem) >= 2 &&
                source_references_file(ctx->files[left].source, right_stem);
            bool right_uses_left = strlen(left_stem) >= 2 &&
                source_references_file(ctx->files[right].source, left_stem);
            char program_id[128] = {0};
            const char *id = ctx->files[right].source;
            while ((id = source_find_ci(id, "PROGRAM-ID")) != NULL) {
                id += 10;
                while (*id && (isspace((unsigned char)*id) || *id == '.'))
                    id++;
                size_t n = 0;
                while (id[n] && (isalnum((unsigned char)id[n]) ||
                                 id[n] == '-' || id[n] == '_') &&
                       n + 1 < sizeof(program_id)) {
                    program_id[n] = id[n];
                    n++;
                }
                program_id[n] = '\0';
                if (n) break;
            }
            if (program_id[0])
                left_uses_right |= source_references_file(
                    ctx->files[left].source, program_id);
            program_id[0] = '\0';
            id = ctx->files[left].source;
            while ((id = source_find_ci(id, "PROGRAM-ID")) != NULL) {
                id += 10;
                while (*id && (isspace((unsigned char)*id) || *id == '.'))
                    id++;
                size_t n = 0;
                while (id[n] && (isalnum((unsigned char)id[n]) ||
                                 id[n] == '-' || id[n] == '_') &&
                       n + 1 < sizeof(program_id)) {
                    program_id[n] = id[n];
                    n++;
                }
                program_id[n] = '\0';
                if (n) break;
            }
            if (program_id[0])
                right_uses_left |= source_references_file(
                    ctx->files[right].source, program_id);
            if (left_uses_right || right_uses_left) {
                project_union(ctx, left, right);
                if (left_uses_right)
                    ctx->files[right].is_support_file = true;
                if (right_uses_left)
                    ctx->files[left].is_support_file = true;
            }
        }
    }
}

static void cmake_quoted(FILE *file, const char *text) {
    fputc('"', file);
    for (; *text; text++) {
        if (*text == '\\' || *text == '"') fputc('\\', file);
        fputc(*text, file);
    }
    fputc('"', file);
}

static void emit_cmake_source(FILE *cmake, const char *path) {
    fputs("        ", cmake);
    cmake_quoted(cmake, path);
    fputc('\n', cmake);
}

static void write_cmake_project(ProjectContext *ctx, const ProjectConfig *config,
                                const char *cmake_path) {
    FILE *cmake = fopen(cmake_path, "w");
    if (!cmake) return;
    fputs("cmake_minimum_required(VERSION 3.16)\n", cmake);
    bool set_c = false, set_cpp = false;
    for (int i = 0; i < ctx->file_count; i++) {
        if (!ctx->files[i].compiler[0]) continue;
        if (ctx->files[i].cpp_output && !set_cpp) {
            fputs("set(CMAKE_CXX_COMPILER ", cmake);
            cmake_quoted(cmake, ctx->files[i].compiler);
            fputs(" CACHE FILEPATH \"AFT project C++ compiler\" FORCE)\n",
                  cmake);
            set_cpp = true;
        } else if (!ctx->files[i].cpp_output && !set_c) {
            fputs("set(CMAKE_C_COMPILER ", cmake);
            cmake_quoted(cmake, ctx->files[i].compiler);
            fputs(" CACHE FILEPATH \"AFT project C compiler\" FORCE)\n",
                  cmake);
            set_c = true;
        }
    }
    fputs("project(aft_translated LANGUAGES C CXX)\n", cmake);
    fputs("set(CMAKE_C_STANDARD 11)\nset(CMAKE_CXX_STANDARD 17)\n\n",
          cmake);

    source_dependencies(ctx);
    int component = 0;
    for (int i = 0; i < ctx->file_count; i++) {
        if (project_find(ctx, i) != i) continue;
        component++;
        int main_count = 0;
        for (int j = 0; j < ctx->file_count; j++)
            if (project_find(ctx, j) == i && ctx->files[j].has_main)
                main_count++;
        if (main_count == 0) {
            fprintf(cmake, "add_library(aft_component_%d STATIC\n", component);
            for (int j = 0; j < ctx->file_count; j++)
                if (project_find(ctx, j) == i)
                    emit_cmake_source(cmake, ctx->files[j].cmake_path);
            fputs(")\n\n", cmake);
            continue;
        }
        int entry = -1;
        for (int j = 0; j < ctx->file_count; j++) {
            if (project_find(ctx, j) == i && ctx->files[j].has_main &&
                !ctx->files[j].is_support_file) {
                entry = j;
                break;
            }
        }
        if (entry < 0) {
            for (int j = 0; j < ctx->file_count; j++) {
                if (project_find(ctx, j) == i && ctx->files[j].has_main) {
                    entry = j;
                    break;
                }
            }
        }
        if (main_count > 1) {
            for (int j = 0; j < ctx->file_count; j++) {
                if (project_find(ctx, j) == i && j != entry &&
                    ctx->files[j].has_main) {
                    fputs("set_source_files_properties(", cmake);
                    cmake_quoted(cmake, ctx->files[j].cmake_path);
                    fprintf(cmake,
                            " PROPERTIES COMPILE_DEFINITIONS "
                            "\"main=aft_support_%d\")\n", j);
                }
            }
        }
        char target[256];
        make_target_name(ctx->files[entry].relative, target, sizeof(target));
        fprintf(cmake, "add_executable(aft_%s\n", target);
        for (int j = 0; j < ctx->file_count; j++) {
            if (project_find(ctx, j) == i)
                emit_cmake_source(cmake, ctx->files[j].cmake_path);
        }
        fputs(")\nif(NOT WIN32)\n    target_link_libraries(", cmake);
        fprintf(cmake, "aft_%s PRIVATE m)\nendif()\n\n", target);
    }
    (void)config;
    fclose(cmake);
}

static void print_usage(FILE *stream) {
    fprintf(stream,
            "Usage: aft-cli translate <source|-> [--target c|cpp] [--dialect name] "
            "[--format text|json] [--strict] [--compiler command] [--output file]\n"
            "       aft-cli check <source|generated.c|generated.cpp> "
            "[--target c|cpp] [--dialect name] [--format text|json] [--compiler command]\n"
            "       aft-cli report <source|-> [--target c|cpp] [--dialect name] "
            "[--strict] [--output report.json]\n"
            "       aft-cli init <folder> [--target c|cpp] [--dialect name|all] "
            "[--output dir] [--manifest-format toml|json] [--format text|json]\n"
            "       aft-cli project <folder> [--target c|cpp] "
            "[--dialect name|all] [--compiler command] [--output dir]\n"
            "                  [--manifest-format toml|json] [--format text|json] [--dry-run] [--strict]\n"
            "       aft-cli run <source|generated.c|generated.cpp> "
            "[--target c|cpp] [--dialect name] [--compiler command] [--output executable]\n"
            "       aft-cli --help | --version\n"
            "Supported sources: Pascal, BASIC, FORTRAN, COBOL, Modula-2, Ada\n");
}

static void usage(void) {
    print_usage(stderr);
}

static int split_command(char *command, char **arguments, int capacity) {
    int count = 0;
    char *read = command;
    char *write = command;
    while (*read) {
        while (isspace((unsigned char)*read)) read++;
        if (!*read) break;
        if (count == capacity) return -1;
        arguments[count++] = write;
        while (*read) {
            if (*read == '"' || *read == '\'') {
                char quote = *read++;
                while (*read && *read != quote) {
                    if (*read == '\\' && read[1] &&
                        (read[1] == quote || read[1] == '\\'))
                        read++;
                    *write++ = *read++;
                }
                if (*read != quote) return -1;
                read++;
                continue;
            }
            if (isspace((unsigned char)*read)) break;
            if (*read == '\\' && read[1] &&
                (read[1] == '"' || read[1] == '\'' ||
                 read[1] == '\\'))
                read++;
            *write++ = *read++;
        }
        *write++ = '\0';
        if (*read) read++;
    }
    return count;
}

int main(int argc, char **argv) {
    if (argc >= 2 && (strcmp(argv[1], "--help") == 0 ||
                      strcmp(argv[1], "-h") == 0 ||
                      strcmp(argv[1], "help") == 0)) {
        print_usage(stdout);
        return 0;
    }
    if (argc >= 2 && (strcmp(argv[1], "--version") == 0 ||
                      strcmp(argv[1], "-V") == 0)) {
        printf("aft-cli 1.0.0\n");
        return 0;
    }
    if (argc < 3) {
        usage();
        return 2;
    }

    const char *command_name = argv[1];
    const char *input_path = argv[2];
    ProjectConfig config;
    aft_config_default(&config);
    const char *output_path = NULL;
    const char *manifest_format = NULL;
    bool json_format = false;
    bool dry_run = false;
    bool strict = false;
    bool target_explicit = false;
    bool dialect_explicit = false;
    bool compiler_explicit = false;
    bool output_explicit = false;

    if (strcmp(command_name, "project") == 0 ||
        strcmp(command_name, "init") == 0)
        (void)aft_config_load_manifest(input_path, &config);

    for (int i = 3; i < argc; i++) {
        if (strcmp(argv[i], "--target") == 0 && i + 1 < argc) {
            i++;
            if (strcmp(argv[i], "c") == 0)
                config.cpp_output = false;
            else if (strcmp(argv[i], "cpp") == 0 ||
                     strcmp(argv[i], "c++") == 0)
                config.cpp_output = true;
            else {
                fprintf(stderr, "Unsupported target: %s\n", argv[i]);
                return 2;
            }
            target_explicit = true;
        } else if (strcmp(argv[i], "--dialect") == 0 && i + 1 < argc) {
            if (!aft_parse_language(argv[++i], &config.dialect)) {
                fprintf(stderr, "Unsupported dialect: %s\n", argv[i]);
                return 2;
            }
            dialect_explicit = true;
        } else if (strcmp(argv[i], "--compiler") == 0 && i + 1 < argc) {
            aft_config_copy_setting(config.compiler, sizeof(config.compiler), argv[++i]);
            compiler_explicit = true;
        } else if (strcmp(argv[i], "--output") == 0 && i + 1 < argc) {
            output_path = argv[++i];
            output_explicit = true;
        } else if (strcmp(argv[i], "--manifest-format") == 0 &&
                   i + 1 < argc) {
            manifest_format = argv[++i];
            if (_stricmp(manifest_format, "toml") != 0 &&
                _stricmp(manifest_format, "json") != 0) {
                fprintf(stderr, "Unsupported manifest format: %s\n",
                        manifest_format);
                return 2;
            }
        } else if (strcmp(argv[i], "--format") == 0 && i + 1 < argc) {
            i++;
            if (_stricmp(argv[i], "json") == 0) json_format = true;
            else if (_stricmp(argv[i], "text") == 0) json_format = false;
            else {
                fprintf(stderr, "Unsupported format: %s\n", argv[i]);
                return 2;
            }
        } else if (strcmp(argv[i], "--dry-run") == 0) {
            dry_run = true;
        } else if (strcmp(argv[i], "--strict") == 0) {
            strict = true;
        } else {
            usage();
            return 2;
        }
    }
    (void)target_explicit;
    (void)dialect_explicit;
    (void)compiler_explicit;
    (void)output_explicit;

    if (strcmp(command_name, "check") == 0) {
        bool is_legacy = config.dialect != SOURCE_UNKNOWN ||
                         aft_source_language(input_path) != SOURCE_UNKNOWN;
        bool cpp = is_legacy ? config.cpp_output
                             : (strstr(input_path, ".cpp") != NULL);
        char temp_path[64] = {0};
        const char *target_file = input_path;
        if (is_legacy) {
            snprintf(temp_path, sizeof(temp_path), "aft-cli-check.%s",
                     cpp ? "cpp" : "c");
            char *buf = malloc(1024 * 1024);
            char diag[1024] = {0};
            AftTranslationMetadata meta;
            if (!buf) return 1;
            bool ok = transpile_file_to(input_path, config.dialect, cpp, buf,
                                        1024 * 1024, diag, sizeof(diag), &meta);
            if (!ok) {
                if (json_format) {
                    fprintf(stderr, "{\"command\":\"check\",\"source\":\"");
                    aft_print_json_escaped(stderr, input_path);
                    fprintf(stderr, "\",\"success\":false,\"diagnostic\":\"");
                    aft_print_json_escaped(stderr, diag);
                    fprintf(stderr, "\"}\n");
                } else {
                    fprintf(stderr, "%s: %s\n", input_path, diag);
                }
                free(buf);
                return 1;
            }
            FILE *tf = fopen(temp_path, "w");
            if (!tf) {
                free(buf);
                return 1;
            }
            fputs(buf, tf);
            fclose(tf);
            free(buf);
            target_file = temp_path;
        }
        const char *compiler = config.compiler[0] ? config.compiler :
#ifdef _WIN32
            (cpp ? "clang++" : "clang");
#else
            (cpp ? "c++" : "cc");
#endif
        char compiler_copy[512];
        aft_config_copy_setting(compiler_copy, sizeof(compiler_copy), compiler);
        char *arguments[16];
        int argument_count = split_command(compiler_copy, arguments, 13);
        if (argument_count <= 0) {
            if (temp_path[0]) remove(temp_path);
            return 1;
        }
        arguments[argument_count++] = "-fsyntax-only";
        arguments[argument_count++] = (char *)target_file;
        arguments[argument_count] = NULL;
        int rc = aft_run_process((const char *const *)arguments, NULL, 0) == 0
                     ? 0
                     : 1;
        if (temp_path[0]) remove(temp_path);
        if (json_format) {
            printf("{\"command\":\"check\",\"source\":\"");
            aft_print_json_escaped(stdout, input_path);
            printf("\",\"success\":%s}\n", rc == 0 ? "true" : "false");
        }
        return rc;
    }

    if (strcmp(command_name, "run") == 0) {
        bool is_legacy = config.dialect != SOURCE_UNKNOWN ||
                         aft_source_language(input_path) != SOURCE_UNKNOWN;
        bool cpp = is_legacy ? config.cpp_output
                             : (strstr(input_path, ".cpp") != NULL);
        char temp_path[64] = {0};
        const char *target_file = input_path;
        if (is_legacy) {
            snprintf(temp_path, sizeof(temp_path), "aft-cli-run.%s",
                     cpp ? "cpp" : "c");
            char *buf = malloc(1024 * 1024);
            char diag[1024] = {0};
            AftTranslationMetadata meta;
            if (!buf) return 1;
            bool ok = transpile_file_to(input_path, config.dialect, cpp, buf,
                                        1024 * 1024, diag, sizeof(diag), &meta);
            if (!ok) {
                fprintf(stderr, "%s: %s\n", input_path, diag);
                free(buf);
                return 1;
            }
            FILE *tf = fopen(temp_path, "w");
            if (!tf) {
                free(buf);
                return 1;
            }
            fputs(buf, tf);
            fclose(tf);
            free(buf);
            target_file = temp_path;
        }
        const char *executable =
            output_path ? output_path : "aft-run-program";
        const char *compiler = config.compiler[0] ? config.compiler :
#ifdef _WIN32
            (cpp ? "clang++" : "clang");
#else
            (cpp ? "c++" : "cc");
#endif
        char compiler_copy[512];
        aft_config_copy_setting(compiler_copy, sizeof(compiler_copy), compiler);
        char *arguments[18];
        int argument_count = split_command(compiler_copy, arguments, 14);
        if (argument_count <= 0) {
            if (temp_path[0]) remove(temp_path);
            return 1;
        }
        arguments[argument_count++] = (char *)target_file;
        arguments[argument_count++] = "-o";
        arguments[argument_count++] = (char *)executable;
#ifndef _WIN32
        arguments[argument_count++] = "-lm";
#endif
        arguments[argument_count] = NULL;
        int build_rc = aft_run_process((const char *const *)arguments, NULL, 0);
        if (temp_path[0]) remove(temp_path);
        if (build_rc != 0) return 1;
        char executable_path[1300];
#ifdef _WIN32
        aft_config_copy_setting(executable_path, sizeof(executable_path), executable);
#else
        if (strchr(executable, '/'))
            aft_config_copy_setting(executable_path, sizeof(executable_path), executable);
        else
            snprintf(executable_path, sizeof(executable_path), "./%s",
                     executable);
#endif
        const char *execute[] = {executable_path, NULL};
        return aft_run_process(execute, NULL, 0);
    }

    if (strcmp(command_name, "init") == 0) {
        const char *destination = output_path ? output_path :
            (config.output_set ? config.output : "aft-output");
        aft_config_copy_setting(config.output, sizeof(config.output), destination);
        config.output_set = true;
        mkdir_path(input_path);
        bool ok = aft_config_persist_manifest(input_path, &config, manifest_format);
        if (!ok) {
            if (json_format) {
                fprintf(stderr, "{\"command\":\"init\",\"root\":\"");
                aft_print_json_escaped(stderr, input_path);
                fprintf(stderr, "\",\"success\":false}\n");
            } else {
                fprintf(stderr, "Cannot write %s%c.aftproject\n", input_path, PATH_SEP);
            }
            return 1;
        }
        if (json_format) {
            printf("{\"command\":\"init\",\"root\":\"");
            aft_print_json_escaped(stdout, input_path);
            printf("\",\"target\":\"%s\",\"dialect\":\"%s\",\"output\":\"",
                   config.cpp_output ? "cpp" : "c",
                   aft_language_name(config.dialect));
            aft_print_json_escaped(stdout, config.output);
            printf("\",\"success\":true}\n");
        } else {
            printf("Initialized %s%c.aftproject\n", input_path, PATH_SEP);
        }
        return 0;
    }

    if (strcmp(command_name, "project") == 0) {
        const char *destination = output_path ? output_path :
            (config.output_set ? config.output : "aft-output");
        aft_config_copy_setting(config.output, sizeof(config.output), destination);
        config.output_set = true;
        if (!dry_run && !aft_config_persist_manifest(input_path, &config, manifest_format)) {
            fprintf(stderr, "Cannot write %s%c.aftproject\n", input_path,
                    PATH_SEP);
            return 1;
        }
        if (!dry_run) mkdir_path(destination);
        ProjectContext *ctx = calloc(1, sizeof(*ctx));
        if (!ctx) return 1;
        ctx->root_in = input_path;
        ctx->root_out = destination;
        ctx->dry_run = dry_run;
        ctx->strict = strict;
        walk_project(ctx, input_path, "", &config);
        if (!dry_run) {
            char cmake_path[1200];
            snprintf(cmake_path, sizeof(cmake_path), "%s%cCMakeLists.txt",
                     destination, PATH_SEP);
            write_cmake_project(ctx, &config, cmake_path);
        }
        for (int i = 0; i < ctx->file_count; i++)
            free(ctx->files[i].source);
        int failed = ctx->failed + ctx->strict_violations + (ctx->total == 0);
        if (json_format) {
            printf("{\"command\":\"project\",\"root\":\"");
            aft_print_json_escaped(stdout, input_path);
            printf("\",\"output\":\"");
            aft_print_json_escaped(stdout, destination);
            printf("\",\"target\":\"%s\",\"dryRun\":%s,\"total\":%d,\"passed\":%d,\"failed\":%d,\"strictViolations\":%d,\"success\":%s}\n",
                   config.cpp_output ? "cpp" : "c",
                   dry_run ? "true" : "false",
                   ctx->total, ctx->passed, ctx->failed,
                   ctx->strict_violations, failed == 0 ? "true" : "false");
        } else {
            printf("Project %s: %d/%d succeeded (%d failed) -> %s\n",
                   dry_run ? "dry-run" : "translated",
                   ctx->passed, ctx->total, ctx->failed, destination);
        }
        free(ctx);
        return failed > 0 ? 1 : 0;
    }

    if (strcmp(command_name, "translate") != 0 &&
        strcmp(command_name, "report") != 0) {
        usage();
        return 2;
    }

    char *output = malloc(1024 * 1024);
    char diagnostic[1024] = {0};
    AftTranslationMetadata meta;
    memset(&meta, 0, sizeof(meta));
    if (!output) return 1;
    bool ok = transpile_file_to(input_path, config.dialect, config.cpp_output,
                                output, 1024 * 1024, diagnostic,
                                sizeof(diagnostic), &meta);
    bool strict_fail = strict && ok &&
                       (meta.approximate_statements > 0 || meta.manual_statements > 0);

    if (strcmp(command_name, "report") == 0) {
        FILE *report = output_path ? fopen(output_path, "w") : stdout;
        if (!report) {
            free(output);
            return 1;
        }
        fprintf(report, "{\n  \"command\":\"translate\",\n  \"source\":\"");
        aft_print_json_escaped(report, input_path);
        fprintf(report,
                "\",\n  \"target\":\"%s\",\n  \"success\":%s,\n"
                "  \"supportedStatements\":%d,\n"
                "  \"approximateStatements\":%d,\n"
                "  \"manualStatements\":%d,\n"
                "  \"mappedLines\":%d,\n  \"diagnostic\":\"",
                config.cpp_output ? "cpp" : "c", ok ? "true" : "false",
                meta.supported_statements, meta.approximate_statements,
                meta.manual_statements, meta.count);
        aft_print_json_escaped(report, diagnostic);
        fprintf(report, "\"\n}\n");
        if (output_path) fclose(report);
        free(output);
        return (ok && !strict_fail) ? 0 : 1;
    }

    if (!ok || strict_fail) {
        const char *msg = strict_fail
            ? "strict mode failed: translation contains approximate or manual statements"
            : diagnostic;
        if (json_format) {
            fprintf(stderr, "{\"command\":\"translate\",\"source\":\"");
            aft_print_json_escaped(stderr, input_path);
            fprintf(stderr, "\",\"success\":false,\"diagnostic\":\"");
            aft_print_json_escaped(stderr, msg);
            fprintf(stderr, "\"}\n");
        } else {
            fprintf(stderr, "%s: %s\n", input_path, msg);
        }
        free(output);
        return 1;
    }
    if (!output_path) {
        if (json_format) {
            printf("{\"command\":\"translate\",\"source\":\"");
            aft_print_json_escaped(stdout, input_path);
            printf("\",\"target\":\"%s\",\"success\":true,\"supportedStatements\":%d,\"approximateStatements\":%d,\"manualStatements\":%d}\n",
                   config.cpp_output ? "cpp" : "c",
                   meta.supported_statements, meta.approximate_statements,
                   meta.manual_statements);
        } else {
            fputs(output, stdout);
        }
    } else {
        FILE *file = fopen(output_path, "w");
        if (!file) {
            fprintf(stderr, "Cannot write output file: %s\n", output_path);
            free(output);
            return 1;
        }
        fputs(output, file);
        fclose(file);
        if (json_format) {
            printf("{\"command\":\"translate\",\"source\":\"");
            aft_print_json_escaped(stdout, input_path);
            printf("\",\"output\":\"");
            aft_print_json_escaped(stdout, output_path);
            printf("\",\"target\":\"%s\",\"success\":true,\"supportedStatements\":%d,\"approximateStatements\":%d,\"manualStatements\":%d}\n",
                   config.cpp_output ? "cpp" : "c",
                   meta.supported_statements, meta.approximate_statements,
                   meta.manual_statements);
        }
    }
    free(output);
    return 0;
}
