#ifndef MADI_MADE_H
#define MADI_MADE_H
#include "types.h"

// Types that functions make, like pair_of := { item | type { left : item; right : item } }. A function that gets the
// same arguments again gives the same type again

enum { MADI_MADE_BUCKETS = 256 };

// type
struct madi_made {
    madi_obj_t *type; // The one that it's about, which has this
    madi_obj_t *prev; // Others in the same bucket of the VM
    madi_obj_t *next;
    uint32_t hash;
    uint64_t contents;   // Of the text, lists and maps that it got, which can have others in them by now
    madi_instr_t *place; // Where type is called
    madi_instr_t *code;  // What's between its braces
    madi_scope_t *world;
    madi_scope_t *scope; // Where it's called
    madi_scope_t *home;  // The function that this is in
    vec_t *values;       // What each name in the code of the function was
    vec_t *done;         // Code that added something to the type
    bool is_ready;       // Has all of its fields, so there was no error in them
    bool is_shared;      // Someone got it again
};

// new
struct madi_made *madi_made_read(madi_scope_t *local, madi_lfunc_t *block);
void madi_made_add(struct madi_made *self, madi_obj_t *type);
void madi_made_mark(struct madi_made *self, void (*mark)(madi_obj_t *));
void madi_made_free(struct madi_made *self);

// info
madi_obj_t *madi_made_find(struct madi_made *self, madi_scope_t *local);
bool madi_made_is_same_code(madi_obj_t *a, madi_obj_t *b);
bool madi_made_is_done(madi_obj_t *type, madi_instr_t *place);
bool madi_made_keeps_name(madi_obj_t *type);
#endif
