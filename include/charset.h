#ifndef MADI_CHARSET_H
#define MADI_CHARSET_H
#include "types.h"

// type
struct madi_charset {
    struct madi_common o;
    charset_t data;
};

// init
void madi_charset_type_init(madi_vm_t *vm);
void madi_charset_lib_init(madi_vm_t *vm);

// new
madi_charset_t *madi_charset_new(madi_vm_t *vm);
void madi_charset_init_str(madi_obj_t *self, madi_str_t *str);

// update
void madi_charset_add_charset(madi_obj_t *self, madi_charset_t *other);
void madi_charset_add_str(madi_obj_t *self, madi_str_t *str);
void madi_charset_negate(madi_obj_t *self);
void madi_charset_subtract_charset(madi_obj_t *self, madi_charset_t *other);
void madi_charset_subtract_str(madi_obj_t *self, madi_str_t *other);

// info
madi_bool_t *madi_charset_has_char(madi_obj_t *self, madi_char_t *achar);
madi_bool_t *madi_charset_has_str(madi_obj_t *self, madi_str_t *str);
madi_str_t *madi_charset_to_str(madi_obj_t *self);
#endif
