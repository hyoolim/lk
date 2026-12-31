#ifndef HT_H
#define HT_H
#include "common.h"

// Each item stores its key, its distance from its home slot (dib = distance from initial
// bucket, 0 means the item sits at its home), and an inline value of value_length bytes
// immediately following the struct. A NULL key means the slot is empty.
typedef struct ht_item {
    const void *key;
    int dib;
    uint32_t hash; // Tells most other keys apart without comparing them
} ht_item_t;

typedef uint32_t ht_hash_func_t(const void *key);
typedef int ht_cmp_func_t(const void *self, const void *other);
struct ht_data {
    int capacity; // always a power of 2
    int value_length;
    int length;
    uint64_t used;   // Has a bit for every item, but only if there are at most HT_MAX_USED of them
    uint64_t filter; // Has a bit for every key, so that most tables without a key say so at once
    ht_hash_func_t *hash_func;
    ht_cmp_func_t *cmp_func;
    ht_item_t items; // placeholder for the first item
};

#define HT_MAX_USED 64

typedef struct ht {
    struct ht_data *data;
    int refc;
    bool is_frozen;  // Only a mark for the owners to check, since many can share a table
    bool is_watched; // Same
} ht_t;

// construction/destruction
ht_t *ht_alloc(int value_length, ht_hash_func_t *hash_func, ht_cmp_func_t *cmp_func);
void ht_copy(ht_t *self, const ht_t *from);
void ht_fin(ht_t *self);
void ht_free(ht_t *self);
void ht_init(ht_t *self, int value_length, ht_hash_func_t *hash_func, ht_cmp_func_t *cmp_func);
ht_t *ht_retain(ht_t *self);

// manipulation
void ht_clear(ht_t *self);
int ht_length(ht_t *self);
ht_item_t *ht_get(const ht_t *self, const void *key);
ht_item_t *ht_find(const ht_t *self, const void *key, uint32_t hash);
void *ht_set(ht_t *self, const void *key);
void ht_unset(ht_t *self, const void *key);

// Keys with a hash that only differs in a few bits still get different ones. Tables use the low bits of the hash
static inline uint64_t ht_filter_bit(uint32_t hash) {
    return (uint64_t)1 << ((hash * 0x9e3779b1u) >> 26);
}

// For many tables with the same hash_func
static inline ht_item_t *ht_get_hashed(const ht_t *self, const void *key, uint32_t hash) {
    return self->data->filter & ht_filter_bit(hash) ? ht_find(self, key, hash) : NULL;
}

// default hash and keycmp
int ht_key_cmp(const void *self, const void *other);
uint32_t ht_hash(const void *key);

// item pointer math
#define HT_ITEM_ADD(data, item, delta) ((ht_item_t *)((char *)(item) + HT_ITEM_SIZE(data) * (delta)))
#define HT_ITEM_AT(data, index) HT_ITEM_ADD(data, &(data)->items, index)
#define HT_ITEM_SIZE(data) (sizeof(ht_item_t) + (data)->value_length)
#define HT_ITEM_VALUE(type, item) (*(type *)HT_ITEM_VALUE_PTR(item))
#define HT_ITEM_VALUE_PTR(item) ((void *)((char *)(item) + sizeof(ht_item_t)))

// iterate over all live entries (key != NULL)
#define HT_EACH(self, item, block) \
    do { \
        struct ht_data *_data = (self)->data; \
        int _i, _isize = HT_ITEM_SIZE(_data); \
        ht_item_t *item = (ht_item_t *)&_data->items; \
        item = (ht_item_t *)((char *)item - _isize); \
        for (_i = 0; _i < _data->capacity; _i++) { \
            item = (ht_item_t *)((char *)item + _isize); \
            if (_data->capacity <= HT_MAX_USED && _data->used >> _i == 0) \
                break; \
            if (item->key == NULL) \
                continue; \
            { block; } \
        } \
    } while (0)
#endif
