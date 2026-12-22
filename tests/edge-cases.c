// deterministic tests for malformed, truncated and uncorrectable input
// the randomized runners only cover input which can be decoded

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "correct.h"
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

int main(void) {
    srand(1);

    size_t roots[] = {2, 4, 8, 16, 32};
    for (size_t i = 0; i < sizeof(roots) / sizeof(roots[0]); i++) {
        test_rs_full_order_locator(roots[i]);
    }

    if (failures) {
        printf("%d checks failed\n", failures);
        return 1;
    }
    printf("test passed\n");
    return 0;
}
