#ifndef MADI_SHOW_H
#define MADI_SHOW_H
#include "types.h"

// info
madi_str_t *madi_show_readable(madi_obj_t *v);
bool madi_show_is_data(madi_obj_t *v);

// bind all c funcs to madi equiv
void madi_show_lib_init(madi_vm_t *vm);
#endif
