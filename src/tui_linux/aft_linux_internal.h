#ifndef AFT_LINUX_INTERNAL_H
#define AFT_LINUX_INTERNAL_H

#define _POSIX_C_SOURCE 200809L
#include "aft_editor_state.h"
#include "aft_transpiler.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

typedef enum {
    LANG_PASCAL, LANG_BASIC, LANG_FORTRAN, LANG_COBOL, LANG_C, LANG_CPP
} Language;

typedef struct {
    char **lines;
    int count;
    int capacity;
    char path[1024];
    Language language;
    bool dirty;
    AftEditorState editor;
} Buffer;

typedef struct {
    int button;
    int x;
    int y;
    bool release;
} MouseEvent;

enum {
    KEY_UP = 1001, KEY_DOWN, KEY_RIGHT, KEY_LEFT, KEY_HOME, KEY_END,
    KEY_F1 = 1201, KEY_F2, KEY_F3, KEY_F4, KEY_F5, KEY_F6, KEY_F7,
    KEY_F8, KEY_F9, KEY_PASTE = 1300, KEY_MOUSE = 1301,
    KEY_UTF8 = 1302
};


extern struct termios saved_terminal;
extern Buffer source;
extern Buffer target;
extern AftDiagnostics diagnostics;
extern AftTranslationMetadata metadata;
extern int active;
extern int divider;
extern bool cpp_output;
extern bool running;
extern bool help;
extern bool show_about;
extern bool show_diagnostics;
extern bool menu;
extern int menu_column;
extern int menu_item;
extern int diagnostic_index;
extern char *clipboard;
extern char status[256];
extern int width;
extern int height;
extern MouseEvent mouse_event;
extern bool resizing_divider;
extern char input_utf8[5];
extern size_t input_utf8_length;
extern time_t last_edit;
extern time_t last_autosave;
extern char project_path[1024];
extern char project_files[128][1024];
extern int project_count;
extern int project_index;
extern char recent_files[8][1024];
extern int recent_count;

bool save_file(Buffer *buffer, const char *path, bool autosave);
bool load_file(const char *path, Buffer *buffer, bool recovery);
void save_session(void);
void load_session(void);
void save_recovery(void);
void recover_file(void);
void clear_recovery(void);
void selection_bounds(const Buffer *buffer, int *sr, int *sc, int *er, int *ec);
Language language_from_path(const char *path);
bool source_extension(const char *path);
int compare_project_path(const void *left, const void *right);
void add_recent(const char *path);
bool remember(Buffer *buffer);
void free_lines(Buffer *buffer);
int display_width(const char *text, int bytes);
void print_line(const Buffer *buffer, int row, int field_width, int bracket_col);
const char *language_name(Language language);
void config_path(char *path, size_t capacity, const char *name);
void reset_buffer(Buffer *buffer);
bool append_line(Buffer *buffer, const char *text);
void restore_terminal(void);
void signal_exit(int signal_number);
void init_terminal(void);
void load_config(void);
void save_config(void);
char *join_buffer(const Buffer *buffer);
void terminal_size(void);
void mark_edit(Buffer *buffer);
bool undo(Buffer *buffer);
bool redo(Buffer *buffer);
bool insert_bytes(Buffer *buffer, const char *text, size_t bytes);
bool delete_selection(Buffer *buffer);
bool paste_text(Buffer *buffer, const char *text);
void backspace(Buffer *buffer);
void split_line(Buffer *buffer);
void copy_to_clipboard(const Buffer *buffer);
bool find_text(Buffer *buffer, int direction);
bool prompt(const char *label, char *value, size_t capacity);
void transpile(void);
bool validate_target(void);
bool open_project(const char *folder);
void project_step(int direction);
void export_report(void);
void jump_diagnostic(void);
void jump_target_map(void);
int keycode(void);
void draw(void);
void ensure_cursor(Buffer *buffer);
void handle_mouse(void);
void new_file(void);
void replace_all(Buffer *buffer, const char *query, const char *replacement);
void autosave_if_needed(void);
void handle_normal_key(int key);
void handle_menu_key(int key);

#endif
