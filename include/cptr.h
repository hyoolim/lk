#ifndef MADI_CPTR_H
#define MADI_CPTR_H
#include "types.h"

// type
typedef void madi_cptr_free_func_t(void *ptr);

struct madi_cptr {
    struct madi_common o;
    void *ptr;
    madi_cptr_free_func_t *free_func;
};
#define MADI_CPTR(obj) ((madi_cptr_t *)(obj))

// init
void madi_cptr_type_init(madi_vm_t *vm);
void madi_cptr_lib_init(madi_vm_t *vm);

// new
madi_cptr_t *madi_cptr_new(madi_vm_t *vm, void *ptr, madi_cptr_free_func_t *free_func);
#endif
