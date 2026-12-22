#ifndef CORRECT_REED_SOLOMON_NEON
#define CORRECT_REED_SOLOMON_NEON
#include "correct/reed-solomon.h"

// NEON versions of the most expensive steps, only available if HAVE_NEON is defined
// they yield exactly the same results as the portable versions

// find_syndromes loads the received polynomial in groups of 16 coefficients
#define CORRECT_RS_NEON_PADDING 16

void reed_solomon_neon_encoder_create(correct_reed_solomon *rs);
void reed_solomon_neon_decoder_create(correct_reed_solomon *rs);
void reed_solomon_neon_destroy(correct_reed_solomon *rs);

// calculates the parity bytes of msg, highest order first
void reed_solomon_neon_remainder(const correct_reed_solomon *rs, const uint8_t *msg,
                                 size_t msg_length, uint8_t *remainder);
bool reed_solomon_neon_find_syndromes(correct_reed_solomon *rs, size_t encoded_length);
bool reed_solomon_neon_factorize_error_locator(correct_reed_solomon *rs, unsigned int num_skip);
#endif
