#define _POSIX_C_SOURCE 200809L
#define _CRT_SECURE_NO_WARNINGS
#include "aft_config.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define PATH_SEP '\\'
#else
#include <strings.h>
#define PATH_SEP '/'
#define _stricmp strcasecmp
#endif

void aft_config_copy_setting(char *destination, size_t size, const char *source) {
    if (size) snprintf(destination, size, "%s", source ? source : "");
}

SourceLanguage aft_source_language(const char *path) {
    if (!path) return SOURCE_UNKNOWN;
    const char *extension = strrchr(path, '.');
    if (!extension) return SOURCE_UNKNOWN;
    if (_stricmp(extension, ".pas") == 0) return SOURCE_PASCAL;
    if (_stricmp(extension, ".bas") == 0) return SOURCE_BASIC;
    if (_stricmp(extension, ".f") == 0 || _stricmp(extension, ".for") == 0 ||
        _stricmp(extension, ".f90") == 0) return SOURCE_FORTRAN;
    if (_stricmp(extension, ".cbl") == 0 || _stricmp(extension, ".cob") == 0)
        return SOURCE_COBOL;
    if (_stricmp(extension, ".mod") == 0 || _stricmp(extension, ".def") == 0)
        return SOURCE_MODULA2;
    if (_stricmp(extension, ".adb") == 0 || _stricmp(extension, ".ads") == 0)
        return SOURCE_ADA;
    return SOURCE_UNKNOWN;
}

const char *aft_language_name(SourceLanguage language) {
    switch (language) {
        case SOURCE_PASCAL: return "pascal";
        case SOURCE_BASIC: return "basic";
        case SOURCE_FORTRAN: return "fortran";
        case SOURCE_COBOL: return "cobol";
        case SOURCE_MODULA2: return "modula2";
        case SOURCE_ADA: return "ada";
        default: return "all";
    }
}

bool aft_parse_language(const char *text, SourceLanguage *language) {
    if (!text || !language) return false;
    if (_stricmp(text, "all") == 0 || _stricmp(text, "auto") == 0)
        *language = SOURCE_UNKNOWN;
    else if (_stricmp(text, "pascal") == 0)
        *language = SOURCE_PASCAL;
    else if (_stricmp(text, "basic") == 0)
        *language = SOURCE_BASIC;
    else if (_stricmp(text, "fortran") == 0)
        *language = SOURCE_FORTRAN;
    else if (_stricmp(text, "cobol") == 0)
        *language = SOURCE_COBOL;
    else if (_stricmp(text, "modula2") == 0 || _stricmp(text, "modula-2") == 0)
        *language = SOURCE_MODULA2;
    else if (_stricmp(text, "ada") == 0)
        *language = SOURCE_ADA;
    else
        return false;
    return true;
}

void aft_config_default(ProjectConfig *config) {
    config->cpp_output = true;
    config->dialect = SOURCE_UNKNOWN;
    config->compiler[0] = '\0';
    config->output[0] = '\0';
    config->output_set = false;
    config->copy_paths[0] = '\0';
    const char *home;
#ifdef _WIN32
    home = getenv("USERPROFILE");
#else
    home = getenv("HOME");
#endif
    if (!home) return;
    char path[1024];
    snprintf(path, sizeof(path), "%s%c.aftconfig", home, PATH_SEP);
    FILE *file = fopen(path, "r");
    if (!file) return;
    char line[256];
    while (fgets(line, sizeof(line), file)) {
        if (strncmp(line, "target=c", 8) == 0 &&
            (line[8] == '\n' || line[8] == '\r' || line[8] == '\0'))
            config->cpp_output = false;
        else if (strncmp(line, "target=cpp", 10) == 0)
            config->cpp_output = true;
    }
    fclose(file);
}

char *aft_read_all_file(const char *path) {
    FILE *file = fopen(path, "rb");
    if (!file) return NULL;
    if (fseek(file, 0, SEEK_END) != 0) {
        fclose(file);
        return NULL;
    }
    long size = ftell(file);
    rewind(file);
    if (size < 0 || size > 16 * 1024 * 1024) {
        fclose(file);
        return NULL;
    }
    char *text = malloc((size_t)size + 1);
    if (!text) {
        fclose(file);
        return NULL;
    }
    size_t read = fread(text, 1, (size_t)size, file);
    text[read] = '\0';
    fclose(file);
    return text;
}

char *aft_read_all_stdin(void) {
    size_t cap = 4096, len = 0;
    char *buf = malloc(cap);
    if (!buf) return NULL;
    size_t n;
    while ((n = fread(buf + len, 1, cap - len - 1, stdin)) > 0) {
        len += n;
        if (len + 1 >= cap) {
            if (cap >= 16 * 1024 * 1024) break;
            cap *= 2;
            char *grown = realloc(buf, cap);
            if (!grown) { free(buf); return NULL; }
            buf = grown;
        }
    }
    buf[len] = '\0';
    return buf;
}

void aft_print_json_escaped(FILE *out, const char *text) {
    if (!text) return;
    for (const char *p = text; *p; p++) {
        if (*p == '"' || *p == '\\') fputc('\\', out);
        if (*p == '\n') fputs("\\n", out);
        else if (*p == '\r') fputs("\\r", out);
        else if (*p == '\t') fputs("\\t", out);
        else fputc(*p, out);
    }
}

static bool json_string(const char *json, const char *key, char *out,
                        size_t out_size) {
    char pattern[128];
    snprintf(pattern, sizeof(pattern), "\"%s\"", key);
    const char *position = strstr(json, pattern);
    if (!position) return false;
    position = strchr(position + strlen(pattern), ':');
    if (!position) return false;
    position++;
    while (isspace((unsigned char)*position)) position++;
    if (*position++ != '"') return false;
    size_t used = 0;
    while (*position && *position != '"' && used + 1 < out_size) {
        if (*position == '\\' && position[1]) {
            position++;
            if (*position == 'n') out[used++] = '\n';
            else if (*position == 't') out[used++] = '\t';
            else out[used++] = *position;
        } else {
            out[used++] = *position;
        }
        position++;
    }
    out[used] = '\0';
    return *position == '"';
}

void aft_config_apply_value(ProjectConfig *config, const char *key,
                            const char *value) {
    if (_stricmp(key, "target") == 0) {
        if (_stricmp(value, "c") == 0) config->cpp_output = false;
        else if (_stricmp(value, "cpp") == 0 ||
                 _stricmp(value, "c++") == 0) config->cpp_output = true;
    } else if (_stricmp(key, "dialect") == 0) {
        (void)aft_parse_language(value, &config->dialect);
    } else if (_stricmp(key, "compiler") == 0) {
        aft_config_copy_setting(config->compiler, sizeof(config->compiler), value);
    } else if (_stricmp(key, "output") == 0) {
        aft_config_copy_setting(config->output, sizeof(config->output), value);
        config->output_set = true;
    } else if (_stricmp(key, "copy_paths") == 0 ||
               _stricmp(key, "copybooks") == 0 ||
               _stricmp(key, "cobol_copy_paths") == 0) {
        aft_config_copy_setting(config->copy_paths, sizeof(config->copy_paths), value);
    }
}

bool aft_config_load_manifest(const char *directory, ProjectConfig *config) {
    char path[1200];
    snprintf(path, sizeof(path), "%s%c.aftproject", directory, PATH_SEP);
    char *text = aft_read_all_file(path);
    if (!text) return false;
    char value[1024];
    if (json_string(text, "target", value, sizeof(value)))
        aft_config_apply_value(config, "target", value);
    if (json_string(text, "dialect", value, sizeof(value)))
        aft_config_apply_value(config, "dialect", value);
    if (json_string(text, "compiler", value, sizeof(value)))
        aft_config_apply_value(config, "compiler", value);
    if (json_string(text, "output", value, sizeof(value)))
        aft_config_apply_value(config, "output", value);
    const char *copy_key = strstr(text, "\"copy_paths\"");
    if (copy_key) {
        copy_key = strchr(copy_key + 11, ':');
        if (copy_key) {
            copy_key++;
            while (isspace((unsigned char)*copy_key)) copy_key++;
            const char *copy_end = *copy_key == '[' ? strchr(copy_key, ']') :
                                  strchr(copy_key, ',');
            if (copy_end) {
                size_t n = (size_t)(copy_end - copy_key + (*copy_key == '['));
                if (n >= sizeof(value)) n = sizeof(value) - 1;
                memcpy(value, copy_key, n);
                value[n] = '\0';
                aft_config_apply_value(config, "copy_paths", value);
            }
        }
    }

    char *line = strtok(text, "\r\n");
    while (line) {
        while (isspace((unsigned char)*line)) line++;
        if (*line && *line != '#' && *line != '[' && strchr(line, '=')) {
            char *equal = strchr(line, '=');
            *equal = '\0';
            char *key = line;
            char *end = equal - 1;
            while (end >= key && isspace((unsigned char)*end)) *end-- = '\0';
            char *quoted = equal + 1;
            while (isspace((unsigned char)*quoted)) quoted++;
            if (*quoted == '"') {
                quoted++;
                char *close = strrchr(quoted, '"');
                if (close) *close = '\0';
            } else {
                char *comment = strchr(quoted, '#');
                if (comment) *comment = '\0';
                end = quoted + strlen(quoted) - 1;
                while (end >= quoted && isspace((unsigned char)*end))
                    *end-- = '\0';
            }
            aft_config_apply_value(config, key, quoted);
        }
        line = strtok(NULL, "\r\n");
    }
    free(text);
    return true;
}

bool aft_config_manifest_is_json(const char *directory) {
    char path[1200];
    snprintf(path, sizeof(path), "%s%c.aftproject", directory, PATH_SEP);
    char *text = aft_read_all_file(path);
    bool result = false;
    if (text) {
        char *start = text;
        while (isspace((unsigned char)*start)) start++;
        result = *start == '{';
    }
    free(text);
    return result;
}

bool aft_config_persist_manifest(const char *directory,
                                 const ProjectConfig *config,
                                 const char *format) {
    bool json = (format && _stricmp(format, "json") == 0) ||
                (!format && aft_config_manifest_is_json(directory));
    char path[1200];
    snprintf(path, sizeof(path), "%s%c.aftproject", directory, PATH_SEP);
    FILE *file = fopen(path, "w");
    if (!file) return false;
    if (json) {
        fputs("{\n  \"target\": \"", file);
        fputs(config->cpp_output ? "cpp" : "c", file);
        fputs("\",\n  \"dialect\": \"", file);
        aft_print_json_escaped(file, aft_language_name(config->dialect));
        fputs("\",\n  \"compiler\": \"", file);
        aft_print_json_escaped(file, config->compiler);
        fputs("\",\n  \"output\": \"", file);
        aft_print_json_escaped(file, config->output);
        fputs("\"", file);
        if (config->copy_paths[0]) {
            if (config->copy_paths[0] == '[')
                fprintf(file, ",\n  \"copy_paths\": %s", config->copy_paths);
            else {
                fputs(",\n  \"copy_paths\": \"", file);
                aft_print_json_escaped(file, config->copy_paths);
                fputs("\"", file);
            }
        }
        fputs("\n}\n", file);
    } else {
        fprintf(file, "# AFT project configuration\n"
                      "target = \"%s\"\n"
                      "dialect = \"%s\"\n"
                      "compiler = \"%s\"\n"
                      "output = \"%s\"\n%s%s\n",
                config->cpp_output ? "cpp" : "c",
                aft_language_name(config->dialect), config->compiler,
                config->output,
                config->copy_paths[0] ? "copy_paths = " : "",
                config->copy_paths);
    }
    fclose(file);
    return true;
}
