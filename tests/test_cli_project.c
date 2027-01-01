#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <direct.h>
#define test_mkdir(p) _mkdir(p)
#define test_rmdir(p) _rmdir(p)
#define PATH_SEP '\\'
#else
#include <sys/stat.h>
#include <unistd.h>
#define test_mkdir(p) mkdir(p, 0777)
#define test_rmdir(p) rmdir(p)
#define PATH_SEP '/'
#endif

static int write_text(const char *path, const char *content) {
    FILE *f = fopen(path, "w");
    if (!f) return 1;
    fputs(content, f);
    fclose(f);
    return 0;
}

static char *slurp_text(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    rewind(f);
    if (n < 0) { fclose(f); return NULL; }
    char *buf = malloc((size_t)n + 1);
    if (!buf) { fclose(f); return NULL; }
    size_t got = fread(buf, 1, (size_t)n, f);
    buf[got] = '\0';
    fclose(f);
    return buf;
}

static int file_exists(const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    fclose(f);
    return 1;
}

static int run_cmd(const char *cmd) {
    return system(cmd);
}

int main(int argc, char **argv) {
    const char *cli = (argc > 1 && argv[1][0]) ? argv[1] :
#ifdef _WIN32
        ".\\aft-cli.exe";
#else
        "./aft-cli";
#endif
    int failures = 0;
    char cmd[1024];

    /* 1. --help and --version */
    snprintf(cmd, sizeof(cmd), "%s --help > cli_help.txt 2>&1", cli);
    if (run_cmd(cmd) != 0) {
        fprintf(stderr, "CLI --help failed\n");
        failures++;
    }
    char *help = slurp_text("cli_help.txt");
    if (!help || !strstr(help, "--dialect") || !strstr(help, "--dry-run") ||
        !strstr(help, "--strict") || !strstr(help, "--format")) {
        fprintf(stderr, "CLI --help missing new flags\n");
        failures++;
    }
    free(help);
    remove("cli_help.txt");

    snprintf(cmd, sizeof(cmd), "%s --version > cli_ver.txt 2>&1", cli);
    if (run_cmd(cmd) != 0) {
        fprintf(stderr, "CLI --version failed\n");
        failures++;
    }
    remove("cli_ver.txt");

    /* 2. Invalid target / format should fail */
    snprintf(cmd, sizeof(cmd), "%s translate foo.pas --target rust > cli_err.txt 2>&1", cli);
    if (run_cmd(cmd) == 0) {
        fprintf(stderr, "CLI invalid --target should fail\n");
        failures++;
    }
    remove("cli_err.txt");

    /* 3. translate with --dialect on non-standard extension + --format json */
    if (write_text("cli_src.txt", "program demo; begin writeln(42); end.\n") != 0)
        return 1;
    snprintf(cmd, sizeof(cmd),
             "%s translate cli_src.txt --dialect pascal --target c --format json --output cli_out.c > cli_json.txt 2>&1",
             cli);
    if (run_cmd(cmd) != 0) {
        fprintf(stderr, "CLI translate --dialect --format json failed\n");
        failures++;
    }
    char *jout = slurp_text("cli_json.txt");
    if (!jout || !strstr(jout, "\"success\":true") ||
        !strstr(jout, "\"supportedStatements\":")) {
        fprintf(stderr, "CLI translate JSON output malformed: %s\n", jout ? jout : "(null)");
        failures++;
    }
    free(jout);
    char *cout = slurp_text("cli_out.c");
    if (!cout || !strstr(cout, "int main(void)")) {
        fprintf(stderr, "CLI translate output C missing main()\n");
        failures++;
    }
    free(cout);
    remove("cli_json.txt");
    remove("cli_out.c");

    /* 4. translate from stdin '-' with --dialect */
    snprintf(cmd, sizeof(cmd),
             "%s translate - --dialect pascal --target cpp < cli_src.txt > cli_stdin.cpp 2>&1",
             cli);
    if (run_cmd(cmd) != 0) {
        fprintf(stderr, "CLI translate from stdin failed\n");
        failures++;
    }
    char *stdin_out = slurp_text("cli_stdin.cpp");
    if (!stdin_out || !strstr(stdin_out, "std::cout")) {
        fprintf(stderr, "CLI stdin C++ output missing std::cout\n");
        failures++;
    }
    free(stdin_out);
    remove("cli_stdin.cpp");

    /* 5. report JSON output */
    snprintf(cmd, sizeof(cmd),
             "%s report cli_src.txt --dialect pascal --target cpp --output cli_report.json",
             cli);
    if (run_cmd(cmd) != 0) {
        fprintf(stderr, "CLI report failed\n");
        failures++;
    }
    char *rep = slurp_text("cli_report.json");
    if (!rep || !strstr(rep, "\"success\":true") ||
        !strstr(rep, "\"supportedStatements\":") ||
        !strstr(rep, "\"approximateStatements\":") ||
        !strstr(rep, "\"manualStatements\":")) {
        fprintf(stderr, "CLI report JSON malformed: %s\n", rep ? rep : "(null)");
        failures++;
    }
    free(rep);
    remove("cli_report.json");
    remove("cli_src.txt");

    /* 6. project --dry-run (no files or manifest written) */
    test_mkdir("cli_proj_in");
    write_text("cli_proj_in/hello.pas", "program hello; begin writeln(1); end.\n");
    snprintf(cmd, sizeof(cmd),
             "%s project cli_proj_in --dry-run --output cli_proj_dry > cli_dry.txt 2>&1",
             cli);
    if (run_cmd(cmd) != 0) {
        fprintf(stderr, "CLI project --dry-run failed\n");
        failures++;
    }
    char *dry = slurp_text("cli_dry.txt");
    if (!dry || !strstr(dry, "[dry-run]") || !strstr(dry, "hello.pas")) {
        fprintf(stderr, "CLI dry-run output unexpected: %s\n", dry ? dry : "(null)");
        failures++;
    }
    free(dry);
    if (file_exists("cli_proj_in/.aftproject") ||
        file_exists("cli_proj_dry/CMakeLists.txt")) {
        fprintf(stderr, "CLI project --dry-run unexpectedly wrote files\n");
        failures++;
    }
    remove("cli_dry.txt");

    /* 7. project with --manifest-format json and --manifest-format toml */
    snprintf(cmd, sizeof(cmd),
             "%s project cli_proj_in --target cpp --manifest-format json --output cli_proj_out > cli_proj_log.txt 2>&1",
             cli);
    if (run_cmd(cmd) != 0) {
        fprintf(stderr, "CLI project json manifest failed\n");
        failures++;
    }
    char *mf = slurp_text("cli_proj_in/.aftproject");
    if (!mf || !strstr(mf, "\"target\": \"cpp\"")) {
        fprintf(stderr, "CLI JSON .aftproject invalid: %s\n", mf ? mf : "(null)");
        failures++;
    }
    free(mf);
    if (!file_exists("cli_proj_out/CMakeLists.txt") ||
        !file_exists("cli_proj_out/hello.pas.cpp")) {
        fprintf(stderr, "CLI project output missing expected files\n");
        failures++;
    }
    remove("cli_proj_log.txt");
    remove("cli_proj_out/hello.pas.cpp");
    remove("cli_proj_out/CMakeLists.txt");
    test_rmdir("cli_proj_out");
    remove("cli_proj_in/.aftproject");

    snprintf(cmd, sizeof(cmd),
             "%s project cli_proj_in --target c --manifest-format toml --output cli_proj_toml > cli_proj_log.txt 2>&1",
             cli);
    if (run_cmd(cmd) != 0) {
        fprintf(stderr, "CLI project toml manifest failed\n");
        failures++;
    }
    mf = slurp_text("cli_proj_in/.aftproject");
    if (!mf || !strstr(mf, "target = \"c\"")) {
        fprintf(stderr, "CLI TOML .aftproject invalid: %s\n", mf ? mf : "(null)");
        failures++;
    }
    free(mf);
    remove("cli_proj_log.txt");
    remove("cli_proj_toml/hello.pas.c");
    remove("cli_proj_toml/CMakeLists.txt");
    test_rmdir("cli_proj_toml");
    remove("cli_proj_in/.aftproject");
    remove("cli_proj_in/hello.pas");
    test_rmdir("cli_proj_in");

    /* 8. init subcommand (TOML & JSON) */
    snprintf(cmd, sizeof(cmd),
             "%s init cli_init_dir --target c --dialect pascal --output cli_init_out --manifest-format json --format json > cli_init_log.txt 2>&1",
             cli);
    if (run_cmd(cmd) != 0) {
        fprintf(stderr, "CLI init failed\n");
        failures++;
    }
    char *init_json = slurp_text("cli_init_log.txt");
    if (!init_json || !strstr(init_json, "\"command\":\"init\"") ||
        !strstr(init_json, "\"success\":true")) {
        fprintf(stderr, "CLI init JSON malformed: %s\n", init_json ? init_json : "(null)");
        failures++;
    }
    free(init_json);
    mf = slurp_text("cli_init_dir/.aftproject");
    if (!mf || !strstr(mf, "\"target\": \"c\"") || !strstr(mf, "\"dialect\": \"pascal\"")) {
        fprintf(stderr, "CLI init .aftproject malformed: %s\n", mf ? mf : "(null)");
        failures++;
    }
    free(mf);
    remove("cli_init_log.txt");
    remove("cli_init_dir/.aftproject");
    test_rmdir("cli_init_dir");

    /* 9. project --format json + subtree .aftproject inheritance */
    test_mkdir("cli_sub_in");
    test_mkdir("cli_sub_in/sub");
    write_text("cli_sub_in/root.pas", "program r; begin writeln(1); end.\n");
    write_text("cli_sub_in/sub/child.pas", "program c; begin writeln(2); end.\n");
    write_text("cli_sub_in/sub/.aftproject", "target = \"cpp\"\n");
    snprintf(cmd, sizeof(cmd),
             "%s project cli_sub_in --target c --output cli_sub_out --format json > cli_sub_log.txt 2>&1",
             cli);
    if (run_cmd(cmd) != 0) {
        fprintf(stderr, "CLI project subtree inheritance failed\n");
        failures++;
    }
    char *sub_json = slurp_text("cli_sub_log.txt");
    if (!sub_json || !strstr(sub_json, "\"command\":\"project\"") ||
        !strstr(sub_json, "\"total\":2") || !strstr(sub_json, "\"passed\":2") ||
        !strstr(sub_json, "\"success\":true")) {
        fprintf(stderr, "CLI project JSON malformed: %s\n", sub_json ? sub_json : "(null)");
        failures++;
    }
    free(sub_json);
    if (!file_exists("cli_sub_out/root.pas.c") ||
        !file_exists("cli_sub_out/sub/child.pas.cpp")) {
        fprintf(stderr, "CLI subtree .aftproject inheritance failed (expected root.pas.c and sub/child.pas.cpp)\n");
        failures++;
    }
    remove("cli_sub_log.txt");
    remove("cli_sub_out/sub/child.pas.cpp");
    test_rmdir("cli_sub_out/sub");
    remove("cli_sub_out/root.pas.c");
    remove("cli_sub_out/CMakeLists.txt");
    test_rmdir("cli_sub_out");
    remove("cli_sub_in/sub/.aftproject");
    remove("cli_sub_in/sub/child.pas");
    test_rmdir("cli_sub_in/sub");
    remove("cli_sub_in/.aftproject");
    remove("cli_sub_in/root.pas");
    test_rmdir("cli_sub_in");

    /* 10. --strict mode pass on supported Pascal, fail on approximate COBOL */
    write_text("cli_strict.pas", "program ok; var x: integer; begin x := 1; end.\n");
    snprintf(cmd, sizeof(cmd),
             "%s report cli_strict.pas --strict --output cli_strict_rep.json", cli);
    if (run_cmd(cmd) != 0) {
        fprintf(stderr, "CLI --strict unexpectedly failed on supported Pascal\n");
        failures++;
    }
    remove("cli_strict.pas");
    remove("cli_strict_rep.json");

    write_text("cli_approx.cob",
               "       IDENTIFICATION DIVISION.\n"
               "       PROGRAM-ID. APPROX.\n"
               "       DATA DIVISION.\n"
               "       WORKING-STORAGE SECTION.\n"
               "       01 AMOUNT PIC 9(3)V99 VALUE 1.25.\n"
               "       PROCEDURE DIVISION.\n"
               "           ADD 0.50 TO AMOUNT.\n"
               "           DISPLAY AMOUNT.\n"
               "           STOP RUN.\n");
    snprintf(cmd, sizeof(cmd),
             "%s report cli_approx.cob --strict --output cli_approx_rep.json", cli);
    if (run_cmd(cmd) == 0) {
        fprintf(stderr, "CLI --strict unexpectedly passed on approximate COBOL\n");
        failures++;
    }
    remove("cli_approx.cob");
    remove("cli_approx_rep.json");

    /* 11. aft-cli run round-trip (transpile -> compile -> execute) */
    {
        const char *exe =
#ifdef _WIN32
            "cli_run_demo.exe";
#else
            "cli_run_demo.out";
#endif
        write_text("cli_run_demo.pas",
                   "program rundemo; begin writeln('AFT_RUN_OK'); end.\n");
        snprintf(cmd, sizeof(cmd),
                 "%s run cli_run_demo.pas --target c --output %s > cli_run_out.txt 2>&1",
                 cli, exe);
        if (run_cmd(cmd) != 0) {
            fprintf(stderr, "CLI run round-trip failed\n");
            failures++;
        }
        char *run_out = slurp_text("cli_run_out.txt");
        if (!run_out || !strstr(run_out, "AFT_RUN_OK")) {
            fprintf(stderr, "CLI run output mismatch: %s\n", run_out ? run_out : "(null)");
            failures++;
        }
        free(run_out);
        remove("cli_run_demo.pas");
        remove("cli_run_out.txt");
        remove(exe);
    }

    return failures;
}
