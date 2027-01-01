// Hashes, and bytes as text. The words for them are in stdlib/init.madi
#include "lib.h"
#include "rt/digest.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define BYTES(v) ((const uint8_t *)MADI_SEQ_DATA(v)->first)
#define SIZE(v) ((size_t)VEC_COUNT(MADI_SEQ_DATA(v)))

#pragma region hash
static void sha256_hash_str(madi_obj_t *self, madi_scope_t *local) {
    struct sha256 sha;
    uint8_t hash[SHA256_SIZE];

    sha256_init(&sha);
    sha256_add(&sha, BYTES(MADI_ARG(0)), SIZE(MADI_ARG(0)));
    sha256_finish(&sha, hash);
    MADI_RETURN(madi_str_new_from_data(MADI_VM, hash, SHA256_SIZE));
}

static void hmac_hash_str_str(madi_obj_t *self, madi_scope_t *local) {
    uint8_t hash[SHA256_SIZE];

    sha256_hmac(BYTES(MADI_ARG(1)), SIZE(MADI_ARG(1)), BYTES(MADI_ARG(0)), SIZE(MADI_ARG(0)), hash);
    MADI_RETURN(madi_str_new_from_data(MADI_VM, hash, SHA256_SIZE));
}

static const struct digest_kind *find_kind(madi_obj_t *name) {
    const struct digest_kind *kind = digest_find(MADI_STR_TO_CSTR(name));

    if (kind == NULL)
        madi_vm_raise_cstr(MADI_VM_OF(name), "A hash is 'md5', 'sha1', 'sha256' or 'sha512', not %s", name);

    return kind;
}

// These take the name of a hash and give bytes
static void digest_hash_str_str(madi_obj_t *self, madi_scope_t *local) {
    const struct digest_kind *kind = find_kind(MADI_ARG(0));
    struct digest digest;
    uint8_t hash[DIGEST_MAX_SIZE];

    digest_init(&digest, kind);
    digest_add(&digest, BYTES(MADI_ARG(1)), SIZE(MADI_ARG(1)));
    digest_finish(&digest, hash);
    MADI_RETURN(madi_str_new_from_data(MADI_VM, hash, (int)kind->size));
}

static void hmac_bytes_hash_str_str_str(madi_obj_t *self, madi_scope_t *local) {
    const struct digest_kind *kind = find_kind(MADI_ARG(0));
    uint8_t hash[DIGEST_MAX_SIZE];

    digest_hmac(kind, BYTES(MADI_ARG(2)), SIZE(MADI_ARG(2)), BYTES(MADI_ARG(1)), SIZE(MADI_ARG(1)), hash);
    MADI_RETURN(madi_str_new_from_data(MADI_VM, hash, (int)kind->size));
}

// A server says how many rounds, so there's a limit that no real one comes close to
static void pbkdf2_hash_str_str_str_int(madi_obj_t *self, madi_scope_t *local) {
    const struct digest_kind *kind = find_kind(MADI_ARG(0));
    int64_t rounds = MADI_NUM(MADI_ARG(3))->data.i;
    uint8_t hash[DIGEST_MAX_SIZE];

    if (rounds < 1 || rounds > 10000000)
        madi_vm_raise_cstr(MADI_VM, "pbkdf2 needs from 1 to 10000000 rounds");

    digest_pbkdf2(kind, BYTES(MADI_ARG(1)), SIZE(MADI_ARG(1)), BYTES(MADI_ARG(2)), SIZE(MADI_ARG(2)), rounds, hash);
    MADI_RETURN(madi_str_new_from_data(MADI_VM, hash, (int)kind->size));
}

// Takes as long for a wrong first byte as for a wrong last one. Otherwise someone who tries many could find out what's
// right, one byte after the other
static void sameQuestion_hash_str_str(madi_obj_t *self, madi_scope_t *local) {
    size_t size = SIZE(MADI_ARG(0));
    volatile uint8_t different = size != SIZE(MADI_ARG(1));

    if (!different) {
        for (size_t i = 0; i < size; i++)
            different |= BYTES(MADI_ARG(0))[i] ^ BYTES(MADI_ARG(1))[i];
    }

    MADI_RETURN(different ? MADI_VM->t_false : MADI_VM->t_true);
}
#pragma endregion

#pragma region text
static const char hex_digits[] = "0123456789abcdef";
static const char digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
static const char url_digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";

static void write_hex_str(madi_obj_t *self, madi_scope_t *local) {
    madi_str_t *result = madi_str_new(MADI_VM);

    for (size_t i = 0; i < SIZE(MADI_ARG(0)); i++) {
        vec_str_push(MADI_SEQ_DATA(result), hex_digits[BYTES(MADI_ARG(0))[i] >> 4]);
        vec_str_push(MADI_SEQ_DATA(result), hex_digits[BYTES(MADI_ARG(0))[i] & 15]);
    }

    MADI_RETURN(result);
}

static int hex_value(uint8_t c) {
    return '0' <= c && c <= '9' ? c - '0' : 'a' <= (c | 32) && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1;
}

// Nil if it's something else
static void read_hex_str(madi_obj_t *self, madi_scope_t *local) {
    if (SIZE(MADI_ARG(0)) % 2 != 0)
        MADI_RETURN(MADI_NIL);

    madi_str_t *result = madi_str_new(MADI_VM);

    for (size_t i = 0; i < SIZE(MADI_ARG(0)); i += 2) {
        int high = hex_value(BYTES(MADI_ARG(0))[i]), low = hex_value(BYTES(MADI_ARG(0))[i + 1]);

        if (high < 0 || low < 0)
            MADI_RETURN(MADI_NIL);

        vec_str_push(MADI_SEQ_DATA(result), (uint8_t)(high << 4 | low));
    }

    MADI_RETURN(result);
}

static void write_base64(madi_obj_t *self, madi_scope_t *local, const char *letters, bool is_padded) {
    const uint8_t *from = BYTES(MADI_ARG(0));
    madi_str_t *result = madi_str_new(MADI_VM);
    size_t size = SIZE(MADI_ARG(0));

    for (size_t i = 0; i < size; i += 3) {
        uint32_t group = (uint32_t)from[i] << 16 | (i + 1 < size ? (uint32_t)from[i + 1] << 8 : 0) |
                         (i + 2 < size ? from[i + 2] : 0);

        for (size_t j = 0; j < 4; j++) {
            if (i + j <= size)
                vec_str_push(MADI_SEQ_DATA(result), (uint8_t)letters[group >> (18 - 6 * j) & 63]);

            else if (is_padded)
                vec_str_push(MADI_SEQ_DATA(result), '=');
        }
    }

    MADI_RETURN(result);
}

static void write_base64_str(madi_obj_t *self, madi_scope_t *local) {
    write_base64(self, local, digits, true);
}

static void write_url_base64_str(madi_obj_t *self, madi_scope_t *local) {
    write_base64(self, local, url_digits, false);
}

static int base64_value(uint8_t c) {
    return 'A' <= c && c <= 'Z'   ? c - 'A'
           : 'a' <= c && c <= 'z' ? c - 'a' + 26
           : '0' <= c && c <= '9' ? c - '0' + 52
           : c == '+' || c == '-' ? 62
           : c == '/' || c == '_' ? 63
                                  : -1;
}

// Nil if it's something else. Only one text gives the same bytes, apart from lines, the two alphabets and whether
// there's a = at the end
static void read_base64_str(madi_obj_t *self, madi_scope_t *local) {
    madi_str_t *result = madi_str_new(MADI_VM);
    size_t count = 0, ends = 0;
    uint32_t group = 0;

    for (size_t i = 0; i < SIZE(MADI_ARG(0)); i++) {
        uint8_t c = BYTES(MADI_ARG(0))[i];

        if (c == '\n' || c == '\r')
            continue;

        if (c == '=') {
            ends++;
            continue;
        }

        int value = base64_value(c);

        if (value < 0 || ends > 0)
            MADI_RETURN(MADI_NIL);

        group = group << 6 | (uint32_t)value;

        // Six bits each, so all but the first in a group of four complete a byte
        if (count++ % 4 != 0) {
            int left = (int)(6 * count % 8);

            vec_str_push(MADI_SEQ_DATA(result), (uint8_t)(group >> left));
            group &= (1u << left) - 1;
        }
    }

    // What's left of the last one has to be 0
    if (count % 4 == 1 || group != 0 || (ends > 0 && (ends > 2 || (count + ends) % 4 != 0)))
        MADI_RETURN(MADI_NIL);

    MADI_RETURN(result);
}
#pragma endregion

// Bytes that nobody can guess, from the operating system. Phones don't have getentropy, or only newer ones
static bool fill_random(uint8_t *bytes, size_t size) {
#if defined(__APPLE__) || defined(__ANDROID__)
    arc4random_buf(bytes, size);
    return true;
#else
    return getentropy(bytes, size) == 0;
#endif
}

static void random_bytes_vm_num(madi_obj_t *self, madi_scope_t *local) {
    enum { MOST_AT_ONCE = 256, MOST = 1 << 20 };
    int left = MADI_NUM_TO_INDEX(MADI_ARG(0));

    if (left < 0 || left > MOST)
        madi_vm_raise_cstr(MADI_VM, "Random bytes have to be from 0 to 1048576");

    madi_str_t *result = madi_str_new(MADI_VM);
    uint8_t bytes[MOST_AT_ONCE];

    while (left > 0) {
        int part = left < MOST_AT_ONCE ? left : MOST_AT_ONCE;

        if (!fill_random(bytes, (size_t)part))
            madi_vm_raise_cstr(
                MADI_VM, "Cannot get random bytes: %s", madi_str_new_from_cstr(MADI_VM, strerror(errno)));

        for (int i = 0; i < part; i++)
            vec_str_push(MADI_SEQ_DATA(result), bytes[i]);

        left -= part;
    }

    MADI_RETURN(result);
}

void madi_encode_lib_init(madi_vm_t *vm) {
    madi_obj_t *hash = madi_obj_alloc(vm->t_obj), *hex = madi_obj_alloc(vm->t_obj), *base64 = madi_obj_alloc(vm->t_obj);
    madi_obj_t *str = vm->t_str;

    madi_global_set("Hash", hash);
    madi_obj_set_cfunc_madi(hash, "_sha256", sha256_hash_str, str, NULL);
    madi_obj_set_cfunc_madi(hash, "_hmac", hmac_hash_str_str, str, str, NULL);
    madi_obj_set_cfunc_madi(hash, "_digest", digest_hash_str_str, str, str, NULL);
    madi_obj_set_cfunc_madi(hash, "_hmac_bytes", hmac_bytes_hash_str_str_str, str, str, str, NULL);
    madi_obj_set_cfunc_madi(hash, "_pbkdf2", pbkdf2_hash_str_str_str_int, str, str, str, vm->t_int, NULL);
    madi_obj_set_cfunc_madi(hash, "same?", sameQuestion_hash_str_str, str, str, NULL);

    madi_global_set("Hex", hex);
    madi_obj_set_cfunc_madi(hex, "write", write_hex_str, str, NULL);
    madi_obj_set_cfunc_madi(hex, "_read", read_hex_str, str, NULL);

    madi_global_set("Base64", base64);
    madi_obj_set_cfunc_madi(base64, "write", write_base64_str, str, NULL);
    madi_obj_set_cfunc_madi(base64, "write_url", write_url_base64_str, str, NULL);
    madi_obj_set_cfunc_madi(base64, "_read", read_base64_str, str, NULL);

    madi_obj_set_cfunc_result(hash, vm->t_bool, "same?", NULL);
    madi_obj_set_cfunc_result(hex, str, "write", NULL);
    madi_obj_set_cfunc_result(base64, str, "write", "write_url", NULL);

    madi_obj_set_cfunc_madi(vm->t_vm, "random bytes", random_bytes_vm_num, vm->t_num, NULL);
}
