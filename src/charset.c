#include "lib.h"

// type
static void alloc_charset(madi_obj_t *self, madi_obj_t *parent) {
    charset_copy(CHARSET(self), CHARSET(parent));
}

static void free_charset(madi_obj_t *self) {
    charset_fin(CHARSET(self));
}

void madi_charset_type_init(madi_vm_t *vm) {
    vm->t_charset = madi_obj_alloc_type(vm->t_obj, sizeof(madi_charset_t));
    charset_init(CHARSET(vm->t_charset));
    madi_obj_set_alloc_func(vm->t_charset, alloc_charset);
    madi_obj_set_free_func(vm->t_charset, free_charset);
}

// new
madi_charset_t *madi_charset_new(madi_vm_t *vm) {
    return MADI_CHARSET(madi_obj_alloc(vm->t_charset));
}

void madi_charset_init_str(madi_obj_t *self, madi_str_t *str) {
    madi_obj_check_change(self);
    charset_add_darray(CHARSET(self), VEC(str));
}

// update
void madi_charset_add_charset(madi_obj_t *self, madi_charset_t *other) {
    madi_obj_check_change(self);
    charset_add_charset(CHARSET(self), CHARSET(other));
}

void madi_charset_add_str(madi_obj_t *self, madi_str_t *str) {
    madi_obj_check_change(self);
    charset_add_darray(CHARSET(self), VEC(str));
}

void madi_charset_negate(madi_obj_t *self) {
    madi_obj_check_change(self);
    charset_invert(CHARSET(self));
}

void madi_charset_subtract_charset(madi_obj_t *self, madi_charset_t *other) {
    madi_obj_check_change(self);
    charset_subtract_charset(CHARSET(self), CHARSET(other));
}

void madi_charset_subtract_str(madi_obj_t *self, madi_str_t *other) {
    madi_obj_check_change(self);
    charset_subtract_darray(CHARSET(self), VEC(other));
}

// info
madi_bool_t *madi_charset_has_char(madi_obj_t *self, madi_char_t *achar) {
    return charset_has(CHARSET(self), CHAR(achar)) ? TRUE : FALSE;
}

madi_bool_t *madi_charset_has_str(madi_obj_t *self, madi_str_t *str) {
    const uint8_t *at = (const uint8_t *)VEC(str)->first, *end = at + VEC_COUNT(VEC(str));

    while (at < end) {
        uint32_t c;

        at += text_read(at, end, &c);

        if (!charset_has(CHARSET(self), c))
            return FALSE;
    }

    return TRUE;
}

madi_str_t *madi_charset_to_str(madi_obj_t *self) {
    vec_t *base = charset_tostr(CHARSET(self));
    madi_str_t *madi = madi_str_new_from_darray(MADI_VM(self), base);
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
    madi_obj_set_cfunc_cvoid(charset, "init!", madi_charset_init_str, str, NULL);
    madi_obj_set_cfunc_cvoid(charset, "negate!", madi_charset_negate, NULL);
    madi_obj_set_cfunc_cvoid(charset, "-=", madi_charset_subtract_charset, charset, NULL);
    madi_obj_set_cfunc_cvoid(charset, "-=", madi_charset_subtract_str, str, NULL);

    // info
    madi_obj_set_cfunc_creturn(charset, "has?", madi_charset_has_char, ch, NULL);
    madi_obj_set_cfunc_creturn(charset, "has?", madi_charset_has_str, str, NULL);
    madi_obj_set_cfunc_creturn(charset, "toString", madi_charset_to_str, NULL);

    // What they give
    madi_obj_set_cfunc_result(charset, vm->t_bool, "has?", NULL);
    madi_obj_set_cfunc_result(charset, vm->t_str, "toString", NULL);
}
