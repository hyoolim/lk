#include "lib.h"

// Keys
enum { MAX_KEY_DEPTH = 64 };

static bool is_key(madi_obj_t *k, int depth) {
    madi_vm_t *vm = MADI_VM(k);

    if (MADI_OBJ_ISTYPE(k, vm->t_str) || MADI_OBJ_ISTYPE(k, vm->t_num) || MADI_OBJ_ISTYPE(k, vm->t_char) ||
        k == vm->t_true || k == vm->t_false)
        return true;

    if (!MADI_OBJ_ISTYPE(k, vm->t_list) || depth >= MAX_KEY_DEPTH)
        return false;

    VEC_EACH_PTR(VEC(k), i, v, if (!is_key(v, depth + 1)) return false);
    return true;
}

static void check_key(madi_obj_t *k) {
    if (!is_key(k, 0))
        madi_vm_raise_cstr(MADI_VM(k),
                           MADI_OBJ_ISTYPE(k, MADI_VM(k)->t_list)
                               ? "A list can only be a key if it just has text, numbers and other lists like that"
                               : "A key has to be text, a number, True, False or a list of those, not %s",
                           madi_check_describe(k));
}

// What's equal has to get the same number, such as 1 and 1.0
static uint32_t hash_key(madi_obj_t *k) {
    madi_vm_t *vm = MADI_VM(k);
    uint64_t hash = 0;

    if (MADI_OBJ_ISTYPE(k, vm->t_str)) {
        hash = (uint32_t)vec_hc(VEC(k));

    } else if (MADI_OBJ_ISTYPE(k, vm->t_num)) {
        num_t num = MADI_NUMBER(k)->data, whole;

        if (num.type == NUM_TYPE_DOUBLE && num_to_int(num.d, &whole) && (double)whole.i == num.d)
            num = whole;

        if (num.type == NUM_TYPE_INT)
            hash = (uint64_t)num.i;
        else
            memcpy(&hash, &num.d, sizeof(hash));

    } else if (MADI_OBJ_ISTYPE(k, vm->t_char)) {
        hash = CHAR(k);

    } else if (MADI_OBJ_ISTYPE(k, vm->t_list)) {
        VEC_EACH_PTR(VEC(k), i, v, hash = hash * 31 + hash_key(v) + 1);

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
    madi_vm_t *vm = MADI_VM(a);

    if (a == b)
        return true;

    if (MADI_OBJ_ISTYPE(a, vm->t_str))
        return MADI_OBJ_ISTYPE(b, vm->t_str) && VEC_EQ(VEC(a), VEC(b));

    if (MADI_OBJ_ISTYPE(a, vm->t_num))
        return MADI_OBJ_ISTYPE(b, vm->t_num) && num_cmp(MADI_NUMBER(a)->data, MADI_NUMBER(b)->data) == 0;

    if (MADI_OBJ_ISTYPE(a, vm->t_char))
        return MADI_OBJ_ISTYPE(b, vm->t_char) && CHAR(a) == CHAR(b);

    if (!MADI_OBJ_ISTYPE(a, vm->t_list) || !MADI_OBJ_ISTYPE(b, vm->t_list) || VEC_COUNT(VEC(a)) != VEC_COUNT(VEC(b)))
        return false;

    VEC_EACH_PTR(VEC(a), i, v, if (!is_same_key(v, VEC_ATPTR(VEC(b), i))) return false);
    return true;
}

static int compare_map_key(const void *a, const void *b) {
    return !is_same_key((madi_obj_t *)a, (madi_obj_t *)b);
}

// Text and lists can change, which would lose what's under them. So the map has its own that can't
static madi_obj_t *copy_key(madi_obj_t *k) {
    madi_vm_t *vm = MADI_VM(k);

    if (MADI_OBJ_ISTYPE(k, vm->t_str)) {
        if (madi_obj_is_frozen(k))
            return k;

        k = MADI_OBJ(madi_str_new_from_darray(vm, VEC(k)));

    } else if (MADI_OBJ_ISTYPE(k, vm->t_list)) {
        madi_list_t *copy = madi_list_new(vm);

        VEC_EACH_PTR(VEC(k), i, v, vec_ptr_push(VEC(copy), madi_obj_add_ref(MADI_OBJ(copy), copy_key(v))));
        k = MADI_OBJ(copy);

    } else {
        return k;
    }

    madi_obj_freeze(k);
    return k;
}

// type
static void alloc_map(madi_obj_t *self, madi_obj_t *parent) {
    ht_init(QPHASH(self), sizeof(struct madi_map_entry), hash_map_key, compare_map_key);
    HT_EACH(QPHASH(parent),
            i,
            *(struct madi_map_entry *)ht_set(QPHASH(self), i->key) = HT_ITEM_VALUE(struct madi_map_entry, i););
    MADI_MAP(self)->next_order = MADI_MAP(parent)->next_order;
}

static MADI_OBJ_DEFMARKFUNC(mark_map) {
    HT_EACH(QPHASH(self), i, mark(MADI_OBJ(i->key)); mark(HT_ITEM_VALUE(madi_obj_t *, i)););
    mark(MADI_OBJ(MADI_MAP(self)->hold));
}

static void free_map(madi_obj_t *self) {
    ht_fin(QPHASH(self));
}

void madi_map_type_init(madi_vm_t *vm) {
    vm->t_map = madi_obj_alloc_type(vm->t_obj, sizeof(madi_map_t));
    ht_init(QPHASH(vm->t_map), sizeof(struct madi_map_entry), hash_map_key, compare_map_key);
    madi_obj_set_alloc_func(vm->t_map, alloc_map);
    madi_obj_set_mark_func(vm->t_map, mark_map);
    madi_obj_set_free_func(vm->t_map, free_map);
}

// new
madi_map_t *madi_map_new(madi_vm_t *vm) {
    return MADI_MAP(madi_obj_alloc(vm->t_map));
}

// update
void madi_map_clear(madi_map_t *self) {
    madi_obj_check_change(MADI_OBJ(self));
    ht_clear(QPHASH(self));
}

// The key has to be one that check_key accepts
void madi_map_set(madi_map_t *self, madi_obj_t *k, madi_obj_t *v) {
    ht_item_t *item = ht_get(QPHASH(self), k);

    if (item != NULL) {
        HT_ITEM_VALUE(madi_obj_t *, item) = madi_obj_add_ref(MADI_OBJ(self), v);
        return;
    }

    k = madi_obj_add_ref(MADI_OBJ(self), copy_key(k));
    *(struct madi_map_entry *)ht_set(QPHASH(self), k) =
        (struct madi_map_entry){.value = madi_obj_add_ref(MADI_OBJ(self), v), .order = self->next_order++};
}

void madi_map_set_obj_obj(madi_map_t *self, madi_obj_t *key, madi_obj_t *value) {
    madi_obj_check_change(MADI_OBJ(self));
    check_key(key);
    madi_map_check_item(self, value);
    madi_map_set(self, key, value);
}

// Returns what was there, or Nil
madi_obj_t *madi_map_remove(madi_map_t *self, madi_obj_t *key) {
    madi_obj_t *value = madi_map_at(self, key);

    madi_obj_check_change(MADI_OBJ(self));
    ht_unset(QPHASH(self), key);
    return value;
}

// info
madi_obj_t *madi_map_at(madi_map_t *self, madi_obj_t *key) {
    check_key(key);
    ht_item_t *item = ht_get(QPHASH(self), key);
    return item != NULL ? HT_ITEM_VALUE(madi_obj_t *, item) : NIL;
}

madi_bool_t *madi_map_has(madi_map_t *self, madi_obj_t *key) {
    check_key(key);
    return ht_get(QPHASH(self), key) != NULL ? TRUE : FALSE;
}

static madi_bool_t *is_key_map_obj(madi_map_t *self, madi_obj_t *v) {
    return is_key(v, 0) ? TRUE : FALSE;
}

madi_obj_t *madi_map_get(madi_map_t *self, madi_obj_t *k) {
    ht_item_t *i = ht_get(QPHASH(self), k);
    return i != NULL ? HT_ITEM_VALUE(madi_obj_t *, i) : NULL;
}

static int compare_order(const void *a, const void *b) {
    int64_t x = HT_ITEM_VALUE(struct madi_map_entry, *(ht_item_t *const *)a).order;
    int64_t y = HT_ITEM_VALUE(struct madi_map_entry, *(ht_item_t *const *)b).order;

    return (x > y) - (x < y);
}

// Returns the keys or the values, in the order in which the keys were added
static madi_list_t *to_list(madi_map_t *self, bool is_keys) {
    madi_list_t *list = madi_list_new(VM);
    int length = ht_length(QPHASH(self)), count = 0;

    if (length == 0)
        return list;

    ht_item_t **items = mem_alloc(sizeof(ht_item_t *) * length);

    HT_EACH(QPHASH(self), i, items[count++] = i);
    qsort(items, (size_t)length, sizeof(ht_item_t *), compare_order);

    for (int i = 0; i < length; i++) {
        madi_obj_t *v = is_keys ? MADI_OBJ(items[i]->key) : HT_ITEM_VALUE(madi_obj_t *, items[i]);
        vec_ptr_push(VEC(list), madi_obj_add_ref(MADI_OBJ(list), v));
    }

    mem_free(items);
    return list;
}

madi_list_t *madi_map_keys(madi_map_t *self) {
    return to_list(self, true);
}

madi_num_t *madi_map_size(madi_map_t *self) {
    return madi_num_new_from_int(VM, ht_length(QPHASH(self)));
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
    madi_obj_set_cfunc_cvoid(map, "set!", madi_map_set_obj_obj, obj, obj, NULL);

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
