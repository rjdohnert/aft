#ifndef AFT_WIN_INTERNAL_H
#define AFT_WIN_INTERNAL_H

#include <ctype.h>
#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include "aft_transpiler.h"
#include "aft_platform.h"

#define INITIAL_LINE_CAPACITY 64
#define INITIAL_TEXT_CAPACITY 256
#define MAX_OUTPUT_BYTES (4 * 1024 * 1024)
#define MAX_SCREEN_WIDTH 512
#define MAX_SCREEN_HEIGHT 256
#define APP_NAME "AFT - Automated Format Translator"
#define AFT_VERSION "28.3.3"
#define AFT_COPYRIGHT "Copyright (C) 2003 - 2026 Roberto J Dohnert"
#define MAX_PROJECT_FILES 256
#define HISTORY_LIMIT 32

typedef enum {
    LANG_FORTRAN, LANG_PASCAL, LANG_BASIC, LANG_COBOL, LANG_C, LANG_CPP
} LangType;

typedef struct {
    char **lines;
    int line_count;
    int line_capacity;
    char filename[MAX_PATH];
    LangType lang;
    int row;
    int col;
    int scroll_row;
    int scroll_col;
    bool dirty;
    int selection_row;
    int selection_col;
    bool selecting;
} Buffer;

typedef struct {
    char **lines;
    int line_count;
    int row;
    int col;
    bool dirty;
} BufferSnapshot;

typedef struct {
    BufferSnapshot entries[HISTORY_LIMIT];
    int count;
    int position;
} History;

extern Buffer source, target;
extern History source_history, target_history;
extern AftTranslationMetadata last_meta;
extern int active_pane;
extern LangType output_lang;
extern bool show_help, show_about, show_diagnostics;
extern AftDiagnostics diagnostics;
extern int diagnostic_index;
extern char search_query[128];
extern bool project_mode;
extern char project_path[MAX_PATH];
extern char project_files[MAX_PROJECT_FILES][MAX_PATH];
extern int project_file_count, project_index;
extern int menu_index, menu_item_index;
extern bool menu_open;
extern char status[256];
extern int screen_width, screen_height;
extern HANDLE console_out, console_in;
extern CHAR_INFO frame[MAX_SCREEN_WIDTH * MAX_SCREEN_HEIGHT];
extern DWORD original_input_mode, original_output_mode;
extern CONSOLE_SCREEN_BUFFER_INFO original_console_info;
extern CONSOLE_CURSOR_INFO original_cursor_info;

const char *language_name(LangType lang);
LangType language_from_filename(const char *path);
Buffer *active_buffer(void);
void reset_buffer(Buffer *buffer);
void free_buffer(Buffer *buffer);
void free_history(History *history);
bool reserve_lines(Buffer *buffer, int required);
bool reserve_text(char **line, size_t required);
bool set_line(Buffer *buffer, int row, const char *text);
bool append_line(Buffer *buffer, const char *text);
bool insert_line(Buffer *buffer, int row, const char *text);
void remove_line(Buffer *buffer, int row);
void clear_selection(Buffer *buffer);
void selection_bounds(const Buffer *buffer, int *start_row, int *start_col,
                      int *end_row, int *end_col);
void delete_selection(Buffer *buffer);
bool copy_selection_to_clipboard(const Buffer *buffer);
void paste_from_clipboard(Buffer *buffer);
void free_snapshot(BufferSnapshot *snapshot);
void capture_buffer(const Buffer *buffer, BufferSnapshot *snapshot);
void restore_snapshot(Buffer *buffer, const BufferSnapshot *snapshot);
void remember_buffer(Buffer *buffer);
bool undo_buffer(Buffer *buffer);
bool redo_buffer(Buffer *buffer);
void insert_text(Buffer *buffer, char value);
void backspace(Buffer *buffer);
void delete_char(Buffer *buffer);
void split_line(Buffer *buffer);
void clamp_buffer(Buffer *buffer, int rows, int columns);
bool find_text(Buffer *buffer, const char *query, bool advance);
int replace_all(Buffer *buffer, const char *query, const char *replacement);

void update_screen_size(void);
void init_console(void);
void restore_console(void);
void clear_frame(WORD attributes);
void put_char(int x, int y, char value, WORD attributes);
void put_text(int x, int y, const char *text, int width, WORD attributes);
void fill_bar(int y, const char *text, WORD attributes);
void draw_ui(void);

bool confirm_prompt(const char *message);
bool save_changes_if_needed(Buffer *buffer);
bool path_prompt(const char *label, char *path, size_t path_size);
void move_cursor(WORD key, bool extend_selection);
bool scroll_with_mouse(const MOUSE_EVENT_RECORD *mouse);

char *read_dynamic_line(FILE *file);
bool load_file(const char *path, Buffer *buffer);
bool save_file(Buffer *buffer, const char *path);

bool load_project(const char *folder);
bool open_project_file(int index);
bool validate_target(void);
bool export_conversion_report(void);
void load_pascal_sample(void);
char *buffer_text(const Buffer *buffer);
void target_from_text(const char *text);
void transpile(void);

#endif
