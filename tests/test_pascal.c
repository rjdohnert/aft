#include "test_harness.h"

int main(void) {
    int failures = 0;
    failures += check(
        "declarations and output", true,
        "program demo;\n"
        "var n, total : integer;\n"
        "begin\n"
        "  n := 3;\n"
        "  total := n * 2;\n"
        "  writeln('Total: ', total);\n"
        "end.\n",
        "std::cout << \"Total: \" << total << std::endl;");
    failures += check(
        "control flow", true,
        "program looptest;\n"
        "var n : integer;\n"
        "begin\n"
        "  n := 2;\n"
        "  while n > 0 do n := n - 1;\n"
        "  if n = 0 then writeln('done');\n"
        "end.\n",
        "while ((n > 0))");
    failures += check(
        "syntax diagnostic", false,
        "program broken;\n"
        "begin\n"
        "  n = 4;\n"
        "end.\n",
        NULL);

    /* Semantic diagnostics test */
    {
        AftDiagnostics diags;
        aft_collect_pascal_diagnostics(
            "program sem;\nvar a : integer;\nbegin\n  b := 5;\nend.\n",
            &diags);
        if (diags.errors != 1) {
            fprintf(stderr, "Semantic diagnostics failed: errors=%d\n",
                    diags.errors);
            failures++;
        }
    }

    /* End-to-end compile & run fixtures for all 4 languages in C and C++ */
    const char *pas_e2e =
        "program e2epas;\n"
        "var i, sum : integer;\n"
        "  arr : array[1..3] of integer;\n"
        "begin\n"
        "  sum := 0;\n"
        "  for i := 1 to 3 do arr[i] := i * 10;\n"
        "  i := 1;\n"
        "  repeat\n"
        "    sum := sum + arr[i];\n"
        "    i := i + 1;\n"
        "  until i > 3;\n"
        "  writeln('SUM=', sum);\n"
        "end.\n";
    failures += compile_and_run("e2e_pas_c", LANG_PAS, pas_e2e, false, "SUM=60");
    failures += compile_and_run("e2e_pas_cpp", LANG_PAS, pas_e2e, true, "SUM=60");

    const char *pas_routines =
        "program routines;\n"
        "var value : integer;\n"
        "function factorial(n : integer) : integer;\n"
        "begin\n"
        "  if n <= 1 then factorial := 1\n"
        "  else factorial := n * factorial(n - 1);\n"
        "end;\n"
        "procedure add(var target : integer; amount : integer);\n"
        "begin target := target + amount; end;\n"
        "begin\n"
        "  value := 4;\n"
        "  add(value, 2);\n"
        "  writeln('FACT=', factorial(value));\n"
        "end.\n";
    failures += compile_and_run("pas_routines_c", LANG_PAS, pas_routines,
                                false, "FACT=720");
    failures += compile_and_run("pas_routines_cpp", LANG_PAS, pas_routines,
                                true, "FACT=720");

    const char *pas_structured =
        "program structured;\n"
        "type Week = (Mon, Tue, Wed);\n"
        "     Row = record total : integer; tag : char; end;\n"
        "var rows : array[2..3, 1..2] of Row;\n"
        "    day : Week;\n"
        "begin\n"
        "  day := Mon;\n"
        "  rows[2,1].total := 7;\n"
        "  with rows[2,1] do total := total + 2;\n"
        "  case day of Mon: rows[2,1].total := rows[2,1].total + 3;\n"
        "               Tue: rows[2,1].total := 0 end;\n"
        "  writeln('STRUCT=', rows[2,1].total);\n"
        "end.\n";
    failures += compile_and_run("pas_structured_c", LANG_PAS, pas_structured,
                                false, "STRUCT=12");
    failures += compile_and_run("pas_structured_cpp", LANG_PAS, pas_structured,
                                true, "STRUCT=12");
    const char *pas_open_array =
        "program openarray;\n"
        "var values : array[5..7] of integer;\n"
        "function sumarray(a : array of integer) : integer;\n"
        "var i, total : integer;\n"
        "begin\n"
        "  total := 0;\n"
        "  for i := low(a) to high(a) do total := total + a[i];\n"
        "  sumarray := total;\n"
        "end;\n"
        "begin\n"
        "  values[5] := 2; values[6] := 3; values[7] := 5;\n"
        "  writeln('OPEN=', sumarray(values));\n"
        "end.\n";
    failures += compile_and_run("pas_open_array_c", LANG_PAS, pas_open_array,
                                false, "OPEN=10");
    failures += compile_and_run("pas_open_array_cpp", LANG_PAS, pas_open_array,
                                true, "OPEN=10");
    const char *pas_pointer =
        "program pointer;\n"
        "var p : ^integer;\n"
        "begin\n"
        "  new(p); p^ := 9; writeln('PTR=', p^); dispose(p);\n"
        "end.\n";
    failures += compile_and_run("pas_pointer_c", LANG_PAS, pas_pointer,
                                false, "PTR=9");
    failures += compile_and_run("pas_pointer_cpp", LANG_PAS, pas_pointer,
                                true, "PTR=9");

    const char *pas_advanced =
        "program advanced;\n"
        "{$R+}\n"
        "type Small = 2..5; Days = set of 0..6;\n"
        "var s : Small; d : Days; i, total : integer;\n"
        "function choose(n : integer) : integer;\n"
        "begin\n"
        "  if n = 0 then exit(7);\n"
        "  exit(n + 1);\n"
        "end;\n"
        "begin\n"
        "  s := 2; d := [0, 2..4]; total := 0;\n"
        "  if (3 in d) and not (6 in d) then total := choose(0);\n"
        "  i := 0;\n"
        "  while i < 6 do begin\n"
        "    i := i + 1;\n"
        "    if i = 2 then continue;\n"
        "    if i = 5 then break;\n"
        "    total := total + i;\n"
        "  end;\n"
        "  case s of 1: total := 0; 2..4: total := total + 1; else total := 0 end;\n"
        "  writeln('ADV=', total);\n"
        "end.\n";
    failures += compile_and_run("pas_advanced_c", LANG_PAS, pas_advanced,
                                false, "ADV=16");
    failures += compile_and_run("pas_advanced_cpp", LANG_PAS, pas_advanced,
                                true, "ADV=16");
    {
        static char output[131072], diagnostic[512] = {0};
        AftTranslationMetadata meta;
        if (!aft_transpile_pascal_ex(pas_advanced, true, output, sizeof(output),
                                     diagnostic, sizeof(diagnostic), &meta) ||
            meta.supported_statements == 0 || meta.approximate_statements != 0 ||
            meta.manual_statements != 0 || meta.count == 0) {
            fprintf(stderr, "Pascal confidence/source metadata failed: %s\n",
                    diagnostic);
            failures++;
        }
    }
    const char *pas_wide_set =
        "program wide_set;\n"
        "type WideSet = set of -10..130;\n"
        "var s : WideSet;\n"
        "begin s := [-2, 63..65, 129];\n"
        "  if (-2 in s) and (129 in s) and (64 in s) then writeln('SET=wide');\n"
        "end.\n";
    failures += compile_and_run("pas_wide_set_c", LANG_PAS, pas_wide_set,
                                false, "SET=wide");
    failures += compile_and_run("pas_wide_set_cpp", LANG_PAS, pas_wide_set,
                                true, "SET=wide");
    const char *pas_set_algebra =
        "program set_algebra;\n"
        "type Bits = set of -2..129;\n"
        "var a, b, result, expected : Bits;\n"
        "begin\n"
        "  a := [-2, 64]; b := [64, 129]; result := a + b; expected := a + b;\n"
        "  if result = expected then writeln('OR=ok');\n"
        "  result := a * b; if 64 in result then writeln('AND=ok');\n"
        "  result := a - b; if -2 in result then writeln('DIFF=ok');\n"
        "end.\n";
    failures += compile_and_run("pas_set_algebra_c", LANG_PAS, pas_set_algebra,
                                false, "DIFF=ok");
    failures += compile_and_run("pas_set_algebra_cpp", LANG_PAS, pas_set_algebra,
                                true, "DIFF=ok");
    const char *pas_defaults =
        "program defaults;\n"
        "function add(a, b : integer) : integer;\n"
        "begin add := a + b; end;\n"
        "function scaled(a : integer; b : integer = 5) : integer;\n"
        "begin scaled := a * b; end;\n"
        "begin writeln('DEFAULT=', add(2, 3), ',', scaled(4)); end.\n";
    failures += compile_and_run("pas_defaults_c", LANG_PAS, pas_defaults,
                                false, "DEFAULT=5,20");
    failures += compile_and_run("pas_defaults_cpp", LANG_PAS, pas_defaults,
                                true, "DEFAULT=5,20");
    const char *pas_bounded_strings =
        "program bounded_strings;\n"
        "var left, right, result:string[16];\n"
        "begin left:='AFT'; right:='-OK'; result:=left+right;\n"
        "  writeln(result); end.\n";
    failures += compile_and_run("pas_bounded_strings_c", LANG_PAS,
                                pas_bounded_strings, false, "AFT-OK");
    failures += compile_and_run("pas_bounded_strings_cpp", LANG_PAS,
                                pas_bounded_strings, true, "AFT-OK");
    const char *pas_string_overflow =
        "program string_overflow; var value:string[3];\n"
        "begin value := 'ABCD'; end.\n";
    failures += compile_and_expect_failure(
        "pas_string_overflow_c", false, pas_string_overflow,
        "AFT Pascal string failure");
    failures += compile_and_expect_failure(
        "pas_string_overflow_cpp", true, pas_string_overflow,
        "AFT Pascal string failure");
    const char *pas_bounds =
        "program bounds; var a : array[2..3] of integer; begin a[4] := 1; end.\n";
    failures += compile_and_expect_failure("pas_bounds_c", false, pas_bounds,
                                           "AFT Pascal bounds failure");
    failures += compile_and_expect_failure("pas_bounds_cpp", true, pas_bounds,
                                           "AFT Pascal bounds failure");

    failures += check(
        "external C ABI prototype", true,
        "program ext;\n"
        "procedure ffi_put(x : integer); external 'puts_number';\n"
        "begin end.\n",
        "void puts_number(int x);");
    failures += check(
        "external cdecl description", true,
        "program ext;\n"
        "procedure ffi_put(x : integer); cdecl; external 'ffi_value';\n"
        "begin end.\n",
        "void ffi_value(int x);");
    failures += expect_error(
        "Unicode string manual model", LANG_PAS,
        "program unicode; var s : unicodestring; begin end.\n");
    failures += expect_pascal_error(
        "class ABI diagnostic",
        "program classes; type C = class private x:integer; end; begin end.\n",
        "portable object layout");
    failures += expect_pascal_error(
        "constructor/property diagnostic",
        "program methods; constructor C.create; begin end;\n"
        "begin end.\n",
        "object/property ABI semantics");
    failures += expect_pascal_error(
        "exception diagnostic",
        "program exceptions; begin try raise 'x'; except end; end.\n",
        "exception semantics are unsupported-by-design");
    failures += expect_pascal_error(
        "finally diagnostic",
        "program exceptions; begin try finally end; end.\n",
        "exception semantics are unsupported-by-design");
    failures += expect_pascal_error(
        "unit lifecycle diagnostic",
        "unit u; interface implementation initialization end.\n",
        "interface/implementation visibility");
    failures += expect_pascal_error(
        "conditional directive diagnostic",
        "{$IFDEF MISSING}\nprogram conditional; {$ENDIF}\nbegin end.\n",
        "compiler directive");
    failures += expect_pascal_error(
        "packing diagnostic",
        "{$PACKRECORDS 1}\nprogram packing; begin end.\n",
        "compiler directive");
    failures += expect_pascal_error(
        "array of const diagnostic",
        "program variadic; procedure p(x : array of const); begin end; begin end.\n",
        "array-of-const is unsupported-by-design");
    failures += expect_pascal_error(
        "overload diagnostic",
        "program overloaded; procedure p(x:integer); overload; begin end; begin end.\n",
        "overloading is unsupported-by-design");
    failures += expect_pascal_error(
        "duplicate declaration diagnostic",
        "program duplicate; var value:integer; other,value:char; begin end.\n",
        "Duplicate declaration");
    failures += expect_pascal_error(
        "forward signature diagnostic",
        "program forward_signature;\n"
        "procedure p(x:integer); forward;\n"
        "procedure p(x:char); begin end;\n"
        "begin end.\n",
        "different parameter or result signatures");
    failures += expect_pascal_error(
        "unresolved forward diagnostic",
        "program unresolved; procedure p; forward; begin end.\n",
        "no matching implementation");
    failures += expect_error(
        "nonlocal goto diagnostic", LANG_PAS,
        "program jump; procedure q; begin goto 10; end; begin 10: writeln(1); end.\n");
    failures += expect_error(
        "set ordinal bound diagnostic", LANG_PAS,
        "program wide_set; var s : set of 0..63; begin s := [64]; end.\n");
    failures += expect_error(
        "break outside loop", LANG_PAS,
        "program control; begin break; end.\n");
    failures += expect_pascal_error(
        "truncate argument validation",
        "program files; var f:text; begin truncate(f, 2); end.\n",
        "TRUNCATE requires exactly one");
    failures += expect_pascal_error(
        "managed string ownership",
        "program strings; var s:ansistring; begin end.\n",
        "ownership, reference counting");
    failures += expect_pascal_error(
        "open array temporary",
        "program arrays;\n"
        "procedure p(a:array of integer); begin end;\n"
        "begin p([1,2]); end.\n",
        "Open-array temporaries");
    failures += expect_pascal_error(
        "nested set expression",
        "program sets; type S=set of 0..7; var a,b,c:S;\n"
        "begin c := a + b - a; end.\n",
        "Binary set algebra supports only named sets");
    failures += expect_pascal_error(
        "lexical closure environment",
        "program closure;\n"
        "var x:integer;\n"
        "procedure outer;\n"
        "  var y:integer;\n"
        "  procedure inner; begin y := x; end;\n"
        "begin inner; end;\n"
        "begin outer; end.\n",
        "Nested routines with lexical closures");
    failures += expect_pascal_error(
        "vendor calling convention",
        "program abi; procedure p; stdcall; begin end; begin end.\n",
        "calling convention/directive");
    failures += expect_pascal_error(
        "uses symbol resolution",
        "program dependencies; uses support; begin end.\n",
        "uses/unit symbol and lifecycle resolution");
    failures += expect_pascal_error(
        "shortstring ABI layout",
        "program strings; var s:shortstring; begin end.\n",
        "shortstring length-prefix");

    const char *pas_file =
        "program filetest;\n"
        "var f : text; n : integer;\n"
        "begin\n"
        "  assign(f, 'pascal-io.txt'); rewrite(f); writeln(f, 42); close(f);\n"
        "  reset(f); readln(f, n); close(f); writeln('FILE=', n);\n"
        "end.\n";
    failures += compile_and_run("pas_file_c", LANG_PAS, pas_file,
                                false, "FILE=42");
    failures += compile_and_run("pas_file_cpp", LANG_PAS, pas_file,
                                true, "FILE=42");
    const char *pas_typed_file =
        "program typed_file;\n"
        "var f:file of integer; n:integer;\n"
        "begin\n"
        "  assign(f,'pascal-typed.dat'); rewrite(f); write(f,10); write(f,20); close(f);\n"
        "  reset(f); seek(f,1); read(f,n); close(f); writeln('TYPED=',n);\n"
        "end.\n";
    failures += compile_and_run("pas_typed_file_c", LANG_PAS, pas_typed_file,
                                false, "TYPED=20");
    failures += compile_and_run("pas_typed_file_cpp", LANG_PAS, pas_typed_file,
                                true, "TYPED=20");
    const char *pas_truncate =
        "program truncate_file;\n"
        "var f:text; value:string[16];\n"
        "begin\n"
        "  assign(f,'pascal-truncate.txt'); rewrite(f); write(f,'abcd');\n"
        "  seek(f,2); truncate(f); close(f);\n"
        "  reset(f); readln(f,value); close(f); writeln('LEN=',length(value));\n"
        "end.\n";
    failures += compile_and_run("pas_truncate_c", LANG_PAS, pas_truncate,
                                false, "LEN=2");
    failures += compile_and_run("pas_truncate_cpp", LANG_PAS, pas_truncate,
                                true, "LEN=2");
    remove("pascal-io.txt");
    remove("pascal-truncate.txt");
    remove("pascal-typed.dat");

    failures += expect_error(
        "pascal var argument check", LANG_PAS,
        "program badarg;\n"
        "procedure p(var x : integer); begin x := 1; end;\n"
        "begin p(3); end.\n");
    failures += expect_error(
        "pascal pointer type check", LANG_PAS,
        "program badptr; var x : integer; begin dispose(x); end.\n");
    failures += check(
        "pascal Delphi directive", true,
        "{$MODE DELPHI}\nprogram modes; begin writeln(1); end.\n",
        "std::cout");
    failures += expect_pascal_error(
        "pascal resource diagnostic",
        "{$R file.rc}\nprogram resource; begin end.\n",
        "compiler directive");

    failures += expect_semantic_error(
        "pascal duplicate/type",
        LANG_PAS,
        "program p; var a, a: integer; begin a := 1.5; end.");
    failures += expect_error("malformed_pas", LANG_PAS, "program p; begin");
    /* Pascal multi-call string temporaries */
    {
        const char *pas_str_pool =
            "program strpool;\n"
            "var s: string;\n"
            "begin\n"
            "  s := 'ABCD';\n"
            "  if UpCase('ab') = UpCase('AB') then\n"
            "    writeln(Copy(s, 1, 2) + Copy(s, 3, 2));\n"
            "end.\n";
        failures += compile_and_run("pas_str_pool_c", LANG_PAS, pas_str_pool,
                                    false, "ABCD");
        failures += compile_and_run("pas_str_pool_cpp", LANG_PAS, pas_str_pool,
                                    true, "ABCD");
    }
    {
        char tiny[64], diag[256];
        if (aft_transpile_pascal("program p; begin writeln(1); end.", false,
                                 tiny, sizeof(tiny), diag, sizeof(diag))) {
            fprintf(stderr, "Pascal overflow check failed\n");
            failures++;
        }
    }

    /* Pascal: variant record, {$I-}/{$I+} IOResult, and file of record */
    {
        const char *pas_var_io =
            "program vario;\n"
            "type\n"
            "  MyRec = record\n"
            "    id: integer;\n"
            "    case kind: integer of\n"
            "      1: (iv: integer);\n"
            "      2: (rv: real);\n"
            "  end;\n"
            "var\n"
            "  r, r2: MyRec;\n"
            "  f: file of MyRec;\n"
            "  g: text;\n"
            "  err: integer;\n"
            "begin\n"
            "  r.id := 7;\n"
            "  r.kind := 1;\n"
            "  r.iv := 42;\n"
            "  assign(f, 'pas_rec_test.bin');\n"
            "  rewrite(f);\n"
            "  write(f, r);\n"
            "  close(f);\n"
            "  reset(f);\n"
            "  read(f, r2);\n"
            "  close(f);\n"
            "  assign(g, 'no_such_pas_file_xyz.txt');\n"
            "  {$I-}\n"
            "  reset(g);\n"
            "  {$I+}\n"
            "  err := IOResult;\n"
            "  if err <> 0 then err := 1;\n"
            "  writeln(r2.id, ' ', r2.iv, ' ', err);\n"
            "end.\n";
        failures += compile_and_run("pas_var_io_c", LANG_PAS, pas_var_io, false, "7 42 1");
        failures += compile_and_run("pas_var_io_cpp", LANG_PAS, pas_var_io, true, "7 42 1");
        remove("pas_rec_test.bin");
    }

    /* Pascal: multi-record WITH and Low/High/Pred/Succ on enum/subrange */
    {
        const char *pas_with_ord =
            "program withord;\n"
            "type\n"
            "  Color = (Red, Green, Blue);\n"
            "  Sub = 3..7;\n"
            "  RecA = record x: integer; end;\n"
            "  RecB = record y: integer; end;\n"
            "var\n"
            "  a: RecA;\n"
            "  b: RecB;\n"
            "  c: Color;\n"
            "begin\n"
            "  a.x := 10;\n"
            "  with a, b do y := 20;\n"
            "  c := Succ(Red);\n"
            "  writeln(a.x, ' ', b.y, ' ', Low(Color), ' ', High(Color), ' ', Low(Sub), ' ', High(Sub), ' ', Ord(c));\n"
            "end.\n";
        failures += compile_and_run("pas_with_ord_c", LANG_PAS, pas_with_ord, false, "10 20 0 2 3 7 1");
        failures += compile_and_run("pas_with_ord_cpp", LANG_PAS, pas_with_ord, true, "10 20 0 2 3 7 1");
    }

    /* Pascal: nested record fields */
    {
        const char *pas_nested_rec =
            "program nestedrec;\n"
            "type\n"
            "  Inner = record y: integer; end;\n"
            "  Outer = record x: integer; b: Inner; end;\n"
            "var\n"
            "  o: Outer;\n"
            "begin\n"
            "  o.x := 10;\n"
            "  with o, o.b do y := 20;\n"
            "  writeln(o.x, ' ', o.b.y);\n"
            "end.\n";
        failures += compile_and_run("pas_nested_rec_c", LANG_PAS, pas_nested_rec, false, "10 20");
        failures += compile_and_run("pas_nested_rec_cpp", LANG_PAS, pas_nested_rec, true, "10 20");
    }

    /* Pascal: Str, Val, Delete, Insert */
    {
        const char *pas_str_ops =
            "program strops;\n"
            "var s: string; n, code: integer;\n"
            "begin\n"
            "  Str(42, s);\n"
            "  Val('99', n, code);\n"
            "  Delete(s, 1, 1);\n"
            "  Insert('7', s, 1);\n"
            "  writeln(s, ' ', n, ' ', code);\n"
            "end.\n";
        failures += compile_and_run("pas_str_ops_c", LANG_PAS, pas_str_ops, false, "72 99 0");
        failures += compile_and_run("pas_str_ops_cpp", LANG_PAS, pas_str_ops, true, "72 99 0");
    }

    /* Pascal: concat / + with single-character literal */
    {
        const char *pas_concat_char =
            "program concatchar;\n"
            "var s: string;\n"
            "begin\n"
            "  s := concat('hi', '!');\n"
            "  writeln(s, ' ', s + '?');\n"
            "end.\n";
        failures += compile_and_run("pas_concat_char_c", LANG_PAS, pas_concat_char, false, "hi! hi!?");
        failures += compile_and_run("pas_concat_char_cpp", LANG_PAS, pas_concat_char, true, "hi! hi!?");
    }

    return failures;
}
