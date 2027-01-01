#ifndef MADI_NUM_H
#define MADI_NUM_H
#include "types.h"

// type
struct madi_num {
    struct madi_common o;
    num_t data;
};

// ext map
void madi_num_type_init(madi_vm_t *vm);
void madi_num_lib_init(madi_vm_t *vm);

// new
madi_num_t *madi_num_new(madi_vm_t *vm, num_t num);
madi_num_t *madi_num_new_from_int(madi_vm_t *vm, int64_t i);
madi_num_t *madi_num_new_from_double(madi_vm_t *vm, double d);
madi_num_t *madi_num_new_from_str(madi_str_t *str);

// info
int madi_num_to_index(madi_num_t *self);
madi_str_t *madi_num_to_str(madi_num_t *self);
#endif
