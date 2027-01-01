#ifndef PASCAL_INTERNAL_H
#define PASCAL_INTERNAL_H

#include "transpiler_internal.h"
#include <limits.h>

typedef enum {
    TK_EOF, TK_WORD, TK_NUMBER, TK_STRING, TK_CHAR, TK_ASSIGN, TK_EQ, TK_NE,
    TK_LE, TK_GE, TK_LT, TK_GT, TK_PLUS, TK_MINUS, TK_STAR, TK_SLASH,
    TK_LPAREN, TK_RPAREN, TK_LBRACKET, TK_RBRACKET, TK_COMMA, TK_SEMI,
    TK_COLON, TK_DOT, TK_DOTDOT, TK_CARET, TK_AT
} PascalTokenKind;

typedef struct {
    PascalTokenKind kind;
    char text[256];
    int line, column;
} PascalToken;

typedef enum {
    P_PROGRAM, P_BLOCK, P_DECL, P_CONST, P_TYPEDECL, P_TYPE, P_ROUTINE,
    P_PARAM, P_ASSIGN, P_CALL, P_EXPR, P_LITERAL, P_NAME, P_INDEX, P_FIELD,
    P_DEREF, P_UNARY, P_BINARY, P_IF, P_WHILE, P_REPEAT, P_FOR, P_CASE,
    P_CASE_ITEM, P_WITH, P_LABEL, P_GOTO, P_IO, P_NEW, P_DISPOSE, P_EXIT,
    P_SET
} PascalNodeKind;

typedef enum {
    PT_INVALID, PT_INTEGER, PT_REAL, PT_BOOLEAN, PT_CHAR, PT_STRING,
    PT_ENUM, PT_SUBRANGE, PT_SET, PT_ARRAY, PT_RECORD, PT_POINTER, PT_FILE,
    PT_NAMED, PT_OPEN_ARRAY, PT_VARIANT
} PascalTypeKind;

typedef struct PascalAst PascalAst;
struct PascalAst {
    PascalNodeKind kind;
    PascalToken token;
    char name[256], value[256], op[8];
    int line, column;
    PascalAst *a, *b, *c, *d, *next;
    int low[8], high[8], dimensions;
    PascalTypeKind type_kind;
    bool by_ref, is_function, forward, external, downto, otherwise;
    char external_name[256], calling[32];
};

typedef struct {
    const char *input, *cursor;
    int line, column;
    PascalToken token;
    char *diagnostic;
    size_t diagnostic_size;
    bool failed;
    int loop_depth;
    bool io_check_off;
} PascalParser;

typedef struct PascalSymbol PascalSymbol;
struct PascalSymbol {
    char name[128];
    const PascalAst *node;
    const PascalAst *type;
    PascalTypeKind kind;
    bool array, file, record, by_ref, function;
    int low[8], high[8], dimensions;
    int scope;
};

typedef struct {
    PascalSymbol items[256];
    int count;
    int depth;
    const PascalAst *with_base;
} PascalSymbols;

typedef struct {
    Emitter *out;
    const PascalSymbols *symbols;
    const PascalAst *scope;
    int label_counter;
    int loop_label;
    const PascalAst *with_expr;
} PascalEmit;


void pas_free(PascalAst *n);
void pas_next(PascalParser *p);
PascalAst *pas_program(PascalParser *p);

void pas_build_semantics(PascalAst *root, AftDiagnostics *d);
const PascalAst *pas_resolve_type(const PascalSymbols *s, const PascalAst *t);
const PascalSymbol *pas_find(const PascalSymbols *s, const char *name);
void pas_add_symbol(PascalSymbols *s, const char *name, const PascalAst *node, const PascalAst *type, int scope);
void pas_collect_scope(PascalSymbols *s, const PascalAst *decls, int scope);
const PascalAst *pas_record_field_type(const PascalSymbols *s, const PascalAst *record, const char *field);
PascalTypeKind pas_type_kind(const PascalSymbols *s, const PascalAst *t);
bool pas_set_limits(const PascalSymbols *s, const PascalAst *t, int *low, int *high);
PascalTypeKind pas_expr_type(const PascalSymbols *s, const PascalAst *n);
const PascalAst *pas_lvalue_type(const PascalSymbols *s, const PascalAst *n);

#endif
