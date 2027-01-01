#include "test_harness.h"
#include "cobol_internal.h"

int main(void) {
    int failures = 0;
    const char *cbl_e2e =
        "IDENTIFICATION DIVISION.\n"
        "PROGRAM-ID. E2ECBL.\n"
        "DATA DIVISION.\n"
        "WORKING-STORAGE SECTION.\n"
        "01 TOTAL PIC 9(4) VALUE 2.\n"
        "PROCEDURE DIVISION.\n"
        "MAIN.\n"
        "  PERFORM STEP-ADD 3 TIMES.\n"
        "  DISPLAY 'CBL=' TOTAL.\n"
        "  STOP RUN.\n"
        "STEP-ADD.\n"
        "  ADD 5 TO TOTAL.\n";
    failures += compile_and_run("e2e_cbl_c", LANG_CBL, cbl_e2e, false, "CBL=17");
    failures += compile_and_run("e2e_cbl_cpp", LANG_CBL, cbl_e2e, true, "CBL=17");

    const char *cbl_runtime =
        "IDENTIFICATION DIVISION.\n"
        "PROGRAM-ID. DECIMAL.\n"
        "DATA DIVISION.\n"
        "WORKING-STORAGE SECTION.\n"
        "01 AMOUNT PIC 9(3)V99 VALUE 1.25.\n"
        "PROCEDURE DIVISION.\n"
        "MAIN.\n"
        "  ADD .50 TO AMOUNT.\n"
        "  IF AMOUNT = 1.75\n"
        "    DISPLAY 'DEC=' AMOUNT.\n"
        "  END-IF.\n"
        "  STOP RUN.\n";
    failures += compile_and_run("runtime_cbl_c", LANG_CBL, cbl_runtime, false,
                                "DEC=1.75");
    failures += compile_and_run("runtime_cbl_cpp", LANG_CBL, cbl_runtime, true,
                                "DEC=1.75");

    const char *cbl_evaluate =
        "IDENTIFICATION DIVISION.\n"
        "PROGRAM-ID. EVTEST.\n"
        "DATA DIVISION.\n"
        "WORKING-STORAGE SECTION.\n"
        "01 OP PIC X VALUE '+'.\n"
        "01 RESULT PIC 9(2) VALUE 1.\n"
        "PROCEDURE DIVISION.\n"
        "MAIN-LOGIC.\n"
        "  EVALUATE OP\n"
        "    WHEN \"+\"\n"
        "      ADD 4 TO RESULT.\n"
        "    WHEN \"-\"\n"
        "      SUBTRACT 1 FROM RESULT.\n"
        "    WHEN OTHER\n"
        "      MOVE 0 TO RESULT.\n"
        "  END-EVALUATE.\n"
        "  DISPLAY RESULT.\n"
        "  STOP RUN.\n";
    failures += compile_and_run("evaluate_cbl_c", LANG_CBL, cbl_evaluate, false,
                                "5");
    failures += compile_and_run("evaluate_cbl_cpp", LANG_CBL, cbl_evaluate, true,
                                "5");

    const char *cbl_scoped =
        "IDENTIFICATION DIVISION.\n"
        "PROGRAM-ID. SCOPED.\n"
        "DATA DIVISION.\n"
        "WORKING-STORAGE SECTION.\n"
        "01 I PIC 9(2) VALUE 0.\n"
        "01 TOTAL PIC 9(3) VALUE 0.\n"
        "01 LEFT-GROUP.\n"
        "  05 SHARED PIC 9(2) VALUE 2.\n"
        "01 RIGHT-GROUP.\n"
        "  05 SHARED PIC 9(2) VALUE 0.\n"
        "PROCEDURE DIVISION.\n"
        "MAIN.\n"
        "  PERFORM WITH TEST AFTER VARYING I FROM 1 BY 1 UNTIL I > 3\n"
        "    IF I = 2\n"
        "      ADD I TO TOTAL\n"
        "    END-IF\n"
        "  END-PERFORM.\n"
        "  MOVE CORRESPONDING LEFT-GROUP TO RIGHT-GROUP.\n"
        "  ADD 2 TO TOTAL GIVING TOTAL.\n"
        "  DISPLAY 'SCOPED=' TOTAL.\n"
        "  GOBACK.\n";
    failures += compile_and_run("scoped_cbl_c", LANG_CBL, cbl_scoped, false,
                                "SCOPED=4");
    failures += compile_and_run("scoped_cbl_cpp", LANG_CBL, cbl_scoped, true,
                                "SCOPED=4");

    const char *cbl_strings =
        "IDENTIFICATION DIVISION.\n"
        "PROGRAM-ID. STRINGOPS.\n"
        "DATA DIVISION.\n"
        "WORKING-STORAGE SECTION.\n"
        "01 OUT PIC X(12) VALUE SPACES.\n"
        "01 A PIC X(3) VALUE 'AB'.\n"
        "01 B PIC X(3) VALUE 'CD'.\n"
        "01 KIND PIC 9 VALUE 1.\n"
        "01 FLAG PIC X VALUE 'A'.\n"
        "PROCEDURE DIVISION.\n"
        "MAIN.\n"
        "  STRING A DELIMITED BY SIZE B DELIMITED BY SIZE INTO OUT.\n"
        "  EVALUATE KIND ALSO FLAG\n"
        "    WHEN 1 ALSO 'A'\n"
        "      INSPECT OUT REPLACING ALL 'B' BY 'X'.\n"
        "    WHEN 2 ALSO 'B'\n"
        "      CONTINUE.\n"
        "  END-EVALUATE.\n"
        "  MOVE 'Z' TO OUT(1:1).\n"
        "  DISPLAY OUT.\n"
        "  STOP RUN.\n";
    failures += compile_and_run("strings_cbl_c", LANG_CBL, cbl_strings, false,
                                "ZXCD");
    failures += compile_and_run("strings_cbl_cpp", LANG_CBL, cbl_strings, true,
                                "ZXCD");

    {
        const char *cbl_file =
            "IDENTIFICATION DIVISION.\n"
            "PROGRAM-ID. FILETEST.\n"
            "ENVIRONMENT DIVISION.\n"
            "INPUT-OUTPUT SECTION.\n"
            "FILE-CONTROL.\n"
            "SELECT TEST-FILE ASSIGN TO \"bin/cbl-seq.txt\" FILE STATUS IS IO-STATUS.\n"
            "DATA DIVISION.\n"
            "FILE SECTION.\n"
            "FD TEST-FILE.\n"
            "01 FILE-REC PIC X(10).\n"
            "WORKING-STORAGE SECTION.\n"
            "01 IO-STATUS PIC XX.\n"
            "01 READ-REC PIC X(10).\n"
            "PROCEDURE DIVISION.\n"
            "MAIN.\n"
            "  MOVE 'HELLO' TO FILE-REC.\n"
            "  OPEN OUTPUT TEST-FILE.\n"
            "  WRITE FILE-REC.\n"
            "  CLOSE TEST-FILE.\n"
            "  OPEN INPUT TEST-FILE.\n"
            "  READ TEST-FILE INTO READ-REC.\n"
            "  DISPLAY READ-REC.\n"
            "  CLOSE TEST-FILE.\n"
            "  STOP RUN.\n";
        failures += compile_and_run("file_cbl_c", LANG_CBL, cbl_file, false,
                                    "HELLO");
        failures += compile_and_run("file_cbl_cpp", LANG_CBL, cbl_file, true,
                                    "HELLO");
    }

    failures += expect_cobol_diagnostic(
        "indexed unsupported",
        "ENVIRONMENT DIVISION.\nORGANIZATION IS INDEXED.\n"
        "PROCEDURE DIVISION.\nSTOP RUN.\n",
        "indexed/relative");

    const char *cbl_call =
        "IDENTIFICATION DIVISION.\n"
        "PROGRAM-ID. CALLTEST.\n"
        "DATA DIVISION.\n"
        "WORKING-STORAGE SECTION.\n"
        "01 RESULT PIC S9(3) VALUE 0.\n"
        "LINKAGE SECTION.\n"
        "01 ARG PIC S9(3).\n"
        "PROCEDURE DIVISION USING ARG.\n"
        "MAIN.\n"
        "  CALL 'abs' USING BY VALUE -5 RETURNING RESULT.\n"
        "  DISPLAY RESULT.\n"
        "  GOBACK.\n";
    failures += compile_and_run("call_cbl_c", LANG_CBL, cbl_call, false, "5");
    failures += compile_and_run("call_cbl_cpp", LANG_CBL, cbl_call, true, "5");

    const char *cbl_foundation =
        "000100 IDENTIFICATION DIVISION.\n"
        "000200 PROGRAM-ID. STRUCTURED.\n"
        "000300 DATA DIVISION.\n"
        "000400 WORKING-STORAGE SECTION.\n"
        "000500 01 RECORD.\n"
        "000600     05 CODE PIC X(3) VALUE 'OK'.\n"
        "000700     88 CODE-IS-OK VALUE 'OK'.\n"
        "000800     05 COUNT PIC 9(3) COMP VALUE 2.\n"
        "000900     05 AMOUNT PIC S9(3)V99 PACKED-DECIMAL VALUE 1.25.\n"
        "001000     05 EDITED PIC -ZZZ9.99.\n"
        "001100     05 TABLE-ITEM PIC 9(2) OCCURS 3 TIMES.\n"
        "001200 PROCEDURE DIVISION.\n"
        "001300 MAIN.\n"
        "001400     MOVE\n"
        "001500       AMOUNT TO EDITED.\n"
        "001600     IF CODE-IS-OK\n"
        "001700       DISPLAY 'FOUND=' EDITED 'AT\n"
        "001800-               'ION'.\n"
        "001900     END-IF.\n"
        "002000     DISPLAY COUNT.\n"
        "002100     STOP RUN.\n";
    failures += compile_and_run("foundation_cbl_cpp", LANG_CBL, cbl_foundation,
                                true, "FOUND=    1.25ATION");
    failures += compile_and_run("foundation_cbl_c", LANG_CBL, cbl_foundation,
                                false, "FOUND=    1.25ATION");
    failures += expect_cobol_diagnostic(
        "missing copybook", "COPY MISSING-BOOK.\nPROCEDURE DIVISION.\nSTOP RUN.\n",
        "copybook not found");

    {
        const char *cbl_data_model =
            "IDENTIFICATION DIVISION.\n"
            "PROGRAM-ID. DATAMODEL.\n"
            "DATA DIVISION.\n"
            "WORKING-STORAGE SECTION.\n"
            "01 IDX PIC 9 VALUE 1.\n"
            "01 TABLE-GROUP.\n"
            "  05 ROW OCCURS 3 TIMES.\n"
            "    10 NUM PIC 9(2).\n"
            "    10 STATE PIC X.\n"
            "      88 IS-YES VALUE 'Y'.\n"
            "01 OTHER-GROUP.\n"
            "  05 NUM PIC 9(2).\n"
            "01 RAW PIC X(4) VALUE 'ABCD'.\n"
            "01 RAW-VIEW REDEFINES RAW.\n"
            "  05 FIRST PIC X.\n"
            "  05 REST PIC X(3).\n"
            "01 TEXT-OUT PIC X(5).\n"
            "01 SMALL-OUT PIC X(2).\n"
            "01 RESULT PIC 9(2) VALUE 0.\n"
            "01 SIGNED-VALUE PIC S9(3) SIGN IS LEADING SEPARATE VALUE -5.\n"
            "01 TRAILING-VALUE PIC 9(2) SIGN IS TRAILING SEPARATE VALUE 4.\n"
            "01 EDITED PIC +ZZZ9.99-.\n"
            "01 BLANKED PIC ZZZ9 BLANK WHEN ZERO.\n"
            "01 CURRENCY-EDIT PIC $ZZ,ZZ9.99.\n"
            "01 STAR-EDIT PIC ***9.\n"
            "01 D-SOURCE PIC 9V99 VALUE 1.25.\n"
            "01 D-TARGET PIC 9V999.\n"
            "01 WHOLE PIC 9.\n"
            "PROCEDURE DIVISION.\n"
            "MAIN.\n"
            "  MOVE 7 TO NUM OF ROW OF TABLE-GROUP(IDX).\n"
            "  MOVE 'Y' TO STATE OF ROW(IDX).\n"
            "  SET IDX UP BY 1.\n"
            "  MOVE 9 TO NUM OF ROW(IDX + 1).\n"
            "  SET IDX DOWN BY 1.\n"
            "  IF IS-YES OF ROW OF TABLE-GROUP(IDX)\n"
            "    MOVE NUM OF ROW(IDX) TO RESULT.\n"
            "  END-IF.\n"
            "  MOVE 'Z' TO FIRST OF RAW-VIEW.\n"
            "  MOVE 'AB' TO TEXT-OUT.\n"
            "  MOVE 'WXYZ' TO SMALL-OUT.\n"
            "  MOVE 1234.5 TO EDITED.\n"
            "  MOVE 0 TO BLANKED.\n"
            "  MOVE 1234.5 TO CURRENCY-EDIT.\n"
            "  MOVE 7 TO STAR-EDIT.\n"
            "  MOVE D-SOURCE TO D-TARGET.\n"
            "  MOVE D-SOURCE TO WHOLE.\n"
            "  DISPLAY 'DATA=' RESULT RAW '[' TEXT-OUT ']' SMALL-OUT EDITED BLANKED SIGNED-VALUE TRAILING-VALUE CURRENCY-EDIT STAR-EDIT D-TARGET WHOLE.\n"
            "  STOP RUN.\n";
        failures += compile_and_run("data_model_cbl_c", LANG_CBL,
                                    cbl_data_model, false,
                                    "DATA=7ZBCD[AB   ]WX+1234.50     -54+$ 1,234.50***71.2501");
        failures += compile_and_run("data_model_cbl_cpp", LANG_CBL,
                                    cbl_data_model, true,
                                    "DATA=7ZBCD[AB   ]WX+1234.50     -54+$ 1,234.50***71.2501");
    }

    failures += expect_cobol_diagnostic(
        "occurs subscript",
        "DATA DIVISION.\nWORKING-STORAGE SECTION.\n"
        "01 T.\n05 A PIC 9 OCCURS 2 TIMES.\n"
        "PROCEDURE DIVISION.\nMOVE 1 TO A(3).\nSTOP RUN.\n",
        "OCCURS range");
    failures += expect_cobol_diagnostic(
        "missing subscript",
        "DATA DIVISION.\nWORKING-STORAGE SECTION.\n"
        "01 A PIC 9 OCCURS 2 TIMES.\n"
        "PROCEDURE DIVISION.\nMOVE 1 TO A.\nSTOP RUN.\n",
        "requires 1 subscript");
    failures += expect_cobol_diagnostic(
        "redefines layout",
        "DATA DIVISION.\nWORKING-STORAGE SECTION.\n"
        "01 A PIC X(4).\n01 B REDEFINES A PIC 9(4).\n"
        "PROCEDURE DIVISION.\nSTOP RUN.\n",
        "REDEFINES");
    failures += expect_cobol_diagnostic(
        "group move layout",
        "DATA DIVISION.\nWORKING-STORAGE SECTION.\n"
        "01 A.\n05 X PIC X.\n01 B.\n05 Y PIC X(2).\n"
        "PROCEDURE DIVISION.\nMOVE A TO B.\nSTOP RUN.\n",
        "equally sized");

    {
        const char *copy_path = "bin/foundation-copy.cpy";
        FILE *copy = fopen(copy_path, "w");
        if (!copy) {
            fprintf(stderr, "Cannot create copybook fixture\n");
            failures++;
        } else {
            fputs("01 :PREFIX:-DATA.\n"
                  "   05 :PREFIX:-VALUE PIC 9(3)V99 COMP-3 VALUE 4.25.\n",
                  copy);
            fclose(copy);
            const char *source =
                "DATA DIVISION.\n"
                "WORKING-STORAGE SECTION.\n"
                "COPY \"foundation-copy.cpy\" REPLACING "
                "==:PREFIX:== BY ==WS==.\n"
                "PROCEDURE DIVISION.\n"
                "MAIN.\n"
                "DISPLAY WS-VALUE.\n"
                "STOP RUN.\n";
            static char output[131072], diagnostic[512] = {0};
            bool ok = aft_transpile_cobol_path_ex(
                source, "bin/copy-driver.cbl", true, output, sizeof(output),
                diagnostic, sizeof(diagnostic), NULL);
            if (!ok || !strstr(output, "} WS_DATA;") ||
                !strstr(output, "WS_DATA.WS_VALUE")) {
                fprintf(stderr, "COPY REPLACING failed: %s\n%s\n",
                        diagnostic, output);
                failures++;
            }
            remove(copy_path);
        }
    }
    {
        (void)aft_test_mkdir("bin/configured-copy");
        const char *copy_path = "bin/configured-copy/project-data.cpy";
        const char *manifest_path = "bin/.aftproject";
        FILE *copy = fopen(copy_path, "w");
        FILE *manifest = fopen(manifest_path, "w");
        if (copy && manifest) {
            fputs("01 CONFIGURED-VALUE PIC 9(2) VALUE 42.\n", copy);
            fputs("copy_paths = [\"configured-copy\"]\n", manifest);
        }
        if (copy) fclose(copy);
        if (manifest) fclose(manifest);
        const char *source =
            "DATA DIVISION.\nWORKING-STORAGE SECTION.\n"
            "COPY project-data.\nPROCEDURE DIVISION.\n"
            "DISPLAY CONFIGURED-VALUE.\nSTOP RUN.\n";
        static char output[131072], diagnostic[512] = {0};
        bool ok = aft_transpile_cobol_path_ex(
            source, "bin/configured-driver.cbl", true, output,
            sizeof(output), diagnostic, sizeof(diagnostic), NULL);
        if (!ok || !strstr(output, "CONFIGURED_VALUE")) {
            fprintf(stderr, "configured COPY path failed: %s\n", diagnostic);
            failures++;
        }
        remove(copy_path);
        remove(manifest_path);
        (void)aft_test_rmdir("bin/configured-copy");
    }
#ifndef _WIN32
    {
        FILE *copy = fopen("bin/probe.cpy", "w");
        if (!copy) {
            fprintf(stderr, "Cannot create long-path copybook fixture\n");
            failures++;
        } else {
            fputs("01 WRONG-BOOK PIC 9.\n", copy);
            fclose(copy);
            char base[2038] = "bin";
            for (size_t i = 3; i < sizeof(base) - 1; i += 2) {
                base[i] = '/';
                base[i + 1] = '.';
            }
            base[sizeof(base) - 1] = '\0';
            CobolBuffer output = {0};
            char diagnostic[512] = {0};
            cobol_load_copy_paths(NULL);
            if (cobol_preprocess("COPY \"probe.cpyX\".\n", base, &output,
                                 diagnostic, sizeof(diagnostic), 0) ||
                !strstr(diagnostic, "copybook not found")) {
                fprintf(stderr, "Overlong COPY path was not rejected: %s\n",
                        diagnostic);
                failures++;
            }
            free(output.text);
            remove("bin/probe.cpy");
        }
    }
#endif

    const char *cbl_milestone_control =
        "IDENTIFICATION DIVISION.\n"
        "PROGRAM-ID. M2CONTROL.\n"
        "DATA DIVISION.\n"
        "WORKING-STORAGE SECTION.\n"
        "01 N PIC 9(2) VALUE 0.\n"
        "01 R PIC 9 VALUE 0.\n"
        "PROCEDURE DIVISION.\n"
        "MAIN.\n"
        "  ADD 1 TO N.\n"
        "  GO TO B.\n"
        "A.\n"
        "  ADD 20 TO N.\n"
        "B.\n"
        "  ADD 2 TO N.\n"
        "  EXIT.\n"
        "C.\n"
        "  ADD 4 TO N.\n"
        "  MOVE 3 TO R.\n"
        "  DISPLAY 'FLOW=' N.\n"
        "  STOP RUN.\n";
    failures += compile_and_run("m2_control_c", LANG_CBL, cbl_milestone_control,
                                false, "FLOW=7");
    failures += compile_and_run("m2_control_cpp", LANG_CBL, cbl_milestone_control,
                                true, "FLOW=7");

    const char *cbl_milestone_thru =
        "IDENTIFICATION DIVISION.\n"
        "PROGRAM-ID. M2THRU.\n"
        "DATA DIVISION.\n"
        "WORKING-STORAGE SECTION.\n"
        "01 N PIC 9(2) VALUE 0.\n"
        "01 A PIC 9 VALUE 1.\n"
        "01 B PIC 9 VALUE 2.\n"
        "PROCEDURE DIVISION.\n"
        "MAIN.\n"
        "  PERFORM ADD-ONE THRU ADD-TWO 2 TIMES.\n"
        "  PERFORM TEST AFTER UNTIL N > 0\n"
        "    ADD 1 TO N\n"
        "  END-PERFORM.\n"
        "  EVALUATE A ALSO B\n"
        "    WHEN 1 ALSO 2\n"
        "      EVALUATE N\n"
        "        WHEN 7\n"
        "          CONTINUE\n"
        "        WHEN OTHER\n"
        "          ADD 1 TO N\n"
        "      END-EVALUATE\n"
        "  END-EVALUATE.\n"
        "  DISPLAY 'THRU=' N.\n"
        "  STOP RUN.\n"
        "ADD-ONE.\n"
        "  ADD 1 TO N.\n"
        "ADD-TWO.\n"
        "  ADD 2 TO N.\n"
        "  EXIT.\n";
    failures += compile_and_run("m2_thru_c", LANG_CBL, cbl_milestone_thru,
                                false, "THRU=7");
    failures += compile_and_run("m2_thru_cpp", LANG_CBL, cbl_milestone_thru,
                                true, "THRU=7");

    const char *cbl_milestone_search =
        "IDENTIFICATION DIVISION.\n"
        "PROGRAM-ID. M2SEARCH.\n"
        "DATA DIVISION.\n"
        "WORKING-STORAGE SECTION.\n"
        "01 TAB.\n"
        "  05 ITEM PIC 9 OCCURS 4 TIMES INDEXED BY IDX.\n"
        "01 RESULT PIC 9 VALUE 0.\n"
        "01 IN-TEXT PIC X(20) VALUE 'ONE,TWO,THREE'.\n"
        "01 A PIC X(8).\n"
        "01 B PIC X(8).\n"
        "01 C PIC X(8).\n"
        "01 PTR PIC 9 VALUE 5.\n"
        "01 TALLY PIC 9 VALUE 0.\n"
        "PROCEDURE DIVISION.\n"
        "MAIN.\n"
        "  MOVE 2 TO ITEM(1).\n"
        "  MOVE 3 TO ITEM(2).\n"
        "  MOVE 4 TO ITEM(3).\n"
        "  SEARCH ALL ITEM\n"
        "    AT END\n"
        "      MOVE 9 TO RESULT\n"
        "    WHEN ITEM(IDX) = 3\n"
        "      MOVE IDX TO RESULT\n"
        "  END-SEARCH.\n"
        "  UNSTRING IN-TEXT DELIMITED BY ',' INTO A B C WITH POINTER PTR TALLYING IN TALLY.\n"
        "  DISPLAY 'SEARCH=' RESULT A TALLY.\n"
        "  STOP RUN.\n";
    failures += compile_and_run("m2_search_c", LANG_CBL, cbl_milestone_search,
                                false, "SEARCH=2TWO");
    failures += compile_and_run("m2_search_cpp", LANG_CBL, cbl_milestone_search,
                                true, "SEARCH=2TWO");

    const char *cbl_milestone_call =
        "IDENTIFICATION DIVISION.\n"
        "PROGRAM-ID. M2CALL.\n"
        "DATA DIVISION.\n"
        "WORKING-STORAGE SECTION.\n"
        "01 PROGRAM-NAME PIC X(3) VALUE 'abs'.\n"
        "01 ARG PIC S9(3) VALUE -8.\n"
        "01 RESULT PIC 9(3) VALUE 0.\n"
        "PROCEDURE DIVISION.\n"
        "MAIN.\n"
        "  CALL PROGRAM-NAME USING BY VALUE ARG RETURNING RESULT\n"
        "    ON EXCEPTION\n"
        "      MOVE 9 TO RESULT\n"
        "  END-CALL.\n"
        "  DISPLAY 'CALL=' RESULT.\n"
        "  STOP RUN.\n";
    failures += compile_and_run("m2_call_c", LANG_CBL, cbl_milestone_call,
                                false, "CALL=8");
    failures += compile_and_run("m2_call_cpp", LANG_CBL, cbl_milestone_call,
                                true, "CALL=8");

    const char *cbl_milestone_call_modes =
        "IDENTIFICATION DIVISION.\n"
        "PROGRAM-ID. M2MODES.\n"
        "DATA DIVISION.\n"
        "WORKING-STORAGE SECTION.\n"
        "01 BUFFER PIC X(3) VALUE 'Z'.\n"
        "PROCEDURE DIVISION.\n"
        "MAIN.\n"
        "  CALL 'memset' USING BY CONTENT BUFFER BY VALUE 65 BY VALUE 1.\n"
        "  DISPLAY BUFFER.\n"
        "  CALL 'memset' USING BY REFERENCE BUFFER BY VALUE 66 BY VALUE 1.\n"
        "  DISPLAY BUFFER.\n"
        "  STOP RUN.\n";
    failures += compile_and_run("m2_modes_c", LANG_CBL, cbl_milestone_call_modes,
                                false, "Z\nB");
    failures += compile_and_run("m2_modes_cpp", LANG_CBL,
                                cbl_milestone_call_modes, true, "Z\nB");

    const char *cbl_milestone_file =
        "IDENTIFICATION DIVISION.\n"
        "PROGRAM-ID. M2FILE.\n"
        "ENVIRONMENT DIVISION.\n"
        "INPUT-OUTPUT SECTION.\n"
        "FILE-CONTROL.\n"
        "SELECT KFILE ASSIGN TO \"bin/m2-relative.txt\" ORGANIZATION IS RELATIVE FILE STATUS IS FS.\n"
        "DATA DIVISION.\n"
        "FILE SECTION.\n"
        "FD KFILE.\n"
        "01 KREC PIC X(12).\n"
        "WORKING-STORAGE SECTION.\n"
        "01 FS PIC XX.\n"
        "01 GOT PIC X(12).\n"
        "PROCEDURE DIVISION.\n"
        "MAIN.\n"
        "  OPEN OUTPUT KFILE.\n"
        "  MOVE 'ALPHA' TO KREC.\n"
        "  WRITE KREC.\n"
        "  MOVE 'BETA' TO KREC.\n"
        "  WRITE KREC.\n"
        "  CLOSE KFILE.\n"
        "  OPEN INPUT KFILE.\n"
        "  START KFILE KEY IS 'BETA'\n"
        "    INVALID KEY\n"
        "      MOVE 'ZZ' TO GOT\n"
        "  END-START.\n"
        "  READ KFILE NEXT RECORD INTO GOT\n"
        "    AT END\n"
        "      MOVE 'EE' TO GOT\n"
        "  END-READ.\n"
        "  CLOSE KFILE.\n"
        "  OPEN I-O KFILE.\n"
        "  DELETE KFILE KEY IS 'BETA'\n"
        "    INVALID KEY\n"
        "      DISPLAY 'DELETE-FAILED'\n"
        "  END-DELETE.\n"
        "  CLOSE KFILE.\n"
        "  OPEN INPUT KFILE.\n"
        "  READ KFILE INTO GOT.\n"
        "  DISPLAY 'K=' GOT 'FS=' FS.\n"
        "  CLOSE KFILE.\n"
        "  STOP RUN.\n";
    failures += compile_and_run("m2_file_c", LANG_CBL, cbl_milestone_file,
                                false, "K=ALPHA");
    failures += compile_and_run("m2_file_cpp", LANG_CBL, cbl_milestone_file,
                                true, "K=ALPHA");
    remove("bin/m2-relative.txt");

    const char *cbl_milestone_sort =
        "IDENTIFICATION DIVISION.\n"
        "PROGRAM-ID. M2SORT.\n"
        "ENVIRONMENT DIVISION.\n"
        "INPUT-OUTPUT SECTION.\n"
        "FILE-CONTROL.\n"
        "SELECT IN-FILE ASSIGN TO \"bin/m2-sort-in.txt\".\n"
        "SELECT OUT-FILE ASSIGN TO \"bin/m2-sort-out.txt\".\n"
        "SELECT SORT-WORK.\n"
        "DATA DIVISION.\n"
        "FILE SECTION.\n"
        "FD IN-FILE.\n"
        "01 REC-IN PIC X(12).\n"
        "FD OUT-FILE.\n"
        "01 REC-OUT PIC X(12).\n"
        "SD SORT-WORK.\n"
        "01 REC PIC X(12).\n"
        "WORKING-STORAGE SECTION.\n"
        "01 GOT PIC X(12).\n"
        "PROCEDURE DIVISION.\n"
        "MAIN.\n"
        "  OPEN OUTPUT IN-FILE.\n"
        "  MOVE 'ZED' TO REC-IN.\n"
        "  WRITE REC-IN.\n"
        "  MOVE 'ALPHA' TO REC-IN.\n"
        "  WRITE REC-IN.\n"
        "  CLOSE IN-FILE.\n"
        "  SORT SORT-WORK ON ASCENDING KEY REC USING IN-FILE GIVING OUT-FILE.\n"
        "  OPEN INPUT OUT-FILE.\n"
        "  READ OUT-FILE INTO GOT.\n"
        "  DISPLAY 'SORT=' GOT.\n"
        "  CLOSE OUT-FILE.\n"
        "  STOP RUN.\n";
    failures += compile_and_run("m2_sort_c", LANG_CBL, cbl_milestone_sort,
                                false, "SORT=ALPHA");
    failures += compile_and_run("m2_sort_cpp", LANG_CBL, cbl_milestone_sort,
                                true, "SORT=ALPHA");
    remove("bin/m2-sort-in.txt");
    remove("bin/m2-sort-out.txt");

    const char *cbl_milestone_merge =
        "IDENTIFICATION DIVISION.\nPROGRAM-ID. M2MERGE.\n"
        "ENVIRONMENT DIVISION.\nINPUT-OUTPUT SECTION.\nFILE-CONTROL.\n"
        "SELECT IN-ONE ASSIGN TO \"bin/m2-merge-one.txt\".\n"
        "SELECT IN-TWO ASSIGN TO \"bin/m2-merge-two.txt\".\n"
        "SELECT MERGE-OUT ASSIGN TO \"bin/m2-merge-out.txt\".\n"
        "SELECT MERGE-WORK.\nDATA DIVISION.\nFILE SECTION.\n"
        "FD IN-ONE.\n01 ONE-REC PIC X(8).\n"
        "FD IN-TWO.\n01 TWO-REC PIC X(8).\n"
        "FD MERGE-OUT.\n01 OUT-REC PIC X(8).\n"
        "SD MERGE-WORK.\n01 MERGE-REC PIC X(8).\n"
        "WORKING-STORAGE SECTION.\n01 GOT PIC X(8).\n"
        "PROCEDURE DIVISION.\nMAIN.\n"
        "OPEN OUTPUT IN-ONE.\nMOVE 'BETA' TO ONE-REC.\nWRITE ONE-REC.\nCLOSE IN-ONE.\n"
        "OPEN OUTPUT IN-TWO.\nMOVE 'ALPHA' TO TWO-REC.\nWRITE TWO-REC.\nCLOSE IN-TWO.\n"
        "MERGE MERGE-WORK ON ASCENDING KEY MERGE-REC USING IN-ONE IN-TWO GIVING MERGE-OUT.\n"
        "OPEN INPUT MERGE-OUT.\nREAD MERGE-OUT INTO GOT.\n"
        "DISPLAY 'MERGE=' GOT.\nCLOSE MERGE-OUT.\nSTOP RUN.\n";
    failures += compile_and_run("m2_merge_c", LANG_CBL, cbl_milestone_merge,
                                false, "MERGE=ALPHA");
    failures += compile_and_run("m2_merge_cpp", LANG_CBL, cbl_milestone_merge,
                                true, "MERGE=ALPHA");
    remove("bin/m2-merge-one.txt");
    remove("bin/m2-merge-two.txt");
    remove("bin/m2-merge-out.txt");

    failures += expect_cobol_diagnostic(
        "fixed directive",
        ">>SET SOURCEFORMAT \"FIXED\"\nPROCEDURE DIVISION.\nSTOP RUN.\n",
        "compiler directive");
    {
        const char *sort_procedure =
            "DATA DIVISION.\nWORKING-STORAGE SECTION.\n"
            "01 GOT PIC X(8).\nSD SORT-WORK.\n01 SORT-REC PIC X(8).\n"
            "PROCEDURE DIVISION.\nMAIN.\n"
            "MOVE 'PROC' TO SORT-REC.\n"
            "SORT SORT-WORK ON ASCENDING KEY SORT-REC "
            "INPUT PROCEDURE IS LOAD-ONE OUTPUT PROCEDURE IS SHOW-ONE.\n"
            "STOP RUN.\n"
            "LOAD-ONE.\nRELEASE SORT-REC.\nEXIT.\n"
            "SHOW-ONE.\nRETURN SORT-WORK INTO GOT\n"
            "AT END\nMOVE 'EMPTY' TO GOT\nEND-RETURN.\n"
            "DISPLAY 'PROC=' GOT.\nEXIT.\n";
        failures += compile_and_run("sort_procedure_c", LANG_CBL,
                                    sort_procedure, false, "PROC=PROC");
        failures += compile_and_run("sort_procedure_cpp", LANG_CBL,
                                    sort_procedure, true, "PROC=PROC");
        remove("aft.dat.aft-input");
        remove("aft.dat.aft-sort");
    }
    failures += expect_cobol_diagnostic(
        "search bounded",
        "01 A PIC 9.\nPROCEDURE DIVISION.\nSEARCH A VARYING I\nWHEN A = 1\nCONTINUE\nEND-SEARCH.\n",
        "OCCURS");
    failures += expect_cobol_diagnostic(
        "static call exception",
        "PROCEDURE DIVISION.\nCALL 'abs' USING BY VALUE 1\nON EXCEPTION\nCONTINUE\nEND-CALL.\n",
        "dynamic program name");

    failures += expect_error(
        "malformed_evaluate",
        LANG_CBL,
        "PROCEDURE DIVISION.\nEVALUATE X\nWHEN 1\nDISPLAY 1\n");

    failures += expect_semantic_error(
        "cobol missing paragraph",
        LANG_CBL,
        "PROCEDURE DIVISION.\nMOVE 1 TO MISSING.\nSTOP RUN.\n");

    {
        static char output[131072], diagnostic[512];
        AftTranslationMetadata meta;
        bool ok = aft_transpile_cobol_ex(
            cbl_runtime, true, output, sizeof(output), diagnostic,
            sizeof(diagnostic), &meta);
        if (!ok || meta.approximate_statements == 0 ||
            meta.supported_statements == 0) {
            fprintf(stderr, "Confidence metadata failed: %s\n", diagnostic);
            failures++;
        }
    }
    {
        const char *nested =
            "IDENTIFICATION DIVISION.\nPROGRAM-ID. NESTED.\n"
            "DATA DIVISION.\nWORKING-STORAGE SECTION.\n"
            "01 REC.\n"
            "  05 RAW PIC X(4) VALUE 'ABCD'.\n"
            "  05 VIEW REDEFINES RAW.\n"
            "    10 FIRST PIC X.\n"
            "    10 REST PIC X(3).\n"
            "  05 N PIC 99 VALUE 2.\n"
            "PROCEDURE DIVISION.\n"
            "MAIN.\n"
            "MOVE 'Z' TO FIRST OF VIEW.\n"
            "MOVE 999 TO N.\n"
            "IF N IS GREATER THAN OR EQUAL TO 90 AND N IS NOT EQUAL TO 0\n"
            "DISPLAY RAW ZERO.\n"
            "END-IF.\n"
            "STOP RUN.\n";
        failures += compile_and_run("nested_redefines_c", LANG_CBL, nested,
                                    false, "ZBCD0");
        failures += compile_and_run("nested_redefines_cpp", LANG_CBL, nested,
                                    true, "ZBCD0");
    }
    {
        const char *overflow =
            "DATA DIVISION.\nWORKING-STORAGE SECTION.\n"
            "01 N PIC 99 VALUE 99.\n"
            "01 D PIC 9V9 VALUE 0.\n"
            "PROCEDURE DIVISION.\nMAIN.\n"
            "ADD 1 TO N ON SIZE ERROR MOVE 7 TO N.\n"
            "COMPUTE D ROUNDED = 1.25.\n"
            "DISPLAY N D.\nSTOP RUN.\n";
        failures += compile_and_run("cobol_size_error_c", LANG_CBL, overflow,
                                    false, "71.3");
        failures += compile_and_run("cobol_size_error_cpp", LANG_CBL, overflow,
                                    true, "71.3");
    }
    {
        const char *odo =
            "DATA DIVISION.\nWORKING-STORAGE SECTION.\n"
            "01 ACTIVE PIC 9 VALUE 2.\n"
            "01 TABLE OCCURS 0 TO 3 TIMES DEPENDING ON ACTIVE.\n"
            "  05 ITEM PIC 9.\n"
            "PROCEDURE DIVISION.\nMAIN.\n"
            "MOVE 4 TO ITEM(2).\nDISPLAY 'ODO=' ITEM(2).\nSTOP RUN.\n";
        failures += compile_and_run("cobol_odo_c", LANG_CBL, odo, false,
                                    "ODO=4");
        failures += compile_and_run("cobol_odo_cpp", LANG_CBL, odo, true,
                                    "ODO=4");
    }
    {
        const char *directives =
            ">>DEFINE FINAL\nREPLACE ==N== BY ==RESULT==.\n"
            "DATA DIVISION.\nWORKING-STORAGE SECTION.\n"
            "01 N PIC 9 VALUE 1.\n"
            ">>IF FINAL IS DEFINED\n01 ENABLED PIC 9 VALUE 6.\n>>ELSE\n"
            "01 ENABLED PIC 9 VALUE 0.\n>>END-IF\n"
            "PROCEDURE DIVISION.\n"
            "DISPLAY RESULT ENABLED.\nSTOP RUN.\n";
        failures += compile_and_run("cobol_directives_c", LANG_CBL,
                                    directives, false, "16");
        failures += compile_and_run("cobol_directives_cpp", LANG_CBL,
                                    directives, true, "16");
    }
    {
        const char *unstring =
            "DATA DIVISION.\nWORKING-STORAGE SECTION.\n"
            "01 SOURCE-TEXT PIC X(12) VALUE 'A,B'.\n"
            "01 A PIC X(4).\n01 B PIC X(4).\n01 DELIM PIC X.\n"
            "01 COUNT-1 PIC 9 VALUE 0.\n01 TALLY PIC 9 VALUE 0.\n"
            "PROCEDURE DIVISION.\n"
            "UNSTRING SOURCE-TEXT DELIMITED BY ',' INTO A DELIMITER IN DELIM "
            "COUNT IN COUNT-1 B TALLYING IN TALLY\n"
            "  ON OVERFLOW\nMOVE 9 TO COUNT-1\n"
            "END-UNSTRING.\nDISPLAY A DELIM COUNT-1 TALLY.\nSTOP RUN.\n";
        failures += compile_and_run("cobol_unstring_c", LANG_CBL, unstring,
                                    false, "A   ,1");
        failures += compile_and_run("cobol_unstring_cpp", LANG_CBL, unstring,
                                    true, "A   ,1");
    }
    {
        static char output[131072], diagnostic[512] = {0};
        bool ok = aft_transpile_cobol(
            "DATA DIVISION.\nWORKING-STORAGE SECTION.\n"
            "01 ARG PIC 9 VALUE 1.\nPROCEDURE DIVISION.\n"
            "CALL 'WORKER' USING BY REFERENCE ARG RETURNING ARG.\nSTOP RUN.\n",
            true, output, sizeof(output), diagnostic, sizeof(diagnostic));
        if (!ok || !strstr(output, "extern long WORKER(void *);")) {
            fprintf(stderr, "CALL prototype fidelity failed: %s\n%s\n",
                    diagnostic, output);
            failures++;
        }
    }
    failures += expect_cobol_diagnostic(
        "variable occurs unsupported",
        "DATA DIVISION.\nWORKING-STORAGE SECTION.\n"
        "01 N PIC 9.\n01 A PIC X OCCURS 1 TO N TIMES DEPENDING ON N.\n"
        "PROCEDURE DIVISION.\nSTOP RUN.\n",
        "variable/ranged OCCURS");
    failures += expect_cobol_diagnostic(
        "unsupported PIC unsupported",
        "DATA DIVISION.\nWORKING-STORAGE SECTION.\n"
        "01 EXP PIC 9(2)E9.\nPROCEDURE DIVISION.\nSTOP RUN.\n",
        "unsupported COBOL PIC category");
    {
        static char output[131072], diagnostic[512] = {0};
        AftTranslationMetadata meta;
        const char *mapped =
            "000100 IDENTIFICATION DIVISION.\n"
            "000200 PROGRAM-ID. MAPPED.\n"
            "000300 DATA DIVISION.\n"
            "000400 WORKING-STORAGE SECTION.\n"
            "000500 01 N PIC 9 VALUE 1.\n"
            "000600 PROCEDURE DIVISION.\n"
            "000700 MAIN.\n"
            "000800     DISPLAY N.\n"
            "000900     STOP RUN.\n";
        bool ok = aft_transpile_cobol_ex(
            mapped, true, output, sizeof(output), diagnostic,
            sizeof(diagnostic), &meta);
        bool exact_statement_map = false;
        for (int i = 0; i < meta.count; i++)
            if (meta.items[i].source_line == 8 &&
                meta.items[i].source_column == 12 &&
                meta.items[i].target_line > 0)
                exact_statement_map = true;
        if (!ok || !exact_statement_map) {
            fprintf(stderr, "Exact COBOL source mapping failed: %s "
                    "(%d entries, first=%d:%d->%d)\n", diagnostic, meta.count,
                    meta.count ? meta.items[0].source_line : 0,
                    meta.count ? meta.items[0].source_column : 0,
                    meta.count ? meta.items[0].target_line : 0);
            failures++;
        }
    }
    failures += expect_error("malformed_cbl", LANG_CBL, "PROCEDURE DIVISION.\nMOVE 1.\n");
    /* COBOL entry wrapper & diagnostic line number */
    {
        static char cbl_out[131072], cbl_diag[512];
        bool ok = aft_transpile_cobol(
            "IDENTIFICATION DIVISION.\nPROGRAM-ID. SUBMOD.\n"
            "PROCEDURE DIVISION.\nSTOP RUN.\n",
            true, cbl_out, sizeof(cbl_out), cbl_diag, sizeof(cbl_diag));
        if (!ok || !strstr(cbl_out, "aft_cobol_entry()") ||
            strstr(cbl_out, "(long)main()")) {
            fprintf(stderr, "COBOL aft_cobol_entry wrapper check failed\n");
            failures++;
        }
        static AftDiagnostics cbl_diags;
        aft_collect_cobol_diagnostics(
            "IDENTIFICATION DIVISION.\nPROGRAM-ID. BAD.\n"
            "PROCEDURE DIVISION.\nMOVE 1.\nSTOP RUN.\n",
            &cbl_diags);
        if (cbl_diags.errors == 0 || cbl_diags.items[0].source_line <= 1) {
            fprintf(stderr,
                    "COBOL diagnostic line preservation failed (line=%d)\n",
                    cbl_diags.count ? cbl_diags.items[0].source_line : 0);
            failures++;
        }

        const char *cbl_comp12 =
            "IDENTIFICATION DIVISION.\n"
            "PROGRAM-ID. COMPFLOAT.\n"
            "DATA DIVISION.\n"
            "WORKING-STORAGE SECTION.\n"
            "01 F1 USAGE COMP-1 VALUE 1.5.\n"
            "01 D1 USAGE COMP-2 VALUE 2.25.\n"
            "PROCEDURE DIVISION.\n"
            "COMPUTE D1 = D1 + F1.\n"
            "DISPLAY D1.\n"
            "STOP RUN.\n";
        failures += compile_and_run("cbl_comp12_c", LANG_CBL, cbl_comp12, false,
                                    "3.75");
        failures += compile_and_run("cbl_comp12_cpp", LANG_CBL, cbl_comp12, true,
                                    "3.75");
    }
    {
        char tiny[64], diag[256];
        if (aft_transpile_cobol("IDENTIFICATION DIVISION.\nPROGRAM-ID. P.\n"
                                "PROCEDURE DIVISION.\nDISPLAY 1.\nSTOP RUN.\n",
                                false, tiny, sizeof(tiny), diag, sizeof(diag))) {
            fprintf(stderr, "COBOL overflow check failed\n");
            failures++;
        }
    }

    /* COBOL: INSPECT (TALLYING / CONVERTING) and STRING DELIMITED BY */
    {
        const char *cbl_str_insp =
            "       IDENTIFICATION DIVISION.\n"
            "       PROGRAM-ID. STRINSP.\n"
            "       DATA DIVISION.\n"
            "       WORKING-STORAGE SECTION.\n"
            "       01 S PIC X(10) VALUE 'abAba'.\n"
            "       01 A PIC X(10) VALUE 'HELLO '.\n"
            "       01 B PIC X(5) VALUE 'WORLD'.\n"
            "       01 OUT PIC X(20) VALUE SPACES.\n"
            "       01 CNT PIC 9(2) VALUE 0.\n"
            "       PROCEDURE DIVISION.\n"
            "           INSPECT S TALLYING CNT FOR ALL 'a'.\n"
            "           INSPECT S CONVERTING 'ab' TO 'AB'.\n"
            "           STRING A DELIMITED BY SPACE ' ' DELIMITED BY SIZE\n"
            "                  B DELIMITED BY SIZE INTO OUT.\n"
            "           DISPLAY CNT ' ' S ' ' OUT.\n"
            "           STOP RUN.\n";
        failures += compile_and_run("cbl_str_insp_c", LANG_CBL, cbl_str_insp, false,
                                    "2 ABABA HELLO WORLD");
        failures += compile_and_run("cbl_str_insp_cpp", LANG_CBL, cbl_str_insp, true,
                                    "2 ABABA HELLO WORLD");
    }

    /* COBOL: PERFORM VARYING ... AFTER */
    {
        const char *cbl_perf_after =
            "       IDENTIFICATION DIVISION.\n"
            "       PROGRAM-ID. PERFAFTER.\n"
            "       DATA DIVISION.\n"
            "       WORKING-STORAGE SECTION.\n"
            "       01 I PIC 9(2) VALUE 0.\n"
            "       01 J PIC 9(2) VALUE 0.\n"
            "       01 TOT PIC 9(3) VALUE 0.\n"
            "       PROCEDURE DIVISION.\n"
            "           PERFORM VARYING I FROM 1 BY 1 UNTIL I > 2\n"
            "                   AFTER J FROM 1 BY 1 UNTIL J > 3\n"
            "               ADD 1 TO TOT\n"
            "           END-PERFORM.\n"
            "           DISPLAY TOT.\n"
            "           STOP RUN.\n";
        failures += compile_and_run("cbl_perf_after_c", LANG_CBL, cbl_perf_after, false, "6");
        failures += compile_and_run("cbl_perf_after_cpp", LANG_CBL, cbl_perf_after, true, "6");
    }

    /* COBOL: INITIALIZE ... REPLACING */
    {
        const char *cbl_init_rep =
            "       IDENTIFICATION DIVISION.\n"
            "       PROGRAM-ID. INITREP.\n"
            "       DATA DIVISION.\n"
            "       WORKING-STORAGE SECTION.\n"
            "       01 REC.\n"
            "         05 N PIC 9(2) VALUE 0.\n"
            "         05 S PIC X(3) VALUE 'AAA'.\n"
            "       PROCEDURE DIVISION.\n"
            "           INITIALIZE REC REPLACING NUMERIC DATA BY 9\n"
            "               ALPHANUMERIC DATA BY 'X'.\n"
            "           DISPLAY N ' ' S.\n"
            "           STOP RUN.\n";
        failures += compile_and_run("cbl_init_rep_c", LANG_CBL, cbl_init_rep, false, "9 X");
        failures += compile_and_run("cbl_init_rep_cpp", LANG_CBL, cbl_init_rep, true, "9 X");
    }

    /* COBOL: STRING ... WITH POINTER */
    {
        const char *cbl_str_ptr =
            "       IDENTIFICATION DIVISION.\n"
            "       PROGRAM-ID. STRPTR.\n"
            "       DATA DIVISION.\n"
            "       WORKING-STORAGE SECTION.\n"
            "       01 OUT PIC X(20) VALUE SPACES.\n"
            "       01 PTR PIC 9(2) VALUE 1.\n"
            "       PROCEDURE DIVISION.\n"
            "           STRING 'HELLO ' DELIMITED BY SIZE INTO OUT WITH POINTER PTR.\n"
            "           STRING 'WORLD' DELIMITED BY SIZE INTO OUT WITH POINTER PTR.\n"
            "           DISPLAY OUT ' ' PTR.\n"
            "           STOP RUN.\n";
        failures += compile_and_run("cbl_str_ptr_c", LANG_CBL, cbl_str_ptr, false, "HELLO WORLD 12");
        failures += compile_and_run("cbl_str_ptr_cpp", LANG_CBL, cbl_str_ptr, true, "HELLO WORLD 12");
    }

    /* COBOL: single-line WHEN <val> <stmt> in EVALUATE */
    {
        const char *cbl_when_inline =
            "       IDENTIFICATION DIVISION.\n"
            "       PROGRAM-ID. WHENINL.\n"
            "       DATA DIVISION.\n"
            "       WORKING-STORAGE SECTION.\n"
            "       01 X PIC 9(2) VALUE 2.\n"
            "       01 Y PIC 9(2) VALUE 0.\n"
            "       PROCEDURE DIVISION.\n"
            "           EVALUATE X\n"
            "               WHEN 1 MOVE 10 TO Y\n"
            "               WHEN 2 MOVE 20 TO Y\n"
            "               WHEN OTHER MOVE 30 TO Y\n"
            "           END-EVALUATE.\n"
            "           DISPLAY Y.\n"
            "           STOP RUN.\n";
        failures += compile_and_run("cbl_when_inline_c", LANG_CBL, cbl_when_inline, false, "20");
        failures += compile_and_run("cbl_when_inline_cpp", LANG_CBL, cbl_when_inline, true, "20");
    }

    return failures;
}
