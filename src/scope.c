#include "scope.h"
#include "char.h"
#include "gc.h"
#include "lib.h"
#include "list.h"
#include "num.h"
#include "parser.h"
#include "record.h"
#include "str.h"
#include "task.h"
#define SCOPE (MADI_SCOPE(self))
#define SCOPESTACK (&SCOPE->stack)

// ext map - types
static MADI_OBJ_DEF_MARK_FUNC(mark_scope) {
    if (VEC_IS_INIT(SCOPESTACK))
        VEC_EACH_PTR(SCOPESTACK, i, v, mark(v));
    mark(MADI_OBJ(SCOPE->parent));
    mark(MADI_OBJ(SCOPE->scope));
    mark(MADI_OBJ(SCOPE->world));
    mark(MADI_OBJ(SCOPE->module));
    mark(MADI_OBJ(SCOPE->receiver));
    mark(MADI_OBJ(SCOPE->self));
    mark(MADI_OBJ(SCOPE->caller));
    mark(MADI_OBJ(SCOPE->child));
    mark(MADI_OBJ(SCOPE->return_to));
    mark(MADI_OBJ(SCOPE->first));
    mark(MADI_OBJ(SCOPE->next));
    mark(MADI_OBJ(SCOPE->current));
    mark(MADI_OBJ(SCOPE->asked));
    mark(MADI_OBJ(SCOPE->func));
    mark(MADI_OBJ(SCOPE->unbound));
    mark(SCOPE->result);
    mark(SCOPE->last_read.owner);
    mark(SCOPE->last_read.key);
    mark(SCOPE->last_read.value);
    mark(MADI_OBJ(SCOPE->last_read.update));
    mark(MADI_OBJ(SCOPE->given));

    if (SCOPE->ending != NULL) {
        VEC_EACH_PTR(&SCOPE->ending->blocks, i, v, mark(v));
        mark(SCOPE->ending->value);
        mark(MADI_OBJ(SCOPE->ending->target));
    }

    if (SCOPE->has_started)
        madi_task_mark_started(SCOPE, mark);
}

static void free_scope(madi_obj_t *self) {
    if (VEC_IS_INIT(SCOPESTACK))
        vec_fin(SCOPESTACK);

    madi_scope_drop_ending(SCOPE);
}

void madi_scope_type_init(madi_vm_t *vm) {
    vm->t_scope = madi_obj_alloc_type(vm->t_obj, sizeof(madi_scope_t));
    vm->t_scope->o.view->kinds |= MADI_VIEW_KIND_SCOPE;
    madi_obj_set_mark_func(vm->t_scope, mark_scope);
    madi_obj_set_free_func(vm->t_scope, free_scope);
}

// ext map - funcs
static void DassignB_scope_str_obj(madi_obj_t *self, madi_scope_t *local) {
    madi_obj_t *owner = self;

    if (!local->is_bare)
        madi_scope_check_private(self, MADI_STR(MADI_ARG(0)));

    struct madi_slot *slot =
        local->is_bare ? madi_obj_find_slot(self, MADI_ARG(0), true, &owner) : madi_obj_get_slot(self, MADI_ARG(0));

    if (slot == NULL && local->is_bare && madi_vm_load_late(MADI_VM, local->caller, MADI_STR(MADI_ARG(0))))
        slot = madi_obj_find_slot(self, MADI_ARG(0), true, &owner);

    MADI_RETURN(madi_obj_assign(owner, slot, MADI_STR(MADI_ARG(0)), MADI_ARG(1), local->is_bare));
}

// Loads a file of the library, which defines things in Global. Only what comes with Madi does this. For all others
// there's use
static void include_scope_str(madi_obj_t *self, madi_scope_t *local) {
    // A part of the library is loaded when something needs it for the first time, wherever that is
    if (MADI_VM->current_scope->origin != MADI_ORIGIN_PROGRAM)
        MADI_VM->current_scope->limit = MADI_VM->current_scope->promise = 0;

    madi_obj_check_change(self);
    madi_scope_t *fr = madi_vm_eval_file(MADI_VM, vec_str_to_cstr(MADI_SEQ_DATA(MADI_ARG(0))));

    if (fr != NULL)
        madi_obj_copy_slots(self, MADI_OBJ(fr));

    MADI_RETURN(self);
}

// Only the name itself is for everyone. Something like a helper called settings stays in the file
static void include_scope_str_str(madi_obj_t *self, madi_scope_t *local) {
    if (MADI_VM->current_scope->origin != MADI_ORIGIN_PROGRAM)
        MADI_VM->current_scope->limit = MADI_VM->current_scope->promise = 0;

    madi_obj_check_change(self);
    madi_obj_t *name = MADI_ARG(1);
    madi_scope_t *fr = madi_vm_eval_file(MADI_VM, vec_str_to_cstr(MADI_SEQ_DATA(MADI_ARG(0))));
    struct madi_slot *slot = fr != NULL ? madi_obj_get_slot(MADI_OBJ(fr), name) : NULL;

    if (slot != NULL)
        madi_obj_set_slot(self, name, slot->check, madi_obj_get_value_from_slot(MADI_OBJ(fr), slot));

    MADI_RETURN(self);
}

// For f(1, return(2)) and [1, return], where the call or the list isn't finished yet. Gives up on it
static void drop_unfinished(madi_scope_t *self, madi_scope_t *local) {
    madi_scope_t *args = local->return_to;

    if (args == self || args->scope != self)
        return;

    args->next = NULL;
    args->return_to = self;
    args->type = MADI_SCOPE_TYPE_RETRY;

    // It has what the call is made on. Without a value on top, that would be what the function gives
    vec_clear(&self->stack);
    madi_scope_stack_push(self, MADI_VM_OF(self)->t_nil);
}

static void leave_scope(madi_obj_t *self, madi_scope_t *local) {
    SCOPE->next = NULL;
    drop_unfinished(SCOPE, local);
    MADI_RETURN(MADI_NIL);
}

static void raise_scope_err(madi_obj_t *self, madi_scope_t *local) {
    madi_vm_raise_err(MADI_VM, MADI_ARG(0));
}

static void raise_scope_str(madi_obj_t *self, madi_scope_t *local) {
    madi_obj_t *err = madi_err_new(MADI_VM, MADI_VM->t_err, NULL);

    madi_obj_set_slot_by_cstr(err, "message", NULL, MADI_ARG(0));
    madi_vm_raise_err(MADI_VM, err);
}

// For read_only(plugin@price) or read_only { items | ... }
static void read_only_scope_f(madi_obj_t *self, madi_scope_t *local) {
    (void)self;

    if (!MADI_OBJ_IS_CALLABLE(MADI_ARG(0)) || madi_task_of(MADI_ARG(0)) != NULL)
        madi_vm_raise_cstr(MADI_VM, "read_only takes a function, as in read_only(@total) or read_only { n | n * 2 }");

    MADI_RETURN(madi_func_make_read_only(MADI_FUNC(MADI_ARG(0))));
}

// A loop that makes nothing never gets to the garbage collector, which is where a cancelled call ends
static void look_for_messages(madi_vm_t *vm) {
    if (vm->inbox != NULL && madi_isolate_has_to_stop(vm))
        madi_gc_ask(vm->gc);
}

#pragma region finally
struct madi_ending *madi_scope_need_ending(madi_scope_t *self) {
    if (self->ending == NULL) {
        self->ending = mem_alloc(sizeof(struct madi_ending));
        *self->ending = (struct madi_ending){.kind = MADI_ENDING_RESULT};
        vec_ptr_init(&self->ending->blocks);
    }

    return self->ending;
}

void madi_scope_drop_ending(madi_scope_t *self) {
    if (self->ending == NULL)
        return;

    vec_fin(&self->ending->blocks);
    mem_free(self->ending);
    self->ending = NULL;
}

// What comes after it is what it's for. Without anything, it was meant for what's before it
static void check_first(madi_scope_t *self, madi_scope_t *local, const char *message) {
    if (self->next == NULL && local->return_to == self)
        madi_vm_raise_cstr(MADI_VM_OF(self), message);
}

static void finally_scope_f(madi_obj_t *self, madi_scope_t *local) {
    check_first(SCOPE,
                local,
                "Nothing comes after this finally, so there is nothing to wait for. Write it right after what it "
                "cleans up, or write try { ... } finally { ... }");

    if (!MADI_OBJ_IS_CALLABLE(MADI_ARG(0)) || !madi_func_takes(MADI_FUNC(MADI_ARG(0)), 0))
        madi_vm_raise_cstr(MADI_VM, "A finally takes no arguments");

    vec_ptr_push(&madi_scope_need_ending(SCOPE)->blocks, madi_obj_add_ref(self, MADI_ARG(0)));
    MADI_RETURN(MADI_NIL);
}
#pragma endregion

// Arguments keep what they are, and those with a default are set at the start of the code
void madi_scope_start_again(madi_scope_t *self) {
    self->next = self->first;

    if (self->first != NULL && self->first->has_defaults) {
        while (!self->next->is_body)
            self->next = self->next->next;
    }
}

static void redo_scope(madi_obj_t *self, madi_scope_t *local) {
    // The code of a file is read bit by bit, and what ran is gone
    if (SCOPE->func == NULL)
        madi_vm_raise_cstr(MADI_VM, "Cannot redo without a block to start over");

    if (VEC_IS_INIT(SCOPESTACK))
        vec_clear(SCOPESTACK);

    drop_unfinished(SCOPE, local);

    SCOPE->is_again = true;

    if (SCOPE->ending != NULL) {
        SCOPE->next = NULL;
        SCOPE->ending->kind = MADI_ENDING_REDO;

    } else {
        madi_scope_start_again(SCOPE);
    }

    look_for_messages(MADI_VM);
    MADI_DONE;
}

static void rescue_scope_f(madi_obj_t *self, madi_scope_t *local) {
    if (!madi_func_takes(MADI_FUNC(MADI_ARG(0)), 0) && !madi_func_takes(MADI_FUNC(MADI_ARG(0)), 1))
        madi_vm_raise_cstr(MADI_VM, "A catch takes the error or nothing");

    MADI_RETURN(madi_obj_get_value_from_slot(
        self, madi_obj_set_slot(self, MADI_OBJ(MADI_VM->str_rescue), MADI_VM->t_func, MADI_ARG(0))));
}

// The type of errors that a case of catch is for, which is Error for one without a type or without an argument
static madi_obj_t *get_error_type(madi_func_t *self) {
    madi_vm_t *vm = MADI_VM_OF(self);
    madi_sig_t *sig =
        self->cf.sigs != NULL && VEC_COUNT(self->cf.sigs) > 0 ? MADI_SIG(VEC_AT_PTR(self->cf.sigs, 0)) : NULL;

    return sig == NULL || sig->check == NULL || sig->check == vm->t_obj ? vm->t_err : sig->check;
}

static void check_new_case(madi_func_t *self, madi_func_t *other) {
    // Two cases of one with a default, as in catch { e, again? := False | ... }
    bool is_one = MADI_OBJ_IS_LFUNC(MADI_OBJ(self)) && MADI_OBJ_IS_LFUNC(MADI_OBJ(other)) &&
                  MADI_LFUNC(self)->whole != NULL && MADI_LFUNC(self)->whole == MADI_LFUNC(other)->whole;

    if (MADI_OBJ_IS_GFUNC(MADI_OBJ(self))) {
        VEC_EACH_PTR(MADI_GFUNC(self)->funcs, i, one, check_new_case(one, other));

    } else if (MADI_OBJ_IS_GFUNC(MADI_OBJ(other))) {
        VEC_EACH_PTR(MADI_GFUNC(other)->funcs, i, one, check_new_case(self, one));

    } else if (!is_one && get_error_type(self) == get_error_type(other)) {
        bool is_any = get_error_type(self) == MADI_VM_OF(self)->t_err;

        madi_vm_raise_cstr(MADI_VM_OF(self),
                           is_any ? "There's already a catch for all errors in this block"
                                  : "There's already a catch for the same errors in this block");
    }
}

// Several of them are cases, as if they were one function
static void catch_scope_f(madi_obj_t *self, madi_scope_t *local) {
    madi_obj_t *func = MADI_ARG(0), *name = MADI_OBJ(MADI_VM->str_rescue);
    struct madi_slot *slot = madi_obj_get_slot(self, name);
    bool has_more = slot != NULL && !SCOPE->is_again && slot->check == MADI_VM->t_func;

    // A mistake in here isn't for the others
    if (has_more)
        SCOPE->is_rescued = true;

    check_first(SCOPE,
                local,
                "Nothing comes after this catch, so it never gets an error. Write it before what can fail, or write "
                "try { ... } catch { ... }");

    if (!madi_func_takes(MADI_FUNC(func), 0) && !madi_func_takes(MADI_FUNC(func), 1))
        madi_vm_raise_cstr(MADI_VM, "A catch takes the error or nothing");

    // From try { ... } catch { ... } catch { ... }
    if (MADI_OBJ_IS_GFUNC(func)) {
        vec_t *funcs = MADI_GFUNC(func)->funcs;

        for (int i = 1; i < VEC_COUNT(funcs); i++) {
            for (int j = 0; j < i; j++)
                check_new_case(VEC_AT_PTR(funcs, j), VEC_AT_PTR(funcs, i));
        }
    }

    if (has_more) {
        madi_func_t *before = MADI_FUNC(madi_obj_get_value_from_slot(self, slot));

        check_new_case(before, MADI_FUNC(func));
        func = MADI_OBJ(madi_func_combine(before, MADI_FUNC(func)));
        SCOPE->is_rescued = false;
    }

    SCOPE->is_again = false;
    madi_obj_set_slot(self, name, MADI_VM->t_func, func);
    MADI_RETURN(MADI_NIL);
}

static void retry_scope(madi_obj_t *self, madi_scope_t *local) {
    madi_scope_t *caller = SCOPE->caller;

    if (SCOPE->type == MADI_SCOPE_TYPE_FINALLY)
        madi_vm_raise_cstr(MADI_VM, "Cannot retry from a finally");

    if (caller == NULL || caller->current == NULL)
        madi_vm_raise_cstr(MADI_VM, "Cannot retry without a call to go back to");

    if (caller->first == NULL)
        madi_vm_raise_cstr(MADI_VM,
                           "Cannot start something that repeats, like while, with ~. Start a function around it");

    // The caller is the one that starts over, so it can't be on the outside
    if (SCOPE->world != NULL && SCOPE->world != caller->world)
        madi_vm_raise_cstr(MADI_VM, "Cannot retry something outside of this world");

    // Its code is going to use them this time
    madi_scope_bind(caller);

    SCOPE->next = NULL;
    SCOPE->return_to = caller;
    caller->next = madi_scope_get_start(caller);

    // The caller gets its value from the last try, and keeping one for each would fill up its stack
    SCOPE->type = MADI_SCOPE_TYPE_RETRY;
    drop_unfinished(SCOPE, local);
    look_for_messages(MADI_VM);
    MADI_DONE;
}

// For code that can change the same things as the code around it
void madi_scope_stay_in(madi_scope_t *self, madi_scope_t *home) {
    self->limit = home->limit;
    self->promise = home->promise;
    self->origin = home->origin;
    self->reason = home->reason;
}

// From here on, this can only change what it makes itself
void madi_scope_ask(madi_scope_t *self, enum madi_reason reason) {
    self->limit = self->promise = self->o.made = ++MADI_VM_OF(self)->moment;
    self->reason = reason;
}

// Decides what a call can change. Until then the scope has what its caller can
void madi_scope_enter(madi_scope_t *self, madi_scope_t *home, madi_func_t *func) {
    // A block is part of the function that it's written in, whoever calls it
    if (!MADI_HAS_OPTION(func->cf.opts, MADI_FUNC_IS_ASSIGNED | MADI_FUNC_KEEPS_PROMISE)) {
        madi_scope_stay_in(self, home);
        return;
    }

    self->origin = home->origin;

    // Also for functions of the library, where nothing else makes them promise anything
    if (MADI_HAS_OPTION(func->cf.opts, MADI_FUNC_IS_READ_ONLY))
        madi_scope_ask(self, MADI_FUNC_GET_REASON(func));

    if (self->origin == MADI_ORIGIN_LIBRARY)
        self->limit = 0;

    if (self->origin != MADI_ORIGIN_PROGRAM)
        return;

    if (MADI_HAS_OPTION(func->cf.opts, MADI_FUNC_KEEPS_PROMISE)) {
        if (!MADI_HAS_OPTION(func->cf.opts, MADI_FUNC_IS_READ_ONLY))
            madi_scope_ask(self, MADI_REASON_NAME);

        // The list for an argument like args... was made for this call
        if (func->cf.rest != NULL) {
            struct madi_slot *rest = madi_obj_get_slot(MADI_OBJ(self), MADI_OBJ(func->cf.rest->name));

            if (rest != NULL)
                madi_obj_get_value_from_slot(MADI_OBJ(self), rest)->o.made = MADI_VM_OF(self)->moment;
        }
    }

    self->limit = self->promise;

    // Also when whoever loaded the file calls it
    if (self->limit == 0 && home->world != NULL && home->world->is_file)
        self->limit = 1;
}

// What SELF is in a function that isn't called on an object. Most of the time that's what it is around the function.
// In double := logged { | .x * 2 } of a type, logged calls the block by its name, and the block is about the object
// that double was called on. That goes for everything that logged makes too, since another function like it can be
// around that
madi_obj_t *madi_scope_find_self(madi_scope_t *home, madi_scope_t *caller) {
    madi_vm_t *vm = MADI_VM_OF(home);

    // While the type is made
    if (home->self == NULL)
        return caller != NULL && caller->scope != NULL && madi_self_is_open(vm, caller->scope->self)
                   ? caller->scope->self
                   : NULL;

    if (!madi_self_is_open(vm, home->self))
        return home->self;

    for (madi_scope_t *i = caller; i != NULL; i = i->caller) {
        if (i->self != NULL && !madi_self_is_open(vm, i->self) &&
            MADI_OBJ_IS_TYPE(i->self, MADI_OPEN(home->self)->type))
            return i->self;
    }

    return MADI_OPEN(home->self)->outer != NULL ? MADI_OPEN(home->self)->outer : home->self;
}

// For @f, which can be called from anywhere later
madi_obj_t *madi_scope_bind_self(madi_scope_t *self, madi_obj_t *func) {
    if (!MADI_OBJ_IS_LFUNC(func) || MADI_LFUNC(func)->scope == NULL || MADI_FUNC(func)->cf.bound != NULL ||
        !madi_self_is_open(MADI_VM_OF(self), MADI_LFUNC(func)->scope->self))
        return func;

    madi_obj_t *found = madi_scope_find_self(MADI_LFUNC(func)->scope, self);

    return madi_self_is_open(MADI_VM_OF(self), found) ? func : MADI_OBJ(madi_func_bind(MADI_FUNC(func), found));
}

// For a call that skipped it, see start_relay
void madi_scope_bind(madi_scope_t *self) {
    madi_lfunc_t *func = self->unbound;

    if (func == NULL)
        return;

    vec_t args;

    // What the code gave so far can be on top of them
    self->unbound = NULL;
    vec_copy(&args, &self->stack);
    vec_limit(&self->stack, self->argc);
    madi_func_bind_args(MADI_FUNC(func), self, self->receiver);
    vec_assign(&self->stack, &args);
    vec_fin(&args);
}

bool madi_scope_is_retry(madi_obj_t *func) {
    return MADI_OBJ_IS_CFUNC(func) && MADI_CFUNC(func)->cfunc.madi == retry_scope && MADI_FUNC(func)->cf.bound == NULL;
}

// The world that asked for what's running, also if that's in a function from outside. NULL if there's none
madi_scope_t *madi_scope_find_world(madi_scope_t *self) {
    while (self != NULL && self->world == NULL)
        self = self->caller;

    return self != NULL ? self->world : NULL;
}

// Where the statement starts that's running
madi_instr_t *madi_scope_get_start(madi_scope_t *self) {
    madi_instr_t *i = self->current;

    while (i->prev != NULL && !(i->prev->opts & MADI_INSTR_IS_END))
        i = i->prev;

    return i;
}

static const char FROM_FINALLY[] = "Cannot %s from a finally, since that runs when something else has ended the block";

// Ends everything up to the call that owner is, which gives the result. The word is for errors
static void
leave_call(madi_scope_t *self, madi_scope_t *local, madi_scope_t *owner, madi_obj_t *result, const char *word) {
    madi_vm_t *vm = MADI_VM_OF(self);
    madi_scope_t *f = owner->return_to;
    madi_scope_t *from = local != NULL ? local->return_to : self;

    // What it gives was about the function, and a block that this leaves has nothing to do with it
    self->result = NULL;

    // The start of a value or of do { ... } has nothing to go back to, and going on from there would run
    // the rest of the program inside of it
    for (madi_scope_t *i = from; i != f; i = i->return_to) {
        // What a call that was started returns to has no code
        if (i != NULL && i->return_to == NULL && i->first == NULL && i->type == MADI_SCOPE_TYPE_RETURN)
            madi_vm_raise_cstr(
                vm, "Cannot %s from a function in a call that it started with ~", madi_str_new_from_cstr(vm, word));

        if (i == NULL || i->type == MADI_SCOPE_TYPE_DO || i->type == MADI_SCOPE_TYPE_FIELD)
            madi_vm_raise_cstr(
                vm, "Cannot %s from inside of a value in a record or a do block", madi_str_new_from_cstr(vm, word));

        if (i->type == MADI_SCOPE_TYPE_FINALLY)
            madi_vm_raise_cstr(vm, FROM_FINALLY, madi_str_new_from_cstr(vm, word));
    }

    self->next = NULL;

    // The first one with a finally does that, and then goes on with leaving
    for (madi_scope_t *i = self; i != f; i = i->return_to) {
        if (i->ending == NULL)
            continue;

        i->ending->kind = MADI_ENDING_LEAVE;
        i->ending->target = MADI_SCOPE(madi_obj_add_ref(MADI_OBJ(i), MADI_OBJ(owner)));
        i->ending->value = madi_obj_add_ref(MADI_OBJ(i), result);
        i->ending->word = word;
        i->next = NULL;

        if (i != self) {
            self->return_to = i;
            self->type = MADI_SCOPE_TYPE_RETRY;
        }

        if (local != NULL)
            drop_unfinished(self, local);

        return;
    }

    // It still has to wait for what it started, so it ends by itself
    if (owner->has_started && owner != self) {
        self->return_to = owner;
        self->type = MADI_SCOPE_TYPE_RETRY;

        if (local != NULL)
            drop_unfinished(self, local);

        owner->next = NULL;

        if (VEC_IS_INIT(&owner->stack))
            vec_clear(&owner->stack);

        madi_scope_stack_push(owner, result);
        return;
    }

    self->return_to = f;

    if (local != NULL)
        drop_unfinished(self, local);

    madi_scope_stack_push(self, result);
}

// For a scope that a return or a break ended, once its finally is done
void madi_scope_go_on_leaving(madi_scope_t *self) {
    madi_scope_t *target = self->ending->target;
    madi_obj_t *value = self->ending->value;
    const char *word = self->ending->word;

    madi_scope_drop_ending(self);
    self->type = MADI_SCOPE_TYPE_RETURN;
    leave_call(self, NULL, target, value, word);
}

static void return_scope(madi_obj_t *self, madi_scope_t *local) {
    if (local->argc > 1)
        madi_vm_raise_cstr(MADI_VM, "Cannot return more than one value, use a list for that");

    madi_scope_t *f = SCOPE;

    for (;; f = f->parent) {
        if (f == NULL || f->func == NULL)
            madi_vm_raise_cstr(MADI_VM, "Cannot return without a function to leave");
        if (MADI_HAS_OPTION(MADI_FUNC(f->func)->cf.opts, MADI_FUNC_IS_ASSIGNED))
            break;
    }

    if (f->is_finished)
        madi_vm_raise_cstr(MADI_VM, "Cannot return from a function that has already returned");

    madi_obj_t *result = local->argc > 0 ? madi_scope_stack_peek(local) : MADI_NIL;

    if (f->result != NULL && madi_task_of(result) == NULL && !madi_func_is_match(result, f->result))
        madi_func_raise_result(f->result, f->return_to, result);

    leave_call(SCOPE, local, f, result, "return");
    MADI_DONE;
}

// Whether the code of the block is right at the call that the scope waits for, as in list.each { ... } or { ... }()
static bool is_written_at(madi_scope_t *waiting, madi_scope_t *block) {
    madi_instr_t *at = waiting->current;

    // Several catch are one function with cases, and this is the code of the one that runs
    madi_instr_t *first = block->first;

    if (at == NULL || at->type != MADI_INSTR_TYPE_APPLY || first == NULL || MADI_OBJ_IS_CFUNC(block->func))
        return false;

    if (at->prev != NULL && at->prev->type == MADI_INSTR_TYPE_FUNC &&
        madi_lfunc_has_code(MADI_LFUNC(at->prev->v), first))
        return true;

    for (madi_instr_t *i = MADI_INSTR(at->v); i != NULL; i = i->next) {
        if (i->type == MADI_INSTR_TYPE_FUNC && madi_lfunc_has_code(MADI_LFUNC(i->v), first))
            return true;
    }

    return false;
}

// Whether the scope belongs to the same call of a function with a name. Steps don't make a scope for every block, so
// what's written in one can know only the scope around it
static bool is_inside(madi_scope_t *self, madi_scope_t *home) {
    while (self != home && self != NULL && self->func != NULL &&
           !MADI_HAS_OPTION(MADI_FUNC(self->func)->cf.opts, MADI_FUNC_IS_ASSIGNED))
        self = self->parent;

    return self == home;
}

static bool is_written_for(madi_scope_t *waiting, madi_scope_t *block) {
    return is_written_at(waiting, block) && is_inside(waiting->scope, block->parent);
}

static bool is_loop(madi_instr_t *msg) {
    static const char *names[] = {"loop", "while", "each", "times", NULL};

    if (msg == NULL || (msg->type != MADI_INSTR_TYPE_SCOPE_MSG && msg->type != MADI_INSTR_TYPE_APPLY_MSG &&
                        msg->type != MADI_INSTR_TYPE_SELF_MSG))
        return false;

    for (int i = 0; names[i] != NULL; i++) {
        if (vec_str_cmp_cstr(MADI_SEQ_DATA(msg->v), names[i]) == 0)
            return true;
    }

    return false;
}

// Finds the loop whose block it's written in, whatever calls the block by then. That can be far outside, as for a map,
// whose each calls the one of a list. Returns the scope of the block, and which call is the loop
static madi_scope_t *find_loop(madi_scope_t *self, const char *word, madi_scope_t **loop, bool *is_relay) {
    madi_vm_t *vm = MADI_VM_OF(self);
    madi_scope_t *f = self;

    while (f != NULL && f->func != NULL && !f->is_finished &&
           !MADI_HAS_OPTION(MADI_FUNC(f->func)->cf.opts, MADI_FUNC_IS_ASSIGNED)) {
        if (f->type == MADI_SCOPE_TYPE_FINALLY ||
            (f->return_to != NULL && f->return_to->type == MADI_SCOPE_TYPE_FINALLY))
            madi_vm_raise_cstr(MADI_VM, FROM_FINALLY, madi_str_new_from_cstr(vm, word));

        // The call that got the block
        madi_scope_t *call = f, *waiting = f->return_to, *block = f;

        // A rescue goes on in place of the block that it's in. That of a try is written at the same call as its block
        while (block->is_rescue && MADI_OBJ_IS_SCOPE(block->receiver))
            block = MADI_SCOPE(block->receiver);

        while (waiting != NULL &&
               !(call->scope == call && (is_written_for(waiting, f) || is_written_for(waiting, block)))) {
            // What a call that was started returns to has no code
            if (waiting->first == NULL && waiting->return_to == NULL && waiting->type == MADI_SCOPE_TYPE_RETURN)
                madi_vm_raise_cstr(
                    vm, "Cannot %s out of a call that was started with ~", madi_str_new_from_cstr(vm, word));

            call = waiting;
            waiting = waiting->return_to;
        }

        if (waiting == NULL)
            break;

        if (!is_loop(waiting->current->prev)) {
            f = waiting->scope;
            continue;
        }

        *loop = call;
        *is_relay = call->type == MADI_SCOPE_TYPE_RETRY || (call == f && block->type == MADI_SCOPE_TYPE_RETRY);
        return f;
    }

    madi_vm_raise_cstr(
        vm, "%s only works in the block of loop, while, each or times", madi_str_new_from_cstr(vm, word));
}

// Leaves the loop
static void break_scope(madi_obj_t *self, madi_scope_t *local) {
    madi_scope_t *loop;
    bool is_relay;

    find_loop(SCOPE, "break", &loop, &is_relay);

    // With while, that one was already going to start over, see start_relay in vm.c
    if (is_relay)
        loop->return_to->next = loop->return_to->current->next;

    leave_call(SCOPE, local, loop, MADI_NIL, "break");
    MADI_DONE;
}

// Goes on with the next round of the loop
static void continue_scope(madi_obj_t *self, madi_scope_t *local) {
    madi_scope_t *loop;
    bool is_relay;
    madi_scope_t *block = find_loop(SCOPE, "continue", &loop, &is_relay);

    leave_call(SCOPE, local, block, MADI_NIL, "continue");

    // The caller starts over, and would keep a value from every round
    if (is_relay && loop == block)
        SCOPE->type = MADI_SCOPE_TYPE_RETRY;

    MADI_DONE;
}

// Only _forward calls this, so the mistake is in whoever called that
static void check_known_str_bool(madi_obj_t *self, madi_scope_t *local) {
    if (MADI_ARG(1) == MADI_VM->t_true)
        MADI_DONE;

    madi_scope_t *frame = local->caller->caller;

    if (frame != NULL && frame->current != NULL)
        MADI_VM->current_instr = frame->current;

    madi_vm_raise_unknown(MADI_VM, frame, MADI_STR(MADI_ARG(0)));
}

// Others can't ask for these with a dot, since they would show where a scope came from. Neither can whoever gets one as
// @SCOPE, since that would be about their own scope
static void check_bare(madi_scope_t *local, const char *name) {
    madi_instr_t *at = local->caller != NULL ? local->caller->current : NULL;

    if (!local->is_bare || at == NULL || at->type != MADI_INSTR_TYPE_SCOPE_MSG ||
        vec_str_cmp_cstr(MADI_SEQ_DATA(at->v), name) != 0)
        madi_vm_raise_cstr(
            MADI_VM_OF(local), "Cannot find slot named %s", madi_str_new_from_cstr(MADI_VM_OF(local), name));
}

static void SCOPE_scope(madi_obj_t *self, madi_scope_t *local) {
    check_bare(local, "SCOPE");
    MADI_RETURN(self);
}

static void SELF_scope(madi_obj_t *self, madi_scope_t *local) {
    check_bare(local, "SELF");
    MADI_RETURN(madi_self_show(MADI_VM, MADI_SCOPE(self)->self));
}

bool madi_scope_is_return(madi_obj_t *func) {
    return MADI_OBJ_IS_CFUNC(func) && MADI_CFUNC(func)->cfunc.madi == return_scope && MADI_FUNC(func)->cf.bound == NULL;
}

bool madi_scope_is_self(madi_obj_t *func) {
    return MADI_OBJ_IS_CFUNC(func) && MADI_CFUNC(func)->cfunc.madi == SELF_scope && MADI_FUNC(func)->cf.bound == NULL;
}

static bool is_word(madi_vm_t *vm, const void *name) {
    madi_str_t *hidden[] = {vm->str_class, vm->str_type, vm->str_rescue};

    for (size_t i = 0; i < sizeof(hidden) / sizeof(hidden[0]); i++) {
        if (VEC_EQ(MADI_SEQ_DATA(name), MADI_SEQ_DATA(hidden[i])))
            return false;
    }

    return true;
}

// Same as add_words for the world of a file, but also takes what the words come from, like the Core in Core.with { ...
// }. These aren't frozen, since whoever made them still wants to use them. Leaves out what's in the other scope, which
// comes later, and what's Nil in there
static void add_file_words(madi_scope_t *world, madi_obj_t *words, madi_scope_t *except) {
    madi_vm_t *vm = MADI_VM_OF(world);
    madi_obj_t *parent = madi_obj_parent(words);

    if (words == vm->t_scope || words == vm->t_obj)
        return;

    if (parent != NULL)
        add_file_words(world, parent, except);

    if (words->o.slots == NULL)
        return;

    MADI_SLOTS_EACH(words->o.slots, name, slot, {
        if (!is_word(vm, name) || (except != NULL && madi_obj_get_slot(MADI_OBJ(except), name) != NULL))
            continue;

        madi_obj_t *v = madi_obj_get_value_from_slot(words, slot);

        if (except == NULL && v == vm->t_nil && words != MADI_OBJ(vm->core))
            continue;

        *madi_slots_set(world->o.slots, vm, name) = *slot;
        madi_obj_add_ref(MADI_OBJ(world), v);
        madi_obj_freeze(name);
    });
}

// Copies the words instead of pointing to where they came from, so there's nothing to follow back
static void add_words(madi_scope_t *world, madi_obj_t *words) {
    madi_vm_t *vm = MADI_VM_OF(world);

    if (words->o.slots == NULL)
        return;

    MADI_SLOTS_EACH(words->o.slots, name, slot, {
        if (!is_word(vm, name))
            continue;

        madi_obj_t *v = madi_obj_get_value_from_slot(words, slot);
        *madi_slots_set(world->o.slots, vm, name) = *slot;
        madi_obj_add_ref(MADI_OBJ(world), v);

        // Worlds share these, so none of them can leave something on them for the others
        madi_obj_freeze(name);

        if (MADI_OBJ_IS_FUNC(v))
            madi_func_freeze(MADI_FUNC(v));

        else if (MADI_OBJ_IS_DECLARED(v))
            madi_record_close(v);

        else if (MADI_OBJ_IS_LIMIT(v))
            madi_obj_freeze(v);
    });
}

static void sealed_scope_scope(madi_obj_t *self, madi_scope_t *local) {
    madi_scope_t *world = madi_scope_new_world(MADI_VM);

    add_words(world, MADI_ARG(0));
    MADI_RETURN(world);
}

static void sealed_scope_scope_scope(madi_obj_t *self, madi_scope_t *local) {
    madi_scope_t *world = madi_scope_new_world(MADI_VM);

    // Words replace basics with the same name
    add_words(world, MADI_ARG(1));
    add_words(world, MADI_ARG(0));
    MADI_RETURN(world);
}

// What a file can use: the basics, and words that are added to them or replace them. A word that's Nil is taken away
static void for_file_scope_obj_scope(madi_obj_t *self, madi_scope_t *local) {
    madi_scope_t *world = madi_scope_new_file_world(MADI_VM);

    add_file_words(world, MADI_ARG(0), MADI_SCOPE(MADI_ARG(1)));
    add_file_words(world, MADI_ARG(1), NULL);
    MADI_RETURN(world);
}

static void new_module_scope_str_bool_bool(madi_obj_t *self, madi_scope_t *local) {
    madi_scope_t *module = madi_scope_new_module(MADI_VM, MADI_STR(madi_obj_clone(MADI_ARG(0))));

    module->has_mirror = MADI_ARG(1) == MADI_TRUE;
    module->is_library = MADI_ARG(2) == MADI_TRUE;
    MADI_RETURN(module);
}

static void check_part(madi_vm_t *vm, madi_scope_t *words, madi_scope_t *module) {
    if (module->module == NULL || (!words->is_file && MADI_OBJ(words) != MADI_OBJ(vm->global)))
        madi_vm_raise_cstr(vm, "Only what _for_file made can be around a file of a module");
}

// Runs a file as a part of the module. The files of a program can use everything, so what's around those is Global
static void load_scope_str_scope_scope(madi_obj_t *self, madi_scope_t *local) {
    madi_scope_t *words = MADI_SCOPE(MADI_ARG(1)), *module = MADI_SCOPE(MADI_ARG(2));

    check_part(MADI_VM, words, module);
    madi_vm_eval_part(MADI_VM, vec_str_to_cstr(MADI_SEQ_DATA(MADI_ARG(0))), words, module);
    MADI_RETURN(module);
}

// The same for the function of code that Madi.parse gave
static void load_scope_f_scope_scope(madi_obj_t *self, madi_scope_t *local) {
    madi_scope_t *words = MADI_SCOPE(MADI_ARG(1)), *module = MADI_SCOPE(MADI_ARG(2));

    check_part(MADI_VM, words, module);
    madi_vm_eval_code(MADI_VM, madi_func_check_madi_code(MADI_ARG(0)), words, module);
    MADI_RETURN(module);
}

// A module is kept for others too, so who needed it first doesn't limit what the basics do for it. Only works for those
static void unlimit_scope(madi_obj_t *self, madi_scope_t *local) {
    (void)self;

    if (local->caller->origin == MADI_ORIGIN_BASICS)
        local->caller->limit = local->caller->promise = 0;

    MADI_RETURN(MADI_NIL);
}

// Whether it's what use gives
bool madi_scope_is_module(madi_obj_t *v) {
    return MADI_OBJ_IS_SCOPE(v) && MADI_SCOPE(v)->module != NULL;
}

static void is_module_vm_scope(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(madi_scope_is_module(MADI_ARG(0)) ? MADI_TRUE : MADI_FALSE);
}

// For changed code: the type whose methods were made in the scope, if which object they're about is open, and another
// one for it
static void open_type_vm_scope(madi_obj_t *self, madi_scope_t *local) {
    madi_obj_t *open = MADI_SCOPE(MADI_ARG(0))->self;
    MADI_RETURN(madi_self_is_open(MADI_VM, open) ? MADI_OPEN(open)->type : MADI_NIL);
}

static void open_type_vm_scope_obj(madi_obj_t *self, madi_scope_t *local) {
    madi_obj_t *open = MADI_SCOPE(MADI_ARG(0))->self;

    if (madi_self_is_open(MADI_VM, open))
        MADI_OPEN(open)->type = madi_obj_add_ref(open, MADI_ARG(1));

    MADI_RETURN(MADI_NIL);
}

static void drawing_vm_f(madi_obj_t *self, madi_scope_t *local) {
    (void)self;
    MADI_RETURN(madi_func_make_drawing(MADI_FUNC(MADI_ARG(0))));
}

// What was written inside of a drawing but runs later, such as what a button does, keeps no promise of it
static void later_vm_f(madi_obj_t *self, madi_scope_t *local) {
    (void)self;
    MADI_RETURN(madi_func_make_method(MADI_FUNC(MADI_ARG(0))));
}

// Names that start with _ are only for the module itself, and nothing in it has the scope that others get
void madi_scope_check_private(madi_obj_t *self, madi_str_t *name) {
    if (SCOPE->module == NULL || vec_str_get(MADI_SEQ_DATA(name), 0) != '_')
        return;

    // Compact steps go on without a scope that says where this is
    madi_vm_leave_exec(MADI_VM);
    madi_vm_raise_cstr(MADI_VM, "%s is private to %s", name, SCOPE->module);
}

// For a strict program that's loaded: its functions can't get another one. Variables with a type can, such as
// later : Function = ...
static void freeze_code_vm_scope(madi_obj_t *self, madi_scope_t *local) {
    madi_obj_t *scope = MADI_ARG(0);

    (void)self;
    MADI_SLOTS_EACH(scope->o.slots, name, slot, {
        if (MADI_SLOT_GET_TYPE(slot) == MADI_SLOT_TYPE_OBJ && slot->check == MADI_VM->t_obj &&
            !MADI_SLOT_HAS_OPTION(slot, MADI_SLOT_OPTION_KEEPS) && !MADI_IS_DIRECT(slot->value.obj) &&
            MADI_OBJ_IS_FUNC(slot->value.obj))
            MADI_SLOT_SET_OPTION(slot, MADI_SLOT_OPTION_READONLY | MADI_SLOT_OPTION_FROZEN);
    });
    MADI_RETURN(scope);
}

void madi_scope_lib_init(madi_vm_t *vm) {
    madi_obj_t *scope = vm->t_scope, *obj = vm->t_obj, *str = vm->t_str, *err = vm->t_err, *f = vm->t_func;
    madi_obj_t *core = MADI_OBJ(vm->core), *global = MADI_OBJ(vm->global);

    // Every scope has these, even in a sealed world
    madi_global_set("Scope", scope);
    madi_obj_set_cfunc_madi(scope, "=", DassignB_scope_str_obj, str, obj, NULL);
    madi_func_set_basic(scope, "=", MADI_BASIC_ASSIGN, false);
    madi_obj_set_cfunc_madi(scope, "sealed", sealed_scope_scope, scope, NULL);
    madi_obj_set_cfunc_madi(scope, "sealed", sealed_scope_scope_scope, scope, scope, NULL);
    madi_obj_set_cfunc_madi(global, "_for_file", for_file_scope_obj_scope, obj, scope, NULL);
    madi_obj_set_cfunc_madi(global, "_load", load_scope_str_scope_scope, str, scope, scope, NULL);
    madi_obj_set_cfunc_madi(global, "_load", load_scope_f_scope_scope, f, scope, scope, NULL);
    madi_obj_set_cfunc_madi(global, "_new_module", new_module_scope_str_bool_bool, str, vm->t_bool, vm->t_bool, NULL);
    madi_obj_set_cfunc_madi(global, "_unlimit", unlimit_scope, NULL);
    madi_obj_set_cfunc_madi(scope, "SCOPE", SCOPE_scope, NULL);
    madi_obj_set_cfunc_madi(scope, "SELF", SELF_scope, NULL);

    // These only reach the code that uses them
    madi_global_set("Core", core);
    madi_obj_set_cfunc_madi(core, "break", break_scope, NULL);
    madi_obj_set_cfunc_madi(core, "continue", continue_scope, NULL);

    // For recordings up to a gibo 17, where it only left its own block, see old_code.madi
    madi_obj_set_cfunc_madi(core, "_leave", leave_scope, NULL);
    madi_obj_set_cfunc_madi(core, "catch", catch_scope_f, f, NULL);
    madi_obj_set_cfunc_madi(core, "finally", finally_scope_f, f, NULL);

    // For try, whose arguments have the names of those
    madi_obj_set_cfunc_madi(core, "_catch", catch_scope_f, f, NULL);
    madi_obj_set_cfunc_madi(core, "_finally", finally_scope_f, f, NULL);
    madi_obj_set_cfunc_madi(core, "throw", raise_scope_err, err, NULL);
    madi_obj_set_cfunc_madi(core, "throw", raise_scope_str, str, NULL);
    madi_obj_set_cfunc_madi(core, "read_only", read_only_scope_f, f, NULL);
    madi_obj_set_cfunc_madi(core, "redo", redo_scope, NULL);

    // For code from older recordings, where a second one replaces the first
    madi_obj_set_cfunc_madi(core, "_old_rescue", rescue_scope_f, f, NULL);
    madi_obj_set_cfunc_madi(core, "retry", retry_scope, NULL);
    madi_obj_set_cfunc_madi(core, "return", return_scope, (madi_obj_t *)-1);

    madi_obj_set_cfunc_madi(vm->t_vm, "drawing", drawing_vm_f, f, NULL);
    madi_obj_set_cfunc_madi(vm->t_vm, "later", later_vm_f, f, NULL);
    madi_obj_set_cfunc_madi(vm->t_vm, "open type", open_type_vm_scope, scope, NULL);
    madi_obj_set_cfunc_madi(vm->t_vm, "open type", open_type_vm_scope_obj, scope, obj, NULL);
    madi_obj_set_cfunc_madi(vm->t_vm, "freeze code", freeze_code_vm_scope, scope, NULL);
    madi_obj_set_cfunc_madi(vm->t_vm, "module?", is_module_vm_scope, scope, NULL);

    // These reach outside of the program
    madi_obj_set_cfunc_madi(global, "_include", include_scope_str, str, NULL);
    madi_obj_set_cfunc_madi(global, "_include", include_scope_str_str, str, str, NULL);
    madi_obj_set_cfunc_madi(global, "_check_known", check_known_str_bool, str, vm->t_bool, NULL);
}

static madi_scope_t *new_world(madi_vm_t *vm) {
    madi_scope_t *self = MADI_SCOPE(madi_obj_alloc(vm->t_scope));

    self->o.slots = madi_slots_alloc(vm);
    self->type = MADI_SCOPE_TYPE_RETURN;
    self->scope = self->world = self;
    self->receiver = MADI_OBJ(self);
    return self;
}

// Nothing is around it, so code inside can only use what's added to it
madi_scope_t *madi_scope_new_world(madi_vm_t *vm) {
    madi_vm_freeze_types(vm);
    return new_world(vm);
}

// Doesn't freeze the types, since a program that uses other files can still extend them. Only the files can't
madi_scope_t *madi_scope_new_file_world(madi_vm_t *vm) {
    madi_vm_mark_library(vm);
    madi_scope_t *self = new_world(vm);

    self->is_file = true;
    return self;
}

// What others get from use. Its files have scopes of their own that share its variables, so whoever has this one is
// outside of the module
madi_scope_t *madi_scope_new_module(madi_vm_t *vm, madi_str_t *name) {
    madi_scope_t *self = madi_scope_new_file_world(vm);

    self->module = MADI_STR(madi_obj_add_ref(MADI_OBJ(self), MADI_OBJ(name)));
    return self;
}

static void clear_last_read(madi_scope_t *self) {
    self->last_read.owner = self->last_read.key = self->last_read.value = NULL;
    self->last_read.update = NULL;
    self->last_read.is_call = self->last_read.is_item = false;
}

// create a new scope based on the current one set in vm
madi_scope_t *madi_scope_new(madi_vm_t *vm) {
    madi_scope_t *parent = vm->current_scope;
    madi_scope_t *self;

    if ((parent->child == NULL || parent->child->o.mark.isref) && vm->spare != NULL &&
        vm->spare->o.view == parent->o.view) {
        parent->child = vm->spare;
        vm->spare = NULL;
    }

    // optimization to reduce the num of scopes created
    if (parent->child != NULL && parent->child->o.mark.isref == 0) {
        vm->stat.recycled_scopes++;
        self = parent->child;
        self->parent = parent;
        vec_clear(&self->stack);
        clear_last_read(self);
        madi_scope_drop_ending(self);
        self->o.mark.id = 0;
        self->o.made = vm->moment;
        self->is_code = self->looks_inside = false;

        if (self->o.slots != NULL) {
            madi_slots_clear(self->o.slots, vm);
        }

    } else {
        self = parent->child = MADI_SCOPE(madi_obj_alloc(MADI_OBJ(parent)));
        self->parent = parent;
    }

    // init scope struct
    if (++vm->stat.total_scopes == vm->call_limit)
        madi_gc_ask(vm->gc);

    vm->current_scope = self;
    self->type = MADI_SCOPE_TYPE_RETURN;
    self->scope = self;
    self->world = parent->world;
    self->receiver = MADI_OBJ(self);
    self->has_words = false;
    self->watched = 0;
    self->unbound = NULL;
    self->result = NULL;
    madi_scope_stay_in(self, parent);

    // Until it's a call, this is only for arguments
    self->func = NULL;
    self->current = NULL;
    self->asked = NULL;
    self->argc = 0;
    self->has_started = self->is_rescue = self->is_rescued = self->is_again = false;
    self->do_depth = parent != NULL ? parent->do_depth : 0;
    self->self = parent != NULL ? parent->self : NULL;
    self->caller = self->return_to = parent;
    return self;
}

// A function can outlive the call that it was made in, and only needs the variables of that. Without this, it
// would also keep whoever made the call, whoever called them, and everything in there
void madi_scope_finish(madi_scope_t *self) {
    // Nothing kept this one, so the next call uses it again
    if (!self->o.mark.isref)
        return;

    madi_scope_t *return_to = self->return_to;
    madi_vm_t *vm = MADI_VM;

    // What it made its own calls with is still good, also if this one has to stay
    if (vm->spare == NULL && self->child != NULL && !self->child->o.mark.isref)
        vm->spare = self->child;

    self->is_finished = true;
    self->caller = self->return_to = self->child = NULL;
    clear_last_read(self);
    madi_scope_drop_ending(self);

    // A call by name alone was made on the scope of whoever made it
    if (self->is_bare)
        self->receiver = MADI_OBJ(self);

    // Without anyone to return to, C is still going to take the result from here
    if (return_to != NULL && VEC_IS_INIT(&self->stack))
        vec_clear(&self->stack);
}

// A scope with _on_assign gets the name and the value when one of its variables is assigned by name alone, and
// for names that aren't defined anywhere. Returns NULL if there's none for this name.
// The same goes for _on_define and x : Number, but for every name
madi_obj_t *madi_scope_find_hook(madi_scope_t *self, madi_scope_t *args, madi_str_t *hook) {
    madi_vm_t *vm = MADI_VM_OF(self);
    madi_obj_t *name = MADI_OBJ(hook), *owner = NULL;

    if (hook == vm->str_on_define ||
        madi_obj_find_slot(MADI_OBJ(self), vec_ptr_get(&args->stack, 0), true, &owner) == NULL)
        madi_obj_find_slot(MADI_OBJ(self), name, true, &owner);

    struct madi_slot *slot = owner != NULL && MADI_OBJ_IS_SCOPE(owner) ? madi_obj_get_slot(owner, name) : NULL;

    if (slot == NULL)
        return NULL;

    // What it assigns itself would never end
    for (madi_scope_t *s = self; s != NULL && MADI_OBJ(s) != owner; s = s->parent) {
        if (s->func != NULL && s->func == madi_obj_get_value_from_slot(owner, slot))
            return NULL;
    }

    return owner;
}

// For p(0) += 1, when at of p isn't the one of a list or a map. The arguments are kept to call set! with them
// The name is NULL if a function was called that didn't come from a slot
void madi_scope_keep_last_call(madi_scope_t *self, madi_obj_t *owner, madi_str_t *name, madi_scope_t *args) {
    if (name == NULL || !VEC_IS_INIT(&args->stack) || VEC_COUNT(&args->stack) == 0 ||
        vec_str_cmp_cstr(MADI_SEQ_DATA(name), "at") != 0) {
        // Not the one from the last time that this ran
        if (self->last_read.update != NULL)
            clear_last_read(self);

        return;
    }

    madi_obj_t *key = MADI_OBJ(madi_list_new(MADI_VM_OF(self)));

    VEC_EACH_PTR(&args->stack, i, v, vec_ptr_push(MADI_SEQ_DATA(key), madi_obj_add_ref(key, v)));
    self->last_read.owner = madi_obj_add_ref(MADI_OBJ(self), owner);
    self->last_read.key = madi_obj_add_ref(MADI_OBJ(self), key);
    self->last_read.update = self->next;
    self->last_read.is_call = true;
    self->last_read.is_item = false;
}

bool madi_scope_is_reserved(madi_str_t *name) {
    return vec_str_get(MADI_SEQ_DATA(name), 0) == 'S' &&
           (vec_str_cmp_cstr(MADI_SEQ_DATA(name), "SCOPE") == 0 || vec_str_cmp_cstr(MADI_SEQ_DATA(name), "SELF") == 0);
}

// Whether something else is there now than what was read. The same number again does no harm
static bool is_changed(madi_scope_t *self, madi_obj_t *now) {
    madi_vm_t *vm = MADI_VM_OF(self);
    madi_obj_t *before = madi_task_get_value(self->last_read.value);

    now = madi_task_get_value(now);
    return now != before && !(MADI_OBJ_IS_TYPE(now, vm->t_num) && MADI_OBJ_IS_TYPE(before, vm->t_num) &&
                              MADI_NUM_TO_DOUBLE(now) == MADI_NUM_TO_DOUBLE(before));
}

// For the value that += read. Returns false if that didn't come straight from a slot, list or map, like in 1 += 2
bool madi_scope_replace_last_read(madi_scope_t *self, madi_obj_t *new) {
    madi_vm_t *vm = MADI_VM_OF(self);
    madi_obj_t *owner = self->last_read.owner, *key = self->last_read.key;

    // Something else can come after it, like 5 += 1
    if (self->last_read.update == NULL || self->current == NULL || self->current->prev != self->last_read.update)
        return false;

    bool is_raced = vm->switches != self->last_read.switches && self->last_read.value != NULL;

    if (self->last_read.is_call) {
        clear_last_read(self);

        if (!madi_vm_call_set(vm, owner, MADI_LIST(key), new))
            madi_vm_raise_cstr(vm,
                               madi_obj_get_value_by_cstr(owner, "set!") == NULL
                                   ? "Cannot find slot named set!"
                                   : "No case of set! takes these arguments");

        return true;
    }

    // Evaluating the arguments may have moved or changed what was read, or taken items out of the list
    if (self->last_read.is_item && MADI_OBJ_IS_TYPE(owner, vm->t_list)) {
        if (vec_ptr_get(MADI_SEQ_DATA(owner), MADI_NUM_TO_INDEX(key)) == NULL)
            madi_vm_raise_cstr(vm, "Cannot change an item that isn't there anymore");

        if (is_raced && is_changed(self, vec_ptr_get(MADI_SEQ_DATA(owner), MADI_NUM_TO_INDEX(key))))
            madi_vm_raise_cstr(vm, "The item changed while this waited");

        madi_obj_check_change(owner);
        madi_list_check_item(owner, new);
        vec_ptr_set(MADI_SEQ_DATA(owner), MADI_NUM_TO_INDEX(key), madi_obj_add_ref(owner, new));
        return true;
    }

    if (self->last_read.is_item) {
        madi_obj_check_change(owner);
        madi_map_check_item(MADI_MAP(owner), key, new);
        madi_map_set(MADI_MAP(owner), key, new);
        return true;
    }

    struct madi_slot *slot = madi_obj_get_slot(owner, key);

    if (slot == NULL)
        return false;

    if (is_raced && is_changed(self, madi_obj_get_value_from_slot(owner, slot)))
        madi_vm_raise_cstr(vm, "%s changed while this waited", key);

    if (madi_obj_is_frozen(owner))
        madi_vm_raise_cstr(vm, "Cannot change %s, which is frozen", key);

    madi_obj_check_code_change(vm, slot, MADI_STR(key));

    // Constants can only gain overloads
    if (MADI_SLOT_HAS_OPTION(slot, MADI_SLOT_OPTION_READONLY) && !MADI_OBJ_IS_FUNC(new))
        madi_vm_raise_cstr(vm, "Cannot assign to readonly slot %s", key);

    madi_obj_check_reach(owner, MADI_STR(key));

    // Another case for price : Integer = { 5 } has to give one too
    if (MADI_SLOT_HAS_OPTION(slot, MADI_SLOT_OPTION_AUTOSEND) && MADI_OBJ_IS_CALLABLE(new))
        new = madi_obj_give_type(self, MADI_STR(key), slot->check, new);

    madi_obj_set_value_on_slot(owner, slot, new);
    return true;
}

madi_list_t *madi_scope_stack_to_list(madi_scope_t *self) {
    madi_list_t *stack = madi_list_new(MADI_VM_OF(self));

    if (VEC_IS_INIT(&self->stack))
        vec_assign(MADI_SEQ_DATA(stack), &self->stack);
    return stack;
}
