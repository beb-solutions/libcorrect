#include "correct/reed-solomon/neon.h"
#include "correct/reed-solomon/field.h"
#include "correct/reed-solomon/polynomial.h"

#include <arm_neon.h>

#define ALWAYS_INLINE static inline __attribute__((always_inline))

// multiplication by a constant is linear, so c * x = c * (low nibble of x) + c * (high nibble of x)
// each of the two products has only 16 possible values, which fit into one table lookup
#define PRODUCTS_LEN 32

static void build_products(field_t field, field_element_t c, uint8_t *products) {
    for (unsigned int i = 0; i < 16; i++) {
        products[i] = field_mul(field, c, i);
        products[16 + i] = field_mul(field, c, i << 4);
    }
}

ALWAYS_INLINE uint8x16_t mul_products(uint8x16_t x, uint8x16_t low, uint8x16_t high) {
    return veorq_u8(vqtbl1q_u8(low, vandq_u8(x, vdupq_n_u8(0x0f))),
                    vqtbl1q_u8(high, vshrq_n_u8(x, 4)));
}

struct reed_solomon_neon {
    // generator multiplied by every element, without the leading coefficient, highest order first
    // each of the 256 rows is padded with 0s to a multiple of 16 bytes
    uint8_t *generator_products;
    size_t generator_stride;

    // the rest is only available once decoding has been initialized

    // nibble products of every element
    uint8_t *products;
    // nibble products of the 16th power of every generator root
    uint8_t *root_products;
    // powers 0 to 15 of every generator root
    uint8_t *root_powers;
    // powers of every element. row i has the ith power of all 256 elements
    uint8_t *element_powers;
    // remainders of i * x^8 modulo the primitive polynomial
    uint8_t reduction[256];
};

void reed_solomon_neon_encoder_create(correct_reed_solomon *rs) {
    struct reed_solomon_neon *neon = calloc(1, sizeof(struct reed_solomon_neon));
    neon->generator_stride = (rs->min_distance + 15) / 16 * 16;
    neon->generator_products = calloc(256, neon->generator_stride);
    for (unsigned int i = 0; i < 256; i++) {
        uint8_t *row = neon->generator_products + i * neon->generator_stride;
        for (unsigned int j = 0; j < rs->min_distance; j++) {
            row[j] = field_mul(rs->field, i, rs->generator.coeff[rs->min_distance - (j + 1)]);
        }
    }
    rs->neon = neon;
}

void reed_solomon_neon_decoder_create(correct_reed_solomon *rs) {
    struct reed_solomon_neon *neon = rs->neon;

    neon->products = malloc(256 * PRODUCTS_LEN);
    for (unsigned int i = 0; i < 256; i++) {
        build_products(rs->field, i, neon->products + i * PRODUCTS_LEN);
        neon->reduction[i] = field_mul(rs->field, i, rs->field.exp[8]);
    }

    neon->root_products = malloc(rs->min_distance * PRODUCTS_LEN);
    neon->root_powers = malloc(rs->min_distance * 16);
    for (unsigned int i = 0; i < rs->min_distance; i++) {
        field_element_t power = 1;
        for (unsigned int j = 0; j < 16; j++) {
            neon->root_powers[i * 16 + j] = power;
            power = field_mul(rs->field, power, rs->generator_roots[i]);
        }
        build_products(rs->field, power, neon->root_products + i * PRODUCTS_LEN);
    }

    neon->element_powers = malloc((rs->min_distance + 1) * 256);
    for (unsigned int i = 0; i < 256; i++) {
        field_element_t power = 1;
        for (unsigned int j = 0; j <= rs->min_distance; j++) {
            neon->element_powers[j * 256 + i] = power;
            power = field_mul(rs->field, power, i);
        }
    }
}

void reed_solomon_neon_destroy(correct_reed_solomon *rs) {
    free(rs->neon->generator_products);
    free(rs->neon->products);
    free(rs->neon->root_products);
    free(rs->neon->root_powers);
    free(rs->neon->element_powers);
    free(rs->neon);
}

void reed_solomon_neon_remainder(const correct_reed_solomon *rs, const uint8_t *msg,
                                 size_t msg_length, uint8_t *remainder) {
    // long division by the generator, one message byte at a time. the leading coefficient of the
    //   generator is 1, so the byte which leaves the remainder is the next coefficient of the
    //   quotient, and the table already has the generator multiplied by it
    const uint8_t *products = rs->neon->generator_products;
    size_t stride = rs->neon->generator_stride;
    const uint8x16_t zero = vdupq_n_u8(0);
    // one group more than needed, since the general case reads one byte past the last group
    uint8_t rem[256 + 16] = {0};

    if (stride == 16) {
        uint8x16_t rem0 = zero;
        for (size_t i = 0; i < msg_length; i++) {
            uint8_t quotient = msg[i] ^ vgetq_lane_u8(rem0, 0);
            const uint8_t *row = products + quotient * stride;
            rem0 = veorq_u8(vextq_u8(rem0, zero, 1), vld1q_u8(row));
        }
        vst1q_u8(rem, rem0);
    } else if (stride == 32) {
        uint8x16_t rem0 = zero;
        uint8x16_t rem1 = zero;
        for (size_t i = 0; i < msg_length; i++) {
            uint8_t quotient = msg[i] ^ vgetq_lane_u8(rem0, 0);
            const uint8_t *row = products + quotient * stride;
            rem0 = veorq_u8(vextq_u8(rem0, rem1, 1), vld1q_u8(row));
            rem1 = veorq_u8(vextq_u8(rem1, zero, 1), vld1q_u8(row + 16));
        }
        vst1q_u8(rem, rem0);
        vst1q_u8(rem + 16, rem1);
    } else {
        for (size_t i = 0; i < msg_length; i++) {
            uint8_t quotient = msg[i] ^ rem[0];
            const uint8_t *row = products + quotient * stride;
            for (size_t j = 0; j < stride; j += 16) {
                vst1q_u8(rem + j, veorq_u8(vld1q_u8(rem + j + 1), vld1q_u8(row + j)));
            }
        }
    }

    memcpy(remainder, rem, rs->min_distance);
}

bool reed_solomon_neon_find_syndromes(correct_reed_solomon *rs, size_t encoded_length) {
    // Horner's method on 16 interleaved polynomials. each lane holds every 16th coefficient, so
    //   that all lanes are multiplied by the same constant, the 16th power of the root
    const struct reed_solomon_neon *neon = rs->neon;
    const uint8_t *coeff = rs->received_polynomial.coeff;
    size_t last_group = (encoded_length - 1) / 16;
    field_element_t any = 0;

    // evaluate 4 roots at once so that we don't have to wait for the result of each step
    for (size_t i = 0; i < rs->min_distance; i += 4) {
        size_t num_roots = (rs->min_distance - i < 4) ? rs->min_distance - i : 4;
        uint8x16_t sum[4], low[4], high[4];
        for (size_t k = 0; k < 4; k++) {
            // fill unused places with the first root
            const uint8_t *products =
                neon->root_products + (i + ((k < num_roots) ? k : 0)) * PRODUCTS_LEN;
            low[k] = vld1q_u8(products);
            high[k] = vld1q_u8(products + 16);
            sum[k] = vld1q_u8(coeff + last_group * 16);
        }
        for (size_t group = last_group; group > 0; group--) {
            uint8x16_t next = vld1q_u8(coeff + (group - 1) * 16);
            sum[0] = veorq_u8(mul_products(sum[0], low[0], high[0]), next);
            sum[1] = veorq_u8(mul_products(sum[1], low[1], high[1]), next);
            sum[2] = veorq_u8(mul_products(sum[2], low[2], high[2]), next);
            sum[3] = veorq_u8(mul_products(sum[3], low[3], high[3]), next);
        }

        for (size_t k = 0; k < num_roots; k++) {
            // multiply the lanes by powers 0 to 15 of the root and add them up. these are carryless
            //   products of up to 15 bits, and it's enough to reduce their sum
            poly8x16_t lanes = vreinterpretq_p8_u8(sum[k]);
            poly8x16_t powers = vreinterpretq_p8_u8(vld1q_u8(neon->root_powers + (i + k) * 16));
            uint64x2_t wide = veorq_u64(
                vreinterpretq_u64_p16(vmull_p8(vget_low_p8(lanes), vget_low_p8(powers))),
                vreinterpretq_u64_p16(vmull_high_p8(lanes, powers)));
            uint64_t folded = vgetq_lane_u64(wide, 0) ^ vgetq_lane_u64(wide, 1);
            folded ^= folded >> 32;
            folded ^= folded >> 16;
            field_element_t syndrome =
                (field_element_t)(folded & 0xff) ^ neon->reduction[(folded >> 8) & 0xff];
            rs->syndromes[i + k] = syndrome;
            any |= syndrome;
        }
    }
    return any == 0;
}

bool reed_solomon_neon_factorize_error_locator(correct_reed_solomon *rs, unsigned int num_skip) {
    // same search as in reed_solomon_factorize_error_locator, but for 16 elements at once
    const struct reed_solomon_neon *neon = rs->neon;
    polynomial_t locator = rs->error_locator;
    unsigned int root = num_skip;
    memset(rs->error_roots + num_skip, 0, locator.order * sizeof(field_element_t));
    for (unsigned int i = 0; i < 256; i += 16) {
        uint8x16_t sum = vdupq_n_u8(locator.coeff[0]);
        for (unsigned int j = 1; j <= locator.order; j++) {
            const uint8_t *products = neon->products + locator.coeff[j] * PRODUCTS_LEN;
            uint8x16_t powers = vld1q_u8(neon->element_powers + j * 256 + i);
            sum = veorq_u8(sum, mul_products(powers, vld1q_u8(products), vld1q_u8(products + 16)));
        }
        // narrow the comparison to 4 bits per element
        uint16x8_t is_root = vreinterpretq_u16_u8(vceqzq_u8(sum));
        uint64_t found = vget_lane_u64(vreinterpret_u64_u8(vshrn_n_u16(is_root, 4)), 0);
        while (found) {
            unsigned int lane = __builtin_ctzll(found) / 4;
            found &= ~(UINT64_C(0xf) << (4 * lane));
            if (root == locator.order + num_skip) {
                // a polynomial can't have more roots than its order
                return false;
            }
            rs->error_roots[root] = (field_element_t)(i + lane);
            root++;
        }
    }
    return root == locator.order + num_skip;
}
