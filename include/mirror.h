#ifndef LK_MIRROR_H
#define LK_MIRROR_H
#include "types.h"

// type
struct lk_mirror {
    struct lk_common o;
    lk_scope_t *scope; // Has the variables
    lk_scope_t *frame; // Has what's being called, and differs from scope while evaluating arguments
};

// ext map
void lk_mirror_type_init(lk_vm_t *vm);
void lk_mirror_lib_init(lk_vm_t *vm);

// new
lk_mirror_t *lk_mirror_new(lk_vm_t *vm, lk_scope_t *frame);
#endif
