#ifndef AFT_TRANSPILER_H
#define AFT_TRANSPILER_H

#include <stdbool.h>
#include <stddef.h>

#define AFT_MAX_DIAGNOSTICS 256

typedef enum {
    AFT_DIAG_ERROR,
    AFT_DIAG_WARNING
} AftDiagnosticLevel;

typedef struct {
    AftDiagnosticLevel level;
    int source_line;
    int source_column;
    char message[512];
} AftDiagnostic;

typedef struct {
    AftDiagnostic items[AFT_MAX_DIAGNOSTICS];
    int count;
    int errors;
    int warnings;
} AftDiagnostics;

typedef struct {
    int target_line;
    int source_line;
    int source_column;
    int confidence;
} AftSourceMap;

typedef struct {
    AftSourceMap items[4096];
    int count;
    int supported_statements;
    int approximate_statements;
    int manual_statements;
} AftTranslationMetadata;

typedef enum {
    AFT_CONFIDENCE_SUPPORTED = 0,
    AFT_CONFIDENCE_APPROXIMATE = 1,
    AFT_CONFIDENCE_MANUAL = 2
} AftConfidence;

bool aft_transpile_pascal(
    const char *source,
    bool cpp_output,
    char *output,
    size_t output_size,
    char *diagnostic,
    size_t diagnostic_size);

bool aft_transpile_basic(
    const char *source,
    bool cpp_output,
    char *output,
    size_t output_size,
    char *diagnostic,
    size_t diagnostic_size);

bool aft_transpile_fortran(
    const char *source,
    bool cpp_output,
    char *output,
    size_t output_size,
    char *diagnostic,
    size_t diagnostic_size);

bool aft_transpile_cobol(
    const char *source,
    bool cpp_output,
    char *output,
    size_t output_size,
    char *diagnostic,
    size_t diagnostic_size);

bool aft_transpile_pascal_ex(
    const char *source,
    bool cpp_output,
    char *output,
    size_t output_size,
    char *diagnostic,
    size_t diagnostic_size,
    AftTranslationMetadata *meta);

bool aft_transpile_pascal_path_ex(
    const char *source,
    const char *source_path,
    bool cpp_output,
    char *output,
    size_t output_size,
    char *diagnostic,
    size_t diagnostic_size,
    AftTranslationMetadata *meta);

bool aft_transpile_basic_ex(
    const char *source,
    bool cpp_output,
    char *output,
    size_t output_size,
    char *diagnostic,
    size_t diagnostic_size,
    AftTranslationMetadata *meta);

bool aft_transpile_fortran_ex(
    const char *source,
    bool cpp_output,
    char *output,
    size_t output_size,
    char *diagnostic,
    size_t diagnostic_size,
    AftTranslationMetadata *meta);

bool aft_transpile_cobol_ex(
    const char *source,
    bool cpp_output,
    char *output,
    size_t output_size,
    char *diagnostic,
    size_t diagnostic_size,
    AftTranslationMetadata *meta);

bool aft_transpile_cobol_path_ex(
    const char *source,
    const char *source_path,
    bool cpp_output,
    char *output,
    size_t output_size,
    char *diagnostic,
    size_t diagnostic_size,
    AftTranslationMetadata *meta);

void aft_collect_pascal_diagnostics(
    const char *source,
    AftDiagnostics *diagnostics);

void aft_collect_basic_diagnostics(
    const char *source,
    AftDiagnostics *diagnostics);

void aft_collect_fortran_diagnostics(
    const char *source,
    AftDiagnostics *diagnostics);

void aft_collect_cobol_diagnostics(
    const char *source,
    AftDiagnostics *diagnostics);

bool aft_transpile_modula2(
    const char *source,
    bool cpp_output,
    char *output,
    size_t output_size,
    char *diagnostic,
    size_t diagnostic_size);

bool aft_transpile_modula2_ex(
    const char *source,
    bool cpp_output,
    char *output,
    size_t output_size,
    char *diagnostic,
    size_t diagnostic_size,
    AftTranslationMetadata *meta);

void aft_collect_modula2_diagnostics(
    const char *source,
    AftDiagnostics *diagnostics);

bool aft_transpile_ada(
    const char *source,
    bool cpp_output,
    char *output,
    size_t output_size,
    char *diagnostic,
    size_t diagnostic_size);

bool aft_transpile_ada_ex(
    const char *source,
    bool cpp_output,
    char *output,
    size_t output_size,
    char *diagnostic,
    size_t diagnostic_size,
    AftTranslationMetadata *meta);

void aft_collect_ada_diagnostics(
    const char *source,
    AftDiagnostics *diagnostics);

#endif
