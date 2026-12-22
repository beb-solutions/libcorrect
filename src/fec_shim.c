#include <stdlib.h>
#include <string.h>

#include "fec_shim.h"
#include "correct/reed-solomon.h"

typedef struct {
    correct_reed_solomon *rs;
    unsigned int msg_length;
    unsigned int block_length;
    unsigned int num_roots;
    uint8_t *msg_out;
    unsigned int pad;
    uint8_t *erasures;
} reed_solomon_shim;

void *init_rs_char(int symbol_size, int primitive_polynomial,
                   int first_consecutive_root, int root_gap, int number_roots,
                   unsigned int pad) {
    if (symbol_size != 8) {
        return NULL;
    }
    if (number_roots < 1 || pad >= 255 || (unsigned int)number_roots >= 255 - pad) {
        return NULL;
    }

    reed_solomon_shim *shim = malloc(sizeof(reed_solomon_shim));

    shim->pad = pad;
    shim->block_length = 255 - pad;
    shim->num_roots = number_roots;
    shim->msg_length = shim->block_length - number_roots;
    shim->rs = correct_reed_solomon_create(primitive_polynomial,
                                           first_consecutive_root, root_gap, number_roots);
    shim->msg_out = malloc(shim->block_length);
    shim->erasures = malloc(number_roots);

    return shim;
}

void free_rs_char(void *rs) {
    reed_solomon_shim *shim = (reed_solomon_shim *)rs;
    correct_reed_solomon_destroy(shim->rs);
    free(shim->msg_out);
    free(shim->erasures);
    free(shim);
}

void encode_rs_char(void *rs, const unsigned char *msg, unsigned char *parity) {
    reed_solomon_shim *shim = (reed_solomon_shim *)rs;
    correct_reed_solomon_encode(shim->rs, msg, shim->msg_length, shim->msg_out);
    memcpy(parity, shim->msg_out + shim->msg_length, shim->num_roots);
}

int decode_rs_char(void *rs, unsigned char *block, int *erasure_locations,
                   int num_erasures) {
    reed_solomon_shim *shim = (reed_solomon_shim *)rs;
    if (num_erasures < 0 || (unsigned int)num_erasures > shim->num_roots) {
        return -1;
    }
    for (int i = 0; i < num_erasures; i++) {
        // libfec's locations include the padding, ours don't
        int location = erasure_locations[i] - (int)shim->pad;
        if (location < 0 || location >= (int)shim->block_length) {
            return -1;
        }
        shim->erasures[i] = (uint8_t)location;
    }
    ssize_t msg_length = correct_reed_solomon_decode_with_erasures(
        shim->rs, block, shim->block_length, shim->erasures, num_erasures, shim->msg_out);
    if (msg_length < 0) {
        return -1;
    }

    // the decoder leaves the whole corrected block behind, last byte first
    // use it to correct the parity as well and to count the corrections
    const uint8_t *corrected = shim->rs->received_polynomial.coeff;
    int num_corrected = 0;
    for (unsigned int i = 0; i < shim->block_length; i++) {
        uint8_t symbol = corrected[shim->block_length - (i + 1)];
        if (block[i] != symbol) {
            block[i] = symbol;
            num_corrected++;
        }
    }
    return num_corrected;
}

typedef struct {
    correct_convolutional *conv;
    unsigned int rate;
    unsigned int order;
    // symbols received so far. libcorrect decodes a message as a whole, so we have to
    // collect all of it before we can start
    uint8_t *soft;
    size_t num_groups;
    size_t max_groups;
    uint8_t *buf;
} convolutional_shim;

static correct_convolutional_polynomial_t r12k7[] = {V27POLYA, V27POLYB};

static correct_convolutional_polynomial_t r12k9[] = {V29POLYA, V29POLYB};

static correct_convolutional_polynomial_t r13k9[] = {V39POLYA, V39POLYB,
                                                     V39POLYC};

static correct_convolutional_polynomial_t r16k15[] = {
    V615POLYA, V615POLYB, V615POLYC, V615POLYD, V615POLYE, V615POLYF};

/* Common methods */
static void *create_viterbi(unsigned int num_decoded_bits, unsigned int rate,
                            unsigned int order,
                            correct_convolutional_polynomial_t *poly) {
    convolutional_shim *shim = malloc(sizeof(convolutional_shim));
    if (!shim) {
        return NULL;
    }

    size_t num_decoded_bytes = ((size_t)num_decoded_bits + 7) / 8;

    shim->rate = rate;
    shim->order = order;
    // the message is followed by order - 1 groups which flush the shift register
    shim->max_groups = 8 * num_decoded_bytes + (order - 1);
    shim->num_groups = 0;
    shim->soft = malloc(shim->max_groups * rate);
    shim->buf = malloc(num_decoded_bytes + 1);
    shim->conv = correct_convolutional_create(rate, order, poly);
    if (!shim->soft || !shim->buf || !shim->conv) {
        if (shim->conv) {
            correct_convolutional_destroy(shim->conv);
        }
        free(shim->soft);
        free(shim->buf);
        free(shim);
        return NULL;
    }

    return shim;
}

static void delete_viterbi(void *vit) {
    convolutional_shim *shim = (convolutional_shim *)vit;
    free(shim->soft);
    free(shim->buf);
    correct_convolutional_destroy(shim->conv);
    free(shim);
}

static void init_viterbi(void *vit) {
    convolutional_shim *shim = (convolutional_shim *)vit;
    shim->num_groups = 0;
}

static int update_viterbi_blk(void *vit, const unsigned char *encoded_soft,
                              int num_encoded_groups) {
    convolutional_shim *shim = (convolutional_shim *)vit;
    if (num_encoded_groups < 0) {
        return -1;
    }

    // don't overwrite our buffer
    size_t groups = num_encoded_groups;
    size_t rem = shim->max_groups - shim->num_groups;
    if (groups > rem) {
        groups = rem;
    }

    memcpy(shim->soft + shim->num_groups * shim->rate, encoded_soft, groups * shim->rate);
    shim->num_groups += groups;
    return 0;
}

static int chainback_viterbi(void *vit, unsigned char *decoded,
                             unsigned int num_decoded_bits) {
    convolutional_shim *shim = (convolutional_shim *)vit;
    size_t flush_groups = shim->order - 1;

    if (shim->num_groups < flush_groups + num_decoded_bits) {
        // we haven't received that many bits
        return -1;
    }

    // libcorrect only decodes full bytes. once the shift register is flushed, the encoder
    // would continue with 0s, so we can fill up the last byte with these
    size_t groups = shim->num_groups;
    while ((groups - flush_groups) % 8) {
        memset(shim->soft + groups * shim->rate, 0, shim->rate);
        groups++;
    }

    if (correct_convolutional_decode_soft(shim->conv, shim->soft, groups * shim->rate,
                                          shim->buf) < 0) {
        return -1;
    }
    memcpy(decoded, shim->buf, ((size_t)num_decoded_bits + 7) / 8);
    return 0;
}

/* Rate 1/2, k = 7 */
void *create_viterbi27(int num_decoded_bits) {
    return create_viterbi(num_decoded_bits, 2, 7, r12k7);
}

void delete_viterbi27(void *vit) { delete_viterbi(vit); }

int init_viterbi27(void *vit, int _) {
    init_viterbi(vit);
    return 0;
}

int update_viterbi27_blk(void *vit, unsigned char *encoded_soft,
                         int num_encoded_groups) {
    return update_viterbi_blk(vit, encoded_soft, num_encoded_groups);
}

int chainback_viterbi27(void *vit, unsigned char *decoded,
                        unsigned int num_decoded_bits, unsigned int _) {
    return chainback_viterbi(vit, decoded, num_decoded_bits);
}

/* Rate 1/2, k = 9 */
void *create_viterbi29(int num_decoded_bits) {
    return create_viterbi(num_decoded_bits, 2, 9, r12k9);
}

void delete_viterbi29(void *vit) { delete_viterbi(vit); }

int init_viterbi29(void *vit, int _) {
    init_viterbi(vit);
    return 0;
}

int update_viterbi29_blk(void *vit, unsigned char *encoded_soft,
                         int num_encoded_groups) {
    return update_viterbi_blk(vit, encoded_soft, num_encoded_groups);
}

int chainback_viterbi29(void *vit, unsigned char *decoded,
                        unsigned int num_decoded_bits, unsigned int _) {
    return chainback_viterbi(vit, decoded, num_decoded_bits);
}

/* Rate 1/3, k = 9 */
void *create_viterbi39(int num_decoded_bits) {
    return create_viterbi(num_decoded_bits, 3, 9, r13k9);
}

void delete_viterbi39(void *vit) { delete_viterbi(vit); }

int init_viterbi39(void *vit, int _) {
    init_viterbi(vit);
    return 0;
}

int update_viterbi39_blk(void *vit, unsigned char *encoded_soft,
                         int num_encoded_groups) {
    return update_viterbi_blk(vit, encoded_soft, num_encoded_groups);
}

int chainback_viterbi39(void *vit, unsigned char *decoded,
                        unsigned int num_decoded_bits, unsigned int _) {
    return chainback_viterbi(vit, decoded, num_decoded_bits);
}

/* Rate 1/6, k = 15 */
void *create_viterbi615(int num_decoded_bits) {
    return create_viterbi(num_decoded_bits, 6, 15, r16k15);
}

void delete_viterbi615(void *vit) { delete_viterbi(vit); }

int init_viterbi615(void *vit, int _) {
    init_viterbi(vit);
    return 0;
}

int update_viterbi615_blk(void *vit, unsigned char *encoded_soft,
                          int num_encoded_groups) {
    return update_viterbi_blk(vit, encoded_soft, num_encoded_groups);
}

int chainback_viterbi615(void *vit, unsigned char *decoded,
                         unsigned int num_decoded_bits, unsigned int _) {
    return chainback_viterbi(vit, decoded, num_decoded_bits);
}
