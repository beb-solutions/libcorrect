#ifndef CORRECT_CONVOLUTIONAL_NEON
#define CORRECT_CONVOLUTIONAL_NEON
#include "correct/convolutional/convolutional.h"

// NEON versions of the decoder's inner loops, only available if HAVE_NEON is defined
// they yield exactly the same results as the portable versions

// the decoder works on groups of 16 states
#define CORRECT_MIN_ORDER_NEON 5

uint8_t *convolutional_neon_masks_create(const correct_convolutional *conv);
void convolutional_neon_decode_inner(correct_convolutional *conv, unsigned int sets,
                                     const uint8_t *soft);

// num_states must be a multiple of 8
shift_register_t distance_neon_search(const distance_t *distances, unsigned int num_states);
void distance_neon_subtract(distance_t *distances, unsigned int num_states, distance_t value);
#endif
