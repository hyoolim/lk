#include "seq.h"
#include "char.h"
#include "hold.h"
#include "lib.h"
#include "num.h"
#include "str.h"

// ext map - types
static void alloc_seq(lk_obj_t *self, lk_obj_t *parent) {
    vec_copy(VEC(self), VEC(parent));
}

static void free_seq(lk_obj_t *self) {
    vec_fin(RAW_VEC(self));
}

// Gives every number in a list an object
void lk_seq_make_objects(lk_obj_t *self) {
    vec_t *items = RAW_VEC(self);

    self->o.mark.has_direct = false;
    self->o.mark.no_direct = true;

    for (int i = 0; i < VEC_COUNT(items); i++) {
        lk_obj_t *v = VEC_ATPTR(items, i);

        if (IS_DIRECT(v))
            vec_ptr_set(items, i, lk_obj_new_from_direct(self, v));
    }
}

void lk_seq_type_init(lk_vm_t *vm) {
    vm->t_seq = lk_obj_alloc_type(vm->t_obj, sizeof(lk_seq_t));
    vec_init(VEC(vm->t_seq), 1, 16);
    lk_obj_set_alloc_func(vm->t_seq, alloc_seq);
    lk_obj_set_free_func(vm->t_seq, free_seq);
}

static bool is_text(lk_obj_t *self) {
    return VEC(self)->buf->item_size == sizeof(uint8_t);
}

// What's in a list are pointers, which can't be mixed with the characters of a text
static bool is_same_kind(lk_obj_t *self, lk_obj_t *other) {
    // Both are texts
    if (self->o.view == VM->t_str->o.view && other->o.view == self->o.view)
        return true;

    return VEC(self)->buf->item_size == VEC(other)->buf->item_size &&
           LK_OBJ_ISTYPE(self, VM->t_list) == LK_OBJ_ISTYPE(other, VM->t_list);
}

void lk_seq_check_range(lk_obj_t *self, int from, int to) {
    int length = lk_seq_size(RAW_VEC(self));

    if (from < -length || from > length || to < -length)
        lk_vm_raise_cstr(VM, "Cannot change a range that starts or ends outside");
}

// ext map - funcs
static void at_gl_vec(lk_obj_t *self, lk_scope_t *local) {
    lk_list_t *ret = LK_VEC(lk_obj_clone(self));
    vec_t *sl = VEC(self), *rl = VEC(ret), *indexes = VEC(ARG(0));

    if (is_text(self)) {
        lk_str_t *result = lk_str_new(VM);

        VEC_EACH(indexes, i, v, {
            uint32_t c;

            if (!text_get(sl, *(int *)v, &c))
                lk_vm_raise_cstr(VM, "Cannot get an item that isn't there");

            text_push(VEC(result), c);
        });

        RETURN(result);
    }

    VEC_EACH(indexes, i, v, {
        if (vec_get(sl, *(int *)v) == NULL)
            lk_vm_raise_cstr(VM, "Cannot get an item that isn't there");
    });

    vec_limit(rl, VEC_COUNT(indexes));
    VEC_EACH(indexes, i, v, vec_set(rl, i, vec_get(sl, *(int *)v)););
    RETURN(ret);
}

static void clearB_gl(lk_obj_t *self, lk_scope_t *local) {
    lk_obj_check_change(self);
    vec_clear(VEC(self));
    RETURN(self);
}

static void cmp_gl_gl(lk_obj_t *self, lk_scope_t *local) {
    if (!is_same_kind(self, ARG(0)))
        lk_vm_raise_cstr(VM, "Cannot compare %s to %s", lk_check_describe(self), lk_check_describe(ARG(0)));

    int cmp = vec_cmp(VEC(self), VEC(ARG(0)));
    RETURN(lk_num_new_from_int(VM, (cmp > 0) - (cmp < 0)));
}

static void concat(lk_obj_t *self, lk_obj_t *other) {
    if (self->o.view != VM->t_str->o.view && LK_OBJ_ISTYPE(self, VM->t_list)) {
        VEC_EACH_PTR(VEC(other), i, v, {
            lk_list_check_item(self, v);
            lk_obj_add_ref(self, v);
        });
    }

    (is_text(self) ? text_concat : vec_concat)(VEC(self), VEC(other));
}

static void concatB_gl_gl(lk_obj_t *self, lk_scope_t *local) {
    lk_obj_check_change(self);

    if (!is_same_kind(self, ARG(0)))
        lk_vm_raise_cstr(VM, "Cannot add %s to %s", lk_check_describe(ARG(0)), lk_check_describe(self));

    concat(self, ARG(0));
    RETURN(self);
}

// Does the same without a call. Returns false if there's more to it
bool lk_seq_concat(lk_obj_t *self, lk_obj_t *func, lk_obj_t *other) {
    if (!LK_OBJ_ISCFUNC(func) || lk_obj_is_frozen(self) || lk_obj_is_out_of_reach(self))
        return false;

    if (LK_CFUNC(func)->cfunc.lk == lk_str_add_char && other->o.view == VM->t_char->o.view && is_text(self)) {
        text_push(VEC(self), CHAR(other));
        return true;
    }

    if (LK_CFUNC(func)->cfunc.lk != concatB_gl_gl || !is_same_kind(self, other) ||
        (self->o.view == VM->t_list->o.view && lk_list_get_hold(self) != NULL))
        return false;

    concat(self, other);
    return true;
}

static void size_gl(lk_obj_t *self, lk_scope_t *local) {
    RETURN(lk_num_new_from_int(VM, lk_seq_size(RAW_VEC(self))));
}

static void eq_gl_gl(lk_obj_t *self, lk_scope_t *local) {
    RETURN(is_same_kind(self, ARG(0)) && VEC_EQ(VEC(self), VEC(ARG(0))) ? TRUE : FALSE);
}

static void limitB_gl_num(lk_obj_t *self, lk_scope_t *local) {
    lk_obj_check_change(self);
    int limit = CSIZE(ARG(0)), length = lk_seq_size(RAW_VEC(self));

    // Leaving out more than there is leaves nothing
    (is_text(self) ? text_limit : vec_limit)(RAW_VEC(self), limit < -length ? 0 : limit);
    RETURN(self);
}

static void offsetB_gl_num(lk_obj_t *self, lk_scope_t *local) {
    lk_obj_check_change(self);
    int offset = CSIZE(ARG(0)), length = lk_seq_size(RAW_VEC(self));

    // The last ones are all of them if there are fewer
    (is_text(self) ? text_offset : vec_offset)(RAW_VEC(self), offset < -length ? 0 : offset);
    RETURN(self);
}

static void restB_gl(lk_obj_t *self, lk_scope_t *local) {
    lk_obj_check_change(self);
    (is_text(self) ? text_offset : vec_offset)(RAW_VEC(self), 1);
    RETURN(self);
}

static void reverseB_gl(lk_obj_t *self, lk_scope_t *local) {
    lk_obj_check_change(self);
    (is_text(self) ? text_reverse : vec_reverse)(VEC(self));
    RETURN(self);
}

static void sliceB_gl_num_num(lk_obj_t *self, lk_scope_t *local) {
    lk_obj_check_change(self);
    (is_text(self) ? text_slice : vec_slice)(VEC(self), CSIZE(ARG(0)), CSIZE(ARG(1)));
    RETURN(self);
}

static void swapB_gl_num_num(lk_obj_t *self, lk_scope_t *local) {
    lk_obj_check_change(self);
    int x = CSIZE(ARG(0)), y = CSIZE(ARG(1)), length = lk_seq_size(RAW_VEC(self));

    if (x < 0)
        x += length;

    if (y < 0)
        y += length;

    if (x < 0 || x >= length || y < 0 || y >= length)
        lk_vm_raise_cstr(VM, "Cannot swap an item that isn't there");

    (is_text(self) ? text_swap : vec_swap)(RAW_VEC(self), x, y);
    RETURN(self);
}

void lk_seq_lib_init(lk_vm_t *vm) {
    lk_obj_t *gl = vm->t_seq, *num = vm->t_num, *vec = vm->t_vec;

    lk_global_set("Sequence", gl);
    lk_obj_set_cfunc_lk(gl, "at", at_gl_vec, vec, NULL);
    lk_obj_set_cfunc_lk(gl, "clear!", clearB_gl, NULL);
    lk_obj_set_cfunc_lk(gl, "<=>", cmp_gl_gl, gl, NULL);
    lk_func_set_basic(gl, "<=>", LK_BASIC_CMP, false);
    lk_obj_set_cfunc_lk(gl, "++=", concatB_gl_gl, gl, NULL);
    lk_obj_set_cfunc_lk(gl, "size", size_gl, NULL);
    lk_func_set_basic(gl, "size", LK_BASIC_SIZE, false);
    lk_obj_set_cfunc_lk(gl, "==", eq_gl_gl, gl, NULL);
    lk_func_set_basic(gl, "==", LK_BASIC_EQ, false);
    lk_obj_set_cfunc_lk(gl, "limit!", limitB_gl_num, num, NULL);
    lk_obj_set_cfunc_lk(gl, "offset!", offsetB_gl_num, num, NULL);
    lk_obj_set_cfunc_lk(gl, "rest!", restB_gl, NULL);
    lk_obj_set_cfunc_lk(gl, "reverse!", reverseB_gl, NULL);
    lk_obj_set_cfunc_lk(gl, "slice!", sliceB_gl_num_num, num, num, NULL);
    lk_obj_set_cfunc_lk(gl, "swap!", swapB_gl_num_num, num, num, NULL);

    // What they give
    lk_obj_set_cfunc_result(gl, vm->t_bool, "==", NULL);
    lk_obj_set_cfunc_result(gl, vm->t_int, "<=>", "size", NULL);
}
