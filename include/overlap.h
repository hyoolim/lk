#ifndef MADI_OVERLAP_H
#define MADI_OVERLAP_H
#include "types.h"

// What calls decided by before they waited, for madi try --overlaps. See overlap.c
struct madi_task;
enum { MADI_LOOK_LISTS = 1024 };
struct madi_overlap {
    bool is_on;
    struct madi_decided *decisions; // Where the program decides something, by their lines
    int decision_count;
    madi_list_t *names;              // Keeps the names of those
    struct madi_overlap_call *calls; // By their number, which starts at 1
    uint64_t look_count;
    int call_count, call_space;
    struct madi_look **looks; // MADI_LOOK_LISTS of them, by what was looked at
    madi_list_t *found;
    madi_obj_t *key;  // What the function in C that runs is about, in a map
    madi_obj_t *last; // What changed last
};

// ext map
void madi_overlap_lib_init(madi_vm_t *vm);

// update
void madi_overlap_forget_all(struct madi_overlap *all);
void madi_overlap_start_call(madi_vm_t *vm, struct madi_task *t, struct madi_task *from);
void madi_overlap_end_call(madi_vm_t *vm, struct madi_task *t);
void madi_overlap_wait(madi_vm_t *vm, struct madi_task *t);
void madi_overlap_look(madi_vm_t *vm, madi_obj_t *owner, madi_obj_t *key, bool is_item);
void madi_overlap_read(madi_vm_t *vm, madi_scope_t *self, madi_obj_t *owner, madi_obj_t *name, madi_obj_t *value);
void madi_overlap_change(madi_vm_t *vm, madi_obj_t *owner, madi_str_t *name);

// gc
void madi_overlap_mark(madi_vm_t *vm, void (*mark)(madi_obj_t *));
#endif
