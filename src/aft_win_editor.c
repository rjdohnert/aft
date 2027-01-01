#define _CRT_SECURE_NO_WARNINGS
#include "aft_win_internal.h"

Buffer *active_buffer(void) {
    return active_pane == 0 ? &source : &target;
}

void reset_buffer(Buffer *buffer) {
    if (buffer->lines) {
        for (int i = 0; i < buffer->line_count; i++) free(buffer->lines[i]);
        free(buffer->lines);
    }
    memset(buffer, 0, sizeof(*buffer));
    buffer->line_capacity = INITIAL_LINE_CAPACITY;
    buffer->lines = calloc((size_t)buffer->line_capacity, sizeof(char *));
    buffer->lines[0] = calloc(INITIAL_TEXT_CAPACITY, 1);
    buffer->line_count = 1;
    buffer->lang = LANG_PASCAL;
    buffer->selection_row = -1;
    buffer->selection_col = -1;
}

void free_buffer(Buffer *buffer) {
    if (!buffer->lines) return;
    for (int i = 0; i < buffer->line_count; i++) free(buffer->lines[i]);
    free(buffer->lines);
    buffer->lines = NULL;
    buffer->line_count = 0;
    buffer->line_capacity = 0;
}

void free_history(History *history) {
    for (int i = 0; i < history->count; i++) free_snapshot(&history->entries[i]);
    history->count = 0;
    history->position = 0;
}

bool reserve_lines(Buffer *buffer, int required) {
    if (required <= buffer->line_capacity) return true;
    int capacity = buffer->line_capacity > 0 ? buffer->line_capacity : INITIAL_LINE_CAPACITY;
    while (capacity < required) capacity *= 2;
    char **lines = realloc(buffer->lines, (size_t)capacity * sizeof(char *));
    if (!lines) return false;
    memset(lines + buffer->line_capacity, 0,
           (size_t)(capacity - buffer->line_capacity) * sizeof(char *));
    buffer->lines = lines;
    buffer->line_capacity = capacity;
    return true;
}

bool reserve_text(char **line, size_t required) {
    size_t capacity = *line ? strlen(*line) + 1 : 0;
    if (capacity >= required) return true;
    capacity = capacity > 0 ? capacity : INITIAL_TEXT_CAPACITY;
    while (capacity < required) capacity *= 2;
    char *text = realloc(*line, capacity);
    if (!text) return false;
    if (!*line) text[0] = '\0';
    *line = text;
    return true;
}

bool set_line(Buffer *buffer, int row, const char *text) {
    if (row < 0 || !reserve_lines(buffer, row + 1)) return false;
    size_t length = strlen(text);
    if (!reserve_text(&buffer->lines[row], length + 1)) return false;
    memcpy(buffer->lines[row], text, length + 1);
    if (row >= buffer->line_count) buffer->line_count = row + 1;
    return true;
}

bool append_line(Buffer *buffer, const char *text) {
    return set_line(buffer, buffer->line_count, text);
}

bool insert_line(Buffer *buffer, int row, const char *text) {
    if (!reserve_lines(buffer, buffer->line_count + 1)) return false;
    memmove(&buffer->lines[row + 1], &buffer->lines[row],
            (size_t)(buffer->line_count - row) * sizeof(char *));
    buffer->lines[row] = NULL;
    buffer->line_count++;
    return set_line(buffer, row, text);
}

void remove_line(Buffer *buffer, int row) {
    if (row < 0 || row >= buffer->line_count) return;
    free(buffer->lines[row]);
    memmove(&buffer->lines[row], &buffer->lines[row + 1],
            (size_t)(buffer->line_count - row - 1) * sizeof(char *));
    buffer->line_count--;
    buffer->lines[buffer->line_count] = NULL;
    if (buffer->line_count == 0) {
        buffer->line_count = 1;
        buffer->lines[0] = calloc(INITIAL_TEXT_CAPACITY, 1);
    }
}

void clear_selection(Buffer *buffer) {
    buffer->selecting = false;
    buffer->selection_row = -1;
    buffer->selection_col = -1;
}

void selection_bounds(const Buffer *buffer,
                             int *start_row, int *start_col,
                             int *end_row, int *end_col) {
    int anchor_row = buffer->selection_row;
    int anchor_col = buffer->selection_col;
    if (buffer->row < anchor_row ||
        (buffer->row == anchor_row && buffer->col < anchor_col)) {
        *start_row = buffer->row;
        *start_col = buffer->col;
        *end_row = anchor_row;
        *end_col = anchor_col;
    } else {
        *start_row = anchor_row;
        *start_col = anchor_col;
        *end_row = buffer->row;
        *end_col = buffer->col;
    }
}

void delete_selection(Buffer *buffer) {
    if (!buffer->selecting || buffer->selection_row < 0) return;
    int start_row, start_col, end_row, end_col;
    selection_bounds(buffer, &start_row, &start_col, &end_row, &end_col);
    char *first = buffer->lines[start_row];
    char *last = buffer->lines[end_row];
    size_t prefix = (size_t)start_col;
    size_t suffix = (size_t)end_col;
    if (!reserve_text(&first,
                      strlen(first) + strlen(last) - suffix + 1)) return;
    memmove(first + prefix, last + suffix, strlen(last + suffix) + 1);
    if (end_row > start_row) {
        for (int r = start_row + 1; r <= end_row; r++) remove_line(buffer, start_row + 1);
    }
    buffer->row = start_row;
    buffer->col = start_col;
    buffer->dirty = true;
    clear_selection(buffer);
}

bool copy_selection_to_clipboard(const Buffer *buffer) {
    char *text = NULL;
    size_t cap = 0;
    if (buffer->selecting && buffer->selection_row >= 0) {
        int sr, sc, er, ec;
        selection_bounds(buffer, &sr, &sc, &er, &ec);
        for (int r = sr; r <= er; r++) cap += strlen(buffer->lines[r]) + 3;
        text = malloc(cap + 1);
        if (!text) return false;
        text[0] = '\0';
        for (int r = sr; r <= er; r++) {
            int b = (r == sr) ? sc : 0;
            int e = (r == er) ? ec : (int)strlen(buffer->lines[r]);
            if (e > b) strncat(text, buffer->lines[r] + b, (size_t)(e - b));
            if (r < er) strcat(text, "\r\n");
        }
    } else {
        const char *line = buffer->lines[buffer->row];
        text = malloc(strlen(line) + 3);
        if (!text) return false;
        strcpy(text, line);
    }
    if (!OpenClipboard(NULL)) {
        free(text);
        return false;
    }
    EmptyClipboard();
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, strlen(text) + 1);
    if (mem) {
        char *dst = (char *)GlobalLock(mem);
        if (dst) {
            strcpy(dst, text);
            GlobalUnlock(mem);
        }
        SetClipboardData(CF_TEXT, mem);
    }
    CloseClipboard();
    free(text);
    return mem != NULL;
}

void paste_from_clipboard(Buffer *buffer) {
    if (!OpenClipboard(NULL)) return;
    HANDLE data = GetClipboardData(CF_TEXT);
    if (data) {
        const char *src = (const char *)GlobalLock(data);
        if (src) {
            if (buffer->selecting) delete_selection(buffer);
            remember_buffer(buffer);
            for (const char *p = src; *p; p++) {
                if (*p == '\r') continue;
                if (*p == '\n') {
                    if (buffer->line_count < INT_MAX) {
                        char *rem = _strdup(buffer->lines[buffer->row] + buffer->col);
                        if (!rem) continue;
                        buffer->lines[buffer->row][buffer->col] = '\0';
                        insert_line(buffer, buffer->row + 1, rem);
                        free(rem);
                        buffer->row++;
                        buffer->col = 0;
                        buffer->dirty = true;
                    }
                } else if (*p >= 32 && *p < 127) {
                    char *line = buffer->lines[buffer->row];
                    int len = (int)strlen(line);
                    if (reserve_text(&buffer->lines[buffer->row],
                                     (size_t)len + 2)) {
                        memmove(line + buffer->col + 1, line + buffer->col,
                                (size_t)(len - buffer->col + 1));
                        line[buffer->col++] = *p;
                        buffer->dirty = true;
                    }
                }
            }
            GlobalUnlock(data);
        }
    }
    CloseClipboard();
}

History *history_for(Buffer *buffer) {
    return buffer == &source ? &source_history : &target_history;
}

void free_snapshot(BufferSnapshot *snapshot) {
    if (!snapshot->lines) return;
    for (int i = 0; i < snapshot->line_count; i++) free(snapshot->lines[i]);
    free(snapshot->lines);
    snapshot->lines = NULL;
    snapshot->line_count = 0;
}

void capture_buffer(const Buffer *buffer, BufferSnapshot *snapshot) {
    free_snapshot(snapshot);
    snapshot->line_count = buffer->line_count;
    snapshot->lines = calloc((size_t)(buffer->line_count > 0 ? buffer->line_count : 1), sizeof(char *));
    if (snapshot->lines) {
        for (int i = 0; i < buffer->line_count; i++) {
            size_t len = strlen(buffer->lines[i]);
            snapshot->lines[i] = malloc(len + 1);
            if (snapshot->lines[i]) memcpy(snapshot->lines[i], buffer->lines[i], len + 1);
        }
    }
    snapshot->row = buffer->row;
    snapshot->col = buffer->col;
    snapshot->dirty = buffer->dirty;
}

void restore_snapshot(Buffer *buffer, const BufferSnapshot *snapshot) {
    reset_buffer(buffer);
    if (snapshot->lines) {
        for (int i = 0; i < buffer->line_count; i++) {
            free(buffer->lines[i]);
            buffer->lines[i] = NULL;
        }
        buffer->line_count = 0;
        for (int i = 0; i < snapshot->line_count; i++)
            append_line(buffer, snapshot->lines[i] ? snapshot->lines[i] : "");
    }
    buffer->line_count = snapshot->line_count;
    buffer->row = snapshot->row;
    buffer->col = snapshot->col;
    buffer->dirty = snapshot->dirty;
    buffer->scroll_row = 0;
    buffer->scroll_col = 0;
}

void remember_buffer(Buffer *buffer) {
    History *history = history_for(buffer);
    while (history->count > history->position) {
        history->count--;
        free_snapshot(&history->entries[history->count]);
    }
    if (history->count >= HISTORY_LIMIT - 1) {
        free_snapshot(&history->entries[0]);
        memmove(&history->entries[0], &history->entries[1],
                (HISTORY_LIMIT - 1) * sizeof(history->entries[0]));
        history->count--;
        if (history->position > 0) history->position--;
    }
    capture_buffer(buffer, &history->entries[history->count++]);
    history->position = history->count;
}

bool undo_buffer(Buffer *buffer) {
    History *history = history_for(buffer);
    if (history->position == 0) return false;
    if (history->position == history->count) {
        capture_buffer(buffer, &history->entries[history->position]);
        history->count++;
    }
    restore_snapshot(buffer, &history->entries[--history->position]);
    return true;
}

bool redo_buffer(Buffer *buffer) {
    History *history = history_for(buffer);
    if (history->position + 1 >= history->count) return false;
    restore_snapshot(buffer, &history->entries[++history->position]);
    return true;
}

void insert_text(Buffer *buffer, char value) {
    if (buffer->selecting) delete_selection(buffer);
    remember_buffer(buffer);
    if (buffer->line_count == 0) reset_buffer(buffer);
    char **line_ptr = &buffer->lines[buffer->row];
    int length = (int)strlen(*line_ptr);
    if (!reserve_text(line_ptr, (size_t)length + 2)) return;
    char *line = *line_ptr;
    if (buffer->col > length) buffer->col = length;
    memmove(line + buffer->col + 1, line + buffer->col,
            (size_t)(length - buffer->col + 1));
    line[buffer->col++] = value;
    buffer->dirty = true;
}

void backspace(Buffer *buffer) {
    if (buffer->selecting) {
        delete_selection(buffer);
        return;
    }
    remember_buffer(buffer);
    char *line = buffer->lines[buffer->row];
    if (buffer->col > 0) {
        memmove(line + buffer->col - 1, line + buffer->col,
                strlen(line + buffer->col) + 1);
        buffer->col--;
        buffer->dirty = true;
    } else if (buffer->row > 0) {
        char *previous = buffer->lines[buffer->row - 1];
        int previous_length = (int)strlen(previous);
        if (!reserve_text(&buffer->lines[buffer->row - 1],
                          (size_t)previous_length + strlen(line) + 1)) return;
        previous = buffer->lines[buffer->row - 1];
        strcat(previous, line);
        remove_line(buffer, buffer->row);
        buffer->row--;
        buffer->col = previous_length;
        buffer->dirty = true;
    }
}

void delete_char(Buffer *buffer) {
    if (buffer->selecting) {
        delete_selection(buffer);
        return;
    }
    remember_buffer(buffer);
    char *line = buffer->lines[buffer->row];
    int length = (int)strlen(line);
    if (buffer->col < length) {
        memmove(line + buffer->col, line + buffer->col + 1,
                (size_t)(length - buffer->col));
        buffer->dirty = true;
    } else if (buffer->row + 1 < buffer->line_count) {
        char *next = buffer->lines[buffer->row + 1];
        if (!reserve_text(&buffer->lines[buffer->row],
                          (size_t)length + strlen(next) + 1)) return;
        line = buffer->lines[buffer->row];
        strcat(line, next);
        remove_line(buffer, buffer->row + 1);
        buffer->dirty = true;
    }
}

void split_line(Buffer *buffer) {
    if (buffer->selecting) delete_selection(buffer);
    remember_buffer(buffer);
    char *line = buffer->lines[buffer->row];
    char *remainder = _strdup(line + buffer->col);
    if (!remainder) return;
    line[buffer->col] = '\0';
    insert_line(buffer, buffer->row + 1, remainder);
    free(remainder);
    buffer->row++;
    buffer->col = 0;
    buffer->dirty = true;
}

void clamp_buffer(Buffer *buffer, int rows, int columns) {
    if (buffer->line_count < 1) reset_buffer(buffer);
    if (buffer->row >= buffer->line_count) buffer->row = buffer->line_count - 1;
    if (buffer->row < 0) buffer->row = 0;
    int length = (int)strlen(buffer->lines[buffer->row]);
    if (buffer->col > length) buffer->col = length;
    if (buffer->col < 0) buffer->col = 0;
    if (buffer->row < buffer->scroll_row) buffer->scroll_row = buffer->row;
    if (buffer->row >= buffer->scroll_row + rows)
        buffer->scroll_row = buffer->row - rows + 1;
    if (buffer->col < buffer->scroll_col) buffer->scroll_col = buffer->col;
    if (buffer->col >= buffer->scroll_col + columns)
        buffer->scroll_col = buffer->col - columns + 1;
}

bool find_text(Buffer *buffer, const char *query, bool advance) {
    if (!query[0]) return false;
    int row = buffer->row;
    int start = advance ? buffer->col + 1 : buffer->col;
    for (int inspected = 0; inspected < buffer->line_count; inspected++) {
        char *line = buffer->lines[row % buffer->line_count];
        int offset = row == buffer->row ? start : 0;
        if (offset > (int)strlen(line)) offset = (int)strlen(line);
        char *match = strstr(line + offset, query);
        if (match) {
            buffer->row = row % buffer->line_count;
            buffer->col = (int)(match - line);
            snprintf(status, sizeof(status), "Found '%s' at line %d.",
                     query, buffer->row + 1);
            return true;
        }
        row++;
    }
    snprintf(status, sizeof(status), "Not found: %s", query);
    return false;
}

int replace_all(Buffer *buffer, const char *query,
                       const char *replacement) {
    if (!query[0]) return 0;
    int replaced = 0;
    size_t query_length = strlen(query);
    size_t replacement_length = strlen(replacement);
    remember_buffer(buffer);
    for (int row = 0; row < buffer->line_count; row++) {
        char *line = buffer->lines[row];
        char *match;
        while ((match = strstr(line, query)) != NULL) {
            size_t length = strlen(line);
            size_t match_offset = (size_t)(match - line);
            if (!reserve_text(&buffer->lines[row],
                              length - query_length + replacement_length + 1))
                return replaced;
            line = buffer->lines[row];
            match = line + match_offset;
            memmove(match + replacement_length, match + query_length,
                    length - match_offset - query_length + 1);
            memcpy(match, replacement, replacement_length);
            line = match + replacement_length;
            replaced++;
        }
    }
    if (replaced) buffer->dirty = true;
    return replaced;
}
