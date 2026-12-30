#include "lib.h"

// type
static void alloc_ch(lk_obj_t *self, lk_obj_t *parent) {
    CHAR(self) = CHAR(parent);
}

void lk_char_type_init(lk_vm_t *vm) {
    vm->t_char = lk_obj_alloc_type(vm->t_obj, sizeof(lk_char_t));
    lk_obj_set_alloc_func(vm->t_char, alloc_ch);
}

// new
lk_char_t *lk_char_new(lk_vm_t *vm, uint32_t data) {
    lk_char_t *self = LK_CHAR(lk_obj_alloc(vm->t_char));
    CHAR(self) = data;
    return self;
}

// update
// Same as numbers, characters can be shared by many slots
static lk_obj_t *replace_char(lk_obj_t *self, lk_scope_t *local, lk_obj_t *new) {
    if (!lk_scope_replace_last_read(local->caller, new))
        lk_vm_raise_cstr(VM, "Cannot change a value that isn't in a variable, a field, a list or a map");

    return new;
}

static lk_obj_t *move_char(lk_obj_t *self, int64_t by) {
    int64_t data = CHAR(self) + by;

    if (data > TEXT_LAST)
        lk_vm_raise_cstr(VM, "Will overflow");

    if (data < 0)
        lk_vm_raise_cstr(VM, "Will underflow");

    if (!text_is_char(data))
        lk_vm_raise_cstr(VM, "There's no such character");

    lk_obj_t *new = lk_obj_clone(self);

    CHAR(new) = (uint32_t)data;
    return new;
}

static void add_ch_num(lk_obj_t *self, lk_scope_t *local) {
    RETURN(move_char(self, CSIZE(ARG(0))));
}

static void subtract_ch_num(lk_obj_t *self, lk_scope_t *local) {
    RETURN(move_char(self, -(int64_t)CSIZE(ARG(0))));
}

static void addB_ch_num(lk_obj_t *self, lk_scope_t *local) {
    RETURN(replace_char(self, local, move_char(self, CSIZE(ARG(0)))));
}

static void subtractB_ch_ch(lk_obj_t *self, lk_scope_t *local) {
    RETURN(replace_char(self, local, move_char(self, -(int64_t)CHAR(ARG(0)))));
}

static void subtractB_ch_num(lk_obj_t *self, lk_scope_t *local) {
    RETURN(replace_char(self, local, move_char(self, -(int64_t)CSIZE(ARG(0)))));
}

// info
static void subtract_ch_ch(lk_obj_t *self, lk_scope_t *local) {
    RETURN(lk_num_new_from_int(VM, (int64_t)CHAR(self) - CHAR(ARG(0))));
}

lk_num_t *lk_char_compare_char(lk_obj_t *self, lk_char_t *other) {
    return lk_num_new_from_int(VM, (CHAR(self) > CHAR(other)) - (CHAR(self) < CHAR(other)));
}

lk_str_t *lk_char_to_str(lk_obj_t *self) {
    lk_str_t *str = lk_str_new(VM);
    text_push(VEC(str), CHAR(self));
    return str;
}

// bind all c funcs to madi equiv
void lk_char_lib_init(lk_vm_t *vm) {
    lk_obj_t *ch = vm->t_char, *num = vm->t_num;
    lk_global_set("Character", ch);

    // update
    lk_obj_set_cfunc_lk(ch, "-", subtract_ch_ch, ch, NULL);
    lk_obj_set_cfunc_lk(ch, "-", subtract_ch_num, num, NULL);
    lk_obj_set_cfunc_lk(ch, "+", add_ch_num, num, NULL);
    lk_obj_set_cfunc_lk(ch, "+=", addB_ch_num, num, NULL);
    lk_obj_set_cfunc_lk(ch, "-=", subtractB_ch_ch, ch, NULL);
    lk_obj_set_cfunc_lk(ch, "-=", subtractB_ch_num, num, NULL);

    // info
    lk_obj_set_cfunc_creturn(ch, "<=>", lk_char_compare_char, ch, NULL);
    lk_func_set_basic(ch, "<=>", LK_BASIC_CMP, false);
    lk_obj_set_cfunc_creturn(ch, "toString", lk_char_to_str, NULL);

    // What they give
    lk_obj_set_cfunc_result(ch, vm->t_char, "+", NULL);
    lk_obj_set_cfunc_result(ch, vm->t_int, "<=>", NULL);
    lk_obj_set_cfunc_result(ch, vm->t_str, "toString", NULL);
}
