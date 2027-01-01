#ifndef TRANSPILER_INTERNAL_H
#define TRANSPILER_INTERNAL_H

#include "aft_transpiler.h"
#include <ctype.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef _WIN32
int aft_stricmp(const char *left, const char *right);
int aft_strnicmp(const char *left, const char *right, size_t count);
#define _stricmp aft_stricmp
#define _strnicmp aft_strnicmp
#endif

char *aft_strdup(const char *text);
char *aft_trim(char *text);
void aft_str_copy(char *dst, size_t size, const char *src);
bool aft_starts_with_kw(const char *text, const char *kw);

typedef struct {
    char *output;
    size_t capacity;
    size_t length;
    int indent;
    bool cpp;
    int current_line;
    AftTranslationMetadata *meta;
    bool overflow;
} Emitter;

void aft_emit_init(Emitter *emitter, char *output, size_t capacity, bool cpp,
                   AftTranslationMetadata *meta);
void aft_emit_text(Emitter *emitter, const char *format, ...);
void aft_emit_lines(Emitter *emitter, const char *const *lines, size_t count);
void aft_emit_indent(Emitter *emitter);
void aft_emit_map(Emitter *emitter, int source_line, int source_column,
                  int confidence);
void aft_meta_mark(AftTranslationMetadata *meta, int source_line,
                   int source_column, int confidence);
void aft_diag_add(AftDiagnostics *diagnostics, AftDiagnosticLevel level,
                  int line, int column, const char *message);
void aft_format_error(char *diagnostic, size_t size, int line,
                      const char *message);
bool aft_validate_api_buffers(const char *source, char *output,
                              size_t output_size, char *diagnostic,
                              size_t diagnostic_size,
                              AftTranslationMetadata *meta);

#endif
