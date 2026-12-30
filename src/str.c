#include "str.h"
#include "char.h"
#include "charset.h"
#include "lib.h"
#include "num.h"

// type
void lk_str_type_init(lk_vm_t *vm) {
    vm->t_str = lk_obj_alloc_type(vm->t_seq, sizeof(lk_seq_t));
    vec_fin(VEC(vm->t_str));
    vec_init(VEC(vm->t_str), sizeof(uint8_t), 16);
}

// new
lk_str_t *lk_str_new(lk_vm_t *vm) {
    return LK_STRING(lk_obj_alloc(vm->t_str));
}

lk_str_t *lk_str_new_from_darray(lk_vm_t *vm, vec_t *list) {
    lk_str_t *self = LK_STRING(lk_obj_alloc(vm->t_str));

    vec_assign(VEC(self), list);
    return self;
}

// Frees the vector, and returns Nil for a read that found nothing
lk_str_t *lk_str_new_from_read(lk_vm_t *vm, vec_t *read) {
    if (read == NULL)
        return LK_STRING(vm->t_nil);

    lk_str_t *self = lk_str_new_from_darray(vm, read);
    vec_free(read);
    return self;
}

lk_str_t *lk_str_new_from_data(lk_vm_t *vm, const void *data, int len) {
    vec_t *l = vec_str_alloc_from_data(data, len);
    lk_str_t *s = lk_str_new_from_darray(vm, l);

    vec_free(l);
    return s;
}

lk_str_t *lk_str_new_from_cstr(lk_vm_t *vm, const char *cstr) {
    return lk_str_new_from_data(vm, cstr, (int)strlen(cstr));
}

// Has it use the characters of another one that's equal, if there was one lately. Either can still change without the
// other one noticing, like a copy
lk_str_t *lk_str_share_name(lk_str_t *self) {
    enum { LONGEST = 32 };

    if (VEC_COUNT(VEC(self)) > LONGEST)
        return self;

    vec_t *name = &VM->names[lk_obj_hash_code(self) % LK_VM_NAMES];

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
static void split_str_str(lk_obj_t *self, lk_scope_t *local) {
    lk_obj_t *other = ARG(0);

    if (self->o.slots != NULL || self->o.view != VM->t_str->o.view || other->o.view != VM->t_str->o.view ||
        VEC_COUNT(VEC(other)) == 0)
        RETURN(NIL);

    // So that the parts know if every character is one byte
    text_length(VEC(self));
    lk_list_t *parts = lk_list_new(VM);

    for (int from = 0, to; from >= 0; from = to < 0 ? -1 : to + VEC_COUNT(VEC(other))) {
        lk_obj_t *part = lk_obj_clone(self);

        to = from < VEC_COUNT(VEC(self)) ? text_find_byte(VEC(self), VEC(other), from) : -1;
        text_slice_bytes(VEC(part), from, (to < 0 ? VEC_COUNT(VEC(self)) : to) - from);
        vec_ptr_push(RAW_VEC(parts), part);
    }

    RETURN(parts);
}

void lk_str_add_char(lk_obj_t *self, lk_scope_t *local) {
    lk_obj_check_change(self);
    text_push(VEC(self), CHAR(ARG(0)));
    RETURN(self);
}

void lk_str_set_at_char(lk_str_t *self, lk_num_t *at, lk_char_t *replacement) {
    lk_obj_check_change(LK_OBJ(self));

    if (CSIZE(at) < -text_length(VEC(self)))
        lk_vm_raise_cstr(VM, "Cannot change a character before the start of the text");

    text_set(VEC(self), CSIZE(at), CHAR(replacement));
}

void lk_str_set_range_str(lk_str_t *self, lk_num_t *from, lk_num_t *to, lk_str_t *replacement) {
    lk_obj_check_change(LK_OBJ(self));
    lk_seq_check_range(LK_OBJ(self), CSIZE(from), CSIZE(to));
    text_set_range(VEC(self), CSIZE(from), CSIZE(to), VEC(replacement));
}

// Only changes the letters from A to Z, or from a to z
static void change_case(lk_str_t *self, uint32_t first, uint32_t last, int by) {
    vec_t *data = VEC(self);

    lk_obj_check_change(LK_OBJ(self));

    for (int i = 0; i < VEC_COUNT(data); i++) {
        uint32_t c = vec_str_get(data, i);

        if (first <= c && c <= last)
            vec_str_set(data, i, c + by);
    }
}

static void lcB_str(lk_obj_t *self, lk_scope_t *local) {
    change_case(LK_STRING(self), 'A', 'Z', 'a' - 'A');
    RETURN(self);
}

static void ucB_str(lk_obj_t *self, lk_scope_t *local) {
    change_case(LK_STRING(self), 'a', 'z', 'A' - 'a');
    RETURN(self);
}

void lk_str_unescape(lk_str_t *self) {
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
lk_obj_t *lk_str_at(lk_str_t *self, lk_num_t *at) {
    uint32_t c;

    return text_get(VEC(self), CSIZE(at), &c) ? LK_OBJ(lk_char_new(VM, c)) : NIL;
}

lk_obj_t *lk_str_find_char_starting(lk_str_t *self, lk_char_t *pattern, lk_num_t *starting) {
    int i = text_find_char(VEC(self), CHAR(pattern), CSIZE(starting));
    return i >= 0 ? LK_OBJ(lk_num_new_from_int(VM, i)) : NIL;
}

lk_obj_t *lk_str_find_charset_starting(lk_str_t *self, lk_charset_t *pattern, lk_num_t *starting) {
    int i = text_find_charset(VEC(self), CHARSET(pattern), CSIZE(starting));
    return i >= 0 ? LK_OBJ(lk_num_new_from_int(VM, i)) : NIL;
}

lk_obj_t *lk_str_find_str_starting(lk_str_t *self, lk_str_t *pattern, lk_num_t *starting) {
    int i = text_find(VEC(self), VEC(pattern), CSIZE(starting));
    return i >= 0 ? LK_OBJ(lk_num_new_from_int(VM, i)) : NIL;
}

// For what isn't text, or has to be written in a certain way
static void bytes_str(lk_obj_t *self, lk_scope_t *local) {
    lk_list_t *result = lk_list_new(VM);

    // Keeps it while the numbers are made
    lk_scope_stack_push(local, LK_OBJ(result));
    VEC_EACH(VEC(self), i, v, {
        vec_ptr_push(VEC(result), lk_obj_add_ref(LK_OBJ(result), LK_OBJ(lk_num_new_from_int(VM, *(uint8_t *)v))));
    });
    RETURN(result);
}

static void from_bytes_str_list(lk_obj_t *self, lk_scope_t *local) {
    lk_str_t *result = lk_str_new(VM);

    VEC_EACH_PTR(VEC(ARG(0)), i, v, {
        if (!LK_OBJ_ISTYPE(LK_OBJ(v), VM->t_int) || LK_NUMBER(v)->data.i < 0 || LK_NUMBER(v)->data.i > UINT8_MAX)
            lk_vm_raise_cstr(VM, "A byte is a whole number from 0 to 255, not %s", lk_check_describe(LK_OBJ(v)));

        vec_str_push(VEC(result), (uint32_t)LK_NUMBER(v)->data.i);
    });
    RETURN(result);
}

lk_charset_t *lk_str_to_charset(lk_str_t *self) {
    lk_charset_t *charset = lk_charset_new(VM);

    charset_add_darray(CHARSET(charset), VEC(self));
    return charset;
}

lk_obj_t *lk_str_to_num(lk_str_t *self) {
    lk_num_t *num = lk_num_new_from_str(self);
    return num != NULL ? LK_OBJ(num) : NIL;
}

lk_obj_t *lk_str_to_int(lk_str_t *self) {
    lk_num_t *num = lk_num_new_from_str(self);
    return num != NULL && num->data.type == NUM_TYPE_INT ? LK_OBJ(num) : NIL;
}

// bind all c funcs to madi equiv
void lk_str_lib_init(lk_vm_t *vm) {
    lk_obj_t *str = vm->t_str, *num = vm->t_num, *charset = vm->t_charset, *ch = vm->t_char;

    lk_global_set("Newline", LK_OBJ(lk_str_new_from_cstr(vm, "\n")));
    lk_global_set("String", str);

    // update
    lk_obj_set_cfunc_lk(str, "lc!", lcB_str, NULL);
    lk_obj_set_cfunc_lk(str, "uc!", ucB_str, NULL);
    lk_obj_set_cfunc_lk(str, "++=", lk_str_add_char, ch, NULL);
    lk_obj_set_cfunc_cvoid(str, "set!", lk_str_set_at_char, num, ch, NULL);
    lk_obj_set_cfunc_cvoid(str, "set!", lk_str_set_range_str, num, num, str, NULL);

    // info
    lk_obj_set_cfunc_creturn(str, "at", lk_str_at, num, NULL);
    lk_func_set_basic(str, "at", LK_BASIC_AT, false);
    lk_obj_set_cfunc_lk(str, "_split", split_str_str, str, NULL);
    lk_obj_set_cfunc_lk(str, "bytes", bytes_str, NULL);
    lk_obj_set_cfunc_lk(str, "from_bytes", from_bytes_str_list, vm->t_list, NULL);
    lk_obj_set_cfunc_creturn(str, "find", lk_str_find_char_starting, ch, num, NULL);
    lk_obj_set_cfunc_creturn(str, "find", lk_str_find_charset_starting, charset, num, NULL);
    lk_obj_set_cfunc_creturn(str, "find", lk_str_find_str_starting, str, num, NULL);
    lk_obj_set_cfunc_creturn(str, "toCharacterSet", lk_str_to_charset, NULL);
    lk_obj_set_cfunc_creturn(str, "toInteger", lk_str_to_int, NULL);
    lk_obj_set_cfunc_creturn(str, "toNumber", lk_str_to_num, NULL);

    // What they give
    lk_obj_set_cfunc_result(str, vm->t_charset, "toCharacterSet", NULL);
    lk_obj_set_cfunc_result(str, vm->t_list, "bytes", NULL);
    lk_obj_set_cfunc_result(str, str, "from_bytes", NULL);
}
