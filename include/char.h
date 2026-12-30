#ifndef MADI_CHAR_H
#define MADI_CHAR_H
#include "types.h"

// type
struct madi_char {
    struct madi_common o;
    uint32_t data;
};

// init
void madi_char_type_init(madi_vm_t *vm);
void madi_char_lib_init(madi_vm_t *vm);

// new
madi_char_t *madi_char_new(madi_vm_t *vm, uint32_t data);

// info
madi_num_t *madi_char_compare_char(madi_obj_t *self, madi_char_t *other);
madi_str_t *madi_char_to_str(madi_obj_t *self);
#endif
