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

int main(void) {
    test_rs_result();

    if (failures) {
        printf("%d checks failed\n", failures);
        return 1;
    }
    printf("test passed\n");
    return 0;
}
