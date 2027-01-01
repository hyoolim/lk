#ifndef MADI_STR_H
#define MADI_STR_H
#include "types.h"

// ext map
void madi_str_type_init(madi_vm_t *vm);
void madi_str_lib_init(madi_vm_t *vm);

// new
madi_str_t *madi_str_new(madi_vm_t *vm);
madi_str_t *madi_str_new_from_darray(madi_vm_t *vm, vec_t *list);
madi_str_t *madi_str_new_from_read(madi_vm_t *vm, vec_t *read);
madi_str_t *madi_str_new_from_data(madi_vm_t *vm, const void *data, int len);
madi_str_t *madi_str_new_from_num(madi_vm_t *vm, num_t num);
madi_str_t *madi_str_new_from_cstr(madi_vm_t *vm, const char *cstr);
madi_str_t *madi_str_share_name(madi_str_t *self);

// update
void madi_str_add_char(madi_obj_t *self, madi_scope_t *local);
void madi_str_set(madi_str_t *self, madi_num_t *at, madi_char_t *replacement);
void madi_str_set_range(madi_str_t *self, madi_num_t *from, madi_num_t *to, madi_str_t *replacement);
void madi_str_unescape(madi_str_t *self);

// info
madi_obj_t *madi_str_at(madi_str_t *self, madi_num_t *at);
madi_obj_t *madi_str_find_char(madi_str_t *self, madi_char_t *pattern, madi_num_t *starting);
madi_obj_t *madi_str_find_charset(madi_str_t *self, madi_charset_t *pattern, madi_num_t *starting);
madi_obj_t *madi_str_find(madi_str_t *self, madi_str_t *pattern, madi_num_t *starting);
madi_charset_t *madi_str_to_charset(madi_str_t *self);
madi_obj_t *madi_str_to_num(madi_str_t *self);
madi_obj_t *madi_str_to_int(madi_str_t *self);
#endif
