# AFT

AFT is a source-to-source transpiler for Pascal, BASIC, FORTRAN, and COBOL. It
includes the existing Windows console editor and Linux terminal UI, plus a
cross-platform command-line interface.

## Supported directions

| Source | Extensions | Targets |
| --- | --- | --- |
| Pascal | `.pas` | C or C++ |
| FORTRAN | `.f`, `.for`, `.f90` | C or C++ |
| BASIC | `.bas` | C or C++ |
| COBOL | `.cbl`, `.cob` | C or C++ |
| Modula-2 | `.mod`, `.def` | C or C++ |
| Ada (83/95 profile) | `.adb`, `.ads` | C or C++ |

## Build and test

CMake 3.16 or newer is required.

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

On Windows, CMake selects the Windows TUI; on Linux and WSL it selects the
Linux terminal UI. The CLI is built as `aft-cli` (or `aft-cli.exe`) on all
platforms.

Address and undefined-behavior sanitizers can be enabled for AFT's own targets
with compilers that support them:

```sh
cmake -S . -B build-sanitize -DAFT_ENABLE_SANITIZERS=ON
cmake --build build-sanitize
ctest --test-dir build-sanitize --output-on-failure
```

## CLI

```sh
aft-cli init legacy-proj --target cpp --dialect all --manifest-format toml
aft-cli translate legacy.pas --target cpp --output legacy.cpp
aft-cli translate - --dialect pascal --target c --format json
aft-cli check legacy.cpp --format json
aft-cli report legacy.pas --target c --strict --output report.json
aft-cli run legacy.cpp
aft-cli project examples --dry-run --format json
```

`--dialect` works on both `project` and single-file commands (and is required when reading from stdin `-`). `--compiler <command>` overrides the compiler for `check` and `run`, `--format json` emits structured JSON status/diagnostics, `--dry-run` previews project translations without writing files, and `--strict` fails when any approximate or manual statement is present.

## Tests & Fuzzing

CTest registers nine standalone suites: `pascal`, `basic`, `fortran`, `cobol`, `modula2`, `ada`, `cli`, `safety`, and `fuzz-smoke`, plus optional differential tests when `cobc`, `fpc`, `fbc`, or `gfortran` are installed. `tests/fuzz_parsers.c` can also be compiled directly with libFuzzer (`-DAFT_LIBFUZZER=1 -fsanitize=fuzzer,address,undefined`).

## Projects

Translate a source tree recursively and generate a CMake project:

```sh
aft-cli project examples --target cpp --dialect all \
  --compiler clang++ --output translated
cmake -S translated -B translated/build
cmake --build translated/build
```

`--dialect` accepts `pascal`, `basic`, `fortran`, `cobol`, or `all`. The project
command writes `<source>/.aftproject`; later invocations reuse its `target`,
`dialect`, `compiler`, and `output`, while explicit CLI flags take precedence.
The manifest is TOML-style by default. Select JSON with
`--manifest-format json`; both formats are read automatically. Each recursively
discovered directory may also contain a `.aftproject`, whose settings apply to
that subtree.

Example manifest:

```toml
target = "cpp"
dialect = "all"
compiler = "clang++"
output = "aft-output"
copy_paths = ["copy", "vendor/copybooks"]
```

Dependency references between source basenames are used to form connected
components. Generated CMake creates one target for a component's entry point
and its supporting files, rather than blindly producing one executable for
every translated source. Independent entry points remain separate executables,
and support-only components become static libraries.

## Console controls

- `Ctrl+N` / `Ctrl+O` / `Ctrl+S`: new, open, save
- `Ctrl+Shift+S`: save as
- `Ctrl+P`: open a project folder
- `Ctrl+PageUp/PageDown`: switch project files
- `Ctrl+Z` / `Ctrl+Y`: undo / redo
- `Ctrl+F` / `F3`: find / find next
- `Ctrl+H`: replace all
- `F4`: transpile
- `F5`: switch C/C++
- `F6`: syntax-check generated target with Clang
- `F7`: export conversion report
- `F10`: toggle the menu bar

## Translation limitations

The compiler intentionally implements bounded, test-covered language subsets,
not the Pascal, BASIC, FORTRAN, or COBOL standards:

- Pascal: the final bounded milestone below is compiled and run as both C and
  C++. Source locations and supported/manual confidence counts remain available
  through the existing `aft_transpile_pascal_ex` and
  `aft_transpile_pascal_path_ex` APIs; public APIs are unchanged.
- BASIC: the verified portable profile below. It preserves the public
  `aft_transpile_basic`/`aft_transpile_basic_ex` and diagnostics APIs, emits
  source maps and confidence counts, and is compile/run tested as both C and
  C++. No device, floating record-layout, or vendor ABI is guessed: those
  statements stop with a positioned manual-migration diagnostic.
- FORTRAN: bounded portable subset documented in the FORTRAN fidelity matrix
  below; `EQUIVALENCE`, `COMMON`, `INTERFACE`, and external `USE` modules are
  diagnosed as manual migrations rather than guessed.
- COBOL final bounded fidelity: fixed and finite-range variable `OCCURS
  DEPENDING ON`, compatible physical `REDEFINES` overlays (including nested
  groups and like-encoded numeric fields), qualified references and group
  moves; display, edited, separately-signed and packed-decimal PIC data;
  scaled fixed-decimal
  truncation/`ROUNDED` arithmetic and bounded overflow; structured
  `IF`/`EVALUATE ALSO`, inline and paragraph-range `PERFORM`, `GO TO`/`EXIT`,
  `SEARCH`/`SEARCH ALL`, `AT END`/`INVALID KEY` and their `NOT` forms, scoped
  file/CALL phrases, exact duplicate-key checks for indexed and relative line
  records, portable whole-file locking, `READ ... NEXT`, `START`, `DELETE`,
  and file status; static calls with inferred C prototypes, bounded dynamic
  calls; `UNSTRING` pointer/tallying/delimiter/count/overflow;
  `SORT`/`MERGE` with `USING`/`GIVING` or bounded input/output procedures using
  `RELEASE`/`RETURN`. Fixed/variable file records are represented by portable C
  line records, and relative/indexed record keys operate on declared PIC
  offsets. `REPLACE`, `>>DEFINE`/`>>UNDEFINE`, and bounded `>>IF`/`>>ELSE`/
  `>>END-IF` preprocessing are supported. COPY directories can be configured
  with `copy_paths` in the nearest `.aftproject`.

  The following COBOL behavior is deliberately rejected rather than guessed:
  unbounded or symbolic-upper-bound `OCCURS DEPENDING ON`, incompatible or
  differently encoded REDEFINES, report/totalling formats, national/DBCS and
  floating-point PIC forms,
  VSAM/database-backed files, arbitrary loader/ABI dynamic linking, linkage
  ABIs not described by the generated C prototype, alternate `UNSTRING`
  `OR`/`ALL` delimiter sets, unsupported compiler directives, and cross-program
  behavior not expressible as portable C/C++ calls. Diagnostics identify the
  required manual conversion, including encoding, C ABI, and native loader
  assumptions.

### COBOL fidelity matrix

| Area | Supported | Approximate/explicitly bounded | Manual diagnostic |
| --- | --- | --- | --- |
| Data layout | Fixed and finite variable OCCURS; compatible overlays; 88 levels; reference modification | `#pragma pack` record image; runtime ODO bound trap | Symbolic/unbounded ODO, incompatible encoding or physical size |
| PIC/USAGE | DISPLAY, COMP/COMP-3 fixed decimal, COMP-1/COMP-2 floating point, editing, `CR`/`DB`, separate sign | Decimal arithmetic uses fixed scaled integers | Floating exponent PIC, `P`, NATIONAL/DBCS, embedded/overpunched sign |
| Files | Sequential/indexed/relative line records; key/status, duplicate 22, START/read-next/delete, portable locking | Record-level text file model, byte offsets from PIC layout | VSAM, databases, implementation-specific record codecs |
| Calls | Static inferred prototypes and generated multi-unit wrappers | Dynamic name supports the bounded dispatch contract only | Arbitrary loader calls, varargs and unrepresentable ABI |
| Preprocessor | COPY search, COPY REPLACING, REPLACE, defined-symbol conditions | 256 symbols, 128 replacements, 64 conditional levels | Expression directives, unsupported source directives |
| Sort/merge | Keyed file forms and bounded procedures using RELEASE/RETURN | In-memory record sort over line files | Alternating collations and non-portable sort control |
| Strings/expressions | Basic categories, qualified refs, figuratives, 88 ranges/ref-mod; UNSTRING clauses | C collating sequence and fixed-width records | Unsupported OR/ALL delimiter sets and unknown categories |

When a GnuCOBOL compiler (`cobc`) is installed, CMake adds a differential
fixture that compares a supported COBOL program's observable output with the
AFT-generated executable.

### BASIC verified fidelity matrix

This is a bounded portable C/C++ profile. `#LANG "QB"`, `"QBX"`, and `"FB"`
are the accepted BASIC dialect markers; other directives and metacommands are
source-positioned manual diagnostics. A FreeBASIC compiler (`fbc`) enables
the core and advanced differential fixtures. No unrepresentable ABI or device
behavior is approximated.

| # | Area | Supported in this milestone | Explicit boundary |
|---:|---|---|---|
| 1 | Procedures | Structured `SUB`/`FUNCTION`, calls, locals, `SHARED`, `BYVAL`, `BYREF`, trailing defaults, bounded array descriptors, UDT by-reference/value parameters, and a 64-entry checked `GOSUB`/`RETURN` stack | Variadics, closures, overload dispatch, and external C/loader ABIs are rejected with signature diagnostics |
| 2 | DATA | Quoted and numeric `DATA`, comma-separated scalar/array `READ`, and full or line `RESTORE` | At most 512 items; malformed quoted DATA and excess items are source-positioned manual diagnostics |
| 3 | Arrays/types | One-to-eight-dimensional arrays, `TYPE`/`END TYPE`, nested UDTs, fixed lower/upper dimensions, explicit `DIM A(lb TO ub)` bounds, `DEFINT`/`DEFLNG`/`DEFSNG`/`DEFDBL`/`DEFSTR`, generated aligned C layouts, rank/bounds checks, UDT arrays, `REDIM`, range-aware `REDIM PRESERVE`, and `OPTION BASE 0/1` | Vendor-packing/alignment directives, unions, pointers, and ownership-bearing fields are diagnosed rather than assigned an ABI |
| 4 | Strings | Concatenation and built-ins including `LEN`, substrings, searches, case/trim operations; `STRING * n` fixed-storage descriptors copy/pad deterministically | Fixed capacity is explicitly bounded; Unicode/code-page and managed-string ownership are not inferred |
| 5 | Structured control | Block/single-line `IF`, `SELECT CASE` values/ranges/`CASE IS`, `DO`/`LOOP`, `WHILE`/`WEND`, computed `ON GOTO/GOSUB`, and `EXIT` | Cross-routine jumps and vendor continuation forms are rejected |
| 6 | Counted loops | `FOR`/`NEXT`, fractional/negative `STEP`, named and multi-name `NEXT`; zero step is trapped | Mismatched or cross-scope block names are rejected |
| 7 | Numbers | `%`, `&`, `!`, `#`; checked 16/32-bit conversion; `CINT`, `CLNG`, `CSNG`, `CDBL`; checked decimal/currency fixed-scale integers and portable fixed-point assignment/formatting | Currency scale and decimal layout are AFT's documented generated-code values, not a claim about a vendor runtime binary ABI |
| 8 | Math/functions | Numeric and string `DEF FN`, `MID$` assignment, exponentiation, bounded math/string functions and structured procedure results | Currency/fixed point and non-portable numeric layouts are not inferred |
| 9 | Files | Text `INPUT/OUTPUT/APPEND`, CSV `WRITE [#n,]`, bounded `RANDOM LEN`, `BINARY`, fixed-string `FIELD`, generated portable scalar/UDT record codecs, buffered `GET/PUT`, byte/record `SEEK`, `LOCK/UNLOCK`, and `EOF/LOC/LOF` | Vendor null/padding/sign encodings, sharing modes, compression and device drivers are rejected. Locks use byte ranges through `_locking` or `fcntl`, with unavailable/advisory behavior diagnosed before emission where the host cannot guarantee the requested contract |
| 10 | Formatting/errors/linking/devices | Numeric/string `PRINT USING` tokens for width, precision, floating, signs, currency, fill, fixed/variable strings and print zones; nested routine-local `ON ERROR`, `ERR`, `ERL`, device categories, `ERDEV/ERDEV$`, `RESUME`/`RESUME NEXT`; same-unit `DECLARE` | Locale/vendored formatting is never imported implicitly. `CHAIN`, `COMMON`, loaders, process/file-management commands, graphics, screen, keyboard, printer, sound and hardware commands produce positioned portability/device diagnostics rather than substitutes |

The existing `aft_transpile_basic`, `aft_transpile_basic_ex`, and diagnostic
APIs are unchanged. Metadata marks exact portable emissions as supported,
host-runtime-dependent file/lock and legacy formatting/error behavior as
approximate, and rejected syntax as manual. Generated C and C++ are compile/run
tested with Clang on Windows and GCC on WSL. `tests/fixtures/basic_final.bas`
provides a FreeBASIC differential for the common nested-UDT/fixed-string
profile; decimal, record-codec, and unsupported-boundary cases are exercised by
the direct transpiler suite. Malformed `TYPE`, record declarations, procedure
signatures, and unsupported commands are rejected before emission.

### FORTRAN fidelity matrix

| # | Area | Supported in this profile | Explicit boundary |
|---:|---|---|---|
| 1 | Source & units | Fixed-form (col 1 comments, col 1–5 labels, col 6 continuation) and free-form (`&` continuation, `!` comments, `INCLUDE`); `PROGRAM`, `SUBROUTINE`, `FUNCTION` (`RESULT`), `CALL` (including inferred external prototypes), `RETURN`, `INTENT(IN/OUT/INOUT)`, in-file `MODULE`/`CONTAINS`/`USE` | External `USE` modules, `INTERFACE`, `COMMON`, and `EQUIVALENCE` stop with positioned manual diagnostics |
| 2 | Types & data | `INTEGER`, `INTEGER(8)`, `REAL` (`float`), `DOUBLE PRECISION`/`REAL(8)` (`double`), `COMPLEX`/`DOUBLE COMPLEX`, `LOGICAL`, `CHARACTER(LEN=n)` / `*n`, derived `TYPE` (`%` fields), `ALLOCATABLE`/`ALLOCATE`/`DEALLOCATE`, `PARAMETER`, scalar and whole-array `DATA` (including repeat counts like `4*2`), multi-D arrays with `lb:ub` bounds and runtime bounds checks, 1D/ND whole-array and 1D slice assignment | `IMPLICIT` rules outside `IMPLICIT NONE`, polymorphic `CLASS`, and `POINTER` targets are diagnosed |
| 3 | Expressions & intrinsics | Precedence-aware `**`, `/=`, `.EQ.`–`.FALSE.`, `//` string concatenation, `ABS`/`CABS`/`CMPLX`/`AIMAG`/`CONJG`/`SQRT`/`SIN`/`COS`/`TAN`/`ASIN`/`ACOS`/`ATAN`/`ATAN2`/`EXP`/`LOG`/`LOG10`/`FLOOR`/`CEILING`/`MOD`/`MIN`/`MAX`/`INT`/`REAL`/`DBLE`/`NINT`/`LEN`/`LEN_TRIM`/`TRIM`/`ICHAR`/`CHAR`/`INDEX`/`ADJUSTL`/`ADJUSTR`, reductions (`SUM`, `PRODUCT`, `MINVAL`, `MAXVAL`, `DOT_PRODUCT`, `COUNT`, `ANY`, `ALL`), and fixed 2D `TRANSPOSE`/`MATMUL` | Non-standard extensions and `RESHAPE` are rejected |
| 4 | Control flow | Block/single-line `IF`/`ELSE IF`/`ELSE`, arithmetic `IF`, `SELECT CASE`, counted/while/shared-label `DO`, `EXIT`, `CYCLE`, `STOP`, `GOTO`, computed `GOTO` | Unbounded dynamic jump tables and non-local exits are rejected |
| 5 | I/O & formatting | `PRINT`/`WRITE` (`*`, inline format, labeled `FORMAT` with `I`/`F`/`E`/`G`/`A`/`X`/`/` and repeat counts), implied `DO` in `PRINT`, `READ` (list-directed, token `CHARACTER`, `LOGICAL`, and fixed-width `FORMAT` `I`/`F`/`A`), internal `READ`/`WRITE` on character buffers, sequential `OPEN`/`CLOSE`/`IOSTAT`/`END=` | Direct-access, unformatted, and `NAMELIST` I/O require manual migration |
| 6 | Verification | Direct C/C++ compile-and-run tests and optional `gfortran` differential fixtures (`gfortran_milestone.f90`, `gfortran_arrays.f90`) | List-directed `PRINT *` spacing is marked approximate |

### Ada fidelity & scope limits

Supports core Ada 83/95 sequential programs: enums, range subtypes, records,
discriminated records, fixed-point (`delta`) types, 1D/2D arrays, array/record
aggregates, string slicing, `access`/`new`/`.all`, single-inheritance `tagged`
records, `pragma` directives, in-file `package`/`package body`, separate
`.ads`/`.adb` unit loading (via `AFT_ADA_PATH` then `.`), generic subprograms
(separate spec/body and instantiation), `exception`/`raise` handling
(`setjmp`/`longjmp`), `Ada.Text_IO` console and `File_Type` I/O (including
`Put(..., Width => N)`), and `delay`. Verified against **GNAT 14.2.0**.

Explicit scope limits:
- `task`/`accept`/`select` uses deterministic sequential lowering, not preemptive OS threads.
- Subprogram overloading is arity-based rather than full type-based resolution.
- `T'Class` dynamic dispatching is not implemented.
- Missing/unknown external `with` packages fail closed.

### Pascal fidelity matrix

This matrix covers the advanced-runtime gaps explicitly; "unsupported" means
translation stops with a source-positioned manual diagnostic, never a guessed
vendor ABI or runtime result.

| # | Area | Supported exactly in the verified profile | Unsupported-by-design boundary |
| ---: | --- | --- | --- |
| 1 | Units/projects | The project driver recognizes `uses` references for grouping ordinary translated components, and preserves explicit C/C++ link ordering where translation succeeds | Pascal units, unit interface/implementation visibility, symbol import, initialization/finalization ordering and cross-unit loading are not inferred; translation stops with a manual diagnostic |
| 2 | Sets | Explicit enum/subrange domains, including negative bounds; up to 4096 exact ordinal bits, literals, ranges, `in`, named assignment, and named-set union (`+`), difference (`-`), intersection (`*`), equality and inequality | Larger domains, computed/nested set expressions, and non-named operands require an explicit bounded temporary and are rejected |
| 3 | Records | Ordinary, nested (fixed & variant), and variant records (`case tag: T of ...`), field access, and single/multi-record `with a, b do` lvalues | Packing/alignment directives require explicit ABI metadata |
| 4 | Strings | Checked bounded ASCII/byte `char`, `string`, and `string[1..255]` assignments, plus `Str`, range-checked `Val`, `Delete`, and `Insert`; overflow terminates instead of truncating, and temporary C ownership is confined to the documented 255-byte helper buffers | `shortstring` length-prefix layout, managed ANSI ownership/reference counting, code pages, wide/UTF-16/Unicode ownership and code-unit semantics are rejected |
| 5 | Object/calls | Procedural routines and explicit fixed C-ABI declarations/prototypes; C++ uses `extern "C"` | Objects/classes, methods, constructors/destructors, properties, virtual dispatch, RTTI and vendor vtables are rejected |
| 6 | Exceptions | Ordinary `exit` and structured control flow | `try`/`finally`/`except`, `raise`, exception classes and unwinding are rejected; C/C++ exceptions are not substituted |
| 7 | Routine calls | Recursion, signature-checked `forward`, value/`var`, trailing default values, open addressable arrays, C `cdecl` externals and exact C prototypes | Duplicate routines and overloads, vararg/loader descriptions, `stdcall`/`register`/`pascal`, inline/assembly and missing ABI metadata are rejected |
| 8 | Temporary arrays | Fixed-array actuals for open arrays with generated bounds | `array of const`, variadic category payloads and open-array temporaries are rejected; no hidden loader/vararg ABI is generated |
| 9 | Directives/layout | `{$MODE DELPHI}`, `{$MODE OBJFPC}`, `{$H-}`, `{$R+}`, `{$I-}`/`{$I+}`, and variant records (`case tag: T of ...`) | Conditionals/defines, resources, mode-switch changes, `{$R-}` and packing/alignment directives are rejected |
| 10 | Native I/O | Checked scalar, string, and record typed-file and text open/read/write/seek/close/truncate, plus `{$I-}`/`{$I+}` `IOResult` tracking; truncate at the current host-stream position uses `_chsize_s` on Windows and `ftruncate` elsewhere | Native array typed-file codecs, vendor record padding/encoding, and Unicode filenames/text are rejected |
| 11 | Non-local control | Procedure/function scopes, recursion, enclosing `break`/`continue`, local labels/`goto`, checked `exit` | Lexical closure capture, closure environments and non-local jumps are rejected |
| 12 | Differential verification | Supported fixtures compile under Clang (Windows) and GCC (WSL), and compare with Free Pascal when `fpc` is installed | The differential profile is intentionally bounded and is not a whole-Pascal compatibility claim |

Runtime checks terminate with category text (`allocation`, `bounds`, `range`,
`set`, `string`, or `I/O`) and status 2 instead of executing undefined C
behavior or silently truncating a bounded translation buffer. The generated
code's source metadata marks emitted statements as supported; source that
crosses an unsupported boundary fails before emission with a
source-positioned manual diagnostic.

When Free Pascal (`fpc`) is installed, CMake optionally compares supported
set/range/record/case and routine/default-argument fixtures with AFT-generated
C. These differentials are not a promise of whole-dialect compatibility.

Diagnostics report duplicate declarations, undeclared items, basic type/array
errors, invalid call or jump targets, and unmatched control constructs where
the current AST can represent them. Translation fails rather than silently
accepting an unsupported construct. Metadata classifies emitted statements as
`supported`, `approximate`, or `manual`; manual entries identify rejected
semantics. Project dependency grouping recognizes explicit unit/include/COPY,
subroutine call and paragraph references used by represented files, but it is
not a replacement for language-standard linkers or preprocessors.

Generated code must still be compiled, tested against expected behavior, and
reviewed before production use.
