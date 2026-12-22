#include "correct/convolutional/neon.h"

#include <arm_neon.h>

#define ALWAYS_INLINE static inline __attribute__((always_inline))

// one mask per output bit and shift register state, 0xff if the bit is set and 0 otherwise
// the masks of an output bit are contiguous so that 16 states can be loaded at once
uint8_t *convolutional_neon_masks_create(const correct_convolutional *conv) {
    uint8_t *masks = malloc(conv->rate * conv->numstates);
    for (size_t j = 0; j < conv->rate; j++) {
        for (size_t state = 0; state < conv->numstates; state++) {
            masks[j * conv->numstates + state] = ((conv->table[state] >> j) & 1) ? 0xff : 0;
        }
    }
    return masks;
}

// calculate the distances of 16 states to the received set
// x XOR 0xff is 255 - x, and so XOR gives us |received - expected| for soft symbols, where
//   expected is either 0 or 255
// hard bits are 0 or 1. one is 1 in that case, which turns this into the hamming distance
ALWAYS_INLINE uint16x8x2_t state_distances(const uint8x16_t *received, uint8x16_t one,
                                           const uint8_t *masks, size_t numstates,
                                           unsigned int rate) {
    uint8x16_t dist0 = veorq_u8(received[0], vandq_u8(one, vld1q_u8(masks)));
    uint8x16_t dist1 = veorq_u8(received[1], vandq_u8(one, vld1q_u8(masks + numstates)));
    uint16x8x2_t sum;
    sum.val[0] = vaddl_u8(vget_low_u8(dist0), vget_low_u8(dist1));
    sum.val[1] = vaddl_high_u8(dist0, dist1);
    for (unsigned int j = 2; j < rate; j++) {
        uint8x16_t dist = veorq_u8(received[j], vandq_u8(one, vld1q_u8(masks + j * numstates)));
        sum.val[0] = vaddw_u8(sum.val[0], vget_low_u8(dist));
        sum.val[1] = vaddw_high_u8(sum.val[1], dist);
    }
    return sum;
}

// process one time slice. this is the same calculation as in convolutional_decode_inner
// rate is passed separately so that the compiler can unroll state_distances for constant rates
ALWAYS_INLINE void decode_set(const uint8x16_t *received, uint8x16_t one, const uint8_t *masks,
                              shift_register_t highbit, unsigned int rate,
                              const distance_t *read_errors, distance_t *write_errors,
                              uint8_t *history) {
    size_t numstates = (size_t)highbit << 1;
    shift_register_t highbase = highbit >> 1;
    for (shift_register_t low = 0, base = 0; low < highbit; low += 16, base += 8) {
        // states that differ only by their low order bit share a past error
        uint16x8_t low_past = vld1q_u16(read_errors + base);
        uint16x8_t high_past = vld1q_u16(read_errors + highbase + base);

        uint16x8x2_t low_error = state_distances(received, one, masks + low, numstates, rate);
        uint16x8x2_t high_error =
            state_distances(received, one, masks + highbit + low, numstates, rate);

        low_error.val[0] = vaddq_u16(low_error.val[0], vzip1q_u16(low_past, low_past));
        low_error.val[1] = vaddq_u16(low_error.val[1], vzip2q_u16(low_past, low_past));
        high_error.val[0] = vaddq_u16(high_error.val[0], vzip1q_u16(high_past, high_past));
        high_error.val[1] = vaddq_u16(high_error.val[1], vzip2q_u16(high_past, high_past));

        vst1q_u16(write_errors + low, vminq_u16(low_error.val[0], high_error.val[0]));
        vst1q_u16(write_errors + low + 8, vminq_u16(low_error.val[1], high_error.val[1]));

        // history is nonzero if the state with the high order bit set had the least error
        uint8x16_t hist0 = vreinterpretq_u8_u16(vcgtq_u16(low_error.val[0], high_error.val[0]));
        uint8x16_t hist1 = vreinterpretq_u8_u16(vcgtq_u16(low_error.val[1], high_error.val[1]));
        vst1q_u8(history + low, vuzp1q_u8(hist0, hist1));
    }
}

void convolutional_neon_decode_inner(correct_convolutional *conv, unsigned int sets,
                                     const uint8_t *soft) {
    shift_register_t highbit = 1 << (conv->order - 1);
    unsigned int rate = conv->rate;
    const uint8_t *masks = conv->neon_masks;
    uint8x16_t one = vdupq_n_u8(soft ? soft_max : 1);
    uint8x16_t received[CORRECT_MAX_RATE];

    for (unsigned int i = conv->order - 1; i < (sets - conv->order + 1); i++) {
        if (soft) {
            for (unsigned int j = 0; j < rate; j++) {
                received[j] = vdupq_n_u8(soft[i * rate + j]);
            }
        } else {
            unsigned int out = bit_reader_read(conv->bit_reader, rate);
            for (unsigned int j = 0; j < rate; j++) {
                received[j] = vdupq_n_u8((out >> j) & 1);
            }
        }

        const distance_t *read_errors = conv->errors->read_errors;
        distance_t *write_errors = conv->errors->write_errors;
        uint8_t *history = history_buffer_get_slice(conv->history_buffer);

        switch (rate) {
        case 2:
            decode_set(received, one, masks, highbit, 2, read_errors, write_errors, history);
            break;
        case 3:
            decode_set(received, one, masks, highbit, 3, read_errors, write_errors, history);
            break;
        default:
            decode_set(received, one, masks, highbit, rate, read_errors, write_errors, history);
            break;
        }

        history_buffer_process(conv->history_buffer, write_errors, conv->bit_writer);
        error_buffer_swap(conv->errors);
    }
}

shift_register_t distance_neon_search(const distance_t *distances, unsigned int num_states) {
    uint16x8_t least = vld1q_u16(distances);
    for (unsigned int state = 8; state < num_states; state += 8) {
        least = vminq_u16(least, vld1q_u16(distances + state));
    }
    distance_t leasterror = vminvq_u16(least);
    shift_register_t bestpath = 0;
    while (distances[bestpath] != leasterror) {
        bestpath++;
    }
    return bestpath;
}

void distance_neon_subtract(distance_t *distances, unsigned int num_states, distance_t value) {
    uint16x8_t values = vdupq_n_u16(value);
    for (unsigned int state = 0; state < num_states; state += 8) {
        vst1q_u16(distances + state, vsubq_u16(vld1q_u16(distances + state), values));
    }
}
