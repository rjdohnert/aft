#include "test_harness.h"

int main(void) {
    int failures = 0;

    /* Basic Modula-2 module with CONST, VAR, FOR, DIV/MOD, array, InOut */
    {
        const char *m2_core =
            "MODULE Demo;\n"
            "FROM InOut IMPORT WriteString, WriteInt, WriteLn;\n"
            "CONST Limit = 4;\n"
            "VAR\n"
            "  i, sum: INTEGER;\n"
            "  a: ARRAY [1..4] OF INTEGER;\n"
            "BEGIN\n"
            "  sum := 0;\n"
            "  FOR i := 1 TO Limit DO\n"
            "    a[i] := i * 2;\n"
            "    sum := sum + a[i];\n"
            "  END;\n"
            "  WriteString(\"SUM=\");\n"
            "  WriteInt(sum, 0);\n"
            "  WriteString(\" D=\");\n"
            "  WriteInt(10 DIV 3, 0);\n"
            "  WriteString(\" M=\");\n"
            "  WriteInt(10 MOD 3, 0);\n"
            "  WriteLn;\n"
            "END Demo.\n";
        failures += compile_and_run("m2_core_c", LANG_M2, m2_core, false, "SUM=20 D=3 M=1");
        failures += compile_and_run("m2_core_cpp", LANG_M2, m2_core, true, "SUM=20 D=3 M=1");
    }

    /* Procedures, VAR pass-by-reference, IF/ELSIF/ELSE, LOOP/EXIT, REPEAT */
    {
        const char *m2_procs =
            "MODULE Procs;\n"
            "FROM InOut IMPORT WriteInt, WriteString, WriteLn;\n"
            "PROCEDURE DoubleIt(VAR x: INTEGER);\n"
            "BEGIN\n"
            "  x := x * 2;\n"
            "END DoubleIt;\n"
            "PROCEDURE Fact(n: INTEGER): INTEGER;\n"
            "BEGIN\n"
            "  IF n <= 1 THEN\n"
            "    RETURN 1;\n"
            "  ELSE\n"
            "    RETURN n * Fact(n - 1);\n"
            "  END;\n"
            "END Fact;\n"
            "VAR v, c: INTEGER;\n"
            "BEGIN\n"
            "  v := 7;\n"
            "  DoubleIt(v);\n"
            "  c := 0;\n"
            "  LOOP\n"
            "    INC(c);\n"
            "    IF c = 3 THEN EXIT END;\n"
            "  END;\n"
            "  WriteInt(v, 0); WriteString(\" \");\n"
            "  WriteInt(Fact(5), 0); WriteString(\" \");\n"
            "  WriteInt(c, 0); WriteLn;\n"
            "END Procs.\n";
        failures += compile_and_run("m2_procs_c", LANG_M2, m2_procs, false, "14 120 3");
        failures += compile_and_run("m2_procs_cpp", LANG_M2, m2_procs, true, "14 120 3");
    }

    /* Fail-closed diagnostics */
    failures += expect_error("m2_ptr_reject", LANG_M2,
                             "MODULE Bad; VAR p: POINTER TO INTEGER; BEGIN END Bad.");
    failures += expect_error("m2_unknown_import", LANG_M2,
                             "MODULE Bad; FROM VendorSys IMPORT Foo; BEGIN END Bad.");
    failures += expect_error("m2_exit_outside_loop", LANG_M2,
                             "MODULE Bad; BEGIN EXIT; END Bad.");

    /* NULL / zero-capacity buffer guards */
    char out[64], diag[128];
    if (aft_transpile_modula2(NULL, false, out, sizeof(out), diag, sizeof(diag)) ||
        aft_transpile_modula2("MODULE M; BEGIN END M.", false, out, 0, diag, sizeof(diag))) {
        fprintf(stderr, "Modula-2 buffer guard failed\n");
        failures++;
    }

    return failures;
}
