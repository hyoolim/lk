#include "vec.h"
#include "lib.h"
#include "num.h"

// ext map - types
void madi_vec_type_init(madi_vm_t *vm) {
    vm->t_vec = madi_obj_alloc_type(vm->t_seq, sizeof(madi_seq_t));
    vec_fin(MADI_SEQ_DATA(vm->t_vec));
    vec_init(MADI_SEQ_DATA(vm->t_vec), sizeof(int), 16);
}

// ext map - funcs
static void at_vec_num(madi_obj_t *self, madi_scope_t *local) {
    int *v = vec_get(MADI_SEQ_DATA(self), MADI_NUM_TO_INDEX(MADI_ARG(0)));

    MADI_RETURN(v != NULL ? MADI_OBJ(madi_num_new_from_int(MADI_VM, *v)) : MADI_NIL);
}

#define AT(i) (*(int *)VEC_AT(values, *(int *)VEC_AT(indexes, (i))))
#define SWAP(x, y) \
    do { \
        t = *(int *)VEC_AT(indexes, (x)); \
        *(int *)VEC_AT(indexes, (x)) = *(int *)VEC_AT(indexes, (y)); \
        *(int *)VEC_AT(indexes, (y)) = t; \
    } while (0)

static void quicksort_hoare(vec_t *values, vec_t *indexes, int low, int hi) {
    if (low < hi) {
        int l = low, h = hi, p = AT(hi), t;

        do {
            while (l < h && AT(l) <= p)
                l++;
            while (h > l && AT(h) >= p)
                h--;
            if (l < h)
                SWAP(l, h);
        } while (l < h);

        SWAP(l, hi);
        quicksort_hoare(values, indexes, low, l - 1);
        quicksort_hoare(values, indexes, l + 1, hi);
    }
}

static void grade_vec(madi_obj_t *self, madi_scope_t *local) {
    madi_vec_t *indexes = MADI_VEC(madi_obj_alloc(MADI_VM->t_vec));
    vec_t *sl = MADI_SEQ_DATA(self), *il = MADI_SEQ_DATA(indexes);

    vec_resize(il, VEC_COUNT(sl));
    VEC_EACH(il, i, v, *(int *)v = i);
    quicksort_hoare(sl, il, 0, VEC_COUNT(il) - 1);
    MADI_RETURN(indexes);
}

// What's skipped to get to a position after the end is 0
static int check_at(madi_obj_t *self, madi_obj_t *index) {
    int at = MADI_NUM_TO_INDEX(index);

    madi_obj_check_change(self);

    if (at < -VEC_COUNT(MADI_SEQ_DATA(self)))
        madi_vm_raise_cstr(MADI_VM, "Cannot change an item before the start of the vector");

    return at;
}

static void insertB_vec_num_num(madi_obj_t *self, madi_scope_t *local) {
    int at = check_at(self, MADI_ARG(0)), value = MADI_NUM_TO_INDEX(MADI_ARG(1));

    vec_insert(MADI_SEQ_DATA(self), at, &value);
    MADI_RETURN(self);
}

static void removeB_vec_num(madi_obj_t *self, madi_scope_t *local) {
    madi_obj_check_change(self);
    int i = MADI_NUM_TO_INDEX(MADI_ARG(0));
    int *v = vec_get(MADI_SEQ_DATA(self), i);
    madi_obj_t *removed = v != NULL ? MADI_OBJ(madi_num_new_from_int(MADI_VM, *v)) : MADI_NIL;

    vec_remove(MADI_SEQ_DATA(self), i);
    MADI_RETURN(removed);
}

static void setB_vec_num_num(madi_obj_t *self, madi_scope_t *local) {
    int at = check_at(self, MADI_ARG(0)), value = MADI_NUM_TO_INDEX(MADI_ARG(1));

    vec_set(MADI_SEQ_DATA(self), at, &value);
    MADI_RETURN(self);
}

void madi_vec_lib_init(madi_vm_t *vm) {
    madi_obj_t *vec = vm->t_vec, *num = vm->t_num;

    madi_global_set("Vector", vec);
    madi_obj_set_cfunc_madi(vec, "at", at_vec_num, num, NULL);
    madi_obj_set_cfunc_madi(vec, "grade", grade_vec, NULL);
    madi_obj_set_cfunc_madi(vec, "insert!", insertB_vec_num_num, num, num, NULL);
    madi_obj_set_cfunc_madi(vec, "remove!", removeB_vec_num, num, NULL);
    madi_obj_set_cfunc_madi(vec, "set!", setB_vec_num_num, num, num, NULL);
}
