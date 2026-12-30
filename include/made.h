#ifndef LK_MADE_H
#define LK_MADE_H
#include "types.h"

// Types that functions make, like pair_of := { item | type { left : item, right : item } }. A function that gets the
// same arguments again gives the same type again

enum { LK_MADE_BUCKETS = 256 };

// type
struct lk_made {
    lk_obj_t *type; // The one that it's about, which has this
    lk_obj_t *prev; // Others in the same bucket of the VM
    lk_obj_t *next;
    uint32_t hash;
    lk_instr_t *place; // Where type is called
    lk_instr_t *code;  // What's between its braces
    lk_scope_t *world;
    lk_scope_t *scope; // Where it's called
    lk_scope_t *home;  // The function that this is in
    vec_t *values;     // What each name in the code of the function was
    vec_t *done;       // Code that added something to the type
    bool is_ready;     // Has all of its fields, so there was no error in them
    bool is_shared;    // Someone got it again
};

// new
struct lk_made *lk_made_read(lk_scope_t *local, lk_lfunc_t *block);
void lk_made_add(struct lk_made *self, lk_obj_t *type);
void lk_made_mark(struct lk_made *self, void (*mark)(lk_obj_t *));
void lk_made_free(struct lk_made *self);

// info
lk_obj_t *lk_made_find(struct lk_made *self);
bool lk_made_is_same_code(lk_obj_t *a, lk_obj_t *b);
bool lk_made_is_done(lk_obj_t *type, lk_instr_t *place);
bool lk_made_keeps_name(lk_obj_t *type);
#endif
