#ifndef MADI_GC_H
#define MADI_GC_H
#include "types.h"

// type
struct madi_gc_list {
    madi_obj_t **items;
    size_t length;
    size_t capacity;
};
struct madi_gc {
    struct madi_common o;
    struct madi_gc_list values; // Everything except views
    struct madi_gc_list views;
    struct madi_gc_list pending; // Marked, but what's inside isn't yet
    size_t new_values;
    size_t pretended_values; // How many of those nobody made, see madi_gc_ask
    size_t max_new_values;   // How many to allow before collecting again
    uint8_t is_running;
    int holds; // How many checks are running code while C still uses what isn't marked
};

// A few MB at most. Going through the standard library takes longer than making this many. Builds that look for
// mistakes do it more often
#ifdef MADI_GC_STRESS
#define MADI_GC_MIN_NEW_VALUES 5000
#else
#define MADI_GC_MIN_NEW_VALUES 40000
#endif

// init
void madi_gc_type_init(madi_vm_t *vm);
void madi_gc_lib_init(madi_vm_t *vm);

// update
void madi_gc_add(madi_gc_t *self, madi_obj_t *v);
void madi_gc_add_view(madi_gc_t *self, madi_view_t *view);
madi_obj_t *madi_obj_add_ref(madi_obj_t *self, madi_obj_t *v);
void madi_gc_pause(madi_gc_t *self);
void madi_gc_resume(madi_gc_t *self);
void madi_gc_ask(madi_gc_t *self);
size_t madi_gc_take_made(madi_gc_t *self);
void madi_gc_collect(madi_gc_t *self);
void madi_gc_free_all(madi_gc_t *self);
#ifdef MADI_GC_STRESS
void madi_gc_stress(madi_gc_t *self);
#endif

// info
size_t madi_gc_count(madi_gc_t *self);
#endif
