#ifndef MODULA2_RUNTIME_PRELUDE_H
#define MODULA2_RUNTIME_PRELUDE_H

static const char *const m2_runtime_prelude[] = {
    "#define _CRT_SECURE_NO_WARNINGS\n",
    "#include <stdio.h>\n",
    "#include <stdlib.h>\n",
    "#include <string.h>\n",
    "#include <stdint.h>\n",
    "#include <math.h>\n\n",
    "static void aft_m2_fail(const char *cat, const char *msg) {\n",
    "    fprintf(stderr, \"AFT Modula-2 %s failure: %s\\n\", cat, msg);\n",
    "    exit(2);\n",
    "}\n",
    "static int aft_m2_div(int a, int b) {\n",
    "    if (b == 0) aft_m2_fail(\"arithmetic\", \"division by zero\");\n",
    "    return a / b;\n",
    "}\n",
    "static int aft_m2_mod(int a, int b) {\n",
    "    if (b == 0) aft_m2_fail(\"arithmetic\", \"modulo by zero\");\n",
    "    return a % b;\n",
    "}\n",
    "static int aft_m2_index(int v, int lb, int ub, const char *name) {\n",
    "    if (v < lb || v > ub) aft_m2_fail(\"bounds\", name);\n",
    "    return v - lb;\n",
    "}\n",
    "static void aft_m2_write_str(const char *s) { fputs(s ? s : \"\", stdout); }\n",
    "static void aft_m2_write_int(int v, int w) { if (w > 0) printf(\"%*d\", w, v); else printf(\"%d\", v); }\n",
    "static void aft_m2_write_card(unsigned int v, int w) { if (w > 0) printf(\"%*u\", w, v); else printf(\"%u\", v); }\n",
    "static void aft_m2_write_real(double v) { printf(\"%g\", v); }\n",
    "static void aft_m2_write_char(char c) { putchar(c); }\n",
    "static void aft_m2_write_ln(void) { putchar('\\n'); }\n\n",
};

#endif
