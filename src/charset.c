#include "lib.h"

// type
static void alloc_charset(madi_obj_t *self, madi_obj_t *parent) {
    charset_copy(MADI_CHARSET_DATA(self), MADI_CHARSET_DATA(parent));
}

static void free_charset(madi_obj_t *self) {
    charset_fin(MADI_CHARSET_DATA(self));
}

void madi_charset_type_init(madi_vm_t *vm) {
    vm->t_charset = madi_obj_alloc_type(vm->t_obj, sizeof(madi_charset_t));
    charset_init(MADI_CHARSET_DATA(vm->t_charset));
    madi_obj_set_alloc_func(vm->t_charset, alloc_charset);
    madi_obj_set_free_func(vm->t_charset, free_charset);
}

// new
madi_charset_t *madi_charset_new(madi_vm_t *vm) {
    return MADI_CHARSET(madi_obj_alloc(vm->t_charset));
}

void madi_charset_init_str(madi_obj_t *self, madi_str_t *str) {
    madi_obj_check_change(self);
    charset_add_darray(MADI_CHARSET_DATA(self), MADI_SEQ_DATA(str));
}

// update
void madi_charset_add_charset(madi_obj_t *self, madi_charset_t *other) {
    madi_obj_check_change(self);
    charset_add_charset(MADI_CHARSET_DATA(self), MADI_CHARSET_DATA(other));
}

void madi_charset_add_str(madi_obj_t *self, madi_str_t *str) {
    madi_obj_check_change(self);
    charset_add_darray(MADI_CHARSET_DATA(self), MADI_SEQ_DATA(str));
}

void madi_charset_negate(madi_obj_t *self) {
    madi_obj_check_change(self);
    charset_invert(MADI_CHARSET_DATA(self));
}

void madi_charset_subtract_charset(madi_obj_t *self, madi_charset_t *other) {
    madi_obj_check_change(self);
    charset_subtract_charset(MADI_CHARSET_DATA(self), MADI_CHARSET_DATA(other));
}

void madi_charset_subtract_str(madi_obj_t *self, madi_str_t *other) {
    madi_obj_check_change(self);
    charset_subtract_darray(MADI_CHARSET_DATA(self), MADI_SEQ_DATA(other));
}

// info
madi_bool_t *madi_charset_has_char(madi_obj_t *self, madi_char_t *achar) {
    return charset_has(MADI_CHARSET_DATA(self), MADI_CHAR_DATA(achar)) ? MADI_TRUE : MADI_FALSE;
}

madi_bool_t *madi_charset_has_str(madi_obj_t *self, madi_str_t *str) {
    const uint8_t *at = (const uint8_t *)MADI_SEQ_DATA(str)->first, *end = at + VEC_COUNT(MADI_SEQ_DATA(str));

    while (at < end) {
        uint32_t c;

        at += text_read(at, end, &c);

        if (!charset_has(MADI_CHARSET_DATA(self), c))
            return MADI_FALSE;
    }

    return MADI_TRUE;
}

madi_str_t *madi_charset_to_str(madi_obj_t *self) {
    vec_t *base = charset_to_str(MADI_CHARSET_DATA(self));
    madi_str_t *madi = madi_str_new_from_darray(MADI_VM_OF(self), base);
    vec_free(base);
    return madi;
}

// bind all c funcs to madi equiv
void madi_charset_lib_init(madi_vm_t *vm) {
    madi_obj_t *charset = vm->t_charset, *ch = vm->t_char, *str = vm->t_str;
    madi_global_set("CharacterSet", charset);

    // update
    madi_obj_set_cfunc_cvoid(charset, "+=", madi_charset_add_charset, charset, NULL);
    madi_obj_set_cfunc_cvoid(charset, "+=", madi_charset_add_str, str, NULL);
    madi_obj_set_cfunc_cvoid(charset, "_init!", madi_charset_init_str, str, NULL);
    madi_obj_set_cfunc_cvoid(charset, "negate!", madi_charset_negate, NULL);
    madi_obj_set_cfunc_cvoid(charset, "-=", madi_charset_subtract_charset, charset, NULL);
    madi_obj_set_cfunc_cvoid(charset, "-=", madi_charset_subtract_str, str, NULL);

    // info
    madi_obj_set_cfunc_creturn(charset, "contains?", madi_charset_has_char, ch, NULL);
    madi_obj_set_cfunc_creturn(charset, "contains?", madi_charset_has_str, str, NULL);
    madi_obj_set_cfunc_creturn(charset, "to_string", madi_charset_to_str, NULL);

    // What they give
    madi_obj_set_cfunc_result(charset, vm->t_bool, "contains?", NULL);
    madi_obj_set_cfunc_result(charset, vm->t_str, "to_string", NULL);
}
