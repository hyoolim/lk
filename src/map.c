#include "lib.h"

// Keys
enum { MAX_KEY_DEPTH = 64 };

static bool is_key(madi_obj_t *k, int depth) {
    madi_vm_t *vm = MADI_VM_OF(k);

    if (MADI_OBJ_IS_TYPE(k, vm->t_str) || MADI_OBJ_IS_TYPE(k, vm->t_num) || MADI_OBJ_IS_TYPE(k, vm->t_char) ||
        k == vm->t_true || k == vm->t_false)
        return true;

    if (!MADI_OBJ_IS_TYPE(k, vm->t_list) || depth >= MAX_KEY_DEPTH)
        return false;

    VEC_EACH_PTR(MADI_SEQ_DATA(k), i, v, if (!is_key(v, depth + 1)) return false);
    return true;
}

bool madi_map_is_key(madi_obj_t *k) {
    return is_key(k, 0);
}

static void check_key(madi_obj_t *k) {
    if (!is_key(k, 0))
        madi_vm_raise_cstr(MADI_VM_OF(k),
                           MADI_OBJ_IS_TYPE(k, MADI_VM_OF(k)->t_list)
                               ? "A list can only be a key if it just has text, numbers and other lists like that"
                               : "A key has to be text, a number, True, False or a list of those, not %s",
                           madi_check_describe(k));
}

// What's equal has to get the same number, such as 1 and 1.0
static uint32_t hash_key(madi_obj_t *k) {
    madi_vm_t *vm = MADI_VM_OF(k);
    uint64_t hash = 0;

    if (MADI_OBJ_IS_TYPE(k, vm->t_str)) {
        hash = (uint32_t)vec_hc(MADI_SEQ_DATA(k));

    } else if (MADI_OBJ_IS_TYPE(k, vm->t_num)) {
        num_t num = MADI_NUM(k)->data, whole;

        if (num.type == NUM_TYPE_DOUBLE && num_to_int(num.d, &whole) && (double)whole.i == num.d)
            num = whole;

        if (num.type == NUM_TYPE_INT)
            hash = (uint64_t)num.i;
        else
            memcpy(&hash, &num.d, sizeof(hash));

    } else if (MADI_OBJ_IS_TYPE(k, vm->t_char)) {
        hash = MADI_CHAR_DATA(k);

    } else if (MADI_OBJ_IS_TYPE(k, vm->t_list)) {
        VEC_EACH_PTR(MADI_SEQ_DATA(k), i, v, hash = hash * 31 + hash_key(v) + 1);

    } else {
        hash = k == vm->t_true;
    }

    // Spreads numbers and texts that are close to each other over all of the bits
    hash = (hash ^ (hash >> 32)) * 0x9e3779b97f4a7c15u;
    return (uint32_t)(hash >> 32);
}

static uint32_t hash_map_key(const void *k) {
    return hash_key((madi_obj_t *)k);
}

static bool is_same_key(madi_obj_t *a, madi_obj_t *b) {
    madi_vm_t *vm = MADI_VM_OF(a);

    if (a == b)
        return true;

    if (MADI_OBJ_IS_TYPE(a, vm->t_str))
        return MADI_OBJ_IS_TYPE(b, vm->t_str) && VEC_EQ(MADI_SEQ_DATA(a), MADI_SEQ_DATA(b));

    if (MADI_OBJ_IS_TYPE(a, vm->t_num))
        return MADI_OBJ_IS_TYPE(b, vm->t_num) && num_cmp(MADI_NUM(a)->data, MADI_NUM(b)->data) == 0;

    if (MADI_OBJ_IS_TYPE(a, vm->t_char))
        return MADI_OBJ_IS_TYPE(b, vm->t_char) && MADI_CHAR_DATA(a) == MADI_CHAR_DATA(b);

    if (!MADI_OBJ_IS_TYPE(a, vm->t_list) || !MADI_OBJ_IS_TYPE(b, vm->t_list) ||
        VEC_COUNT(MADI_SEQ_DATA(a)) != VEC_COUNT(MADI_SEQ_DATA(b)))
        return false;

    VEC_EACH_PTR(MADI_SEQ_DATA(a), i, v, if (!is_same_key(v, VEC_AT_PTR(MADI_SEQ_DATA(b), i))) return false);
    return true;
}

static int compare_map_key(const void *a, const void *b) {
    return !is_same_key((madi_obj_t *)a, (madi_obj_t *)b);
}

// Text and lists can change, which would lose what's under them. So the map has its own that can't
static madi_obj_t *copy_key(madi_obj_t *k) {
    madi_vm_t *vm = MADI_VM_OF(k);

    if (MADI_OBJ_IS_TYPE(k, vm->t_str)) {
        if (madi_obj_is_frozen(k))
            return k;

        k = MADI_OBJ(madi_str_new_from_darray(vm, MADI_SEQ_DATA(k)));

    } else if (MADI_OBJ_IS_TYPE(k, vm->t_list)) {
        madi_list_t *copy = madi_list_new(vm);

        VEC_EACH_PTR(
            MADI_SEQ_DATA(k), i, v, vec_ptr_push(MADI_SEQ_DATA(copy), madi_obj_add_ref(MADI_OBJ(copy), copy_key(v))));
        k = MADI_OBJ(copy);

    } else {
        return k;
    }

    madi_obj_freeze(k);
    return k;
}

// type
static void alloc_map(madi_obj_t *self, madi_obj_t *parent) {
    ht_init(MADI_MAP_DATA(self), sizeof(struct madi_map_entry), hash_map_key, compare_map_key);
    HT_EACH(MADI_MAP_DATA(parent),
            i,
            *(struct madi_map_entry *)ht_set(MADI_MAP_DATA(self), i->key) = HT_ITEM_VALUE(struct madi_map_entry, i););
    MADI_MAP(self)->next_order = MADI_MAP(parent)->next_order;
}

static MADI_OBJ_DEF_MARK_FUNC(mark_map) {
    HT_EACH(MADI_MAP_DATA(self), i, mark(MADI_OBJ(i->key)); mark(HT_ITEM_VALUE(madi_obj_t *, i)););
    mark(MADI_OBJ(MADI_MAP(self)->hold));
}

static void free_map(madi_obj_t *self) {
    ht_fin(MADI_MAP_DATA(self));
}

void madi_map_type_init(madi_vm_t *vm) {
    vm->t_map = madi_obj_alloc_type(vm->t_obj, sizeof(madi_map_t));
    ht_init(MADI_MAP_DATA(vm->t_map), sizeof(struct madi_map_entry), hash_map_key, compare_map_key);
    madi_obj_set_alloc_func(vm->t_map, alloc_map);
    madi_obj_set_mark_func(vm->t_map, mark_map);
    madi_obj_set_free_func(vm->t_map, free_map);
}

// new
madi_map_t *madi_map_new(madi_vm_t *vm) {
    return MADI_MAP(madi_obj_alloc(vm->t_map));
}

// update
// Same as madi_obj_check_change, but it's no change if everything is as it was in the end
static void check_change(madi_map_t *self) {
    madi_vm_t *vm = MADI_VM;
    bool has_changed = vm->has_changed;

    if (!has_changed && MADI_OBJ(self)->o.made < vm->noted_since)
        madi_note_map(vm, self);

    has_changed = vm->has_changed;
    madi_obj_check_change(MADI_OBJ(self));
    vm->has_changed = has_changed;
}

void madi_map_clear(madi_map_t *self) {
    if (ht_length(MADI_MAP_DATA(self)) != 0 || madi_obj_is_frozen(MADI_OBJ(self)) ||
        madi_obj_is_out_of_reach(MADI_OBJ(self)))
        check_change(self);

    ht_clear(MADI_MAP_DATA(self));
}

// The key has to be one that check_key accepts
void madi_map_set(madi_map_t *self, madi_obj_t *k, madi_obj_t *v) {
    ht_item_t *item = ht_get(MADI_MAP_DATA(self), k);

    if (item != NULL) {
        HT_ITEM_VALUE(madi_obj_t *, item) = madi_obj_add_ref(MADI_OBJ(self), v);
        return;
    }

    k = madi_obj_add_ref(MADI_OBJ(self), copy_key(k));
    *(struct madi_map_entry *)ht_set(MADI_MAP_DATA(self), k) =
        (struct madi_map_entry){.value = madi_obj_add_ref(MADI_OBJ(self), v), .order = self->next_order++};
}

void madi_map_set_checked(madi_map_t *self, madi_obj_t *key, madi_obj_t *value) {
    check_change(self);
    check_key(key);
    madi_map_check_item(self, key, value);
    madi_map_set(self, key, value);
}

// Returns what was there, or Nil
madi_obj_t *madi_map_remove(madi_map_t *self, madi_obj_t *key) {
    madi_obj_t *value = madi_map_at(self, key);

    check_change(self);
    ht_unset(MADI_MAP_DATA(self), key);
    return value;
}

// info
madi_obj_t *madi_map_at(madi_map_t *self, madi_obj_t *key) {
    check_key(key);
    ht_item_t *item = ht_get(MADI_MAP_DATA(self), key);
    return item != NULL ? HT_ITEM_VALUE(madi_obj_t *, item) : MADI_NIL;
}

madi_bool_t *madi_map_has(madi_map_t *self, madi_obj_t *key) {
    check_key(key);
    return ht_get(MADI_MAP_DATA(self), key) != NULL ? MADI_TRUE : MADI_FALSE;
}

static madi_bool_t *is_key_map_obj(madi_map_t *self, madi_obj_t *v) {
    return is_key(v, 0) ? MADI_TRUE : MADI_FALSE;
}

madi_obj_t *madi_map_get(madi_map_t *self, madi_obj_t *k) {
    ht_item_t *i = ht_get(MADI_MAP_DATA(self), k);
    return i != NULL ? HT_ITEM_VALUE(madi_obj_t *, i) : NULL;
}

static int compare_order(const void *a, const void *b) {
    int64_t x = HT_ITEM_VALUE(struct madi_map_entry, *(ht_item_t *const *)a).order;
    int64_t y = HT_ITEM_VALUE(struct madi_map_entry, *(ht_item_t *const *)b).order;

    return (x > y) - (x < y);
}

// Returns the keys or the values, in the order in which the keys were added
static madi_list_t *to_list(madi_map_t *self, bool is_keys) {
    madi_list_t *list = madi_list_new(MADI_VM);
    int length = ht_length(MADI_MAP_DATA(self)), count = 0;

    if (length == 0)
        return list;

    ht_item_t **items = mem_alloc(sizeof(ht_item_t *) * length);

    HT_EACH(MADI_MAP_DATA(self), i, items[count++] = i);
    qsort(items, (size_t)length, sizeof(ht_item_t *), compare_order);

    for (int i = 0; i < length; i++) {
        madi_obj_t *v = is_keys ? MADI_OBJ(items[i]->key) : HT_ITEM_VALUE(madi_obj_t *, items[i]);
        vec_ptr_push(MADI_SEQ_DATA(list), madi_obj_add_ref(MADI_OBJ(list), v));
    }

    mem_free(items);
    return list;
}

madi_list_t *madi_map_keys(madi_map_t *self) {
    return to_list(self, true);
}

madi_num_t *madi_map_size(madi_map_t *self) {
    return madi_num_new_from_int(MADI_VM, ht_length(MADI_MAP_DATA(self)));
}

madi_list_t *madi_map_values(madi_map_t *self) {
    return to_list(self, false);
}

// bind all c funcs to madi equiv
void madi_map_lib_init(madi_vm_t *vm) {
    madi_obj_t *map = vm->t_map, *obj = vm->t_obj;
    madi_global_set("Map", map);

    // update
    madi_obj_set_cfunc_cvoid(map, "clear!", madi_map_clear, NULL);
    madi_obj_set_cfunc_cvoid(map, "set!", madi_map_set_checked, obj, obj, NULL);

    madi_obj_set_cfunc_creturn(map, "remove!", madi_map_remove, obj, NULL);

    // info
    madi_obj_set_cfunc_creturn(map, "has?", madi_map_has, obj, NULL);
    madi_obj_set_cfunc_creturn(map, "_key?", is_key_map_obj, obj, NULL);
    madi_obj_set_cfunc_creturn(map, "at", madi_map_at, obj, NULL);
    madi_obj_set_cfunc_creturn(map, "size", madi_map_size, NULL);
    madi_obj_set_cfunc_creturn(map, "keys", madi_map_keys, NULL);
    madi_obj_set_cfunc_creturn(map, "values", madi_map_values, NULL);

    // What they give
    madi_obj_set_cfunc_result(map, vm->t_bool, "has?", NULL);
    madi_obj_set_cfunc_result(map, vm->t_int, "size", NULL);
    madi_obj_set_cfunc_result(map, vm->t_list, "keys", "values", NULL);
}
