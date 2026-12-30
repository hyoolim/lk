#include "lib.h"
#include <errno.h>

// type
void madi_err_type_init(madi_vm_t *vm) {
    vm->t_err = madi_obj_alloc_type(vm->t_obj, sizeof(madi_obj_t));
}

// lib
void madi_err_lib_init(madi_vm_t *vm) {
    madi_global_set("Error", vm->t_err);
    madi_global_set("MessageError", madi_err_new(vm, vm->t_err, NULL));
    madi_global_set("NameError", madi_err_new(vm, vm->t_err, NULL));
}

// new
madi_obj_t *madi_err_new(madi_vm_t *vm, madi_obj_t *parent, const char *message) {
    madi_obj_t *self = madi_obj_alloc(parent);

    if (vm->current_instr != NULL)
        madi_obj_set_slot_by_cstr(self, "instr", NULL, MADI_OBJ(vm->current_instr));

    if (message != NULL)
        madi_obj_set_slot_by_cstr(self, "message", NULL, MADI_OBJ(madi_str_new_from_cstr(vm, message)));

    return self;
}
