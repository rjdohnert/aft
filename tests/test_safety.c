#include "test_harness.h"

int main(void) {
    int failures = 0;
    char out[256], diag[256];
    AftTranslationMetadata meta;

    /* 1. NULL and zero-capacity argument guards across all 4 transpilers */
    if (aft_transpile_pascal_ex(NULL, true, out, sizeof(out), diag, sizeof(diag), &meta) ||
        aft_transpile_pascal_ex("program p; begin end.", true, NULL, 10, diag, sizeof(diag), &meta) ||
        aft_transpile_pascal_ex("program p; begin end.", true, out, 0, diag, sizeof(diag), &meta) ||
        aft_transpile_pascal_ex("program p; begin end.", true, out, sizeof(out), NULL, 10, &meta) ||
        aft_transpile_pascal_ex("program p; begin end.", true, out, sizeof(out), diag, 0, &meta)) {
        fprintf(stderr, "Pascal NULL/zero-capacity guard failed\n");
        failures++;
    }
    if (aft_transpile_basic_ex(NULL, true, out, sizeof(out), diag, sizeof(diag), &meta) ||
        aft_transpile_basic_ex("10 END\n", true, NULL, 10, diag, sizeof(diag), &meta) ||
        aft_transpile_basic_ex("10 END\n", true, out, 0, diag, sizeof(diag), &meta) ||
        aft_transpile_basic_ex("10 END\n", true, out, sizeof(out), NULL, 10, &meta) ||
        aft_transpile_basic_ex("10 END\n", true, out, sizeof(out), diag, 0, &meta)) {
        fprintf(stderr, "BASIC NULL/zero-capacity guard failed\n");
        failures++;
    }
    if (aft_transpile_fortran_ex(NULL, true, out, sizeof(out), diag, sizeof(diag), &meta) ||
        aft_transpile_fortran_ex("PROGRAM P\nEND\n", true, NULL, 10, diag, sizeof(diag), &meta) ||
        aft_transpile_fortran_ex("PROGRAM P\nEND\n", true, out, 0, diag, sizeof(diag), &meta) ||
        aft_transpile_fortran_ex("PROGRAM P\nEND\n", true, out, sizeof(out), NULL, 10, &meta) ||
        aft_transpile_fortran_ex("PROGRAM P\nEND\n", true, out, sizeof(out), diag, 0, &meta)) {
        fprintf(stderr, "FORTRAN NULL/zero-capacity guard failed\n");
        failures++;
    }
    if (aft_transpile_cobol_ex(NULL, true, out, sizeof(out), diag, sizeof(diag), &meta) ||
        aft_transpile_cobol_ex("PROCEDURE DIVISION.\nSTOP RUN.\n", true, NULL, 10, diag, sizeof(diag), &meta) ||
        aft_transpile_cobol_ex("PROCEDURE DIVISION.\nSTOP RUN.\n", true, out, 0, diag, sizeof(diag), &meta) ||
        aft_transpile_cobol_ex("PROCEDURE DIVISION.\nSTOP RUN.\n", true, out, sizeof(out), NULL, 10, &meta) ||
        aft_transpile_cobol_ex("PROCEDURE DIVISION.\nSTOP RUN.\n", true, out, sizeof(out), diag, 0, &meta)) {
        fprintf(stderr, "COBOL NULL/zero-capacity guard failed\n");
        failures++;
    }

    /* 2. Tiny output buffer overflow checks across all 4 dialects */
    char tiny[64];
    if (aft_transpile_pascal("program p; begin writeln(1); end.", false, tiny, sizeof(tiny), diag, sizeof(diag)) ||
        aft_transpile_basic("10 PRINT 1\n20 END\n", false, tiny, sizeof(tiny), diag, sizeof(diag)) ||
        aft_transpile_fortran("PROGRAM P\nPRINT *, 1\nEND\n", false, tiny, sizeof(tiny), diag, sizeof(diag)) ||
        aft_transpile_cobol("IDENTIFICATION DIVISION.\nPROGRAM-ID. P.\nPROCEDURE DIVISION.\nDISPLAY 1.\nSTOP RUN.\n",
                            false, tiny, sizeof(tiny), diag, sizeof(diag))) {
        fprintf(stderr, "Tiny output buffer overflow check failed\n");
        failures++;
    }

    /* 3. FORTRAN diagnostic includes column number */
    if (aft_transpile_fortran("PROGRAM P\nINTEGER N, N\nEND\n", false, out, sizeof(out), diag, sizeof(diag)) ||
        !strstr(diag, "column ")) {
        fprintf(stderr, "FORTRAN diagnostic missing column info: %s\n", diag);
        failures++;
    }

    /* 4. Pascal Val overflow sets non-zero code */
    {
        const char *pas_val_ovf =
            "program valovf;\n"
            "var n, code: integer;\n"
            "begin\n"
            "  n := 0;\n"
            "  Val('9999999999999999999999', n, code);\n"
            "  if code <> 0 then code := 1;\n"
            "  writeln(n, ' ', code);\n"
            "end.\n";
        failures += compile_and_run("pas_val_ovf_c", LANG_PAS, pas_val_ovf, false, "0 1");
        failures += compile_and_run("pas_val_ovf_cpp", LANG_PAS, pas_val_ovf, true, "0 1");
    }

    /* 5. Pascal div/mod zero-divisor runtime traps */
    failures += compile_and_expect_failure(
        "pas_div_zero_c", false,
        "program dz; var a, b: integer; begin a := 1; b := 0; writeln(a div b); end.\n",
        "division by zero");
    failures += compile_and_expect_failure(
        "pas_mod_zero_c", false,
        "program mz; var a, b: integer; begin a := 1; b := 0; writeln(a mod b); end.\n",
        "modulo by zero");

    /* 6. Malformed input fails closed across all 4 dialects */
    failures += expect_error("malformed_pas_safety", LANG_PAS, "program p; begin");
    failures += expect_error("malformed_bas_safety", LANG_BAS, "10 FOR I = 1 TO 5\n");
    failures += expect_error("malformed_ftn_safety", LANG_FTN, "PROGRAM F\nIF (A .EQ. 1) THEN\n");
    failures += expect_error("malformed_cbl_safety", LANG_CBL, "PROCEDURE DIVISION.\nMOVE 1.\n");

    return failures;
}
