#include "aft_linux_internal.h"

int display_width(const char *text, int bytes) {
    int columns = 0;
    for (int i = 0; i < bytes; i++)
        if ((unsigned char)text[i] < 0x80 ||
            ((unsigned char)text[i] & 0xc0) == 0xc0)
            columns++;
    return columns;
}

void print_line(const Buffer *buffer, int row, int field_width,
                       int bracket_col) {
    const char *line = buffer->lines[row];
    int sr = 0, sc = 0, er = 0, ec = 0;
    bool selected = buffer->editor.selecting;
    if (selected) selection_bounds(buffer, &sr, &sc, &er, &ec);
    int columns = 0;
    int visual = 0;
    for (const unsigned char *p = (const unsigned char *)line; *p; p++) {
        size_t byte = (size_t)(p - (const unsigned char *)line);
        if (visual < buffer->editor.horizontal_scroll) {
            if ((unsigned char)*p < 0x80 || (*p & 0xc0) == 0xc0) visual++;
            if (visual >= buffer->editor.horizontal_scroll) {
                while (p[1] && (p[1] & 0xc0) == 0x80) p++;
            }
            continue;
        }
        if (columns >= field_width) break;
        bool at_bracket = (int)byte == bracket_col;
        bool in_selection = selected &&
            ((row > sr || (row == sr && (int)byte >= sc)) &&
             (row < er || (row == er && (int)byte < ec)));
        if (at_bracket || in_selection)
            printf(at_bracket ? "\033[43;30m" : "\033[7m");
        putchar(*p);
        if ((unsigned char)*p < 0x80 || (*p & 0xc0) == 0xc0) {
            columns++;
            visual++;
        }
        if (at_bracket || in_selection) printf("\033[0m");
    }
    while (columns++ < field_width) putchar(' ');
}


bool prompt(const char *label, char *value, size_t capacity) {
    value[0] = '\0';
    size_t length = 0;
    while (true) {
        printf("\033[%d;1H\033[44;37m%-*s\033[0m", height, width, "");
        printf("\033[%d;1H\033[44;37m%s%s\033[?25h\033[0m",
               height, label, value);
        fflush(stdout);
        int c = getchar();
        if (c == '\n' || c == '\r') {
            printf("\033[?25l");
            return length > 0;
        }
        if (c == 27) {
            printf("\033[?25l");
            return false;
        }
        if ((c == 127 || c == 8) && length) {
            while (length && ((unsigned char)value[length - 1] & 0xc0) == 0x80)
                length--;
            if (length) length--;
            value[length] = '\0';
        } else if (c >= 32 && length + 1 < capacity) {
            value[length++] = (char)c;
            value[length] = '\0';
        }
    }
}


bool bracket_pair(char c, char *peer, int *direction) {
    switch (c) {
        case '(': *peer = ')'; *direction = 1; return true;
        case '[': *peer = ']'; *direction = 1; return true;
        case '{': *peer = '}'; *direction = 1; return true;
        case ')': *peer = '('; *direction = -1; return true;
        case ']': *peer = '['; *direction = -1; return true;
        case '}': *peer = '{'; *direction = -1; return true;
        default: return false;
    }
}

int matching_bracket(const Buffer *buffer) {
    int row = buffer->editor.row;
    int col = buffer->editor.col;
    if (col >= (int)strlen(buffer->lines[row]) && col) col--;
    char here = buffer->lines[row][col];
    char peer;
    int direction;
    if (!bracket_pair(here, &peer, &direction)) return -1;
    int depth = 0;
    while (row >= 0 && row < buffer->count) {
        const char *line = buffer->lines[row];
        int length = (int)strlen(line);
        while (col >= 0 && col < length) {
            if (line[col] == here) depth++;
            else if (line[col] == peer && --depth == 0) return row * 100000 + col;
            col += direction;
        }
        row += direction;
        if (direction > 0 && row < buffer->count) col = 0;
        else if (row >= 0) col = (int)strlen(buffer->lines[row]) - 1;
    }
    return -1;
}

void draw_diagnostics(void) {
    char heading[128];
    snprintf(heading, sizeof(heading),
             " DIAGNOSTICS  Errors: %d  Warnings: %d  (Enter jump, Esc close)",
             diagnostics.errors, diagnostics.warnings);
    printf("\033[44;1;37m%-*.*s\033[0m\n", width, width, heading);
    int first = diagnostic_index - (height - 7) / 2;
    if (first < 0) first = 0;
    for (int row = 0; row < height - 6; row++) {
        int index = first + row;
        if (diagnostics.count == 0 && row == 0) {
            printf(" %-*.*s\n", width - 1, width - 1,
                   "No diagnostics.");
            continue;
        }
        if (index < diagnostics.count) {
            AftDiagnostic *item = &diagnostics.items[index];
            const char *style = index == diagnostic_index ? "\033[44;1;37m" :
                                item->level == AFT_DIAG_ERROR ? "\033[31m" :
                                "\033[33m";
            char line[700];
            snprintf(line, sizeof(line), " %s line %d col %d: %s",
                     item->level == AFT_DIAG_ERROR ? "ERROR" : "WARN",
                     item->source_line, item->source_column, item->message);
            printf("%s%-*.*s\033[0m\n", style, width, width, line);
        } else {
            printf("%-*s\n", width, "");
        }
    }
}

void draw_help(void) {
    const char *lines[] = {
        " AFT HELP", "",
        " Ctrl+N/O/S New/Open/Save      F4 Transpile  F5 C/C++  F6 Validate",
        " F7 Diagnostics  F8 Report     F9 Target-to-source map",
        " Ctrl+P Open project           Ctrl+PgUp/PgDn project file",
        " Ctrl+F Find  F2 Find next     Ctrl+R Replace all",
        " Ctrl+C/X/V Copy/Cut/Paste     Shift+arrows selection (terminal)",
        " Mouse: click/drag select, drag pane divider to resize",
        " Tab indents 4 spaces          F3 switches pane",
        " Ctrl+Z/Y Undo/Redo            Esc closes view",
        " UTF-8 cursor movement is byte-safe; files are normalized to LF.",
        " Autosaves recovery after 15 seconds; recents persist across sessions."
    };
    for (size_t i = 0; i < sizeof(lines) / sizeof(lines[0]); i++)
        printf("%-*.*s\n", width, width, lines[i]);
}

void draw(void) {
    terminal_size();
    printf("\033[?2026h\033[?25l\033[H");
    printf("\033[44;1;37m%-*.*s\033[0m\n", width, width,
           " AFT - Automated Format Translator | Linux TUI");
    {
        static const char *const titles[5] = {"File", "Edit", "Project", "Build", "Help"};
        int used = 1;
        printf("\033[100;1;37m ");
        for (int i = 0; i < 5; i++) {
            if (menu && menu_column == i)
                printf("\033[44;1;37m%s\033[100;1;37m  ", titles[i]);
            else
                printf("%s  ", titles[i]);
            used += (int)strlen(titles[i]) + 2;
        }
        const char *hint = "| F10 Menu  | mouse/OSC52";
        int hint_len = (int)strlen(hint);
        if (used + hint_len < width) {
            printf("%s%*s\033[0m\n", hint, width - used - hint_len, "");
        } else {
            printf("%*s\033[0m\n", width > used ? width - used : 0, "");
        }
    }
    int tabs_width = 0;
    for (int i = 0; i < recent_count && i < 5; i++) {
        const char *name = strrchr(recent_files[i], '/');
        name = name ? name + 1 : recent_files[i];
        char tab[160];
        int amount = snprintf(tab, sizeof(tab), " %s ", name);
        if (tabs_width + amount > width) break;
        printf("%s%s\033[0m", strcmp(recent_files[i], source.path) == 0 ?
               "\033[44;37m" : "\033[100;37m", tab);
        tabs_width += amount;
    }
    if (tabs_width < width) printf("%-*s", width - tabs_width, "");
    putchar('\n');
    if (help || show_about) {
        if (help) draw_help();
        else
            printf("\n AFT 28.3.3\n Linux editor frontend\n"
                   " Copyright 2003-2026 Roberto J Dohnert\n");
    } else if (show_diagnostics) {
        draw_diagnostics();
    } else {
        int split = width * divider / 100;
        if (split < 25) split = 25;
        if (split > width - 25) split = width - 25;
        int left = split - 1;
        int right = width - split;
        char header[1100];
        snprintf(header, sizeof(header), " SOURCE%s: %.900s",
                 active == 0 ? " *" : "", source.path[0] ? source.path : "untitled");
        printf("\033[%s;37m%-*.*s\033[0m|", active == 0 ? "44" : "100",
               left, left, header);
        snprintf(header, sizeof(header), " TARGET%s: %.900s",
                 active == 1 ? " *" : "", target.path);
        printf("\033[%s;37m%-*.*s\033[0m\n", active == 1 ? "44" : "100",
               right, right, header);
        int rows = height - 6;
        for (int row = 0; row < rows; row++) {
            Buffer *buffers[2] = {&source, &target};
            int fields[2] = {left, right};
            for (int pane = 0; pane < 2; pane++) {
                Buffer *buffer = buffers[pane];
                int field = fields[pane] - 4;
                int index = buffer->editor.scroll + row;
                if (index < buffer->count) {
                    printf("\033[90m%3d \033[0m", index + 1);
                    int cursor_columns = display_width(
                        buffer->lines[buffer->editor.row],
                        buffer->editor.col);
                    if (cursor_columns <
                        buffer->editor.horizontal_scroll)
                        buffer->editor.horizontal_scroll = cursor_columns;
                    else if (cursor_columns - buffer->editor.horizontal_scroll
                             >= field)
                        buffer->editor.horizontal_scroll =
                            cursor_columns - field + 1;
                    int match = matching_bracket(buffer);
                    int bracket_col = match >= 0 && match / 100000 == index ?
                                      match % 100000 : -1;
                    print_line(buffer, index, field, bracket_col);
                } else {
                    printf("\033[90m~\033[0m%*s", field + 3, "");
                }
                if (pane == 0) putchar('|');
            }
            putchar('\n');
        }
    }
    Buffer *current = active == 0 ? &source : &target;
    char bar[1024];
    snprintf(bar, sizeof(bar), " %.700s%s | %s | Ln %d Col %d | %.250s",
             current->path[0] ? current->path : "untitled",
             current->dirty ? "*" : "", language_name(current->language),
             current->editor.row + 1, current->editor.col + 1, status);
    printf("\033[%d;1H\033[47;30m%-*.*s\033[0m", height, width, width, bar);

    if (menu) {
        const char *items[][5] = {
            {"New", "Open", "Save", "Project", "Exit"},
            {"Undo", "Redo", "Find", "Replace", ""},
            {"Transpile", "C/C++", "Validate", "Report", ""},
            {"Diagnostics", "Map source", "Previous file", "Next file", ""},
            {"Help", "About", "", "", ""}
        };
        static const int menu_x[5] = {2, 8, 14, 23, 30};
        int item_count = menu_column == 0 ? 5 : 4;
        int x = menu_x[menu_column];
        if (x + 15 > width && width > 15) x = width - 15;
        for (int i = 0; i < item_count; i++)
            printf("\033[%d;%dH%s %-14.14s\033[0m", 3 + i, x,
                   menu_item == i ? "\033[44;1;37m" : "\033[47;30m",
                   items[menu_column][i]);
    }
    if (!help && !show_about && !show_diagnostics) {
        int pane_offset = active == 0 ? 5 :
                          width * divider / 100 + 5;
        int screen_row = 5 + current->editor.row - current->editor.scroll;
        int screen_col = pane_offset +
                         display_width(current->lines[current->editor.row],
                                       current->editor.col) -
                         current->editor.horizontal_scroll;
        printf("\033[%d;%dH\033[?25h", screen_row, screen_col);
    } else {
        printf("\033[?25l");
    }
    printf("\033[?2026l");
    fflush(stdout);
}

