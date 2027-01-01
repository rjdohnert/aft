cmake_minimum_required(VERSION 3.16)
project(aft LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

option(AFT_ENABLE_SANITIZERS "Build AFT with address and undefined behavior sanitizers" OFF)
option(AFT_ENABLE_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)

function(aft_enable_sanitizers target)
    if(AFT_ENABLE_WARNINGS_AS_ERRORS)
        if(MSVC)
            target_compile_options(${target} PRIVATE /W4 /WX)
        elseif(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
            target_compile_options(${target} PRIVATE -Wall -Wextra -Werror)
        endif()
    endif()
    if(NOT AFT_ENABLE_SANITIZERS)
        return()
    endif()
    if(MSVC)
        target_compile_options(${target} PRIVATE /fsanitize=address)
        target_link_options(${target} PRIVATE /fsanitize=address)
    elseif(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
        target_compile_options(${target} PRIVATE
            -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(${target} PRIVATE
            -fsanitize=address,undefined -fno-omit-frame-pointer)
    endif()
endfunction()

add_library(aft_transpiler
    src/transpiler_common.c
    src/pascal/pascal_parse.c
    src/pascal/pascal_sema.c
    src/pascal/pascal_emit.c
    src/basic/basic_parse.c
    src/basic/basic_sema.c
    src/basic/basic_expr.c
    src/basic/basic_emit.c
    src/fortran/fortran_parse.c
    src/fortran/fortran_sema.c
    src/fortran/fortran_expr.c
    src/fortran/fortran_emit.c
    src/cobol/cobol_parse.c
    src/cobol/cobol_preprocess.c
    src/cobol/cobol_sema.c
    src/cobol/cobol_emit_expr.c
    src/cobol/cobol_emit.c
    src/modula2/modula2_transpile.c
    src/ada/ada_transpile.c
    src/aft_platform.c
    src/aft_config.c
)
target_include_directories(aft_transpiler PUBLIC
    src
    src/pascal
    src/basic
    src/fortran
    src/cobol
    src/modula2
    src/ada
    src/tui_linux
)
aft_enable_sanitizers(aft_transpiler)

add_executable(aft-cli src/aft_cli.c)
target_link_libraries(aft-cli PRIVATE aft_transpiler)
aft_enable_sanitizers(aft-cli)

if(WIN32)
    add_executable(aft
        src/aft.c
        src/aft_win_editor.c
        src/aft_win_render.c
        src/aft_win_input.c
        src/aft_win_file.c
        src/aft_win_project.c
    )
    target_link_libraries(aft PRIVATE aft_transpiler user32)
else()
    add_executable(aft
        src/tui_linux/aft_linux_editor.c
        src/tui_linux/aft_linux_project.c
        src/tui_linux/aft_linux_render.c
        src/tui_linux/aft_linux_input.c
        src/aft_editor_state.c
    )
    target_link_libraries(aft PRIVATE aft_transpiler)
endif()
aft_enable_sanitizers(aft)

enable_testing()
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/bin")
foreach(lang pascal basic fortran cobol modula2 ada)
    add_executable(aft-test-${lang}
        tests/test_${lang}.c
        tests/test_harness.c
    )
    target_include_directories(aft-test-${lang} PRIVATE tests)
    target_link_libraries(aft-test-${lang} PRIVATE aft_transpiler)
    aft_enable_sanitizers(aft-test-${lang})
    add_test(NAME ${lang} COMMAND aft-test-${lang})
    set_tests_properties(${lang} PROPERTIES
        WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
endforeach()

add_executable(aft-test-cli tests/test_cli_project.c)
aft_enable_sanitizers(aft-test-cli)
add_test(NAME cli COMMAND aft-test-cli $<TARGET_FILE:aft-cli>)
set_tests_properties(cli PROPERTIES
    WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")

add_executable(aft-test-safety tests/test_safety.c tests/test_harness.c)
target_include_directories(aft-test-safety PRIVATE tests)
target_link_libraries(aft-test-safety PRIVATE aft_transpiler)
aft_enable_sanitizers(aft-test-safety)
add_test(NAME safety COMMAND aft-test-safety)
set_tests_properties(safety PROPERTIES
    WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")

add_executable(aft-fuzz-parsers tests/fuzz_parsers.c)
target_link_libraries(aft-fuzz-parsers PRIVATE aft_transpiler)
aft_enable_sanitizers(aft-fuzz-parsers)
add_test(NAME fuzz-smoke COMMAND aft-fuzz-parsers)
set_tests_properties(fuzz-smoke PROPERTIES
    WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")

if(WIN32)
    find_program(AFT_DIFFERENTIAL_C_COMPILER NAMES clang)
    if(NOT AFT_DIFFERENTIAL_C_COMPILER)
        message(FATAL_ERROR "clang is required for differential tests on Windows")
    endif()
else()
    set(AFT_DIFFERENTIAL_C_COMPILER "${CMAKE_C_COMPILER}")
endif()

find_program(AFT_GNUCOBOL cobc)
if(AFT_GNUCOBOL)
    foreach(fixture gnucobol_decimal gnucobol_loops_strings)
        add_test(NAME cobol-${fixture}-differential
            COMMAND ${CMAKE_COMMAND}
                -DAFT_CLI=$<TARGET_FILE:aft-cli>
                -DCOBC=${AFT_GNUCOBOL}
                -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/${fixture}.cob
                -DCC=${AFT_DIFFERENTIAL_C_COMPILER}
                -DWORK=${CMAKE_CURRENT_BINARY_DIR}/${fixture}-differential
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/gnucobol_diff.cmake)
    endforeach()
endif()

find_program(AFT_FREEPASCAL fpc)
if(AFT_FREEPASCAL)
    foreach(fixture freepascal_milestone freepascal_routines freepascal_records_strings)
        add_test(NAME pascal-${fixture}-differential
            COMMAND ${CMAKE_COMMAND}
                -DAFT_CLI=$<TARGET_FILE:aft-cli>
                -DFPC=${AFT_FREEPASCAL}
                -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/${fixture}.pas
                -DCC=${AFT_DIFFERENTIAL_C_COMPILER}
                -DWORK=${CMAKE_CURRENT_BINARY_DIR}/${fixture}-differential
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/freepascal_diff.cmake)
    endforeach()
endif()

find_program(AFT_BASIC_COMPILER fbc)
if(AFT_BASIC_COMPILER)
    foreach(fixture basic_milestone basic_advanced basic_final basic_ranges_strings)
        add_test(NAME basic-${fixture}-differential
            COMMAND ${CMAKE_COMMAND}
                -DAFT_CLI=$<TARGET_FILE:aft-cli>
                -DBASIC_COMPILER=${AFT_BASIC_COMPILER}
                -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/${fixture}.bas
                -DCC=${CMAKE_C_COMPILER}
                -DWORK=${CMAKE_CURRENT_BINARY_DIR}/${fixture}-differential
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/basic_diff.cmake)
    endforeach()
endif()

find_program(AFT_GFORTRAN gfortran)
if(AFT_GFORTRAN)
    foreach(fixture gfortran_milestone gfortran_arrays)
        add_test(NAME fortran-${fixture}-differential
            COMMAND ${CMAKE_COMMAND}
                -DAFT_CLI=$<TARGET_FILE:aft-cli>
                -DGFORTRAN=${AFT_GFORTRAN}
                -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/${fixture}.f90
                -DCC=${AFT_DIFFERENTIAL_C_COMPILER}
                -DWORK=${CMAKE_CURRENT_BINARY_DIR}/${fixture}-differential
                -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/gfortran_diff.cmake)
    endforeach()
endif()

include(GNUInstallDirs)
install(TARGETS aft-cli aft aft_transpiler
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
)
install(FILES src/aft_transpiler.h src/aft_config.h
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/aft
)
