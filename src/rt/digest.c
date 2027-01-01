// MD5 (RFC 1321), SHA-1 and SHA-512 (FIPS 180-4) next to the SHA-256 in sha256.c
#include "digest.h"
#include <string.h>

enum { MD5, SHA1, SHA256, SHA512 };

static const struct digest_kind kinds[] = {
    [MD5] = {"md5", 16, 64},
    [SHA1] = {"sha1", 20, 64},
    [SHA256] = {"sha256", SHA256_SIZE, SHA256_BLOCK},
    [SHA512] = {"sha512", 64, 128},
};

#define IS(kind_of, name) ((kind_of) == &kinds[name])

static uint32_t turn_left(uint32_t v, int by) {
    return v << by | v >> (32 - by);
}

static uint64_t turn_right(uint64_t v, int by) {
    return v >> by | v << (64 - by);
}

#pragma region blocks
static void add_md5(uint32_t *state, const uint8_t *data) {
    static const uint32_t constants[64] = {
        0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
        0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
        0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
        0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
        0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
        0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
        0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
        0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391};
    static const int turns[4][4] = {{7, 12, 17, 22}, {5, 9, 14, 20}, {4, 11, 16, 23}, {6, 10, 15, 21}};
    uint32_t words[16], a = state[0], b = state[1], c = state[2], d = state[3];

    for (int i = 0; i < 16; i++)
        words[i] = (uint32_t)data[i * 4] | (uint32_t)data[i * 4 + 1] << 8 | (uint32_t)data[i * 4 + 2] << 16 |
                   (uint32_t)data[i * 4 + 3] << 24;

    for (int i = 0; i < 64; i++) {
        uint32_t mixed = i < 16 ? (b & c) | (~b & d) : i < 32 ? (d & b) | (~d & c) : i < 48 ? b ^ c ^ d : c ^ (b | ~d);
        int at = (i < 16 ? i : i < 32 ? 5 * i + 1 : i < 48 ? 3 * i + 5 : 7 * i) % 16;
        uint32_t next = b + turn_left(a + mixed + constants[i] + words[at], turns[i / 16][i % 4]);

        a = d;
        d = c;
        c = b;
        b = next;
    }

    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
}

static void add_sha1(uint32_t *state, const uint8_t *data) {
    uint32_t words[80], a = state[0], b = state[1], c = state[2], d = state[3], e = state[4];

    for (int i = 0; i < 16; i++)
        words[i] = (uint32_t)data[i * 4] << 24 | (uint32_t)data[i * 4 + 1] << 16 | (uint32_t)data[i * 4 + 2] << 8 |
                   (uint32_t)data[i * 4 + 3];

    for (int i = 16; i < 80; i++)
        words[i] = turn_left(words[i - 3] ^ words[i - 8] ^ words[i - 14] ^ words[i - 16], 1);

    for (int i = 0; i < 80; i++) {
        uint32_t mixed = i < 20   ? ((b & c) | (~b & d)) + 0x5a827999
                         : i < 40 ? (b ^ c ^ d) + 0x6ed9eba1
                         : i < 60 ? ((b & c) | (b & d) | (c & d)) + 0x8f1bbcdc
                                  : (b ^ c ^ d) + 0xca62c1d6;
        uint32_t next = turn_left(a, 5) + mixed + e + words[i];

        e = d;
        d = c;
        c = turn_left(b, 30);
        b = a;
        a = next;
    }

    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
    state[4] += e;
}

static void add_sha512(uint64_t *state, const uint8_t *data) {
    static const uint64_t constants[80] = {
        0x428a2f98d728ae22, 0x7137449123ef65cd, 0xb5c0fbcfec4d3b2f, 0xe9b5dba58189dbbc, 0x3956c25bf348b538,
        0x59f111f1b605d019, 0x923f82a4af194f9b, 0xab1c5ed5da6d8118, 0xd807aa98a3030242, 0x12835b0145706fbe,
        0x243185be4ee4b28c, 0x550c7dc3d5ffb4e2, 0x72be5d74f27b896f, 0x80deb1fe3b1696b1, 0x9bdc06a725c71235,
        0xc19bf174cf692694, 0xe49b69c19ef14ad2, 0xefbe4786384f25e3, 0x0fc19dc68b8cd5b5, 0x240ca1cc77ac9c65,
        0x2de92c6f592b0275, 0x4a7484aa6ea6e483, 0x5cb0a9dcbd41fbd4, 0x76f988da831153b5, 0x983e5152ee66dfab,
        0xa831c66d2db43210, 0xb00327c898fb213f, 0xbf597fc7beef0ee4, 0xc6e00bf33da88fc2, 0xd5a79147930aa725,
        0x06ca6351e003826f, 0x142929670a0e6e70, 0x27b70a8546d22ffc, 0x2e1b21385c26c926, 0x4d2c6dfc5ac42aed,
        0x53380d139d95b3df, 0x650a73548baf63de, 0x766a0abb3c77b2a8, 0x81c2c92e47edaee6, 0x92722c851482353b,
        0xa2bfe8a14cf10364, 0xa81a664bbc423001, 0xc24b8b70d0f89791, 0xc76c51a30654be30, 0xd192e819d6ef5218,
        0xd69906245565a910, 0xf40e35855771202a, 0x106aa07032bbd1b8, 0x19a4c116b8d2d0c8, 0x1e376c085141ab53,
        0x2748774cdf8eeb99, 0x34b0bcb5e19b48a8, 0x391c0cb3c5c95a63, 0x4ed8aa4ae3418acb, 0x5b9cca4f7763e373,
        0x682e6ff3d6b2b8a3, 0x748f82ee5defb2fc, 0x78a5636f43172f60, 0x84c87814a1f0ab72, 0x8cc702081a6439ec,
        0x90befffa23631e28, 0xa4506cebde82bde9, 0xbef9a3f7b2c67915, 0xc67178f2e372532b, 0xca273eceea26619c,
        0xd186b8c721c0c207, 0xeada7dd6cde0eb1e, 0xf57d4f7fee6ed178, 0x06f067aa72176fba, 0x0a637dc5a2c898a6,
        0x113f9804bef90dae, 0x1b710b35131c471b, 0x28db77f523047d84, 0x32caab7b40c72493, 0x3c9ebe0a15c9bebc,
        0x431d67c49c100d4c, 0x4cc5d4becb3e42b6, 0x597f299cfc657e2a, 0x5fcb6fab3ad6faec, 0x6c44198c4a475817};
    uint64_t words[80], v[8];

    for (int i = 0; i < 16; i++) {
        words[i] = 0;

        for (int j = 0; j < 8; j++)
            words[i] = words[i] << 8 | data[i * 8 + j];
    }

    for (int i = 16; i < 80; i++) {
        uint64_t x = words[i - 15], y = words[i - 2];

        words[i] = words[i - 16] + (turn_right(x, 1) ^ turn_right(x, 8) ^ x >> 7) + words[i - 7] +
                   (turn_right(y, 19) ^ turn_right(y, 61) ^ y >> 6);
    }

    memcpy(v, state, sizeof(v));

    for (int i = 0; i < 80; i++) {
        uint64_t first = v[7] + (turn_right(v[4], 14) ^ turn_right(v[4], 18) ^ turn_right(v[4], 41)) +
                         ((v[4] & v[5]) ^ (~v[4] & v[6])) + constants[i] + words[i];
        uint64_t second = (turn_right(v[0], 28) ^ turn_right(v[0], 34) ^ turn_right(v[0], 39)) +
                          ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));

        memmove(v + 1, v, sizeof(v) - sizeof(*v));
        v[4] += first;
        v[0] = first + second;
    }

    for (int i = 0; i < 8; i++)
        state[i] += v[i];
}

static void add_block(struct digest *self, const uint8_t *data) {
    if (IS(self->kind, MD5))
        add_md5(self->state.words, data);

    else if (IS(self->kind, SHA1))
        add_sha1(self->state.words, data);

    else
        add_sha512(self->state.longs, data);
}
#pragma endregion

const struct digest_kind *digest_find(const char *name) {
    for (size_t i = 0; i < sizeof(kinds) / sizeof(*kinds); i++) {
        if (strcmp(kinds[i].name, name) == 0)
            return &kinds[i];
    }

    return NULL;
}

void digest_init(struct digest *self, const struct digest_kind *kind) {
    static const uint32_t words[5] = {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476, 0xc3d2e1f0};
    static const uint64_t longs[8] = {0x6a09e667f3bcc908,
                                      0xbb67ae8584caa73b,
                                      0x3c6ef372fe94f82b,
                                      0xa54ff53a5f1d36f1,
                                      0x510e527fade682d1,
                                      0x9b05688c2b3e6c1f,
                                      0x1f83d9abfb41bd6b,
                                      0x5be0cd19137e2179};

    self->kind = kind;
    self->size = 0;

    if (IS(kind, SHA256))
        sha256_init(&self->state.sha256);

    else if (IS(kind, SHA512))
        memcpy(self->state.longs, longs, sizeof(longs));

    else
        memcpy(self->state.words, words, sizeof(words));
}

void digest_add(struct digest *self, const uint8_t *data, size_t size) {
    if (IS(self->kind, SHA256)) {
        sha256_add(&self->state.sha256, data, size);
        return;
    }

    size_t block = self->kind->block;

    while (size > 0) {
        size_t at = (size_t)(self->size % block), count = block - at < size ? block - at : size;

        memcpy(self->block + at, data, count);
        self->size += count;
        data += count;
        size -= count;

        if (at + count == block)
            add_block(self, self->block);
    }
}

void digest_finish(struct digest *self, uint8_t *hash) {
    if (IS(self->kind, SHA256)) {
        sha256_finish(&self->state.sha256, hash);
        return;
    }

    bool is_little = IS(self->kind, MD5), is_long = IS(self->kind, SHA512);
    size_t block = self->kind->block, length_size = is_long ? 16 : 8;
    uint64_t bits = self->size * 8;
    uint8_t end[DIGEST_MAX_BLOCK * 2] = {0x80};
    size_t at = (size_t)(self->size % block), zeros = (block * 2 - 1 - length_size - at) % block;

    // Then how many bits there were, in the last 8 bytes
    for (int i = 0; i < 8; i++)
        end[1 + zeros + length_size - 1 - (size_t)i] = (uint8_t)(is_little ? bits >> (56 - i * 8) : bits >> i * 8);

    digest_add(self, end, 1 + zeros + length_size);

    for (size_t i = 0; i < self->kind->size; i++)
        hash[i] = (uint8_t)(is_long     ? self->state.longs[i / 8] >> (56 - i % 8 * 8)
                            : is_little ? self->state.words[i / 4] >> i % 4 * 8
                                        : self->state.words[i / 4] >> (24 - i % 4 * 8));
}

#pragma region keys
// Both halves of an HMAC once they have the key, so that it isn't added again for each round
struct keyed {
    struct digest inner;
    struct digest outer;
};

static void use_key(struct keyed *self, const struct digest_kind *kind, const uint8_t *key, size_t size) {
    uint8_t inner[DIGEST_MAX_BLOCK] = {0}, outer[DIGEST_MAX_BLOCK];

    if (size > kind->block) {
        digest_init(&self->inner, kind);
        digest_add(&self->inner, key, size);
        digest_finish(&self->inner, inner);

    } else if (size > 0) {
        memcpy(inner, key, size);
    }

    for (size_t i = 0; i < kind->block; i++) {
        outer[i] = inner[i] ^ 0x5c;
        inner[i] ^= 0x36;
    }

    digest_init(&self->inner, kind);
    digest_add(&self->inner, inner, kind->block);
    digest_init(&self->outer, kind);
    digest_add(&self->outer, outer, kind->block);
}

static void finish_keyed(const struct keyed *self, struct digest *inner, uint8_t *hash) {
    struct digest outer = self->outer;

    digest_finish(inner, hash);
    digest_add(&outer, hash, self->outer.kind->size);
    digest_finish(&outer, hash);
}

void digest_hmac(const struct digest_kind *kind,
                 const uint8_t *key,
                 size_t key_size,
                 const uint8_t *data,
                 size_t size,
                 uint8_t *hash) {
    struct keyed keyed;

    use_key(&keyed, kind, key, key_size);

    struct digest inner = keyed.inner;

    digest_add(&inner, data, size);
    finish_keyed(&keyed, &inner, hash);
}

void digest_pbkdf2(const struct digest_kind *kind,
                   const uint8_t *password,
                   size_t password_size,
                   const uint8_t *salt,
                   size_t salt_size,
                   int64_t rounds,
                   uint8_t *hash) {
    static const uint8_t first[4] = {0, 0, 0, 1};
    struct keyed keyed;
    uint8_t last[DIGEST_MAX_SIZE];

    use_key(&keyed, kind, password, password_size);

    struct digest inner = keyed.inner;

    digest_add(&inner, salt, salt_size);
    digest_add(&inner, first, sizeof(first));
    finish_keyed(&keyed, &inner, last);
    memcpy(hash, last, kind->size);

    for (int64_t i = 1; i < rounds; i++) {
        inner = keyed.inner;
        digest_add(&inner, last, kind->size);
        finish_keyed(&keyed, &inner, last);

        for (size_t j = 0; j < kind->size; j++)
            hash[j] ^= last[j];
    }
}
#pragma endregion
