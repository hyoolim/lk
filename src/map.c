#include "lib.h"

// Keys
enum { MAX_KEY_DEPTH = 64 };

// Which of the types of keys it has, or NULL. Most have the view of all others with the type, which says so at once
static inline madi_obj_t *get_key_type(madi_vm_t *vm, madi_obj_t *k) {
    if (k->o.view == vm->t_str->o.view)
        return vm->t_str;

    if (k->o.slots == NULL && (k->o.view == vm->t_int->o.view || k->o.view == vm->t_float->o.view))
        return vm->t_num;

    return MADI_OBJ_IS_TYPE(k, vm->t_str)    ? vm->t_str
           : MADI_OBJ_IS_TYPE(k, vm->t_num)  ? vm->t_num
           : MADI_OBJ_IS_TYPE(k, vm->t_char) ? vm->t_char
           : MADI_OBJ_IS_TYPE(k, vm->t_list) ? vm->t_list
                                             : NULL;
}

// Returns the names of the fields that decide if two records of a type are equal. A type of the library, such as Date,
// has them in _key_fields, and for others that's all of them. Returns false if the type has a == of its own, since
// nobody else can know what that looks at
static bool has_key_fields(madi_obj_t *type, madi_list_t **names) {
    madi_vm_t *vm = MADI_VM_OF(type);
    struct madi_slot *slot = madi_obj_find_slot(type, MADI_OBJ(vm->str_key_fields), false, NULL);
    madi_obj_t *owner = NULL;

    *names = slot != NULL ? MADI_LIST(madi_obj_get_value_from_slot(type, slot)) : NULL;

    return *names != NULL ||
           (madi_obj_find_member(type, MADI_OBJ(vm->str_equal), &owner) != NULL && owner == vm->t_record);
}

static int get_key_field_count(madi_obj_t *type, madi_list_t *names) {
    return names != NULL ? VEC_COUNT(MADI_SEQ_DATA(names)) : MADI_RECORD(type)->shape->field_count;
}

static madi_obj_t *get_key_field(madi_obj_t *k, madi_obj_t *type, madi_list_t *names, int i) {
    madi_obj_t *name =
        names != NULL ? VEC_AT_PTR(MADI_SEQ_DATA(names), i) : MADI_OBJ(MADI_RECORD(type)->shape->fields[i].name);
    struct madi_slot *slot = madi_obj_get_slot(k, name);

    return slot != NULL ? madi_obj_get_value_from_slot(k, slot) : MADI_VM_OF(k)->t_nil;
}

#define KEY_FIELDS_EACH(k, v, code) \
    { \
        madi_obj_t *type_ = madi_obj_parent(k); \
        madi_list_t *names_; \
\
        has_key_fields(type_, &names_); \
\
        for (int i_ = 0, count_ = get_key_field_count(type_, names_); i_ < count_; i_++) { \
            madi_obj_t *v = get_key_field(k, type_, names_, i_); \
\
            code \
        } \
    }

static bool is_record_key(madi_obj_t *k, int depth);

static bool is_key(madi_obj_t *k, int depth) {
    madi_vm_t *vm = MADI_VM_OF(k);
    madi_obj_t *type = get_key_type(vm, k);

    if ((type != NULL && type != vm->t_list) || k == vm->t_true || k == vm->t_false)
        return true;

    if (depth >= MAX_KEY_DEPTH)
        return false;

    if (MADI_OBJ_IS_INSTANCE(k))
        return is_record_key(k, depth);

    if (type == NULL)
        return false;

    VEC_EACH_PTR(MADI_SEQ_DATA(k), i, v, if (!is_key(v, depth + 1)) return false);
    return true;
}

static bool is_record_key(madi_obj_t *k, int depth) {
    madi_vm_t *vm = MADI_VM_OF(k);
    madi_list_t *names;

    // That was an error in older recordings
    if (!has_key_fields(madi_obj_parent(k), &names) || madi_vm_has_old_caller(vm))
        return false;

    KEY_FIELDS_EACH(k, v, if (v != vm->t_nil && !is_key(v, depth + 1)) return false;);
    return true;
}

bool madi_map_is_key(madi_obj_t *k) {
    return is_key(k, 0);
}

static void check_key(madi_obj_t *k) {
    madi_vm_t *vm = MADI_VM_OF(k);
    madi_list_t *names;

    if (is_key(k, 0))
        return;

    if (MADI_OBJ_IS_TYPE(k, vm->t_list))
        madi_vm_raise_cstr(vm,
                           "A list can only be a key if it just has text, numbers, and lists and records like that");

    if (!MADI_OBJ_IS_INSTANCE(k) || madi_vm_has_old_caller(vm))
        madi_vm_raise_cstr(vm,
                           madi_vm_has_old_caller(vm)
                               ? "A key has to be text, a number, True, False or a list of those, not %s"
                               : "A key has to be text, a number, True, False, or a list or record of those, not %s",
                           madi_check_describe(k));

    if (!has_key_fields(madi_obj_parent(k), &names))
        madi_vm_raise_cstr(vm,
                           "Cannot use %s as a key, since its type has a == of its own. Use what makes two of them "
                           "equal, such as a list of some fields",
                           madi_check_describe(k));

    madi_vm_raise_cstr(vm,
                       "Cannot use %s as a key, since its fields can only have text, numbers, True, False, Nil, and "
                       "lists and records of those then",
                       madi_check_describe(k));
}

// Spreads numbers and texts that are close to each other over all of the bits
static inline uint32_t spread(uint64_t hash) {
    return (uint32_t)(((hash ^ (hash >> 32)) * 0x9e3779b97f4a7c15u) >> 32);
}

// What's equal has to get the same number, such as 1 and 1.0
static uint32_t hash_key(madi_obj_t *k) {
    madi_vm_t *vm = MADI_VM_OF(k);
    madi_obj_t *type = get_key_type(vm, k);
    uint64_t hash = 0;

    if (type == vm->t_str) {
        hash = (uint32_t)vec_hc(MADI_SEQ_DATA(k));

    } else if (type == vm->t_num) {
        num_t num = MADI_NUM(k)->data, whole;

        if (num.type == NUM_TYPE_DOUBLE && num_to_int(num.d, &whole) && (double)whole.i == num.d)
            num = whole;

        if (num.type == NUM_TYPE_INT)
            hash = (uint64_t)num.i;
        else
            memcpy(&hash, &num.d, sizeof(hash));

    } else if (type == vm->t_char) {
        hash = MADI_CHAR_DATA(k);

    } else if (type == vm->t_list) {
        VEC_EACH_PTR(MADI_SEQ_DATA(k), i, v, hash = hash * 31 + hash_key(v) + 1);

    } else if (MADI_OBJ_IS_INSTANCE(k)) {
        KEY_FIELDS_EACH(k, v, hash = hash * 31 + hash_key(v) + 1;);

    } else {
        hash = k == vm->t_true;
    }

    return spread(hash);
}

static uint32_t hash_map_key(const void *k) {
    return hash_key((madi_obj_t *)k);
}

static inline bool is_same_text(madi_obj_t *a, madi_obj_t *b) {
    vec_t *x = MADI_SEQ_RAW_DATA(a), *y = MADI_SEQ_RAW_DATA(b);

    return VEC_COUNT(x) == VEC_COUNT(y) &&
           (x->first == y->first || memcmp(x->first, y->first, (size_t)VEC_COUNT(x)) == 0);
}

static bool is_same_key(madi_obj_t *a, madi_obj_t *b) {
    madi_vm_t *vm = MADI_VM_OF(a);

    if (a == b)
        return true;

    madi_obj_t *type = get_key_type(vm, a);

    if (type == vm->t_str)
        return get_key_type(vm, b) == vm->t_str && is_same_text(a, b);

    if (type == vm->t_num)
        return get_key_type(vm, b) == vm->t_num && num_cmp(MADI_NUM(a)->data, MADI_NUM(b)->data) == 0;

    if (type == vm->t_char)
        return get_key_type(vm, b) == vm->t_char && MADI_CHAR_DATA(a) == MADI_CHAR_DATA(b);

    if (MADI_OBJ_IS_INSTANCE(a)) {
        madi_obj_t *parent = madi_obj_parent(a);
        madi_list_t *names;

        if (!MADI_OBJ_IS_INSTANCE(b) || madi_obj_parent(b) != parent)
            return false;

        has_key_fields(parent, &names);

        for (int i = 0, count = get_key_field_count(parent, names); i < count; i++) {
            if (!is_same_key(get_key_field(a, parent, names, i), get_key_field(b, parent, names, i)))
                return false;
        }

        return true;
    }

    if (!MADI_OBJ_IS_TYPE(a, vm->t_list) || !MADI_OBJ_IS_TYPE(b, vm->t_list) ||
        VEC_COUNT(MADI_SEQ_DATA(a)) != VEC_COUNT(MADI_SEQ_DATA(b)))
        return false;

    VEC_EACH_PTR(MADI_SEQ_DATA(a), i, v, if (!is_same_key(v, VEC_AT_PTR(MADI_SEQ_DATA(b), i))) return false);
    return true;
}

static int compare_map_key(const void *a, const void *b) {
    return !is_same_key((madi_obj_t *)a, (madi_obj_t *)b);
}

// Same as ht_get, but without calls for each part. Most keys are texts or whole numbers, and everything else can use
// what's above. IS_SAME says whether the key i is the one, if it has the same hash
#define FIND_ITEM(map, HASH, IS_SAME) \
    do { \
        struct ht_data *data = MADI_MAP_DATA(map)->data; \
        uint32_t _hash = (HASH), mask = (uint32_t)data->capacity - 1, at = _hash & mask; \
\
        if ((data->filter & ht_filter_bit(_hash)) == 0) \
            return NULL; \
\
        for (int dib = 0;; dib++, at = (at + 1) & mask) { \
            struct map_item *item = (struct map_item *)&data->items + at; \
            madi_obj_t *i = (madi_obj_t *)item->item.key; \
\
            if (i == NULL || item->item.dib < dib) \
                return NULL; \
\
            if (item->item.hash == _hash && (IS_SAME)) \
                return &item->entry; \
        } \
    } while (0)

struct map_item {
    ht_item_t item;
    struct madi_map_entry entry;
};

_Static_assert(sizeof(struct map_item) == sizeof(ht_item_t) + sizeof(struct madi_map_entry),
               "Tables have the value right after the item");

// The key has to be a text with the view of all others
struct madi_map_entry *madi_map_find_text(madi_map_t *self, madi_obj_t *k) {
    madi_vm_t *vm = MADI_VM_OF(self);

    FIND_ITEM(self,
              spread((uint32_t)vec_hc(MADI_SEQ_RAW_DATA(k))),
              i == k || (get_key_type(vm, i) == vm->t_str && is_same_text(i, k)));
}

struct madi_map_entry *madi_map_find_int(madi_map_t *self, int64_t k) {
    madi_vm_t *vm = MADI_VM_OF(self);

    FIND_ITEM(self,
              spread((uint64_t)k),
              i->o.view == vm->t_int->o.view
                  ? MADI_NUM(i)->data.i == k
                  : get_key_type(vm, i) == vm->t_num && num_cmp(MADI_NUM(i)->data, num_from_int(k)) == 0);
}

static inline struct madi_map_entry *find_entry(madi_map_t *self, madi_obj_t *k) {
    if (k->o.view == MADI_VM_OF(k)->t_str->o.view)
        return madi_map_find_text(self, k);

    ht_item_t *item = ht_get(MADI_MAP_DATA(self), k);
    return item != NULL ? &HT_ITEM_VALUE(struct madi_map_entry, item) : NULL;
}

static madi_obj_t *copy_key(madi_obj_t *k);

// Its fields get the same, also the ones that don't decide what's equal. One that shows another record gets the fields
// that it shows
static madi_obj_t *copy_record(madi_obj_t *k) {
    madi_vm_t *vm = MADI_VM_OF(k);
    madi_obj_t *type = madi_obj_parent(k), *copy = MADI_OBJ_IS_LENS(k) ? madi_obj_alloc(type) : madi_obj_clone(k);
    struct madi_shape *shape = MADI_RECORD(type)->shape;

    for (int i = 0; i < shape->field_count; i++) {
        madi_obj_t *name = MADI_OBJ(shape->fields[i].name);
        struct madi_slot *from = madi_obj_get_slot(k, name);

        if (from == NULL)
            continue;

        madi_obj_t *v = madi_obj_get_value_from_slot(k, from);
        struct madi_slot *to = madi_slots_set(copy->o.slots, vm, name);

        *to = *from;
        MADI_SLOT_SET_TYPE(to, MADI_SLOT_TYPE_OBJ);
        to->value.obj = madi_obj_add_ref(copy, copy_key(v));
    }

    return copy;
}

// Text, lists and records can change, which would lose what's under them. So the map has its own that can't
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

    } else if (MADI_OBJ_IS_INSTANCE(k)) {
        k = copy_record(k);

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
    struct madi_map_entry *entry = find_entry(self, k);

    if (entry != NULL) {
        entry->value = madi_obj_add_ref(MADI_OBJ(self), v);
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
    struct madi_map_entry *entry = find_entry(self, key);
    return entry != NULL ? entry->value : MADI_NIL;
}

madi_bool_t *madi_map_has(madi_map_t *self, madi_obj_t *key) {
    check_key(key);
    return find_entry(self, key) != NULL ? MADI_TRUE : MADI_FALSE;
}

static madi_bool_t *is_key_map_obj(madi_map_t *self, madi_obj_t *v) {
    return is_key(v, 0) ? MADI_TRUE : MADI_FALSE;
}

madi_obj_t *madi_map_get(madi_map_t *self, madi_obj_t *k) {
    struct madi_map_entry *entry = find_entry(self, k);
    return entry != NULL ? entry->value : NULL;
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
