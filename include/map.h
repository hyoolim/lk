#ifndef LK_MAP_H
#define LK_MAP_H
#include "types.h"

// type
// The value comes first, so HT_ITEM_VALUE(lk_obj_t *, item) works too
struct lk_map_entry {
    lk_obj_t *value;
    int64_t order;
};

struct lk_map {
    struct lk_common o;
    ht_t data;
    int64_t next_order; // Counts up with every new key, so that keys stay in the order they were added
};

// ext map
void lk_map_type_init(lk_vm_t *vm);
void lk_map_lib_init(lk_vm_t *vm);

// new
lk_map_t *lk_map_new(lk_vm_t *vm);

// update
void lk_map_clear(lk_map_t *self);
void lk_map_set(lk_map_t *self, lk_obj_t *k, lk_obj_t *v);
void lk_map_set_obj_obj(lk_map_t *self, lk_obj_t *key, lk_obj_t *value);
lk_obj_t *lk_map_remove(lk_map_t *self, lk_obj_t *key);
void lk_map_setWithCStringKey(lk_map_t *self, const char *k, lk_obj_t *v);

// info
lk_obj_t *lk_map_at(lk_map_t *self, lk_obj_t *key);
lk_bool_t *lk_map_has(lk_map_t *self, lk_obj_t *key);
lk_obj_t *lk_map_get(lk_map_t *self, lk_obj_t *k);
lk_obj_t *lk_map_getByCStringKey(lk_map_t *self, const char *k);
lk_list_t *lk_map_keys(lk_map_t *self);
lk_num_t *lk_map_size(lk_map_t *self);
lk_list_t *lk_map_values(lk_map_t *self);
#endif
