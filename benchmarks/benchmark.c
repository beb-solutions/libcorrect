// measures the throughput of the encoders and decoders on a single core
#define _POSIX_C_SOURCE 200809L
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "correct.h"

#define NUM_WINDOWS 5
#define WINDOW_SECONDS 0.06

static double now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + 1e-9 * t.tv_nsec;
}

// repeat stmt for a few short windows and print the throughput of the fastest one
#define BENCHMARK(code, operation, msg_len, stmt)                                            \
    do {                                                                                     \
        double best = 0;                                                                     \
        for (int window = 0; window < NUM_WINDOWS; window++) {                               \
            double start = now(), elapsed;                                                   \
            size_t count = 0;                                                                \
            do {                                                                             \
                stmt;                                                                        \
                count++;                                                                     \
                elapsed = now() - start;                                                     \
            } while (elapsed < WINDOW_SECONDS);                                              \
            double throughput = 8.0 * (msg_len) * count / elapsed / 1e6;                     \
            best = (throughput > best) ? throughput : best;                                  \
        }                                                                                    \
        printf("%-14s %-18s %9.2f Mbit/s\n", code, operation, best);                         \
    } while (0)

#define CONV_MSG_LEN 2048

static void benchmark_convolutional(const char *name, size_t rate, size_t order,
                                    const correct_convolutional_polynomial_t *poly) {
    static uint8_t msg[CONV_MSG_LEN], decoded[8 * (CONV_MSG_LEN + 3)];
    for (size_t i = 0; i < CONV_MSG_LEN; i++) {
        msg[i] = rand() % 256;
    }

    correct_convolutional *conv = correct_convolutional_create(rate, order, poly);
    size_t bits = correct_convolutional_encode_len(conv, CONV_MSG_LEN);
    uint8_t *encoded = calloc(bits / 8 + 1, 1);
    uint8_t *soft = malloc(bits);
    BENCHMARK(name, "encode", CONV_MSG_LEN,
              correct_convolutional_encode(conv, msg, CONV_MSG_LEN, encoded));

    // the portable decoder depends on branch prediction, so there has to be some noise
    for (size_t i = 0; i < bits; i++) {
        uint8_t mask = 0x80 >> (i % 8);
        int symbol = ((encoded[i / 8] & mask) ? 200 : 55) + rand() % 161 - 80;
        soft[i] = (symbol < 0) ? 0 : (symbol > 255) ? 255 : symbol;
        if (rand() % 50 == 0) {
            encoded[i / 8] ^= mask;
        }
    }
    BENCHMARK(name, "decode hard", CONV_MSG_LEN,
              correct_convolutional_decode(conv, encoded, bits, decoded));
    BENCHMARK(name, "decode soft", CONV_MSG_LEN,
              correct_convolutional_decode_soft(conv, soft, bits, decoded));

    free(encoded);
    free(soft);
    correct_convolutional_destroy(conv);
}

static void benchmark_reed_solomon(void) {
    const char *name = "rs (255, 223)";
    uint8_t msg[223], encoded[255], corrupted[255], decoded[255];
    for (size_t i = 0; i < sizeof(msg); i++) {
        msg[i] = rand() % 256;
    }

    correct_reed_solomon *rs =
        correct_reed_solomon_create(correct_rs_primitive_polynomial_ccsds, 1, 1, 32);
    BENCHMARK(name, "encode", sizeof(msg),
              correct_reed_solomon_encode(rs, msg, sizeof(msg), encoded));
    static const unsigned int num_errors[] = {0, 1, 8, 16};
    for (size_t i = 0; i < 4; i++) {
        memcpy(corrupted, encoded, sizeof(encoded));
        for (size_t j = 0; j < num_errors[i]; j++) {
            corrupted[j * 15 + 3] ^= 1 + rand() % 255;
        }
        char operation[32];
        snprintf(operation, sizeof(operation), "decode %u errors", num_errors[i]);
        BENCHMARK(name, operation, sizeof(msg),
                  correct_reed_solomon_decode(rs, corrupted, sizeof(corrupted), decoded));
        if (memcmp(msg, decoded, sizeof(msg))) {
            printf("wrong result\n");
            exit(1);
        }
    }
    correct_reed_solomon_destroy(rs);
}

int main(void) {
    benchmark_convolutional("r 1/2 order 7", 2, 7, correct_conv_r12_7_polynomial);
    benchmark_convolutional("r 1/2 order 9", 2, 9, correct_conv_r12_9_polynomial);
    benchmark_convolutional("r 1/3 order 9", 3, 9, correct_conv_r13_9_polynomial);
    benchmark_reed_solomon();
    return 0;
}
