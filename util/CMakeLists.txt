add_library(error_sim OBJECT error-sim.c)

add_library(error_sim_shim OBJECT error-sim.c error-sim-shim.c)

if(HAVE_LIBFEC)
    add_library(error_sim_fec OBJECT error-sim.c error-sim-fec.c)
    target_include_directories(error_sim_fec PRIVATE "${FEC_INCLUDE_DIR}")
endif()

if(HAVE_SSE)
    add_library(error_sim_sse OBJECT error-sim.c error-sim-sse.c)
endif()
