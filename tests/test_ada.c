#include "test_harness.h"

int main(void) {
    int failures = 0;

    /* Core Ada 83 procedure with Integer, range constraint, array, for loop, Put_Line */
    {
        const char *ada_core =
            "with Ada.Text_IO; use Ada.Text_IO;\n"
            "procedure Demo is\n"
            "   Limit : constant Integer := 4;\n"
            "   Sum   : Integer range 0 .. 100 := 0;\n"
            "   Arr   : array (1 .. 4) of Integer;\n"
            "begin\n"
            "   for I in 1 .. Limit loop\n"
            "      Arr(I) := I * 3;\n"
            "      Sum := Sum + Arr(I);\n"
            "   end loop;\n"
            "   Put(\"SUM=\");\n"
            "   Put(Sum);\n"
            "   Put(\" MOD=\");\n"
            "   Put(10 mod 3);\n"
            "   New_Line;\n"
            "end Demo;\n";
        failures += compile_and_run("ada_core_c", LANG_ADA, ada_core, false, "SUM=30 MOD=1");
        failures += compile_and_run("ada_core_cpp", LANG_ADA, ada_core, true, "SUM=30 MOD=1");
    }

    /* Subprograms (in/out params, recursion), if/elsif/else, case, exit when, string concat */
    {
        const char *ada_procs =
            "with Ada.Text_IO; use Ada.Text_IO;\n"
            "procedure Subprog is\n"
            "   procedure Double_It (X : in out Integer) is\n"
            "   begin\n"
            "      X := X * 2;\n"
            "   end Double_It;\n"
            "   function Fact (N : Integer) return Integer is\n"
            "   begin\n"
            "      if N <= 1 then\n"
            "         return 1;\n"
            "      else\n"
            "         return N * Fact(N - 1);\n"
            "      end if;\n"
            "   end Fact;\n"
            "   V : Integer := 6;\n"
            "   K : Integer := 0;\n"
            "   R : Integer := 0;\n"
            "begin\n"
            "   Double_It(V);\n"
            "   loop\n"
            "      K := K + 1;\n"
            "      exit when K = 3;\n"
            "   end loop;\n"
            "   case K is\n"
            "      when 1 => R := 10;\n"
            "      when 2 | 3 => R := 20;\n"
            "      when others => R := 30;\n"
            "   end case;\n"
            "   Put_Line(\"V=\" & Integer'Image(V));\n"
            "   Put(Fact(5)); Put(\" \"); Put(R); New_Line;\n"
            "end Subprog;\n";
        failures += compile_and_run("ada_procs_c", LANG_ADA, ada_procs, false, "120 20");
        failures += compile_and_run("ada_procs_cpp", LANG_ADA, ada_procs, true, "120 20");
    }

    /* User-defined types: enum, range, record, subtype, 2D array */
    {
        const char *ada_types =
            "with Ada.Text_IO; use Ada.Text_IO;\n"
            "procedure Types_Demo is\n"
            "   type Color is (Red, Green, Blue);\n"
            "   type Small is range 1 .. 10;\n"
            "   subtype Tiny is Small range 1 .. 5;\n"
            "   type Point is record\n"
            "      X : Integer;\n"
            "      Y : Integer;\n"
            "   end record;\n"
            "   C : Color := Green;\n"
            "   T : Tiny := 4;\n"
            "   P : Point;\n"
            "   M : array (1 .. 2, 1 .. 2) of Integer;\n"
            "begin\n"
            "   P.X := 3;\n"
            "   P.Y := 7;\n"
            "   M(1, 2) := 11;\n"
            "   M(2, 1) := 19;\n"
            "   Put(Color'Pos(C)); Put(\" \");\n"
            "   Put(T); Put(\" \");\n"
            "   Put(P.X + P.Y); Put(\" \");\n"
            "   Put(M(1, 2) + M(2, 1));\n"
            "   New_Line;\n"
            "end Types_Demo;\n";
        failures += compile_and_run("ada_types_c", LANG_ADA, ada_types, false, "1 4 10 30");
        failures += compile_and_run("ada_types_cpp", LANG_ADA, ada_types, true, "1 4 10 30");
    }

    /* In-file package spec/body, qualified calls, named & default parameters */
    {
        const char *ada_pkg =
            "with Ada.Text_IO; use Ada.Text_IO;\n"
            "procedure Pkg_Demo is\n"
            "   package Math_Pkg is\n"
            "      Base : constant Integer := 5;\n"
            "      function Add (X : Integer; Y : Integer := 2) return Integer;\n"
            "   end Math_Pkg;\n"
            "   package body Math_Pkg is\n"
            "      function Add (X : Integer; Y : Integer := 2) return Integer is\n"
            "      begin\n"
            "         return X + Y;\n"
            "      end Add;\n"
            "   end Math_Pkg;\n"
            "   A : Integer := 0;\n"
            "   B : Integer := 0;\n"
            "begin\n"
            "   A := Math_Pkg.Add(X => 3, Y => 4);\n"
            "   B := Math_Pkg.Add(Math_Pkg.Base);\n"
            "   Put(A); Put(\" \"); Put(B); New_Line;\n"
            "end Pkg_Demo;\n";
        failures += compile_and_run("ada_pkg_c", LANG_ADA, ada_pkg, false, "7 7");
        failures += compile_and_run("ada_pkg_cpp", LANG_ADA, ada_pkg, true, "7 7");
    }

    /* Exponentiation and attributes: **, 'First, 'Last, 'Length, 'Value */
    {
        const char *ada_expr =
            "with Ada.Text_IO; use Ada.Text_IO;\n"
            "procedure Expr_Demo is\n"
            "   type Small is range 2 .. 6;\n"
            "   Arr : array (1 .. 4) of Integer;\n"
            "   P   : Integer := 0;\n"
            "   V   : Integer := 0;\n"
            "begin\n"
            "   P := 2 ** 5;\n"
            "   V := Integer'Value(\"42\");\n"
            "   Arr(1) := Small'First;\n"
            "   Put(P); Put(\" \");\n"
            "   Put(Small'First); Put(\" \");\n"
            "   Put(Small'Last); Put(\" \");\n"
            "   Put(Arr'Length); Put(\" \");\n"
            "   Put(V); New_Line;\n"
            "end Expr_Demo;\n";
        failures += compile_and_run("ada_expr_c", LANG_ADA, ada_expr, false, "32 2 6 4 42");
        failures += compile_and_run("ada_expr_cpp", LANG_ADA, ada_expr, true, "32 2 6 4 42");
    }

    /* File_Type Create / Put_Line / Close / Open / Get_Line round-trip */
    {
        const char *ada_file =
            "with Ada.Text_IO; use Ada.Text_IO;\n"
            "procedure File_Demo is\n"
            "   F    : File_Type;\n"
            "   Buf  : String (1 .. 64);\n"
            "   Last : Integer := 0;\n"
            "begin\n"
            "   Create(F, Out_File, \"ada_io_test.txt\");\n"
            "   Put_Line(F, \"HELLO_ADA\");\n"
            "   Close(F);\n"
            "   Open(F, In_File, \"ada_io_test.txt\");\n"
            "   Get_Line(F, Buf, Last);\n"
            "   Close(F);\n"
            "   Put(Buf); Put(\" \"); Put(Last); New_Line;\n"
            "end File_Demo;\n";
        failures += compile_and_run("ada_file_c", LANG_ADA, ada_file, false, "HELLO_ADA 9");
        failures += compile_and_run("ada_file_cpp", LANG_ADA, ada_file, true, "HELLO_ADA 9");
        remove("ada_io_test.txt");
    }

    /* Array and record aggregates */
    {
        const char *ada_agg =
            "with Ada.Text_IO; use Ada.Text_IO;\n"
            "procedure Agg_Demo is\n"
            "   type Point is record\n"
            "      X : Integer;\n"
            "      Y : Integer;\n"
            "   end record;\n"
            "   A : array (1 .. 4) of Integer;\n"
            "   P : Point;\n"
            "begin\n"
            "   A := (others => 5);\n"
            "   A := (1, 2, 3, others => 4);\n"
            "   P := (X => 10, Y => 20);\n"
            "   Put(A(1) + A(2) + A(3) + A(4)); Put(\" \");\n"
            "   Put(P.X + P.Y); New_Line;\n"
            "end Agg_Demo;\n";
        failures += compile_and_run("ada_agg_c", LANG_ADA, ada_agg, false, "10 30");
        failures += compile_and_run("ada_agg_cpp", LANG_ADA, ada_agg, true, "10 30");
    }

    /* Exception handling: user-defined and predefined exceptions */
    {
        const char *ada_exc =
            "with Ada.Text_IO; use Ada.Text_IO;\n"
            "procedure Exc_Demo is\n"
            "   My_Err : exception;\n"
            "   procedure Boom (Flag : Integer) is\n"
            "   begin\n"
            "      if Flag = 1 then\n"
            "         raise My_Err;\n"
            "      end if;\n"
            "   end Boom;\n"
            "   R : Integer := 0;\n"
            "begin\n"
            "   Boom(1);\n"
            "   R := 99;\n"
            "   Put(R); New_Line;\n"
            "exception\n"
            "   when My_Err =>\n"
            "      Put_Line(\"CAUGHT_MY_ERR\");\n"
            "   when others =>\n"
            "      Put_Line(\"CAUGHT_OTHER\");\n"
            "end Exc_Demo;\n";
        failures += compile_and_run("ada_exc_c", LANG_ADA, ada_exc, false, "CAUGHT_MY_ERR");
        failures += compile_and_run("ada_exc_cpp", LANG_ADA, ada_exc, true, "CAUGHT_MY_ERR");
    }

    /* pragma, access/new/.all, tagged inheritance, and delay */
    {
        const char *ada_ext =
            "with Ada.Text_IO; use Ada.Text_IO;\n"
            "procedure Ext_Demo is\n"
            "   pragma Pure;\n"
            "   type Int_Ptr is access Integer;\n"
            "   type Shape is tagged record\n"
            "      X : Integer;\n"
            "   end record;\n"
            "   type Circle is new Shape with record\n"
            "      R : Integer;\n"
            "   end record;\n"
            "   P : Int_Ptr := null;\n"
            "   C : Circle;\n"
            "begin\n"
            "   pragma Inline(Ext_Demo);\n"
            "   P := new Integer'(42);\n"
            "   P.all := P.all + 8;\n"
            "   C.X := 3;\n"
            "   C.R := 7;\n"
            "   delay 0.0;\n"
            "   Put(P.all); Put(\" \"); Put(C.X + C.R); New_Line;\n"
            "end Ext_Demo;\n";
        failures += compile_and_run("ada_ext_c", LANG_ADA, ada_ext, false, "50 10");
        failures += compile_and_run("ada_ext_cpp", LANG_ADA, ada_ext, true, "50 10");
    }

    /* Generics (ISO Ada separate spec/body), string slices, fixed-point types, and discriminated records */
    {
        const char *ada_gen =
            "with Ada.Text_IO; use Ada.Text_IO;\n"
            "with Ada.Integer_Text_IO; use Ada.Integer_Text_IO;\n"
            "procedure Gen_Demo is\n"
            "   generic\n"
            "      type T is private;\n"
            "   procedure Swap (A : in out T; B : in out T);\n"
            "   procedure Swap (A : in out T; B : in out T) is\n"
            "      Tmp : T;\n"
            "   begin\n"
            "      Tmp := A;\n"
            "      A := B;\n"
            "      B := Tmp;\n"
            "   end Swap;\n"
            "   procedure Swap_Int is new Swap (Integer);\n"
            "   type Money is delta 0.01 range 0.0 .. 100.0;\n"
            "   type Box (Size : Integer := 0) is record\n"
            "      Val : Integer;\n"
            "   end record;\n"
            "   X : Integer := 3;\n"
            "   Y : Integer := 9;\n"
            "   M : Money := 2.5;\n"
            "   B : Box;\n"
            "   S : String (1 .. 6) := \"ABCDEF\";\n"
            "begin\n"
            "   Swap_Int(X, Y);\n"
            "   B := (Size => 4, Val => 12);\n"
            "   Put(X, Width => 0); Put(\" \"); Put(Y, Width => 0); Put(\" \");\n"
            "   Put(B.Size + B.Val, Width => 0); Put(\" \");\n"
            "   Put(S(2 .. 4)); Put(\" \");\n"
            "   Put(M); New_Line;\n"
            "end Gen_Demo;\n";
        failures += compile_and_run("ada_gen_c", LANG_ADA, ada_gen, false, "9 3 16 BCD 2.5");
        failures += compile_and_run("ada_gen_cpp", LANG_ADA, ada_gen, true, "9 3 16 BCD 2.5");
    }

    /* Arity-based overloading and deterministic task/task body */
    {
        const char *ada_ovl_task =
            "with Ada.Text_IO; use Ada.Text_IO;\n"
            "with Ada.Integer_Text_IO; use Ada.Integer_Text_IO;\n"
            "procedure Ovl_Task_Demo is\n"
            "   function Add (X : Integer) return Integer is\n"
            "   begin\n"
            "      return X + 1;\n"
            "   end Add;\n"
            "   function Add (X : Integer; Y : Integer) return Integer is\n"
            "   begin\n"
            "      return X + Y;\n"
            "   end Add;\n"
            "   task Worker;\n"
            "   task body Worker is\n"
            "   begin\n"
            "      Put(\"TASK \");\n"
            "   end Worker;\n"
            "begin\n"
            "   Put(Add(5), Width => 0); Put(\" \");\n"
            "   Put(Add(5, 7), Width => 0); New_Line;\n"
            "end Ovl_Task_Demo;\n";
        failures += compile_and_run("ada_ovl_task_c", LANG_ADA, ada_ovl_task, false, "TASK 6 12");
        failures += compile_and_run("ada_ovl_task_cpp", LANG_ADA, ada_ovl_task, true, "TASK 6 12");
    }

    /* Separate .ads/.adb unit resolution */
    {
        FILE *fs = fopen("ext_math.ads", "w");
        if (fs) {
            fputs("package Ext_Math is\n"
                  "   function Double_Val (N : Integer) return Integer;\n"
                  "end Ext_Math;\n", fs);
            fclose(fs);
        }
        FILE *fb = fopen("ext_math.adb", "w");
        if (fb) {
            fputs("package body Ext_Math is\n"
                  "   function Double_Val (N : Integer) return Integer is\n"
                  "   begin\n"
                  "      return N * 2;\n"
                  "   end Double_Val;\n"
                  "end Ext_Math;\n", fb);
            fclose(fb);
        }
        const char *ada_unit =
            "with Ada.Text_IO; use Ada.Text_IO;\n"
            "with Ada.Integer_Text_IO; use Ada.Integer_Text_IO;\n"
            "with Ext_Math;\n"
            "procedure Unit_Demo is\n"
            "begin\n"
            "   Put(Ext_Math.Double_Val(21), Width => 0); New_Line;\n"
            "end Unit_Demo;\n";
        failures += compile_and_run("ada_unit_c", LANG_ADA, ada_unit, false, "42");
        failures += compile_and_run("ada_unit_cpp", LANG_ADA, ada_unit, true, "42");
        remove("ext_math.ads");
        remove("ext_math.adb");
    }

    /* Fail-closed diagnostics */
    failures += expect_error("ada_unknown_pkg", LANG_ADA,
                             "with Vendor.Hardware; procedure Bad is begin null; end Bad;");

    /* NULL / zero-capacity buffer guards */
    char out[64], diag[128];
    if (aft_transpile_ada(NULL, false, out, sizeof(out), diag, sizeof(diag)) ||
        aft_transpile_ada("procedure P is begin null; end P;", false, out, 0, diag, sizeof(diag))) {
        fprintf(stderr, "Ada buffer guard failed\n");
        failures++;
    }

    return failures;
}
