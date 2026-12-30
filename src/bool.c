#include "lib.h"

// ext map - types
void madi_bool_type_init(madi_vm_t *vm) {
    vm->t_nil = madi_obj_alloc_type(vm->t_obj, sizeof(madi_obj_t));
    vm->t_bool = madi_obj_alloc_type(vm->t_obj, sizeof(madi_obj_t));
    vm->t_true = madi_obj_alloc(vm->t_bool);
    vm->t_false = madi_obj_alloc(vm->t_bool);
}

// ext map - funcs
void madi_bool_lib_init(madi_vm_t *vm) {
    madi_global_set("Nil", vm->t_nil);
    madi_global_set("Boolean", vm->t_bool);
    madi_global_set("True", vm->t_true);
    madi_global_set("False", vm->t_false);
}
