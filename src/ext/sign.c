// Signs with RSA and ES256. The cryptography is the one of the computer, so its updates also fix mistakes in there:
// OpenSSL on Linux, and the Security framework on a Mac. How keys are read and what gets signed is up to
// stdlib/key_signer.madi
#include "lib.h"
#include <dlfcn.h>

#define BYTES(v) ((const uint8_t *)MADI_SEQ_DATA(v)->first)
#define SIZE(v) ((size_t)VEC_COUNT(MADI_SEQ_DATA(v)))

#define DECLARE(result, name, arguments) static result(*name) arguments;

#define FIND(result, name, arguments) \
    if ((*(void **)&name = dlsym(library, #name)) == NULL) \
        return "The library for signing on this computer is too old";

#ifdef __APPLE__
#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>

static const char *load_library(void) {
    return NULL;
}

// Takes a key as Apple's functions read it: PKCS#1 for RSA, and both parts of the public key and the private one for EC
static madi_obj_t *sign(madi_vm_t *vm, bool is_ec, madi_obj_t *key, madi_obj_t *text) {
    CFDataRef data = CFDataCreate(NULL, BYTES(key), (CFIndex)SIZE(key));
    CFDataRef message = CFDataCreate(NULL, BYTES(text), (CFIndex)SIZE(text));
    const void *names[] = {kSecAttrKeyType, kSecAttrKeyClass};
    const void *values[] = {is_ec ? kSecAttrKeyTypeECSECPrimeRandom : kSecAttrKeyTypeRSA, kSecAttrKeyClassPrivate};
    CFDictionaryRef about =
        CFDictionaryCreate(NULL, names, values, 2, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    SecKeyRef private_key = SecKeyCreateWithData(data, about, NULL);
    CFDataRef signature = NULL;
    madi_obj_t *result = NULL;

    if (private_key != NULL)
        signature = SecKeyCreateSignature(private_key,
                                          is_ec ? kSecKeyAlgorithmECDSASignatureMessageX962SHA256
                                                : kSecKeyAlgorithmRSASignatureMessagePKCS1v15SHA256,
                                          message,
                                          NULL);

    if (signature != NULL) {
        result = MADI_OBJ(madi_str_new_from_data(vm, CFDataGetBytePtr(signature), (int)CFDataGetLength(signature)));
        CFRelease(signature);
    }

    if (private_key != NULL)
        CFRelease(private_key);

    CFRelease(about);
    CFRelease(message);
    CFRelease(data);
    return result;
}

#else
typedef struct evp_pkey_st EVP_PKEY;
typedef struct evp_md_ctx_st EVP_MD_CTX;
typedef struct evp_md_st EVP_MD;

// The part of libcrypto that this uses, which has been the same since version 1.1.1
#define CRYPTO_FUNCTIONS(f) \
    f(EVP_PKEY *, d2i_AutoPrivateKey, (EVP_PKEY **, const unsigned char **, long)) \
        f(void, EVP_PKEY_free, (EVP_PKEY *)) f(EVP_MD_CTX *, EVP_MD_CTX_new, (void)) \
            f(void, EVP_MD_CTX_free, (EVP_MD_CTX *)) f(const EVP_MD *, EVP_sha256, (void)) \
                f(int, EVP_DigestSignInit, (EVP_MD_CTX *, void **, const EVP_MD *, void *, EVP_PKEY *)) \
                    f(int, EVP_DigestSign, (EVP_MD_CTX *, unsigned char *, size_t *, const unsigned char *, size_t)) \
                        f(void, ERR_clear_error, (void))

CRYPTO_FUNCTIONS(DECLARE)

static const char *load_library(void) {
    static const char *const names[] = {"libcrypto.so.4", "libcrypto.so.3", "libcrypto.so.1.1", "libcrypto.so"};
    void *library = NULL;

    for (size_t at = 0; library == NULL && at < sizeof(names) / sizeof(*names); at++)
        library = dlopen(names[at], RTLD_NOW | RTLD_LOCAL);

    if (library == NULL)
        return "Signing needs OpenSSL, which isn't on this computer. On Ubuntu, sudo apt install libssl3 adds it";

    CRYPTO_FUNCTIONS(FIND)
    return NULL;
}

// Takes a key in any of the usual forms of DER
static madi_obj_t *sign(madi_vm_t *vm, bool is_ec, madi_obj_t *key, madi_obj_t *text) {
    enum { MOST = 2048 };
    const unsigned char *at = BYTES(key);
    unsigned char signature[MOST];
    size_t size = MOST;
    EVP_PKEY *private_key = d2i_AutoPrivateKey(NULL, &at, (long)SIZE(key));
    EVP_MD_CTX *context = EVP_MD_CTX_new();
    bool is_done = private_key != NULL && context != NULL &&
                   EVP_DigestSignInit(context, NULL, EVP_sha256(), NULL, private_key) == 1 &&
                   EVP_DigestSign(context, signature, &size, BYTES(text), SIZE(text)) == 1;

    (void)is_ec;
    EVP_MD_CTX_free(context);
    EVP_PKEY_free(private_key);
    ERR_clear_error();
    return is_done ? MADI_OBJ(madi_str_new_from_data(vm, signature, (int)size)) : NULL;
}
#endif

// Gives a signature with SHA-256 as the library makes it, or Nil if the key is broken. The first argument says if it's
// for an elliptic curve. Then come the key for OpenSSL, the one for a Mac, and the text
static void sign_signer(madi_obj_t *self, madi_scope_t *local) {
#ifdef __APPLE__
    madi_obj_t *key = MADI_ARG(2);
#else
    madi_obj_t *key = MADI_ARG(1);
#endif
    madi_obj_t *result = sign(MADI_VM, MADI_ARG(0) == MADI_TRUE, key, MADI_ARG(3));

    MADI_RETURN(result != NULL ? result : MADI_NIL);
}

void madi_sign_libinit(madi_vm_t *vm) {
    const char *problem = load_library();

    if (problem != NULL)
        madi_vm_raise_cstr(vm, problem);

    madi_obj_t *signer = madi_obj_alloc(vm->t_obj), *str = vm->t_str;

    madi_global_set("SigningLibrary", signer);
    madi_obj_set_cfunc_madi(signer, "sign", sign_signer, vm->t_bool, str, str, str, NULL);
}
