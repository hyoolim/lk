#ifndef MADI_MIRROR_H
#define MADI_MIRROR_H
#include "types.h"

// type
struct madi_mirror {
    struct madi_common o;
    madi_scope_t *scope; // Has the variables
    madi_scope_t *world; // Where the code that asked for the mirror belongs, or NULL if it can see everything
    madi_scope_t *frame; // Has what's being called, and differs from scope while evaluating arguments
};

// ext map
void madi_mirror_type_init(madi_vm_t *vm);
void madi_mirror_lib_init(madi_vm_t *vm);

// new
madi_mirror_t *madi_mirror_new(madi_vm_t *vm, madi_scope_t *frame, madi_scope_t *world);
#endif
