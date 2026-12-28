#ifndef LK_NUMBER_H
#define LK_NUMBER_H
#include "types.h"

// type
struct lk_num {
    struct lk_common o;
    num_t data;
};

// ext map
void lk_num_type_init(lk_vm_t *vm);
void lk_num_lib_init(lk_vm_t *vm);

// new
lk_num_t *lk_num_new(lk_vm_t *vm, num_t num);
lk_num_t *lk_num_new_from_int(lk_vm_t *vm, int64_t i);
lk_num_t *lk_num_new_from_double(lk_vm_t *vm, double d);
lk_num_t *lk_num_new_from_str(lk_str_t *str);

// info
int lk_num_to_index(lk_num_t *self);
#endif
