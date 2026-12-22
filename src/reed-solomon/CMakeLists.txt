set(SRCFILES polynomial.c reed-solomon.c encode.c decode.c)
if(USE_NEON AND HAVE_NEON)
    # the tests compare the NEON version with this one
    add_library(correct-reed-solomon-portable OBJECT EXCLUDE_FROM_ALL ${SRCFILES})
    add_library(correct-reed-solomon OBJECT ${SRCFILES} neon.c)
    target_compile_definitions(correct-reed-solomon PRIVATE HAVE_NEON=1)
else()
    add_library(correct-reed-solomon OBJECT ${SRCFILES})
endif()
