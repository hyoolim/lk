#include "lib.h"
#include "text.h"

// type
static MADI_OBJ_DEFMARKFUNC(mark_list) {
    VEC_EACH_PTR(RAW_VEC(self), i, v, if (!IS_DIRECT(v)) mark(v));
    mark(MADI_OBJ(madi_list_get_hold(self)));
}

void madi_list_type_init(madi_vm_t *vm) {
    vm->t_list = madi_obj_alloc_type(vm->t_seq, sizeof(struct madi_held_list));
    vec_fin(VEC(vm->t_list));
    vec_init(VEC(vm->t_list), sizeof(madi_obj_t *), 16);
    madi_obj_set_mark_func(vm->t_list, mark_list);
}

// new
madi_list_t *madi_list_new(madi_vm_t *vm) {
    return MADI_VEC(madi_obj_alloc(vm->t_list));
}

madi_list_t *madi_list_new_from_darray(madi_vm_t *vm, vec_t *from) {
    madi_list_t *self = madi_list_new(vm);
    vec_assign(VEC(self), from);
    return self;
}

// update
// Returns the position from the start, and fills up a list that doesn't reach it yet with Nil
static int reach(madi_list_t *self, madi_num_t *index) {
    int at = CSIZE(index), length = VEC_COUNT(RAW_VEC(self));

    if (at < -length)
        madi_vm_raise_cstr(VM, "Cannot change an item before the start of the list");

    if (at < 0)
        return at + length;

    if (length < at)
        madi_list_check_item(MADI_OBJ(self), NIL);

    while (VEC_COUNT(RAW_VEC(self)) < at)
        vec_ptr_push(RAW_VEC(self), NIL);

    return at;
}

void madi_list_insert_num_obj(madi_list_t *self, madi_num_t *index, madi_obj_t *value) {
    madi_obj_check_change(MADI_OBJ(self));
    madi_list_check_item(MADI_OBJ(self), value);
    vec_ptr_insert(VEC(self), reach(self, index), madi_obj_add_ref(MADI_OBJ(self), value));
}

void madi_list_remove_num(madi_list_t *self, madi_num_t *index) {
    madi_obj_check_change(MADI_OBJ(self));
    if (vec_ptr_get(VEC(self), CSIZE(index)) == NULL)
        madi_vm_raise_cstr(VM, "Cannot remove an item that isn't there");

    vec_ptr_remove(VEC(self), CSIZE(index));
}

void madi_list_set_num_obj(madi_list_t *self, madi_num_t *index, madi_obj_t *value) {
    madi_obj_check_change(MADI_OBJ(self));
    madi_list_check_item(MADI_OBJ(self), value);
    vec_ptr_set(RAW_VEC(self), reach(self, index), madi_obj_add_ref(MADI_OBJ(self), value));
}

void madi_list_set_num_num_list(madi_list_t *self, madi_num_t *from, madi_num_t *to, madi_list_t *list) {
    madi_obj_check_change(MADI_OBJ(self));
    madi_seq_check_range(MADI_OBJ(self), CSIZE(from), CSIZE(to));
    VEC_EACH_PTR(VEC(list), i, v, {
        madi_list_check_item(MADI_OBJ(self), v);
        madi_obj_add_ref(MADI_OBJ(self), v);
    });
    vec_set_range(VEC(self), CSIZE(from), CSIZE(to), VEC(list));
}

// info
static bool add_text(madi_vm_t *vm, vec_t *to, madi_obj_t *v) {
    if (IS_CHAR(v)) {
        text_push(to, TO_CHAR(v));
        return true;
    }

    if (!IS_DIRECT(v) && !madi_obj_is_only_named(v))
        return false;

    if (IS_DIRECT(v) || v->o.view == vm->t_int->o.view) {
        char digits[NUM_CSTR_SIZE];

        num_to_cstr(IS_DIRECT(v) ? num_from_int(TO_INT(v)) : MADI_NUMBER(v)->data, digits);

        for (char *c = digits; *c != '\0'; c++)
            text_push(to, (uint8_t)*c);

        return true;
    }

    if (v->o.view == vm->t_char->o.view)
        text_push(to, CHAR(v));
    else if (v->o.view == vm->t_str->o.view)
        text_concat(to, VEC(v));
    else
        return false;

    return true;
}

madi_obj_t *madi_list_at_num(madi_list_t *self, madi_num_t *index) {
    int at = CSIZE(index), length = VEC_COUNT(RAW_VEC(self));
    madi_obj_t *value = vec_ptr_get(RAW_VEC(self), at);

    if (IS_DIRECT(value))
        vec_ptr_set(RAW_VEC(self), at < 0 ? at + length : at, value = madi_obj_new_from_direct(MADI_OBJ(self), value));

    return value != NULL ? value : NIL;
}

// The items as one text, or Nil if they aren't all something that's quick to write
static void join_list_obj(madi_obj_t *self, madi_scope_t *local) {
    madi_obj_t *between = ARG(0);

    if (self->o.slots != NULL || self->o.view != VM->t_list->o.view ||
        (between->o.view != VM->t_str->o.view && between->o.view != VM->t_char->o.view))
        RETURN(NIL);

    madi_str_t *text = madi_str_new(VM);

    VEC_EACH_PTR(VEC(self), i, v, {
        if ((i > 0 && !add_text(VM, VEC(text), between)) || !add_text(VM, VEC(text), v))
            RETURN(NIL);
    });
    RETURN(text);
}

void madi_list_flatten(madi_obj_t *self, madi_scope_t *local) {
    madi_scope_t *caller = local->caller;
    if (!VEC_ISINIT(&caller->stack))
        vec_ptr_init(&caller->stack);
    vec_concat(&caller->stack, VEC(self));
}

// bind all c funcs to madi equiv
void madi_list_lib_init(madi_vm_t *vm) {
    madi_obj_t *list = vm->t_list, *obj = vm->t_obj, *num = vm->t_num;
    madi_global_set("List", list);

    // update
    madi_obj_set_cfunc_cvoid(list, "insert!", madi_list_insert_num_obj, num, obj, NULL);
    madi_obj_set_cfunc_cvoid(list, "remove!", madi_list_remove_num, num, NULL);
    madi_obj_set_cfunc_cvoid(list, "set!", madi_list_set_num_obj, num, obj, NULL);
    madi_obj_set_cfunc_cvoid(list, "set!", madi_list_set_num_num_list, num, num, list, NULL);

    // info
    madi_obj_set_cfunc_creturn(list, "at", madi_list_at_num, num, NULL);
    madi_func_set_basic(list, "at", MADI_BASIC_AT, false);
    madi_obj_set_cfunc_madi(list, "_join", join_list_obj, obj, NULL);
    madi_obj_set_cfunc_madi(list, "*", madi_list_flatten, NULL);
}
