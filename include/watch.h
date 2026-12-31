#ifndef MADI_WATCH_H
#define MADI_WATCH_H
#include "types.h"

// type
// What a program did, one statement at a time, for looking at it later. See watch.c
struct madi_watch {
    bool is_on;
    madi_str_t *rsrc;    // Only code from here is watched, such as '(parsed)' or the path of a file
    madi_list_t *events; // Or NULL
    madi_list_t *often;  // Statements that ran more often than what's in events
    long first;          // The number of the first event, since scopes and code still have the numbers from before
    int limit;           // How many events there can be
};

// ext map
void madi_watch_lib_init(madi_vm_t *vm);

// update
void madi_watch_start_statement(madi_scope_t *scope, madi_instr_t *instr);
void madi_watch_end_scope(madi_scope_t *scope);

// info
bool madi_watch_has_code(madi_vm_t *vm, madi_instr_t *instr);
#endif
