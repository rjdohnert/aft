if(NOT EXISTS "${AFT_CLI}" OR NOT EXISTS "${BASIC_COMPILER}" OR
   NOT EXISTS "${SOURCE}")
    return()
endif()
file(MAKE_DIRECTORY "${WORK}")
set(aft_source "${WORK}/basic-aft.c")
set(aft_exe "${WORK}/basic-aft")
set(native_exe "${WORK}/basic-native")
execute_process(COMMAND "${AFT_CLI}" translate "${SOURCE}" --target c
    --output "${aft_source}" RESULT_VARIABLE aft_translate)
if(NOT aft_translate EQUAL 0)
    message(FATAL_ERROR "AFT translation failed for BASIC fixture")
endif()
if(WIN32)
    execute_process(COMMAND "${CC}" "${aft_source}" -o "${aft_exe}"
        RESULT_VARIABLE aft_build)
else()
    execute_process(COMMAND "${CC}" "${aft_source}" -o "${aft_exe}" -lm
        RESULT_VARIABLE aft_build)
endif()
execute_process(COMMAND "${BASIC_COMPILER}" "${SOURCE}" -x "${native_exe}"
    RESULT_VARIABLE basic_build)
if(NOT aft_build EQUAL 0 OR NOT basic_build EQUAL 0)
    message(FATAL_ERROR "BASIC differential fixture compilation failed")
endif()
execute_process(COMMAND "${aft_exe}" OUTPUT_VARIABLE aft_output
    WORKING_DIRECTORY "${WORK}" RESULT_VARIABLE aft_run)
execute_process(COMMAND "${native_exe}" OUTPUT_VARIABLE native_output
    WORKING_DIRECTORY "${WORK}" RESULT_VARIABLE native_run)
file(REMOVE "${aft_source}" "${aft_exe}" "${aft_exe}.exe"
    "${native_exe}" "${native_exe}.exe" "${WORK}/basic-milestone.txt")
if(NOT aft_run EQUAL 0 OR NOT native_run EQUAL 0 OR
   NOT aft_output STREQUAL native_output)
    message(FATAL_ERROR
        "BASIC differential mismatch: AFT=[${aft_output}] native=[${native_output}]")
endif()
