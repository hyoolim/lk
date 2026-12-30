#ifndef MADI_JSON_H
#define MADI_JSON_H
#include "types.h"

// ext map
void madi_json_lib_init(madi_vm_t *vm);

// new
madi_obj_t *madi_json_convert(madi_scope_t *local, madi_str_t *name, madi_obj_t *check, madi_obj_t *v);
#endif
