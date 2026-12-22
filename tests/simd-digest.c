// encodes and decodes random messages and prints a digest of all results
// this is built with and without SIMD, and both have to print the same, even for messages which
//   have too many errors to be decoded
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "correct.h"

static uint64_t random_state = 88172645463325252u;
static uint64_t digest;

// don't use rand, the numbers have to be the same everywhere
static unsigned int next_random(unsigned int limit) {
    random_state ^= random_state << 13;
    random_state ^= random_state >> 7;
    random_state ^= random_state << 17;
    return (unsigned int)((random_state >> 11) % limit);
}

static void digest_reset(void) { digest = 14695981039346656037u; }

// FNV-1a
static void digest_bytes(const uint8_t *bytes, size_t len) {
    for (size_t i = 0; i < len; i++) {
        digest = (digest ^ bytes[i]) * 1099511628211u;
    }
}

static void digest_length(ssize_t len) {
    digest = (digest ^ (uint64_t)len) * 1099511628211u;
}

#define MAX_CONV_MSG 300

static void test_convolutional(size_t rate, size_t order,
                               const correct_convolutional_polynomial_t *poly) {
    static uint8_t msg[MAX_CONV_MSG];
    static uint8_t decoded[8 * (MAX_CONV_MSG + 3)];

    correct_convolutional *conv = correct_convolutional_create(rate, order, poly);
    size_t msg_len = 1 + next_random(MAX_CONV_MSG);
    for (size_t i = 0; i < msg_len; i++) {
        msg[i] = next_random(256);
    }
    size_t bits = correct_convolutional_encode_len(conv, msg_len);
    uint8_t *encoded = calloc(bits / 8 + 1, 1);
    uint8_t *soft = malloc(bits);
    correct_convolutional_encode(conv, msg, msg_len, encoded);

    int noise = 1 + next_random(255);
    unsigned int flip_percent = next_random(20);
    for (size_t i = 0; i < bits; i++) {
        uint8_t mask = 0x80 >> (i % 8);
        int symbol = (encoded[i / 8] & mask) ? 255 : 0;
        symbol += (int)next_random(2 * noise + 1) - noise;
        soft[i] = (symbol < 0) ? 0 : (symbol > 255) ? 255 : symbol;
        if (next_random(100) < flip_percent) {
            encoded[i / 8] ^= mask;
        }
    }

    // the second pass checks that no state is left behind
    for (unsigned int pass = 0; pass < 2; pass++) {
        memset(decoded, 0, sizeof(decoded));
        digest_length(correct_convolutional_decode(conv, encoded, bits, decoded));
        digest_bytes(decoded, sizeof(decoded));
        memset(decoded, 0, sizeof(decoded));
        digest_length(correct_convolutional_decode_soft(conv, soft, bits, decoded));
        digest_bytes(decoded, sizeof(decoded));
    }

    free(encoded);
    free(soft);
    correct_convolutional_destroy(conv);
}

static void run_convolutional(void) {
    // low orders are the interesting ones, they are close to the vector width
    for (size_t order = 4; order <= 13; order++) {
        for (size_t rate = 2; rate <= 8; rate++) {
            digest_reset();
            for (unsigned int i = 0; i < ((order < 10) ? 12 : 2); i++) {
                correct_convolutional_polynomial_t poly[8];
                for (size_t j = 0; j < rate; j++) {
                    poly[j] = next_random(1 << order) | 1;
                }
                test_convolutional(rate, order, poly);
            }
            printf("rate 1/%d order %d: %016llx\n", (int)rate, (int)order,
                   (unsigned long long)digest);
        }
    }
}

static void test_reed_solomon(correct_reed_solomon *rs, size_t num_roots, bool use_erasures) {
    uint8_t msg[255], encoded[255], decoded[255], erasures[255];
    size_t msg_len = 1 + next_random(255 - num_roots);
    size_t block_len = msg_len + num_roots;
    for (size_t i = 0; i < msg_len; i++) {
        msg[i] = next_random(256);
    }
    digest_length(correct_reed_solomon_encode(rs, msg, msg_len, encoded));
    digest_bytes(encoded, block_len);

    // up to two errors more than what can be corrected
    size_t num_errors = next_random(num_roots / 2 + 3);
    size_t num_erasures = 0;
    for (size_t i = 0; i < num_errors; i++) {
        size_t location = next_random(block_len);
        encoded[location] ^= next_random(256);
        if (use_erasures && next_random(4) && num_erasures < num_roots) {
            erasures[num_erasures] = location;
            num_erasures++;
        }
    }

    memset(decoded, 0, sizeof(decoded));
    ssize_t len = correct_reed_solomon_decode_with_erasures(rs, encoded, block_len, erasures,
                                                            num_erasures, decoded);
    digest_length(len);
    digest_bytes(decoded, sizeof(decoded));
}

static void run_reed_solomon(void) {
    static const uint16_t primitive_polynomials[] = {
        correct_rs_primitive_polynomial_8_4_3_2_0, correct_rs_primitive_polynomial_ccsds,
        correct_rs_primitive_polynomial_8_7_6_5_4_2_0};
    static const uint8_t root_gaps[] = {1, 2, 11};
    // every group of 16 roots has its own code path or loop count
    for (size_t num_roots = 1; num_roots <= 254; num_roots += (num_roots < 50) ? 1 : 17) {
        digest_reset();
        for (unsigned int i = 0; i < 9; i++) {
            correct_reed_solomon *rs =
                correct_reed_solomon_create(primitive_polynomials[i % 3], next_random(128),
                                            root_gaps[i / 3], num_roots);
            for (unsigned int j = 0; j < 40; j++) {
                test_reed_solomon(rs, num_roots, j % 2);
            }
            correct_reed_solomon_destroy(rs);
        }
        printf("%d roots: %016llx\n", (int)num_roots, (unsigned long long)digest);
    }
}

int main(int argc, char **argv) {
    if (argc == 2 && !strcmp(argv[1], "convolutional")) {
        run_convolutional();
    } else if (argc == 2 && !strcmp(argv[1], "reed-solomon")) {
        run_reed_solomon();
    } else {
        fprintf(stderr, "usage: %s convolutional|reed-solomon\n", argv[0]);
        return 1;
    }
    return 0;
}
