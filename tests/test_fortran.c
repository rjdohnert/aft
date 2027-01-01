#include "test_harness.h"

int main(void) {
    int failures = 0;
    const char *ftn_e2e =
        "PROGRAM E2EFTN\n"
        "INTEGER I, SUM\n"
        "SUM = 0\n"
        "DO I = 1, 4\n"
        "  SUM = SUM + I\n"
        "END DO\n"
        "IF (SUM .EQ. 10) THEN\n"
        "  PRINT *, 'FTN=', &\n"
        "           SUM\n"
        "END IF\n"
        "END PROGRAM E2EFTN\n";
    failures += compile_and_run("e2e_ftn_c", LANG_FTN, ftn_e2e, false, "FTN=10");
    failures += compile_and_run("e2e_ftn_cpp", LANG_FTN, ftn_e2e, true, "FTN=10");

    const char *ftn_runtime =
        "PROGRAM FORMATIO\n"
        "INTEGER N\n"
        "N = 7\n"
        "PRINT '(I3)', N\n"
        "END PROGRAM FORMATIO\n";
    failures += compile_and_run("runtime_ftn_c", LANG_FTN, ftn_runtime, false,
                                "  7");
    failures += compile_and_run("runtime_ftn_cpp", LANG_FTN, ftn_runtime, true,
                                "  7");

    failures += expect_semantic_error(
        "fortran duplicate",
        LANG_FTN,
        "PROGRAM P\nINTEGER N, N\nEND PROGRAM P\n");
    failures += expect_error("malformed_ftn", LANG_FTN, "PROGRAM F\nIF (A .EQ. 1) THEN\n");
    /* FORTRAN bugfix regressions */
    {
        const char *ftn_fixes =
            "PROGRAM FIXES\n"
            "INTEGER I, S, A(4), M(2, 3)\n"
            "LOGICAL FLAG\n"
            "S = 0\n"
            "DO I = 5, 1, -2\n"
            "  S = S + I\n"
            "END DO\n"
            "A(1) = 1 + 2 ** 3\n"
            "A(2) = A(1) + 1\n"
            "M(2, 3) = A(2)\n"
            "FLAG = .TRUE.\n"
            "if (m(2, 3) /= 0 .and. flag) then\n"
            "  PRINT '(I3,I3)', S, M(2, 3)\n"
            "end if\n"
            "END PROGRAM FIXES\n";
        failures += compile_and_run("ftn_fixes_c", LANG_FTN, ftn_fixes, false,
                                    "  9 10");
        failures += compile_and_run("ftn_fixes_cpp", LANG_FTN, ftn_fixes, true,
                                    "  9 10");

        const char *ftn_fixed_form =
            "C     FIXED FORM COMMENT\n"
            "      PROGRAM FIXED\n"
            "      INTEGER X\n"
            "10    X = 1\n"
            "     + + 2 ** 2\n"
            "      PRINT '(I2)', X\n"
            "      END\n";
        failures += compile_and_run("ftn_fixed_form_c", LANG_FTN,
                                    ftn_fixed_form, false, " 5");
        failures += compile_and_run("ftn_fixed_form_cpp", LANG_FTN,
                                    ftn_fixed_form, true, " 5");

        static char ftn_read_out[65536], ftn_read_diag[512];
        bool ok = aft_transpile_fortran(
            "PROGRAM R\nINTEGER N\nREAD *, N\nEND\n", false,
            ftn_read_out, sizeof(ftn_read_out),
            ftn_read_diag, sizeof(ftn_read_diag));
        if (!ok || !strstr(ftn_read_out, "scanf(\"%d\", &N);")) {
            fprintf(stderr, "FORTRAN INTEGER READ failed: %s\n%s\n",
                    ftn_read_diag, ftn_read_out);
            failures++;
        }

        failures += expect_semantic_error(
            "fortran nested scope type error",
            LANG_FTN,
            "PROGRAM S\nINTEGER N\nIF (1 .EQ. 1) THEN\n"
            "N = .TRUE.\nEND IF\nEND\n");

        /* Procedures, CHARACTER, PARAMETER, DATA, lower bounds, ELSE IF,
           SELECT CASE, labeled DO, EXIT/CYCLE, intrinsics, and file I/O */
        const char *ftn_procs_and_ctrl =
            "PROGRAM PROCS\n"
            "IMPLICIT NONE\n"
            "INTEGER, PARAMETER :: BASE = 10\n"
            "INTEGER X, Y, I, ARR(0:3), TOTAL\n"
            "CHARACTER(LEN=16) :: MSG\n"
            "DATA X / 3 /\n"
            "Y = 4\n"
            "CALL ADD_INTO(X, Y)\n"
            "TOTAL = 0\n"
            "DO 10 I = 0, 3\n"
            "  ARR(I) = I + 1\n"
            "  IF (I .EQ. 1) CYCLE\n"
            "  IF (I .EQ. 3) EXIT\n"
            "  TOTAL = TOTAL + ARR(I)\n"
            "10 CONTINUE\n"
            "IF (Y .LT. 0) THEN\n"
            "  MSG = 'NEG'\n"
            "ELSE IF (Y .EQ. 7) THEN\n"
            "  MSG = 'OK' // '!'\n"
            "ELSE\n"
            "  MSG = 'OTHER'\n"
            "END IF\n"
            "SELECT CASE (X)\n"
            "  CASE (3)\n"
            "    Y = Y + DOUBLE_IT(BASE)\n"
            "  CASE DEFAULT\n"
            "    Y = 0\n"
            "END SELECT\n"
            "IF (MOD(10, 3) .EQ. 1) Y = Y + INT(SQRT(9.0))\n"
            "WRITE(*, '(A,1X,I2,1X,I2)') TRIM(MSG), TOTAL, Y\n"
            "END PROGRAM PROCS\n"
            "SUBROUTINE ADD_INTO(A, B)\n"
            "INTEGER, INTENT(IN) :: A\n"
            "INTEGER, INTENT(INOUT) :: B\n"
            "B = B + A\n"
            "RETURN\n"
            "END SUBROUTINE ADD_INTO\n"
            "INTEGER FUNCTION DOUBLE_IT(V)\n"
            "INTEGER, INTENT(IN) :: V\n"
            "DOUBLE_IT = V * 2\n"
            "END FUNCTION DOUBLE_IT\n";
        failures += compile_and_run("ftn_procs_ctrl_c", LANG_FTN,
                                    ftn_procs_and_ctrl, false, "OK!  4 30");
        failures += compile_and_run("ftn_procs_ctrl_cpp", LANG_FTN,
                                    ftn_procs_and_ctrl, true, "OK!  4 30");

        const char *ftn_file_io =
            "PROGRAM FIO\n"
            "INTEGER U, V, IOS\n"
            "U = 11\n"
            "OPEN(UNIT=U, FILE='ftn_test_io.txt', STATUS='REPLACE')\n"
            "WRITE(U, '(I3)') 42\n"
            "CLOSE(U)\n"
            "OPEN(UNIT=U, FILE='ftn_test_io.txt', STATUS='OLD')\n"
            "READ(U, *, IOSTAT=IOS) V\n"
            "CLOSE(U)\n"
            "PRINT '(2I3)', V, IOS\n"
            "END PROGRAM FIO\n";
        failures += compile_and_run("ftn_file_io_c", LANG_FTN, ftn_file_io,
                                    false, " 42  0");
        failures += compile_and_run("ftn_file_io_cpp", LANG_FTN, ftn_file_io,
                                    true, " 42  0");
        remove("ftn_test_io.txt");

        failures += expect_semantic_error(
            "fortran implicit none undeclared",
            LANG_FTN,
            "PROGRAM U\nIMPLICIT NONE\nINTEGER X\nY = 1\nEND\n");
        failures += expect_semantic_error(
            "fortran array rank mismatch",
            LANG_FTN,
            "PROGRAM R\nINTEGER M(2, 3)\nM(1) = 5\nEND\n");
        failures += expect_error(
            "fortran common manual diagnostic",
            LANG_FTN,
            "PROGRAM C\n  COMMON /BLK/ X\nEND\n");
        failures += expect_error(
            "fortran module manual diagnostic",
            LANG_FTN,
            "PROGRAM P\nUSE MISSING_MOD\nEND\n");

        const char *ftn_f77_and_calls =
            "PROGRAM F77CALLS\n"
            "IMPLICIT NONE\n"
            "INTEGER I, J, CNT, R, V(3)\n"
            "CHARACTER(LEN=8) :: NAMES(2)\n"
            "R = 0\n"
            "CALL BUMP(5, R)\n"
            "NAMES(1) = '  HI'\n"
            "NAMES(2) = ADJUSTL(NAMES(1))\n"
            "CNT = 0\n"
            "DO 10 I = 1, 2\n"
            "  DO 10 J = 1, 3\n"
            "    CNT = CNT + 1\n"
            "10 CONTINUE\n"
            "DO I = 1, 3\n"
            "  V(I) = I\n"
            "END DO\n"
            "IF (R - 6) 20, 30, 40\n"
            "20 R = 100\n"
            "GOTO 50\n"
            "30 R = 200\n"
            "GOTO 50\n"
            "40 R = 300\n"
            "50 CONTINUE\n"
            "GOTO (60, 70), 2\n"
            "60 R = R + 1\n"
            "70 R = R + FLOOR(2.9) + CEILING(1.1) + INDEX('ABCD', 'C')\n"
            "WRITE(*, 100) TRIM(NAMES(2)), CNT, R\n"
            "100 FORMAT(A,1X,I2,1X,I3)\n"
            "PRINT *, (V(I), I = 1, 3)\n"
            "END PROGRAM F77CALLS\n"
            "SUBROUTINE BUMP(A, OUTV)\n"
            "INTEGER A, OUTV\n"
            "OUTV = A + 1\n"
            "END SUBROUTINE BUMP\n";
        failures += compile_and_run("ftn_f77_calls_c", LANG_FTN,
                                    ftn_f77_and_calls, false, "HI  6 207\n123");
        failures += compile_and_run("ftn_f77_calls_cpp", LANG_FTN,
                                    ftn_f77_and_calls, true, "HI  6 207\n123");

        failures += expect_semantic_error(
            "fortran implicit none rhs",
            LANG_FTN,
            "PROGRAM P\nIMPLICIT NONE\nINTEGER X\nX = Y + 1\nEND\n");
        failures += expect_semantic_error(
            "fortran unresolved goto",
            LANG_FTN,
            "PROGRAM P\nGOTO 999\nEND\n");
        failures += expect_semantic_error(
            "fortran call arity mismatch",
            LANG_FTN,
            "PROGRAM P\nCALL S(1)\nEND\nSUBROUTINE S(A, B)\nINTEGER A, B\nEND\n");

        const char *ftn_mod_arr_read =
            "MODULE MATHMOD\n"
            "INTEGER :: FACTOR = 2\n"
            "CONTAINS\n"
            "INTEGER FUNCTION SCALE(V)\n"
            "INTEGER, INTENT(IN) :: V\n"
            "SCALE = V * FACTOR\n"
            "END FUNCTION SCALE\n"
            "END MODULE MATHMOD\n"
            "PROGRAM MODTEST\n"
            "USE MATHMOD\n"
            "IMPLICIT NONE\n"
            "INTEGER A(0:2), B(0:2), K\n"
            "REAL R1\n"
            "DOUBLE PRECISION D1\n"
            "CHARACTER(LEN=8) :: S1, S2\n"
            "A = 3\n"
            "B = A + 1\n"
            "OPEN(UNIT=12, FILE='ftn_fmt_read.txt', STATUS='REPLACE')\n"
            "WRITE(12, '(A)') ' 15 2.5XYZ'\n"
            "WRITE(12, '(A)') 'ALPHA BETA'\n"
            "CLOSE(12)\n"
            "OPEN(UNIT=12, FILE='ftn_fmt_read.txt', STATUS='OLD')\n"
            "READ(12, 100) K, R1, S1\n"
            "100 FORMAT(I3,F4.1,A3)\n"
            "READ(12, *) S1, S2\n"
            "CLOSE(12)\n"
            "D1 = R1\n"
            "PRINT '(I2,1X,I2,1X,A,1X,A)', SCALE(B(2)), K, TRIM(S1), TRIM(S2)\n"
            "END PROGRAM MODTEST\n";
        failures += compile_and_run("ftn_mod_arr_read_c", LANG_FTN,
                                    ftn_mod_arr_read, false,
                                    " 8 15 ALPHA BETA");
        failures += compile_and_run("ftn_mod_arr_read_cpp", LANG_FTN,
                                    ftn_mod_arr_read, true,
                                    " 8 15 ALPHA BETA");
        remove("ftn_fmt_read.txt");

        const char *ftn_nd_slice =
            "PROGRAM NDSLICE\n"
            "IMPLICIT NONE\n"
            "INTEGER, PARAMETER :: SZ = 3\n"
            "INTEGER M(2, 2), N(2, 2), A(SZ), B(0:2)\n"
            "M = 2\n"
            "N = M + 3\n"
            "B = 10\n"
            "A = 1\n"
            "A(2:3) = B(0:1) + 1\n"
            "PRINT '(4I3)', N(1, 1), N(2, 2), A(1), A(3)\n"
            "END PROGRAM NDSLICE\n";
        failures += compile_and_run("ftn_nd_slice_c", LANG_FTN, ftn_nd_slice,
                                    false, "  5  5  1 11");
        failures += compile_and_run("ftn_nd_slice_cpp", LANG_FTN, ftn_nd_slice,
                                    true, "  5  5  1 11");

        {
            static char ftn_lib_out[65536], ftn_lib_diag[512];
            static AftTranslationMetadata ftn_meta;
            bool ok = aft_transpile_fortran_ex(
                "SUBROUTINE LIBSUB(X)\nINTEGER X\nX = X + 1\nEND\n", false,
                ftn_lib_out, sizeof(ftn_lib_out),
                ftn_lib_diag, sizeof(ftn_lib_diag), &ftn_meta);
            if (!ok || !strstr(ftn_lib_out, "\nvoid LIBSUB(int *X);")) {
                fprintf(stderr, "FORTRAN support-only linkage failed: %s\n",
                        ftn_lib_diag);
                failures++;
            }
            ok = aft_transpile_fortran_ex(
                ftn_nd_slice, false, ftn_lib_out, sizeof(ftn_lib_out),
                ftn_lib_diag, sizeof(ftn_lib_diag), &ftn_meta);
            if (!ok || !strstr(ftn_lib_out, "aft_fortran_bounds") ||
                ftn_meta.approximate_statements != 0) {
                fprintf(stderr,
                        "FORTRAN PARAMETER bounds/metadata check failed\n");
                failures++;
            }
            ok = aft_transpile_fortran_ex(
                "PROGRAM EXT\nINTEGER X\nX = 1\nCALL EXTSUB(X)\nEND\n", false,
                ftn_lib_out, sizeof(ftn_lib_out),
                ftn_lib_diag, sizeof(ftn_lib_diag), &ftn_meta);
            if (!ok || !strstr(ftn_lib_out, "extern void EXTSUB(int *);")) {
                fprintf(stderr, "FORTRAN external CALL proto failed: %s\n",
                        ftn_lib_diag);
                failures++;
            }
        }

        const char *ftn_f90_ext =
            "PROGRAM F90EXT\n"
            "IMPLICIT NONE\n"
            "TYPE :: POINT\n"
            "  INTEGER X\n"
            "  INTEGER Y\n"
            "END TYPE POINT\n"
            "TYPE(POINT) :: P\n"
            "COMPLEX Z1, Z2\n"
            "INTEGER, ALLOCATABLE :: ARR(:)\n"
            "P%X = 10\n"
            "P%Y = 20\n"
            "Z1 = CMPLX(3.0, 4.0)\n"
            "Z2 = CONJG(Z1)\n"
            "ALLOCATE(ARR(0:2))\n"
            "ARR(2) = P%X + P%Y\n"
            "PRINT '(4I3)', ARR(2), INT(ABS(Z1)), INT(REAL(Z2)), INT(AIMAG(Z2))\n"
            "DEALLOCATE(ARR)\n"
            "END PROGRAM F90EXT\n";
        failures += compile_and_run("ftn_f90_ext_c", LANG_FTN, ftn_f90_ext,
                                    false, " 30  5  3 -4");
        failures += compile_and_run("ftn_f90_ext_cpp", LANG_FTN, ftn_f90_ext,
                                    true, " 30  5  3 -4");
    }
    {
        char tiny[64], diag[256];
        if (aft_transpile_fortran("PROGRAM P\nPRINT *, 1\nEND\n", false,
                                  tiny, sizeof(tiny), diag, sizeof(diag))) {
            fprintf(stderr, "FORTRAN overflow check failed\n");
            failures++;
        }
    }
    /* FORTRAN: whole-array reduction intrinsics and internal READ/WRITE */
    {
        const char *ftn_arr_io =
            "      PROGRAM ARRINT\n"
            "      INTEGER A(4), B(4), N\n"
            "      CHARACTER*16 BUF\n"
            "      A(1) = 1\n"
            "      A(2) = 2\n"
            "      A(3) = 3\n"
            "      A(4) = 4\n"
            "      B(1) = 2\n"
            "      B(2) = 3\n"
            "      B(3) = 4\n"
            "      B(4) = 5\n"
            "      WRITE(BUF, '(I3)') 123\n"
            "      READ(BUF, '(I3)') N\n"
            "      PRINT *, SUM(A), PRODUCT(A), MINVAL(A), MAXVAL(A), DOT_PRODUCT(A, B), N\n"
            "      END\n";
        failures += compile_and_run("ftn_arr_io_c", LANG_FTN, ftn_arr_io, false,
                                    "10241440123");
        failures += compile_and_run("ftn_arr_io_cpp", LANG_FTN, ftn_arr_io, true,
                                    "10241440123");
    }

    /* FORTRAN: whole-array DATA initialization with repeat counts */
    {
        const char *ftn_data_arr =
            "      PROGRAM DATAARR\n"
            "      INTEGER A(4), B(4)\n"
            "      DATA A /1, 2, 3, 4/\n"
            "      DATA B /4*2/\n"
            "      PRINT *, SUM(A), SUM(B)\n"
            "      END\n";
        failures += compile_and_run("ftn_data_arr_c", LANG_FTN, ftn_data_arr, false, "108");
        failures += compile_and_run("ftn_data_arr_cpp", LANG_FTN, ftn_data_arr, true, "108");
    }

    /* FORTRAN: COUNT, ANY, ALL logical array intrinsics */
    {
        const char *ftn_log_arr =
            "      PROGRAM LOGARR\n"
            "      LOGICAL L(4)\n"
            "      DATA L /.TRUE., .FALSE., .TRUE., .TRUE./\n"
            "      PRINT *, COUNT(L), ANY(L), ALL(L)\n"
            "      END\n";
        failures += compile_and_run("ftn_log_arr_c", LANG_FTN, ftn_log_arr, false, "310");
        failures += compile_and_run("ftn_log_arr_cpp", LANG_FTN, ftn_log_arr, true, "310");
    }

    /* FORTRAN: TRANSPOSE and MATMUL on fixed 2D arrays */
    {
        const char *ftn_mat =
            "      PROGRAM MATOPS\n"
            "      INTEGER B(2,2), C(2,2), T(2,2), A(2,2)\n"
            "      B(1,1) = 1\n"
            "      B(1,2) = 2\n"
            "      B(2,1) = 3\n"
            "      B(2,2) = 4\n"
            "      C(1,1) = 5\n"
            "      C(1,2) = 6\n"
            "      C(2,1) = 7\n"
            "      C(2,2) = 8\n"
            "      T = TRANSPOSE(B)\n"
            "      A = MATMUL(B, C)\n"
            "      PRINT *, T(1,2), A(1,1), A(2,2)\n"
            "      END\n";
        failures += compile_and_run("ftn_mat_c", LANG_FTN, ftn_mat, false, "31950");
        failures += compile_and_run("ftn_mat_cpp", LANG_FTN, ftn_mat, true, "31950");
    }
    return failures;
}
