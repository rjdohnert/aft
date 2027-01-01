#define _CRT_SECURE_NO_WARNINGS
#include "transpiler_internal.h"

#ifndef _WIN32
int aft_stricmp(const char *left, const char *right) {
    while (*left && *right &&
           tolower((unsigned char)*left) == tolower((unsigned char)*right)) {
        left++;
        right++;
    }
    return tolower((unsigned char)*left) - tolower((unsigned char)*right);
}

int aft_strnicmp(const char *left, const char *right, size_t count) {
    while (count-- > 0 && *left && *right) {
        int difference = tolower((unsigned char)*left) -
                         tolower((unsigned char)*right);
        if (difference) return difference;
        left++;
        right++;
    }
    return count == (size_t)-1 ? 0 :
           tolower((unsigned char)*left) - tolower((unsigned char)*right);
}
#endif

char *aft_strdup(const char *text) {
    if (!text) return NULL;
    size_t len = strlen(text);
    char *copy = malloc(len + 1);
    if (copy) memcpy(copy, text, len + 1);
    return copy;
}

char *aft_trim(char *text) {
    while (isspace((unsigned char)*text)) text++;
    char *end = text + strlen(text);
    while (end > text && isspace((unsigned char)end[-1])) end--;
    *end = '\0';
    return text;
}

void aft_str_copy(char *dst, size_t size, const char *src) {
    if (!dst || size == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    snprintf(dst, size, "%s", src);
}

bool aft_starts_with_kw(const char *text, const char *kw) {
    if (!text || !kw) return false;
    while (isspace((unsigned char)*text)) text++;
    size_t len = strlen(kw);
    if (_strnicmp(text, kw, len) != 0) return false;
    unsigned char next = (unsigned char)text[len];
    return !isalnum(next) && next != '_';
}

void aft_emit_init(Emitter *emitter, char *output, size_t capacity, bool cpp,
                   AftTranslationMetadata *meta) {
    memset(emitter, 0, sizeof(*emitter));
    emitter->output = output;
    emitter->capacity = capacity;
    emitter->cpp = cpp;
    emitter->indent = 1;
    emitter->current_line = 1;
    emitter->meta = meta;
    if (meta) memset(meta, 0, sizeof(*meta));
}

void aft_emit_text(Emitter *emitter, const char *format, ...) {
    if (!emitter->output || emitter->length >= emitter->capacity) return;
    size_t start = emitter->length;
    va_list args;
    va_start(args, format);
    int written = vsnprintf(emitter->output + emitter->length,
                            emitter->capacity - emitter->length, format, args);
    va_end(args);
    if (written > 0) {
        size_t amount = (size_t)written;
        size_t available = emitter->capacity - emitter->length - 1;
        if (amount >= available) emitter->overflow = true;
        emitter->length += amount < available ? amount : available;
        for (size_t i = start; i < emitter->length; i++) {
            if (emitter->output[i] == '\n') emitter->current_line++;
        }
    }
}

void aft_emit_indent(Emitter *emitter) {
    for (int i = 0; i < emitter->indent; i++) aft_emit_text(emitter, "    ");
}

void aft_emit_lines(Emitter *emitter, const char *const *lines, size_t count) {
    for (size_t i = 0; i < count; i++) aft_emit_text(emitter, "%s", lines[i]);
}

void aft_emit_map(Emitter *emitter, int source_line, int source_column,
                  int confidence) {
    aft_meta_mark(emitter->meta, source_line, source_column, confidence);
    if (!emitter->meta || source_line <= 0) return;
    AftTranslationMetadata *m = emitter->meta;
    if (m->count < 4096) {
        AftSourceMap *item = &m->items[m->count - 1];
        item->target_line = emitter->current_line;
    }
}

void aft_meta_mark(AftTranslationMetadata *meta, int source_line,
                   int source_column, int confidence) {
    if (!meta || source_line <= 0) return;
    AftTranslationMetadata *m = meta;
    if (confidence == 0) m->supported_statements++;
    else if (confidence == 1) m->approximate_statements++;
    else m->manual_statements++;

    if (m->count < 4096) {
        AftSourceMap *item = &m->items[m->count++];
        item->target_line = 0;
        item->source_line = source_line;
        item->source_column = source_column > 0 ? source_column : 1;
        item->confidence = confidence;
    }
}

void aft_diag_add(AftDiagnostics *diagnostics, AftDiagnosticLevel level,
                  int line, int column, const char *message) {
    if (!diagnostics || diagnostics->count >= AFT_MAX_DIAGNOSTICS) return;
    AftDiagnostic *item = &diagnostics->items[diagnostics->count++];
    item->level = level;
    item->source_line = line;
    item->source_column = column;
    strncpy(item->message, message, sizeof(item->message) - 1);
    item->message[sizeof(item->message) - 1] = '\0';
    if (level == AFT_DIAG_ERROR) diagnostics->errors++;
    else diagnostics->warnings++;
}

void aft_format_error(char *diagnostic, size_t size, int line,
                      const char *message) {
    snprintf(diagnostic, size, "Line %d: %s", line, message);
}

bool aft_validate_api_buffers(const char *source, char *output,
                              size_t output_size, char *diagnostic,
                              size_t diagnostic_size,
                              AftTranslationMetadata *meta) {
    if (meta) memset(meta, 0, sizeof(*meta));
    if (output && output_size > 0) output[0] = '\0';
    if (diagnostic && diagnostic_size > 0) diagnostic[0] = '\0';
    if (!source || !output || output_size == 0 || !diagnostic || diagnostic_size == 0) {
        if (diagnostic && diagnostic_size > 0)
            snprintf(diagnostic, diagnostic_size, "Invalid transpiler buffer argument.");
        return false;
    }
    return true;
}
