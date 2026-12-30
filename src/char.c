#include "lib.h"

// type
static void alloc_ch(madi_obj_t *self, madi_obj_t *parent) {
    CHAR(self) = CHAR(parent);
}

void madi_char_type_init(madi_vm_t *vm) {
    vm->t_char = madi_obj_alloc_type(vm->t_obj, sizeof(madi_char_t));
    madi_obj_set_alloc_func(vm->t_char, alloc_ch);
}

// new
madi_char_t *madi_char_new(madi_vm_t *vm, uint32_t data) {
    madi_char_t *self = MADI_CHAR(madi_obj_alloc(vm->t_char));
    CHAR(self) = data;
    return self;
}

// update
// Same as numbers, characters can be shared by many slots
static madi_obj_t *replace_char(madi_obj_t *self, madi_scope_t *local, madi_obj_t *new) {
    if (!madi_scope_replace_last_read(local->caller, new))
        madi_vm_raise_cstr(VM, "Cannot change a value that isn't in a variable, a field, a list or a map");

    return new;
}

static madi_obj_t *move_char(madi_obj_t *self, int64_t by) {
    int64_t data = CHAR(self) + by;

    if (data > TEXT_LAST)
        madi_vm_raise_cstr(VM, "Will overflow");

    if (data < 0)
        madi_vm_raise_cstr(VM, "Will underflow");

    if (!text_is_char(data))
        madi_vm_raise_cstr(VM, "There's no such character");

    madi_obj_t *new = madi_obj_clone(self);

    CHAR(new) = (uint32_t)data;
    return new;
}

static void add_ch_num(madi_obj_t *self, madi_scope_t *local) {
    RETURN(move_char(self, CSIZE(ARG(0))));
}

static void subtract_ch_num(madi_obj_t *self, madi_scope_t *local) {
    RETURN(move_char(self, -(int64_t)CSIZE(ARG(0))));
}

static void addB_ch_num(madi_obj_t *self, madi_scope_t *local) {
    RETURN(replace_char(self, local, move_char(self, CSIZE(ARG(0)))));
}

static void subtractB_ch_ch(madi_obj_t *self, madi_scope_t *local) {
    RETURN(replace_char(self, local, move_char(self, -(int64_t)CHAR(ARG(0)))));
}

static void subtractB_ch_num(madi_obj_t *self, madi_scope_t *local) {
    RETURN(replace_char(self, local, move_char(self, -(int64_t)CSIZE(ARG(0)))));
}

// info
static void subtract_ch_ch(madi_obj_t *self, madi_scope_t *local) {
    RETURN(madi_num_new_from_int(VM, (int64_t)CHAR(self) - CHAR(ARG(0))));
}

madi_num_t *madi_char_compare_char(madi_obj_t *self, madi_char_t *other) {
    return madi_num_new_from_int(VM, (CHAR(self) > CHAR(other)) - (CHAR(self) < CHAR(other)));
}

madi_str_t *madi_char_to_str(madi_obj_t *self) {
    madi_str_t *str = madi_str_new(VM);
    text_push(VEC(str), CHAR(self));
    return str;
}

// bind all c funcs to madi equiv
void madi_char_lib_init(madi_vm_t *vm) {
    madi_obj_t *ch = vm->t_char, *num = vm->t_num;
    madi_global_set("Character", ch);

    // update
    madi_obj_set_cfunc_madi(ch, "-", subtract_ch_ch, ch, NULL);
    madi_obj_set_cfunc_madi(ch, "-", subtract_ch_num, num, NULL);
    madi_obj_set_cfunc_madi(ch, "+", add_ch_num, num, NULL);
    madi_obj_set_cfunc_madi(ch, "+=", addB_ch_num, num, NULL);
    madi_obj_set_cfunc_madi(ch, "-=", subtractB_ch_ch, ch, NULL);
    madi_obj_set_cfunc_madi(ch, "-=", subtractB_ch_num, num, NULL);

    // info
    madi_obj_set_cfunc_creturn(ch, "<=>", madi_char_compare_char, ch, NULL);
    madi_func_set_basic(ch, "<=>", MADI_BASIC_CMP, false);
    madi_obj_set_cfunc_creturn(ch, "toString", madi_char_to_str, NULL);

    // What they give
    madi_obj_set_cfunc_result(ch, vm->t_char, "+", NULL);
    madi_obj_set_cfunc_result(ch, vm->t_int, "<=>", NULL);
    madi_obj_set_cfunc_result(ch, vm->t_str, "toString", NULL);
}
