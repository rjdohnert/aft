#define _CRT_SECURE_NO_WARNINGS
#include "aft_win_internal.h"

Buffer source;
Buffer target;
History source_history;
History target_history;
AftTranslationMetadata last_meta;
int active_pane;
LangType output_lang = LANG_CPP;
bool show_help;
bool show_about;
AftDiagnostics diagnostics;
bool show_diagnostics;
int diagnostic_index;
char search_query[128];
bool project_mode;
char project_path[MAX_PATH];
char project_files[MAX_PROJECT_FILES][MAX_PATH];
int project_file_count;
int project_index;
int menu_index;
bool menu_open;
int menu_item_index;
char status[256] = "F1 Help | Ctrl+N New | Ctrl+O Open | Ctrl+S Save | F4 Transpile";
int screen_width = 120;
int screen_height = 30;
HANDLE console_out;
HANDLE console_in;
CHAR_INFO frame[MAX_SCREEN_WIDTH * MAX_SCREEN_HEIGHT];
DWORD original_input_mode;
DWORD original_output_mode;
CONSOLE_SCREEN_BUFFER_INFO original_console_info;
CONSOLE_CURSOR_INFO original_cursor_info;

const char *language_name(LangType lang) {
    switch (lang) {
        case LANG_FORTRAN: return "FORTRAN";
        case LANG_PASCAL: return "PASCAL";
        case LANG_BASIC: return "BASIC";
        case LANG_COBOL: return "COBOL";
        case LANG_C: return "C";
        case LANG_CPP: return "C++";
    }
    return "UNKNOWN";
}

int main(int argc, char **argv) {
    init_console();
    reset_buffer(&source);
    reset_buffer(&target);
    if (argc > 1) load_file(argv[1], &source);
    else load_pascal_sample();
    transpile();

    bool running = true;
    bool redraw = true;
    while (running) {
        if (redraw) {
            draw_ui();
            redraw = false;
        }

        INPUT_RECORD input;
        DWORD count;
        if (!ReadConsoleInput(console_in, &input, 1, &count)) break;
        if (input.EventType == WINDOW_BUFFER_SIZE_EVENT) {
            redraw = true;
            continue;
        }
        if (input.EventType == MOUSE_EVENT) {
            if (scroll_with_mouse(&input.Event.MouseEvent)) redraw = true;
            continue;
        }
        if (input.EventType != KEY_EVENT || !input.Event.KeyEvent.bKeyDown) continue;

        KEY_EVENT_RECORD key = input.Event.KeyEvent;
        bool ctrl = (key.dwControlKeyState &
                     (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)) != 0;
        bool shift = (key.dwControlKeyState & SHIFT_PRESSED) != 0;
        Buffer *buffer = active_buffer();
        char path[MAX_PATH] = {0};

        if (ctrl && key.wVirtualKeyCode == 'N') {
            if (!save_changes_if_needed(&source)) {
                strcpy(status, "New file cancelled.");
                redraw = true;
                continue;
            }
            reset_buffer(&source);
            strcpy(source.filename, "untitled.pas");
            source.dirty = true;
            free_buffer(&target);
            active_pane = 0;
            strcpy(status, "New file. Ctrl+S to save.");
            redraw = true;
            continue;
        }
        if (ctrl && key.wVirtualKeyCode == 'O') {
            if (!save_changes_if_needed(active_buffer())) {
                strcpy(status, "Open cancelled.");
                redraw = true;
                continue;
            }
            if (path_prompt(" Open file: ", path, sizeof(path)))
                load_file(path, active_buffer());
            else
                strcpy(status, "Open cancelled.");
            redraw = true;
            continue;
        }
        if (ctrl && key.wVirtualKeyCode == 'S') {
            bool save_as = shift || strncmp(buffer->filename, "untitled", 8) == 0 ||
                           buffer->filename[0] == '\0';
            if (save_as && !path_prompt(" Save as: ", path, sizeof(path))) {
                strcpy(status, "Save cancelled.");
            } else if (!save_as) {
                save_file(buffer, buffer->filename);
            } else {
                save_file(buffer, path);
            }
            redraw = true;
            continue;
        }
        if (ctrl && key.wVirtualKeyCode == 'P') {
            if (!save_changes_if_needed(&source)) {
                strcpy(status, "Project open cancelled.");
                redraw = true;
                continue;
            }
            char folder[MAX_PATH] = {0};
            if (path_prompt(" Project folder: ", folder, sizeof(folder)) &&
                load_project(folder)) {
                open_project_file(0);
                load_file(project_files[project_index], &source);
                transpile();
            } else if (!project_mode) {
                strcpy(status, "Project open cancelled.");
            }
            redraw = true;
            continue;
        }
        if (ctrl && key.wVirtualKeyCode == 'Z') {
            if (!undo_buffer(buffer)) strcpy(status, "Nothing to undo.");
            else strcpy(status, "Undo completed.");
            redraw = true;
            continue;
        }
        if (ctrl && key.wVirtualKeyCode == 'Y') {
            if (!redo_buffer(buffer)) strcpy(status, "Nothing to redo.");
            else strcpy(status, "Redo completed.");
            redraw = true;
            continue;
        }
        if (ctrl && key.wVirtualKeyCode == 'F') {
            char query[128] = {0};
            if (path_prompt(" Find: ", query, sizeof(query))) {
                strncpy(search_query, query, sizeof(search_query) - 1);
                search_query[sizeof(search_query) - 1] = '\0';
                find_text(buffer, query, false);
            } else
                strcpy(status, "Find cancelled.");
            redraw = true;
            continue;
        }
        if (ctrl && key.wVirtualKeyCode == 'C') {
            if (copy_selection_to_clipboard(buffer))
                strcpy(status, "Copied to clipboard.");
            redraw = true;
            continue;
        }
        if (ctrl && key.wVirtualKeyCode == 'X') {
            if (copy_selection_to_clipboard(buffer)) {
                if (buffer->selecting) {
                    remember_buffer(buffer);
                    delete_selection(buffer);
                }
                strcpy(status, "Cut to clipboard.");
            }
            redraw = true;
            continue;
        }
        if (ctrl && key.wVirtualKeyCode == 'V') {
            paste_from_clipboard(buffer);
            strcpy(status, "Pasted from clipboard.");
            redraw = true;
            continue;
        }
        if (ctrl && key.wVirtualKeyCode == 'H') {
            char query[128] = {0};
            char replacement[128] = {0};
            if (path_prompt(" Replace: ", query, sizeof(query)) &&
                path_prompt(" With: ", replacement, sizeof(replacement))) {
                int count = replace_all(buffer, query, replacement);
                snprintf(status, sizeof(status), "Replaced %d occurrence%s.",
                         count, count == 1 ? "" : "s");
            } else {
                strcpy(status, "Replace cancelled.");
            }
            redraw = true;
            continue;
        }
        if (ctrl && project_mode &&
            (key.wVirtualKeyCode == VK_PRIOR ||
             key.wVirtualKeyCode == VK_NEXT)) {
            int next = project_index +
                       (key.wVirtualKeyCode == VK_NEXT ? 1 : -1);
            if (next < 0) next = project_file_count - 1;
            if (next >= project_file_count) next = 0;
            if (!save_changes_if_needed(&source)) {
                strcpy(status, "File switch cancelled.");
                redraw = true;
                continue;
            }
            open_project_file(next);
            load_file(project_files[project_index], &source);
            transpile();
            redraw = true;
            continue;
        }

        switch (key.wVirtualKeyCode) {
            case VK_F1:
                if (show_about) show_about = false;
                else show_help = !show_help;
                redraw = true;
                break;
            case VK_F10:
                menu_open = !menu_open;
                menu_item_index = 0;
                redraw = true;
                break;
            case VK_F2:
                load_pascal_sample();
                transpile();
                redraw = true;
                break;
            case VK_F3:
                if (search_query[0]) find_text(buffer, search_query, true);
                else strcpy(status, "Use Ctrl+F to enter a search first.");
                redraw = true;
                break;
            case VK_F4:
                transpile();
                redraw = true;
                break;
            case VK_F5:
                output_lang = output_lang == LANG_CPP ? LANG_C : LANG_CPP;
                transpile();
                redraw = true;
                break;
            case VK_F6:
                validate_target();
                redraw = true;
                break;
            case VK_F8:
                show_diagnostics = !show_diagnostics;
                diagnostic_index = 0;
                redraw = true;
                break;
            case VK_F7:
                export_conversion_report();
                redraw = true;
                break;
            case VK_TAB:
                active_pane = !active_pane;
                redraw = true;
                break;
            case VK_ESCAPE:
                if (show_help) show_help = false;
                else if (show_about) show_about = false;
                else if (show_diagnostics) show_diagnostics = false;
                else if (menu_open) menu_open = false;
                else if (save_changes_if_needed(&source) &&
                         save_changes_if_needed(&target)) running = false;
                redraw = true;
                break;
            case VK_RETURN:
                if (show_diagnostics) {
                    if (diagnostics.count > 0) {
                        AftDiagnostic *item = &diagnostics.items[diagnostic_index];
                        source.row = item->source_line - 1;
                        source.col = item->source_column - 1;
                        active_pane = 0;
                    }
                    show_diagnostics = false;
                    redraw = true;
                    break;
                }
                if (menu_open) {
                    menu_open = false;
                    switch (menu_index * 10 + menu_item_index) {
                        case 0:
                            if (save_changes_if_needed(&source)) {
                                reset_buffer(&source);
                                strcpy(source.filename, "untitled.pas");
                                source.dirty = true;
                                free_buffer(&target);
                                active_pane = 0;
                                strcpy(status, "New file. Ctrl+S to save.");
                            }
                            break;
                        case 1:
                            if (save_changes_if_needed(active_buffer())) {
                                char open_path[MAX_PATH] = {0};
                                if (path_prompt(" Open file: ", open_path, sizeof(open_path)))
                                    load_file(open_path, active_buffer());
                            }
                            break;
                        case 2:
                            if (!buffer->filename[0] || strncmp(buffer->filename, "untitled", 8) == 0) {
                                char save_path[MAX_PATH] = {0};
                                if (path_prompt(" Save as: ", save_path, sizeof(save_path)))
                                    save_file(buffer, save_path);
                            } else {
                                save_file(buffer, buffer->filename);
                            }
                            break;
                        case 3: {
                            char save_path[MAX_PATH] = {0};
                            if (path_prompt(" Save as: ", save_path, sizeof(save_path)))
                                save_file(buffer, save_path);
                            break;
                        }
                        case 4:
                            if (save_changes_if_needed(&source) &&
                                save_changes_if_needed(&target))
                                running = false;
                            break;
                        case 10:
                            undo_buffer(buffer);
                            break;
                        case 11:
                            redo_buffer(buffer);
                            break;
                        case 12: {
                            char query[128] = {0};
                            if (path_prompt(" Find: ", query, sizeof(query))) {
                                strncpy(search_query, query, sizeof(search_query) - 1);
                                find_text(buffer, query, false);
                            }
                            break;
                        }
                        case 13: {
                            char query[128] = {0};
                            char replacement[128] = {0};
                            if (path_prompt(" Replace: ", query, sizeof(query)) &&
                                path_prompt(" With: ", replacement, sizeof(replacement))) {
                                int cnt = replace_all(buffer, query, replacement);
                                snprintf(status, sizeof(status), "Replaced %d occurrence%s.",
                                         cnt, cnt == 1 ? "" : "s");
                            }
                            break;
                        }
                        case 20:
                            if (save_changes_if_needed(&source)) {
                                char folder[MAX_PATH] = {0};
                                if (path_prompt(" Project folder: ", folder, sizeof(folder)) &&
                                    load_project(folder)) {
                                    open_project_file(0);
                                    load_file(project_files[project_index], &source);
                                    transpile();
                                }
                            }
                            break;
                        case 21:
                            if (project_mode && save_changes_if_needed(&source)) {
                                int prev = project_index - 1;
                                if (prev < 0) prev = project_file_count - 1;
                                open_project_file(prev);
                                load_file(project_files[project_index], &source);
                                transpile();
                            }
                            break;
                        case 22:
                            if (project_mode && save_changes_if_needed(&source)) {
                                int next = (project_index + 1) % project_file_count;
                                open_project_file(next);
                                load_file(project_files[project_index], &source);
                                transpile();
                            }
                            break;
                        case 30:
                            transpile();
                            break;
                        case 31:
                            output_lang = output_lang == LANG_CPP ? LANG_C : LANG_CPP;
                            transpile();
                            break;
                        case 32:
                            validate_target();
                            break;
                        case 33:
                            export_conversion_report();
                            break;
                        case 40:
                            show_help = true;
                            break;
                        case 41:
                            show_about = true;
                            break;
                    }
                    redraw = true;
                    break;
                }
                split_line(buffer);
                redraw = true;
                break;
            case VK_BACK:
                backspace(buffer);
                redraw = true;
                break;
            case VK_DELETE:
                delete_char(buffer);
                redraw = true;
                break;
            case VK_LEFT:
                if (menu_open) {
                    menu_index = (menu_index + 4) % 5;
                    if (menu_item_index >= (menu_index == 0 ? 5 : 4))
                        menu_item_index = 0;
                    redraw = true;
                    break;
                }
                move_cursor(key.wVirtualKeyCode, shift);
                redraw = true;
                break;
            case VK_RIGHT:
                if (menu_open) {
                    menu_index = (menu_index + 1) % 5;
                    if (menu_item_index >= (menu_index == 0 ? 5 : 4))
                        menu_item_index = 0;
                    redraw = true;
                    break;
                }
                move_cursor(key.wVirtualKeyCode, shift);
                redraw = true;
                break;
            case VK_UP:
                if (show_diagnostics && diagnostic_index > 0) {
                    diagnostic_index--;
                    redraw = true;
                    break;
                }
                if (menu_open) {
                    int item_count = menu_index == 0 ? 5 : 4;
                    menu_item_index = (menu_item_index + item_count - 1) % item_count;
                    redraw = true;
                    break;
                }
                move_cursor(key.wVirtualKeyCode, shift);
                redraw = true;
                break;
            case VK_DOWN:
                if (show_diagnostics &&
                    diagnostic_index + 1 < diagnostics.count) {
                    diagnostic_index++;
                    redraw = true;
                    break;
                }
                if (menu_open) {
                    int item_count = menu_index == 0 ? 5 : 4;
                    menu_item_index = (menu_item_index + 1) % item_count;
                    redraw = true;
                    break;
                }
                move_cursor(key.wVirtualKeyCode, shift);
                redraw = true;
                break;
            case VK_HOME:
            case VK_END:
            case VK_PRIOR:
            case VK_NEXT:
                move_cursor(key.wVirtualKeyCode, shift);
                redraw = true;
                break;
            default:
                if (!ctrl && key.uChar.AsciiChar >= 32 && key.uChar.AsciiChar < 127) {
                    insert_text(buffer, key.uChar.AsciiChar);
                    redraw = true;
                }
                break;
        }
    }

    restore_console();
    free_history(&source_history);
    free_history(&target_history);
    free_buffer(&source);
    free_buffer(&target);
    return 0;
}
