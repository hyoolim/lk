#include "str.h"
#include "char.h"
#include "charset.h"
#include "lib.h"
#include "num.h"

// type
void madi_str_type_init(madi_vm_t *vm) {
    vm->t_str = madi_obj_alloc_type(vm->t_seq, sizeof(madi_seq_t));
    vec_fin(MADI_SEQ_DATA(vm->t_str));
    vec_init(MADI_SEQ_DATA(vm->t_str), sizeof(uint8_t), 16);
}

// new
madi_str_t *madi_str_new(madi_vm_t *vm) {
    return MADI_STR(madi_obj_alloc(vm->t_str));
}

madi_str_t *madi_str_new_from_darray(madi_vm_t *vm, vec_t *list) {
    madi_str_t *self = MADI_STR(madi_obj_alloc(vm->t_str));

    vec_assign(MADI_SEQ_DATA(self), list);
    return self;
}

// Frees the vector, and returns Nil for a read that found nothing
madi_str_t *madi_str_new_from_read(madi_vm_t *vm, vec_t *read) {
    if (read == NULL)
        return MADI_STR(vm->t_nil);

    madi_str_t *self = madi_str_new_from_darray(vm, read);
    vec_free(read);
    return self;
}

madi_str_t *madi_str_new_from_data(madi_vm_t *vm, const void *data, int len) {
    madi_str_t *self = madi_str_new(vm);

    vec_str_set_data(MADI_SEQ_DATA(self), data, len);
    return self;
}

madi_str_t *madi_str_new_from_num(madi_vm_t *vm, num_t num) {
    char cstr[NUM_CSTR_SIZE];
    int length = num_to_cstr(num, cstr);

    return madi_str_new_from_data(vm, cstr, length);
}

madi_str_t *madi_str_new_from_cstr(madi_vm_t *vm, const char *cstr) {
    return madi_str_new_from_data(vm, cstr, (int)strlen(cstr));
}

// Has it use the characters of another one that's equal, if there was one lately. Either can still change without the
// other one noticing, like a copy
madi_str_t *madi_str_share_name(madi_str_t *self) {
    enum { LONGEST = 32 };

    if (VEC_COUNT(MADI_SEQ_DATA(self)) > LONGEST)
        return self;

    vec_t *name = &MADI_VM->names[madi_obj_hash_code(self) % MADI_VM_NAMES];

    if (!VEC_IS_INIT(name)) {
        vec_copy(name, MADI_SEQ_DATA(self));

    } else if (VEC_COUNT(name) == VEC_COUNT(MADI_SEQ_DATA(self)) && vec_cmp(name, MADI_SEQ_DATA(self)) == 0) {
        vec_assign(MADI_SEQ_DATA(self), name);

    } else {
        vec_assign(name, MADI_SEQ_DATA(self));
    }

    return self;
}

// update
// The parts between other, or Nil if either isn't an ordinary text
static void split_str_str(madi_obj_t *self, madi_scope_t *local) {
    madi_obj_t *other = MADI_ARG(0);

    if (self->o.slots != NULL || self->o.view != MADI_VM->t_str->o.view || other->o.view != MADI_VM->t_str->o.view ||
        VEC_COUNT(MADI_SEQ_DATA(other)) == 0)
        MADI_RETURN(MADI_NIL);

    // So that the parts know if every character is one byte
    text_length(MADI_SEQ_DATA(self));
    madi_list_t *parts = madi_list_new(MADI_VM);

    for (int from = 0, to; from >= 0; from = to < 0 ? -1 : to + VEC_COUNT(MADI_SEQ_DATA(other))) {
        madi_obj_t *part = madi_obj_clone(self);

        to = from < VEC_COUNT(MADI_SEQ_DATA(self)) ? text_find_byte(MADI_SEQ_DATA(self), MADI_SEQ_DATA(other), from)
                                                   : -1;
        text_slice_bytes(MADI_SEQ_DATA(part), from, (to < 0 ? VEC_COUNT(MADI_SEQ_DATA(self)) : to) - from);
        vec_ptr_push(MADI_SEQ_RAW_DATA(parts), part);
    }

    MADI_RETURN(parts);
}

void madi_str_add_char(madi_obj_t *self, madi_scope_t *local) {
    madi_obj_check_change(self);
    text_push(MADI_SEQ_DATA(self), MADI_CHAR_DATA(MADI_ARG(0)));
    MADI_RETURN(self);
}

void madi_str_set(madi_str_t *self, madi_num_t *at, madi_char_t *replacement) {
    madi_obj_check_change(MADI_OBJ(self));

    if (MADI_NUM_TO_INDEX(at) < -text_length(MADI_SEQ_DATA(self)))
        madi_vm_raise_cstr(MADI_VM, "Cannot change a character before the start of the text");

    text_set(MADI_SEQ_DATA(self), MADI_NUM_TO_INDEX(at), MADI_CHAR_DATA(replacement));
}

void madi_str_set_range(madi_str_t *self, madi_num_t *from, madi_num_t *to, madi_str_t *replacement) {
    madi_obj_check_change(MADI_OBJ(self));
    madi_seq_check_range(MADI_OBJ(self), MADI_NUM_TO_INDEX(from), MADI_NUM_TO_INDEX(to));
    text_set_range(MADI_SEQ_DATA(self), MADI_NUM_TO_INDEX(from), MADI_NUM_TO_INDEX(to), MADI_SEQ_DATA(replacement));
}

static void lcB_str(madi_obj_t *self, madi_scope_t *local) {
    madi_obj_check_change(self);
    text_set_lower(MADI_SEQ_DATA(self));
    MADI_RETURN(self);
}

static void ucB_str(madi_obj_t *self, madi_scope_t *local) {
    madi_obj_check_change(self);
    text_set_upper(MADI_SEQ_DATA(self));
    MADI_RETURN(self);
}

void madi_str_unescape(madi_str_t *self) {
    vec_t *data = MADI_SEQ_DATA(self);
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

    return text_get(MADI_SEQ_DATA(self), MADI_NUM_TO_INDEX(at), &c) ? MADI_OBJ(madi_char_new(MADI_VM, c)) : MADI_NIL;
}

madi_obj_t *madi_str_find_char(madi_str_t *self, madi_char_t *pattern, madi_num_t *starting) {
    int i = text_find_char(MADI_SEQ_DATA(self), MADI_CHAR_DATA(pattern), MADI_NUM_TO_INDEX(starting));
    return i >= 0 ? MADI_OBJ(madi_num_new_from_int(MADI_VM, i)) : MADI_NIL;
}

madi_obj_t *madi_str_find_charset(madi_str_t *self, madi_charset_t *pattern, madi_num_t *starting) {
    int i = text_find_charset(MADI_SEQ_DATA(self), MADI_CHARSET_DATA(pattern), MADI_NUM_TO_INDEX(starting));
    return i >= 0 ? MADI_OBJ(madi_num_new_from_int(MADI_VM, i)) : MADI_NIL;
}

madi_obj_t *madi_str_find(madi_str_t *self, madi_str_t *pattern, madi_num_t *starting) {
    int i = text_find(MADI_SEQ_DATA(self), MADI_SEQ_DATA(pattern), MADI_NUM_TO_INDEX(starting));
    return i >= 0 ? MADI_OBJ(madi_num_new_from_int(MADI_VM, i)) : MADI_NIL;
}

// For what isn't text, or has to be written in a certain way
static void bytes_str(madi_obj_t *self, madi_scope_t *local) {
    madi_list_t *result = madi_list_new(MADI_VM);

    // Keeps it while the numbers are made
    madi_scope_stack_push(local, MADI_OBJ(result));
    VEC_EACH(MADI_SEQ_DATA(self), i, v, {
        vec_ptr_push(MADI_SEQ_DATA(result),
                     madi_obj_add_ref(MADI_OBJ(result), MADI_OBJ(madi_num_new_from_int(MADI_VM, *(uint8_t *)v))));
    });
    MADI_RETURN(result);
}

static void from_bytes_str_list(madi_obj_t *self, madi_scope_t *local) {
    madi_str_t *result = madi_str_new(MADI_VM);

    VEC_EACH_PTR(MADI_SEQ_DATA(MADI_ARG(0)), i, v, {
        if (!MADI_OBJ_IS_TYPE(MADI_OBJ(v), MADI_VM->t_int) || MADI_NUM(v)->data.i < 0 ||
            MADI_NUM(v)->data.i > UINT8_MAX)
            madi_vm_raise_cstr(
                MADI_VM, "A byte is a whole number from 0 to 255, not %s", madi_check_describe(MADI_OBJ(v)));

        vec_str_push(MADI_SEQ_DATA(result), (uint32_t)MADI_NUM(v)->data.i);
    });
    MADI_RETURN(result);
}

// For the places in code from madi_code, which are in bytes
static madi_num_t *get_byte_size(madi_str_t *self) {
    return madi_num_new_from_int(MADI_VM, VEC_COUNT(MADI_SEQ_DATA(self)));
}

static madi_str_t *byte_slice(madi_str_t *self, madi_num_t *start, madi_num_t *length) {
    int size = VEC_COUNT(MADI_SEQ_DATA(self)), first = MADI_NUM_TO_INDEX(start), count = MADI_NUM_TO_INDEX(length);

    first = first < 0 ? 0 : first > size ? size : first;
    count = count < 0 ? 0 : count > size - first ? size - first : count;
    return madi_str_new_from_data(MADI_VM, MADI_SEQ_DATA(self)->first + first, count);
}

madi_charset_t *madi_str_to_charset(madi_str_t *self) {
    madi_charset_t *charset = madi_charset_new(MADI_VM);

    charset_add_darray(MADI_CHARSET_DATA(charset), MADI_SEQ_DATA(self));
    return charset;
}

madi_obj_t *madi_str_to_num(madi_str_t *self) {
    madi_num_t *num = madi_num_new_from_str(self);
    return num != NULL ? MADI_OBJ(num) : MADI_NIL;
}

madi_obj_t *madi_str_to_int(madi_str_t *self) {
    madi_num_t *num = madi_num_new_from_str(self);
    return num != NULL && num->data.type == NUM_TYPE_INT ? MADI_OBJ(num) : MADI_NIL;
}

// Nil if it's not a whole number in that base
static void to_int_str_num(madi_obj_t *self, madi_scope_t *local) {
    int64_t base = MADI_NUM_TO_INDEX(MADI_ARG(0));

    if (base < 2 || base > 36)
        madi_vm_raise_cstr(MADI_VM, "A base has to be from 2 to 36");

    vec_t *data = MADI_SEQ_DATA(self);
    int i = VEC_COUNT(data) > 0 && vec_str_get(data, 0) == '-' ? 1 : 0;
    bool is_negative = i == 1;
    uint64_t num = 0, limit = is_negative ? (uint64_t)INT64_MAX + 1 : (uint64_t)INT64_MAX;

    if (i == VEC_COUNT(data))
        MADI_RETURN(MADI_NIL);

    for (; i < VEC_COUNT(data); i++) {
        uint32_t c = vec_str_get(data, i);
        int64_t digit = '0' <= c && c <= '9'   ? c - '0'
                        : 'a' <= c && c <= 'z' ? c - 'a' + 10
                        : 'A' <= c && c <= 'Z' ? c - 'A' + 10
                                               : base;

        if (digit >= base)
            MADI_RETURN(MADI_NIL);

        if (num > (limit - (uint64_t)digit) / (uint64_t)base)
            madi_vm_raise_cstr(MADI_VM, "%s is too big for an Integer", MADI_STR(self));

        num = num * (uint64_t)base + (uint64_t)digit;
    }

    MADI_RETURN(madi_num_new(MADI_VM, num_from_int(is_negative ? (int64_t)(0 - num) : (int64_t)num)));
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
    madi_obj_set_cfunc_cvoid(str, "set!", madi_str_set, num, ch, NULL);
    madi_obj_set_cfunc_cvoid(str, "set!", madi_str_set_range, num, num, str, NULL);

    // info
    madi_obj_set_cfunc_creturn(str, "at", madi_str_at, num, NULL);
    madi_func_set_basic(str, "at", MADI_BASIC_AT, false);
    madi_obj_set_cfunc_madi(str, "_split", split_str_str, str, NULL);
    madi_obj_set_cfunc_madi(str, "bytes", bytes_str, NULL);
    madi_obj_set_cfunc_creturn(str, "_byte_size", get_byte_size, NULL);
    madi_obj_set_cfunc_creturn(str, "_byte_slice", byte_slice, vm->t_int, vm->t_int, NULL);
    madi_obj_set_cfunc_madi(str, "from_bytes", from_bytes_str_list, vm->t_list, NULL);
    madi_obj_set_cfunc_creturn(str, "find", madi_str_find_char, ch, num, NULL);
    madi_obj_set_cfunc_creturn(str, "find", madi_str_find_charset, charset, num, NULL);
    madi_obj_set_cfunc_creturn(str, "find", madi_str_find, str, num, NULL);
    madi_obj_set_cfunc_creturn(str, "toCharacterSet", madi_str_to_charset, NULL);
    madi_obj_set_cfunc_creturn(str, "toInteger", madi_str_to_int, NULL);
    madi_obj_set_cfunc_madi(str, "toInteger", to_int_str_num, num, NULL);
    madi_obj_set_cfunc_creturn(str, "toNumber", madi_str_to_num, NULL);

    // What they give
    madi_obj_set_cfunc_result(str, vm->t_charset, "toCharacterSet", NULL);
    madi_obj_set_cfunc_result(str, vm->t_list, "bytes", NULL);
    madi_obj_set_cfunc_result(str, str, "from_bytes", NULL);
}
