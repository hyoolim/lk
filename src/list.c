#include "lib.h"

// type
static LK_OBJ_DEFMARKFUNC(mark_list) {
    VEC_EACH_PTR(RAW_VEC(self), i, v, if (!IS_DIRECT(v)) mark(v));
    mark(LK_OBJ(lk_list_get_hold(self)));
}

void lk_list_type_init(lk_vm_t *vm) {
    vm->t_list = lk_obj_alloc_type(vm->t_seq, sizeof(struct lk_held_list));
    vec_fin(VEC(vm->t_list));
    vec_init(VEC(vm->t_list), sizeof(lk_obj_t *), 16);
    lk_obj_set_mark_func(vm->t_list, mark_list);
}

// new
lk_list_t *lk_list_new(lk_vm_t *vm) {
    return LK_VEC(lk_obj_alloc(vm->t_list));
}

lk_list_t *lk_list_new_from_darray(lk_vm_t *vm, vec_t *from) {
    lk_list_t *self = lk_list_new(vm);
    vec_assign(VEC(self), from);
    return self;
}

// update
// Returns the position from the start, and fills up a list that doesn't reach it yet with Nil
static int reach(lk_list_t *self, lk_num_t *index) {
    int at = CSIZE(index), length = VEC_COUNT(RAW_VEC(self));

    if (at < -length)
        lk_vm_raise_cstr(VM, "Cannot change an item before the start of the list");

    if (at < 0)
        return at + length;

    if (length < at)
        lk_list_check_item(LK_OBJ(self), NIL);

    while (VEC_COUNT(RAW_VEC(self)) < at)
        vec_ptr_push(RAW_VEC(self), NIL);

    return at;
}

void lk_list_insert_num_obj(lk_list_t *self, lk_num_t *index, lk_obj_t *value) {
    lk_obj_check_change(LK_OBJ(self));
    lk_list_check_item(LK_OBJ(self), value);
    vec_ptr_insert(VEC(self), reach(self, index), lk_obj_add_ref(LK_OBJ(self), value));
}

void lk_list_remove_num(lk_list_t *self, lk_num_t *index) {
    lk_obj_check_change(LK_OBJ(self));
    if (vec_ptr_get(VEC(self), CSIZE(index)) == NULL)
        lk_vm_raise_cstr(VM, "Cannot remove an item that isn't there");

    vec_ptr_remove(VEC(self), CSIZE(index));
}

void lk_list_set_num_obj(lk_list_t *self, lk_num_t *index, lk_obj_t *value) {
    lk_obj_check_change(LK_OBJ(self));
    lk_list_check_item(LK_OBJ(self), value);
    vec_ptr_set(RAW_VEC(self), reach(self, index), lk_obj_add_ref(LK_OBJ(self), value));
}

void lk_list_set_num_num_list(lk_list_t *self, lk_num_t *from, lk_num_t *to, lk_list_t *list) {
    lk_obj_check_change(LK_OBJ(self));
    lk_seq_check_range(LK_OBJ(self), CSIZE(from), CSIZE(to));
    VEC_EACH_PTR(VEC(list), i, v, {
        lk_list_check_item(LK_OBJ(self), v);
        lk_obj_add_ref(LK_OBJ(self), v);
    });
    vec_set_range(VEC(self), CSIZE(from), CSIZE(to), VEC(list));
}

// info
lk_obj_t *lk_list_at_num(lk_list_t *self, lk_num_t *index) {
    int at = CSIZE(index), length = VEC_COUNT(RAW_VEC(self));
    lk_obj_t *value = vec_ptr_get(RAW_VEC(self), at);

    if (IS_DIRECT(value))
        vec_ptr_set(RAW_VEC(self), at < 0 ? at + length : at, value = lk_obj_new_from_direct(LK_OBJ(self), value));

    return value != NULL ? value : NIL;
}

void lk_list_flatten(lk_obj_t *self, lk_scope_t *local) {
    lk_scope_t *caller = local->caller;
    if (!VEC_ISINIT(&caller->stack))
        vec_ptr_init(&caller->stack);
    vec_concat(&caller->stack, VEC(self));
}

// bind all c funcs to madi equiv
void lk_list_lib_init(lk_vm_t *vm) {
    lk_obj_t *list = vm->t_list, *obj = vm->t_obj, *num = vm->t_num;
    lk_global_set("List", list);

    // update
    lk_obj_set_cfunc_cvoid(list, "insert!", lk_list_insert_num_obj, num, obj, NULL);
    lk_obj_set_cfunc_cvoid(list, "remove!", lk_list_remove_num, num, NULL);
    lk_obj_set_cfunc_cvoid(list, "set!", lk_list_set_num_obj, num, obj, NULL);
    lk_obj_set_cfunc_cvoid(list, "set!", lk_list_set_num_num_list, num, num, list, NULL);

    // info
    lk_obj_set_cfunc_creturn(list, "at", lk_list_at_num, num, NULL);
    lk_func_set_basic(list, "at", LK_BASIC_AT, false);
    lk_obj_set_cfunc_lk(list, "*", lk_list_flatten, NULL);
}
