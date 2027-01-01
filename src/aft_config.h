#ifndef AFT_CONFIG_H
#define AFT_CONFIG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

typedef enum {
    SOURCE_PASCAL,
    SOURCE_BASIC,
    SOURCE_FORTRAN,
    SOURCE_COBOL,
    SOURCE_MODULA2,
    SOURCE_ADA,
    SOURCE_UNKNOWN
} SourceLanguage;

typedef struct {
    bool cpp_output;
    SourceLanguage dialect;
    char compiler[256];
    char output[1024];
    char copy_paths[1024];
    bool output_set;
} ProjectConfig;

SourceLanguage aft_source_language(const char *path);
const char *aft_language_name(SourceLanguage language);
bool aft_parse_language(const char *text, SourceLanguage *language);

void aft_config_copy_setting(char *destination, size_t size, const char *source);
void aft_config_default(ProjectConfig *config);
void aft_config_apply_value(ProjectConfig *config, const char *key,
                            const char *value);
bool aft_config_load_manifest(const char *directory, ProjectConfig *config);
bool aft_config_manifest_is_json(const char *directory);
bool aft_config_persist_manifest(const char *directory,
                                 const ProjectConfig *config,
                                 const char *format);

char *aft_read_all_file(const char *path);
char *aft_read_all_stdin(void);
void aft_print_json_escaped(FILE *out, const char *text);

#endif
