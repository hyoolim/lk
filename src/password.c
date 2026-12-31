// Hashes passwords with Argon2id, which is slow and needs memory on purpose, so that trying many of them takes long.
// What programs use is in stdlib/password.madi

// The code of its authors as it is, so that there's nothing to install. It could use more than one thread, but the
// result would be another one. It comes first, since core.c says which functions of the system it needs
#define ARGON2_NO_THREADS
#undef _DEFAULT_SOURCE

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#pragma GCC diagnostic ignored "-Wtype-limits"
#endif

// clang-format off
#include "argon2/core.c"
#include "argon2/argon2.c"
#include "argon2/blake2/blake2b.c"
#include "argon2/encoding.c"
#include "argon2/ref.c"

// clang-format on

#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

#include "lib.h"

enum { HASH_SIZE = 32, MAX_ENCODED = 512, MAX_KIB = 1 << 20, MAX_ROUNDS = 100, MAX_LANES = 16 };

#define BYTES(v) ((const uint8_t *)MADI_SEQ_DATA(v)->first)
#define SIZE(v) ((size_t)VEC_COUNT(MADI_SEQ_DATA(v)))

static noreturn void raise_argon2(madi_vm_t *vm, int code) {
    madi_vm_raise_cstr(vm, "Cannot hash the password: %s", madi_str_new_from_cstr(vm, argon2_error_message(code)));
}

// With a salt, the memory in KiB and how often it goes over that. Returns text such as
// $argon2id$v=19$m=19456,t=2,p=1$...
static void hash_vm_str_str_num_num(madi_obj_t *self, madi_scope_t *local) {
    madi_obj_t *password = MADI_ARG(0), *salt = MADI_ARG(1);
    int memory = MADI_NUM_TO_INDEX(MADI_ARG(2)), rounds = MADI_NUM_TO_INDEX(MADI_ARG(3));
    char encoded[MAX_ENCODED];

    if (memory < 8 || memory > MAX_KIB || rounds < 1 || rounds > MAX_ROUNDS || SIZE(salt) > 64)
        madi_vm_raise_cstr(MADI_VM, "Cannot hash the password with these numbers");

    int code = argon2id_hash_encoded((uint32_t)rounds,
                                     (uint32_t)memory,
                                     1,
                                     BYTES(password),
                                     SIZE(password),
                                     BYTES(salt),
                                     SIZE(salt),
                                     HASH_SIZE,
                                     encoded,
                                     sizeof(encoded));

    if (code != ARGON2_OK)
        raise_argon2(MADI_VM, code);

    MADI_RETURN(madi_str_new_from_cstr(MADI_VM, encoded));
}

// Returns Nil if the text isn't a hash from Argon2
static void check_vm_str_str(madi_obj_t *self, madi_scope_t *local) {
    madi_obj_t *password = MADI_ARG(0), *hash = MADI_ARG(1);
    char encoded[MAX_ENCODED + 1];
    unsigned memory = 0, rounds = 0, lanes = 0;

    if (SIZE(hash) > MAX_ENCODED || memchr(BYTES(hash), 0, SIZE(hash)) != NULL)
        MADI_RETURN(MADI_VM->t_nil);

    memcpy(encoded, BYTES(hash), SIZE(hash));
    encoded[SIZE(hash)] = '\0';
    argon2_type type = strncmp(encoded, "$argon2id$", 10) == 0 ? Argon2_id
                       : strncmp(encoded, "$argon2i$", 9) == 0 ? Argon2_i
                       : strncmp(encoded, "$argon2d$", 9) == 0 ? Argon2_d
                                                               : (argon2_type)-1;
    const char *numbers = strstr(encoded, "$m="), *last = strrchr(encoded, '$');

    // One that asks for a lot of memory or time would stop everything. The last part is at least 16 bytes in Base64,
    // so with less than that the rest is missing, such as in a column that's too short
    if (type == (argon2_type)-1 || numbers == NULL || strlen(last + 1) < 22 ||
        sscanf(numbers, "$m=%9u,t=%9u,p=%9u$", &memory, &rounds, &lanes) != 3 || memory > MAX_KIB ||
        rounds > MAX_ROUNDS || lanes > MAX_LANES)
        MADI_RETURN(MADI_VM->t_nil);

    int code = argon2_verify(encoded, BYTES(password), SIZE(password), type);

    if (code == ARGON2_MEMORY_ALLOCATION_ERROR)
        raise_argon2(MADI_VM, code);

    MADI_RETURN(code == ARGON2_OK                ? MADI_VM->t_true
                : code == ARGON2_VERIFY_MISMATCH ? MADI_VM->t_false
                                                 : MADI_VM->t_nil);
}

void madi_password_lib_init(madi_vm_t *vm) {
    madi_obj_set_cfunc_madi(
        vm->t_vm, "hash password", hash_vm_str_str_num_num, vm->t_str, vm->t_str, vm->t_num, vm->t_num, NULL);
    madi_obj_set_cfunc_madi(vm->t_vm, "check password", check_vm_str_str, vm->t_str, vm->t_str, NULL);
}
