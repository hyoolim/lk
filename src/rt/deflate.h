#ifndef DEFLATE_H
#define DEFLATE_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Makes data smaller and back again as in RFC 1951, for gzip and zip. The same data always gives the same bytes, on
// every computer, so that recordings do too

// Grows as needed. Has no data if there wasn't enough memory
struct deflate_buffer {
    uint8_t *data;
    size_t size;
    size_t capacity;
    bool is_full; // Out of memory
};

enum deflate_result { DEFLATE_FINE, DEFLATE_BROKEN, DEFLATE_ENDS_EARLY, DEFLATE_TOO_BIG };

void deflate_add(struct deflate_buffer *self, const void *data, size_t size);
void deflate_free(struct deflate_buffer *self);

void deflate_write(struct deflate_buffer *out, const uint8_t *in, size_t size);

// Adds at most so many bytes, and says how many it took from the front
enum deflate_result
deflate_read(struct deflate_buffer *out, const uint8_t *in, size_t size, size_t most, size_t *taken);

// The checksum that gzip and zip have, starting with 0
uint32_t deflate_crc(uint32_t crc, const uint8_t *data, size_t size);
#endif
