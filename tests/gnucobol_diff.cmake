if(NOT EXISTS "${AFT_CLI}" OR NOT EXISTS "${COBC}" OR NOT EXISTS "${SOURCE}")
    return()
endif()
file(MAKE_DIRECTORY "${WORK}")
set(work "${WORK}")
set(aft_source "${work}/gnucobol-aft.cpp")
set(aft_exe "${work}/gnucobol-aft-diff")
set(gnu_exe "${work}/gnucobol-native-diff")
execute_process(COMMAND "${AFT_CLI}" translate "${SOURCE}" --target cpp --output "${aft_source}"
    RESULT_VARIABLE aft_translate)
if(NOT aft_translate EQUAL 0)
    message(FATAL_ERROR "AFT translation failed for GnuCOBOL fixture")
endif()
execute_process(COMMAND "${CC}" "${aft_source}" -o "${aft_exe}"
    RESULT_VARIABLE aft_build)
execute_process(COMMAND "${COBC}" -x -o "${gnu_exe}" "${SOURCE}"
    RESULT_VARIABLE gnu_build)
if(NOT aft_build EQUAL 0 OR NOT gnu_build EQUAL 0)
    message(FATAL_ERROR "Differential fixture compilation failed")
endif()
execute_process(COMMAND "${aft_exe}" OUTPUT_VARIABLE aft_output
    RESULT_VARIABLE aft_run)
execute_process(COMMAND "${gnu_exe}" OUTPUT_VARIABLE gnu_output
    RESULT_VARIABLE gnu_run)
file(REMOVE "${aft_source}" "${aft_exe}" "${gnu_exe}" "${aft_exe}.exe" "${gnu_exe}.exe")
if(NOT aft_run EQUAL 0 OR NOT gnu_run EQUAL 0 OR NOT aft_output STREQUAL gnu_output)
    message(FATAL_ERROR "GnuCOBOL differential mismatch: AFT=[${aft_output}] GNU=[${gnu_output}]")
endif()
