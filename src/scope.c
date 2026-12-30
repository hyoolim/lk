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
#define SCOPE (LK_SCOPE(self))
#define SCOPESTACK (&SCOPE->stack)

// ext map - types
static LK_OBJ_DEFMARKFUNC(mark_scope) {
    if (VEC_ISINIT(SCOPESTACK))
        VEC_EACH_PTR(SCOPESTACK, i, v, mark(v));
    mark(LK_OBJ(SCOPE->parent));
    mark(LK_OBJ(SCOPE->scope));
    mark(LK_OBJ(SCOPE->world));
    mark(LK_OBJ(SCOPE->receiver));
    mark(LK_OBJ(SCOPE->self));
    mark(LK_OBJ(SCOPE->caller));
    mark(LK_OBJ(SCOPE->child));
    mark(LK_OBJ(SCOPE->returnto));
    mark(LK_OBJ(SCOPE->first));
    mark(LK_OBJ(SCOPE->next));
    mark(LK_OBJ(SCOPE->current));
    mark(LK_OBJ(SCOPE->asked));
    mark(LK_OBJ(SCOPE->func));
    mark(LK_OBJ(SCOPE->unbound));
    mark(SCOPE->result);
    mark(SCOPE->last_read.owner);
    mark(SCOPE->last_read.key);
    mark(SCOPE->last_read.value);
    mark(LK_OBJ(SCOPE->last_read.update));
    mark(LK_OBJ(SCOPE->given));

    if (SCOPE->has_started)
        lk_task_mark_started(SCOPE, mark);
}

static void free_scope(lk_obj_t *self) {
    if (VEC_ISINIT(SCOPESTACK))
        vec_fin(SCOPESTACK);
}

void lk_scope_type_init(lk_vm_t *vm) {
    vm->t_scope = lk_obj_alloc_type(vm->t_obj, sizeof(lk_scope_t));
    vm->t_scope->o.view->kinds |= LK_VIEWKIND_SCOPE;
    lk_obj_set_mark_func(vm->t_scope, mark_scope);
    lk_obj_set_free_func(vm->t_scope, free_scope);
}

// ext map - funcs
static void DassignB_scope_str_obj(lk_obj_t *self, lk_scope_t *local) {
    lk_obj_t *owner = self;
    struct lk_slot *slot = local->is_bare ? lk_obj_find_slot(self, ARG(0), true, &owner) : lk_obj_getslot(self, ARG(0));

    RETURN(lk_obj_assign(owner, slot, LK_STRING(ARG(0)), ARG(1)));
}

static void include(lk_obj_t *self, lk_str_t *file, const char *base) {
    // A part of the library is loaded when something needs it for the first time, wherever that is
    if (VM->currscope->origin != LK_ORIGIN_PROGRAM)
        VM->currscope->limit = VM->currscope->promise = 0;

    lk_obj_check_change(self);
    lk_scope_t *fr = lk_vm_eval_file(VM, vec_str_tocstr(VEC(file)), base);

    if (fr != NULL)
        lk_obj_copy_slots(self, LK_OBJ(fr));
}

// Files are found next to the one that's running
static const char *get_base(lk_vm_t *vm) {
    return vm->rsrc != NULL && !vm->rsrc->isstr ? vec_str_tocstr(VEC(vm->rsrc->rsrc)) : NULL;
}

static void include_scope_str(lk_obj_t *self, lk_scope_t *local) {
    include(self, LK_STRING(ARG(0)), get_base(VM));
    RETURN(self);
}

static void include_scope_str_str(lk_obj_t *self, lk_scope_t *local) {
    include(self, LK_STRING(ARG(0)), vec_str_tocstr(VEC(ARG(1))));
    RETURN(self);
}

// For f(1, return(2)) and [1, leave], where the call or the list isn't finished yet. Gives up on it
static void drop_unfinished(lk_scope_t *self, lk_scope_t *local) {
    lk_scope_t *args = local->returnto;

    if (args == self || args->scope != self)
        return;

    args->next = NULL;
    args->returnto = self;
    args->type = LK_SCOPETYPE_RETRY;

    // It has what the call is made on. Without a value on top, that would be what the function gives
    vec_clear(&self->stack);
    lk_scope_stack_push(self, LK_VM(self)->t_nil);
}

static void leave_scope(lk_obj_t *self, lk_scope_t *local) {
    SCOPE->next = NULL;
    drop_unfinished(SCOPE, local);
    RETURN(NIL);
}

static void raise_scope_err(lk_obj_t *self, lk_scope_t *local) {
    lk_vm_raise_err(VM, ARG(0));
}

static void raise_scope_str(lk_obj_t *self, lk_scope_t *local) {
    lk_obj_t *err = lk_err_new(VM, VM->t_err, NULL);

    lk_obj_set_slot_by_cstr(err, "message", NULL, ARG(0));
    lk_vm_raise_err(VM, err);
}

static void redo_scope(lk_obj_t *self, lk_scope_t *local) {
    // The code of a file is read bit by bit, and what ran is gone
    if (SCOPE->func == NULL)
        lk_vm_raise_cstr(VM, "Cannot redo without a block to start over");

    if (VEC_ISINIT(SCOPESTACK))
        vec_clear(SCOPESTACK);

    drop_unfinished(SCOPE, local);
    SCOPE->next = SCOPE->first;
    DONE;
}

static void rescue_scope_f(lk_obj_t *self, lk_scope_t *local) {
    if (!lk_func_takes(LK_FUNC(ARG(0)), 0) && !lk_func_takes(LK_FUNC(ARG(0)), 1))
        lk_vm_raise_cstr(VM, "A rescue takes the error or nothing");

    RETURN(lk_obj_get_value_from_slot(self, lk_obj_setslot(self, LK_OBJ(VM->str_rescue), VM->t_func, ARG(0))));
}

static void RESOURCE_scope(lk_obj_t *self, lk_scope_t *local) {
    RETURN(VM->rsrc != NULL && !VM->rsrc->isstr ? LK_OBJ(VM->rsrc->rsrc) : NIL);
}

static void retry_scope(lk_obj_t *self, lk_scope_t *local) {
    lk_scope_t *caller = SCOPE->caller;

    if (caller == NULL || caller->current == NULL)
        lk_vm_raise_cstr(VM, "Cannot retry without a call to go back to");

    if (caller->first == NULL)
        lk_vm_raise_cstr(VM, "Cannot start something that repeats, like while, with ~. Start a function around it");

    // The caller is the one that starts over, so it can't be on the outside
    if (SCOPE->world != NULL && SCOPE->world != caller->world)
        lk_vm_raise_cstr(VM, "Cannot retry something outside of this world");

    // Its code is going to use them this time
    lk_scope_bind(caller);

    SCOPE->next = NULL;
    SCOPE->returnto = caller;
    caller->next = lk_scope_get_start(caller);

    // The caller gets its value from the last try, and keeping one for each would fill up its stack
    SCOPE->type = LK_SCOPETYPE_RETRY;
    drop_unfinished(SCOPE, local);
    DONE;
}

// For code that can change the same things as the code around it
void lk_scope_stay_in(lk_scope_t *self, lk_scope_t *home) {
    self->limit = home->limit;
    self->promise = home->promise;
    self->origin = home->origin;
    self->is_condition = home->is_condition;
}

// From here on, this can only change what it makes itself
void lk_scope_ask(lk_scope_t *self) {
    self->limit = self->promise = self->o.made = ++LK_VM(self)->moment;
    self->is_condition = false;
}

// Decides what a call can change. Until then the scope has what its caller can
void lk_scope_enter(lk_scope_t *self, lk_scope_t *home, lk_func_t *func) {
    // A block is part of the function that it's written in, whoever calls it
    if (!CHKOPT(func->cf.opts, LK_FUNCOASSIGNED | LK_FUNCOASKING)) {
        lk_scope_stay_in(self, home);
        return;
    }

    self->origin = home->origin;

    if (self->origin == LK_ORIGIN_LIBRARY)
        self->limit = 0;

    if (self->origin != LK_ORIGIN_PROGRAM)
        return;

    if (CHKOPT(func->cf.opts, LK_FUNCOASKING)) {
        lk_scope_ask(self);

        // The list for an argument like args... was made for this call
        if (func->cf.rest != NULL) {
            struct lk_slot *rest = lk_obj_getslot(LK_OBJ(self), LK_OBJ(func->cf.rest->name));

            if (rest != NULL)
                lk_obj_get_value_from_slot(LK_OBJ(self), rest)->o.made = LK_VM(self)->moment;
        }
    }

    self->limit = self->promise;

    // Also when whoever loaded the file calls it
    if (self->limit == 0 && home->world != NULL && home->world->is_file)
        self->limit = 1;
}

// For a call that skipped it, see start_relay
void lk_scope_bind(lk_scope_t *self) {
    lk_lfunc_t *func = self->unbound;

    if (func == NULL)
        return;

    vec_t args;

    // What the code gave so far can be on top of them
    self->unbound = NULL;
    vec_copy(&args, &self->stack);
    vec_limit(&self->stack, self->argc);
    lk_func_bind_args(LK_FUNC(func), self, self->receiver);
    vec_assign(&self->stack, &args);
    vec_fin(&args);
}

bool lk_scope_is_retry(lk_obj_t *func) {
    return LK_OBJ_ISCFUNC(func) && LK_CFUNC(func)->cfunc.lk == retry_scope && LK_FUNC(func)->cf.bound == NULL;
}

// The world that asked for what's running, also if that's in a function from outside. NULL if there's none
lk_scope_t *lk_scope_find_world(lk_scope_t *self) {
    while (self != NULL && self->world == NULL)
        self = self->caller;

    return self != NULL ? self->world : NULL;
}

// Where the statement starts that's running
lk_instr_t *lk_scope_get_start(lk_scope_t *self) {
    lk_instr_t *i = self->current;

    while (i->prev != NULL && !(i->prev->opts & LK_INSTROEND))
        i = i->prev;

    return i;
}

static void return_scope(lk_obj_t *self, lk_scope_t *local) {
    if (local->argc > 1)
        lk_vm_raise_cstr(VM, "Cannot return more than one value, use a list for that");

    lk_scope_t *f = SCOPE;

    for (;; f = f->parent) {
        if (f == NULL || f->func == NULL)
            lk_vm_raise_cstr(VM, "Cannot return without a function to leave");
        if (CHKOPT(LK_FUNC(f->func)->cf.opts, LK_FUNCOASSIGNED))
            break;
    }

    assert(f != NULL);

    if (f->is_finished)
        lk_vm_raise_cstr(VM, "Cannot return from a function that has already returned");

    lk_obj_t *result = local->argc > 0 ? lk_scope_stack_peek(local) : NIL;

    if (f->result != NULL && lk_task_of(result) == NULL && !lk_func_is_match(result, f->result))
        lk_func_raise_result(f->result, f->returnto, result);

    // That was about the function, and a block that this leaves has nothing to do with it
    SCOPE->result = NULL;
    lk_scope_t *owner = f;

    f = f->returnto;

    // The start of a value or of do { ... } has nothing to go back to, and going on from there would run
    // the rest of the program inside of it
    for (lk_scope_t *i = SCOPE; i != f; i = i->returnto) {
        // What a call that was started returns to has no code
        if (i != NULL && i->returnto == NULL && i->first == NULL && i->type == LK_SCOPETYPE_RETURN)
            lk_vm_raise_cstr(VM, "Cannot return from a function in a call that it started with ~");

        if (i == NULL || i->type == LK_SCOPETYPE_DO || i->type == LK_SCOPETYPE_FIELD)
            lk_vm_raise_cstr(VM, "Cannot return from inside of a value in a record or a do block");
    }

    // It still has to wait for what it started, so it ends by itself
    if (owner->has_started && owner != SCOPE) {
        lk_obj_t *v = local->argc > 0 ? lk_scope_stack_peek(local) : NIL;

        SCOPE->next = NULL;
        SCOPE->returnto = owner;
        SCOPE->type = LK_SCOPETYPE_RETRY;
        drop_unfinished(SCOPE, local);
        owner->next = NULL;

        if (VEC_ISINIT(&owner->stack))
            vec_clear(&owner->stack);

        lk_scope_stack_push(owner, v);
        DONE;
    }

    SCOPE->next = NULL;
    SCOPE->returnto = f;
    drop_unfinished(SCOPE, local);

    lk_scope_stack_push(SCOPE, result);

    DONE;
}

// Only _forward calls this, so the mistake is in whoever called that
static void check_known_str_bool(lk_obj_t *self, lk_scope_t *local) {
    if (ARG(1) == VM->t_true)
        DONE;

    lk_scope_t *frame = local->caller->caller;

    if (frame != NULL && frame->current != NULL)
        VM->currinstr = frame->current;

    lk_vm_raise_cstr(VM, "Unknown word %s", LK_STRING(ARG(0)));
}

// Others can't ask for these with a dot, since they would show where a scope came from. Neither can whoever gets one as
// @SCOPE, since that would be about their own scope
static void check_bare(lk_scope_t *local, const char *name) {
    lk_instr_t *at = local->caller != NULL ? local->caller->current : NULL;

    if (!local->is_bare || at == NULL || at->type != LK_INSTRTYPE_SCOPEMSG || vec_str_cmp_cstr(VEC(at->v), name) != 0)
        lk_vm_raise_cstr(LK_VM(local), "Cannot find slot named %s", lk_str_new_from_cstr(LK_VM(local), name));
}

static void SCOPE_scope(lk_obj_t *self, lk_scope_t *local) {
    check_bare(local, "SCOPE");
    RETURN(self);
}

static void SELF_scope(lk_obj_t *self, lk_scope_t *local) {
    check_bare(local, "SELF");
    RETURN(LK_SCOPE(self)->self != NULL ? LK_OBJ(LK_SCOPE(self)->self) : NIL);
}

bool lk_scope_is_return(lk_obj_t *func) {
    return LK_OBJ_ISCFUNC(func) && LK_CFUNC(func)->cfunc.lk == return_scope && LK_FUNC(func)->cf.bound == NULL;
}

bool lk_scope_is_self(lk_obj_t *func) {
    return LK_OBJ_ISCFUNC(func) && LK_CFUNC(func)->cfunc.lk == SELF_scope && LK_FUNC(func)->cf.bound == NULL;
}

static bool is_word(lk_vm_t *vm, const void *name) {
    lk_str_t *hidden[] = {vm->str_type, vm->str_lktype, vm->str_rescue};

    for (size_t i = 0; i < sizeof(hidden) / sizeof(hidden[0]); i++) {
        if (VEC_EQ(VEC(name), VEC(hidden[i])))
            return false;
    }

    return true;
}

// Same as add_words for the world of a file, but also takes what the words come from, like the Core in Core.with { ...
// }. These aren't frozen, since whoever made them still wants to use them. Leaves out what's in the other scope, which
// comes later, and what's Nil in there
static void add_file_words(lk_scope_t *world, lk_obj_t *words, lk_scope_t *except) {
    lk_vm_t *vm = LK_VM(world);
    lk_obj_t *parent = lk_obj_parent(words);

    if (words == vm->t_scope || words == vm->t_obj)
        return;

    if (parent != NULL)
        add_file_words(world, parent, except);

    if (words->o.slots == NULL)
        return;

    LK_SLOTS_EACH(words->o.slots, name, slot, {
        if (!is_word(vm, name) || (except != NULL && lk_obj_getslot(LK_OBJ(except), name) != NULL))
            continue;

        lk_obj_t *v = lk_obj_get_value_from_slot(words, slot);

        if (except == NULL && v == vm->t_nil && words != LK_OBJ(vm->core))
            continue;

        *lk_slots_set(world->o.slots, vm, name) = *slot;
        lk_obj_add_ref(LK_OBJ(world), v);
        lk_obj_freeze(name);
    });
}

// Copies the words instead of pointing to where they came from, so there's nothing to follow back
static void add_words(lk_scope_t *world, lk_obj_t *words) {
    lk_vm_t *vm = LK_VM(world);

    if (words->o.slots == NULL)
        return;

    LK_SLOTS_EACH(words->o.slots, name, slot, {
        if (!is_word(vm, name))
            continue;

        lk_obj_t *v = lk_obj_get_value_from_slot(words, slot);
        *lk_slots_set(world->o.slots, vm, name) = *slot;
        lk_obj_add_ref(LK_OBJ(world), v);

        // Worlds share these, so none of them can leave something on them for the others
        lk_obj_freeze(name);

        if (LK_OBJ_ISFUNC(v))
            lk_func_freeze(LK_FUNC(v));

        else if (LK_OBJ_ISDECLARED(v))
            lk_record_close(v);

        else if (LK_OBJ_ISLIMIT(v))
            lk_obj_freeze(v);
    });
}

static void sealed_scope_scope(lk_obj_t *self, lk_scope_t *local) {
    lk_scope_t *world = lk_scope_new_world(VM);

    add_words(world, ARG(0));
    RETURN(world);
}

static void sealed_scope_scope_scope(lk_obj_t *self, lk_scope_t *local) {
    lk_scope_t *world = lk_scope_new_world(VM);

    // Words replace basics with the same name
    add_words(world, ARG(1));
    add_words(world, ARG(0));
    RETURN(world);
}

// What a file can use: the basics, and words that are added to them or replace them. A word that's Nil is taken away
static void for_file_scope_obj_scope(lk_obj_t *self, lk_scope_t *local) {
    lk_scope_t *world = lk_scope_new_file_world(VM);

    add_file_words(world, ARG(0), LK_SCOPE(ARG(1)));
    add_file_words(world, ARG(1), NULL);
    RETURN(world);
}

static void load_scope_str_scope(lk_obj_t *self, lk_scope_t *local) {
    if (!LK_SCOPE(ARG(1))->is_file)
        lk_vm_raise_cstr(VM, "Only what _for_file made can be around a file");

    RETURN(lk_vm_eval_file_in(VM, vec_str_tocstr(VEC(ARG(0))), LK_SCOPE(ARG(1))));
}

void lk_scope_lib_init(lk_vm_t *vm) {
    lk_obj_t *scope = vm->t_scope, *obj = vm->t_obj, *str = vm->t_str, *err = vm->t_err, *f = vm->t_func;
    lk_obj_t *core = LK_OBJ(vm->core), *global = LK_OBJ(vm->global);

    // Every scope has these, even in a sealed world
    lk_global_set("Scope", scope);
    lk_obj_set_cfunc_lk(scope, "=", DassignB_scope_str_obj, str, obj, NULL);
    lk_func_set_basic(scope, "=", LK_BASIC_ASSIGN, false);
    lk_obj_set_cfunc_lk(scope, "sealed", sealed_scope_scope, scope, NULL);
    lk_obj_set_cfunc_lk(scope, "sealed", sealed_scope_scope_scope, scope, scope, NULL);
    lk_obj_set_cfunc_lk(global, "_for_file", for_file_scope_obj_scope, obj, scope, NULL);
    lk_obj_set_cfunc_lk(global, "_load", load_scope_str_scope, str, scope, NULL);
    lk_obj_set_cfunc_lk(scope, "SCOPE", SCOPE_scope, NULL);
    lk_obj_set_cfunc_lk(scope, "SELF", SELF_scope, NULL);

    // These only reach the code that uses them
    lk_global_set("Core", core);
    lk_obj_set_cfunc_lk(core, "leave", leave_scope, NULL);
    lk_obj_set_cfunc_lk(core, "raise", raise_scope_err, err, NULL);
    lk_obj_set_cfunc_lk(core, "raise", raise_scope_str, str, NULL);
    lk_obj_set_cfunc_lk(core, "redo", redo_scope, NULL);
    lk_obj_set_cfunc_lk(core, "rescue", rescue_scope_f, f, NULL);
    lk_obj_set_cfunc_lk(core, "retry", retry_scope, NULL);
    lk_obj_set_cfunc_lk(core, "return", return_scope, (lk_obj_t *)-1);

    // These reach outside of the program
    lk_obj_set_cfunc_lk(global, "include", include_scope_str, str, NULL);
    lk_obj_set_cfunc_lk(global, "include", include_scope_str_str, str, str, NULL);
    lk_obj_set_cfunc_lk(global, "RESOURCE", RESOURCE_scope, NULL);
    lk_obj_set_cfunc_lk(global, "_check_known", check_known_str_bool, str, vm->t_bool, NULL);
}

static lk_scope_t *new_world(lk_vm_t *vm) {
    lk_scope_t *self = LK_SCOPE(lk_obj_alloc(vm->t_scope));

    self->o.slots = lk_slots_alloc(vm);
    self->type = LK_SCOPETYPE_RETURN;
    self->scope = self->world = self;
    self->receiver = LK_OBJ(self);
    return self;
}

// Nothing is around it, so code inside can only use what's added to it
lk_scope_t *lk_scope_new_world(lk_vm_t *vm) {
    lk_vm_freeze_types(vm);
    return new_world(vm);
}

// Doesn't freeze the types, since a program that uses other files can still extend them. Only the files can't
lk_scope_t *lk_scope_new_file_world(lk_vm_t *vm) {
    lk_vm_mark_library(vm);
    lk_scope_t *self = new_world(vm);

    self->is_file = true;
    return self;
}

static void clear_last_read(lk_scope_t *self) {
    self->last_read.owner = self->last_read.key = self->last_read.value = NULL;
    self->last_read.update = NULL;
    self->last_read.is_call = self->last_read.is_item = false;
}

// create a new scope based on the current one set in vm
lk_scope_t *lk_scope_new(lk_vm_t *vm) {
    lk_scope_t *parent = vm->currscope;
    lk_scope_t *self;

    if ((parent->child == NULL || parent->child->o.mark.isref) && vm->spare != NULL &&
        vm->spare->o.view == parent->o.view) {
        parent->child = vm->spare;
        vm->spare = NULL;
    }

    // optimization to reduce the num of scopes created
    if (parent->child != NULL && parent->child->o.mark.isref == 0) {
        vm->stat.recycledscopes++;
        self = parent->child;
        self->parent = parent;
        vec_clear(&self->stack);
        clear_last_read(self);
        self->o.mark.id = 0;
        self->o.made = vm->moment;

        if (self->o.slots != NULL) {
            lk_slots_clear(self->o.slots, vm);
        }

    } else {
        self = parent->child = LK_SCOPE(lk_obj_alloc(LK_OBJ(parent)));
        self->parent = parent;
    }

    // init scope struct
    if (++vm->stat.totalscopes == vm->call_limit)
        lk_gc_ask(vm->gc);

    vm->currscope = self;
    self->type = LK_SCOPETYPE_RETURN;
    self->scope = self;
    self->world = parent->world;
    self->receiver = LK_OBJ(self);
    self->has_words = false;
    self->unbound = NULL;
    self->result = NULL;
    lk_scope_stay_in(self, parent);

    // Until it's a call, this is only for arguments
    self->func = NULL;
    self->current = NULL;
    self->asked = NULL;
    self->argc = 0;
    self->has_started = self->is_rescue = self->is_rescued = false;
    self->do_depth = parent != NULL ? parent->do_depth : 0;
    self->self = parent != NULL ? parent->self : NULL;
    self->caller = self->returnto = parent;
    return self;
}

// A function can outlive the call that it was made in, and only needs the variables of that. Without this, it
// would also keep whoever made the call, whoever called them, and everything in there
void lk_scope_finish(lk_scope_t *self) {
    // Nothing kept this one, so the next call uses it again
    if (!self->o.mark.isref)
        return;

    lk_scope_t *returnto = self->returnto;
    lk_vm_t *vm = VM;

    // What it made its own calls with is still good, also if this one has to stay
    if (vm->spare == NULL && self->child != NULL && !self->child->o.mark.isref)
        vm->spare = self->child;

    self->is_finished = true;
    self->caller = self->returnto = self->child = NULL;
    clear_last_read(self);

    // A call by name alone was made on the scope of whoever made it
    if (self->is_bare)
        self->receiver = LK_OBJ(self);

    // Without anyone to return to, C is still going to take the result from here
    if (returnto != NULL && VEC_ISINIT(&self->stack))
        vec_clear(&self->stack);
}

// A scope with _on_assign gets the name and the value when one of its variables is assigned by name alone, and
// for names that aren't defined anywhere. Returns NULL if there's none for this name.
// The same goes for _on_define and x : Number, but for every name
lk_obj_t *lk_scope_find_hook(lk_scope_t *self, lk_scope_t *args, lk_str_t *hook) {
    lk_vm_t *vm = LK_VM(self);
    lk_obj_t *name = LK_OBJ(hook), *owner = NULL;

    if (hook == vm->str_ondefine || lk_obj_find_slot(LK_OBJ(self), vec_ptr_get(&args->stack, 0), true, &owner) == NULL)
        lk_obj_find_slot(LK_OBJ(self), name, true, &owner);

    struct lk_slot *slot = owner != NULL && LK_OBJ_ISSCOPE(owner) ? lk_obj_getslot(owner, name) : NULL;

    if (slot == NULL)
        return NULL;

    // What it assigns itself would never end
    for (lk_scope_t *s = self; s != NULL && LK_OBJ(s) != owner; s = s->parent) {
        if (s->func != NULL && s->func == lk_obj_get_value_from_slot(owner, slot))
            return NULL;
    }

    return owner;
}

// For p(0) += 1, when at of p isn't the one of a list or a map. The arguments are kept to call set! with them
// The name is NULL if a function was called that didn't come from a slot
void lk_scope_keep_last_call(lk_scope_t *self, lk_obj_t *owner, lk_str_t *name, lk_scope_t *args) {
    if (name == NULL || !VEC_ISINIT(&args->stack) || VEC_COUNT(&args->stack) == 0 ||
        vec_str_cmp_cstr(VEC(name), "at") != 0) {
        // Not the one from the last time that this ran
        if (self->last_read.update != NULL)
            clear_last_read(self);

        return;
    }

    lk_obj_t *key = LK_OBJ(lk_list_new(LK_VM(self)));

    VEC_EACH_PTR(&args->stack, i, v, vec_ptr_push(VEC(key), lk_obj_add_ref(key, v)));
    self->last_read.owner = lk_obj_add_ref(LK_OBJ(self), owner);
    self->last_read.key = lk_obj_add_ref(LK_OBJ(self), key);
    self->last_read.update = self->next;
    self->last_read.is_call = true;
    self->last_read.is_item = false;
}

bool lk_scope_is_reserved(lk_str_t *name) {
    return vec_str_get(VEC(name), 0) == 'S' &&
           (vec_str_cmp_cstr(VEC(name), "SCOPE") == 0 || vec_str_cmp_cstr(VEC(name), "SELF") == 0);
}

// Whether something else is there now than what was read. The same number again does no harm
static bool is_changed(lk_scope_t *self, lk_obj_t *now) {
    lk_vm_t *vm = LK_VM(self);
    lk_obj_t *before = lk_task_get_value(self->last_read.value);

    now = lk_task_get_value(now);
    return now != before &&
           !(LK_OBJ_ISTYPE(now, vm->t_num) && LK_OBJ_ISTYPE(before, vm->t_num) && CNUMBER(now) == CNUMBER(before));
}

// For the value that += read. Returns false if that didn't come straight from a slot, list or map, like in 1 += 2
bool lk_scope_replace_last_read(lk_scope_t *self, lk_obj_t *new) {
    lk_vm_t *vm = LK_VM(self);
    lk_obj_t *owner = self->last_read.owner, *key = self->last_read.key;

    // Something else can come after it, like 5 += 1
    if (self->last_read.update == NULL || self->current == NULL || self->current->prev != self->last_read.update)
        return false;

    bool is_raced = vm->switches != self->last_read.switches && self->last_read.value != NULL;

    if (self->last_read.is_call) {
        clear_last_read(self);

        if (!lk_vm_call_set(vm, owner, LK_LIST(key), new))
            lk_vm_raise_cstr(vm,
                             lk_obj_get_value_by_cstr(owner, "set!") == NULL ? "Cannot find slot named set!"
                                                                             : "No case of set! takes these arguments");

        return true;
    }

    // Evaluating the arguments may have moved or changed what was read, or taken items out of the list
    if (self->last_read.is_item && LK_OBJ_ISTYPE(owner, vm->t_list)) {
        if (vec_ptr_get(VEC(owner), CSIZE(key)) == NULL)
            lk_vm_raise_cstr(vm, "Cannot change an item that isn't there anymore");

        if (is_raced && is_changed(self, vec_ptr_get(VEC(owner), CSIZE(key))))
            lk_vm_raise_cstr(vm, "The item changed while this waited");

        lk_obj_check_change(owner);
        lk_list_check_item(owner, new);
        vec_ptr_set(VEC(owner), CSIZE(key), lk_obj_add_ref(owner, new));
        return true;
    }

    if (self->last_read.is_item) {
        lk_obj_check_change(owner);
        lk_map_check_item(LK_MAP(owner), new);
        lk_map_set(LK_MAP(owner), key, new);
        return true;
    }

    struct lk_slot *slot = lk_obj_getslot(owner, key);

    if (slot == NULL)
        return false;

    if (is_raced && is_changed(self, lk_obj_get_value_from_slot(owner, slot)))
        lk_vm_raise_cstr(vm, "%s changed while this waited", key);

    if (lk_obj_is_frozen(owner))
        lk_vm_raise_cstr(vm, "Cannot change %s, which is frozen", key);

    // Constants can only gain overloads
    if (LK_SLOT_CHECKOPTION(slot, LK_SLOTOPTION_READONLY) && !LK_OBJ_ISFUNC(new))
        lk_vm_raise_cstr(vm, "Cannot assign to readonly slot %s", key);

    lk_obj_check_reach(owner, LK_STRING(key));

    lk_obj_set_value_on_slot(owner, slot, new);
    return true;
}

lk_list_t *lk_scope_stack_to_list(lk_scope_t *self) {
    lk_list_t *stack = lk_list_new(LK_VM(self));

    if (VEC_ISINIT(&self->stack))
        vec_assign(VEC(stack), &self->stack);
    return stack;
}
