#ifndef LK_DIR_H
#define LK_DIR_H
#include "types.h"

// init
void lk_dir_type_init(lk_vm_t *vm);
void lk_dir_lib_init(lk_vm_t *vm);

// update
void lk_dir_create(lk_obj_t *self);
void lk_dir_work(lk_obj_t *self);

// info
lk_list_t *lk_dir_names(lk_obj_t *self);
#endif
