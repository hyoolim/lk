#ifndef MADI_DL_H
#define MADI_DL_H
#include "types.h"

// init
void madi_dl_type_init(madi_vm_t *vm);
void madi_dl_lib_init(madi_vm_t *vm);

// new
void madi_dl_init_with_path_and_func(madi_obj_t *self, madi_str_t *path, madi_str_t *func_name);

// update
void madi_obj_set_by_cstr(madi_obj_t *parent, const char *k, madi_obj_t *v);
void madi_global_set(const char *k, madi_obj_t *v);
void madi_obj_set_cfield(madi_obj_t *self, const char *k, madi_obj_t *t, size_t offset);
#endif
