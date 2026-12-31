#ifndef SHA256_H
#define SHA256_H
#include <stddef.h>
#include <stdint.h>

enum { SHA256_SIZE = 32, SHA256_BLOCK = 64 };

struct sha256 {
    uint32_t state[8];
    uint64_t size; // Of everything that was added
    uint8_t block[SHA256_BLOCK];
};

void sha256_init(struct sha256 *self);
void sha256_add(struct sha256 *self, const uint8_t *data, size_t size);
void sha256_finish(struct sha256 *self, uint8_t *hash);

// HMAC as in RFC 2104, which needs the key to make
void sha256_hmac(const uint8_t *key, size_t key_size, const uint8_t *data, size_t size, uint8_t *hash);
#endif
