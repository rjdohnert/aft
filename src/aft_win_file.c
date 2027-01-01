#define _CRT_SECURE_NO_WARNINGS
#include "aft_win_internal.h"

LangType language_from_filename(const char *path) {
    const char *extension = strrchr(path, '.');
    if (!extension) return LANG_PASCAL;
    if (_stricmp(extension, ".f") == 0 || _stricmp(extension, ".for") == 0 ||
        _stricmp(extension, ".f90") == 0) return LANG_FORTRAN;
    if (_stricmp(extension, ".pas") == 0) return LANG_PASCAL;
    if (_stricmp(extension, ".bas") == 0) return LANG_BASIC;
    if (_stricmp(extension, ".cbl") == 0 || _stricmp(extension, ".cob") == 0) return LANG_COBOL;
    if (_stricmp(extension, ".c") == 0) return LANG_C;
    if (_stricmp(extension, ".cpp") == 0) return LANG_CPP;
    return LANG_PASCAL;
}

char *read_dynamic_line(FILE *file) {
    size_t capacity = INITIAL_TEXT_CAPACITY;
    size_t length = 0;
    char *line = malloc(capacity);
    if (!line) return NULL;
    int c;
    while ((c = fgetc(file)) != EOF && c != '\n') {
        if (c == '\r') continue;
        if (length + 1 >= capacity) {
            char *larger = realloc(line, capacity *= 2);
            if (!larger) {
                free(line);
                return NULL;
            }
            line = larger;
        }
        line[length++] = (char)c;
    }
    if (c == EOF && length == 0) {
        free(line);
        return NULL;
    }
    line[length] = '\0';
    return line;
}

bool load_file(const char *path, Buffer *buffer) {
    FILE *file = fopen(path, "r");
    if (!file) {
        snprintf(status, sizeof(status), "Cannot open: %s", path);
        return false;
    }

    reset_buffer(buffer);
    free(buffer->lines[0]); buffer->lines[0] = NULL;
    buffer->line_count = 0;
    char *line;
    while ((line = read_dynamic_line(file)) != NULL) {
        append_line(buffer, line);
        free(line);
    }
    fclose(file);
    if (buffer->line_count == 0) append_line(buffer, "");
    strncpy(buffer->filename, path, MAX_PATH - 1);
    buffer->filename[MAX_PATH - 1] = '\0';
    buffer->lang = language_from_filename(path);
    buffer->dirty = false;
    snprintf(status, sizeof(status), "Opened %d lines from %s",
             buffer->line_count, path);
    return true;
}

bool save_file(Buffer *buffer, const char *path) {
    char temp_path[MAX_PATH];
    int temp_len = snprintf(temp_path, sizeof(temp_path), "%s.aft-tmp", path);
    if (temp_len < 0 || (size_t)temp_len >= sizeof(temp_path)) {
        snprintf(status, sizeof(status), "Path too long to save: %s", path);
        return false;
    }
    FILE *file = fopen(temp_path, "w");
    if (!file) {
        snprintf(status, sizeof(status), "Cannot save: %s", path);
        return false;
    }
    for (int i = 0; i < buffer->line_count; i++) {
        fprintf(file, "%s\n", buffer->lines[i]);
    }
    fclose(file);
    if (!MoveFileExA(temp_path, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileA(temp_path);
        snprintf(status, sizeof(status), "Cannot replace: %s", path);
        return false;
    }
    strncpy(buffer->filename, path, MAX_PATH - 1);
    buffer->filename[MAX_PATH - 1] = '\0';
    buffer->lang = language_from_filename(path);
    buffer->dirty = false;
    snprintf(status, sizeof(status), "Saved %d lines to %s",
             buffer->line_count, path);
    return true;
}
