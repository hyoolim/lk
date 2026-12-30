#ifndef MADI_ERROR_H
#define MADI_ERROR_H
#include "types.h"

// init
void madi_err_type_init(madi_vm_t *vm);
void madi_err_lib_init(madi_vm_t *vm);

// new
madi_obj_t *madi_err_new(madi_vm_t *vm, madi_obj_t *parent, const char *message);
#endif
