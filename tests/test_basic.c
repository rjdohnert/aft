#include "test_harness.h"

int main(void) {
    int failures = 0;
    const char *bas_e2e =
        "10 REM E2E BASIC\n"
        "20 DIM A(3)\n"
        "30 A(1) = 4 : A(2) = 5\n"
        "40 LET S = A(1) + A(2)\n"
        "50 PRINT \"RES=\"; S\n"
        "60 END\n";
    failures += compile_and_run("e2e_bas_c", LANG_BAS, bas_e2e, false, "RES=9");
    failures += compile_and_run("e2e_bas_cpp", LANG_BAS, bas_e2e, true, "RES=9");

    const char *bas_runtime =
        "10 A$ = \"BASIC-\"\n"
        "20 B$ = \"STR\"\n"
        "30 N$ = A$ + B$\n"
        "40 PRINT N$\n"
        "50 END\n";
    failures += compile_and_run("runtime_bas_c", LANG_BAS, bas_runtime, false,
                                "BASIC-STR");
    failures += compile_and_run("runtime_bas_cpp", LANG_BAS, bas_runtime, true,
                                "BASIC-STR");

    const char *bas_milestone =
        "10 OPTION BASE 1\n"
        "20 DEF FNSQ(X) = X * X\n"
        "30 DIM A(2,2), W$(2)\n"
        "40 DATA 4,\"BASIC\"\n"
        "50 READ N,W$(1)\n"
        "60 RESTORE\n"
        "70 READ N2,W$(2)\n"
        "80 A(1,2) = N + N2\n"
        "90 IF N = 4 AND W$(1) = \"BASIC\" THEN\n"
        "100 X = 1\n"
        "110 ELSE\n"
        "120 X = 0\n"
        "130 END IF\n"
        "140 FOR I = 3 TO 1 STEP -1\n"
        "150 X = X + I\n"
        "160 NEXT\n"
        "170 DO\n"
        "180 X = X + 1\n"
        "190 IF X > 8 THEN EXIT DO\n"
        "200 LOOP WHILE X < 10\n"
        "210 GOSUB 500\n"
        "220 ON 2 GOTO 240,250\n"
        "230 X = -100\n"
        "240 GOTO 260\n"
        "250 X = X + 2\n"
        "260 PRINT \"ARR=\"; A(1,2); \",TXT=\"; LEFT$(W$(2),3); \",SQ=\"; FNSQ(3)\n"
        "270 END\n"
        "500 X = X + 1\n"
        "510 RETURN\n";
    failures += compile_and_run("milestone_bas_c", LANG_BAS, bas_milestone,
                                false, "ARR=8,TXT=BAS,SQ=9");
    failures += compile_and_run("milestone_bas_cpp", LANG_BAS, bas_milestone,
                                true, "ARR=8,TXT=BAS,SQ=9");
    const char *bas_core =
        "10 OPTION BASE 1\n"
        "20 DEF FNT(X) = X * 2\n"
        "30 DIM A%(2,2),T$(2)\n"
        "40 DATA 2.5,-1.5,\" AbC \"\n"
        "50 READ Q%,A%(1,2),T$(1)\n"
        "60 RESTORE 40\n"
        "70 READ Q2%,A%(2,1),T$(2)\n"
        "80 Z = 0\n"
        "90 IF Q% = 2 AND T$(1) = \" AbC \" THEN\n"
        "100 Z = 1\n"
        "110 ELSE\n"
        "120 Z = -1\n"
        "130 END IF\n"
        "140 IF Z = 1 THEN Z = 2 ELSE Z = 3\n"
        "150 FOR I% = 5 TO 1 STEP -2\n"
        "160 Z = Z + I%\n"
        "170 NEXT\n"
        "180 DO\n"
        "190 Z = Z + 1\n"
        "200 IF Z > 11 THEN EXIT DO\n"
        "210 LOOP WHILE Z < 20\n"
        "215 DO\n"
        "216 FOR J% = 1 TO 2\n"
        "217 Z = Z + 1\n"
        "218 EXIT DO\n"
        "219 NEXT\n"
        "220 LOOP\n"
        "225 GOSUB 900\n"
        "230 PRINT \"CORE=\"; Z; \"|\"; A%(1,2); \"|\"; A%(2,1); \"|\";\n"
        "235 PRINT LEFT$(LTRIM$(T$(1)),2); \"|\"; MID$(T$(2),2,2); \"|\";\n"
        "240 PRINT STRING$(3,\"q\"); \"|\"; VAL(\"12.5\"); \"|\"; FNT(3); \"|\";\n"
        "245 PRINT CINT(2.5); \"|\"; CLNG(3.5)\n"
        "250 END\n"
        "900 Z = Z + 1\n"
        "910 GOSUB 950\n"
        "920 Z = Z + 3\n"
        "930 RETURN\n"
        "950 Z = Z + 2\n"
        "960 RETURN\n";
    failures += compile_and_run("core_bas_c", LANG_BAS, bas_core, false,
                                "CORE=19|-2|-2|Ab|Ab|qqq|12.5|6|2|4");
    failures += compile_and_run("core_bas_cpp", LANG_BAS, bas_core, true,
                                "CORE=19|-2|-2|Ab|Ab|qqq|12.5|6|2|4");
    failures += compile_and_run(
        "basic_sub_supported",
        LANG_BAS,
        "10 SUB P(N)\n20 PRINT N + 1\n30 END SUB\n40 CALL P(4)\n50 END\n",
        false, "5");
    failures += compile_and_run(
        "basic_file_supported",
        LANG_BAS,
        "10 OPEN \"basic-test.txt\" FOR OUTPUT AS #1\n"
        "20 PRINT #1, 7\n"
        "30 CLOSE #1\n"
        "40 PRINT \"OK\"\n"
        "50 END\n",
        false, "OK");
    failures += compile_and_run(
        "basic_print_using_supported",
        LANG_BAS,
        "10 PRINT USING \"###.##\"; 12.5\n20 END\n",
        false, "12.50");
    failures += compile_and_run(
        "basic_select_procedure_c", LANG_BAS,
        "10 A=2\n"
        "20 SELECT CASE A\n"
        "30 CASE 1\n40 PRINT \"one\"\n"
        "50 CASE 2 TO 3\n60 PRINT \"two\"\n"
        "70 CASE ELSE\n80 PRINT \"other\"\n"
        "90 END SELECT\n"
        "100 SUB P(BYVAL X, BYREF Y, Z=7)\n"
        "110 Y=Y+X+Z\n120 END SUB\n"
        "130 CALL P(2,A)\n140 PRINT A\n150 END\n",
        false, "two\n11");
    failures += compile_and_run(
        "basic_select_procedure_cpp", LANG_BAS,
        "10 A=2\n20 SELECT CASE A\n30 CASE 1\n40 PRINT \"one\"\n"
        "50 CASE IS >= 2\n60 PRINT \"two\"\n70 END SELECT\n"
        "80 SUB P(BYVAL X, BYREF Y)\n90 Y=Y+X\n100 END SUB\n"
        "110 CALL P(3,A)\n120 PRINT A\n130 END\n",
        true, "two\n5");
    failures += compile_and_run(
        "basic_shared_declare_c", LANG_BAS,
        "10 DECLARE SUB P(BYREF N)\n"
        "20 SUB P(BYREF N)\n30 SHARED G\n40 G=G+N\n50 END SUB\n"
        "60 G=4\n70 CALL P(G)\n80 PRINT G\n90 END\n",
        false, "8");
    failures += compile_and_run(
        "basic_error_resume_c", LANG_BAS,
        "10 ON ERROR GOTO 500\n"
        "100 ERROR 55\n"
        "110 C=C+1\n"
        "120 PRINT \"H=\";H;\",C=\";C\n"
        "130 END\n"
        "500 H=H+1\n"
        "510 PRINT \"E=\";ERR;\",\";ERL;\",\";H\n"
        "520 RESUME NEXT\n",
        false, "E=55,100,1\nH=1,C=1");
    failures += compile_and_run(
        "basic_error_resume_cpp", LANG_BAS,
        "10 ON ERROR GOTO 500\n100 ERROR 55\n110 C=C+1\n"
        "120 PRINT ERR;\",\";ERL;\",\";C\n130 END\n"
        "500 PRINT ERR;\",\";ERL\n510 RESUME NEXT\n",
        true, "55,100\n0,120,1");
    failures += compile_and_run(
        "basic_on_error_resume_next", LANG_BAS,
        "10 ON ERROR RESUME NEXT\n20 ERROR 5\n30 C=1\n40 PRINT C\n50 END\n",
        false, "1");
    remove("basic-test.txt");
    failures += compile_and_run(
        "basic_random_c", LANG_BAS,
        "10 OPEN \"basic-random.dat\" FOR RANDOM LEN = 4 AS #1\n"
        "20 A$=\"ABCD\"\n30 FIELD #1,4 AS B$\n"
        "40 B$=A$\n50 PUT #1,1\n60 A$=\"\"\n"
        "70 GET #1,1\n80 PRINT B$\n90 CLOSE #1\n100 END\n",
        false, "ABCD");
    remove("basic-random.dat");
    const char *basic_final_types =
        "10 TYPE POINT\n20 X AS INTEGER\n30 Y AS INTEGER\n40 END TYPE\n"
        "50 TYPE ITEM\n60 CODE AS STRING * 4\n70 ORIGIN AS POINT\n"
        "80 VALUES(1) AS DOUBLE\n90 END TYPE\n"
        "100 DIM ONE AS ITEM\n110 DIM TWO AS ITEM\n"
        "120 ONE.CODE=\"AB\"\n130 ONE.ORIGIN.X=2\n140 ONE.VALUES(0)=3.5\n"
        "150 SUB BUMP(BYREF TARGET AS ITEM, BYREF A() AS DOUBLE)\n"
        "160 TARGET.ORIGIN.X=TARGET.ORIGIN.X+1\n"
        "170 TARGET.VALUES(0)=A(0)+TARGET.VALUES(0)\n"
        "180 END SUB\n"
        "190 DIM EXTRA(1) AS DOUBLE\n200 EXTRA(0)=0.5\n"
        "210 CALL BUMP(ONE,EXTRA())\n220 TWO=ONE\n"
        "230 PRINT \"UDT=\";ONE.CODE;\"|\";ONE.ORIGIN.X;\"|\";"
        "ONE.VALUES(0);\"|\";TWO.VALUES(0)\n240 END\n";
    failures += compile_and_run("basic_final_types_c", LANG_BAS,
                                basic_final_types, false,
                                "UDT=AB|3|4|4");
    failures += compile_and_run("basic_final_types_cpp", LANG_BAS,
                                basic_final_types, true,
                                "UDT=AB|3|4|4");
    failures += compile_and_run(
        "basic_fixed_decimal_c", LANG_BAS,
        "10 DIM TAG AS STRING * 3\n20 DIM CASH AS CURRENCY\n"
        "30 DIM EXACT AS DECIMAL(8,3)\n"
        "40 TAG=\"ABCD\"\n50 CASH=12.345@\n60 EXACT=1.23456\n"
        "70 PRINT TAG;\"|\";CSTR$(CASH);\"|\";CSTR$(EXACT)\n80 END\n",
        false, "ABC|12.3450|1.235");
    failures += compile_and_run(
        "basic_using_zones_c", LANG_BAS,
        "10 PRINT USING \"$$###.##+ ! & \\\\  \\\\\";12.5;\"Z\";\"tail\";\"xy\"\n"
        "20 PRINT USING \"+###.##-\";-1.25\n30 END\n",
        false, "$ 12.50+ Z tail x y");
    failures += compile_and_run(
        "basic_record_codec_c", LANG_BAS,
        "10 TYPE REC\n20 A AS INTEGER\n30 D AS DOUBLE\n40 END TYPE\n"
        "50 DIM R AS REC\n60 OPEN \"basic-codec.dat\" FOR RANDOM LEN = 12 AS #1\n"
        "70 R.A=17\n80 R.D=2.5\n90 PUT #1,1,R\n100 R.A=0\n110 R.D=0\n"
        "120 GET #1,1,R\n130 CLOSE #1\n"
        "140 PRINT R.A;\"|\";R.D\n150 END\n",
        false, "17|2.5");
    remove("basic-codec.dat");
    failures += compile_and_run(
        "basic_nested_error_c", LANG_BAS,
        "10 G=0\n20 ON ERROR GOTO 800\n30 CALL OUTER\n"
        "40 PRINT \"OK=\";G;\",\";ERR\n50 END\n"
        "100 SUB OUTER()\n110 ON ERROR GOTO 500\n120 ERROR 7\n"
        "130 G=G+1\n"
        "500 PRINT \"INNER=\";ERR;\",\";ERL\n510 RESUME NEXT\n140 END SUB\n"
        "800 G=9\n810 RESUME NEXT\n",
        false, "INNER=7,120\nOK=1,0");
    failures += expect_basic_diagnostic(
        "basic CHAIN portable boundary",
        "10 CHAIN \"worker.bas\"\n",
        "program loader");
    failures += expect_basic_diagnostic(
        "basic array rank diagnostic",
        "10 DIM A(2,2)\n20 PRINT A(1)\n30 END\n",
        "requires 2 subscripts");
    failures += expect_basic_diagnostic(
        "basic malformed DATA diagnostic",
        "10 DATA \"unterminated\n20 END\n",
        "malformed quoted DATA");
    failures += expect_basic_diagnostic(
        "basic malformed DEF FN diagnostic",
        "10 DEF FNA(X) X + 1\n20 PRINT FNA(2)\n",
        "DEF FN requires FNname(args)=expression");
    failures += expect_basic_diagnostic(
        "basic malformed SELECT diagnostic",
        "10 SELECT CASE 1\n20 PRINT 1\n30 END SELECT\n",
        "expects CASE");
    failures += expect_basic_diagnostic(
        "basic named NEXT diagnostic",
        "10 FOR I=1 TO 2\n20 FOR J=1 TO 2\n30 NEXT I\n",
        "does not match FOR");
    failures += expect_basic_diagnostic(
        "basic malformed TYPE boundary",
        "10 TYPE ITEM\n20 N AS INTEGER\n",
        "END TYPE");
    failures += expect_basic_diagnostic(
        "basic UDT alignment boundary",
        "10 TYPE ITEM ALIGN 17\n20 N AS INTEGER\n30 END TYPE\n",
        "alignment");
    failures += expect_basic_diagnostic(
        "basic array overload boundary",
        "10 SUB F(A())\n20 END SUB\n"
        "30 SUB F(A(),B())\n40 END SUB\n",
        "overload");
    failures += expect_basic_diagnostic(
        "basic declaration mismatch",
        "10 DECLARE SUB P(BYVAL N)\n20 CALL P(1)\n"
        "30 SUB P(BYREF N)\n40 END SUB\n",
        "no matching procedure signature");
    failures += expect_error(
        "basic vendor device rejection", LANG_BAS,
        "10 SCREEN 13\n20 END\n");
    failures += expect_basic_diagnostic(
        "basic COMMON portable boundary",
        "10 COMMON SHARED N\n20 END\n",
        "COMMON");
    failures += expect_basic_diagnostic(
        "basic POKE device boundary",
        "10 POKE 0,0\n20 END\n",
        "memory-mapped device");
    failures += expect_basic_diagnostic(
        "basic SHELL process boundary",
        "10 SHELL \"echo x\"\n20 END\n",
        "process");
    failures += expect_basic_diagnostic(
        "basic file-management boundary",
        "10 KILL \"*.tmp\"\n20 END\n",
        "file-management");
    failures += expect_basic_diagnostic(
        "basic loader boundary",
        "10 BLOAD \"screen.bin\",0\n20 END\n",
        "loader");
    failures += expect_basic_diagnostic(
        "basic printer device boundary",
        "10 LPRINT \"x\"\n20 END\n",
        "printer");
    failures += expect_basic_diagnostic(
        "basic sound device boundary",
        "10 SOUND 440,1\n20 END\n",
        "sound");

    failures += expect_semantic_error(
        "basic missing dim",
        LANG_BAS,
        "10 A(1) = 2\n20 END\n");
    {
        static char output[131072], diagnostic[512];
        AftTranslationMetadata meta;
        bool ok = aft_transpile_basic_ex(
            "10 FOR I = 1 TO 2\n20 PRINT I\n", true, output,
            sizeof(output), diagnostic, sizeof(diagnostic), &meta);
        if (ok || meta.manual_statements == 0) {
            fprintf(stderr, "Manual confidence on rejection failed\n");
            failures++;
        }
    }
    failures += expect_error("malformed_bas", LANG_BAS, "10 FOR I = 1 TO 5\n20 PRINT I\n");
    /* BASIC 3-arg OPEN & >32KB diagnostics buffer */
    {
        const char *bas_open3 =
            "10 OPEN \"O\", #1, \"bas_open3.txt\"\n"
            "20 PRINT #1, \"HELLO\"\n"
            "30 CLOSE #1\n"
            "40 OPEN \"I\", #1, \"bas_open3.txt\"\n"
            "50 LINE INPUT #1, S$\n"
            "60 CLOSE #1\n"
            "70 PRINT S$\n"
            "80 END\n";
        failures += compile_and_run("bas_open3_c", LANG_BAS, bas_open3, false,
                                    "HELLO");
        failures += compile_and_run("bas_open3_cpp", LANG_BAS, bas_open3, true,
                                    "HELLO");
        remove("bas_open3.txt");

        static char big_bas[32768];
        size_t pos = 0;
        pos += (size_t)snprintf(big_bas + pos, sizeof(big_bas) - pos,
                                "DIM X AS INTEGER\n");
        for (int i = 0; i < 450 && pos + 64 < sizeof(big_bas); i++) {
            pos += (size_t)snprintf(big_bas + pos, sizeof(big_bas) - pos,
                                    "X = X + 1\n");
        }
        snprintf(big_bas + pos, sizeof(big_bas) - pos, "PRINT X\nEND\n");
        static AftDiagnostics bas_diags;
        aft_collect_basic_diagnostics(big_bas, &bas_diags);
        if (bas_diags.errors != 0) {
            fprintf(stderr, "BASIC >32KB diagnostics failed: %s\n",
                    bas_diags.count ? bas_diags.items[0].message : "");
            failures++;
        }
    }

    /* BASIC: DEFTYPE and DIM A(lb TO ub) */
    {
        const char *bas_def_bounds =
            "10 DEFINT I-N\n"
            "20 DEFSTR S\n"
            "30 DIM A(2 TO 5)\n"
            "40 I = 7 / 2\n"
            "50 S = \"OK\"\n"
            "60 A(2) = 10\n"
            "70 A(5) = 25\n"
            "80 PRINT I; S; A(2); A(5)\n"
            "90 END\n";
        failures += compile_and_run("bas_def_bounds_c", LANG_BAS, bas_def_bounds, false,
                                    "3OK1025");
        failures += compile_and_run("bas_def_bounds_cpp", LANG_BAS, bas_def_bounds, true,
                                    "3OK1025");
    }

    /* BASIC: string DEF FN and MID$ assignment */
    {
        const char *bas_str_def_mid =
            "10 DEF FNG$(S$) = S$ + \"!\"\n"
            "20 T$ = \"ABCD\"\n"
            "30 MID$(T$, 2, 2) = \"XY\"\n"
            "40 PRINT FNG$(T$)\n"
            "50 END\n";
        failures += compile_and_run("bas_str_def_mid_c", LANG_BAS, bas_str_def_mid, false,
                                    "AXYD!");
        failures += compile_and_run("bas_str_def_mid_cpp", LANG_BAS, bas_str_def_mid, true,
                                    "AXYD!");
    }

    /* BASIC: REDIM PRESERVE with explicit lower bounds */
    {
        const char *bas_redim_range =
            "10 DIM A(2 TO 5)\n"
            "20 A(3) = 99\n"
            "30 REDIM PRESERVE A(2 TO 7)\n"
            "40 A(7) = 11\n"
            "50 PRINT A(3); A(7)\n"
            "60 END\n";
        failures += compile_and_run("bas_redim_range_c", LANG_BAS, bas_redim_range, false, "9911");
        failures += compile_and_run("bas_redim_range_cpp", LANG_BAS, bas_redim_range, true, "9911");
    }

    /* BASIC: WRITE CSV output */
    {
        const char *bas_write_csv =
            "10 WRITE \"HI\", 42\n"
            "20 END\n";
        failures += compile_and_run("bas_write_csv_c", LANG_BAS, bas_write_csv, false, "\"HI\",42");
        failures += compile_and_run("bas_write_csv_cpp", LANG_BAS, bas_write_csv, true, "\"HI\",42");
    }

    /* BASIC: PRINT numeric string-builtins (LEN, ASC, INSTR) */
    {
        const char *bas_num_str_fns =
            "10 S$ = \"Hello World\"\n"
            "20 PRINT LEN(S$); ASC(\"A\"); INSTR(S$, \"World\")\n"
            "30 END\n";
        failures += compile_and_run("bas_num_str_fns_c", LANG_BAS, bas_num_str_fns, false, "11657");
        failures += compile_and_run("bas_num_str_fns_cpp", LANG_BAS, bas_num_str_fns, true, "11657");
    }
    return failures;
}
