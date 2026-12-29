#include "lib.h"

// Keys
enum { MAX_KEY_DEPTH = 64 };

static bool is_key(lk_obj_t *k, int depth) {
    lk_vm_t *vm = LK_VM(k);

    if (LK_OBJ_ISTYPE(k, vm->t_str) || LK_OBJ_ISTYPE(k, vm->t_num) || LK_OBJ_ISTYPE(k, vm->t_char) || k == vm->t_true ||
        k == vm->t_false)
        return true;

    if (!LK_OBJ_ISTYPE(k, vm->t_list) || depth >= MAX_KEY_DEPTH)
        return false;

    VEC_EACH_PTR(VEC(k), i, v, if (!is_key(v, depth + 1)) return false);
    return true;
}

static void check_key(lk_obj_t *k) {
    if (!is_key(k, 0))
        lk_vm_raise_cstr(LK_VM(k),
                         LK_OBJ_ISTYPE(k, LK_VM(k)->t_list)
                             ? "A list can only be a key if it just has text, numbers and other lists like that"
                             : "A key has to be text, a number, True, False or a list of those, not %s",
                         lk_check_describe(k));
}

// What's equal has to get the same number, such as 1 and 1.0
static uint32_t hash_key(lk_obj_t *k) {
    lk_vm_t *vm = LK_VM(k);
    uint64_t hash = 0;

    if (LK_OBJ_ISTYPE(k, vm->t_str))
        return (uint32_t)vec_hc(VEC(k));

    if (LK_OBJ_ISTYPE(k, vm->t_num)) {
        num_t num = LK_NUMBER(k)->data, whole;

        if (num.type == NUM_TYPE_DOUBLE && num_to_int(num.d, &whole) && (double)whole.i == num.d)
            num = whole;

        if (num.type == NUM_TYPE_INT)
            hash = (uint64_t)num.i;
        else
            memcpy(&hash, &num.d, sizeof(hash));

    } else if (LK_OBJ_ISTYPE(k, vm->t_char)) {
        hash = CHAR(k);

    } else if (LK_OBJ_ISTYPE(k, vm->t_list)) {
        VEC_EACH_PTR(VEC(k), i, v, hash = hash * 31 + hash_key(v) + 1);

    } else {
        hash = k == vm->t_true;
    }

    // Spreads numbers that are close to each other over all of the bits
    hash = (hash ^ (hash >> 32)) * 0x9e3779b97f4a7c15u;
    return (uint32_t)(hash >> 32);
}

static int hash_map_key(const void *k, int cap) {
    return (int)(hash_key((lk_obj_t *)k) & (uint32_t)(cap - 1));
}

static bool is_same_key(lk_obj_t *a, lk_obj_t *b) {
    lk_vm_t *vm = LK_VM(a);

    if (a == b)
        return true;

    if (LK_OBJ_ISTYPE(a, vm->t_str))
        return LK_OBJ_ISTYPE(b, vm->t_str) && VEC_EQ(VEC(a), VEC(b));

    if (LK_OBJ_ISTYPE(a, vm->t_num))
        return LK_OBJ_ISTYPE(b, vm->t_num) && num_cmp(LK_NUMBER(a)->data, LK_NUMBER(b)->data) == 0;

    if (LK_OBJ_ISTYPE(a, vm->t_char))
        return LK_OBJ_ISTYPE(b, vm->t_char) && CHAR(a) == CHAR(b);

    if (!LK_OBJ_ISTYPE(a, vm->t_list) || !LK_OBJ_ISTYPE(b, vm->t_list) || VEC_COUNT(VEC(a)) != VEC_COUNT(VEC(b)))
        return false;

    VEC_EACH_PTR(VEC(a), i, v, if (!is_same_key(v, VEC_ATPTR(VEC(b), i))) return false);
    return true;
}

static int compare_map_key(const void *a, const void *b) {
    return !is_same_key((lk_obj_t *)a, (lk_obj_t *)b);
}

// Text and lists can change, which would lose what's under them. So the map has its own that can't
static lk_obj_t *copy_key(lk_obj_t *k) {
    lk_vm_t *vm = LK_VM(k);

    if (LK_OBJ_ISTYPE(k, vm->t_str)) {
        if (lk_obj_is_frozen(k))
            return k;

        k = LK_OBJ(lk_str_new_from_darray(vm, VEC(k)));

    } else if (LK_OBJ_ISTYPE(k, vm->t_list)) {
        lk_list_t *copy = lk_list_new(vm);

        VEC_EACH_PTR(VEC(k), i, v, vec_ptr_push(VEC(copy), lk_obj_add_ref(LK_OBJ(copy), copy_key(v))));
        k = LK_OBJ(copy);

    } else {
        return k;
    }

    lk_obj_freeze(k);
    return k;
}

// type
static void alloc_map(lk_obj_t *self, lk_obj_t *parent) {
    ht_init(QPHASH(self), sizeof(struct lk_map_entry), hash_map_key, compare_map_key);
    HT_EACH(QPHASH(parent),
            i,
            *(struct lk_map_entry *)ht_set(QPHASH(self), i->key) = HT_ITEM_VALUE(struct lk_map_entry, i););
    LK_MAP(self)->next_order = LK_MAP(parent)->next_order;
}

static LK_OBJ_DEFMARKFUNC(mark_map) {
    HT_EACH(QPHASH(self), i, mark(LK_OBJ(i->key)); mark(HT_ITEM_VALUE(lk_obj_t *, i)););
}

static void free_map(lk_obj_t *self) {
    ht_fin(QPHASH(self));
}

void lk_map_type_init(lk_vm_t *vm) {
    vm->t_map = lk_obj_alloc_type(vm->t_obj, sizeof(lk_map_t));
    ht_init(QPHASH(vm->t_map), sizeof(struct lk_map_entry), hash_map_key, compare_map_key);
    lk_obj_set_alloc_func(vm->t_map, alloc_map);
    lk_obj_set_mark_func(vm->t_map, mark_map);
    lk_obj_set_free_func(vm->t_map, free_map);
}

// new
lk_map_t *lk_map_new(lk_vm_t *vm) {
    return LK_MAP(lk_obj_alloc(vm->t_map));
}

// update
void lk_map_clear(lk_map_t *self) {
    lk_obj_check_change(LK_OBJ(self));
    ht_clear(QPHASH(self));
}

// The key has to be one that check_key accepts
void lk_map_set(lk_map_t *self, lk_obj_t *k, lk_obj_t *v) {
    ht_item_t *item = ht_get(QPHASH(self), k);

    if (item != NULL) {
        HT_ITEM_VALUE(lk_obj_t *, item) = lk_obj_add_ref(LK_OBJ(self), v);
        return;
    }

    k = lk_obj_add_ref(LK_OBJ(self), copy_key(k));
    *(struct lk_map_entry *)ht_set(QPHASH(self), k) =
        (struct lk_map_entry){.value = lk_obj_add_ref(LK_OBJ(self), v), .order = self->next_order++};
}

void lk_map_set_obj_obj(lk_map_t *self, lk_obj_t *key, lk_obj_t *value) {
    lk_obj_check_change(LK_OBJ(self));
    check_key(key);
    lk_map_set(self, key, value);
}

void lk_map_setWithCStringKey(lk_map_t *self, const char *k, lk_obj_t *v) {
    lk_map_set(self, LK_OBJ(lk_str_new_from_cstr(LK_VM(self), k)), v);
}

// Returns what was there, or Nil
lk_obj_t *lk_map_remove(lk_map_t *self, lk_obj_t *key) {
    lk_obj_t *value = lk_map_at(self, key);

    lk_obj_check_change(LK_OBJ(self));
    ht_unset(QPHASH(self), key);
    return value;
}

// info
lk_obj_t *lk_map_at(lk_map_t *self, lk_obj_t *key) {
    check_key(key);
    ht_item_t *item = ht_get(QPHASH(self), key);
    return item != NULL ? HT_ITEM_VALUE(lk_obj_t *, item) : NIL;
}

lk_bool_t *lk_map_has(lk_map_t *self, lk_obj_t *key) {
    check_key(key);
    return ht_get(QPHASH(self), key) != NULL ? TRUE : FALSE;
}

static lk_bool_t *is_key_map_obj(lk_map_t *self, lk_obj_t *v) {
    return is_key(v, 0) ? TRUE : FALSE;
}

lk_obj_t *lk_map_get(lk_map_t *self, lk_obj_t *k) {
    ht_item_t *i = ht_get(QPHASH(self), k);
    return i != NULL ? HT_ITEM_VALUE(lk_obj_t *, i) : NULL;
}

lk_obj_t *lk_map_getByCStringKey(lk_map_t *self, const char *k) {
    return lk_map_get(self, LK_OBJ(lk_str_new_from_cstr(LK_VM(self), k)));
}

static int compare_order(const void *a, const void *b) {
    int64_t x = HT_ITEM_VALUE(struct lk_map_entry, *(ht_item_t *const *)a).order;
    int64_t y = HT_ITEM_VALUE(struct lk_map_entry, *(ht_item_t *const *)b).order;

    return (x > y) - (x < y);
}

// Returns the keys or the values, in the order in which the keys were added
static lk_list_t *to_list(lk_map_t *self, bool is_keys) {
    lk_list_t *list = lk_list_new(VM);
    int length = ht_length(QPHASH(self)), count = 0;

    if (length == 0)
        return list;

    ht_item_t **items = mem_alloc(sizeof(ht_item_t *) * length);

    HT_EACH(QPHASH(self), i, items[count++] = i);
    qsort(items, (size_t)length, sizeof(ht_item_t *), compare_order);

    for (int i = 0; i < length; i++) {
        lk_obj_t *v = is_keys ? LK_OBJ(items[i]->key) : HT_ITEM_VALUE(lk_obj_t *, items[i]);
        vec_ptr_push(VEC(list), lk_obj_add_ref(LK_OBJ(list), v));
    }

    mem_free(items);
    return list;
}

lk_list_t *lk_map_keys(lk_map_t *self) {
    return to_list(self, true);
}

lk_num_t *lk_map_size(lk_map_t *self) {
    return lk_num_new_from_int(VM, ht_length(QPHASH(self)));
}

lk_list_t *lk_map_values(lk_map_t *self) {
    return to_list(self, false);
}

// bind all c funcs to lk equiv
void lk_map_lib_init(lk_vm_t *vm) {
    lk_obj_t *map = vm->t_map, *obj = vm->t_obj;
    lk_global_set("Map", map);

    // update
    lk_obj_set_cfunc_cvoid(map, "clear!", lk_map_clear, NULL);
    lk_obj_set_cfunc_cvoid(map, "set!", lk_map_set_obj_obj, obj, obj, NULL);

    lk_obj_set_cfunc_creturn(map, "remove!", lk_map_remove, obj, NULL);

    // info
    lk_obj_set_cfunc_creturn(map, "has?", lk_map_has, obj, NULL);
    lk_obj_set_cfunc_creturn(map, "_key?", is_key_map_obj, obj, NULL);
    lk_obj_set_cfunc_creturn(map, "at", lk_map_at, obj, NULL);
    lk_obj_set_cfunc_creturn(map, "size", lk_map_size, NULL);
    lk_obj_set_cfunc_creturn(map, "keys", lk_map_keys, NULL);
    lk_obj_set_cfunc_creturn(map, "values", lk_map_values, NULL);
}
