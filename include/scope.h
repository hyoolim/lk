#ifndef MADI_SCOPE_H
#define MADI_SCOPE_H
#include "instr.h"
#include "obj.h"
#include "types.h"
#include "view.h"
#include "vm.h"

// What a scope still has to do before it's done, because of finally. Only those that need one have it
struct madi_ending {
    vec_t blocks; // What finally got. The last one runs first
    enum madi_ending_kind {
        MADI_ENDING_RESULT, // It gives what's on its stack
        MADI_ENDING_REDO,   // It starts over
        MADI_ENDING_LEAVE,  // A return or a break ends the call that the target is, which gives the value
        MADI_ENDING_ERROR,  // The value is an error that goes on to whoever called it
        MADI_ENDING_STOP    // The call was cancelled
    } kind;
    bool is_running; // One of the blocks runs
    bool can_catch;  // The error is for a catch of this scope too, once the calls that it started are done
    madi_obj_t *value;
    madi_scope_t *target; // Or where the error came from
    const char *word;     // What left it, for errors
};

// type
struct madi_scope {
    struct madi_common o;
    enum madi_scope_type {
        MADI_SCOPE_TYPE_APPLY = 1,
        MADI_SCOPE_TYPE_LIST,
        MADI_SCOPE_TYPE_RETURN,
        MADI_SCOPE_TYPE_RETRY,
        MADI_SCOPE_TYPE_ITEM,
        MADI_SCOPE_TYPE_DO,
        MADI_SCOPE_TYPE_RIGHT,  // Of && and the ones like it
        MADI_SCOPE_TYPE_FIELD,  // Of a record, see leave_exec
        MADI_SCOPE_TYPE_FINALLY // What it gives is for nobody
    } type;
    vec_t stack;
    madi_scope_t *parent;
    madi_scope_t *scope;
    madi_scope_t *world; // Outermost scope of the sealed world that the code belongs to, or NULL for the host
    madi_obj_t *receiver;
    madi_obj_t *self;
    madi_scope_t *caller;
    madi_scope_t *child;
    madi_scope_t *return_to;
    madi_instr_t *first;
    madi_instr_t *next;
    madi_instr_t *current;
    madi_instr_t *asked; // The && that waits for whether its left side counts as true, or NULL
    madi_obj_t *func;
    // The function whose arguments aren't variables here yet, since nothing asked for them, or NULL
    madi_lfunc_t *unbound;
    madi_obj_t *result; // What the function has to give, or NULL for anything
    struct {
        madi_obj_t *owner;    // Object with the slot, or a list or map
        madi_obj_t *key;      // Name of the slot, or where the item is
        madi_instr_t *update; // The += right after it, or NULL if something else comes next
        madi_obj_t *value;    // What it was
        long switches;        // How often others had run by then
        bool is_call;         // From an at written in Madi, whose arguments are the key
        bool is_item;         // From a list or map, not from a slot of it
    } last_read;              // Where the last value came from, which is what += writes back to
    madi_map_t *given;        // Values that the program's own definitions get instead, or NULL
    uint64_t limit;   // Code in here can only change what was made at this moment or later, or anything if it's 0
    uint64_t promise; // The limit that functions of the program get from here, which goes on through the library
    enum madi_origin {
        MADI_ORIGIN_PROGRAM,
        MADI_ORIGIN_BASICS, // init.madi and _modules.madi, whose functions have the limit of whoever calls them
        MADI_ORIGIN_LIBRARY // Everything that it loads, which keeps things for itself, such as answers for next time
    } origin;               // Where the code is from
    enum madi_reason {
        MADI_REASON_NAME,      // Its name ends with ?
        MADI_REASON_CONDITION, // A condition of a type
        MADI_REASON_READ_ONLY, // What read_only gave
        MADI_REASON_COPIES,    // An isolate has several copies, see isolate.c
        MADI_REASON_DRAWING    // Says what's on the screen
    } reason;                  // Why there's a promise
    int argc;
    int do_depth;     // How many do blocks this is inside of
    bool is_finished; // Returned, and only still here because something kept it
    bool is_bare;     // Called by name alone, like x and not s.x, so the lookup climbed to enclosing scopes
    bool has_started; // Calls that it may still have to wait for
    bool is_rescue;   // Runs instead of the rest of its receiver, which has the calls that it starts
    bool is_rescued;  // Had an error already, so another one is for whoever called it
    bool is_again;    // A redo started it over, so what catch gets from here on replaces what it had
    bool is_loose;    // A world whose names with a ? can be anything, for recordings from before that meant something
    bool has_loose_types;     // A world whose lists and maps forget their type, for recordings from before they kept it
    bool has_loose_text;      // A world whose text changes in place, for recordings from before it never did
    bool has_loose_methods;   // A world whose methods of lists and texts do what they did, see madi_vm_has_old_methods
    bool has_loose_chars;     // Same for text that has characters instead of texts with one character
    bool has_loose_functions; // A world whose types don't say what a name gives, for recordings from before they did
    bool has_loose_marks;     // A world that shows lists and records as older recordings did
    bool has_loose_logic;     // A world whose && and || take any value, for recordings from before that was an error
    bool is_library;          // A module that is a part of the library, which can keep things for itself
    bool is_code;             // What a piece of code defines is in here, such as a file
    bool looks_inside;        // Code that can use the private names of Madi, see Mirror.look_inside
    bool has_mirror;          // A module that a program gave its Mirror, which can look at everything
    bool is_file;             // The world of a file, which can't change what the library made
    madi_str_t *module; // Its name, if this is what others get from use. It has the variables of all files in there
    long watched, watched_call; // The events of the statement that runs and of the call, see watch.c
    struct madi_ending *ending; // What finally does before it's done, or NULL
    bool has_words;             // Some of the arguments are blocks with a word in front, like else
};

// ext map
void madi_scope_type_init(madi_vm_t *vm);
void madi_scope_lib_init(madi_vm_t *vm);

// new
madi_scope_t *madi_scope_new(madi_vm_t *vm);
madi_scope_t *madi_scope_new_world(madi_vm_t *vm);
madi_scope_t *madi_scope_new_file_world(madi_vm_t *vm);
madi_scope_t *madi_scope_new_module(madi_vm_t *vm, madi_str_t *name);

// update
void madi_scope_bind(madi_scope_t *self);
noreturn void madi_obj_raise_reach(madi_obj_t *self, madi_str_t *name, uint64_t limit, enum madi_reason why);
void madi_scope_ask(madi_scope_t *self, enum madi_reason reason);
void madi_scope_enter(madi_scope_t *self, madi_scope_t *home, madi_func_t *func);
void madi_scope_stay_in(madi_scope_t *self, madi_scope_t *home);
void madi_scope_check_private(madi_obj_t *self, madi_str_t *name);
bool madi_scope_is_module(madi_obj_t *v);
bool madi_scope_is_retry(madi_obj_t *func);
bool madi_scope_is_return(madi_obj_t *func);
bool madi_scope_is_self(madi_obj_t *func);
madi_scope_t *madi_scope_find_world(madi_scope_t *self);
madi_instr_t *madi_scope_get_start(madi_scope_t *self);
void madi_scope_finish(madi_scope_t *self);
void madi_scope_start_again(madi_scope_t *self);
struct madi_ending *madi_scope_need_ending(madi_scope_t *self);
void madi_scope_drop_ending(madi_scope_t *self);
void madi_scope_go_on_leaving(madi_scope_t *self);
madi_obj_t *madi_scope_find_self(madi_scope_t *home, madi_scope_t *caller);
madi_obj_t *madi_scope_bind_self(madi_scope_t *self, madi_obj_t *func);
madi_obj_t *madi_scope_find_hook(madi_scope_t *self, madi_scope_t *args, madi_str_t *hook);
void madi_scope_keep_last_call(madi_scope_t *self, madi_obj_t *owner, madi_str_t *name, madi_scope_t *args);
bool madi_scope_is_reserved(madi_str_t *name);
bool madi_scope_replace_last_read(madi_scope_t *self, madi_obj_t *new);
madi_list_t *madi_scope_stack_to_list(madi_scope_t *self);

// Whether it's only known once there's a call, see struct madi_open
static inline bool madi_self_is_open(madi_vm_t *vm, madi_obj_t *self) {
    return self != NULL && !MADI_IS_DIRECT(self) && self->o.view->type == vm->t_open;
}

// What SELF gives
static inline madi_obj_t *madi_self_show(madi_vm_t *vm, madi_obj_t *self) {
    return self != NULL && !madi_self_is_open(vm, self) ? self : vm->t_nil;
}

// One of +=, -= and so on
static inline bool madi_scope_is_update(madi_instr_t *instr) {
    return instr != NULL && instr->type == MADI_INSTR_TYPE_APPLY_MSG &&
           madi_instr_get_name_kind(instr) >= MADI_NAME_KIND_ADD;
}

static inline void
madi_scope_set_last_call(madi_scope_t *self, madi_obj_t *owner, madi_str_t *name, madi_scope_t *args) {
    if (madi_scope_is_update(self->next))
        madi_scope_keep_last_call(self, owner, name, args);
}

static inline void
madi_scope_set_last_read(madi_scope_t *self, madi_obj_t *owner, madi_obj_t *key, madi_obj_t *value, bool is_item) {
    // Not using madi_obj_add_ref, since a scope that it touches is never recycled. The owner can only be
    // a scope that's still running, or one that was pushed on the stack and so is already excluded
    self->last_read.owner = owner;
    self->last_read.key = key;
    self->last_read.update = madi_scope_is_update(self->next) ? self->next : NULL;
    self->last_read.is_call = false;
    self->last_read.is_item = is_item;

    if (self->last_read.update != NULL) {
        self->last_read.value = value;
        self->last_read.switches = MADI_VM_OF(self)->switches;
    }
}

static inline void madi_scope_stack_push(madi_scope_t *self, madi_obj_t *v) {
    assert(v != NULL);

    if (!VEC_IS_INIT(&self->stack))
        vec_ptr_init(&self->stack);

    // Same as madi_obj_add_ref
    v->o.mark.isref = true;
    vec_ptr_push(&self->stack, v);
}

static inline madi_obj_t *madi_scope_stack_pop(madi_scope_t *self) {
    assert(VEC_IS_INIT(&self->stack));
    assert(VEC_COUNT(&self->stack) > 0);
    return vec_ptr_pop(&self->stack);
}

static inline madi_obj_t *madi_scope_stack_peek(madi_scope_t *self) {
    if (!VEC_IS_INIT(&self->stack) || VEC_COUNT(&self->stack) < 1)
        return MADI_VM_OF(self)->t_nil;

    return VEC_AT_PTR(&self->stack, VEC_COUNT(&self->stack) - 1);
}
#endif
