#ifndef COBOL_INTERNAL_H
#define COBOL_INTERNAL_H

#include "transpiler_internal.h"
#include <stdint.h>

typedef enum {
    CB_DATA,
    CB_PARAGRAPH,
    CB_DISPLAY,
    CB_ACCEPT,
    CB_MOVE,
    CB_COMPUTE,
    CB_ADD,
    CB_SUBTRACT,
    CB_MULTIPLY,
    CB_DIVIDE,
    CB_PERFORM,
    CB_PERFORM_UNTIL,
    CB_PERFORM_VARYING,
    CB_ENDPERFORM,
    CB_SEARCH,
    CB_SEARCH_ALL,
    CB_ENDSEARCH,
    CB_AT_END,
    CB_EVALUATE,
    CB_WHEN,
    CB_WHEN_OTHER,
    CB_END_EVALUATE,
    CB_IF,
    CB_ELSE,
    CB_ENDIF,
    CB_STOP,
    CB_GOTO,
    CB_EXIT,
    CB_CONTINUE,
    CB_STRING,
    CB_UNSTRING,
    CB_INSPECT,
    CB_INITIALIZE,
    CB_SET,
    CB_MOVE_CORRESPONDING,
    CB_CALL,
    CB_GOBACK,
    CB_OPEN,
    CB_CLOSE,
    CB_READ,
    CB_WRITE,
    CB_REWRITE,
    CB_DELETE,
    CB_START,
    CB_RELEASE,
    CB_RETURN,
    CB_SORT,
    CB_MERGE,
    CB_ENDREAD,
    CB_ENDWRITE,
    CB_ENDREWRITE,
    CB_ENDCALL,
    CB_ENDSTART,
    CB_ENDDELETE,
    CB_ENDUNSTRING,
    CB_ENDRETURN,
    CB_FILE
} CobolKind;

typedef struct CobolNode {
    CobolKind kind;
    int line;
    int column;
    int level;
    char name[128];
    char value[512];
    char name2[128];
    char value2[512];
    char value3[512];
    char type[32];
    int size;
    int decimal_scale;
    int picture_digits;
    char picture[64];
    int repeat_count;
    int occurs;
    int occurs_min;
    int occurs_max;
    int storage_size;
    int overlay_id;
    bool overlay_primary;
    bool redefines;
    bool variable_occurs;
    bool condition_not;
    char redefines_name[128];
    bool is_group;
    bool is_edited;
    bool blank_when_zero;
    bool sign_leading;
    bool sign_trailing;
    bool condition;
    char usage[32];
    bool no_advance;
    bool test_after;
    bool is_section;
    bool linkage;
    bool rounded;
    int key_offset;
    int key_size;
    char organization[32];
    char file_name[128];
    struct CobolNode *parent;
    struct CobolNode *child;
    struct CobolNode *last_child;
    struct CobolNode *sibling;
    struct CobolNode *next;
} CobolNode;


extern bool cobol_in_linkage_section;
extern int cobol_parse_column;
extern char cobol_current_file[128];
extern char cobol_copy_paths[8][1024];
extern int cobol_copy_path_count;
extern char cobol_copy_config_root[1200];
extern char cobol_program_id[128];
extern char cobol_procedure_using[16][128];
extern int cobol_procedure_using_count;
extern char cobol_preprocessor_symbols[256][128];
extern int cobol_preprocessor_symbol_count;
extern char cobol_replace_from[128][128];
extern char cobol_replace_to[128][128];
extern int cobol_replace_count;
extern int cobol_preprocessor_skip_depth;
extern bool cobol_preprocessor_skip[64];

typedef struct {
    char *text;
    size_t length;
    size_t capacity;
} CobolBuffer;


CobolNode *cobol_node(CobolKind kind, int line);
void free_cobol(CobolNode *node);
char *cobol_name(char *input);
bool cobol_word(const char *text, const char *word, const char **rest);
const char *cobol_find_word(const char *text, const char *word);
int cobol_picture_size(const char *picture);
int cobol_picture_storage_size(const char *picture);
int cobol_picture_scale(const char *picture);
void cobol_link_data(CobolNode *head);
void cobol_layout_data(CobolNode *head);
void cobol_resolve_file_keys(CobolNode *head);
bool cobol_parse_line(char *line, int number, int column, CobolNode **head, CobolNode **tail, bool *procedure, char *diagnostic, size_t diagnostic_size);
bool cobol_preprocess(const char *source, const char *base_dir, CobolBuffer *output, char *diagnostic, size_t diagnostic_size, int depth);
bool cobol_parse_source(const char *source, CobolNode **head, CobolNode **tail, bool *procedure, char *diagnostic, size_t diagnostic_size);
void cobol_load_copy_paths(const char *base_dir);
bool cobol_buffer_append(CobolBuffer *buffer, const char *text, size_t length);
const char *cobol_find_ci(const char *text, const char *needle);
const CobolNode *cobol_find_data(const CobolNode *list, const char *name);
bool cobol_is_occurs_index(const CobolNode *list, const char *name);
void cobol_validate(CobolNode *head, AftDiagnostics *diagnostics);

extern char evaluate_subjects[8][256];
extern bool evaluate_has_when[8];
extern const CobolNode *evaluate_subject_data[8];
extern int evaluate_depth;
extern bool cobol_emit_main;
extern char cobol_exit_continuation[128];
extern const CobolNode *search_skip_until;
extern char perform_conditions[16][512];
extern char perform_increments[16][256];
extern bool perform_post_test[16];
extern int perform_group_count[16];
extern int perform_depth;

void cobol_emit_value(Emitter *emitter, const char *value);
void cobol_emit_data_ref(Emitter *emitter, const CobolNode *node);
void cobol_emit_data_declaration(Emitter *emitter, const CobolNode *node, bool standalone);
void cobol_emit_decimal_expr(Emitter *emitter, const char *text, const CobolNode *data_list);
void cobol_emit_condition(Emitter *emitter, const char *cond, const CobolNode *data_list);
void cobol_emit_display(Emitter *emitter, const char *expr, const CobolNode *data_list, bool cpp_output, bool no_advance, bool error_stream);
void cobol_emit_ref(Emitter *emitter, const CobolNode *list, const char *reference);
void cobol_emit_initialize_ex(Emitter *emitter, const CobolNode *item, const char *num_val, const char *alpha_val);
void cobol_emit_initialize(Emitter *emitter, const CobolNode *item);
void cobol_emit_evaluate_match(Emitter *emitter, const char *subjects, const char *values, const CobolNode *data_list);
const CobolNode *cobol_first_file(const CobolNode *list);
void cobol_emit_file_status(Emitter *emitter, const CobolNode *file, const CobolNode *data_list, const char *value);
void cobol_emit_file_path(Emitter *emitter, const CobolNode *file, const CobolNode *data_list);
const char *cobol_find_data_cursor(const char *text);

#endif
