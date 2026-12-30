#ifndef LK_SCOPE_H
#define LK_SCOPE_H
#include "types.h"

// type
struct lk_scope {
    struct lk_common o;
    enum lk_scopetype_t {
        LK_SCOPETYPE_APPLY = 1,
        LK_SCOPETYPE_LIST,
        LK_SCOPETYPE_RETURN,
        LK_SCOPETYPE_RETRY,
        LK_SCOPETYPE_ITEM
    } type;
    vec_t stack;
    lk_scope_t *parent;
    lk_scope_t *scope;
    lk_scope_t *world; // Outermost scope of the sealed world that the code belongs to, or NULL for the host
    lk_obj_t *receiver;
    lk_obj_t *self;
    lk_scope_t *caller;
    lk_scope_t *child;
    lk_scope_t *returnto;
    lk_instr_t *first;
    lk_instr_t *next;
    lk_instr_t *current;
    lk_obj_t *func;
    lk_obj_t *result; // What the function has to give, or NULL for anything
    struct {
        lk_obj_t *owner;    // Object with the slot, or a list or map
        lk_obj_t *key;      // Name of the slot, or where the item is
        lk_instr_t *update; // The += right after it, or NULL if something else comes next
        bool is_call;       // From an at written in Link, whose arguments are the key
        bool is_item;       // From a list or map, not from a slot of it
    } last_read;            // Where the last value came from, which is what += writes back to
    lk_map_t *given;        // Values that the program's own definitions get instead, or NULL
    int argc;
    bool is_finished; // Returned, and only still here because something kept it
    bool is_bare;     // Called by name alone, like x and not s.x, so the lookup climbed to enclosing scopes
    bool has_words;   // Some of the arguments are blocks with a word in front, like else
};

// ext map
void lk_scope_type_init(lk_vm_t *vm);
void lk_scope_lib_init(lk_vm_t *vm);

// new
lk_scope_t *lk_scope_new(lk_vm_t *vm);
lk_scope_t *lk_scope_new_world(lk_vm_t *vm);

// update
void lk_scope_finish(lk_scope_t *self);
void lk_scope_stack_push(lk_scope_t *self, lk_obj_t *v);
lk_obj_t *lk_scope_stack_pop(lk_scope_t *self);
lk_obj_t *lk_scope_stack_peek(lk_scope_t *self);
lk_obj_t *lk_scope_find_hook(lk_scope_t *self, lk_scope_t *args, lk_str_t *hook);
void lk_scope_set_last_call(lk_scope_t *self, lk_obj_t *owner, lk_str_t *name, lk_scope_t *args);
void lk_scope_set_last_read(lk_scope_t *self, lk_obj_t *owner, lk_obj_t *key, bool is_item);
bool lk_scope_is_reserved(lk_str_t *name);
bool lk_scope_is_update(lk_instr_t *instr);
bool lk_scope_replace_last_read(lk_scope_t *self, lk_obj_t *new);
lk_list_t *lk_scope_stack_to_list(lk_scope_t *self);
#endif
