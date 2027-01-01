if(NOT EXISTS "${AFT_CLI}" OR NOT EXISTS "${FPC}" OR NOT EXISTS "${SOURCE}")
    return()
endif()
file(MAKE_DIRECTORY "${WORK}")
set(aft_source "${WORK}/freepascal-aft.c")
set(aft_exe "${WORK}/freepascal-aft-diff")
set(fpc_exe "${WORK}/freepascal-native-diff")
execute_process(COMMAND "${AFT_CLI}" translate "${SOURCE}" --target c
    --output "${aft_source}" WORKING_DIRECTORY "${WORK}"
    RESULT_VARIABLE aft_translate)
if(NOT aft_translate EQUAL 0)
    message(FATAL_ERROR "AFT translation failed for Free Pascal fixture")
endif()
execute_process(COMMAND "${CC}" "${aft_source}" -o "${aft_exe}"
    WORKING_DIRECTORY "${WORK}"
    RESULT_VARIABLE aft_build)
execute_process(COMMAND "${FPC}" "-ofreepascal-native-diff" "${SOURCE}"
    WORKING_DIRECTORY "${WORK}"
    RESULT_VARIABLE fpc_build)
if(NOT aft_build EQUAL 0 OR NOT fpc_build EQUAL 0)
    message(FATAL_ERROR "Free Pascal differential fixture compilation failed")
endif()
execute_process(COMMAND "${aft_exe}" OUTPUT_VARIABLE aft_output
    WORKING_DIRECTORY "${WORK}" RESULT_VARIABLE aft_run)
execute_process(COMMAND "${fpc_exe}" OUTPUT_VARIABLE fpc_output
    WORKING_DIRECTORY "${WORK}" RESULT_VARIABLE fpc_run)
file(REMOVE "${aft_source}" "${aft_exe}" "${fpc_exe}"
    "${aft_exe}.exe" "${fpc_exe}.exe")
if(NOT aft_run EQUAL 0 OR NOT fpc_run EQUAL 0 OR
   NOT aft_output STREQUAL fpc_output)
    message(FATAL_ERROR
        "Free Pascal differential mismatch: AFT=[${aft_output}] FPC=[${fpc_output}]")
endif()
