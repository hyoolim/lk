#ifndef LK_HOLD_H
#define LK_HOLD_H
#include "map.h"
#include "seq.h"
#include "types.h"

// type
// What a list or map can hold, once it was put in a variable or field with a type such as list_of(Integer)
struct lk_hold {
    struct lk_common o;
    lk_obj_t *item;    // What everything in it has to be
    lk_str_t *name;    // The variable or field, for errors
    lk_obj_t *owner;   // The type of the record with that field, or NULL
    lk_hold_t *next;   // From another variable or field, whose type counts as well. NULL for the last one
    lk_hold_t *inside; // For the lists and maps in it, which share this one. NULL until there are any
    bool is_inside;
};

// What a list has besides the data of every sequence
struct lk_held_list {
    struct lk_common o;
    vec_t data;
    lk_hold_t *hold; // NULL if it can hold anything
};

// ext map
void lk_hold_type_init(lk_vm_t *vm);

// update
void lk_hold_keep(lk_obj_t *v, lk_obj_t *check, lk_str_t *name, lk_obj_t *owner, lk_hold_t **shared);
void lk_hold_check_item(lk_hold_t *self, lk_obj_t *v);

// info
lk_hold_t *lk_hold_of(lk_obj_t *v);
bool lk_hold_has_only(lk_hold_t *self, lk_obj_t *item);
bool lk_hold_is_off(lk_vm_t *vm, lk_scope_t *world);

// Only for lists and maps that have their data, which every self of a function in C does
static inline lk_hold_t *lk_list_get_hold(lk_obj_t *self) {
    return ((struct lk_held_list *)self)->hold;
}

// Raises an error if the list can't hold it
static inline void lk_list_check_item(lk_obj_t *self, lk_obj_t *v) {
    if (lk_list_get_hold(self) != NULL)
        lk_hold_check_item(lk_list_get_hold(self), v);
}

static inline void lk_map_check_item(lk_map_t *self, lk_obj_t *v) {
    if (self->hold != NULL)
        lk_hold_check_item(self->hold, v);
}
#endif
