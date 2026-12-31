#include "lib.h"
#ifdef __APPLE__
#include <TargetConditionals.h>
#endif

// CMake writes this one, and what builds without it uses -D
#if !defined(MADI_VERSION) && __has_include("madi_version.h")
#include "madi_version.h"
#endif

#ifndef MADI_VERSION
#define MADI_VERSION ""
#endif

// Recordings have these, and people share them. So they only say what kind of machine it is, and nothing that could
// tell one from another
#if defined(__EMSCRIPTEN__)
#define SYSTEM "Browser"
#elif defined(__APPLE__) && TARGET_OS_IPHONE
#define SYSTEM "iOS"
#elif defined(__APPLE__)
#define SYSTEM "macOS"
#elif defined(__ANDROID__)
#define SYSTEM "Android"
#elif defined(__linux__)
#define SYSTEM "Linux"
#else
#define SYSTEM "Unknown"
#endif

#if defined(__wasm__)
#define PROCESSOR "WebAssembly"
#elif defined(__aarch64__)
#define PROCESSOR "ARM"
#elif defined(__x86_64__)
#define PROCESSOR "x86-64"
#else
#define PROCESSOR "unknown"
#endif

void madi_machine_lib_init(madi_vm_t *vm) {
    madi_obj_set_slot_by_cstr(
        vm->t_vm, "machine kind", NULL, MADI_OBJ(madi_str_new_from_cstr(vm, SYSTEM " " PROCESSOR)));

    // When it was made, and its commit. Nil if whoever built it didn't say
    madi_obj_set_slot_by_cstr(vm->t_vm,
                              "madi version",
                              NULL,
                              MADI_VERSION[0] == '\0' ? vm->t_nil : MADI_OBJ(madi_str_new_from_cstr(vm, MADI_VERSION)));
}
