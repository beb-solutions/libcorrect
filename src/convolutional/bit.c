#include "correct/convolutional/bit.h"

bit_writer_t *bit_writer_create(uint8_t *bytes, size_t len) {
    bit_writer_t *w = calloc(1, sizeof(bit_writer_t));

    if (bytes) {
        bit_writer_reconfigure(w, bytes, len);
    }

    return w;
}

void bit_writer_reconfigure(bit_writer_t *w, uint8_t *bytes, size_t len) {
    w->bytes = bytes;
    w->len = len;

    w->current_byte = 0;
    w->current_byte_len = 0;
    w->byte_index = 0;
}

void bit_writer_destroy(bit_writer_t *w) {
    free(w);
}

void bit_writer_write(bit_writer_t *w, uint8_t val, unsigned int n) {
    for (size_t j = 0; j < n; j++) {
        bit_writer_write_1(w, val);
        val >>= 1;
    }
}

void bit_writer_write_1(bit_writer_t *w, uint8_t val) {
    w->current_byte |= val & 1;
    w->current_byte_len++;

    if (w->current_byte_len == 8) {
        // 8 bits in a byte -- move to the next byte
        w->bytes[w->byte_index] = w->current_byte;
        w->byte_index++;
        w->current_byte_len = 0;
        w->current_byte = 0;
    } else {
        w->current_byte <<= 1;
    }
}

void bit_writer_write_bitlist(bit_writer_t *w, uint8_t *l, size_t len) {
    // first close the current byte
    // we might have been given too few elements to do that. be careful.
    size_t close_len = 8 - w->current_byte_len;
    close_len = (close_len < len) ? close_len : len;

    uint16_t b = w->current_byte;

    for (ptrdiff_t i = 0; i < close_len; i++) {
        b |= l[i];
        b <<= 1;
    }


    l += close_len;
    len -= close_len;

    uint8_t *bytes = w->bytes;
    size_t byte_index = w->byte_index;

    if (w->current_byte_len + close_len == 8) {
        b >>= 1;
        bytes[byte_index] = b;
        byte_index++;
    } else {
        w->current_byte = b;
        w->current_byte_len += close_len;
        return;
    }

    size_t full_bytes = len/8;

    for (size_t i = 0; i < full_bytes; i++) {
        bytes[byte_index] = l[0] << 7 | l[1] << 6 | l[2] << 5 |
                            l[3] << 4 | l[4] << 3 | l[5] << 2 |
                            l[6] << 1 | l[7];
        byte_index += 1;
        l += 8;
    }

    len -= 8*full_bytes;

    b = 0;
    for (ptrdiff_t i = 0; i < len; i++) {
        b |= l[i];
        b <<= 1;
    }

    w->current_byte = b;
    w->byte_index = byte_index;
    w->current_byte_len = len;
}

void bit_writer_write_bitlist_reversed(bit_writer_t *w, uint8_t *l, size_t len) {
    l = l + len - 1;

    uint8_t *bytes = w->bytes;
    size_t byte_index = w->byte_index;
    uint16_t b;

    if (w->current_byte_len != 0) {
        size_t close_len = 8 - w->current_byte_len;
        close_len = (close_len < len) ? close_len : len;

        b = w->current_byte;

        for (ptrdiff_t i = 0; i < close_len; i++) {
            b |= *l;
            b <<= 1;
            l--;
        }

        len -= close_len;

        if (w->current_byte_len + close_len == 8) {
            b >>= 1;
            bytes[byte_index] = b;
            byte_index++;
        } else {
            w->current_byte = b;
            w->current_byte_len += close_len;
            return;
        }
    }

    size_t full_bytes = len/8;

    for (size_t i = 0; i < full_bytes; i++) {
        bytes[byte_index] = l[0] << 7 | l[-1] << 6 | l[-2] << 5 |
                            l[-3] << 4 | l[-4] << 3 | l[-5] << 2 |
                            l[-6] << 1 | l[-7];
        byte_index += 1;
        l -= 8;
    }

    len -= 8*full_bytes;

    b = 0;
    for (ptrdiff_t i = 0; i < len; i++) {
        b |= *l;
        b <<= 1;
        l--;
    }

    w->current_byte = (uint8_t)b;
    w->byte_index = byte_index;
    w->current_byte_len = len;
}

void bit_writer_flush_byte(bit_writer_t *w) {
    if (w->current_byte_len != 0) {
        // current_byte has already been shifted to make room for the next bit
        w->current_byte <<= (7 - w->current_byte_len);
        w->bytes[w->byte_index] = w->current_byte;
        w->byte_index++;
        w->current_byte_len = 0;
    }
}

size_t bit_writer_length(bit_writer_t *w) {
    return w->byte_index;
}

// the bits of every byte in reverse order
// this is constant so that instances can be created from several threads at once
static const uint8_t reverse_table[256] = {
    0x00, 0x80, 0x40, 0xc0, 0x20, 0xa0, 0x60, 0xe0, 0x10, 0x90, 0x50, 0xd0,
    0x30, 0xb0, 0x70, 0xf0, 0x08, 0x88, 0x48, 0xc8, 0x28, 0xa8, 0x68, 0xe8,
    0x18, 0x98, 0x58, 0xd8, 0x38, 0xb8, 0x78, 0xf8, 0x04, 0x84, 0x44, 0xc4,
    0x24, 0xa4, 0x64, 0xe4, 0x14, 0x94, 0x54, 0xd4, 0x34, 0xb4, 0x74, 0xf4,
    0x0c, 0x8c, 0x4c, 0xcc, 0x2c, 0xac, 0x6c, 0xec, 0x1c, 0x9c, 0x5c, 0xdc,
    0x3c, 0xbc, 0x7c, 0xfc, 0x02, 0x82, 0x42, 0xc2, 0x22, 0xa2, 0x62, 0xe2,
    0x12, 0x92, 0x52, 0xd2, 0x32, 0xb2, 0x72, 0xf2, 0x0a, 0x8a, 0x4a, 0xca,
    0x2a, 0xaa, 0x6a, 0xea, 0x1a, 0x9a, 0x5a, 0xda, 0x3a, 0xba, 0x7a, 0xfa,
    0x06, 0x86, 0x46, 0xc6, 0x26, 0xa6, 0x66, 0xe6, 0x16, 0x96, 0x56, 0xd6,
    0x36, 0xb6, 0x76, 0xf6, 0x0e, 0x8e, 0x4e, 0xce, 0x2e, 0xae, 0x6e, 0xee,
    0x1e, 0x9e, 0x5e, 0xde, 0x3e, 0xbe, 0x7e, 0xfe, 0x01, 0x81, 0x41, 0xc1,
    0x21, 0xa1, 0x61, 0xe1, 0x11, 0x91, 0x51, 0xd1, 0x31, 0xb1, 0x71, 0xf1,
    0x09, 0x89, 0x49, 0xc9, 0x29, 0xa9, 0x69, 0xe9, 0x19, 0x99, 0x59, 0xd9,
    0x39, 0xb9, 0x79, 0xf9, 0x05, 0x85, 0x45, 0xc5, 0x25, 0xa5, 0x65, 0xe5,
    0x15, 0x95, 0x55, 0xd5, 0x35, 0xb5, 0x75, 0xf5, 0x0d, 0x8d, 0x4d, 0xcd,
    0x2d, 0xad, 0x6d, 0xed, 0x1d, 0x9d, 0x5d, 0xdd, 0x3d, 0xbd, 0x7d, 0xfd,
    0x03, 0x83, 0x43, 0xc3, 0x23, 0xa3, 0x63, 0xe3, 0x13, 0x93, 0x53, 0xd3,
    0x33, 0xb3, 0x73, 0xf3, 0x0b, 0x8b, 0x4b, 0xcb, 0x2b, 0xab, 0x6b, 0xeb,
    0x1b, 0x9b, 0x5b, 0xdb, 0x3b, 0xbb, 0x7b, 0xfb, 0x07, 0x87, 0x47, 0xc7,
    0x27, 0xa7, 0x67, 0xe7, 0x17, 0x97, 0x57, 0xd7, 0x37, 0xb7, 0x77, 0xf7,
    0x0f, 0x8f, 0x4f, 0xcf, 0x2f, 0xaf, 0x6f, 0xef, 0x1f, 0x9f, 0x5f, 0xdf,
    0x3f, 0xbf, 0x7f, 0xff,
};

bit_reader_t *bit_reader_create(const uint8_t *bytes, size_t len) {
    bit_reader_t *r = calloc(1, sizeof(bit_reader_t));

    if (bytes) {
        bit_reader_reconfigure(r, bytes, len);
    }

    return r;
}

void bit_reader_reconfigure(bit_reader_t *r, const uint8_t *bytes, size_t len) {
    r->bytes = bytes;
    r->len = len;

    r->current_byte_len = 8;
    r->current_byte = len ? bytes[0] : 0;
    r->byte_index = 0;
}

void bit_reader_destroy(bit_reader_t *r) {
    free(r);
}

uint8_t bit_reader_read(bit_reader_t *r, unsigned int n) {
    unsigned int read = 0;
    unsigned int n_copy = n;

    if (r->current_byte_len < n) {
        read = r->current_byte & ((1 << r->current_byte_len) - 1);
        r->byte_index++;
        r->current_byte = r->bytes[r->byte_index];
        n -= r->current_byte_len;
        r->current_byte_len = 8;
        read <<= n;
    }

    uint8_t copy_mask = (1 << n) - 1;
    copy_mask <<= (r->current_byte_len - n);
    read |= (r->current_byte & copy_mask) >> (r->current_byte_len - n);
    r->current_byte_len -= n;
    return reverse_table[read] >> (8 - n_copy);
}
