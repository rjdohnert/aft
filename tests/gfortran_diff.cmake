if(NOT EXISTS "${AFT_CLI}" OR NOT EXISTS "${GFORTRAN}" OR NOT EXISTS "${SOURCE}")
    return()
endif()
file(MAKE_DIRECTORY "${WORK}")
set(aft_source "${WORK}/gfortran-aft.c")
set(aft_exe "${WORK}/gfortran-aft-diff")
set(gf_exe "${WORK}/gfortran-native-diff")
execute_process(COMMAND "${AFT_CLI}" translate "${SOURCE}" --target c
    --output "${aft_source}" RESULT_VARIABLE aft_translate)
if(NOT aft_translate EQUAL 0)
    message(FATAL_ERROR "AFT translation failed for gfortran fixture")
endif()
if(WIN32)
    execute_process(COMMAND "${CC}" "${aft_source}" -o "${aft_exe}"
        RESULT_VARIABLE aft_build)
else()
    execute_process(COMMAND "${CC}" "${aft_source}" -o "${aft_exe}" -lm
        RESULT_VARIABLE aft_build)
endif()
execute_process(COMMAND "${GFORTRAN}" -o "${gf_exe}" "${SOURCE}"
    RESULT_VARIABLE gf_build)
if(NOT aft_build EQUAL 0 OR NOT gf_build EQUAL 0)
    message(FATAL_ERROR "gfortran differential fixture compilation failed")
endif()
execute_process(COMMAND "${aft_exe}" OUTPUT_VARIABLE aft_output
    RESULT_VARIABLE aft_run)
execute_process(COMMAND "${gf_exe}" OUTPUT_VARIABLE gf_output
    RESULT_VARIABLE gf_run)
file(REMOVE "${aft_source}" "${aft_exe}" "${gf_exe}"
    "${aft_exe}.exe" "${gf_exe}.exe")
if(NOT aft_run EQUAL 0 OR NOT gf_run EQUAL 0 OR
   NOT aft_output STREQUAL gf_output)
    message(FATAL_ERROR
        "gfortran differential mismatch: AFT=[${aft_output}] GFORTRAN=[${gf_output}]")
endif()
