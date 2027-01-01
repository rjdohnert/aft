#ifndef AFT_TEST_HARNESS_H
#define AFT_TEST_HARNESS_H

#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif

#include "aft_transpiler.h"
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <direct.h>
#define aft_test_mkdir(path) _mkdir(path)
#define aft_test_rmdir(path) _rmdir(path)
#else
#include <sys/stat.h>
#include <unistd.h>
#define aft_test_mkdir(path) mkdir(path, 0777)
#define aft_test_rmdir(path) rmdir(path)
#endif

typedef enum { LANG_PAS, LANG_BAS, LANG_FTN, LANG_CBL, LANG_M2, LANG_ADA } TestLang;

int check(const char *name, bool expected, const char *source,
          const char *required);
int compile_and_run(const char *name, TestLang lang, const char *source,
                    bool cpp_output, const char *expected_stdout);
int expect_error(const char *name, TestLang lang, const char *source);
int expect_pascal_error(const char *name, const char *source,
                        const char *required);
int compile_and_expect_failure(const char *name, bool cpp_output,
                               const char *source,
                               const char *expected_stderr);
int expect_cobol_diagnostic(const char *name, const char *source,
                            const char *required);
int expect_basic_diagnostic(const char *name, const char *source,
                            const char *required);
int expect_semantic_error(const char *name, TestLang lang, const char *source);

#endif
