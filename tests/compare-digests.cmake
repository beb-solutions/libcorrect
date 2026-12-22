# run ACTUAL and EXPECTED with the argument PART and fail unless they print the same
foreach(runner ACTUAL EXPECTED)
    execute_process(COMMAND "${${runner}}" "${PART}" OUTPUT_VARIABLE ${runner}_OUTPUT
                    RESULT_VARIABLE result)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "${${runner}} failed: ${result}")
    endif()
endforeach()
if(ACTUAL_OUTPUT STREQUAL "")
    message(FATAL_ERROR "no output")
endif()
if(NOT ACTUAL_OUTPUT STREQUAL EXPECTED_OUTPUT)
    message(FATAL_ERROR "results differ\nactual:\n${ACTUAL_OUTPUT}\nexpected:\n${EXPECTED_OUTPUT}")
endif()
