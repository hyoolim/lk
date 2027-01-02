#include "seq.h"
#include "char.h"
#include "hold.h"
#include "lib.h"
#include "list.h"
#include "num.h"
#include "str.h"
#include <limits.h>

// ext map - types
static void alloc_seq(madi_obj_t *self, madi_obj_t *parent) {
    vec_copy(MADI_SEQ_DATA(self), MADI_SEQ_DATA(parent));
}

static void free_seq(madi_obj_t *self) {
    vec_fin(MADI_SEQ_RAW_DATA(self));
}

// Gives every number in a list an object
void madi_seq_make_objects(madi_obj_t *self) {
    vec_t *items = MADI_SEQ_RAW_DATA(self);

    self->o.mark.has_direct = false;
    self->o.mark.no_direct = true;

    for (int i = 0; i < VEC_COUNT(items); i++) {
        madi_obj_t *v = VEC_AT_PTR(items, i);

        if (MADI_IS_DIRECT(v))
            vec_ptr_set(items, i, madi_obj_new_from_direct(self, v));
    }
}

void madi_seq_type_init(madi_vm_t *vm) {
    vm->t_seq = madi_obj_alloc_type(vm->t_obj, sizeof(madi_seq_t));
    vec_init(MADI_SEQ_DATA(vm->t_seq), 1, 16);
    madi_obj_set_alloc_func(vm->t_seq, alloc_seq);
    madi_obj_set_free_func(vm->t_seq, free_seq);
}

static bool is_text(madi_obj_t *self) {
    return MADI_SEQ_DATA(self)->buf->item_size == sizeof(uint8_t);
}

// A text only changes in older recordings
static void check_change(madi_obj_t *self) {
    if (is_text(self))
        madi_str_check_change(self);

    madi_obj_check_change(self);
}

// What's in a list are pointers, which can't be mixed with the characters of a text
static bool is_same_kind(madi_obj_t *self, madi_obj_t *other) {
    // Both are texts
    if (self->o.view == MADI_VM->t_str->o.view && other->o.view == self->o.view)
        return true;

    return MADI_SEQ_DATA(self)->buf->item_size == MADI_SEQ_DATA(other)->buf->item_size &&
           MADI_OBJ_IS_TYPE(self, MADI_VM->t_list) == MADI_OBJ_IS_TYPE(other, MADI_VM->t_list);
}

void madi_seq_check_range(madi_obj_t *self, int from, int to) {
    int length = madi_seq_size(MADI_SEQ_RAW_DATA(self));

    if (from < -length || from > length || to < -length)
        madi_vm_raise_cstr(MADI_VM, "Cannot change a range that starts or ends outside");
}

// ext map - funcs
void madi_seq_cut(madi_obj_t *self, int start, int length) {
    vec_t *items = MADI_SEQ_RAW_DATA(self);
    int size = madi_seq_size(items), first = start < 0 ? start + size : start;

    // Leaving out more than what comes after the start leaves nothing, which older recordings didn't know
    if (length < 0 && first >= 0 && length < first - size && !madi_vm_has_old_methods(MADI_VM))
        length = 0;

    (is_text(self) ? text_slice : vec_slice)(items, start, length);
}

static madi_obj_t *at_gl_num_obj(madi_obj_t *self, madi_num_t *index, madi_obj_t *other) {
    bool is_list = MADI_OBJ_IS_TYPE(self, MADI_VM->t_list), is_part = MADI_OBJ_IS_TYPE(other, MADI_VM->t_num);
    int at = MADI_NUM_TO_INDEX(index), size = madi_seq_size(MADI_SEQ_RAW_DATA(self));

    if (is_part && madi_vm_has_old_methods(MADI_VM)) {
        madi_obj_t *result = madi_obj_clone(self);

        madi_seq_cut(result, at, MADI_NUM_TO_INDEX(other));
        return result;
    }

    if (is_part && !is_list)
        madi_vm_raise_cstr(MADI_VM,
                           "The second value of at is what it gives if there's nothing there, and a text has no "
                           "numbers in it. For a part of the text, write slice(start, length)");

    if (at < -size || at >= size)
        return other;

    return is_list ? madi_list_at(MADI_LIST(self), index) : madi_str_at(MADI_STR(self), index);
}

static void clearB_gl(madi_obj_t *self, madi_scope_t *local) {
    if (is_text(self))
        madi_str_check_change(self);

    if (VEC_COUNT(MADI_SEQ_DATA(self)) != 0 || madi_obj_is_frozen(self) || madi_obj_is_out_of_reach(self))
        madi_obj_check_change(self);

    vec_clear(MADI_SEQ_DATA(self));
    MADI_RETURN(self);
}

static void cmp_gl_gl(madi_obj_t *self, madi_scope_t *local) {
    if (!is_same_kind(self, MADI_ARG(0)))
        madi_vm_raise_cstr(
            MADI_VM, "Cannot compare %s to %s", madi_check_describe(self), madi_check_describe(MADI_ARG(0)));

    int cmp = vec_cmp(MADI_SEQ_DATA(self), MADI_SEQ_DATA(MADI_ARG(0)));
    MADI_RETURN(madi_num_new_from_int(MADI_VM, (cmp > 0) - (cmp < 0)));
}

static void concat(madi_obj_t *self, madi_obj_t *other) {
    if (self->o.view != MADI_VM->t_str->o.view && MADI_OBJ_IS_TYPE(self, MADI_VM->t_list)) {
        VEC_EACH_PTR(MADI_SEQ_DATA(other), i, v, {
            madi_list_check_item(self, v);
            madi_obj_add_ref(self, v);
        });
    }

    (is_text(self) ? text_concat : vec_concat)(MADI_SEQ_DATA(self), MADI_SEQ_DATA(other));
}

static void concatB_gl_gl(madi_obj_t *self, madi_scope_t *local) {
    if (!is_same_kind(self, MADI_ARG(0)))
        madi_vm_raise_cstr(MADI_VM, "Cannot add %s to %s", madi_check_describe(MADI_ARG(0)), madi_check_describe(self));

    if (is_text(self) && !madi_str_is_loose(MADI_VM, local->caller))
        MADI_RETURN(madi_str_replace(local, madi_str_join(self, MADI_ARG(0))));

    madi_obj_check_change(self);
    concat(self, MADI_ARG(0));
    MADI_RETURN(self);
}

// Does the same without a call, and gives the list or a new text. Returns NULL if there's more to it
madi_obj_t *madi_seq_concat(madi_obj_t *self, madi_obj_t *func, madi_obj_t *other) {
    if (!MADI_OBJ_IS_CFUNC(func) || MADI_VM->overlap.is_on)
        return NULL;

    if (is_text(self)) {
        if (MADI_VM->has_loose_text || MADI_CFUNC(func)->cfunc.madi != concatB_gl_gl || !is_same_kind(self, other))
            return NULL;

        return madi_str_join(self, other);
    }

    if (madi_obj_is_frozen(self) || madi_obj_is_out_of_reach(self) || MADI_CFUNC(func)->cfunc.madi != concatB_gl_gl ||
        !is_same_kind(self, other) || (self->o.view == MADI_VM->t_list->o.view && madi_list_get_hold(self) != NULL))
        return NULL;

    MADI_OBJ_NOTE_CHANGE(MADI_VM, self);
    concat(self, other);
    return self;
}

static void size_gl(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(madi_num_new_from_int(MADI_VM, madi_seq_size(MADI_SEQ_RAW_DATA(self))));
}

static void eq_gl_gl(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(is_same_kind(self, MADI_ARG(0)) && VEC_EQ(MADI_SEQ_DATA(self), MADI_SEQ_DATA(MADI_ARG(0)))
                    ? MADI_TRUE
                    : MADI_FALSE);
}

// The number for take, which other languages count in different ways if it's below 0
int madi_seq_read_take(madi_num_t *number) {
    int count = MADI_NUM_TO_INDEX(number);

    if (count < 0 && !madi_vm_has_old_methods(MADI_VM_OF(number)))
        madi_vm_raise_cstr(MADI_VM_OF(number),
                           "take needs a number from 0, not %s. To leave out the last ones, write drop_last(2)",
                           madi_num_to_str(number));

    return count;
}

// Same for drop
int madi_seq_read_drop(madi_num_t *number) {
    int count = MADI_NUM_TO_INDEX(number);

    if (count < 0 && !madi_vm_has_old_methods(MADI_VM_OF(number)))
        madi_vm_raise_cstr(MADI_VM_OF(number),
                           "drop needs a number from 0, not %s. For only the last ones, write last(2)",
                           madi_num_to_str(number));

    return count;
}

static void limitB_gl_num(madi_obj_t *self, madi_scope_t *local) {
    check_change(self);
    (is_text(self) ? text_limit : vec_limit)(MADI_SEQ_RAW_DATA(self), madi_seq_read_take(MADI_NUM(MADI_ARG(0))));
    MADI_RETURN(self);
}

static void offsetB_gl_num(madi_obj_t *self, madi_scope_t *local) {
    check_change(self);
    (is_text(self) ? text_offset : vec_offset)(MADI_SEQ_RAW_DATA(self), madi_seq_read_drop(MADI_NUM(MADI_ARG(0))));
    MADI_RETURN(self);
}

static void restB_gl(madi_obj_t *self, madi_scope_t *local) {
    check_change(self);
    (is_text(self) ? text_offset : vec_offset)(MADI_SEQ_RAW_DATA(self), 1);
    MADI_RETURN(self);
}

static void reverseB_gl(madi_obj_t *self, madi_scope_t *local) {
    check_change(self);
    (is_text(self) ? text_reverse : vec_reverse)(MADI_SEQ_DATA(self));
    MADI_RETURN(self);
}

static madi_obj_t *sliceB_gl_num_num(madi_obj_t *self, madi_num_t *start, madi_num_t *length) {
    check_change(self);
    madi_seq_cut(self, MADI_NUM_TO_INDEX(start), MADI_NUM_TO_INDEX(length));
    return self;
}

// To the end
static madi_obj_t *sliceB_gl_num(madi_obj_t *self, madi_num_t *start) {
    check_change(self);
    madi_seq_cut(self, MADI_NUM_TO_INDEX(start), INT_MAX);
    return self;
}

static void swapB_gl_num_num(madi_obj_t *self, madi_scope_t *local) {
    check_change(self);
    int x = MADI_NUM_TO_INDEX(MADI_ARG(0)), y = MADI_NUM_TO_INDEX(MADI_ARG(1)),
        length = madi_seq_size(MADI_SEQ_RAW_DATA(self));

    if (x < 0)
        x += length;

    if (y < 0)
        y += length;

    if (x < 0 || x >= length || y < 0 || y >= length)
        madi_vm_raise_cstr(MADI_VM, "Cannot swap an item that isn't there");

    (is_text(self) ? text_swap : vec_swap)(MADI_SEQ_RAW_DATA(self), x, y);
    MADI_RETURN(self);
}

void madi_seq_lib_init(madi_vm_t *vm) {
    madi_obj_t *gl = vm->t_seq, *num = vm->t_num, *obj = vm->t_obj;

    madi_global_set("Sequence", gl);
    madi_obj_set_cfunc_creturn(gl, "at", at_gl_num_obj, num, obj, NULL);
    madi_obj_set_cfunc_madi(gl, "clear!", clearB_gl, NULL);
    madi_obj_set_cfunc_madi(gl, "<=>", cmp_gl_gl, gl, NULL);
    madi_func_set_basic(gl, "<=>", MADI_BASIC_CMP, false);
    madi_obj_set_cfunc_madi(gl, "++=", concatB_gl_gl, gl, NULL);
    madi_obj_set_cfunc_madi(gl, "size", size_gl, NULL);
    madi_func_set_basic(gl, "size", MADI_BASIC_SIZE, false);
    madi_obj_set_cfunc_madi(gl, "==", eq_gl_gl, gl, NULL);
    madi_func_set_basic(gl, "==", MADI_BASIC_EQ, false);
    madi_obj_set_cfunc_madi(gl, "take!", limitB_gl_num, num, NULL);
    madi_obj_set_cfunc_madi(gl, "drop!", offsetB_gl_num, num, NULL);
    madi_obj_set_cfunc_madi(gl, "rest!", restB_gl, NULL);
    madi_obj_set_cfunc_madi(gl, "reverse!", reverseB_gl, NULL);
    madi_obj_set_cfunc_creturn(gl, "slice!", sliceB_gl_num, num, NULL);
    madi_obj_set_cfunc_creturn(gl, "slice!", sliceB_gl_num_num, num, num, NULL);
    madi_obj_set_cfunc_madi(gl, "swap!", swapB_gl_num_num, num, num, NULL);

    // What they give
    madi_obj_set_cfunc_result(gl, vm->t_bool, "==", NULL);
    madi_obj_set_cfunc_result(gl, vm->t_int, "<=>", "size", NULL);
}
