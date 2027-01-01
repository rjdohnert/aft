%global debug_package %{nil}

Name:           aft
Version:        1.0.0
Release:        1%{?dist}
Summary:        Source-to-source transpiler for Pascal, BASIC, FORTRAN, COBOL, Modula-2, and Ada

License:        MIT
Source0:        %{name}-%{version}.tar.gz

BuildRequires:  clang

%description
AFT is a source-to-source transpiler that translates Pascal, BASIC, FORTRAN,
COBOL, Modula-2, and Ada (83/95 profile) to portable C or C++. Includes the
aft-cli command-line tool and the terminal UI editor.

%prep
%setup -q

%build
CFLAGS="-std=c11 -O2 -Wall -Wextra -Werror -Isrc -Isrc/pascal -Isrc/basic -Isrc/fortran -Isrc/cobol -Isrc/modula2 -Isrc/ada -Isrc/tui_linux"
TRANSPILER_SRCS="src/transpiler_common.c \
  src/pascal/pascal_parse.c src/pascal/pascal_sema.c src/pascal/pascal_emit.c \
  src/basic/basic_parse.c src/basic/basic_sema.c src/basic/basic_expr.c src/basic/basic_emit.c \
  src/fortran/fortran_parse.c src/fortran/fortran_sema.c src/fortran/fortran_expr.c src/fortran/fortran_emit.c \
  src/cobol/cobol_parse.c src/cobol/cobol_preprocess.c src/cobol/cobol_sema.c src/cobol/cobol_emit_expr.c src/cobol/cobol_emit.c \
  src/modula2/modula2_transpile.c \
  src/ada/ada_transpile.c \
  src/aft_platform.c src/aft_config.c"
TUI_SRCS="src/tui_linux/aft_linux_editor.c src/tui_linux/aft_linux_project.c src/tui_linux/aft_linux_render.c src/tui_linux/aft_linux_input.c src/aft_editor_state.c"

clang $CFLAGS src/aft_cli.c $TRANSPILER_SRCS -lm -o aft-cli
clang $CFLAGS $TUI_SRCS $TRANSPILER_SRCS -lm -o aft

%install
install -D -m 0755 aft-cli %{buildroot}%{_bindir}/aft-cli
install -D -m 0755 aft %{buildroot}%{_bindir}/aft
install -D -m 0644 src/aft_transpiler.h %{buildroot}%{_includedir}/aft/aft_transpiler.h
install -D -m 0644 src/aft_config.h %{buildroot}%{_includedir}/aft/aft_config.h
install -D -m 0644 README.md %{buildroot}%{_docdir}/%{name}/README.md

%files
%{_bindir}/aft-cli
%{_bindir}/aft
%{_includedir}/aft/aft_transpiler.h
%{_includedir}/aft/aft_config.h
%{_docdir}/%{name}/README.md

%changelog
* Fri Jan 01 2027 AFT Maintainers - 1.0.0-1
- Release packaging with Pascal, BASIC, FORTRAN, COBOL, Modula-2, and Ada (83/95 profile)
