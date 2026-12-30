#ifndef LK_SCOPE_H
#define LK_SCOPE_H
#include "instr.h"
#include "obj.h"
#include "types.h"
#include "vm.h"

// type
struct lk_scope {
    struct lk_common o;
    enum lk_scopetype_t {
        LK_SCOPETYPE_APPLY = 1,
        LK_SCOPETYPE_LIST,
        LK_SCOPETYPE_RETURN,
        LK_SCOPETYPE_RETRY,
        LK_SCOPETYPE_ITEM,
        LK_SCOPETYPE_DO,
        LK_SCOPETYPE_RIGHT, // Of && and the ones like it
        LK_SCOPETYPE_FIELD  // Of a record, see leave_exec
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
    lk_instr_t *asked; // The && that waits for whether its left side counts as true, or NULL
    lk_obj_t *func;
    // The function whose arguments aren't variables here yet, since nothing asked for them, or NULL
    lk_lfunc_t *unbound;
    lk_obj_t *result; // What the function has to give, or NULL for anything
    struct {
        lk_obj_t *owner;    // Object with the slot, or a list or map
        lk_obj_t *key;      // Name of the slot, or where the item is
        lk_instr_t *update; // The += right after it, or NULL if something else comes next
        lk_obj_t *value;    // What it was
        long switches;      // How often others had run by then
        bool is_call;       // From an at written in Madi, whose arguments are the key
        bool is_item;       // From a list or map, not from a slot of it
    } last_read;            // Where the last value came from, which is what += writes back to
    lk_map_t *given;        // Values that the program's own definitions get instead, or NULL
    uint64_t limit;         // Code in here can only change what was made at this moment or later, or anything if it's 0
    uint64_t promise;       // The limit that functions of the program get from here, which goes on through the library
    enum lk_origin {
        LK_ORIGIN_PROGRAM,
        LK_ORIGIN_BASICS, // Init.madi, whose functions have the limit of whoever calls them, like the ones in C
        LK_ORIGIN_LIBRARY // Everything that it loads, which keeps things for itself, such as answers for next time
    } origin;             // Where the code is from
    bool is_condition;    // The limit is from a condition of a type, and not from a name that ends with ?
    int argc;
    int do_depth;     // How many do blocks this is inside of
    bool is_finished; // Returned, and only still here because something kept it
    bool is_bare;     // Called by name alone, like x and not s.x, so the lookup climbed to enclosing scopes
    bool has_started; // Calls that it may still have to wait for
    bool is_rescue;   // Runs instead of the rest of its receiver, which has the calls that it starts
    bool is_rescued;  // Had an error already, so another one is for whoever called it
    bool is_loose;    // A world whose names with a ? can be anything, for recordings from before that meant something
    bool has_loose_types; // A world whose lists and maps forget their type, for recordings from before they kept it
    bool is_file;         // The world of a file, which can't change what the library made
    bool has_words;       // Some of the arguments are blocks with a word in front, like else
};

// ext map
void lk_scope_type_init(lk_vm_t *vm);
void lk_scope_lib_init(lk_vm_t *vm);

// new
lk_scope_t *lk_scope_new(lk_vm_t *vm);
lk_scope_t *lk_scope_new_world(lk_vm_t *vm);
lk_scope_t *lk_scope_new_file_world(lk_vm_t *vm);

// update
void lk_scope_bind(lk_scope_t *self);
void lk_scope_ask(lk_scope_t *self);
void lk_scope_enter(lk_scope_t *self, lk_scope_t *home, lk_func_t *func);
void lk_scope_stay_in(lk_scope_t *self, lk_scope_t *home);
bool lk_scope_is_retry(lk_obj_t *func);
bool lk_scope_is_return(lk_obj_t *func);
bool lk_scope_is_self(lk_obj_t *func);
lk_scope_t *lk_scope_find_world(lk_scope_t *self);
lk_instr_t *lk_scope_get_start(lk_scope_t *self);
void lk_scope_finish(lk_scope_t *self);
lk_obj_t *lk_scope_find_hook(lk_scope_t *self, lk_scope_t *args, lk_str_t *hook);
void lk_scope_keep_last_call(lk_scope_t *self, lk_obj_t *owner, lk_str_t *name, lk_scope_t *args);
bool lk_scope_is_reserved(lk_str_t *name);
bool lk_scope_replace_last_read(lk_scope_t *self, lk_obj_t *new);
lk_list_t *lk_scope_stack_to_list(lk_scope_t *self);

// One of +=, -= and so on
static inline bool lk_scope_is_update(lk_instr_t *instr) {
    return instr != NULL && instr->type == LK_INSTRTYPE_APPLYMSG && lk_instr_get_name_kind(instr) >= LK_NAMEKIND_ADD;
}

static inline void lk_scope_set_last_call(lk_scope_t *self, lk_obj_t *owner, lk_str_t *name, lk_scope_t *args) {
    if (lk_scope_is_update(self->next))
        lk_scope_keep_last_call(self, owner, name, args);
}

static inline void
lk_scope_set_last_read(lk_scope_t *self, lk_obj_t *owner, lk_obj_t *key, lk_obj_t *value, bool is_item) {
    // Not using lk_obj_add_ref, since a scope that it touches is never recycled. The owner can only be
    // a scope that's still running, or one that was pushed on the stack and so is already excluded
    self->last_read.owner = owner;
    self->last_read.key = key;
    self->last_read.update = lk_scope_is_update(self->next) ? self->next : NULL;
    self->last_read.is_call = false;
    self->last_read.is_item = is_item;

    if (self->last_read.update != NULL) {
        self->last_read.value = value;
        self->last_read.switches = LK_VM(self)->switches;
    }
}

static inline void lk_scope_stack_push(lk_scope_t *self, lk_obj_t *v) {
    assert(v != NULL);

    if (!VEC_ISINIT(&self->stack))
        vec_ptr_init(&self->stack);

    // Same as lk_obj_add_ref
    v->o.mark.isref = true;
    vec_ptr_push(&self->stack, v);
}

static inline lk_obj_t *lk_scope_stack_pop(lk_scope_t *self) {
    assert(VEC_ISINIT(&self->stack));
    assert(VEC_COUNT(&self->stack) > 0);
    return vec_ptr_pop(&self->stack);
}

static inline lk_obj_t *lk_scope_stack_peek(lk_scope_t *self) {
    if (!VEC_ISINIT(&self->stack) || VEC_COUNT(&self->stack) < 1)
        return LK_VM(self)->t_nil;

    return VEC_ATPTR(&self->stack, VEC_COUNT(&self->stack) - 1);
}
#endif
