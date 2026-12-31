#include "ht.h"

static struct ht_data *ht_data_alloc(int value_length, int cap, ht_hash_func_t *hash_func, ht_cmp_func_t *cmp_func) {
    // So that the next item is aligned too
    value_length = (value_length + (int)_Alignof(ht_item_t) - 1) & -(int)_Alignof(ht_item_t);

    struct ht_data *self =
        mem_alloc(sizeof(struct ht_data) - sizeof(ht_item_t) + (sizeof(ht_item_t) + value_length) * cap);

    self->capacity = cap;
    self->value_length = value_length;
    self->length = 0;
    self->hash_func = hash_func;
    self->cmp_func = cmp_func;
    return self;
}

static inline void use(struct ht_data *self, int slot) {
    self->used |= (uint64_t)1 << (slot % HT_MAX_USED);
}

// Insert key+value into data using Robin Hood linear probing.
// Assumes key is not already present — used only during resize.
static void ht_data_insert(struct ht_data *data, const void *key, uint32_t hash, const void *value) {
    int cap = data->capacity;
    int item_size = HT_ITEM_SIZE(data);
    _Alignas(ht_item_t) char buf[item_size]; // item currently being placed
    _Alignas(ht_item_t) char tmp[item_size]; // swap buffer
    ht_item_t *to_place = (ht_item_t *)buf;

    to_place->key = key;
    to_place->dib = 0;
    to_place->hash = hash;
    if (data->value_length > 0)
        memcpy(HT_ITEM_VALUE_PTR(to_place), value, data->value_length);

    int slot = (int)(hash & (uint32_t)(cap - 1));

    data->filter |= ht_filter_bit(hash);

    for (;;) {
        ht_item_t *cur = HT_ITEM_AT(data, slot);

        if (cur->key == NULL) {
            memcpy(cur, to_place, item_size);
            use(data, slot);
            data->length++;
            return;
        }

        if (cur->dib < to_place->dib) {
            memcpy(tmp, cur, item_size);
            memcpy(cur, to_place, item_size);
            memcpy(buf, tmp, item_size);
        }

        slot = (slot + 1) & (cap - 1);
        to_place->dib++;
    }
}

static void ht_resize(ht_t *self, int cap) {
    struct ht_data *olddata = self->data;
    struct ht_data *newdata = ht_data_alloc(olddata->value_length, cap, olddata->hash_func, olddata->cmp_func);
    int item_size = HT_ITEM_SIZE(olddata);
    ht_item_t *item = (ht_item_t *)((char *)&olddata->items - item_size);

    for (int i = 0; i < olddata->capacity; i++) {
        item = (ht_item_t *)((char *)item + item_size);

        if (item->key != NULL)
            ht_data_insert(newdata, item->key, item->hash, HT_ITEM_VALUE_PTR(item));
    }

    mem_free(olddata);
    self->data = newdata;
}

ht_t *ht_alloc(int value_length, ht_hash_func_t *hash_func, ht_cmp_func_t *cmp_func) {
    ht_t *self = mem_alloc(sizeof(ht_t));
    ht_init(self, value_length, hash_func, cmp_func);
    self->refc = 1;
    self->is_frozen = self->is_watched = false;
    return self;
}

void ht_fin(ht_t *self) {
    mem_free(self->data);
}

void ht_free(ht_t *self) {
    if (--self->refc > 0)
        return;

    ht_fin(self);
    mem_free(self);
}

ht_t *ht_retain(ht_t *self) {
    self->refc++;
    return self;
}

void ht_copy(ht_t *self, const ht_t *from) {
    size_t size = sizeof(struct ht_data) - sizeof(ht_item_t) + HT_ITEM_SIZE(from->data) * (size_t)from->data->capacity;

    *self = *from;
    self->data = memcpy(mem_alloc(size), from->data, size);
}

void ht_init(ht_t *self, int value_length, ht_hash_func_t *hash_func, ht_cmp_func_t *cmp_func) {
    self->data = ht_data_alloc(value_length, 16, hash_func, cmp_func);
}

void ht_clear(ht_t *self) {
    struct ht_data *data = self->data;

    if (data->length == 0)
        return;

    data->length = 0;
    data->filter = 0;

    if (data->capacity > HT_MAX_USED) {
        memset(&data->items, 0x0, HT_ITEM_SIZE(data) * data->capacity);

    } else {
        // Most tables only have a few items
        for (uint64_t left = data->used; left != 0; left &= left - 1)
            memset(HT_ITEM_AT(data, __builtin_ctzll(left)), 0, HT_ITEM_SIZE(data));
    }

    data->used = 0;
}

int ht_length(ht_t *self) {
    return self->data->length;
}

ht_item_t *ht_get(const ht_t *self, const void *key) {
    return self->data->length > 0 ? ht_get_hashed(self, key, self->data->hash_func(key)) : NULL;
}

ht_item_t *ht_find(const ht_t *self, const void *key, uint32_t hash) {
    struct ht_data *data = self->data;
    int cap = data->capacity;
    int slot = (int)(hash & (uint32_t)(cap - 1));
    int dib = 0;

    for (;;) {
        ht_item_t *item = HT_ITEM_AT(data, slot);

        if (item->key == NULL || item->dib < dib)
            return NULL;

        if (item->hash == hash && data->cmp_func(item->key, key) == 0)
            return item;

        slot = (slot + 1) & (cap - 1);
        dib++;
    }
}

void *ht_set(ht_t *self, const void *key) {
    struct ht_data *data = self->data;

    if (data->length >= data->capacity * 3 / 4) {
        assert(data->capacity <= (1 << 30) && "hash table capacity overflow");
        ht_resize(self, data->capacity * 2);
    }
    data = self->data;

    int cap = data->capacity;
    int item_size = HT_ITEM_SIZE(data);
    uint32_t hash = data->hash_func(key);
    int slot = (int)(hash & (uint32_t)(cap - 1));
    void *result = NULL;
    ht_item_t *home = HT_ITEM_AT(data, slot);

    data->filter |= ht_filter_bit(hash);

    // Most tables are small, so there's nothing to move out of the way. What's empty is all zeros
    if (home->key == NULL) {
        use(data, slot);
        home->key = key;
        home->hash = hash;
        data->length++;
        return HT_ITEM_VALUE_PTR(home);
    }

    _Alignas(ht_item_t) char buf[item_size]; // item currently being placed
    _Alignas(ht_item_t) char tmp[item_size]; // swap buffer
    ht_item_t *to_place = (ht_item_t *)buf;

    to_place->key = key;
    to_place->dib = 0;
    to_place->hash = hash;
    if (data->value_length > 0)
        memset(HT_ITEM_VALUE_PTR(to_place), 0, data->value_length);

    for (;;) {
        ht_item_t *cur = HT_ITEM_AT(data, slot);

        if (cur->key == NULL) {
            memcpy(cur, to_place, item_size);
            use(data, slot);
            data->length++;
            return result != NULL ? result : HT_ITEM_VALUE_PTR(cur);
        }

        if (result == NULL && cur->hash == hash && data->cmp_func(cur->key, key) == 0)
            return HT_ITEM_VALUE_PTR(cur);

        if (cur->dib < to_place->dib) {
            if (result == NULL)
                result = HT_ITEM_VALUE_PTR(cur);
            memcpy(tmp, cur, item_size);
            memcpy(cur, to_place, item_size);
            memcpy(buf, tmp, item_size);
        }

        slot = (slot + 1) & (cap - 1);
        to_place->dib++;
    }
}

void ht_unset(ht_t *self, const void *key) {
    struct ht_data *data = self->data;
    int cap = data->capacity;
    int item_size = HT_ITEM_SIZE(data);
    uint32_t hash = data->hash_func(key);
    int slot = (int)(hash & (uint32_t)(cap - 1));
    int dib = 0;

    for (;;) {
        ht_item_t *item = HT_ITEM_AT(data, slot);

        if (item->key == NULL || item->dib < dib)
            return;

        if (item->hash == hash && data->cmp_func(item->key, key) == 0)
            break;

        slot = (slot + 1) & (cap - 1);
        dib++;
    }

    data->length--;

    // Backward shift: pull subsequent items back toward their home slots,
    // maintaining the Robin Hood invariant without leaving tombstones
    for (;;) {
        int next = (slot + 1) & (cap - 1);
        ht_item_t *next_item = HT_ITEM_AT(data, next);

        if (next_item->key == NULL || next_item->dib == 0) {
            memset(HT_ITEM_AT(data, slot), 0, item_size);
            data->used &= ~((uint64_t)1 << (slot % HT_MAX_USED));
            break;
        }

        memcpy(HT_ITEM_AT(data, slot), next_item, item_size);
        HT_ITEM_AT(data, slot)->dib--;
        slot = next;
    }
}

uint32_t ht_hash(const void *key) {
    // Fibonacci hashing: multiply by 2^64/phi to scatter bits, then take the high ones, since tables use the low
    // bits of the result. Handles aligned pointers well, whose own low bits are always zero
    return (uint32_t)(((uint64_t)(uintptr_t)key * 0x9e3779b97f4a7c15u) >> 32);
}

int ht_key_cmp(const void *self, const void *other) {
    return self != other;
}
