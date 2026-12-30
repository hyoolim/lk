#include "str.h"
#include "char.h"
#include "charset.h"
#include "lib.h"
#include "num.h"

// type
void madi_str_type_init(madi_vm_t *vm) {
    vm->t_str = madi_obj_alloc_type(vm->t_seq, sizeof(madi_seq_t));
    vec_fin(VEC(vm->t_str));
    vec_init(VEC(vm->t_str), sizeof(uint8_t), 16);
}

// new
madi_str_t *madi_str_new(madi_vm_t *vm) {
    return MADI_STRING(madi_obj_alloc(vm->t_str));
}

madi_str_t *madi_str_new_from_darray(madi_vm_t *vm, vec_t *list) {
    madi_str_t *self = MADI_STRING(madi_obj_alloc(vm->t_str));

    vec_assign(VEC(self), list);
    return self;
}

// Frees the vector, and returns Nil for a read that found nothing
madi_str_t *madi_str_new_from_read(madi_vm_t *vm, vec_t *read) {
    if (read == NULL)
        return MADI_STRING(vm->t_nil);

    madi_str_t *self = madi_str_new_from_darray(vm, read);
    vec_free(read);
    return self;
}

madi_str_t *madi_str_new_from_data(madi_vm_t *vm, const void *data, int len) {
    vec_t *l = vec_str_alloc_from_data(data, len);
    madi_str_t *s = madi_str_new_from_darray(vm, l);

    vec_free(l);
    return s;
}

madi_str_t *madi_str_new_from_cstr(madi_vm_t *vm, const char *cstr) {
    return madi_str_new_from_data(vm, cstr, (int)strlen(cstr));
}

// Has it use the characters of another one that's equal, if there was one lately. Either can still change without the
// other one noticing, like a copy
madi_str_t *madi_str_share_name(madi_str_t *self) {
    enum { LONGEST = 32 };

    if (VEC_COUNT(VEC(self)) > LONGEST)
        return self;

    vec_t *name = &VM->names[madi_obj_hash_code(self) % MADI_VM_NAMES];

    if (!VEC_ISINIT(name)) {
        vec_copy(name, VEC(self));

    } else if (VEC_COUNT(name) == VEC_COUNT(VEC(self)) && vec_cmp(name, VEC(self)) == 0) {
        vec_assign(VEC(self), name);

    } else {
        vec_assign(name, VEC(self));
    }

    return self;
}

// update
// The parts between other, or Nil if either isn't an ordinary text
static void split_str_str(madi_obj_t *self, madi_scope_t *local) {
    madi_obj_t *other = ARG(0);

    if (self->o.slots != NULL || self->o.view != VM->t_str->o.view || other->o.view != VM->t_str->o.view ||
        VEC_COUNT(VEC(other)) == 0)
        RETURN(NIL);

    // So that the parts know if every character is one byte
    text_length(VEC(self));
    madi_list_t *parts = madi_list_new(VM);

    for (int from = 0, to; from >= 0; from = to < 0 ? -1 : to + VEC_COUNT(VEC(other))) {
        madi_obj_t *part = madi_obj_clone(self);

        to = from < VEC_COUNT(VEC(self)) ? text_find_byte(VEC(self), VEC(other), from) : -1;
        text_slice_bytes(VEC(part), from, (to < 0 ? VEC_COUNT(VEC(self)) : to) - from);
        vec_ptr_push(RAW_VEC(parts), part);
    }

    RETURN(parts);
}

void madi_str_add_char(madi_obj_t *self, madi_scope_t *local) {
    madi_obj_check_change(self);
    text_push(VEC(self), CHAR(ARG(0)));
    RETURN(self);
}

void madi_str_set_at_char(madi_str_t *self, madi_num_t *at, madi_char_t *replacement) {
    madi_obj_check_change(MADI_OBJ(self));

    if (CSIZE(at) < -text_length(VEC(self)))
        madi_vm_raise_cstr(VM, "Cannot change a character before the start of the text");

    text_set(VEC(self), CSIZE(at), CHAR(replacement));
}

void madi_str_set_range_str(madi_str_t *self, madi_num_t *from, madi_num_t *to, madi_str_t *replacement) {
    madi_obj_check_change(MADI_OBJ(self));
    madi_seq_check_range(MADI_OBJ(self), CSIZE(from), CSIZE(to));
    text_set_range(VEC(self), CSIZE(from), CSIZE(to), VEC(replacement));
}

// Only changes the letters from A to Z, or from a to z
static void change_case(madi_str_t *self, uint32_t first, uint32_t last, int by) {
    vec_t *data = VEC(self);

    madi_obj_check_change(MADI_OBJ(self));

    for (int i = 0; i < VEC_COUNT(data); i++) {
        uint32_t c = vec_str_get(data, i);

        if (first <= c && c <= last)
            vec_str_set(data, i, c + by);
    }
}

static void lcB_str(madi_obj_t *self, madi_scope_t *local) {
    change_case(MADI_STRING(self), 'A', 'Z', 'a' - 'A');
    RETURN(self);
}

static void ucB_str(madi_obj_t *self, madi_scope_t *local) {
    change_case(MADI_STRING(self), 'a', 'z', 'A' - 'a');
    RETURN(self);
}

void madi_str_unescape(madi_str_t *self) {
    vec_t *data = VEC(self);
    int i;
    uint32_t c;

    for (i = 0; (i = vec_str_find(data, '\\', i)) >= 0; i++) {
        vec_str_remove(data, i);
        switch (c = vec_str_get(data, i)) {
        case 'n':
            vec_str_set(data, i, '\012');
            break;
        case 'r':
            vec_str_set(data, i, '\015');
            break;
        case 't':
            vec_str_set(data, i, '\t');
            break;
        default:
            vec_str_set(data, i, c);
            break;
        }
    }
}

// info
madi_obj_t *madi_str_at(madi_str_t *self, madi_num_t *at) {
    uint32_t c;

    return text_get(VEC(self), CSIZE(at), &c) ? MADI_OBJ(madi_char_new(VM, c)) : NIL;
}

madi_obj_t *madi_str_find_char_starting(madi_str_t *self, madi_char_t *pattern, madi_num_t *starting) {
    int i = text_find_char(VEC(self), CHAR(pattern), CSIZE(starting));
    return i >= 0 ? MADI_OBJ(madi_num_new_from_int(VM, i)) : NIL;
}

madi_obj_t *madi_str_find_charset_starting(madi_str_t *self, madi_charset_t *pattern, madi_num_t *starting) {
    int i = text_find_charset(VEC(self), CHARSET(pattern), CSIZE(starting));
    return i >= 0 ? MADI_OBJ(madi_num_new_from_int(VM, i)) : NIL;
}

madi_obj_t *madi_str_find_str_starting(madi_str_t *self, madi_str_t *pattern, madi_num_t *starting) {
    int i = text_find(VEC(self), VEC(pattern), CSIZE(starting));
    return i >= 0 ? MADI_OBJ(madi_num_new_from_int(VM, i)) : NIL;
}

// For what isn't text, or has to be written in a certain way
static void bytes_str(madi_obj_t *self, madi_scope_t *local) {
    madi_list_t *result = madi_list_new(VM);

    // Keeps it while the numbers are made
    madi_scope_stack_push(local, MADI_OBJ(result));
    VEC_EACH(VEC(self), i, v, {
        vec_ptr_push(VEC(result),
                     madi_obj_add_ref(MADI_OBJ(result), MADI_OBJ(madi_num_new_from_int(VM, *(uint8_t *)v))));
    });
    RETURN(result);
}

static void from_bytes_str_list(madi_obj_t *self, madi_scope_t *local) {
    madi_str_t *result = madi_str_new(VM);

    VEC_EACH_PTR(VEC(ARG(0)), i, v, {
        if (!MADI_OBJ_ISTYPE(MADI_OBJ(v), VM->t_int) || MADI_NUMBER(v)->data.i < 0 ||
            MADI_NUMBER(v)->data.i > UINT8_MAX)
            madi_vm_raise_cstr(VM, "A byte is a whole number from 0 to 255, not %s", madi_check_describe(MADI_OBJ(v)));

        vec_str_push(VEC(result), (uint32_t)MADI_NUMBER(v)->data.i);
    });
    RETURN(result);
}

madi_charset_t *madi_str_to_charset(madi_str_t *self) {
    madi_charset_t *charset = madi_charset_new(VM);

    charset_add_darray(CHARSET(charset), VEC(self));
    return charset;
}

madi_obj_t *madi_str_to_num(madi_str_t *self) {
    madi_num_t *num = madi_num_new_from_str(self);
    return num != NULL ? MADI_OBJ(num) : NIL;
}

madi_obj_t *madi_str_to_int(madi_str_t *self) {
    madi_num_t *num = madi_num_new_from_str(self);
    return num != NULL && num->data.type == NUM_TYPE_INT ? MADI_OBJ(num) : NIL;
}

// bind all c funcs to madi equiv
void madi_str_lib_init(madi_vm_t *vm) {
    madi_obj_t *str = vm->t_str, *num = vm->t_num, *charset = vm->t_charset, *ch = vm->t_char;

    madi_global_set("Newline", MADI_OBJ(madi_str_new_from_cstr(vm, "\n")));
    madi_global_set("String", str);

    // update
    madi_obj_set_cfunc_madi(str, "lc!", lcB_str, NULL);
    madi_obj_set_cfunc_madi(str, "uc!", ucB_str, NULL);
    madi_obj_set_cfunc_madi(str, "++=", madi_str_add_char, ch, NULL);
    madi_obj_set_cfunc_cvoid(str, "set!", madi_str_set_at_char, num, ch, NULL);
    madi_obj_set_cfunc_cvoid(str, "set!", madi_str_set_range_str, num, num, str, NULL);

    // info
    madi_obj_set_cfunc_creturn(str, "at", madi_str_at, num, NULL);
    madi_func_set_basic(str, "at", MADI_BASIC_AT, false);
    madi_obj_set_cfunc_madi(str, "_split", split_str_str, str, NULL);
    madi_obj_set_cfunc_madi(str, "bytes", bytes_str, NULL);
    madi_obj_set_cfunc_madi(str, "from_bytes", from_bytes_str_list, vm->t_list, NULL);
    madi_obj_set_cfunc_creturn(str, "find", madi_str_find_char_starting, ch, num, NULL);
    madi_obj_set_cfunc_creturn(str, "find", madi_str_find_charset_starting, charset, num, NULL);
    madi_obj_set_cfunc_creturn(str, "find", madi_str_find_str_starting, str, num, NULL);
    madi_obj_set_cfunc_creturn(str, "toCharacterSet", madi_str_to_charset, NULL);
    madi_obj_set_cfunc_creturn(str, "toInteger", madi_str_to_int, NULL);
    madi_obj_set_cfunc_creturn(str, "toNumber", madi_str_to_num, NULL);

    // What they give
    madi_obj_set_cfunc_result(str, vm->t_charset, "toCharacterSet", NULL);
    madi_obj_set_cfunc_result(str, vm->t_list, "bytes", NULL);
    madi_obj_set_cfunc_result(str, str, "from_bytes", NULL);
}
