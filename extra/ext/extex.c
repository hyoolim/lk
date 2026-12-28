#include "extex.h"

// ext map - types
static void alloc_extex(lk_obj_t *self, lk_obj_t *parent) {
    LK_EXTEX(self)->x = LK_EXTEX(parent)->x;
    LK_EXTEX(self)->y = LK_EXTEX(parent)->y;
}

static LK_OBJ_DEFMARKFUNC(mark_extex) {
    mark(LK_OBJ(LK_EXTEX(self)->x));
    mark(LK_OBJ(LK_EXTEX(self)->y));
}

// ext map - funcs
static void init_extex_num_num(lk_obj_t *self, lk_scope_t *local) {
    LK_EXTEX(self)->x = LK_NUMBER(lk_obj_add_ref(self, ARG(0)));
    LK_EXTEX(self)->y = LK_NUMBER(lk_obj_add_ref(self, ARG(1)));
    RETURN(self);
}

static void add_extex(lk_obj_t *self, lk_scope_t *local) {
    num_t sum;

    if (!num_add(LK_EXTEX(self)->x->data, LK_EXTEX(self)->y->data, &sum))
        lk_vm_raise_cstr(VM, "Result is too big for an Integer");

    RETURN(lk_num_new(VM, sum));
}

void lk_extex_libinit(lk_vm_t *vm) {
    lk_obj_t *extex = lk_obj_alloc_type(vm->t_obj, sizeof(lk_extex_t));

    LK_EXTEX(extex)->x = LK_EXTEX(extex)->y = lk_num_new_from_int(vm, 0);
    lk_obj_add_ref(extex, LK_OBJ(LK_EXTEX(extex)->x));
    lk_obj_set_alloc_func(extex, alloc_extex);
    lk_obj_set_mark_func(extex, mark_extex);
    lk_global_set("ExtensionExample", extex);
    lk_obj_set_cfield(extex, "x", vm->t_num, offsetof(lk_extex_t, x));
    lk_obj_set_cfield(extex, "y", vm->t_num, offsetof(lk_extex_t, y));
    lk_obj_set_cfunc_lk(extex, "init!", init_extex_num_num, vm->t_num, vm->t_num, NULL);
    lk_obj_set_cfunc_lk(extex, "add", add_extex, NULL);
}
