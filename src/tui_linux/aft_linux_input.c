#include "aft_linux_internal.h"

int keycode(void) {
    int c = getchar();
    if (c >= 0xc2 && c <= 0xf4) {
        size_t expected = c < 0xe0 ? 2 : c < 0xf0 ? 3 : 4;
        input_utf8[0] = (char)c;
        input_utf8_length = 1;
        while (input_utf8_length < expected) {
            c = getchar();
            if ((c & 0xc0) != 0x80) return 0;
            input_utf8[input_utf8_length++] = (char)c;
        }
        input_utf8[input_utf8_length] = '\0';
        return KEY_UTF8;
    }
    if (c >= 0x80) return 0;
    if (c != 27) return c;
    int next = getchar();
    if (next == '[') {
        int code = getchar();
        if (code == 'A') return KEY_UP;
        if (code == 'B') return KEY_DOWN;
        if (code == 'C') return KEY_RIGHT;
        if (code == 'D') return KEY_LEFT;
        if (code == 'H') return KEY_HOME;
        if (code == 'F') return KEY_END;
        if (code == 'M') {
            /* Legacy X10 mouse event: ESC [ M <btn> <x> <y> */
            int cb = getchar();
            int cx = getchar();
            int cy = getchar();
            if (cb == EOF || cx == EOF || cy == EOF) return 0;
            int b = cb - 32;
            mouse_event.button = b;
            mouse_event.x = cx - 32;
            mouse_event.y = cy - 32;
            mouse_event.release = (b & 3) == 3;
            return KEY_MOUSE;
        }
        if (code == '<') {
            int values[3] = {0, 0, 0};
            int value = 0;
            int marker = getchar();
            while (marker != EOF) {
                if (isdigit(marker)) {
                    if (value < 3)
                        values[value] = values[value] * 10 + marker - '0';
                } else if (marker == ';') {
                    value++;
                } else {
                    break;
                }
                marker = getchar();
            }
            if (marker != 'M' && marker != 'm') return 0;
            mouse_event.button = values[0];
            mouse_event.x = values[1];
            mouse_event.y = values[2];
            mouse_event.release = marker == 'm';
            return KEY_MOUSE;
        }
        if (isdigit(code)) {
            int parameter = code - '0';
            int modifier = 0;
            int marker;
            while ((marker = getchar()) != EOF) {
                if (isdigit(marker))
                    parameter = parameter * 10 + marker - '0';
                else if (marker == ';') {
                    while (isdigit(marker = getchar()))
                        modifier = modifier * 10 + marker - '0';
                    break;
                } else {
                    break;
                }
            }
            int final = marker;
            if (modifier && final != '~')
                final = modifier == 2 ? final | 0x100 : final;
            if (parameter == 200 && final == '~') {
                char *text = NULL;
                size_t capacity = 0;
                size_t used = 0;
                while (true) {
                    int a = getchar();
                    if (a == 27 && getchar() == '[' && getchar() == '2' &&
                        getchar() == '0' && getchar() == '1' &&
                        getchar() == '~')
                        break;
                    if (a == EOF) break;
                    if (used + 2 > capacity) {
                        capacity = capacity ? capacity * 2 : 256;
                        char *replacement = realloc(text, capacity);
                        if (!replacement) {
                            free(text);
                            return 0;
                        }
                        text = replacement;
                    }
                    text[used++] = (char)a;
                }
                if (!text) text = strdup("");
                else text[used] = '\0';
                free(clipboard);
                clipboard = text;
                return KEY_PASTE;
            }
            if (parameter == 1 && (final == 'H' || final == '~')) return KEY_HOME;
            if (parameter == 4 && final == '~') return KEY_END;
            if (parameter == 5 && final == '~')
                return modifier == 5 ? 1401 : 0;
            if (parameter == 6 && final == '~')
                return modifier == 5 ? 1402 : 0;
            if (final == (('C' | 0x100))) return 1501;
            if (final == (('D' | 0x100))) return 1502;
            if (final == (('A' | 0x100))) return 1503;
            if (final == (('B' | 0x100))) return 1504;
            if (parameter == 13 && final == '~') return KEY_F3;
            if (parameter == 15 && final == '~') return KEY_F5;
            if (parameter == 17 && final == '~') return KEY_F6;
            if (parameter == 18 && final == '~') return KEY_F7;
            if (parameter == 19 && final == '~') return KEY_F8;
            if (parameter == 20 && final == '~') return KEY_F9;
            if (parameter == 21 && final == '~') return KEY_F9 + 1;
            return 0;
        }
        if (code >= 'P' && code <= 'S') return KEY_F1 + code - 'P';
    }
    if (next == 'O') {
        int code = getchar();
        if (code >= 'P' && code <= 'S') return KEY_F1 + code - 'P';
    }
    ungetc(next, stdin);
    return 27;
}


void select_from_mouse(Buffer *buffer, int row, int col, bool extend) {
    if (row < 0) row = 0;
    if (row >= buffer->count) row = buffer->count - 1;
    if (col < 0) col = 0;
    int length = (int)strlen(buffer->lines[row]);
    int visual = 0;
    int byte_col = 0;
    while (byte_col < length && visual < col) {
        unsigned char byte = (unsigned char)buffer->lines[row][byte_col++];
        if (byte < 0x80 || (byte & 0xc0) == 0xc0) visual++;
        if (byte >= 0x80) {
            while (byte_col < length &&
                   ((unsigned char)buffer->lines[row][byte_col] & 0xc0) ==
                       0x80)
                byte_col++;
        }
    }
    col = byte_col;
    if (col > length) col = length;
    while (col > 0 && ((unsigned char)buffer->lines[row][col] & 0xc0) == 0x80)
        col--;
    if (extend && !buffer->editor.selecting)
        aft_editor_start_selection(&buffer->editor);
    else if (!extend)
        aft_editor_clear_selection(&buffer->editor);
    buffer->editor.row = row;
    buffer->editor.col = col;
    if (!extend) aft_editor_start_selection(&buffer->editor);
}

bool handle_mouse(void) {
    if (mouse_event.release) {
        bool was_resizing = resizing_divider;
        resizing_divider = false;
        return was_resizing;
    }
    /* Ignore hover motion without button held */
    if ((mouse_event.button & 32) && (mouse_event.button & 3) == 3)
        return false;
    int split = width * divider / 100;
    if (split < 25) split = 25;
    if (split > width - 25) split = width - 25;

    /* Scroll wheel (buttons 64 = up, 65 = down) */
    if (mouse_event.button == 64 || mouse_event.button == 65) {
        Buffer *sb = mouse_event.x >= split ? &target : &source;
        int delta = mouse_event.button == 64 ? -3 : 3;
        int next = sb->editor.scroll + delta;
        int max_scroll = sb->count > 1 ? sb->count - 1 : 0;
        if (next < 0) next = 0;
        if (next > max_scroll) next = max_scroll;
        if (next == sb->editor.scroll) return false;
        sb->editor.scroll = next;
        return true;
    }

    if (resizing_divider || (mouse_event.button == 0 &&
                              abs(mouse_event.x - split) <= 1 &&
                              mouse_event.y >= 4)) {
        resizing_divider = true;
        int new_div = mouse_event.x * 100 / (width > 0 ? width : 1);
        if (new_div < 25) new_div = 25;
        if (new_div > 75) new_div = 75;
        if (new_div == divider) return false;
        divider = new_div;
        save_config();
        return true;
    }
    if (mouse_event.y == 3 && mouse_event.x > 0) {
        int at = mouse_event.x;
        int start = 1;
        for (int i = 0; i < recent_count && i < 5; i++) {
            const char *name = strrchr(recent_files[i], '/');
            name = name ? name + 1 : recent_files[i];
            int end = start + (int)strlen(name) + 2;
            if (at >= start && at <= end) {
                load_file(recent_files[i], &source, false);
                transpile();
                return true;
            }
            start = end;
        }
    }
    /* Clicking pane header row (y == 4) switches Source / Target */
    if (mouse_event.y == 4) {
        int target_pane = mouse_event.x >= split ? 1 : 0;
        if (active == target_pane) return false;
        active = target_pane;
        return true;
    }
    if (mouse_event.y < 5) return false;
    active = mouse_event.x >= split ? 1 : 0;
    Buffer *buffer = active == 0 ? &source : &target;
    int row = buffer->editor.scroll + mouse_event.y - 5;
    int visual_col = mouse_event.x - (active == 0 ? 5 : split + 5) +
                     buffer->editor.horizontal_scroll;
    select_from_mouse(buffer, row, visual_col, mouse_event.button == 32);
    return true;
}


void handle_normal_key(int key) {
    Buffer *buffer = active == 0 ? &source : &target;
    switch (key) {
        case KEY_F3:
        case 23: /* Ctrl+W: switch Source/Target pane */
            active = !active;
            break;
        case KEY_F4:
            transpile();
            break;
        case KEY_F5:
            cpp_output = !cpp_output;
            save_config();
            transpile();
            break;
        case KEY_F6:
            validate_target();
            break;
        case KEY_F7:
            show_diagnostics = !show_diagnostics;
            break;
        case KEY_F8:
            export_report();
            break;
        case KEY_F9:
            jump_target_map();
            break;
        case KEY_F2:
            find_text(buffer, 1);
            break;
        case KEY_UTF8:
            remember(buffer);
            delete_selection(buffer);
            insert_bytes(buffer, input_utf8, input_utf8_length);
            break;
        case 3:
            copy_to_clipboard(buffer);
            strcpy(status, "Selection copied (OSC52 when supported).");
            break;
        case 24:
            copy_to_clipboard(buffer);
            remember(buffer);
            if (!delete_selection(buffer)) {
                buffer->lines[buffer->editor.row][0] = '\0';
                buffer->editor.col = 0;
            }
            mark_edit(buffer);
            strcpy(status, "Selection cut.");
            break;
        case 22:
        case KEY_PASTE:
            paste_text(buffer, clipboard);
            strcpy(status, "Pasted.");
            break;
        case 18: {
            char query[128], replacement[128];
            if (prompt(" Replace: ", query, sizeof(query)) &&
                prompt(" With: ", replacement, sizeof(replacement)))
                replace_all(buffer, query, replacement);
            break;
        }
        case 14:
            new_file();
            break;
        case 15: {
            char path[1024];
            if (prompt(" Open file: ", path, sizeof(path)) &&
                load_file(path, &source, false))
                transpile();
            break;
        }
        case 16: {
            char path[1024];
            if (prompt(" Project folder: ", path, sizeof(path)))
                open_project(path);
            break;
        }
        case 19: {
            char path[1024];
            if (buffer->path[0] && strncmp(buffer->path, "untitled", 8) != 0) {
                if (save_file(buffer, buffer->path, false) && buffer == &source)
                    clear_recovery();
            } else if (prompt(" Save as: ", path, sizeof(path))) {
                if (save_file(buffer, path, false) && buffer == &source)
                    clear_recovery();
            }
            break;
        }
        case 26:
            if (!undo(buffer)) strcpy(status, "Nothing to undo.");
            break;
        case 25:
            if (!redo(buffer)) strcpy(status, "Nothing to redo.");
            break;
        case 6: {
            char query[128];
            if (prompt(" Find: ", query, sizeof(query))) {
                strncpy(buffer->editor.search, query,
                        sizeof(buffer->editor.search) - 1);
                buffer->editor.search[sizeof(buffer->editor.search) - 1] = '\0';
                find_text(buffer, 1);
            }
            break;
        }
        case 1401:
            project_step(-1);
            break;
        case 1402:
            project_step(1);
            break;
        case KEY_UP:
            aft_editor_move_vertical(&buffer->editor, buffer->lines,
                                      buffer->count, -1, false);
            break;
        case KEY_DOWN:
            aft_editor_move_vertical(&buffer->editor, buffer->lines,
                                      buffer->count, 1, false);
            break;
        case KEY_RIGHT:
            aft_editor_move_right(&buffer->editor, buffer->lines,
                                  buffer->count, false);
            break;
        case 1501:
            aft_editor_move_right(&buffer->editor, buffer->lines,
                                  buffer->count, true);
            break;
        case KEY_LEFT:
            aft_editor_move_left(&buffer->editor, buffer->lines,
                                 buffer->count, false);
            break;
        case 1502:
            aft_editor_move_left(&buffer->editor, buffer->lines,
                                 buffer->count, true);
            break;
        case 1503:
            aft_editor_move_vertical(&buffer->editor, buffer->lines,
                                     buffer->count, -1, true);
            break;
        case 1504:
            aft_editor_move_vertical(&buffer->editor, buffer->lines,
                                     buffer->count, 1, true);
            break;
        case KEY_HOME:
            buffer->editor.col = 0;
            aft_editor_clear_selection(&buffer->editor);
            break;
        case KEY_END:
            buffer->editor.col =
                (int)strlen(buffer->lines[buffer->editor.row]);
            aft_editor_clear_selection(&buffer->editor);
            break;
        case 127:
        case 8:
            backspace(buffer);
            break;
        case '\n':
        case '\r':
            split_line(buffer);
            break;
        case '\t':
            remember(buffer);
            delete_selection(buffer);
            insert_bytes(buffer, "    ", 4);
            break;
        default:
            if (key >= 32) {
                remember(buffer);
                delete_selection(buffer);
                char byte = (char)(unsigned char)key;
                insert_bytes(buffer, &byte, 1);
            }
            break;
    }
}

void handle_menu_key(int key) {
    if (key == KEY_RIGHT || key == KEY_LEFT) {
        menu_column = (menu_column + (key == KEY_RIGHT ? 1 : 4)) % 5;
        if (menu_item >= (menu_column == 0 ? 5 : 4)) menu_item = 0;
    } else if (key == KEY_UP || key == KEY_DOWN) {
        int item_count = menu_column == 0 ? 5 : 4;
        menu_item = (menu_item + (key == KEY_DOWN ? 1 : item_count - 1)) % item_count;
    } else if (key == '\n' || key == '\r') {
        menu = false;
        int action = menu_column * 10 + menu_item;
        if (action == 0) new_file();
        else if (action == 1) handle_normal_key(15);
        else if (action == 2) handle_normal_key(19);
        else if (action == 3) handle_normal_key(16);
        else if (action == 4) running = false;
        else if (action == 10) handle_normal_key(26);
        else if (action == 11) handle_normal_key(25);
        else if (action == 12) handle_normal_key(6);
        else if (action == 13) handle_normal_key(18);
        else if (action == 20) transpile();
        else if (action == 21) handle_normal_key(KEY_F5);
        else if (action == 22) validate_target();
        else if (action == 23) export_report();
        else if (action == 30) show_diagnostics = true;
        else if (action == 31) jump_target_map();
        else if (action == 32) project_step(-1);
        else if (action == 33) project_step(1);
        else if (action == 40) help = true;
        else if (action == 41) show_about = true;
    }
}

int main(int argc, char **argv) {
    init_terminal();
    reset_buffer(&source);
    reset_buffer(&target);
    strcpy(source.path, "sample.pas");
    source.language = LANG_PASCAL;
    source.count = 0;
    append_line(&source, "program Demo;");
    append_line(&source, "begin");
    append_line(&source, "  writeln('Hello from AFT');");
    append_line(&source, "end.");
    append_line(&target, "");
    load_config();
    recover_file();
    if (!source.dirty) load_session();
    if (argc > 1 && load_file(argv[1], &source, false)) source.dirty = false;
    transpile();

    bool needs_draw = true;
    while (running) {
        if (needs_draw) draw();
        needs_draw = true;
        int key = keycode();
        if (key == KEY_MOUSE) {
            needs_draw = handle_mouse();
        } else if (key == 27) {
            if (help) help = false;
            else if (show_about) show_about = false;
            else if (show_diagnostics) show_diagnostics = false;
            else if (menu) menu = false;
            else running = false;
        } else if (show_diagnostics) {
            if (key == KEY_UP && diagnostic_index > 0) diagnostic_index--;
            else if (key == KEY_DOWN &&
                     diagnostic_index + 1 < diagnostics.count)
                diagnostic_index++;
            else if (key == '\n' || key == '\r') jump_diagnostic();
        } else if (key == KEY_F1) {
            if (show_about) show_about = false;
            else help = !help;
        } else if (help || show_about) {
            if (key != 0) help = show_about = false;
        } else if (key == 1210) {
            menu = !menu;
            menu_item = 0;
        } else if (menu) {
            handle_menu_key(key);
        } else {
            handle_normal_key(key);
        }
        ensure_cursor(&source);
        ensure_cursor(&target);
        autosave_if_needed();
    }

    restore_terminal();
    aft_editor_state_free(&source.editor);
    aft_editor_state_free(&target.editor);
    free_lines(&source);
    free_lines(&target);
    free(clipboard);
    return 0;
}
