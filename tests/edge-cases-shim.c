// deterministic tests for the parts of the libfec shim which the interop runners don't cover

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "correct.h"
#include "fec_shim.h"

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

#define PAD 215
#define ROOTS 8
#define MSG_LEN (255 - PAD - ROOTS)

static void test_rs_result(void) {
    void *rs = init_rs_char(8, 0x187, 1, 1, ROOTS, PAD);
    unsigned char sent[MSG_LEN + ROOTS], block[MSG_LEN + ROOTS];
    for (int i = 0; i < MSG_LEN; i++) {
        sent[i] = (unsigned char)(i * 5 + 3);
    }
    encode_rs_char(rs, sent, sent + MSG_LEN);

    for (int num_errors = 0; num_errors <= ROOTS / 2; num_errors++) {
        memcpy(block, sent, sizeof(block));
        for (int i = 0; i < num_errors; i++) {
            // the last one is located in the parity
            block[sizeof(block) - 1 - 9 * i] ^= 0x41 + i;
        }
        int res = decode_rs_char(rs, block, NULL, 0);
        CHECK(res == num_errors, "%d errors: returned %d", num_errors, res);
        CHECK(memcmp(block, sent, sizeof(block)) == 0, "%d errors: not corrected", num_errors);
    }

    // libfec counts the padding when it locates erasures
    int erasures[ROOTS + 1];
    memcpy(block, sent, sizeof(block));
    for (int i = 0; i < ROOTS; i++) {
        erasures[i] = PAD + 3 * i;
        block[3 * i] ^= 0x10 + i;
    }
    int res = decode_rs_char(rs, block, erasures, ROOTS);
    CHECK(res == ROOTS, "erasures: returned %d", res);
    CHECK(memcmp(block, sent, sizeof(block)) == 0, "erasures: not corrected");

    erasures[ROOTS] = PAD;
    res = decode_rs_char(rs, block, erasures, ROOTS + 1);
    CHECK(res == -1, "too many erasures: returned %d", res);
    erasures[0] = PAD - 1;
    res = decode_rs_char(rs, block, erasures, 1);
    CHECK(res == -1, "erasure in padding: returned %d", res);

    // an uncorrectable block has to be reported and left alone
    memcpy(block, sent, sizeof(block));
    for (int i = 0; i < ROOTS; i++) {
        block[i] ^= 0x21 + 3 * i;
    }
    unsigned char received[sizeof(block)];
    memcpy(received, block, sizeof(block));
    res = decode_rs_char(rs, block, NULL, 0);
    CHECK(res == -1, "uncorrectable: returned %d", res);
    CHECK(memcmp(block, received, sizeof(block)) == 0, "uncorrectable block was modified");
    free_rs_char(rs);
}

static unsigned int read_bit(const uint8_t *bytes, size_t index) {
    return (bytes[index / 8] >> (7 - index % 8)) & 1;
}

// decode msg_bits, passing step groups at a time
static void test_viterbi27(size_t msg_bits, size_t step) {
    static const uint8_t src[64] = {0x3c, 0x91, 0x07, 0xe2, 0x5d, 0xa8, 0x44, 0xfb};
    correct_convolutional_polynomial_t poly[] = {V27POLYA, V27POLYB};
    size_t groups = msg_bits + 6;
    uint8_t *soft = malloc(2 * groups);
    unsigned int state = 0;
    for (size_t i = 0; i < groups; i++) {
        state = (state << 1 | (i < msg_bits ? read_bit(src, i) : 0)) & 0x7f;
        soft[2 * i] = parity(state & poly[0]) ? 255 : 0;
        soft[2 * i + 1] = parity(state & poly[1]) ? 255 : 0;
    }

    size_t msg_bytes = (msg_bits + 7) / 8;
    uint8_t *out = malloc(msg_bytes);
    void *vit = create_viterbi27((int)msg_bits);
    // use it more than once, no state may be left over
    for (int round = 0; round < 2; round++) {
        init_viterbi27(vit, 0);
        for (size_t i = 0; i < groups; i += step) {
            size_t len = (groups - i < step) ? groups - i : step;
            update_viterbi27_blk(vit, soft + 2 * i, (int)len);
        }
        memset(out, 0, msg_bytes);
        int res = chainback_viterbi27(vit, out, (unsigned int)msg_bits, 0);
        size_t wrong = 0;
        for (size_t i = 0; i < msg_bits; i++) {
            wrong += read_bit(out, i) != read_bit(src, i);
        }
        CHECK(res == 0 && wrong == 0, "%zu bits in steps of %zu: returned %d, %zu bits wrong",
              msg_bits, step, res, wrong);
    }

    // a truncated message
    init_viterbi27(vit, 0);
    update_viterbi27_blk(vit, soft, 4);
    int res = chainback_viterbi27(vit, out, (unsigned int)msg_bits, 0);
    CHECK(res == -1, "%zu bits, truncated: returned %d", msg_bits, res);

    delete_viterbi27(vit);
    free(out);
    free(soft);
}

int main(void) {
    test_rs_result();
    size_t bits[] = {1, 7, 8, 9, 20, 64, 512};
    size_t steps[] = {1, 3, 8, 100, 1000};
    for (size_t i = 0; i < sizeof(bits) / sizeof(bits[0]); i++) {
        for (size_t j = 0; j < sizeof(steps) / sizeof(steps[0]); j++) {
            test_viterbi27(bits[i], steps[j]);
        }
    }

    if (failures) {
        printf("%d checks failed\n", failures);
        return 1;
    }
    printf("test passed\n");
    return 0;
}
