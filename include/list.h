#ifndef MADI_LIST_H
#define MADI_LIST_H
#include "types.h"

// type
void madi_list_type_init(madi_vm_t *vm);
void madi_list_lib_init(madi_vm_t *vm);

// new
madi_list_t *madi_list_new(madi_vm_t *vm);
madi_list_t *madi_list_new_from_darray(madi_vm_t *vm, vec_t *from);

// update
void madi_list_insert(madi_list_t *self, madi_num_t *index, madi_obj_t *value);
madi_obj_t *madi_list_remove(madi_list_t *self, madi_num_t *index);
void madi_list_set(madi_list_t *self, madi_num_t *index, madi_obj_t *value);
void madi_list_set_range(madi_list_t *self, madi_num_t *start, madi_num_t *length, madi_list_t *list);

// info
madi_obj_t *madi_list_at(madi_list_t *self, madi_num_t *index);
void madi_list_flatten(madi_obj_t *self, madi_scope_t *local);
#endif
