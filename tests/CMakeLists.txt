include_directories("include")


add_executable(convolutional_test_runner EXCLUDE_FROM_ALL convolutional.c $<TARGET_OBJECTS:error_sim>)
target_link_libraries(convolutional_test_runner correct_static "${LIBM}")
set_target_properties(convolutional_test_runner PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests")
add_test(NAME convolutional_test WORKING_DIRECTORY "${CMAKE_BINARY_DIR}/tests" COMMAND convolutional_test_runner)
set(all_test_runners ${all_test_runners} convolutional_test_runner)

if(HAVE_SSE)
    add_executable(convolutional_sse_test_runner EXCLUDE_FROM_ALL convolutional-sse.c $<TARGET_OBJECTS:error_sim_sse>)
    target_link_libraries(convolutional_sse_test_runner correct_static "${LIBM}")
    set_target_properties(convolutional_sse_test_runner PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests")
    add_test(NAME convolutional_sse_test WORKING_DIRECTORY "${CMAKE_BINARY_DIR}/tests" COMMAND convolutional_sse_test_runner)
    set(all_test_runners ${all_test_runners} convolutional_sse_test_runner)
endif()

if(HAVE_LIBFEC)
    add_executable(convolutional_fec_test_runner EXCLUDE_FROM_ALL convolutional-fec.c $<TARGET_OBJECTS:error_sim_fec>)
    target_include_directories(convolutional_fec_test_runner PRIVATE "${FEC_INCLUDE_DIR}")
    target_link_libraries(convolutional_fec_test_runner correct_static "${FEC}" "${LIBM}")
    set_target_properties(convolutional_fec_test_runner PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests")
    add_test(NAME convolutional_fec_test WORKING_DIRECTORY "${CMAKE_BINARY_DIR}/tests" COMMAND convolutional_fec_test_runner)
    set(all_test_runners ${all_test_runners} convolutional_fec_test_runner)
endif()

add_executable(convolutional_shim_test_runner EXCLUDE_FROM_ALL convolutional-shim.c $<TARGET_OBJECTS:error_sim_shim>)
target_link_libraries(convolutional_shim_test_runner correct_static fec_shim_static "${LIBM}")
set_target_properties(convolutional_shim_test_runner PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests")
add_test(NAME convolutional_shim_test WORKING_DIRECTORY "${CMAKE_BINARY_DIR}/tests" COMMAND convolutional_shim_test_runner)
set(all_test_runners ${all_test_runners} convolutional_shim_test_runner)

add_executable(reed_solomon_test_runner EXCLUDE_FROM_ALL reed-solomon.c rs_tester.c)
target_link_libraries(reed_solomon_test_runner correct_static "${LIBM}")
set_target_properties(reed_solomon_test_runner PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests")
add_test(NAME reed_solomon_test WORKING_DIRECTORY "${CMAKE_BINARY_DIR}/tests" COMMAND reed_solomon_test_runner)
set(all_test_runners ${all_test_runners} reed_solomon_test_runner)

if(HAVE_LIBFEC)
    add_executable(reed_solomon_interop_test_runner EXCLUDE_FROM_ALL reed-solomon-fec-interop.c rs_tester.c rs_tester_fec.c)
    target_include_directories(reed_solomon_interop_test_runner PRIVATE "${FEC_INCLUDE_DIR}")
    target_link_libraries(reed_solomon_interop_test_runner correct_static "${FEC}" "${LIBM}")
    set_target_properties(reed_solomon_interop_test_runner PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests")
    add_test(NAME reed_solomon_interop_test WORKING_DIRECTORY "${CMAKE_BINARY_DIR}/tests" COMMAND reed_solomon_interop_test_runner)
    set(all_test_runners ${all_test_runners} reed_solomon_interop_test_runner)
endif()

add_executable(reed_solomon_shim_interop_test_runner EXCLUDE_FROM_ALL reed-solomon-shim-interop.c rs_tester.c rs_tester_fec_shim.c)
target_link_libraries(reed_solomon_shim_interop_test_runner correct_static fec_shim_static "${LIBM}")
set_target_properties(reed_solomon_shim_interop_test_runner PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests")
add_test(NAME reed_solomon_shim_interop_test WORKING_DIRECTORY "${CMAKE_BINARY_DIR}/tests" COMMAND reed_solomon_shim_interop_test_runner)
set(all_test_runners ${all_test_runners} reed_solomon_shim_interop_test_runner)

add_executable(edge_cases_test_runner EXCLUDE_FROM_ALL edge-cases.c)
target_link_libraries(edge_cases_test_runner correct_static "${LIBM}")
set_target_properties(edge_cases_test_runner PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests")
add_test(NAME edge_cases_test WORKING_DIRECTORY "${CMAKE_BINARY_DIR}/tests" COMMAND edge_cases_test_runner)
set(all_test_runners ${all_test_runners} edge_cases_test_runner)

add_executable(edge_cases_shim_test_runner EXCLUDE_FROM_ALL edge-cases-shim.c)
target_link_libraries(edge_cases_shim_test_runner correct_static fec_shim_static "${LIBM}")
set_target_properties(edge_cases_shim_test_runner PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests")
add_test(NAME edge_cases_shim_test WORKING_DIRECTORY "${CMAKE_BINARY_DIR}/tests" COMMAND edge_cases_shim_test_runner)
set(all_test_runners ${all_test_runners} edge_cases_shim_test_runner)

if(USE_NEON AND HAVE_NEON)
    # run the same inputs through the NEON and the portable version and compare the results
    add_executable(simd_digest EXCLUDE_FROM_ALL simd-digest.c)
    target_link_libraries(simd_digest correct_static)
    add_executable(simd_digest_portable EXCLUDE_FROM_ALL simd-digest.c
                   $<TARGET_OBJECTS:correct-reed-solomon-portable>
                   $<TARGET_OBJECTS:correct-convolutional-portable>)
    set_target_properties(simd_digest simd_digest_portable
                          PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests")
    foreach(part convolutional reed-solomon)
        add_test(NAME neon_${part}_test
                 COMMAND ${CMAKE_COMMAND} -DPART=${part} -DACTUAL=$<TARGET_FILE:simd_digest>
                         -DEXPECTED=$<TARGET_FILE:simd_digest_portable>
                         -P "${CMAKE_CURRENT_SOURCE_DIR}/compare-digests.cmake")
    endforeach()
    set(all_test_runners ${all_test_runners} simd_digest simd_digest_portable)
endif()

add_custom_target(test_runners DEPENDS ${all_test_runners})
add_custom_target(check COMMAND ${CMAKE_CTEST_COMMAND} DEPENDS test_runners)
