#define _POSIX_C_SOURCE 200809L
#define _CRT_SECURE_NO_WARNINGS
#include "test_harness.h"

int check(const char *name, bool expected, const char *source,
          const char *required) {
    static char output[131072];
    char diagnostic[512];
    AftTranslationMetadata meta;
    bool actual = aft_transpile_pascal_ex(
        source, true, output, sizeof(output), diagnostic, sizeof(diagnostic),
        &meta);
    if (actual != expected ||
        (actual && required && !strstr(output, required)) ||
        (actual && meta.supported_statements == 0)) {
        fprintf(stderr, "%s failed: %s\n%s\n", name, diagnostic, output);
        return 1;
    }
    return 0;
}

int compile_and_run(const char *name, TestLang lang, const char *source,
                    bool cpp_output, const char *expected_stdout) {
    if (getenv("AFT_TEST_TRACE")) fprintf(stderr, "RUN %s\n", name);
    static char output[49152];
    char diagnostic[512];
    AftTranslationMetadata meta;
    bool ok = false;
    if (lang == LANG_PAS)
        ok = aft_transpile_pascal_ex(source, cpp_output, output, sizeof(output),
                                     diagnostic, sizeof(diagnostic), &meta);
    else if (lang == LANG_BAS)
        ok = aft_transpile_basic_ex(source, cpp_output, output, sizeof(output),
                                    diagnostic, sizeof(diagnostic), &meta);
    else if (lang == LANG_FTN)
        ok = aft_transpile_fortran_ex(source, cpp_output, output, sizeof(output),
                                      diagnostic, sizeof(diagnostic), &meta);
    else if (lang == LANG_M2)
        ok = aft_transpile_modula2_ex(source, cpp_output, output, sizeof(output),
                                      diagnostic, sizeof(diagnostic), &meta);
    else if (lang == LANG_ADA)
        ok = aft_transpile_ada_ex(source, cpp_output, output, sizeof(output),
                                  diagnostic, sizeof(diagnostic), &meta);
    else
        ok = aft_transpile_cobol_ex(source, cpp_output, output, sizeof(output),
                                    diagnostic, sizeof(diagnostic), &meta);
    if (getenv("AFT_TEST_TRACE")) fprintf(stderr, "TRANSLATED %s %d\n", name, ok);

    if (!ok) {
        fprintf(stderr, "%s transpile failed: %s\n", name, diagnostic);
        return 1;
    }
    if (meta.manual_statements != 0 ||
        meta.supported_statements + meta.approximate_statements == 0 ||
        meta.count == 0) {
        fprintf(stderr, "%s invalid translation metadata: supported=%d approximate=%d manual=%d count=%d\n",
                name, meta.supported_statements, meta.approximate_statements,
                meta.manual_statements, meta.count);
        return 1;
    }

    char src_path[260], exe_path[260], out_path[260], cmd[1024];
#ifdef _WIN32
    snprintf(src_path, sizeof(src_path), "%s.%s", name,
             cpp_output ? "cpp" : "c");
    snprintf(exe_path, sizeof(exe_path), "%s.exe", name);
    snprintf(out_path, sizeof(out_path), "%s.txt", name);
#else
    snprintf(src_path, sizeof(src_path), "bin/%s.%s", name,
             cpp_output ? "cpp" : "c");
    snprintf(exe_path, sizeof(exe_path), "bin/%s.out", name);
    snprintf(out_path, sizeof(out_path), "bin/%s.txt", name);
#endif

    FILE *f = fopen(src_path, "w");
    if (!f) return 1;
    fputs(output, f);
    fclose(f);

#ifdef _WIN32
    snprintf(cmd, sizeof(cmd), "%s \"%s\" -o \"%s\"",
             cpp_output
                 ? "clang++ -D_ALLOW_COMPILER_AND_STL_VERSION_MISMATCH"
                 : "clang",
             src_path, exe_path);
#else
    snprintf(cmd, sizeof(cmd), "%s -x %s \"%s\" -o \"%s\" -lm",
             cpp_output ? "c++" : "cc", cpp_output ? "c++" : "c",
             src_path, exe_path);
#endif
    if (system(cmd) != 0) {
        fprintf(stderr, "%s compile failed:\n%s\n", name, output);
        remove(src_path);
        return 1;
    }

#ifdef _WIN32
    snprintf(cmd, sizeof(cmd), "%s > %s", exe_path, out_path);
#else
    snprintf(cmd, sizeof(cmd), "\"./%s\" > \"%s\"", exe_path, out_path);
#endif
    int rc = system(cmd);
    char actual[1024] = {0};
    FILE *outf = fopen(out_path, "r");
    if (outf) {
        size_t n = fread(actual, 1, sizeof(actual) - 1, outf);
        actual[n] = '\0';
        fclose(outf);
    }
    remove(src_path);
    remove(exe_path);
    remove(out_path);

    if (rc != 0 || !strstr(actual, expected_stdout)) {
        fprintf(stderr, "%s runtime mismatch (rc=%d): expected '%s', got '%s'\n",
                name, rc, expected_stdout, actual);
        return 1;
    }
    return 0;
}

int expect_error(const char *name, TestLang lang, const char *source) {
    static char output[131072];
    char diagnostic[512] = {0};
    bool ok = false;
    if (lang == LANG_PAS)
        ok = aft_transpile_pascal(source, true, output, sizeof(output),
                                  diagnostic, sizeof(diagnostic));
    else if (lang == LANG_BAS)
        ok = aft_transpile_basic(source, true, output, sizeof(output),
                                 diagnostic, sizeof(diagnostic));
    else if (lang == LANG_FTN)
        ok = aft_transpile_fortran(source, true, output, sizeof(output),
                                   diagnostic, sizeof(diagnostic));
    else if (lang == LANG_M2)
        ok = aft_transpile_modula2(source, true, output, sizeof(output),
                                   diagnostic, sizeof(diagnostic));
    else if (lang == LANG_ADA)
        ok = aft_transpile_ada(source, true, output, sizeof(output),
                               diagnostic, sizeof(diagnostic));
    else
        ok = aft_transpile_cobol(source, true, output, sizeof(output),
                                 diagnostic, sizeof(diagnostic));
    if (ok || diagnostic[0] == '\0') {
        fprintf(stderr, "%s expected diagnostic error, got ok=%d\n", name, ok);
        return 1;
    }
    return 0;
}

int expect_pascal_error(const char *name, const char *source,
                        const char *required) {
    static char output[131072], diagnostic[512] = {0};
    AftTranslationMetadata meta;
    bool ok = aft_transpile_pascal_ex(
        source, true, output, sizeof(output), diagnostic, sizeof(diagnostic),
        &meta);
    if (ok || !strstr(diagnostic, required) ||
        meta.manual_statements != 1 || meta.count != 1 ||
        meta.items[0].confidence != AFT_CONFIDENCE_MANUAL ||
        meta.items[0].source_line < 1) {
        fprintf(stderr, "%s expected manual '%s', got '%s' (manual=%d,count=%d)\n",
                name, required, diagnostic, meta.manual_statements, meta.count);
        return 1;
    }
    return 0;
}

int compile_and_expect_failure(const char *name, bool cpp_output,
                               const char *source,
                               const char *expected_stderr) {
    static char output[131072], diagnostic[512], cmd[1024];
    char actual[1024] = {0};
    AftTranslationMetadata meta;
    if (!aft_transpile_pascal_ex(source, cpp_output, output, sizeof(output),
                                 diagnostic, sizeof(diagnostic), &meta)) {
        fprintf(stderr, "%s transpile failed: %s\n", name, diagnostic);
        return 1;
    }
    char src_path[260], exe_path[260], err_path[260];
#ifdef _WIN32
    snprintf(src_path, sizeof(src_path), "%s.%s", name, cpp_output ? "cpp" : "c");
    snprintf(exe_path, sizeof(exe_path), "%s.exe", name);
    snprintf(err_path, sizeof(err_path), "%s.err", name);
    snprintf(cmd, sizeof(cmd), "%s \"%s\" -o \"%s\"",
             cpp_output
                 ? "clang++ -D_ALLOW_COMPILER_AND_STL_VERSION_MISMATCH"
                 : "clang",
             src_path, exe_path);
#else
    snprintf(src_path, sizeof(src_path), "bin/%s.%s", name, cpp_output ? "cpp" : "c");
    snprintf(exe_path, sizeof(exe_path), "bin/%s.out", name);
    snprintf(err_path, sizeof(err_path), "bin/%s.err", name);
    snprintf(cmd, sizeof(cmd), "%s -x %s \"%s\" -o \"%s\"",
             cpp_output ? "c++" : "cc", cpp_output ? "c++" : "c",
             src_path, exe_path);
#endif
    FILE *f = fopen(src_path, "w");
    if (!f) return 1;
    fputs(output, f);
    fclose(f);
    int compiled = system(cmd);
    if (compiled == 0) {
#ifdef _WIN32
        snprintf(cmd, sizeof(cmd), "%s 2> %s", exe_path, err_path);
#else
        snprintf(cmd, sizeof(cmd), "\"./%s\" 2> \"%s\"", exe_path, err_path);
#endif
        int run = system(cmd);
        FILE *err = fopen(err_path, "r");
        if (err) {
            size_t n = fread(actual, 1, sizeof(actual) - 1, err);
            actual[n] = '\0';
            fclose(err);
        }
        if (run == 0 || !strstr(actual, expected_stderr)) {
            fprintf(stderr, "%s expected runtime failure '%s', got rc=%d '%s'\n",
                    name, expected_stderr, run, actual);
            compiled = 1;
        }
    }
    remove(src_path); remove(exe_path); remove(err_path);
    return compiled != 0;
}

int expect_cobol_diagnostic(const char *name, const char *source,
                            const char *required) {
    static char output[131072], diagnostic[512] = {0};
    bool ok = aft_transpile_cobol(source, true, output, sizeof(output),
                                  diagnostic, sizeof(diagnostic));
    if (ok || !strstr(diagnostic, required)) {
        fprintf(stderr, "%s expected diagnostic containing '%s', got '%s'\n",
                name, required, diagnostic);
        return 1;
    }
    return 0;
}

int expect_basic_diagnostic(const char *name, const char *source,
                            const char *required) {
    static char output[131072], diagnostic[768] = {0};
    AftTranslationMetadata meta;
    bool ok = aft_transpile_basic_ex(
        source, true, output, sizeof(output), diagnostic,
        sizeof(diagnostic), &meta);
    if (ok || !strstr(diagnostic, required) ||
        meta.manual_statements != 1 || meta.count != 1 ||
        meta.items[0].confidence != AFT_CONFIDENCE_MANUAL ||
        meta.items[0].source_line < 1) {
        fprintf(stderr,
                "%s expected manual '%s', got '%s' (manual=%d,count=%d)\n",
                name, required, diagnostic, meta.manual_statements, meta.count);
        return 1;
    }
    return 0;
}

int expect_semantic_error(const char *name, TestLang lang,
                          const char *source) {
    AftDiagnostics diagnostics;
    if (lang == LANG_PAS) aft_collect_pascal_diagnostics(source, &diagnostics);
    else if (lang == LANG_BAS)
        aft_collect_basic_diagnostics(source, &diagnostics);
    else if (lang == LANG_FTN)
        aft_collect_fortran_diagnostics(source, &diagnostics);
    else if (lang == LANG_M2)
        aft_collect_modula2_diagnostics(source, &diagnostics);
    else if (lang == LANG_ADA)
        aft_collect_ada_diagnostics(source, &diagnostics);
    else aft_collect_cobol_diagnostics(source, &diagnostics);
    if (diagnostics.errors == 0) {
        fprintf(stderr, "%s expected semantic diagnostic\n", name);
        return 1;
    }
    return 0;
}
