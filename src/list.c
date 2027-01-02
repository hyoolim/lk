#include "lib.h"
#include "text.h"

// type
static MADI_OBJ_DEF_MARK_FUNC(mark_list) {
    VEC_EACH_PTR(MADI_SEQ_RAW_DATA(self), i, v, if (!MADI_IS_DIRECT(v)) mark(v));
    mark(MADI_OBJ(madi_list_get_hold(self)));
}

void madi_list_type_init(madi_vm_t *vm) {
    vm->t_list = madi_obj_alloc_type(vm->t_seq, sizeof(struct madi_held_list));
    vec_fin(MADI_SEQ_DATA(vm->t_list));
    vec_init(MADI_SEQ_DATA(vm->t_list), sizeof(madi_obj_t *), 16);
    madi_obj_set_mark_func(vm->t_list, mark_list);
}

// new
madi_list_t *madi_list_new(madi_vm_t *vm) {
    return MADI_LIST(madi_obj_alloc(vm->t_list));
}

madi_list_t *madi_list_new_from_darray(madi_vm_t *vm, vec_t *from) {
    madi_list_t *self = madi_list_new(vm);
    vec_assign(MADI_SEQ_DATA(self), from);
    return self;
}

// update
// Returns the position from the start. Right after the last item is fine too. Older recordings can go past
// that, with Nil for what's skipped
static int reach(madi_list_t *self, madi_num_t *index) {
    int at = MADI_NUM_TO_INDEX(index), length = VEC_COUNT(MADI_SEQ_RAW_DATA(self));

    if (at < -length)
        madi_vm_raise_cstr(MADI_VM, "Cannot change an item before the start of the list");

    if (at < 0)
        return at + length;

    if (at <= length)
        return at;

    if (!madi_vm_has_old_caller(MADI_VM)) {
        char message[128];

        snprintf(message,
                 sizeof(message),
                 "Cannot put an item at %d, since the list has %d. Use push! to add one",
                 at,
                 length);
        madi_vm_raise_cstr(MADI_VM, "%s", madi_str_new_from_cstr(MADI_VM, message));
    }

    madi_list_check_item(MADI_OBJ(self), MADI_NIL);

    while (VEC_COUNT(MADI_SEQ_RAW_DATA(self)) < at)
        vec_ptr_push(MADI_SEQ_RAW_DATA(self), MADI_NIL);

    return at;
}

void madi_list_insert(madi_list_t *self, madi_num_t *index, madi_obj_t *value) {
    madi_obj_check_change(MADI_OBJ(self));
    madi_list_check_item(MADI_OBJ(self), value);
    vec_ptr_insert(MADI_SEQ_DATA(self), reach(self, index), madi_obj_add_ref(MADI_OBJ(self), value));
}

madi_obj_t *madi_list_remove(madi_list_t *self, madi_num_t *index) {
    madi_obj_check_change(MADI_OBJ(self));
    madi_obj_t *removed = vec_ptr_get(MADI_SEQ_DATA(self), MADI_NUM_TO_INDEX(index));

    if (removed == NULL)
        madi_vm_raise_cstr(MADI_VM, "Cannot remove an item that isn't there");

    vec_ptr_remove(MADI_SEQ_DATA(self), MADI_NUM_TO_INDEX(index));
    return madi_vm_has_old_methods(MADI_VM) ? MADI_OBJ(self) : removed;
}

void madi_list_set(madi_list_t *self, madi_num_t *index, madi_obj_t *value) {
    madi_obj_check_change(MADI_OBJ(self));
    madi_list_check_item(MADI_OBJ(self), value);
    vec_ptr_set(MADI_SEQ_RAW_DATA(self), reach(self, index), madi_obj_add_ref(MADI_OBJ(self), value));
}

// Replaces as many items as length says, or up to that many from the end if it's negative
void madi_list_set_range(madi_list_t *self, madi_num_t *start, madi_num_t *length, madi_list_t *list) {
    int size = VEC_COUNT(MADI_SEQ_DATA(self)), from = MADI_NUM_TO_INDEX(start), count = MADI_NUM_TO_INDEX(length), to;

    madi_obj_check_change(MADI_OBJ(self));

    // The length was the end in older recordings
    if (madi_vm_has_old_methods(MADI_VM)) {
        madi_seq_check_range(MADI_OBJ(self), from, count);
        to = count;

    } else {
        madi_seq_check_range(MADI_OBJ(self), from, 0);

        if (from < 0)
            from += size;

        to = count < 0 ? size + count : count < size - from ? from + count : size;

        // Leaving out more than what comes after the start replaces nothing
        if (to < from)
            to = from;
    }

    VEC_EACH_PTR(MADI_SEQ_DATA(list), i, v, {
        madi_list_check_item(MADI_OBJ(self), v);
        madi_obj_add_ref(MADI_OBJ(self), v);
    });
    vec_set_range(MADI_SEQ_DATA(self), from, to, MADI_SEQ_DATA(list));
}

// info
static bool add_text(madi_vm_t *vm, vec_t *to, madi_obj_t *v) {
    if (MADI_IS_CHAR(v)) {
        text_push(to, MADI_TO_CHAR(v));
        return true;
    }

    if (!MADI_IS_DIRECT(v) && !madi_obj_is_only_named(v))
        return false;

    if (MADI_IS_DIRECT(v) || v->o.view == vm->t_int->o.view) {
        char digits[NUM_CSTR_SIZE];

        num_to_cstr(MADI_IS_DIRECT(v) ? num_from_int(MADI_TO_INT(v)) : MADI_NUM(v)->data, digits);

        for (char *c = digits; *c != '\0'; c++)
            text_push(to, (uint8_t)*c);

        return true;
    }

    if (v->o.view == vm->t_char->o.view)
        text_push(to, MADI_CHAR_DATA(v));
    else if (v->o.view == vm->t_str->o.view)
        text_concat(to, MADI_SEQ_DATA(v));
    else
        return false;

    return true;
}

madi_obj_t *madi_list_at(madi_list_t *self, madi_num_t *index) {
    int at = MADI_NUM_TO_INDEX(index), length = VEC_COUNT(MADI_SEQ_RAW_DATA(self));
    madi_obj_t *value = vec_ptr_get(MADI_SEQ_RAW_DATA(self), at);

    if (MADI_IS_DIRECT(value))
        vec_ptr_set(MADI_SEQ_RAW_DATA(self),
                    at < 0 ? at + length : at,
                    value = madi_obj_new_from_direct(MADI_OBJ(self), value));

    return value != NULL ? value : MADI_NIL;
}

// The items as one text, or Nil if they aren't all something that's quick to write
static void join_list_obj(madi_obj_t *self, madi_scope_t *local) {
    madi_obj_t *between = MADI_ARG(0);

    if (self->o.slots != NULL || self->o.view != MADI_VM->t_list->o.view ||
        (between->o.view != MADI_VM->t_str->o.view && between->o.view != MADI_VM->t_char->o.view))
        MADI_RETURN(MADI_NIL);

    madi_str_t *text = madi_str_new(MADI_VM);

    VEC_EACH_PTR(MADI_SEQ_DATA(self), i, v, {
        if ((i > 0 && !add_text(MADI_VM, MADI_SEQ_DATA(text), between)) || !add_text(MADI_VM, MADI_SEQ_DATA(text), v))
            MADI_RETURN(MADI_NIL);
    });
    MADI_RETURN(text);
}

struct sort_item {
    madi_obj_t *key, *v;
    int at;
};

static int cmp_key(madi_obj_t *a, madi_obj_t *b) {
    if (MADI_IS_CHAR(a))
        return MADI_IS_CHAR(b) ? text_cmp_chars(MADI_TO_CHAR(a), MADI_TO_CHAR(b))
                               : text_cmp_char(MADI_TO_CHAR(a), MADI_SEQ_DATA(b));

    if (MADI_IS_CHAR(b))
        return -text_cmp_char(MADI_TO_CHAR(b), MADI_SEQ_DATA(a));

    if (!MADI_IS_DIRECT(a) && a->o.view == MADI_VM_OF(a)->t_str->o.view)
        return vec_cmp(MADI_SEQ_DATA(a), MADI_SEQ_DATA(b));

    return num_cmp(MADI_IS_DIRECT(a) ? num_from_int(MADI_TO_INT(a)) : MADI_NUM(a)->data,
                   MADI_IS_DIRECT(b) ? num_from_int(MADI_TO_INT(b)) : MADI_NUM(b)->data);
}

// Equal ones stay in the same order
static int cmp_sort_item(const void *a, const void *b) {
    const struct sort_item *x = a, *y = b;
    int cmp = cmp_key(x->key, y->key);

    return cmp != 0 ? cmp : x->at - y->at;
}

// Whether a sign still does for two of these what it did from the start. The first of several functions is the one that
// takes something of the same type
static bool has_basic(madi_obj_t *type, const char *sign, enum madi_basic basic) {
    madi_obj_t *func = madi_obj_get_value_by_cstr(type, sign);

    if (func != NULL && MADI_OBJ_IS_GFUNC(func))
        func = VEC_AT_PTR(MADI_GFUNC(func)->funcs, 0);

    return func != NULL && MADI_OBJ_IS_CFUNC(func) && MADI_CFUNC(func)->basic == basic;
}

// Whether all of these are texts or whole numbers, so that nothing else has to run to compare them
static bool has_plain_keys(madi_vm_t *vm, vec_t *keys) {
    madi_view_t *view = NULL;

    for (int i = 0; i < VEC_COUNT(keys); i++) {
        madi_obj_t *v = VEC_AT_PTR(keys, i);
        madi_view_t *now = MADI_IS_INT(v) ? vm->t_int->o.view : MADI_IS_CHAR(v) ? vm->t_str->o.view : v->o.view;

        if ((now != vm->t_int->o.view && now != vm->t_str->o.view) || (view != NULL && now != view) ||
            (!MADI_IS_DIRECT(v) && !madi_obj_is_only_named(v)))
            return false;

        view = now;
    }

    return view == NULL || has_basic(view == vm->t_str->o.view ? vm->t_str : vm->t_int, "<=>", MADI_BASIC_CMP);
}

// Gives the view of a text or a whole number, which are quick to compare, or NULL for anything else
static madi_view_t *find_plain_view(madi_vm_t *vm, madi_obj_t *v) {
    if (MADI_IS_DIRECT(v))
        return MADI_IS_INT(v) ? vm->t_int->o.view : vm->t_str->o.view;

    return (v->o.view == vm->t_str->o.view || v->o.view == vm->t_int->o.view) && madi_obj_is_only_named(v) ? v->o.view
                                                                                                           : NULL;
}

// Whether something is in the list, or Nil if finding out needs more than C
static void has_list_obj(madi_obj_t *self, madi_scope_t *local) {
    madi_obj_t *wanted = MADI_ARG(0);
    madi_view_t *view = find_plain_view(MADI_VM, wanted);

    if (view == NULL || !madi_obj_is_only_named(self) || self->o.view != MADI_VM->t_list->o.view ||
        !has_basic(view == MADI_VM->t_str->o.view ? MADI_VM->t_str : MADI_VM->t_int, "==", MADI_BASIC_EQ))
        MADI_RETURN(MADI_NIL);

    VEC_EACH_PTR(MADI_SEQ_RAW_DATA(self), i, v, {
        if (find_plain_view(MADI_VM, v) != view)
            MADI_RETURN(MADI_NIL);

        if (cmp_key(wanted, v) == 0)
            MADI_RETURN(MADI_TRUE);
    });
    MADI_RETURN(MADI_FALSE);
}

// Sorts by what's at the same place in the other list, or returns False if that needs more than C
static void sort_by_keysB_list_list(madi_obj_t *self, madi_scope_t *local) {
    vec_t *items = MADI_SEQ_RAW_DATA(self), *keys = MADI_SEQ_RAW_DATA(MADI_ARG(0));
    int length = VEC_COUNT(items);
    bool is_sorted = true;

    if (VEC_COUNT(keys) != length || !has_plain_keys(MADI_VM, keys))
        MADI_RETURN(MADI_FALSE);

    for (int i = 1; is_sorted && i < length; i++)
        is_sorted = cmp_key(VEC_AT_PTR(keys, i - 1), VEC_AT_PTR(keys, i)) <= 0;

    if (is_sorted)
        MADI_RETURN(MADI_TRUE);

    madi_obj_check_change(self);
    struct sort_item *sorted = mem_alloc(sizeof(struct sort_item) * (size_t)length);

    for (int i = 0; i < length; i++)
        sorted[i] = (struct sort_item){VEC_AT_PTR(keys, i), VEC_AT_PTR(items, i), i};

    qsort(sorted, (size_t)length, sizeof(struct sort_item), cmp_sort_item);

    for (int i = 0; i < length; i++)
        vec_ptr_set(items, i, sorted[i].v);

    mem_free(sorted);
    MADI_RETURN(MADI_TRUE);
}

void madi_list_flatten(madi_obj_t *self, madi_scope_t *local) {
    madi_scope_t *caller = local->caller;
    if (!VEC_IS_INIT(&caller->stack))
        vec_ptr_init(&caller->stack);
    vec_concat(&caller->stack, MADI_SEQ_DATA(self));
}

// bind all c funcs to madi equiv
void madi_list_lib_init(madi_vm_t *vm) {
    madi_obj_t *list = vm->t_list, *obj = vm->t_obj, *num = vm->t_num;
    madi_global_set("List", list);

    // update
    madi_obj_set_cfunc_cvoid(list, "insert!", madi_list_insert, num, obj, NULL);
    madi_obj_set_cfunc_creturn(list, "remove!", madi_list_remove, num, NULL);
    madi_obj_set_cfunc_cvoid(list, "set!", madi_list_set, num, obj, NULL);
    madi_obj_set_cfunc_cvoid(list, "set!", madi_list_set_range, num, num, list, NULL);

    // info
    madi_obj_set_cfunc_creturn(list, "at", madi_list_at, num, NULL);
    madi_func_set_basic(list, "at", MADI_BASIC_AT, false);
    madi_obj_set_cfunc_madi(list, "_join", join_list_obj, obj, NULL);
    madi_obj_set_cfunc_madi(list, "_quick_has", has_list_obj, obj, NULL);
    madi_obj_set_cfunc_madi(list, "_sort_by_keys!", sort_by_keysB_list_list, list, NULL);
    madi_obj_set_cfunc_madi(list, "*", madi_list_flatten, NULL);
}
