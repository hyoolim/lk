#include "extex.h"

// ext map - types
static void alloc_extex(madi_obj_t *self, madi_obj_t *parent) {
    MADI_EXTEX(self)->x = MADI_EXTEX(parent)->x;
    MADI_EXTEX(self)->y = MADI_EXTEX(parent)->y;
}

static MADI_OBJ_DEF_MARK_FUNC(mark_extex) {
    mark(MADI_OBJ(MADI_EXTEX(self)->x));
    mark(MADI_OBJ(MADI_EXTEX(self)->y));
}

// ext map - funcs
static void init_extex_num_num(madi_obj_t *self, madi_scope_t *local) {
    MADI_EXTEX(self)->x = MADI_NUM(madi_obj_add_ref(self, MADI_ARG(0)));
    MADI_EXTEX(self)->y = MADI_NUM(madi_obj_add_ref(self, MADI_ARG(1)));
    MADI_RETURN(self);
}

static void add_extex(madi_obj_t *self, madi_scope_t *local) {
    num_t sum;

    if (!num_add(MADI_EXTEX(self)->x->data, MADI_EXTEX(self)->y->data, &sum))
        madi_vm_raise_cstr(MADI_VM, "Result is too big for an Integer");

    MADI_RETURN(madi_num_new(MADI_VM, sum));
}

void madi_extex_libinit(madi_vm_t *vm) {
    madi_obj_t *extex = madi_obj_alloc_type(vm->t_obj, sizeof(madi_extex_t));

    MADI_EXTEX(extex)->x = MADI_EXTEX(extex)->y = madi_num_new_from_int(vm, 0);
    madi_obj_add_ref(extex, MADI_OBJ(MADI_EXTEX(extex)->x));
    madi_obj_set_alloc_func(extex, alloc_extex);
    madi_obj_set_mark_func(extex, mark_extex);
    madi_global_set("ExtensionExample", extex);
    madi_obj_set_cfield(extex, "x", vm->t_num, offsetof(madi_extex_t, x));
    madi_obj_set_cfield(extex, "y", vm->t_num, offsetof(madi_extex_t, y));
    madi_obj_set_cfunc_madi(extex, "_init!", init_extex_num_num, vm->t_num, vm->t_num, NULL);
    madi_obj_set_cfunc_madi(extex, "add", add_extex, NULL);
}
