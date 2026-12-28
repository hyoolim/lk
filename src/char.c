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
static lk_obj_t *replace_char(lk_obj_t *self, lk_scope_t *local, uint32_t data) {
    lk_obj_t *new = lk_obj_clone(self);

    CHAR(new) = data;
    lk_scope_replace_last_read(local->caller, self, new);
    return new;
}

static void addB_ch_num(lk_obj_t *self, lk_scope_t *local) {
    lk_num_t *other = LK_NUMBER(ARG(0));

    if (CNUMBER(other) > UINT32_MAX - CHAR(self))
        lk_vm_raise_cstr(VM, "Will overflow");

    RETURN(replace_char(self, local, (uint32_t)(CHAR(self) + CNUMBER(other))));
}

static void subtractB_ch_ch(lk_obj_t *self, lk_scope_t *local) {
    RETURN(replace_char(self, local, CHAR(self) - CHAR(ARG(0))));
}

static void subtractB_ch_num(lk_obj_t *self, lk_scope_t *local) {
    lk_num_t *other = LK_NUMBER(ARG(0));

    if (CNUMBER(other) > CHAR(self))
        lk_vm_raise_cstr(VM, "Will underflow");

    RETURN(replace_char(self, local, (uint32_t)(CHAR(self) - CNUMBER(other))));
}

// info
lk_num_t *lk_char_compare_char(lk_obj_t *self, lk_char_t *other) {
    return lk_num_new(VM, CHAR(self) - CHAR(other));
}

lk_str_t *lk_char_to_str(lk_obj_t *self) {
    lk_str_t *str = lk_str_new(VM);
    vec_str_set(VEC(str), 0, CHAR(self));
    return str;
}

// bind all c funcs to lk equiv
void lk_char_lib_init(lk_vm_t *vm) {
    lk_obj_t *ch = vm->t_char, *num = vm->t_num;
    lk_global_set("Character", ch);

    // update
    lk_obj_set_cfunc_lk(ch, "+=", addB_ch_num, num, NULL);
    lk_obj_set_cfunc_lk(ch, "-=", subtractB_ch_ch, ch, NULL);
    lk_obj_set_cfunc_lk(ch, "-=", subtractB_ch_num, num, NULL);

    // info
    lk_obj_set_cfunc_creturn(ch, "<=>", lk_char_compare_char, ch, NULL);
    lk_obj_set_cfunc_creturn(ch, "toString", lk_char_to_str, NULL);
}
