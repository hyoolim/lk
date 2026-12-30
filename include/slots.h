#ifndef LK_SLOTS_H
#define LK_SLOTS_H
#include "types.h"

// type
enum lk_slottype { LK_SLOTTYPE_LKOBJ, LK_SLOTTYPE_CFIELDLKOBJ };
enum lk_slotoption { LK_SLOTOPTION_READONLY = 1 << 4, LK_SLOTOPTION_AUTOSEND = 1 << 5 };
struct lk_slot {
    enum lk_slottype typeandoption;
    lk_obj_t *check;
    union {
        lk_obj_t *lkobj;
        size_t coffset;
    } value;
};

struct lk_layout_name {
    lk_obj_t *name;
    uint32_t hash;
};

// Says which name each slot is for. Objects and scopes that got the same names in the same order share one, so code
// that found a name once can go straight to its slot in all of them. One that's shared never changes. After another
// name, the object goes on with the layout for that
struct lk_layout {
    int count;
    int mask;           // One less than the length of table, which is a power of 2
    int type_at;        // Where the name for the type is, or -1
    bool is_own;        // Only for one object, and changes with it
    bool is_watched;    // Only for one that is_own. Then lookup_version goes up before it changes
    bool is_last_plain; // If there's nothing special about variables with the last name
    uint64_t filter;    // Has a bit for every name, so that most layouts without a name say so at once
    struct lk_layout_name *names;
    int *table;         // Where a name is, starting to look at its hash. -1 for nothing
    lk_layout_t **more; // The ones with another name
    int more_count;
    lk_layout_t *last_more; // The one that was needed last
    lk_layout_t *next;      // Of all that are shared
};
struct lk_slots {
    lk_layout_t *layout;
    struct lk_slot *items;
    int capacity;
    int refc;
    bool is_frozen;  // Only a mark for the owners to check, since many can share these
    bool is_watched; // Same
    struct lk_slot first_items[];
};

// new
lk_slots_t *lk_slots_alloc(lk_vm_t *vm);
lk_slots_t *lk_slots_alloc_from(lk_slots_t *from);
void lk_slots_free(lk_slots_t *self);
lk_slots_t *lk_slots_retain(lk_slots_t *self);
void lk_layout_init_all(lk_vm_t *vm);
void lk_layout_free_all(lk_vm_t *vm);

// update
void lk_slots_clear(lk_slots_t *self, lk_vm_t *vm);
struct lk_slot *lk_slots_set(lk_slots_t *self, lk_vm_t *vm, lk_obj_t *name);
void lk_slots_swap(lk_slots_t *self, lk_slots_t *other);

// info
int lk_obj_key_cmp(const void *self, const void *other);

// Names with a hash that only differs in a few bits still get different ones. Tables use the low bits of the hash
static inline uint64_t lk_layout_filter_bit(uint32_t hash) {
    return (uint64_t)1 << ((hash * 0x9e3779b1u) >> 26);
}

static inline bool lk_layout_has_name_at(lk_layout_t *self, int at, lk_obj_t *name, uint32_t hash) {
    struct lk_layout_name *n = &self->names[at];
    return n->hash == hash && (n->name == name || lk_obj_key_cmp(n->name, name) == 0);
}

// Same if there may be nothing there. One that is_own can be where another one was before, with other names
bool lk_layout_is_name_at(lk_layout_t *self, int at, lk_obj_t *name);

// Returns which slot is for the name, or -1
static inline int lk_layout_find(lk_layout_t *self, lk_obj_t *name, uint32_t hash) {
    if (!(self->filter & lk_layout_filter_bit(hash)))
        return -1;

    for (int i = (int)(hash & (uint32_t)self->mask);; i = (i + 1) & self->mask) {
        int at = self->table[i];

        if (at < 0 || lk_layout_has_name_at(self, at, name, hash))
            return at;
    }
}

// The slot moves when another name is added. Returns NULL if there's none
static inline struct lk_slot *lk_slots_get(lk_slots_t *self, lk_obj_t *name, uint32_t hash) {
    int at = lk_layout_find(self->layout, name, hash);
    return at >= 0 ? &self->items[at] : NULL;
}

// Goes through the slots in the order that they were added in
#define LK_SLOTS_EACH(self, key, slot, block) \
    do { \
        lk_slots_t *_slots = (self); \
        for (int _i = 0; _i < _slots->layout->count; _i++) { \
            lk_obj_t *key = _slots->layout->names[_i].name; \
            struct lk_slot *slot = &_slots->items[_i]; \
            (void)key; \
            (void)slot; \
            { block; } \
        } \
    } while (0)
#endif
