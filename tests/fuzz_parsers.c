#include "aft_transpiler.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void fuzz_one_input(const uint8_t *data, size_t size) {
    if (!data || size == 0) return;
    uint8_t selector = data[0] & 3u;
    size_t payload_len = size > 1 ? size - 1 : 0;
    if (payload_len > 8192) payload_len = 8192;

    char *src = (char *)malloc(payload_len + 1);
    if (!src) return;
    if (payload_len) memcpy(src, data + 1, payload_len);
    src[payload_len] = '\0';

    static char output[65536];
    char diagnostic[512];
    AftTranslationMetadata meta;
    AftDiagnostics diags;

    switch (selector) {
        case 0:
            (void)aft_transpile_pascal_ex(src, true, output, sizeof(output),
                                          diagnostic, sizeof(diagnostic), &meta);
            (void)aft_collect_pascal_diagnostics(src, &diags);
            break;
        case 1:
            (void)aft_transpile_basic_ex(src, true, output, sizeof(output),
                                         diagnostic, sizeof(diagnostic), &meta);
            (void)aft_collect_basic_diagnostics(src, &diags);
            break;
        case 2:
            (void)aft_transpile_fortran_ex(src, true, output, sizeof(output),
                                           diagnostic, sizeof(diagnostic), &meta);
            (void)aft_collect_fortran_diagnostics(src, &diags);
            break;
        default:
            (void)aft_transpile_cobol_ex(src, true, output, sizeof(output),
                                         diagnostic, sizeof(diagnostic), &meta);
            (void)aft_collect_cobol_diagnostics(src, &diags);
            break;
    }

    free(src);
}

#ifdef AFT_LIBFUZZER
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    fuzz_one_input(data, size);
    return 0;
}
#else
static uint32_t xorshift32(uint32_t *state) {
    uint32_t x = *state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return x;
}

int main(void) {
    static const char *const seeds[] = {
        "program p; var x: integer; begin x := (1 + 2) * 3; writeln(x); end.",
        "10 DIM A(2 TO 5)\n20 MID$(S$, 1, 2) = \"XY\"\n30 END\n",
        "      PROGRAM P\n      INTEGER A(2,2)\n      DATA A /4*1/\n      END\n",
        "       PROCEDURE DIVISION.\n           STRING 'A' DELIMITED BY SIZE INTO B.\n           STOP RUN.\n",
        "program broken; type r = record case k: integer of 1:(",
        "10 FOR I = 1 TO\n20 DEF FN G$(X$) = X$ + \"!\"\n",
        "PROGRAM BAD\nA = MATMUL(B, C\nIF (1 .EQ. 1) THEN\n",
        "IDENTIFICATION DIVISION.\nPERFORM VARYING I FROM 1 BY 1 UNTIL I > 5 AFTER\n"
    };

    /* Run structured seeds across all 4 dialects */
    for (size_t s = 0; s < sizeof(seeds) / sizeof(seeds[0]); s++) {
        size_t len = strlen(seeds[s]);
        uint8_t *buf = (uint8_t *)malloc(len + 1);
        if (!buf) return 1;
        memcpy(buf + 1, seeds[s], len);
        for (uint8_t d = 0; d < 4; d++) {
            buf[0] = d;
            fuzz_one_input(buf, len + 1);
        }
        free(buf);
    }

    /* Deterministic pseudo-random mutation smoke test (512 inputs) */
    static const char alphabet[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789 \t\n()[]{}:;.,=+-*/<>'\"$#!";
    size_t alpha_len = sizeof(alphabet) - 1;
    uint32_t rng = 0xA7F05123u;
    uint8_t buf[257];
    for (int i = 0; i < 512; i++) {
        size_t len = 1 + (xorshift32(&rng) % 255);
        buf[0] = (uint8_t)(i & 3);
        for (size_t j = 0; j < len; j++) {
            buf[j + 1] = (uint8_t)alphabet[xorshift32(&rng) % alpha_len];
        }
        fuzz_one_input(buf, len + 1);
    }
    return 0;
}
#endif
