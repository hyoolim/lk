#ifndef LK_CODE_H
#define LK_CODE_H
#include "types.h"

// type
// A part of a program as something to look at, which nothing runs
struct lk_code {
    struct lk_common o;
    lk_str_t *kind;    // number, text, character, list, function, bare, get, dot, self, slot or value
    lk_num_t *line;    // Where it starts
    lk_obj_t *on;      // What a dot, slot or value is called on
    lk_str_t *name;    // What's called
    lk_obj_t *value;   // Of a number, text or character
    lk_list_t *args;   // Of a call with parentheses, or what's in a list
    lk_list_t *params; // What's in front of the | of a function
    lk_list_t *body;   // What's after it
    lk_lfunc_t *func;  // The function itself, whose code can still run, or NULL
    lk_obj_t *result;  // The type after -> in front of the |, or NULL
    lk_str_t *word;    // What's in front of it in a call, like else in if (x) { ... } else { ... }
};

// ext map
void lk_code_type_init(lk_vm_t *vm);
void lk_code_lib_init(lk_vm_t *vm);

// info
lk_list_t *lk_code_read_needs(lk_instr_t *first);
#endif
