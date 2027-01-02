#ifndef MADI_SLOTS_H
#define MADI_SLOTS_H
#include "types.h"

// type
enum madi_slot_type {
    MADI_SLOT_TYPE_OBJ,
    MADI_SLOT_TYPE_CFIELD,
    MADI_SLOT_TYPE_LINK, // A field of a lens. The value is in the record, and this only has what was read last
    MADI_SLOT_TYPE_EMPTY // From x : Integer, before it gets a value. Until then that's Nil, and reading it is an error
};
enum madi_slot_option {
    MADI_SLOT_OPTION_READONLY = 1 << 4,
    MADI_SLOT_OPTION_AUTOSEND = 1 << 5,

    // Only for what other types add to a record
    MADI_SLOT_OPTION_DEFAULT = 1 << 6, // Nobody has set it yet
    MADI_SLOT_OPTION_RAW = 1 << 7,     // From JSON, and no type has asked for it yet

    // What a type has is for everything that's made from it, for the type itself, or for both without one of these
    MADI_SLOT_OPTION_MEMBER = 1 << 8, // Without a dot, as in Dog := type { bark := { | 'woof' } }
    MADI_SLOT_OPTION_OWN = 1 << 9,    // With a dot, as in Dog := type { .legs := 4 }

    // A function of a strict program that's loaded, which is also READONLY. Unlike a constant, it gets no new cases
    MADI_SLOT_OPTION_FROZEN = 1 << 10,

    // The type says what a name gives. Object fits everything, so x : Object gives a function as it is, and x := does
    // not. Without any, an argument that got a function has to say which of the two it means
    MADI_SLOT_OPTION_KEEPS = 1 << 11,
    MADI_SLOT_OPTION_ARGUMENT = 1 << 12
};
struct madi_slot {
    enum madi_slot_type type_and_option;
    madi_obj_t *check;
    union {
        madi_obj_t *obj;
        size_t field_offset;
    } value;
};

struct madi_layout_name {
    madi_obj_t *name;
    uint32_t hash;
};

// Says which name each slot is for. Objects and scopes that got the same names in the same order share one, so code
// that found a name once can go straight to its slot in all of them. One that's shared never changes. After another
// name, the object goes on with the layout for that
struct madi_layout {
    int count;
    int mask;           // One less than the length of table, which is a power of 2
    int type_at;        // Where the name for the type is, or -1
    bool is_own;        // Only for one object, and changes with it
    bool is_watched;    // Only for one that is_own. Then lookup_version goes up before it changes
    bool is_last_plain; // If there's nothing special about variables with the last name
    uint64_t filter;    // Has a bit for every name, so that most layouts without a name say so at once
    struct madi_layout_name *names;
    int *table;           // Where a name is, starting to look at its hash. -1 for nothing
    madi_layout_t **more; // The ones with another name
    int more_count;
    madi_layout_t *last_more; // The one that was needed last
    madi_layout_t *next;      // Of all that are shared
};
struct madi_slots {
    madi_layout_t *layout;
    struct madi_slot *items;
    int capacity;
    int refc;
    bool is_frozen;  // Only a mark for the owners to check, since many can share these
    bool is_watched; // Same
    struct madi_slot first_items[];
};

// new
madi_slots_t *madi_slots_alloc(madi_vm_t *vm);
madi_slots_t *madi_slots_alloc_from(madi_slots_t *from);
void madi_slots_free(madi_slots_t *self);
madi_slots_t *madi_slots_retain(madi_slots_t *self);
void madi_layout_init_all(madi_vm_t *vm);
void madi_layout_free_all(madi_vm_t *vm);

// update
void madi_slots_clear(madi_slots_t *self, madi_vm_t *vm);
struct madi_slot *madi_slots_set(madi_slots_t *self, madi_vm_t *vm, madi_obj_t *name);
void madi_slots_detach(madi_slots_t *self);
void madi_slots_swap(madi_slots_t *self, madi_slots_t *other);
madi_layout_t *madi_layout_keep(madi_layout_t *self);
void madi_layout_release(madi_layout_t *self);
void madi_slots_put(madi_slots_t *self, madi_layout_t *layout, struct madi_slot *items);

// info
int madi_obj_key_cmp(const void *self, const void *other);

// Names with a hash that only differs in a few bits still get different ones. Tables use the low bits of the hash
static inline uint64_t madi_layout_filter_bit(uint32_t hash) {
    return (uint64_t)1 << ((hash * 0x9e3779b1u) >> 26);
}

static inline bool madi_layout_has_name_at(madi_layout_t *self, int at, madi_obj_t *name, uint32_t hash) {
    struct madi_layout_name *n = &self->names[at];
    return n->hash == hash && (n->name == name || madi_obj_key_cmp(n->name, name) == 0);
}

// Same if there may be nothing there. One that is_own can be where another one was before, with other names
bool madi_layout_is_name_at(madi_layout_t *self, int at, madi_obj_t *name);

// Returns which slot is for the name, or -1
static inline int madi_layout_find(madi_layout_t *self, madi_obj_t *name, uint32_t hash) {
    if (!(self->filter & madi_layout_filter_bit(hash)))
        return -1;

    for (int i = (int)(hash & (uint32_t)self->mask);; i = (i + 1) & self->mask) {
        int at = self->table[i];

        if (at < 0 || madi_layout_has_name_at(self, at, name, hash))
            return at;
    }
}

// The slot moves when another name is added. Returns NULL if there's none
static inline struct madi_slot *madi_slots_get(madi_slots_t *self, madi_obj_t *name, uint32_t hash) {
    int at = madi_layout_find(self->layout, name, hash);
    return at >= 0 ? &self->items[at] : NULL;
}

// Goes through the slots in the order that they were added in
#define MADI_SLOTS_EACH(self, key, slot, block) \
    do { \
        madi_slots_t *_slots = (self); \
        for (int _i = 0; _i < _slots->layout->count; _i++) { \
            madi_obj_t *key = _slots->layout->names[_i].name; \
            struct madi_slot *slot = &_slots->items[_i]; \
            (void)key; \
            (void)slot; \
            { block; } \
        } \
    } while (0)
#endif
