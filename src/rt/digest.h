#ifndef DIGEST_H
#define DIGEST_H
#include "sha256.h"
#include <stdbool.h>

// Hashes by name, for protocols that say which one they use. MD5 and SHA-1 are only safe where an old protocol needs
// them
enum { DIGEST_MAX_SIZE = 64, DIGEST_MAX_BLOCK = 128 };

struct digest_kind {
    const char *name;
    size_t size;
    size_t block;
};

struct digest {
    const struct digest_kind *kind;

    union {
        uint32_t words[5];
        uint64_t longs[8];
        struct sha256 sha256;
    } state;

    uint64_t size; // Of everything that was added
    uint8_t block[DIGEST_MAX_BLOCK];
};

// NULL if there's none with that name
const struct digest_kind *digest_find(const char *name);
void digest_init(struct digest *self, const struct digest_kind *kind);
void digest_add(struct digest *self, const uint8_t *data, size_t size);
void digest_finish(struct digest *self, uint8_t *hash);

// As in RFC 2104, and PBKDF2 as in RFC 8018 with as many bytes as the hash has
void digest_hmac(const struct digest_kind *kind,
                 const uint8_t *key,
                 size_t key_size,
                 const uint8_t *data,
                 size_t size,
                 uint8_t *hash);
void digest_pbkdf2(const struct digest_kind *kind,
                   const uint8_t *password,
                   size_t password_size,
                   const uint8_t *salt,
                   size_t salt_size,
                   int64_t rounds,
                   uint8_t *hash);
#endif
