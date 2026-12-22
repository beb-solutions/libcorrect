if(NOT MSVC)
    add_executable(benchmark EXCLUDE_FROM_ALL benchmark.c)
    target_link_libraries(benchmark correct_static)
    set_target_properties(benchmark PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/benchmarks")
    if(USE_NEON AND HAVE_NEON)
        add_executable(benchmark_portable EXCLUDE_FROM_ALL benchmark.c
                       $<TARGET_OBJECTS:correct-reed-solomon-portable>
                       $<TARGET_OBJECTS:correct-convolutional-portable>)
        set_target_properties(benchmark_portable PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/benchmarks")
    endif()
endif()
