#ifndef MADI_STR_H
#define MADI_STR_H
#include "obj.h"
#include "vm.h"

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

// A text with one letter, which doesn't need an object while it's only passed around, see MADI_IS_CHAR
madi_obj_t *madi_str_new_from_char(madi_vm_t *vm, uint32_t c);

// update
// A text never changes, except for the code of older recordings. It gets a new one, as numbers do with +=
bool madi_str_is_loose(madi_vm_t *vm, madi_scope_t *scope);
void madi_str_check_change(madi_obj_t *self);
madi_obj_t *madi_str_join(madi_obj_t *self, madi_obj_t *other);
madi_obj_t *madi_str_replace(madi_scope_t *local, madi_obj_t *new);
void madi_str_add_char(madi_obj_t *self, madi_scope_t *local);
void madi_str_unescape(madi_str_t *self);

// A text in the code is the same one every time, since nothing can change it. Other values get a copy
static inline madi_obj_t *madi_str_get_literal(madi_vm_t *vm, madi_obj_t *v) {
    return v->o.view == vm->t_str->o.view && v->o.slots == NULL && !vm->has_loose_text ? v : madi_obj_clone(v);
}

// info
// The letter, if it has only one
bool madi_str_get_char(madi_obj_t *self, uint32_t *c);

madi_obj_t *madi_str_at(madi_str_t *self, madi_num_t *at);
madi_obj_t *madi_str_find_char(madi_str_t *self, madi_char_t *pattern, madi_num_t *starting);
madi_obj_t *madi_str_find_charset(madi_str_t *self, madi_charset_t *pattern, madi_num_t *starting);
madi_obj_t *madi_str_find(madi_str_t *self, madi_str_t *pattern, madi_num_t *starting);
madi_charset_t *madi_str_to_charset(madi_str_t *self);
madi_obj_t *madi_str_to_num(madi_str_t *self);
madi_obj_t *madi_str_to_int(madi_str_t *self);
#endif
