#define _CRT_SECURE_NO_WARNINGS
#include "aft_win_internal.h"

void update_screen_size(void) {
    CONSOLE_SCREEN_BUFFER_INFO info;
    if (!GetConsoleScreenBufferInfo(console_out, &info)) return;
    int width = info.srWindow.Right - info.srWindow.Left + 1;
    int height = info.srWindow.Bottom - info.srWindow.Top + 1;
    if (width > MAX_SCREEN_WIDTH) width = MAX_SCREEN_WIDTH;
    if (height > MAX_SCREEN_HEIGHT) height = MAX_SCREEN_HEIGHT;
    if (width >= 40) screen_width = width;
    if (height >= 12) screen_height = height;

    SMALL_RECT viewport = {
        0, 0, (SHORT)(screen_width - 1), (SHORT)(screen_height - 1)
    };
    SetConsoleWindowInfo(console_out, TRUE, &viewport);
    SetConsoleScreenBufferSize(
        console_out, (COORD){(SHORT)screen_width, (SHORT)screen_height});
    SetConsoleWindowInfo(console_out, TRUE, &viewport);
    SetConsoleCursorPosition(console_out, (COORD){0, 0});
}

void init_console(void) {
    console_in = GetStdHandle(STD_INPUT_HANDLE);
    console_out = GetStdHandle(STD_OUTPUT_HANDLE);
    GetConsoleMode(console_in, &original_input_mode);
    GetConsoleMode(console_out, &original_output_mode);
    GetConsoleScreenBufferInfo(console_out, &original_console_info);
    GetConsoleCursorInfo(console_out, &original_cursor_info);

    DWORD output_mode = 0;
    GetConsoleMode(console_out, &output_mode);
    SetConsoleMode(console_out, output_mode | ENABLE_PROCESSED_OUTPUT);

    DWORD input_mode = 0;
    GetConsoleMode(console_in, &input_mode);
    input_mode |= ENABLE_WINDOW_INPUT | ENABLE_MOUSE_INPUT | ENABLE_EXTENDED_FLAGS;
    input_mode &= ~ENABLE_QUICK_EDIT_MODE;
    SetConsoleMode(console_in, input_mode);

    CONSOLE_CURSOR_INFO cursor = {100, FALSE};
    SetConsoleCursorInfo(console_out, &cursor);
    update_screen_size();
}

void restore_console(void) {
    CONSOLE_SCREEN_BUFFER_INFO current;
    DWORD written = 0;
    COORD origin = {0, 0};
    if (GetConsoleScreenBufferInfo(console_out, &current)) {
        DWORD cells = (DWORD)current.dwSize.X * (DWORD)current.dwSize.Y;
        FillConsoleOutputCharacterA(
            console_out, ' ', cells, origin, &written);
        FillConsoleOutputAttribute(
            console_out, original_console_info.wAttributes, cells, origin, &written);
    }

    SMALL_RECT smallest = {0, 0, 1, 1};
    SetConsoleWindowInfo(console_out, TRUE, &smallest);
    SetConsoleScreenBufferSize(console_out, original_console_info.dwSize);
    SetConsoleWindowInfo(console_out, TRUE, &original_console_info.srWindow);

    DWORD orig_cells = (DWORD)original_console_info.dwSize.X *
                       (DWORD)original_console_info.dwSize.Y;
    FillConsoleOutputCharacterA(
        console_out, ' ', orig_cells, origin, &written);
    FillConsoleOutputAttribute(
        console_out, original_console_info.wAttributes, orig_cells, origin, &written);

    SetConsoleTextAttribute(console_out, original_console_info.wAttributes);
    SetConsoleCursorPosition(console_out, origin);
    SetConsoleCursorInfo(console_out, &original_cursor_info);
    SetConsoleMode(console_in, original_input_mode);
    SetConsoleMode(console_out, original_output_mode);
}

int frame_index(int x, int y) {
    return y * screen_width + x;
}

void clear_frame(WORD attributes) {
    for (int i = 0; i < screen_width * screen_height; i++) {
        frame[i].Char.AsciiChar = ' ';
        frame[i].Attributes = attributes;
    }
}

void put_char(int x, int y, char value, WORD attributes) {
    if (x < 0 || y < 0 || x >= screen_width || y >= screen_height) return;
    CHAR_INFO *cell = &frame[frame_index(x, y)];
    cell->Char.AsciiChar = value;
    cell->Attributes = attributes;
}

void put_text(int x, int y, const char *text, int width, WORD attributes) {
    for (int i = 0; i < width && text[i] != '\0'; i++) {
        put_char(x + i, y, text[i], attributes);
    }
}

void fill_bar(int y, const char *text, WORD attributes) {
    for (int x = 0; x < screen_width; x++) {
        put_char(x, y, x == 0 && text[0] == ' ' ? ' ' : ' ', attributes);
    }
    put_text(0, y, text, screen_width, attributes);
}

bool is_keyword(const char *word, LangType lang) {
    static const char *pascal_words[] = {
        "program", "unit", "uses", "type", "var", "const", "begin", "end",
        "integer", "real", "boolean", "char", "string", "array", "record",
        "set", "of", "file", "with", "writeln", "write", "readln", "read",
        "if", "then", "else", "case", "while", "repeat", "until", "for",
        "to", "downto", "do", "break", "continue", "exit", "procedure",
        "function", "forward", "in", "and", "or", "not", "div", "mod", NULL
    };
    static const char *basic[] = {
        "REM", "DIM", "REDIM", "PRESERVE", "SHARED", "AS", "TYPE", "DATA",
        "READ", "RESTORE", "PRINT", "USING", "INPUT", "LINE", "LET", "GOTO",
        "GOSUB", "RETURN", "IF", "THEN", "ELSE", "ELSEIF", "SELECT", "CASE",
        "FOR", "TO", "STEP", "NEXT", "DO", "LOOP", "WHILE", "WEND", "EXIT",
        "SUB", "FUNCTION", "CALL", "DECLARE", "OPEN", "CLOSE", "GET", "PUT",
        "SEEK", "LOCK", "UNLOCK", "ON", "ERROR", "RESUME", "END", NULL
    };
    static const char *fortran[] = {
        "PROGRAM", "MODULE", "CONTAINS", "USE", "IMPLICIT", "NONE", "INTEGER",
        "REAL", "DOUBLE", "PRECISION", "COMPLEX", "LOGICAL", "CHARACTER",
        "PARAMETER", "DATA", "TYPE", "ALLOCATABLE", "ALLOCATE", "DEALLOCATE",
        "INTENT", "IN", "OUT", "INOUT", "PRINT", "WRITE", "READ", "OPEN",
        "CLOSE", "FORMAT", "DO", "WHILE", "CONTINUE", "EXIT", "CYCLE", "IF",
        "THEN", "ELSE", "ELSEIF", "SELECT", "CASE", "GOTO", "STOP", "RETURN",
        "CALL", "SUBROUTINE", "FUNCTION", "RESULT", "END", NULL
    };
    static const char *cobol[] = {
        "IDENTIFICATION", "DIVISION", "PROGRAM-ID", "ENVIRONMENT", "DATA",
        "WORKING-STORAGE", "LINKAGE", "SECTION", "FILE", "FD", "PIC", "USAGE",
        "COMP", "COMP-1", "COMP-2", "COMP-3", "BINARY", "REDEFINES", "OCCURS",
        "DEPENDING", "PROCEDURE", "DISPLAY", "ACCEPT", "STOP", "RUN",
        "PERFORM", "UNTIL", "VARYING", "MOVE", "COMPUTE", "ADD", "SUBTRACT",
        "MULTIPLY", "DIVIDE", "IF", "ELSE", "END-IF", "EVALUATE", "WHEN",
        "END-EVALUATE", "CALL", "OPEN", "CLOSE", "READ", "WRITE", "DELETE",
        "START", "SEARCH", "UNSTRING", "SORT", "MERGE", "COPY", "REPLACE", NULL
    };
    static const char *c_family[] = {
        "int", "float", "double", "char", "void", "return", "if", "else",
        "for", "while", "include", "namespace", "std", "cout", "cin",
        "endl", "printf", "scanf", NULL
    };

    const char **list = NULL;
    if (lang == LANG_PASCAL) list = pascal_words;
    else if (lang == LANG_BASIC) list = basic;
    else if (lang == LANG_FORTRAN) list = fortran;
    else if (lang == LANG_COBOL) list = cobol;
    else list = c_family;

    for (int i = 0; list[i]; i++) {
        if (_stricmp(word, list[i]) == 0) return true;
    }
    return false;
}

void render_code_line(int x, int y, const char *line, int width, LangType lang) {
    bool in_string = false;
    char quote = 0;
    for (int i = 0; i < width && line[i] != '\0'; i++) {
        WORD attribute = FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE;
        char c = line[i];

        if ((c == '\'' || c == '"') && (!in_string || c == quote)) {
            if (in_string) {
                in_string = false;
                attribute = FOREGROUND_GREEN | FOREGROUND_INTENSITY;
            } else {
                in_string = true;
                quote = c;
                attribute = FOREGROUND_GREEN | FOREGROUND_INTENSITY;
            }

        } else if (in_string) {
            attribute = FOREGROUND_GREEN | FOREGROUND_INTENSITY;
        } else if (isdigit((unsigned char)c)) {
            attribute = FOREGROUND_RED | FOREGROUND_BLUE | FOREGROUND_INTENSITY;
        } else if (isalpha((unsigned char)c) || c == '_') {
            int end = i;
            char word[64] = {0};
            int length = 0;
            while (line[end] && (isalnum((unsigned char)line[end]) ||
                   line[end] == '_' || line[end] == '-') && length < 63) {
                word[length++] = line[end++];
            }
            if (is_keyword(word, lang)) {
                attribute = FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY;
            }
        } else if ((lang == LANG_C || lang == LANG_CPP) &&
                   c == '/' && line[i + 1] == '/') {
            for (int comment = i; comment < width && line[comment]; comment++) {
                put_char(x + comment, y, line[comment], FOREGROUND_INTENSITY);
            }
            return;
        }
        put_char(x + i, y, c, attribute);
    }
}

void render_selection(const Buffer *buffer, int pane_x, int first_row,
                             int rows, int text_width) {
    if (!buffer->selecting || buffer->selection_row < 0) return;
    int start_row, start_col, end_row, end_col;
    selection_bounds(buffer, &start_row, &start_col, &end_row, &end_col);
    for (int row = start_row; row <= end_row; row++) {
        if (row < first_row || row >= first_row + rows) continue;
        int begin = row == start_row ? start_col : 0;
        int end = row == end_row ? end_col : (int)strlen(buffer->lines[row]);
        for (int col = begin; col < end; col++) {
            if (col < buffer->scroll_col ||
                col >= buffer->scroll_col + text_width) continue;
            CHAR_INFO *cell = &frame[frame_index(
                pane_x + col - buffer->scroll_col, 3 + row - first_row)];
            cell->Attributes = BACKGROUND_BLUE | FOREGROUND_RED |
                               FOREGROUND_GREEN | FOREGROUND_BLUE |
                               FOREGROUND_INTENSITY;
        }

    }
}

void draw_help(void) {
    WORD normal = FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE;
    WORD heading = FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY;
    const char *lines[] = {
        " AFT - AUTOMATED FORMAT TRANSLATOR - VERSION 28.3.3",
        " Copyright (C) 2003 - 2026 Roberto J Dohnert",
        "",
        " AFT is a split-pane console editor that translates legacy source code",
        " into editable C or C++ output. The left pane is the original source;",
        " the right pane is the generated target.",
        "",
        " SOURCE FORMATS",
        "   Pascal    .pas",
        "   FORTRAN   .f, .for, .f90",
        "   BASIC     .bas",
        "   COBOL     .cbl, .cob",
        "",
        " TARGET FORMATS",
        "   C         .c",
        "   C++       .cpp",
        "   F5 switches the generated target format. Generated files remain editable.",
        "",
        " WORKFLOW",
        "   1. Open or create a source file in the left pane.",
        "   2. Edit the source and press F4 to transpile it.",
        "   3. Review or edit the generated target in the right pane.",
        "   4. Save the active pane with Ctrl+S, or choose a new path with Ctrl+Shift+S.",
        "",
        " FILE OPERATIONS",
        "   Ctrl+N          Create a new source file",
        "   Ctrl+O          Open a file into the active pane using a console path prompt",
        "   Ctrl+S          Save the active pane",
        "   Ctrl+Shift+S    Save the active pane to a different path",
        "   Ctrl+Z / Ctrl+Y Undo or redo an edit",
        "   Ctrl+F / F3     Find text / find next",
        "   Ctrl+H          Replace all text in the active pane",
        "   Ctrl+P          Open a project folder",
        "   Ctrl+PageUp/Down Switch project files",
        "   Shift+Arrows    Select text; type, Delete, or Backspace replaces it",
        "   F3              Save the generated target to its current filename",
        "",
        " EDITING",
        "   Tab             Switch the active pane",
        "   Arrows/Home/End Move the cursor",
        "   Page Up/Down    Move by one screen",
        "   Enter           Split the current line",
        "   Backspace/Del   Delete text or join lines",
        "   Printable keys  Insert text; * in the status bar marks unsaved changes",
        "",
        " TRANSLATION",
        "   F2              Load Pascal sample",
        "   F4              Regenerate the target from the current source",
        "   F5              Toggle C99 and C++ output",
        "   F6              Compile-check generated C/C++ and display diagnostics",
        "   Only supported constructs are translated; review generated code before compiling.",
        "   Unsupported statements are preserved as comments for manual conversion.",
        "",
        " COMMAND LINE",
        "   aft.exe <filename> opens the named legacy source file directly.",
        "",
        " F1 or Esc closes this help screen. Esc from the editor exits AFT."
    };
    int count = (int)(sizeof(lines) / sizeof(lines[0]));
    for (int i = 0; i < count && i + 3 < screen_height - 1; i++)
        put_text(2, i + 3, lines[i], screen_width - 4, i == 0 ? heading : normal);
}

void draw_diagnostics(void) {
    WORD normal = FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE;
    WORD error = FOREGROUND_RED | FOREGROUND_INTENSITY;
    WORD warning = FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_INTENSITY;
    WORD selected = BACKGROUND_BLUE | FOREGROUND_RED | FOREGROUND_GREEN |
                    FOREGROUND_BLUE | FOREGROUND_INTENSITY;
    char heading[128];
    snprintf(heading, sizeof(heading),
             " DIAGNOSTICS  Errors: %d  Warnings: %d",
             diagnostics.errors, diagnostics.warnings);
    put_text(2, 3, heading, screen_width - 4,
             FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY);
    if (diagnostics.count == 0) {
        put_text(2, 5, " No diagnostics. Generated code has no semantic errors.",
                 screen_width - 4, normal);
    }
    int first = diagnostic_index - (screen_height - 8) / 2;
    if (first < 0) first = 0;
    int capacity = screen_height - 7;
    for (int i = first; i < diagnostics.count && i - first < capacity; i++) {
        AftDiagnostic *item = &diagnostics.items[i];
        char line[600];
        snprintf(line, sizeof(line), " %s line %d, col %d: %s",
                 item->level == AFT_DIAG_ERROR ? "ERROR" : "WARN",
                 item->source_line, item->source_column, item->message);
        WORD style = i == diagnostic_index ? selected :
                     item->level == AFT_DIAG_ERROR ? error : warning;
        for (int x = 1; x < screen_width - 1; x++)
            put_char(x, 5 + i - first, ' ', style);
        put_text(2, 5 + i - first, line, screen_width - 4, style);
    }
    put_text(2, screen_height - 2,
             " Up/Down selects. Enter jumps to source. Esc closes.",
             screen_width - 4, normal);
}

void draw_ui(void) {
    update_screen_size();
    clear_frame(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);
    WORD title = BACKGROUND_BLUE | FOREGROUND_RED | FOREGROUND_GREEN |
                 FOREGROUND_BLUE | FOREGROUND_INTENSITY;
    WORD toolbar = BACKGROUND_INTENSITY | FOREGROUND_RED | FOREGROUND_GREEN |
                   FOREGROUND_BLUE | FOREGROUND_INTENSITY;
    WORD source_header_style = active_pane == 0
        ? BACKGROUND_BLUE | FOREGROUND_RED | FOREGROUND_GREEN |
          FOREGROUND_BLUE | FOREGROUND_INTENSITY
        : BACKGROUND_INTENSITY | FOREGROUND_RED | FOREGROUND_GREEN |
          FOREGROUND_BLUE | FOREGROUND_INTENSITY;
    WORD target_header_style = active_pane == 1
        ? BACKGROUND_BLUE | FOREGROUND_RED | FOREGROUND_GREEN |
          FOREGROUND_BLUE | FOREGROUND_INTENSITY
        : BACKGROUND_INTENSITY | FOREGROUND_RED | FOREGROUND_GREEN |
          FOREGROUND_BLUE | FOREGROUND_INTENSITY;

    char title_text[MAX_SCREEN_WIDTH + 1];
    snprintf(title_text, sizeof(title_text), " %s  |  %s%s",
             APP_NAME, active_pane == 0 ? "SOURCE EDITOR" : "TARGET EDITOR",
             project_mode ? " | PROJECT MODE" : "");
    fill_bar(0, title_text, title);
    const char *menus[] = {
        " File ", " Edit ", " Project ", " Build ", " Help "
    };
    fill_bar(1, "", toolbar);
    int menu_x = 1;
    for (int i = 0; i < 5; i++) {
        WORD style = menu_open && menu_index == i
            ? BACKGROUND_BLUE | FOREGROUND_RED | FOREGROUND_GREEN |
              FOREGROUND_BLUE | FOREGROUND_INTENSITY
            : toolbar;
        put_text(menu_x, 1, menus[i], (int)strlen(menus[i]), style);
        menu_x += (int)strlen(menus[i]) + 2;
    }
    put_text(menu_x, 1, "F10 Menu", screen_width - menu_x, toolbar);

    if (show_diagnostics) {
        draw_diagnostics();
    } else if (show_about) {
        WORD normal = FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE;
        WORD heading = FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY;
        put_text(2, 4, "AFT - Automated Format Translator", screen_width - 4, heading);
        put_text(2, 6, "Version " AFT_VERSION, screen_width - 4, normal);
        put_text(2, 8, AFT_COPYRIGHT, screen_width - 4, normal);
        put_text(2, 11, "Press Esc or F1 to return to the editor.", screen_width - 4, normal);
    } else if (show_help) {
        draw_help();
    } else {
        int divider = screen_width / 2;
        int right_width = screen_width - divider - 1;
        int rows = screen_height - 4;
        int text_width_left = divider - 4;
        int text_width_right = right_width - 4;
        clamp_buffer(&source, rows, text_width_left);
        clamp_buffer(&target, rows, text_width_right);

        char source_header[128];
        char target_header[128];
        snprintf(source_header, sizeof(source_header), " SOURCE%s: %s ",
                 active_pane == 0 ? " (ACTIVE)" : "",
                 source.filename[0] ? source.filename : "untitled");
        snprintf(target_header, sizeof(target_header), " TARGET%s: %s ",
                 active_pane == 1 ? " (ACTIVE)" : "", target.filename);
        for (int x = 0; x < divider; x++)
            put_char(x, 2, ' ', source_header_style);
        for (int x = divider + 1; x < screen_width; x++)
            put_char(x, 2, ' ', target_header_style);
        put_text(0, 2, source_header, divider, source_header_style);
        put_char(divider, 2, '|', BACKGROUND_INTENSITY |
                 FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE |
                 FOREGROUND_INTENSITY);
        put_text(divider + 1, 2, target_header, right_width, target_header_style);

        for (int row = 0; row < rows; row++) {
            int source_index = source.scroll_row + row;
            int target_index = target.scroll_row + row;
            int y = row + 3;
            char number[8];
            if (source_index < source.line_count) {
                snprintf(number, sizeof(number), "%3d ", source_index + 1);
                put_text(0, y, number, 4, FOREGROUND_INTENSITY);
                render_code_line(4, y, source.lines[source_index] + source.scroll_col,
                                 text_width_left, source.lang);
            } else {
                put_text(0, y, "~", 1, FOREGROUND_INTENSITY);
            }
            put_char(divider, y, '|', FOREGROUND_INTENSITY);
            if (target_index < target.line_count) {
                snprintf(number, sizeof(number), "%3d ", target_index + 1);
                put_text(divider + 1, y, number, 4, FOREGROUND_INTENSITY);
                render_code_line(divider + 5, y,
                                 target.lines[target_index] + target.scroll_col,
                                 text_width_right, target.lang);
            } else {
                put_text(divider + 1, y, "~", 1, FOREGROUND_INTENSITY);
            }
        }
        render_selection(&source, 4, source.scroll_row, rows, text_width_left);
        render_selection(&target, divider + 5, target.scroll_row, rows,
                         text_width_right);
    }

    if (menu_open) {
        const char *items[][5] = {
            {"New  Ctrl+N", "Open  Ctrl+O", "Save  Ctrl+S", "Save As  Ctrl+Shift+S", "Exit"},
            {"Undo  Ctrl+Z", "Redo  Ctrl+Y", "Find  Ctrl+F", "Replace  Ctrl+H", ""},
            {"Open Folder  Ctrl+P", "Previous  Ctrl+PgUp", "Next  Ctrl+PgDn", "", ""},
            {"Transpile  F4", "C/C++  F5", "Validate  F6", "Report  F7", ""},
            {"Help  F1", "About AFT", "", "", ""}
        };
        int item_count = menu_index == 0 ? 5 : 4;
        int popup_x = 1;
        for (int i = 0; i < menu_index; i++)
            popup_x += (int)strlen(menus[i]) + 2;
        WORD border = BACKGROUND_INTENSITY | FOREGROUND_BLUE |
                      FOREGROUND_GREEN | FOREGROUND_RED;
        for (int y = 2; y <= 3 + item_count; y++) {
            for (int x = 0; x < 26 && popup_x + x < screen_width; x++)
                put_char(popup_x + x, y, ' ', border);
        }
        for (int i = 0; i < item_count; i++) {
            WORD popup_style = menu_item_index == i
                ? BACKGROUND_BLUE | FOREGROUND_RED | FOREGROUND_GREEN |
                  FOREGROUND_BLUE | FOREGROUND_INTENSITY
                : border;
            for (int x = 1; x < 25; x++)
                put_char(popup_x + x, 3 + i, ' ', popup_style);
            put_text(popup_x + 2, 3 + i, items[menu_index][i],
                     22, popup_style);
        }
    }

    char status_bar[MAX_SCREEN_WIDTH + 1];
    Buffer *current = active_buffer();
    snprintf(status_bar, sizeof(status_bar),
             " %s%s | %s | Line %d, Col %d | %s",
             current->filename[0] ? current->filename : "untitled",
             current->dirty ? "*" : "", language_name(current->lang),
             current->row + 1, current->col + 1, status);
    fill_bar(screen_height - 1, status_bar,
             BACKGROUND_RED | BACKGROUND_GREEN | BACKGROUND_BLUE);

    COORD buffer_size = {(SHORT)screen_width, (SHORT)screen_height};
    COORD origin = {0, 0};
    SMALL_RECT area = {0, 0, (SHORT)(screen_width - 1),
                       (SHORT)(screen_height - 1)};
    WriteConsoleOutputA(console_out, frame, buffer_size, origin, &area);

    CONSOLE_CURSOR_INFO cursor = {100, FALSE};
    SetConsoleCursorInfo(console_out, &cursor);
    if (!show_help && !show_about && !show_diagnostics) {
        int divider = screen_width / 2;
        int pane_x = active_pane == 0 ? 4 : divider + 5;
        int pane_width = active_pane == 0 ? divider - 4 : screen_width - divider - 5;
        clamp_buffer(current, screen_height - 4, pane_width);
        COORD position = {
            (SHORT)(pane_x + current->col - current->scroll_col),
            (SHORT)(3 + current->row - current->scroll_row)
        };
        cursor.bVisible = TRUE;
        SetConsoleCursorInfo(console_out, &cursor);
        SetConsoleCursorPosition(console_out, position);
    }
}
