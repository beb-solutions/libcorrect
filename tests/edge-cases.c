// deterministic tests for malformed, truncated and uncorrectable input
// the randomized runners only cover input which can be decoded

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "correct.h"
#ifdef HAVE_SSE
#include "correct-sse.h"
#endif
#include "correct/reed-solomon.h"
#include "correct/reed-solomon/field.h"

static int failures = 0;

#define CHECK(cond, ...)                              \
    do {                                              \
        if (!(cond)) {                                \
            failures++;                               \
            printf("%s:%d FAILED: ", __FILE__, __LINE__); \
            printf(__VA_ARGS__);                      \
            printf("\n");                             \
        }                                             \
    } while (0)

static correct_reed_solomon *rs_create(size_t num_roots) {
    return correct_reed_solomon_create(correct_rs_primitive_polynomial_ccsds, 1, 1, num_roots);
}

// build a block whose syndromes are all 0 except for the last one, which is 1
// Berlekamp-Massey answers this with a locator of order num_roots
static void test_rs_full_order_locator(size_t num_roots) {
    correct_reed_solomon *smaller = rs_create(num_roots - 1);
    correct_reed_solomon *rs = rs_create(num_roots);
    uint8_t msg[20], block[255], out[255];
    for (size_t i = 0; i < sizeof(msg); i++) {
        msg[i] = (uint8_t)(i * 7 + 1);
    }

    // every codeword of the smaller code has num_roots - 1 zero syndromes
    correct_reed_solomon_encode(smaller, msg, sizeof(msg), block);
    size_t block_len = sizeof(msg) + num_roots - 1;
    correct_reed_solomon_decode(rs, block, block_len, out);
    uint8_t last = rs->syndromes[num_roots - 1];
    CHECK(last != 0, "roots=%zu: could not build the test block", num_roots);
    for (size_t i = 0; i < block_len; i++) {
        block[i] = field_div(rs->field, block[i], last);
    }

    ssize_t res = correct_reed_solomon_decode(rs, block, block_len, out);
    CHECK(res == -1, "roots=%zu: returned %zd", num_roots, res);

    correct_reed_solomon_destroy(smaller);
    correct_reed_solomon_destroy(rs);
}

// corrupt more bytes of a shortened block than can be corrected. whenever decoding claims success
//   without returning the message, it must at least have found a different valid codeword
static void test_rs_shortened_uncorrectable(size_t msg_len, size_t num_roots, size_t num_erasures) {
    correct_reed_solomon *rs = rs_create(num_roots);
    uint8_t msg[255], block[255], out[255], check[255], erasures[255];
    size_t block_len = msg_len + num_roots;
    size_t num_errors = (num_roots - num_erasures) / 2 + 1;
    size_t invalid = 0;

    for (size_t iter = 0; iter < 20000; iter++) {
        for (size_t i = 0; i < msg_len; i++) {
            msg[i] = (uint8_t)rand();
        }
        correct_reed_solomon_encode(rs, msg, msg_len, block);
        size_t start = (size_t)rand();
        for (size_t i = 0; i < num_erasures + num_errors; i++) {
            size_t index = (start + i) % block_len;
            block[index] ^= (uint8_t)(1 + rand() % 255);
            if (i < num_erasures) {
                erasures[i] = (uint8_t)index;
            }
        }

        ssize_t res = correct_reed_solomon_decode_with_erasures(rs, block, block_len, erasures,
                                                                num_erasures, out);
        if (res < 0) {
            continue;
        }
        // compare the received block to the codeword of the decoded message
        correct_reed_solomon_encode(rs, out, msg_len, check);
        size_t changed = 0;
        for (size_t i = 0; i < block_len; i++) {
            bool erased = false;
            for (size_t j = 0; j < num_erasures; j++) {
                erased = erased || erasures[j] == i;
            }
            changed += !erased && check[i] != block[i];
        }
        invalid += (size_t)res != msg_len || 2 * changed > num_roots - num_erasures;
    }
    CHECK(invalid == 0, "msg_len=%zu roots=%zu erasures=%zu: %zu bad blocks reported as decoded",
          msg_len, num_roots, num_erasures, invalid);
    correct_reed_solomon_destroy(rs);
}

static void test_rs_truncated(void) {
    correct_reed_solomon *rs = rs_create(32);
    uint8_t block[32] = {1}, out[255], erasures[] = {0};
    for (size_t len = 0; len < 32; len++) {
        ssize_t res = correct_reed_solomon_decode(rs, block, len, out);
        CHECK(res == -1, "length %zu: returned %zd", len, res);
        res = correct_reed_solomon_decode_with_erasures(rs, block, len, erasures, 1, out);
        CHECK(res == -1, "length %zu with erasure: returned %zd", len, res);
    }
    correct_reed_solomon_destroy(rs);
}

static void test_rs_erasure_locations(void) {
    correct_reed_solomon *rs = rs_create(8);
    uint8_t msg[50], block[58], out[50];
    for (size_t i = 0; i < sizeof(msg); i++) {
        msg[i] = (uint8_t)(i * 3);
    }
    correct_reed_solomon_encode(rs, msg, sizeof(msg), block);
    block[5] ^= 9;
    block[20] ^= 0x80;

    uint8_t repeated[] = {5, 5, 20, 5};
    ssize_t res = correct_reed_solomon_decode_with_erasures(rs, block, sizeof(block), repeated,
                                                            sizeof(repeated), out);
    CHECK(res == sizeof(msg) && memcmp(msg, out, sizeof(msg)) == 0,
          "repeated erasure: returned %zd", res);

    uint8_t outside[] = {5, 58};
    res = correct_reed_solomon_decode_with_erasures(rs, block, sizeof(block), outside,
                                                    sizeof(outside), out);
    CHECK(res == -1, "erasure outside of the block: returned %zd", res);
    correct_reed_solomon_destroy(rs);
}

static void test_rs_encode_length(void) {
    correct_reed_solomon *rs = rs_create(8);
    uint8_t msg[247] = {0}, block[255];
    size_t lengths[] = {0, 20, 247};
    for (size_t i = 0; i < sizeof(lengths) / sizeof(lengths[0]); i++) {
        ssize_t res = correct_reed_solomon_encode(rs, msg, lengths[i], block);
        CHECK(res == (ssize_t)lengths[i] + 8, "msg_length %zu: returned %zd", lengths[i], res);
    }
    correct_reed_solomon_destroy(rs);
}

static void test_rs_parameters(void) {
    CHECK(!rs_create(0), "0 roots accepted");
    CHECK(!rs_create(255), "255 roots accepted");
    size_t valid[] = {1, 254};
    for (size_t i = 0; i < 2; i++) {
        correct_reed_solomon *rs = rs_create(valid[i]);
        CHECK(rs, "%zu roots rejected", valid[i]);
        if (rs) {
            correct_reed_solomon_destroy(rs);
        }
    }
}

// first and last coefficient are set, the others are arbitrary. the first two polynomials must not
//   share a factor, otherwise even a perfectly received message has no unique decoding
static void fill_poly(correct_convolutional_polynomial_t *poly, size_t rate, size_t order) {
    static const uint16_t bits[] = {0x5b5a, 0x180e, 0x6f36, 0x3a9c, 0x71e6, 0x1d74, 0x4eb8, 0x65ca};
    for (size_t i = 0; i < rate; i++) {
        unsigned int high = 1u << (order - 1);
        poly[i] = (uint16_t)(high | 1 | (bits[i % 8] & (high - 1)));
    }
}

static void test_conv_parameters(void) {
    correct_convolutional_polynomial_t poly[16];
    for (size_t rate = 0; rate <= 16; rate++) {
        for (size_t order = 0; order <= 40; order++) {
            fill_poly(poly, rate, (order < 1 || order > 16) ? 16 : order);
            bool expected = rate >= 2 && rate <= 8 && order >= 4 && order <= 16;
            correct_convolutional *conv = correct_convolutional_create(rate, order, poly);
            CHECK(!!conv == expected, "rate %zu order %zu: created=%d", rate, order, !!conv);
            if (conv) {
                correct_convolutional_destroy(conv);
            }
#ifdef HAVE_SSE
            correct_convolutional_sse *sse = correct_convolutional_sse_create(rate, order, poly);
            expected = expected && order >= 6;
            CHECK(!!sse == expected, "sse rate %zu order %zu: created=%d", rate, order, !!sse);
            if (sse) {
                correct_convolutional_sse_destroy(sse);
            }
#endif
        }
    }
}

static unsigned int read_bit(const uint8_t *bytes, size_t index) {
    return (bytes[index / 8] >> (7 - index % 8)) & 1;
}

// compare the encoder to a straightforward implementation, bit by bit
static void test_conv_encode(size_t rate, size_t order) {
    correct_convolutional_polynomial_t poly[8];
    fill_poly(poly, rate, order);
    correct_convolutional *conv = correct_convolutional_create(rate, order, poly);
    uint8_t msg[] = {0x5a, 0x01, 0xff}, encoded[256];
    size_t msg_bits = 8 * sizeof(msg);
    size_t encoded_bits = correct_convolutional_encode(conv, msg, sizeof(msg), encoded);

    size_t wrong = 0;
    unsigned int state = 0;
    for (size_t i = 0; i * rate < encoded_bits; i++) {
        state = (state << 1) | (i < msg_bits ? read_bit(msg, i) : 0);
        for (size_t j = 0; j < rate; j++) {
            unsigned int expected = 0;
            for (size_t k = 0; k < order; k++) {
                expected ^= ((state & poly[j]) >> k) & 1;
            }
            wrong += read_bit(encoded, i * rate + j) != expected;
        }
    }
    CHECK(wrong == 0, "rate %zu order %zu: %zu bits encoded wrong", rate, order, wrong);
    correct_convolutional_destroy(conv);
}

// every buffer has exactly the size it needs so that a sanitizer can find invalid accesses
static void test_conv_decode_length(size_t rate, size_t order, size_t msg_len) {
    correct_convolutional_polynomial_t poly[8];
    fill_poly(poly, rate, order);
    correct_convolutional *conv = correct_convolutional_create(rate, order, poly);
#ifdef HAVE_SSE
    correct_convolutional_sse *sse = correct_convolutional_sse_create(rate, order, poly);
#endif

    size_t bits = correct_convolutional_encode_len(conv, msg_len);
    uint8_t *msg = malloc(msg_len);
    uint8_t *out = malloc(msg_len);
    uint8_t *encoded = malloc((bits + 7) / 8);
    uint8_t *soft = malloc(bits);
    for (size_t i = 0; i < msg_len; i++) {
        msg[i] = (uint8_t)rand();
    }
    correct_convolutional_encode(conv, msg, msg_len, encoded);
    for (size_t i = 0; i < bits; i++) {
        soft[i] = read_bit(encoded, i) ? 255 : 0;
    }

    for (int variant = 0; variant < 4; variant++) {
        ssize_t res = 0;
        memset(out, 0, msg_len);
        if (variant == 0) {
            res = correct_convolutional_decode(conv, encoded, bits, out);
        } else if (variant == 1) {
            res = correct_convolutional_decode_soft(conv, soft, bits, out);
        } else {
#ifdef HAVE_SSE
            if (!sse) {
                continue;
            }
            res = (variant == 2) ? correct_convolutional_sse_decode(sse, encoded, bits, out)
                                 : correct_convolutional_sse_decode_soft(sse, soft, bits, out);
#else
            continue;
#endif
        }
        CHECK(res == (ssize_t)msg_len && memcmp(msg, out, msg_len) == 0,
              "rate %zu order %zu msg_len %zu variant %d: returned %zd", rate, order, msg_len,
              variant, res);
    }

    free(msg);
    free(out);
    free(encoded);
    free(soft);
    correct_convolutional_destroy(conv);
#ifdef HAVE_SSE
    if (sse) {
        correct_convolutional_sse_destroy(sse);
    }
#endif
}

static void test_conv_truncated(size_t order) {
    correct_convolutional_polynomial_t poly[2];
    fill_poly(poly, 2, order);
    correct_convolutional *conv = correct_convolutional_create(2, order, poly);
    for (size_t bits = 0; bits < 2 * (order + 7); bits += 2) {
        uint8_t *encoded = calloc((bits + 7) / 8, 1);
        uint8_t *soft = calloc(bits, 1);
        uint8_t *out = malloc(0);
        ssize_t expected = (bits < 2 * (order - 1)) ? -1 : 0;
        ssize_t res = correct_convolutional_decode(conv, encoded, bits, out);
        CHECK(res == expected, "order %zu, %zu bits: returned %zd", order, bits, res);
        res = correct_convolutional_decode_soft(conv, soft, bits, out);
        CHECK(res == expected, "order %zu, %zu soft bits: returned %zd", order, bits, res);
        free(encoded);
        free(soft);
        free(out);
    }
    correct_convolutional_destroy(conv);
}

int main(void) {
    srand(1);

    size_t roots[] = {2, 4, 8, 16, 32};
    for (size_t i = 0; i < sizeof(roots) / sizeof(roots[0]); i++) {
        test_rs_full_order_locator(roots[i]);
    }

    test_rs_shortened_uncorrectable(8, 2, 0);
    test_rs_shortened_uncorrectable(32, 4, 0);
    test_rs_shortened_uncorrectable(32, 8, 0);
    test_rs_shortened_uncorrectable(32, 8, 4);
    test_rs_shortened_uncorrectable(100, 8, 0);

    test_rs_truncated();
    test_rs_erasure_locations();

    test_rs_encode_length();

    test_rs_parameters();
    test_conv_parameters();

    for (size_t rate = 2; rate <= 8; rate++) {
        for (size_t order = 4; order <= 16; order++) {
            test_conv_encode(rate, order);
            test_conv_decode_length(rate, order, 0);
            test_conv_decode_length(rate, order, 1);
            test_conv_decode_length(rate, order, 2);
            test_conv_decode_length(rate, order, 40);
        }
    }
    for (size_t order = 4; order <= 16; order++) {
        test_conv_truncated(order);
    }

    if (failures) {
        printf("%d checks failed\n", failures);
        return 1;
    }
    printf("test passed\n");
    return 0;
}
