#ifndef BASIC_INTERNAL_H
#define BASIC_INTERNAL_H

#include "transpiler_internal.h"
#include <limits.h>
#include <stdint.h>

typedef enum {
    BK_ASSIGN, BK_DIM, BK_PRINT, BK_INPUT, BK_IF, BK_FOR, BK_WHILE, BK_DO,
    BK_GOTO, BK_GOSUB, BK_RETURN, BK_END, BK_DATA, BK_READ, BK_RESTORE,
    BK_ON, BK_SWAP, BK_ERASE, BK_OPEN, BK_CLOSE, BK_FIELD, BK_GET, BK_PUT, BK_CALL,
    BK_SUB, BK_FUNCTION, BK_DEF, BK_EXIT, BK_ERROR, BK_RESUME, BK_OPTION,
    BK_SELECT, BK_CASE, BK_SEEK, BK_LOCK, BK_UNLOCK, BK_REDIM, BK_RAW
} BasicKind;

typedef struct BasicNode {
    BasicKind kind;
    int line;
    int label;
    int emit_id;
    char a[768];
    char b[768];
    char c[192];
    char d[192];
    struct BasicNode *body;
    struct BasicNode *otherwise;
    struct BasicNode *next;
} BasicNode;

typedef struct {
    char *text;
    int source_line;
    int label;
} BasicLine;

void basic_free_lines(BasicLine *lines, int count);

typedef struct {
    char name[128];
    bool string;
    int dims;
} BasicArrayInfo;

typedef struct {
    char name[128];
    char type;
    bool string;
    int string_size;
    int decimal_scale;
    char udt[128];
    bool global;
} BasicVarInfo;

typedef struct {
    char name[128];
    char type[128];
    int dimensions;
    int bound[8];
    int string_size;
    int decimal_scale;
} BasicUdtField;

typedef struct {
    char name[128];
    BasicUdtField fields[32];
    int field_count;
    size_t codec_size;
    int line;
} BasicUdt;

extern BasicUdt basic_udts[32];
extern int basic_udt_count;
extern char basic_deftype[26];

typedef struct {
    char name[128];
    bool function;
    bool string_result;
    const BasicNode *node;
} BasicProcInfo;

typedef struct {
    const BasicNode *node;
    char name[128];
    char params[32][160];
    char param_types[32][128];
    int param_count;
    bool byref[32];
    bool arrays[32];
    bool has_default[32];
    char defaults[32][160];
} BasicProcSignature;

extern char basic_active_result[128];
extern BasicProcInfo basic_procs[128];
extern int basic_proc_count;
extern BasicNode *basic_resume_root;
extern BasicNode *basic_program_root;
void basic_ident_lvalue(const char *, char *, size_t, bool *, char *);
extern int basic_active_do[64], basic_active_do_count;
extern int basic_active_for[64], basic_active_for_count;
extern int basic_loop_id;
bool basic_split_top_level(const char *text, char parts[][512],
                                  int *part_count, int limit);
void basic_copy(char *dst, size_t n, const char *src);
bool basic_kw(const char *s, const char *kw);
const char *basic_find_kw(const char *s, const char *kw);
void basic_ident(const char *in, char *out, size_t out_size,
                        bool *string, char *numeric_type);
void basic_ident_lvalue(const char *in, char *out, size_t out_size,
                               bool *string, char *numeric_type);
bool basic_parse_proc_signature(const BasicNode *node,
                                       BasicProcSignature *sig);


const BasicUdt *basic_udt_find(const char *name);
int basic_primitive_size(const char *type, int fixed, int seen, size_t *nested);
bool basic_finalize_udts(char *diag, size_t ds);
void basic_type_key(const char *in, char *out, size_t n);
bool basic_collect_udts(BasicLine *lines, int count, char *diag, size_t ds);
const BasicUdt *basic_variable_udt_name(const char *name, BasicNode *root);
bool basic_is_typed_dim(const char *name, BasicNode *root);
int basic_fixed_decimal_scale(const char *lvalue);
int basic_fixed_string_size(const char *lvalue);
BasicNode *bn_new(BasicKind kind, int line, int label);
void bn_free(BasicNode *n);
bool basic_var_list_contains(const BasicVarInfo *vars, int count, const char *name);
bool basic_split_lines(const char *source, BasicLine *lines, int *count, char **storage, char *diag, size_t ds);
BasicNode *basic_parse_list(BasicLine *lines, int count, int *at, const char *stop1, const char *stop2, BasicNode **close_node, char *diag, size_t ds);
bool basic_identifier_char(char c);
bool basic_is_closer(const char *s, const char *word);
BasicNode *basic_parse_one(BasicLine *line, char *diag, size_t ds);

void basic_collect_dims(BasicNode *n, BasicArrayInfo *arrays, int *count);
bool basic_validate_dims(BasicNode *n, char *diag, size_t ds);
void basic_collect_vars(BasicNode *n, BasicVarInfo *vars, int *count, bool globals);
void basic_collect_shared(BasicNode *n, BasicVarInfo *vars, int *count);
bool basic_validate_arrays(BasicNode *n, const BasicArrayInfo *arrays, int count, char *diag, size_t ds);
bool basic_validate_labels(BasicNode *n, BasicLine *lines, int count, char *diag, size_t ds);
void basic_targets(BasicNode *n, int *targets, int *count, bool *gosub);
BasicProcSignature *basic_find_proc_signature(const char *name);
bool basic_collect_procs(BasicNode *n, char *diag, size_t ds);
bool basic_validate_calls(BasicNode *n, char *diag, size_t ds);
bool basic_validate_declarations(BasicNode *n, char *diag, size_t ds);
bool basic_validate_io(BasicNode *n, char *diag, size_t ds);
bool basic_count_data_items(BasicNode *n, int *count, int *bad_line);
int basic_is_array(const BasicArrayInfo *arrays, int count, const char *name);
const BasicArrayInfo *basic_array_find(const BasicArrayInfo *arrays, int count, const char *name, int *dims);
bool basic_label_exists(BasicLine *lines, int count, int label);
bool basic_proc_param(const char *signature, const char *name);
void basic_emit_args(Emitter *e, const char *text, const BasicArrayInfo *arrays, int array_count);
void basic_condition(Emitter *e, const char *s, const BasicArrayInfo *arrays, int array_count);
void basic_expr(Emitter *e, const char *s, bool condition, const BasicArrayInfo *arrays, int array_count);
void basic_emit_lvalue(Emitter *e, const char *lhs, const BasicArrayInfo *arrays, int array_count);
void basic_emit_call(Emitter *e, const char *text, const BasicArrayInfo *arrays, int ac);

#endif
