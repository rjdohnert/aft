#include "aft_linux_internal.h"

struct termios saved_terminal;
Buffer source;
Buffer target;
AftDiagnostics diagnostics;
AftTranslationMetadata metadata;
int active;
int divider = 50;
bool cpp_output = true;
bool running = true;
bool help;
bool show_about;
bool show_diagnostics;
bool menu;
int menu_column;
int menu_item;
int diagnostic_index;
char *clipboard;
char status[256] = "F1 Help | Ctrl+N New | Ctrl+O Open | Ctrl+S Save | F4 Transpile";
int width = 120;
int height = 30;
MouseEvent mouse_event;
bool resizing_divider;
char input_utf8[5];
size_t input_utf8_length;
time_t last_edit;
time_t last_autosave;
char project_path[1024];
char project_files[128][1024];
int project_count;
int project_index = -1;
char recent_files[8][1024];
int recent_count;

Language language_from_path(const char *path) {
    const char *extension = strrchr(path, '.');
    if (!extension) return LANG_PASCAL;
    if (strcasecmp(extension, ".bas") == 0) return LANG_BASIC;
    if (strcasecmp(extension, ".f") == 0 ||
        strcasecmp(extension, ".for") == 0 ||
        strcasecmp(extension, ".f90") == 0) return LANG_FORTRAN;
    if (strcasecmp(extension, ".cbl") == 0 ||
        strcasecmp(extension, ".cob") == 0) return LANG_COBOL;
    return LANG_PASCAL;
}

bool source_extension(const char *path) {
    const char *extension = strrchr(path, '.');
    if (!extension) return false;
    return strcasecmp(extension, ".pas") == 0 ||
           strcasecmp(extension, ".bas") == 0 ||
           strcasecmp(extension, ".f") == 0 ||
           strcasecmp(extension, ".for") == 0 ||
           strcasecmp(extension, ".f90") == 0 ||
           strcasecmp(extension, ".cbl") == 0 ||
           strcasecmp(extension, ".cob") == 0;
}

int compare_project_path(const void *left, const void *right) {
    return strcmp((const char *)left, (const char *)right);
}

const char *language_name(Language language) {
    switch (language) {
        case LANG_PASCAL: return "PASCAL";
        case LANG_BASIC: return "BASIC";
        case LANG_FORTRAN: return "FORTRAN";
        case LANG_COBOL: return "COBOL";
        case LANG_C: return "C";
        case LANG_CPP: return "C++";
    }
    return "UNKNOWN";
}

void config_path(char *path, size_t capacity, const char *name) {
    const char *home = getenv("HOME");
    if (home)
        snprintf(path, capacity, "%s/.aft%s", home, name);
    else
        snprintf(path, capacity, ".aft%s", name);
}

void free_lines(Buffer *buffer) {
    for (int i = 0; i < buffer->count; i++) free(buffer->lines[i]);
    free(buffer->lines);
}

void reset_buffer(Buffer *buffer) {
    aft_editor_state_free(&buffer->editor);
    free_lines(buffer);
    memset(buffer, 0, sizeof(*buffer));
    aft_editor_state_init(&buffer->editor);
    buffer->capacity = 64;
    buffer->lines = calloc((size_t)buffer->capacity, sizeof(char *));
    buffer->lines[0] = strdup("");
    buffer->count = 1;
}

bool reserve_lines(Buffer *buffer, int required) {
    if (required <= buffer->capacity) return true;
    int capacity = buffer->capacity ? buffer->capacity : 64;
    while (capacity < required) capacity *= 2;
    char **lines = realloc(buffer->lines, (size_t)capacity * sizeof(char *));
    if (!lines) return false;
    memset(lines + buffer->capacity, 0,
           (size_t)(capacity - buffer->capacity) * sizeof(char *));
    buffer->lines = lines;
    buffer->capacity = capacity;
    return true;
}

bool reserve_line(char **line, size_t required) {
    bool new_line = *line == NULL;
    size_t capacity = *line ? strlen(*line) + 1 : 1;
    if (*line && capacity >= required) return true;
    capacity = capacity < 256 ? 256 : capacity;
    while (capacity < required) capacity *= 2;
    char *replacement = realloc(*line, capacity);
    if (!replacement) return false;
    *line = replacement;
    if (new_line) (*line)[0] = '\0';
    return true;
}

bool append_line(Buffer *buffer, const char *text) {
    if (!reserve_lines(buffer, buffer->count + 1)) return false;
    buffer->lines[buffer->count] = strdup(text);
    if (!buffer->lines[buffer->count]) return false;
    buffer->count++;
    return true;
}

bool insert_line(Buffer *buffer, int row, const char *text) {
    if (row < 0 || row > buffer->count ||
        !reserve_lines(buffer, buffer->count + 1)) return false;
    char *copy = strdup(text);
    if (!copy) return false;
    memmove(&buffer->lines[row + 1], &buffer->lines[row],
            (size_t)(buffer->count - row) * sizeof(char *));
    buffer->lines[row] = copy;
    buffer->count++;
    return true;
}

void remove_line(Buffer *buffer, int row) {
    free(buffer->lines[row]);
    memmove(&buffer->lines[row], &buffer->lines[row + 1],
            (size_t)(buffer->count - row - 1) * sizeof(char *));
    buffer->count--;
}

void restore_terminal(void) {
    save_recovery();
    save_session();
    tcsetattr(STDIN_FILENO, TCSANOW, &saved_terminal);
    printf("\033[?1000l\033[?1006l\033[?2004l\033[0m\033[2J\033[H"
           "\033[?1049l\033[0m\033[2J\033[3J\033[H\033[?25h");
    fflush(stdout);
}

void signal_exit(int signal_number) {
    (void)signal_number;
    running = false;
}

void init_terminal(void) {
    tcgetattr(STDIN_FILENO, &saved_terminal);
    struct termios raw = saved_terminal;
    raw.c_lflag &= (tcflag_t)~(ECHO | ICANON | ISIG);
    raw.c_iflag &= (tcflag_t)~(IXON | ICRNL);
    raw.c_cc[VMIN] = 1;
    raw.c_cc[VTIME] = 0;
    tcsetattr(STDIN_FILENO, TCSANOW, &raw);
    signal(SIGINT, signal_exit);
    signal(SIGTERM, signal_exit);
    setvbuf(stdout, NULL, _IOFBF, 65536);
    printf("\033[?1049h\033[?1000h\033[?1006h\033[?2004h"
           "\033[2J\033[H\033[?25l");
    fflush(stdout);
}

void load_config(void) {
    char path[1200];
    config_path(path, sizeof(path), "config");
    FILE *file = fopen(path, "r");
    if (!file) return;
    char key[128], value[1200];
    while (fscanf(file, "%127[^=]=%1199[^\n]\n", key, value) == 2) {
        if (strcmp(key, "target") == 0) cpp_output = strcmp(value, "c") != 0;
        else if (strcmp(key, "divider") == 0) {
            divider = atoi(value);
            if (divider < 25) divider = 25;
            if (divider > 75) divider = 75;
        }
    }
    fclose(file);
}

void save_config(void) {
    char path[1200];
    config_path(path, sizeof(path), "config");
    FILE *file = fopen(path, "w");
    if (!file) return;
    fprintf(file, "target=%s\ndivider=%d\n", cpp_output ? "cpp" : "c",
            divider);
    fclose(file);
}

void add_recent(const char *path) {
    if (!path || !*path || strncmp(path, "untitled", 8) == 0) return;
    for (int i = 0; i < recent_count; i++) {
        if (strcmp(recent_files[i], path) == 0) {
            char first[1024];
            strcpy(first, recent_files[i]);
            memmove(&recent_files[i], &recent_files[i + 1],
                    (size_t)(recent_count - i - 1) * sizeof(recent_files[0]));
            memmove(&recent_files[1], &recent_files[0],
                    (size_t)(recent_count - 1) * sizeof(recent_files[0]));
            strcpy(recent_files[0], first);
            return;
        }
    }
    int count = recent_count < 8 ? recent_count : 7;
    memmove(&recent_files[1], &recent_files[0],
            (size_t)count * sizeof(recent_files[0]));
    strncpy(recent_files[0], path, sizeof(recent_files[0]) - 1);
    recent_files[0][sizeof(recent_files[0]) - 1] = '\0';
    if (recent_count < 8) recent_count++;
}

bool load_file(const char *path, Buffer *buffer, bool recovery) {
    FILE *file = fopen(path, "r");
    if (!file) {
        snprintf(status, sizeof(status), "Cannot open: %s", path);
        return false;
    }
    reset_buffer(buffer);
    buffer->count = 0;
    char *line = NULL;
    size_t capacity = 0;
    while (getline(&line, &capacity, file) >= 0) {
        size_t length = strlen(line);
        while (length && (line[length - 1] == '\n' ||
                          line[length - 1] == '\r'))
            line[--length] = '\0';
        if (!append_line(buffer, line)) {
            free(line);
            fclose(file);
            return false;
        }
    }
    free(line);
    fclose(file);
    if (!buffer->count) append_line(buffer, "");
    strncpy(buffer->path, path, sizeof(buffer->path) - 1);
    buffer->path[sizeof(buffer->path) - 1] = '\0';
    buffer->language = language_from_path(path);
    buffer->dirty = recovery;
    if (!recovery) {
        add_recent(path);
        if (buffer == &source) clear_recovery();
    }
    snprintf(status, sizeof(status), recovery ? "Recovered unsaved work from %s" :
             "Opened %s", path);
    return true;
}

bool save_file(Buffer *buffer, const char *path, bool autosave) {
    char temporary[1152];
    snprintf(temporary, sizeof(temporary), "%s.tmp", path);
    FILE *file = fopen(temporary, "w");
    if (!file) {
        if (!autosave)
            snprintf(status, sizeof(status), "Cannot save: %s", path);
        return false;
    }
    for (int i = 0; i < buffer->count; i++)
        fprintf(file, "%s\n", buffer->lines[i]);
    bool ok = fclose(file) == 0 && rename(temporary, path) == 0;
    if (!ok) {
        unlink(temporary);
        if (!autosave)
            snprintf(status, sizeof(status), "Cannot replace: %s", path);
        return false;
    }
    if (!autosave) {
        strncpy(buffer->path, path, sizeof(buffer->path) - 1);
        buffer->path[sizeof(buffer->path) - 1] = '\0';
        buffer->dirty = false;
        add_recent(path);
        snprintf(status, sizeof(status), "Saved %s", path);
    }
    return true;
}

char *join_buffer(const Buffer *buffer) {
    size_t capacity = 1;
    for (int i = 0; i < buffer->count; i++)
        capacity += strlen(buffer->lines[i]) + 1;
    char *joined = malloc(capacity);
    if (!joined) return NULL;
    size_t used = 0;
    for (int i = 0; i < buffer->count; i++) {
        size_t length = strlen(buffer->lines[i]);
        memcpy(joined + used, buffer->lines[i], length);
        used += length;
        joined[used++] = '\n';
    }
    joined[used] = '\0';
    return joined;
}

void terminal_size(void) {
    struct winsize size;
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &size) == 0) {
        if (size.ws_col >= 60) width = size.ws_col;
        if (size.ws_row >= 14) height = size.ws_row;
    }
}


void mark_edit(Buffer *buffer) {
    buffer->dirty = true;
    last_edit = time(NULL);
}

bool remember(Buffer *buffer) {
    return aft_editor_remember(&buffer->editor, buffer->lines, buffer->count);
}

bool apply_snapshot(Buffer *buffer, AftEditorSnapshot *snapshot) {
    free_lines(buffer);
    buffer->lines = snapshot->lines;
    buffer->count = snapshot->count;
    buffer->capacity = snapshot->count + 1;
    buffer->editor.row = snapshot->row;
    buffer->editor.col = snapshot->col;
    memset(snapshot, 0, sizeof(*snapshot));
    aft_editor_clear_selection(&buffer->editor);
    mark_edit(buffer);
    return true;
}

bool undo(Buffer *buffer) {
    AftEditorSnapshot snapshot;
    if (!aft_editor_undo(&buffer->editor, buffer->lines, buffer->count,
                         &snapshot)) return false;
    return apply_snapshot(buffer, &snapshot);
}

bool redo(Buffer *buffer) {
    AftEditorSnapshot snapshot;
    if (!aft_editor_redo(&buffer->editor, buffer->lines, buffer->count,
                         &snapshot)) return false;
    return apply_snapshot(buffer, &snapshot);
}

bool insert_bytes(Buffer *buffer, const char *text, size_t bytes) {
    char **line_ptr = &buffer->lines[buffer->editor.row];
    size_t length = strlen(*line_ptr);
    size_t col = (size_t)buffer->editor.col;
    if (col > length || !reserve_line(line_ptr, length + bytes + 1))
        return false;
    memmove(*line_ptr + col + bytes, *line_ptr + col, length - col + 1);
    memcpy(*line_ptr + col, text, bytes);
    buffer->editor.col += (int)bytes;
    mark_edit(buffer);
    return true;
}

void selection_bounds(const Buffer *buffer, int *sr, int *sc,
                             int *er, int *ec) {
    aft_editor_selection_bounds(&buffer->editor, sr, sc, er, ec);
}

char *selected_text(const Buffer *buffer) {
    int sr = buffer->editor.row, sc = buffer->editor.col;
    int er = sr, ec = sc;
    if (buffer->editor.selecting)
        selection_bounds(buffer, &sr, &sc, &er, &ec);
    else
        ec = (int)strlen(buffer->lines[sr]);
    size_t size = 1;
    for (int row = sr; row <= er; row++)
        size += strlen(buffer->lines[row]) + 1;
    char *text = malloc(size);
    if (!text) return NULL;
    size_t used = 0;
    for (int row = sr; row <= er; row++) {
        int begin = row == sr ? sc : 0;
        int end = row == er ? ec : (int)strlen(buffer->lines[row]);
        size_t amount = (size_t)(end > begin ? end - begin : 0);
        memcpy(text + used, buffer->lines[row] + begin, amount);
        used += amount;
        if (row < er) text[used++] = '\n';
    }
    text[used] = '\0';
    return text;
}

bool delete_selection(Buffer *buffer) {
    if (!buffer->editor.selecting ||
        buffer->editor.anchor_row < 0) return false;
    int sr, sc, er, ec;
    selection_bounds(buffer, &sr, &sc, &er, &ec);
    char *first = buffer->lines[sr];
    char *last = buffer->lines[er];
    size_t prefix = (size_t)sc;
    size_t tail_length = strlen(last + ec);
    if (!reserve_line(&buffer->lines[sr], prefix + tail_length + 1))
        return false;
    first = buffer->lines[sr];
    if (sr == er) {
        memmove(first + sc, first + ec, strlen(first + ec) + 1);
    } else {
        last = buffer->lines[er];
        memmove(first + prefix, last + ec, tail_length + 1);
        for (int row = er; row > sr; row--) remove_line(buffer, row);
    }
    buffer->editor.row = sr;
    buffer->editor.col = sc;
    aft_editor_clear_selection(&buffer->editor);
    return true;
}

bool paste_text(Buffer *buffer, const char *text) {
    if (!text || !*text) return false;
    remember(buffer);
    delete_selection(buffer);
    size_t start = 0;
    size_t i = 0;
    while (true) {
        if (text[i] == '\r' || text[i] == '\n' || text[i] == '\0') {
            if (i > start) insert_bytes(buffer, text + start, i - start);
            if (!text[i]) break;
            char *remainder = strdup(
                buffer->lines[buffer->editor.row] + buffer->editor.col);
            if (!remainder) return false;
            buffer->lines[buffer->editor.row][buffer->editor.col] = '\0';
            insert_line(buffer, buffer->editor.row + 1, remainder);
            free(remainder);
            buffer->editor.row++;
            buffer->editor.col = 0;
            if (text[i] == '\r' && text[i + 1] == '\n') i++;
            start = i + 1;
        }
        i++;
    }
    mark_edit(buffer);
    return true;
}

void backspace(Buffer *buffer) {
    if (buffer->editor.selecting) {
        remember(buffer);
        delete_selection(buffer);
        mark_edit(buffer);
        return;
    }
    if (buffer->editor.col == 0 && buffer->editor.row > 0) {
        remember(buffer);
        int row = buffer->editor.row;
        int new_col = (int)strlen(buffer->lines[row - 1]);
        if (!reserve_line(&buffer->lines[row - 1],
                          (size_t)new_col + strlen(buffer->lines[row]) + 1))
            return;
        strcat(buffer->lines[row - 1], buffer->lines[row]);
        remove_line(buffer, row);
        buffer->editor.row--;
        buffer->editor.col = new_col;
        mark_edit(buffer);
    } else if (buffer->editor.col > 0) {
        remember(buffer);
        char *line = buffer->lines[buffer->editor.row];
        int from = buffer->editor.col - 1;
        while (from > 0 && ((unsigned char)line[from] & 0xc0) == 0x80)
            from--;
        memmove(line + from, line + buffer->editor.col,
                strlen(line + buffer->editor.col) + 1);
        buffer->editor.col = from;
        mark_edit(buffer);
    }
}

void split_line(Buffer *buffer) {
    remember(buffer);
    delete_selection(buffer);
    char *line = buffer->lines[buffer->editor.row];
    char *remainder = strdup(line + buffer->editor.col);
    if (!remainder) return;
    size_t indent = 0;
    while (line[indent] == ' ' || line[indent] == '\t') indent++;
    bool open_brace = buffer->editor.col > 0 &&
                      line[buffer->editor.col - 1] == '{';
    char *next = malloc(strlen(remainder) + indent + (open_brace ? 4u : 0u) + 1);
    if (!next) {
        free(remainder);
        return;
    }
    memset(next, ' ', indent + (open_brace ? 4u : 0u));
    next[indent + (open_brace ? 4u : 0u)] = '\0';
    strcat(next, remainder);
    line[buffer->editor.col] = '\0';
    insert_line(buffer, buffer->editor.row + 1, next);
    buffer->editor.row++;
    buffer->editor.col = (int)(indent + (open_brace ? 4u : 0u));
    free(next);
    free(remainder);
    mark_edit(buffer);
}

void copy_to_clipboard(const Buffer *buffer) {
    char *text = selected_text(buffer);
    if (!text) return;
    free(clipboard);
    clipboard = text;
    static const char alphabet[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t length = strlen(text);
    size_t encoded = (length + 2) / 3 * 4;
    char *base64 = malloc(encoded + 1);
    if (!base64) return;
    size_t out = 0;
    for (size_t i = 0; i < length; i += 3) {
        unsigned int value = (unsigned int)(unsigned char)text[i] << 16;
        if (i + 1 < length) value |= (unsigned int)(unsigned char)text[i + 1] << 8;
        if (i + 2 < length) value |= (unsigned char)text[i + 2];
        base64[out++] = alphabet[(value >> 18) & 63];
        base64[out++] = alphabet[(value >> 12) & 63];
        base64[out++] = i + 1 < length ? alphabet[(value >> 6) & 63] : '=';
        base64[out++] = i + 2 < length ? alphabet[value & 63] : '=';
    }
    base64[out] = '\0';
    printf("\033]52;c;%s\a", base64);
    free(base64);
}

bool find_text(Buffer *buffer, int direction) {
    if (aft_editor_find(&buffer->editor, buffer->lines, buffer->count,
                        direction)) {
        snprintf(status, sizeof(status), "Found at line %d.",
                 buffer->editor.row + 1);
        return true;
    }
    strcpy(status, "Search text not found.");
    return false;
}


void ensure_cursor(Buffer *buffer) {
    int rows = height - 6;
    if (buffer->editor.row < buffer->editor.scroll)
        buffer->editor.scroll = buffer->editor.row;
    if (buffer->editor.row >= buffer->editor.scroll + rows)
        buffer->editor.scroll = buffer->editor.row - rows + 1;
}


void new_file(void) {
    reset_buffer(&source);
    strcpy(source.path, "untitled.pas");
    source.language = LANG_PASCAL;
    source.dirty = true;
    active = 0;
    clear_recovery();
}

void replace_all(Buffer *buffer, const char *query,
                        const char *replacement) {
    if (!*query) return;
    remember(buffer);
    int changed = 0;
    size_t qlen = strlen(query), rlen = strlen(replacement);
    for (int row = 0; row < buffer->count; row++) {
        char *at;
        char *line = buffer->lines[row];
        while ((at = strstr(line, query)) != NULL) {
            size_t offset = (size_t)(at - line);
            size_t length = strlen(line);
            if (!reserve_line(&buffer->lines[row],
                              length - qlen + rlen + 1)) return;
            line = buffer->lines[row];
            at = line + offset;
            memmove(at + rlen, at + qlen, length - offset - qlen + 1);
            memcpy(at, replacement, rlen);
            line = at + rlen;
            changed++;
        }
    }
    if (changed) mark_edit(buffer);
    snprintf(status, sizeof(status), "Replaced %d occurrence%s.",
             changed, changed == 1 ? "" : "s");
}

