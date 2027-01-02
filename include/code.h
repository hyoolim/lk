#ifndef MADI_CODE_H
#define MADI_CODE_H
#include "types.h"

// type
// A part of a program as something to look at, which nothing runs
struct madi_code {
    struct madi_common o;
    madi_str_t *kind;    // number, text, character, list, function, bare, get, dot, self, slot or value
    madi_num_t *line;    // Where it starts
    int start, end;      // The same in bytes, see instr.h
    madi_obj_t *on;      // What a dot, slot or value is called on
    madi_str_t *name;    // What's called
    madi_obj_t *value;   // Of a number, text or character
    madi_list_t *args;   // Of a call with parentheses, or what's in a list
    madi_list_t *params; // What's in front of the | of a function
    madi_list_t *body;   // What's after it
    madi_lfunc_t *func;  // The function itself, whose code can still run, or NULL
    madi_obj_t *result;  // The type after -> in front of the |, or NULL
    madi_obj_t *starts;  // True for a call that ~ starts, which nothing waits for yet, or NULL
    madi_str_t *word;    // What's in front of it in a call, like else in if (x) { ... } else { ... }
};

// ext map
void madi_code_type_init(madi_vm_t *vm);
void madi_code_lib_init(madi_vm_t *vm);

// info
madi_list_t *madi_code_read_needs(madi_instr_t *first);
#endif
