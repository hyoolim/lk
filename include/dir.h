#ifndef MADI_DIR_H
#define MADI_DIR_H
#include "types.h"

// init
void madi_dir_type_init(madi_vm_t *vm);
void madi_dir_lib_init(madi_vm_t *vm);

// update
void madi_dir_create(madi_obj_t *self);
void madi_dir_work(madi_obj_t *self);

// info
madi_list_t *madi_dir_names(madi_obj_t *self);
#endif
