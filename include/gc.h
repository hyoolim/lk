#ifndef LK_GC_H
#define LK_GC_H
#include "types.h"

// type
struct lk_gc_list {
    lk_obj_t **items;
    size_t length;
    size_t capacity;
};
struct lk_gc {
    struct lk_common o;
    struct lk_gc_list values; // Everything except views
    struct lk_gc_list views;
    struct lk_gc_list pending; // Marked, but what's inside isn't yet
    size_t newvalues;
    size_t max_newvalues; // How many to allow before collecting again
    uint8_t isrunning;
    int holds; // How many checks are running code while C still uses what isn't marked
};

// A few MB at most. Going through the standard library takes longer than making this many. Builds that look for mistakes
// do it more often
#ifdef LK_GC_STRESS
#define LK_GC_MIN_NEWVALUES 5000
#else
#define LK_GC_MIN_NEWVALUES 40000
#endif

// init
void lk_gc_type_init(lk_vm_t *vm);
void lk_gc_lib_init(lk_vm_t *vm);

// update
void lk_gc_add(lk_gc_t *self, lk_obj_t *v);
void lk_gc_add_view(lk_gc_t *self, lk_view_t *view);
lk_obj_t *lk_obj_add_ref(lk_obj_t *self, lk_obj_t *v);
void lk_gc_pause(lk_gc_t *self);
void lk_gc_resume(lk_gc_t *self);
void lk_gc_ask(lk_gc_t *self);
void lk_gc_collect(lk_gc_t *self);
void lk_gc_free_all(lk_gc_t *self);
#ifdef LK_GC_STRESS
void lk_gc_stress(lk_gc_t *self);
#endif

// info
size_t lk_gc_count(lk_gc_t *self);
#endif
