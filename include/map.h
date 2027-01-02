#ifndef MADI_MAP_H
#define MADI_MAP_H
#include "types.h"

// type
// The value comes first, so HT_ITEM_VALUE(madi_obj_t *, item) works too
struct madi_map_entry {
    madi_obj_t *value;
    int64_t order;
};

struct madi_map {
    struct madi_common o;
    ht_t data;
    int64_t next_order; // Counts up with every new key, so that keys stay in the order they were added
    madi_hold_t *hold;  // What the values can be, or NULL for anything
};

// ext map
void madi_map_type_init(madi_vm_t *vm);
void madi_map_lib_init(madi_vm_t *vm);

// new
madi_map_t *madi_map_new(madi_vm_t *vm);

// update
void madi_map_clear(madi_map_t *self);
void madi_map_set(madi_map_t *self, madi_obj_t *k, madi_obj_t *v);
void madi_map_set_checked(madi_map_t *self, madi_obj_t *key, madi_obj_t *value);
madi_obj_t *madi_map_remove(madi_map_t *self, madi_obj_t *key);

// info
madi_obj_t *madi_map_at(madi_map_t *self, madi_obj_t *key);
madi_bool_t *madi_map_has(madi_map_t *self, madi_obj_t *key);
bool madi_map_is_key(madi_obj_t *k);
madi_obj_t *madi_map_get(madi_map_t *self, madi_obj_t *k);
struct madi_map_entry *madi_map_find_text(madi_map_t *self, madi_obj_t *k);
struct madi_map_entry *madi_map_find_int(madi_map_t *self, int64_t k);
madi_list_t *madi_map_keys(madi_map_t *self);
madi_num_t *madi_map_size(madi_map_t *self);
madi_list_t *madi_map_values(madi_map_t *self);
#endif
