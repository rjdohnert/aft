#define _CRT_SECURE_NO_WARNINGS
#include "aft_win_internal.h"

bool confirm_prompt(const char *message) {
    fill_bar(screen_height - 1, message,
             BACKGROUND_BLUE | FOREGROUND_RED | FOREGROUND_GREEN |
             FOREGROUND_BLUE | FOREGROUND_INTENSITY);
    COORD size = {(SHORT)screen_width, (SHORT)screen_height};
    COORD origin = {0, 0};
    SMALL_RECT area = {0, 0, (SHORT)(screen_width - 1),
                       (SHORT)(screen_height - 1)};
    WriteConsoleOutputA(console_out, frame, size, origin, &area);
    for (;;) {
        INPUT_RECORD input;
        DWORD count;
        if (!ReadConsoleInput(console_in, &input, 1, &count)) return false;
        if (input.EventType != KEY_EVENT || !input.Event.KeyEvent.bKeyDown) continue;
        WORD key = input.Event.KeyEvent.wVirtualKeyCode;
        if (key == 'Y') return true;
        if (key == 'N' || key == VK_ESCAPE) return false;
    }
}

bool save_changes_if_needed(Buffer *buffer) {
    if (!buffer->dirty) return true;
    if (!confirm_prompt(" Unsaved changes. Save before continuing? [Y/N]")) return true;
    if (!buffer->filename[0] || strncmp(buffer->filename, "untitled", 8) == 0) {
        char path[MAX_PATH];
        if (!path_prompt(" Save as: ", path, sizeof(path))) return false;
        return save_file(buffer, path);
    }
    return save_file(buffer, buffer->filename);
}

bool path_prompt(const char *label, char *path, size_t path_size) {
    path[0] = '\0';
    size_t length = 0;
    CONSOLE_CURSOR_INFO cursor = {100, TRUE};
    SetConsoleCursorInfo(console_out, &cursor);

    while (true) {
        fill_bar(screen_height - 1, "", BACKGROUND_BLUE | FOREGROUND_RED |
                 FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY);
        put_text(0, screen_height - 1, label, screen_width,
                 BACKGROUND_BLUE | FOREGROUND_RED | FOREGROUND_GREEN |
                 FOREGROUND_BLUE | FOREGROUND_INTENSITY);
        int start = (int)strlen(label);
        put_text(start, screen_height - 1, path,
                 screen_width - start, BACKGROUND_BLUE |
                 FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE |
                 FOREGROUND_INTENSITY);
        COORD buffer_size = {(SHORT)screen_width, (SHORT)screen_height};
        COORD origin = {0, 0};
        SMALL_RECT area = {0, 0, (SHORT)(screen_width - 1),
                           (SHORT)(screen_height - 1)};
        WriteConsoleOutputA(console_out, frame, buffer_size, origin, &area);
        SetConsoleCursorPosition(console_out,
                                 (COORD){(SHORT)(start + length),
                                         (SHORT)(screen_height - 1)});

        INPUT_RECORD input;
        DWORD count;
        if (!ReadConsoleInput(console_in, &input, 1, &count)) return false;
        if (input.EventType != KEY_EVENT || !input.Event.KeyEvent.bKeyDown) continue;
        KEY_EVENT_RECORD key = input.Event.KeyEvent;
        if (key.wVirtualKeyCode == VK_ESCAPE) {
            cursor.bVisible = FALSE;
            SetConsoleCursorInfo(console_out, &cursor);
            return false;
        }

        if (key.wVirtualKeyCode == VK_RETURN) {
            cursor.bVisible = FALSE;
            SetConsoleCursorInfo(console_out, &cursor);
            return length > 0;
        }
        if (key.wVirtualKeyCode == VK_BACK && length > 0) {
            path[--length] = '\0';
            continue;
        }
        if (key.uChar.AsciiChar >= 32 && key.uChar.AsciiChar < 127 &&
            length + 1 < path_size) {
            path[length++] = key.uChar.AsciiChar;
            path[length] = '\0';
        }
    }
}

void move_cursor(WORD key, bool extend_selection) {
    Buffer *buffer = active_buffer();
    if (extend_selection && !buffer->selecting) {
        buffer->selection_row = buffer->row;
        buffer->selection_col = buffer->col;
        buffer->selecting = true;
    } else if (!extend_selection) {
        clear_selection(buffer);
    }
    switch (key) {
        case VK_LEFT:
            if (buffer->col > 0) buffer->col--;
            break;
        case VK_RIGHT:
            if (buffer->col < (int)strlen(buffer->lines[buffer->row])) buffer->col++;
            break;
        case VK_UP:
            if (buffer->row > 0) buffer->row--;
            break;
        case VK_DOWN:
            if (buffer->row + 1 < buffer->line_count) buffer->row++;
            break;
        case VK_HOME:
            buffer->col = 0;
            break;
        case VK_END:
            buffer->col = (int)strlen(buffer->lines[buffer->row]);
            break;
        case VK_PRIOR:
            buffer->row -= screen_height - 4;
            if (buffer->row < 0) buffer->row = 0;
            break;
        case VK_NEXT:
            buffer->row += screen_height - 4;
            if (buffer->row >= buffer->line_count) buffer->row = buffer->line_count - 1;
            break;
        default:
            break;
    }
}

bool scroll_with_mouse(const MOUSE_EVENT_RECORD *mouse) {
    if (!(mouse->dwEventFlags & MOUSE_WHEELED)) return false;

    int divider = screen_width / 2;
    if (mouse->dwMousePosition.X < divider) active_pane = 0;
    else active_pane = 1;

    SHORT delta = (SHORT)HIWORD(mouse->dwButtonState);
    int steps = delta > 0 ? 3 : -3;
    Buffer *buffer = active_buffer();
    int next = buffer->scroll_row - steps;
    int max_scroll = buffer->line_count - (screen_height - 4);
    if (max_scroll < 0) max_scroll = 0;
    if (next < 0) next = 0;
    if (next > max_scroll) next = max_scroll;
    buffer->scroll_row = next;
    buffer->row = buffer->scroll_row;
    return true;
}
