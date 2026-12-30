#ifndef MADI_VEC_H
#define MADI_VEC_H
#include "types.h"

// type
void madi_list_type_init(madi_vm_t *vm);
void madi_list_lib_init(madi_vm_t *vm);

// new
madi_list_t *madi_list_new(madi_vm_t *vm);
madi_list_t *madi_list_new_from_darray(madi_vm_t *vm, vec_t *from);

// update
void madi_list_insert_num_obj(madi_list_t *self, madi_num_t *index, madi_obj_t *value);
void madi_list_remove_num(madi_list_t *self, madi_num_t *index);
void madi_list_set_num_obj(madi_list_t *self, madi_num_t *index, madi_obj_t *value);
void madi_list_set_num_num_list(madi_list_t *self, madi_num_t *from, madi_num_t *to, madi_list_t *list);

// info
madi_obj_t *madi_list_at_num(madi_list_t *self, madi_num_t *index);
void madi_list_flatten(madi_obj_t *self, madi_scope_t *local);
#endif
