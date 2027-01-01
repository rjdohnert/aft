CC = clang
CFLAGS = -std=c11 -Isrc -Isrc/pascal -Isrc/basic -Isrc/fortran -Isrc/cobol -Isrc/modula2 -Isrc/ada -Wall -Wextra
TRANSPILER_SRCS = \
	src/transpiler_common.c \
	src/pascal/pascal_parse.c src/pascal/pascal_sema.c src/pascal/pascal_emit.c \
	src/basic/basic_parse.c src/basic/basic_sema.c src/basic/basic_expr.c src/basic/basic_emit.c \
	src/fortran/fortran_parse.c src/fortran/fortran_sema.c src/fortran/fortran_expr.c src/fortran/fortran_emit.c \
	src/cobol/cobol_parse.c src/cobol/cobol_preprocess.c src/cobol/cobol_sema.c src/cobol/cobol_emit_expr.c src/cobol/cobol_emit.c \
	src/modula2/modula2_transpile.c \
	src/ada/ada_transpile.c \
	src/aft_platform.c src/aft_config.c
WINDOWS_EDITOR_SRCS = src/aft.c src/aft_win_editor.c src/aft_win_render.c src/aft_win_input.c src/aft_win_file.c src/aft_win_project.c
TEST_HARNESS = tests/test_harness.c

all: bin/aft.exe bin/aft-cli.exe

bin/aft.exe: $(WINDOWS_EDITOR_SRCS) $(TRANSPILER_SRCS) src/aft_transpiler.h src/aft_win_internal.h src/transpiler_internal.h
	$(CC) $(CFLAGS) $(WINDOWS_EDITOR_SRCS) $(TRANSPILER_SRCS) -luser32 -o bin/aft.exe

bin/aft-cli.exe: src/aft_cli.c $(TRANSPILER_SRCS) src/aft_transpiler.h src/transpiler_internal.h
	$(CC) $(CFLAGS) src/aft_cli.c $(TRANSPILER_SRCS) -o bin/aft-cli.exe

bin/aft-test-pascal.exe: tests/test_pascal.c $(TEST_HARNESS) $(TRANSPILER_SRCS)
	$(CC) $(CFLAGS) -Itests tests/test_pascal.c $(TEST_HARNESS) $(TRANSPILER_SRCS) -o bin/aft-test-pascal.exe

bin/aft-test-basic.exe: tests/test_basic.c $(TEST_HARNESS) $(TRANSPILER_SRCS)
	$(CC) $(CFLAGS) -Itests tests/test_basic.c $(TEST_HARNESS) $(TRANSPILER_SRCS) -o bin/aft-test-basic.exe

bin/aft-test-fortran.exe: tests/test_fortran.c $(TEST_HARNESS) $(TRANSPILER_SRCS)
	$(CC) $(CFLAGS) -Itests tests/test_fortran.c $(TEST_HARNESS) $(TRANSPILER_SRCS) -o bin/aft-test-fortran.exe

bin/aft-test-cobol.exe: tests/test_cobol.c $(TEST_HARNESS) $(TRANSPILER_SRCS)
	$(CC) $(CFLAGS) -Itests tests/test_cobol.c $(TEST_HARNESS) $(TRANSPILER_SRCS) -o bin/aft-test-cobol.exe

bin/aft-test-modula2.exe: tests/test_modula2.c $(TEST_HARNESS) $(TRANSPILER_SRCS)
	$(CC) $(CFLAGS) -Itests tests/test_modula2.c $(TEST_HARNESS) $(TRANSPILER_SRCS) -o bin/aft-test-modula2.exe

bin/aft-test-ada.exe: tests/test_ada.c $(TEST_HARNESS) $(TRANSPILER_SRCS)
	$(CC) $(CFLAGS) -Itests tests/test_ada.c $(TEST_HARNESS) $(TRANSPILER_SRCS) -o bin/aft-test-ada.exe

bin/aft-test-safety.exe: tests/test_safety.c $(TEST_HARNESS) $(TRANSPILER_SRCS)
	$(CC) $(CFLAGS) -Itests tests/test_safety.c $(TEST_HARNESS) $(TRANSPILER_SRCS) -o bin/aft-test-safety.exe

bin/aft-test-cli.exe: tests/test_cli_project.c
	$(CC) $(CFLAGS) tests/test_cli_project.c -o bin/aft-test-cli.exe

bin/aft-fuzz-parsers.exe: tests/fuzz_parsers.c $(TRANSPILER_SRCS)
	$(CC) $(CFLAGS) tests/fuzz_parsers.c $(TRANSPILER_SRCS) -o bin/aft-fuzz-parsers.exe

test: bin/aft-cli.exe bin/aft-test-pascal.exe bin/aft-test-basic.exe bin/aft-test-fortran.exe bin/aft-test-cobol.exe bin/aft-test-modula2.exe bin/aft-test-ada.exe bin/aft-test-safety.exe bin/aft-test-cli.exe bin/aft-fuzz-parsers.exe
	bin/aft-test-pascal.exe
	bin/aft-test-basic.exe
	bin/aft-test-fortran.exe
	bin/aft-test-cobol.exe
	bin/aft-test-modula2.exe
	bin/aft-test-ada.exe
	bin/aft-test-safety.exe
	bin/aft-test-cli.exe bin/aft-cli.exe
	bin/aft-fuzz-parsers.exe

clean:
	-if exist bin\aft.exe del bin\aft.exe
	-if exist bin\aft-cli.exe del bin\aft-cli.exe
	-if exist bin\aft-test-*.exe del bin\aft-test-*.exe
	-if exist bin\aft-fuzz-parsers.exe del bin\aft-fuzz-parsers.exe
