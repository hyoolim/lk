#ifndef MADI_HOLD_H
#define MADI_HOLD_H
#include "map.h"
#include "seq.h"
#include "types.h"

// type
// What a list or map can hold, once it was put in a variable or field with a type such as list_of(Integer)
struct madi_hold {
    struct madi_common o;
    madi_obj_t *item;    // What everything in it has to be
    madi_obj_t *key;     // What the keys of a map have to be, or NULL for any
    madi_str_t *name;    // The variable or field, for errors
    madi_obj_t *owner;   // The type of the record with that field, or NULL
    madi_hold_t *next;   // From another variable or field, whose type counts as well. NULL for the last one
    madi_hold_t *inside; // For the lists and maps in it, which share this one. NULL until there are any
    bool is_inside;
};

// What a list has besides the data of every sequence
struct madi_held_list {
    struct madi_common o;
    vec_t data;
    madi_hold_t *hold; // NULL if it can hold anything
};

// ext map
void madi_hold_type_init(madi_vm_t *vm);
void madi_hold_lib_init(madi_vm_t *vm);

// update
void madi_hold_keep(madi_obj_t *v, madi_obj_t *check, madi_str_t *name, madi_obj_t *owner, madi_hold_t **shared);
void madi_hold_check_item(madi_hold_t *self, madi_obj_t *key, madi_obj_t *v);

// info
madi_hold_t *madi_hold_of(madi_obj_t *v);
bool madi_hold_has_only(madi_hold_t *self, madi_obj_t *key, madi_obj_t *item);
bool madi_hold_is_off(madi_vm_t *vm, madi_scope_t *world);

// Only for lists and maps that have their data, which every self of a function in C does
static inline madi_hold_t *madi_list_get_hold(madi_obj_t *self) {
    return ((struct madi_held_list *)self)->hold;
}

// Raises an error if the list can't hold it
static inline void madi_list_check_item(madi_obj_t *self, madi_obj_t *v) {
    if (madi_list_get_hold(self) != NULL)
        madi_hold_check_item(madi_list_get_hold(self), NULL, v);
}

static inline void madi_map_check_item(madi_map_t *self, madi_obj_t *key, madi_obj_t *v) {
    if (self->hold != NULL)
        madi_hold_check_item(self->hold, key, v);
}
#endif
