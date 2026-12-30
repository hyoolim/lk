#include "lib.h"

// type
static void free_cptr(madi_obj_t *self) {
    madi_cptr_t *cptr = MADI_CPTR(self);

    if (cptr->free_func != NULL && cptr->ptr != NULL)
        cptr->free_func(cptr->ptr);
}

void madi_cptr_type_init(madi_vm_t *vm) {
    vm->t_cptr = madi_obj_alloc_type(vm->t_obj, sizeof(madi_cptr_t));
    madi_obj_set_free_func(vm->t_cptr, free_cptr);
}

// new
madi_cptr_t *madi_cptr_new(madi_vm_t *vm, void *ptr, madi_cptr_free_func_t *free_func) {
    madi_cptr_t *self = MADI_CPTR(madi_obj_alloc(vm->t_cptr));

    self->ptr = ptr;
    self->free_func = free_func;
    return self;
}

// madi methods
static void Dnull_q_cptr(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(MADI_CPTR(self)->ptr == NULL ? MADI_TRUE : MADI_FALSE);
}

static void Daddress_cptr(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(madi_num_new_from_int(MADI_VM, (int64_t)(uintptr_t)MADI_CPTR(self)->ptr));
}

// bind all c funcs to madi equiv
void madi_cptr_lib_init(madi_vm_t *vm) {
    madi_obj_t *cptr = vm->t_cptr;

    madi_global_set("CPointer", cptr);

    madi_obj_set_cfunc_madi(cptr, "null?", Dnull_q_cptr, NULL);
    madi_obj_set_cfunc_madi(cptr, "address", Daddress_cptr, NULL);
}
