#ifndef FORTRAN_INTERNAL_H
#define FORTRAN_INTERNAL_H

#include "transpiler_internal.h"

typedef enum {
    FT_DECL,
    FT_DATA,
    FT_ASSIGN,
    FT_CALL,
    FT_PRINT,
    FT_READ,
    FT_OPEN,
    FT_CLOSE,
    FT_IF,
    FT_SELECT,
    FT_CASE,
    FT_DO,
    FT_WHILE,
    FT_EXIT,
    FT_CYCLE,
    FT_STOP,
    FT_RETURN,
    FT_GOTO,
    FT_COMPUTED_GOTO,
    FT_ARITH_IF,
    FT_FORMAT,
    FT_USE,
    FT_TYPE_DEF,
    FT_ALLOCATE,
    FT_DEALLOCATE,
    FT_CONTINUE
} FortranKind;

typedef enum {
    FT_TYPE_INT,
    FT_TYPE_INT64,
    FT_TYPE_REAL,
    FT_TYPE_DOUBLE,
    FT_TYPE_COMPLEX,
    FT_TYPE_LOGICAL,
    FT_TYPE_CHAR,
    FT_TYPE_DERIVED
} FortranType;

typedef enum {
    FT_INTENT_NONE,
    FT_INTENT_IN,
    FT_INTENT_OUT,
    FT_INTENT_INOUT
} FortranIntent;

typedef struct {
    char name[128];
    FortranType type;
    int char_len;
    int dims;
    char lower[4][64];
    char upper[4][64];
    bool is_param;
    bool is_const;
    bool is_ptr;
    bool is_allocatable;
    bool has_const_val;
    int const_val;
    char derived_type[128];
    FortranIntent intent;
} FortranSymbol;

typedef struct {
    FortranSymbol items[512];
    int count;
} FortranSymTable;

typedef struct {
    char *text;
    int line;
    int label;
} FortranLine;

typedef struct FortranNode {
    FortranKind kind;
    int line;
    int label;
    int target_label;
    bool is_elseif;
    bool is_const_decl;
    bool is_allocatable;
    bool is_default_case;
    FortranIntent intent;
    int char_len;
    int kind_bytes;
    char type[32];
    char derived_type[128];
    char names[512];
    char expression[512];
    char limit[512];
    char step[64];
    char variable[128];
    char format[128];
    char unit_expr[64];
    char status[64];
    char iostat_var[128];
    char end_label[32];
    struct FortranNode *body;
    struct FortranNode *else_body;
    struct FortranNode *next;
} FortranNode;

typedef enum {
    FT_UNIT_PROGRAM,
    FT_UNIT_SUBROUTINE,
    FT_UNIT_FUNCTION,
    FT_UNIT_MODULE
} FortranUnitKind;

typedef struct {
    int label;
    char format[128];
} FortranFormat;

typedef struct FortranUnit {
    FortranUnitKind kind;
    char name[128];
    char result_name[128];
    FortranType return_type;
    int return_char_len;
    char params[32][128];
    int param_count;
    bool implicit_none;
    FortranSymTable syms;
    FortranFormat formats[64];
    int format_count;
    FortranNode *body;
    int line;
    struct FortranUnit *next;
} FortranUnit;


FortranNode *fortran_node(FortranKind kind, int line);
void free_fortran_nodes(FortranNode *node);
void free_fortran_units(FortranUnit *unit);
bool fortran_copy_checked(char *dst, size_t dst_size, const char *src, int line, char *diagnostic, size_t diagnostic_size);
bool expr_is_string_term(const char *s, const FortranSymTable *syms);
int expr_split_args(const char *start, char args[8][512], const char **after);
const FortranSymbol *fortran_sym_find(const FortranSymTable *syms, const char *name);
const FortranUnit *fortran_unit_find(const FortranUnit *units, const char *name);
const char *fortran_ctype(FortranType type);
FortranType fortran_parse_type(const char *type_name, int kind_bytes);
bool fortran_sym_add(FortranSymTable *syms, const FortranSymbol *sym);
bool fortran_starts_with_kw(const char *text, const char *kw);
char *fortran_find_matching_paren(char *open_paren);
bool fortran_preprocess_lines(const char *source, FortranLine **out_lines, int *out_count, bool *out_fixed, char *diagnostic, size_t diagnostic_size);
void fortran_free_lines(FortranLine *lines, int count);
const char *fortran_unsupported_reason(const char *text);
FortranUnit *parse_fortran_units(FortranLine *lines, int count, char *diagnostic, size_t diagnostic_size);
bool fortran_parse_and_validate(const char *source, FortranUnit **out_units, bool *out_fixed, AftDiagnostics *semantics);
bool fortran_is_int_lit(const char *s, int *out_val);
bool fortran_resolve_bound(const char *s, const FortranSymTable *syms, int *out_val);
void fortran_emit_expr(Emitter *emitter, const char *text, const FortranSymTable *syms, const FortranUnit *units);
void fortran_emit_expr_ex(Emitter *emitter, const char *text, const FortranSymTable *syms, const FortranUnit *units, int line, const char *idx_var);

#endif
