#include "lib.h"
#define MIRROR (LK_MIRROR(self))

// ext map - types
static LK_OBJ_DEFMARKFUNC(mark_mirror) {
    mark(LK_OBJ(MIRROR->scope));
    mark(LK_OBJ(MIRROR->frame));
    mark(LK_OBJ(MIRROR->world));
}

void lk_mirror_type_init(lk_vm_t *vm) {
    vm->t_mirror = lk_obj_alloc_type(vm->t_obj, sizeof(lk_mirror_t));
    lk_obj_set_mark_func(vm->t_mirror, mark_mirror);
}

// new
lk_mirror_t *lk_mirror_new(lk_vm_t *vm, lk_scope_t *frame, lk_scope_t *world) {
    lk_mirror_t *self = LK_MIRROR(lk_obj_alloc(vm->t_mirror));

    // Global is the only scope that doesn't point to itself
    self->scope = frame->scope != NULL ? frame->scope : frame;
    self->frame = frame;
    lk_scope_bind(frame);
    self->world = world;

    // Also keeps both from being recycled
    lk_obj_add_ref(LK_OBJ(self), LK_OBJ(self->scope));
    lk_obj_add_ref(LK_OBJ(self), LK_OBJ(self->frame));

    if (world != NULL)
        lk_obj_add_ref(LK_OBJ(self), LK_OBJ(world));

    return self;
}

// ext map - funcs
static lk_mirror_t *check_mirror(lk_obj_t *self) {
    if (MIRROR->scope == NULL)
        lk_vm_raise_cstr(VM, "Mirror has nothing to show without a scope, like in Mirror.of(SCOPE)");

    return MIRROR;
}

// A program can hold a scope from the outside, like one that a word returned. It can use the variables,
// but not follow the scope to where it came from
static bool is_visible(lk_mirror_t *self, lk_scope_t *scope) {
    return self->world == NULL || self->world == scope->world;
}

static void check_visible(lk_mirror_t *self, lk_scope_t *scope) {
    if (!is_visible(self, scope))
        lk_vm_raise_cstr(LK_VM(self), "Cannot change how a scope outside of this world works");
}

static lk_obj_t *mirror_or_nil(lk_mirror_t *self, lk_scope_t *frame) {
    lk_vm_t *vm = LK_VM(self);

    if (frame == NULL || !is_visible(self, self->frame) || !is_visible(self, frame))
        return vm->t_nil;

    return LK_OBJ(lk_mirror_new(vm, frame, self->world));
}

// Finds which world is asking. Functions on Mirror and Madi ask for whoever called them
static lk_scope_t *get_asking_world(lk_scope_t *local) {
    lk_vm_t *vm = LK_VM(local);
    lk_scope_t *frame = local->caller;

    while (frame->world == NULL && frame->caller != NULL && frame->self != NULL &&
           (LK_OBJ_ISTYPE(frame->self, vm->t_mirror) || LK_OBJ_ISTYPE(frame->self, vm->t_link)))
        frame = frame->caller;

    return frame->world;
}

static void of_mirror_scope(lk_obj_t *self, lk_scope_t *local) {
    RETURN(lk_mirror_new(VM, LK_SCOPE(ARG(0)), get_asking_world(local)));
}

// Variables
static void get_mirror_str(lk_obj_t *self, lk_scope_t *local) {
    lk_obj_t *scope = LK_OBJ(check_mirror(self)->scope);
    struct lk_slot *slot = lk_obj_getslot(scope, ARG(0));

    RETURN(slot != NULL ? lk_obj_get_value_from_slot(scope, slot) : NIL);
}

static void names_mirror(lk_obj_t *self, lk_scope_t *local) {
    lk_slots_t *slots = check_mirror(self)->scope->o.slots;
    lk_list_t *names = lk_list_new(VM);

    if (slots != NULL)
        LK_SLOTS_EACH(slots, name, slot, vec_ptr_push(VEC(names), lk_obj_clone(name)));

    RETURN(names);
}

static void set_mirror_str_obj(lk_obj_t *self, lk_scope_t *local) {
    lk_obj_t *scope = LK_OBJ(check_mirror(self)->scope);

    RETURN(lk_obj_assign(scope, lk_obj_getslot(scope, ARG(0)), LK_STRING(ARG(0)), ARG(1)));
}

// Like :=, for a name that's only known while the program runs
static void define_mirror_str_obj(lk_obj_t *self, lk_scope_t *local) {
    lk_obj_t *scope = LK_OBJ(check_mirror(self)->scope), *k = lk_obj_clone(ARG(0)), *v = ARG(1);

    if (lk_scope_is_reserved(LK_STRING(k)))
        lk_vm_raise_cstr(VM, "Cannot define %s, which is reserved", k);

    if (lk_obj_getslot(scope, k) != NULL)
        lk_vm_raise_cstr(VM, "Cannot redefine %s", k);

    struct lk_slot *slot = lk_obj_setslot(scope, k, VM->t_obj, v);

    if (LK_OBJ_ISFUNC(v)) {
        LK_SLOT_SETOPTION(slot, LK_SLOTOPTION_AUTOSEND);
        SETOPT(LK_FUNC(v)->cf.opts, LK_FUNCOASSIGNED);
    }

    RETURN(v);
}

// Has definitions in this scope use the values in the map instead of their own
static void give_mirror_map(lk_obj_t *self, lk_scope_t *local) {
    lk_scope_t *scope = check_mirror(self)->scope;

    check_visible(MIRROR, scope);
    lk_obj_check_change(LK_OBJ(scope));
    scope->given = LK_MAP(lk_obj_add_ref(LK_OBJ(scope), ARG(0)));
    RETURN(self);
}

static lk_slots_t *get_slots(lk_scope_t *scope) {
    if (scope->o.slots == NULL) {
        scope->o.slots = lk_slots_alloc(LK_VM(scope));
        scope->o.slots->is_frozen = lk_obj_is_frozen(LK_OBJ(scope));
    }

    return scope->o.slots;
}

static lk_scope_t *check_other(lk_obj_t *self, lk_obj_t *other) {
    lk_scope_t *scope = LK_SCOPE(other);

    check_visible(MIRROR, check_mirror(self)->scope);
    check_visible(MIRROR, scope);
    lk_obj_check_change(LK_OBJ(MIRROR->scope));
    lk_obj_check_change(other);
    return scope;
}

// Its variables are at least as old as the ones that it got
static void keep_older(lk_scope_t *self, lk_scope_t *other) {
    if (other->o.made < self->o.made)
        self->o.made = other->o.made;
}

// Has this scope use the variables of the other one from here on. What was in it is gone
static void share_mirror_scope(lk_obj_t *self, lk_scope_t *local) {
    lk_slots_t *shared = lk_slots_retain(get_slots(check_other(self, ARG(0))));

    VM->lookup_version++;

    if (MIRROR->scope->o.slots != NULL)
        lk_slots_free(MIRROR->scope->o.slots);

    MIRROR->scope->o.slots = shared;
    keep_older(MIRROR->scope, LK_SCOPE(ARG(0)));
    RETURN(self);
}

// The scopes stay who they are, also for everything that shares their variables
static void swap_mirror_scope(lk_obj_t *self, lk_scope_t *local) {
    lk_slots_t *other = get_slots(check_other(self, ARG(0)));

    VM->lookup_version++;
    lk_slots_swap(get_slots(MIRROR->scope), other);
    keep_older(MIRROR->scope, LK_SCOPE(ARG(0)));
    keep_older(LK_SCOPE(ARG(0)), MIRROR->scope);
    RETURN(self);
}

// Like =, but also for a constant
static void put_mirror_str_obj(lk_obj_t *self, lk_scope_t *local) {
    lk_obj_t *scope = LK_OBJ(check_mirror(self)->scope);
    struct lk_slot *slot = lk_obj_getslot(scope, ARG(0));

    check_visible(MIRROR, MIRROR->scope);

    if (slot == NULL)
        lk_vm_raise_cstr(VM, "Cannot find slot named %s", ARG(0));

    lk_obj_check_change(scope);
    lk_obj_set_value_on_slot(scope, slot, ARG(1));
    RETURN(ARG(1));
}

// The scope that a function was made in, or Nil
static void home_mirror_f(lk_obj_t *self, lk_scope_t *local) {
    lk_scope_t *scope = LK_OBJ_ISLFUNC(ARG(0)) ? LK_LFUNC(ARG(0))->scope : NULL;

    (void)self;
    RETURN(scope != NULL && get_asking_world(local) == NULL ? LK_OBJ(scope) : NIL);
}

// The object that a function from rex@bark remembers, or Nil
static void bound_mirror_f(lk_obj_t *self, lk_scope_t *local) {
    lk_obj_t *bound = LK_FUNC(ARG(0))->cf.bound;

    (void)self;
    RETURN(bound != NULL && get_asking_world(local) == NULL ? bound : NIL);
}

// The scope itself, which only the host can have
static void scope_mirror(lk_obj_t *self, lk_scope_t *local) {
    lk_scope_t *scope = check_mirror(self)->scope;
    RETURN(MIRROR->world == NULL && get_asking_world(local) == NULL ? LK_OBJ(scope) : NIL);
}

// Where the code of a function starts, which tells it from the others in the same program
static void place_mirror_f(lk_obj_t *self, lk_scope_t *local) {
    lk_instr_t *first = LK_OBJ_ISLFUNC(ARG(0)) ? LK_LFUNC(ARG(0))->first : NULL;
    lk_list_t *place = lk_list_new(VM);

    if (first != NULL) {
        vec_ptr_push(VEC(place), LK_OBJ(lk_num_new_from_int(VM, first->line)));
        vec_ptr_push(VEC(place), LK_OBJ(lk_num_new_from_int(VM, first->column)));
    }

    RETURN(place);
}

static void shares_mirror_scope(lk_obj_t *self, lk_scope_t *local) {
    lk_slots_t *slots = check_mirror(self)->scope->o.slots;
    RETURN(LK_OBJ(MIRROR->scope) == ARG(0) || (slots != NULL && slots == ARG(0)->o.slots) ? TRUE : FALSE);
}

// Where names are looked up next
static void parent_mirror(lk_obj_t *self, lk_scope_t *local) {
    RETURN(mirror_or_nil(MIRROR, check_mirror(self)->scope->parent));
}

static void set_parent(lk_obj_t *self, lk_scope_t *parent) {
    lk_scope_t *scope = check_mirror(self)->scope;

    lk_obj_check_change(LK_OBJ(scope));
    check_visible(MIRROR, scope);

    if (parent != NULL)
        check_visible(MIRROR, parent);

    for (lk_scope_t *s = parent; s != NULL; s = s->parent) {
        if (s == scope)
            lk_vm_raise_cstr(VM, "Cannot make a scope its own ancestor");
    }

    if (parent != NULL)
        lk_obj_add_ref(LK_OBJ(scope), LK_OBJ(parent));

    scope->parent = parent;
}

// Runs for 'mirror.parent = scope', since that's the only part of a mirror that can be assigned
static void assign_mirror_str_obj(lk_obj_t *self, lk_scope_t *local) {
    lk_obj_t *parent = ARG(1);

    if (vec_str_cmp_cstr(VEC(ARG(0)), "parent") != 0)
        lk_vm_raise_cstr(VM, "Cannot assign to %s on a mirror", LK_STRING(ARG(0)));

    if (LK_OBJ_ISTYPE(parent, VM->t_mirror))
        set_parent(self, check_mirror(parent)->scope);

    else if (LK_OBJ_ISSCOPE(parent))
        set_parent(self, LK_SCOPE(parent));

    else if (parent == NIL)
        set_parent(self, NULL);

    else
        lk_vm_raise_cstr(VM, "Only a scope can be a parent");

    RETURN(parent);
}

// Freezing is permanent and only covers the scope itself, not the values in it
static void freeze_mirror(lk_obj_t *self, lk_scope_t *local) {
    check_visible(check_mirror(self), MIRROR->scope);
    lk_obj_check_reach(LK_OBJ(MIRROR->scope), NULL);
    lk_obj_freeze(LK_OBJ(MIRROR->scope));
    RETURN(self);
}

static void is_frozen_mirror(lk_obj_t *self, lk_scope_t *local) {
    RETURN(lk_obj_is_frozen(LK_OBJ(check_mirror(self)->scope)) ? TRUE : FALSE);
}

// The call in progress
static void args_mirror(lk_obj_t *self, lk_scope_t *local) {
    lk_scope_t *frame = check_mirror(self)->frame;
    lk_list_t *args = lk_list_new(VM);

    if (is_visible(MIRROR, frame) && VEC_ISINIT(&frame->stack)) {
        vec_assign(VEC(args), &frame->stack);
        vec_limit(VEC(args), frame->argc);
    }

    RETURN(args);
}

static void caller_mirror(lk_obj_t *self, lk_scope_t *local) {
    RETURN(mirror_or_nil(MIRROR, check_mirror(self)->frame->caller));
}

static void function_mirror(lk_obj_t *self, lk_scope_t *local) {
    lk_obj_t *func = check_mirror(self)->frame->func;
    RETURN(func != NULL && is_visible(MIRROR, MIRROR->frame) ? func : NIL);
}

static void receiver_mirror(lk_obj_t *self, lk_scope_t *local) {
    lk_obj_t *receiver = check_mirror(self)->frame->receiver;
    RETURN(receiver != NULL && is_visible(MIRROR, MIRROR->frame) ? receiver : NIL);
}

// Where the code is
static lk_instr_t *get_current(lk_obj_t *self) {
    lk_scope_t *frame = check_mirror(self)->frame;
    return is_visible(MIRROR, frame) ? frame->current : NULL;
}

static void file_mirror(lk_obj_t *self, lk_scope_t *local) {
    lk_instr_t *current = get_current(self);
    RETURN(current != NULL && current->rsrc != NULL ? lk_obj_clone(LK_OBJ(current->rsrc)) : NIL);
}

static void line_mirror(lk_obj_t *self, lk_scope_t *local) {
    lk_instr_t *current = get_current(self);
    RETURN(current != NULL ? LK_OBJ(lk_num_new_from_int(VM, current->line)) : NIL);
}

static void message_mirror(lk_obj_t *self, lk_scope_t *local) {
    lk_instr_t *current = get_current(self);
    lk_obj_t *message = current != NULL ? LK_OBJ(lk_instr_message(LK_OBJ(current))) : NIL;

    // The code still needs its own
    RETURN(message != NIL ? lk_obj_clone(message) : NIL);
}

// Shows the error where the code in that scope is, for a mistake that was made there and only found later
static void raise_mirror_str(lk_obj_t *self, lk_scope_t *local) {
    lk_instr_t *current = get_current(self);

    if (current != NULL)
        VM->currinstr = current;

    lk_vm_raise_cstr(VM, "%s", ARG(0));
}

// Functions
static lk_func_t *move_func(lk_func_t *func, lk_scope_t *scope, bool is_in_front) {
    lk_vm_t *vm = LK_VM(func);

    if (LK_OBJ_ISGFUNC(LK_OBJ(func))) {
        lk_gfunc_t *result = LK_GFUNC(lk_obj_clone(LK_OBJ(func)));

        VEC_EACH_PTR(
            result->funcs,
            i,
            f,
            vec_ptr_set(result->funcs, i, lk_obj_add_ref(LK_OBJ(result), LK_OBJ(move_func(f, scope, is_in_front)))));
        return LK_FUNC(result);
    }

    lk_lfunc_t *result = LK_LFUNC(lk_obj_clone(LK_OBJ(lk_func_check_link(LK_OBJ(func)))));

    if (is_in_front) {
        lk_scope_t *home = result->scope;
        lk_scope_t *front = LK_SCOPE(lk_obj_alloc(LK_OBJ(vm->t_scope)));

        // Share the variables instead of changing the parent, so the words keep looking where they did
        front->o.slots = lk_slots_retain(get_slots(scope));
        front->type = LK_SCOPETYPE_RETURN;
        front->scope = front;
        front->receiver = LK_OBJ(front);
        front->parent = home;
        front->world = home->world;
        front->o.made = scope->o.made;
        lk_scope_stay_in(front, home);

        // So that return leaves the function that the code was written in
        front->self = home->self;
        front->func = home->func;
        front->returnto = home->returnto;
        front->result = home->result;
        front->is_finished = home->is_finished;
        scope = front;
    }

    result->scope = LK_SCOPE(lk_obj_add_ref(LK_OBJ(result), LK_OBJ(scope)));
    return LK_FUNC(result);
}

// Otherwise a program could give its own names to a function from the outside, and see what that does with them
static void check_function(lk_func_t *func, lk_scope_t *world, bool is_in_front) {
    if (world == NULL)
        return;

    if (LK_OBJ_ISGFUNC(LK_OBJ(func))) {
        VEC_EACH_PTR(LK_GFUNC(func)->funcs, i, f, check_function(f, world, is_in_front));
        return;
    }

    lk_scope_t *home = LK_OBJ_ISLFUNC(LK_OBJ(func)) ? LK_LFUNC(func)->scope : NULL;

    // Parsed code isn't in any scope yet, so it's in an empty world of its own
    if (home != NULL && home->world != world && (is_in_front || home->world == NULL || home->world != home))
        lk_vm_raise_cstr(LK_VM(func),
                         world->is_file ? "Mirror cannot move a function from outside of this file. For that, load the "
                                          "file with include instead of require, or use Language"
                                        : "Cannot move a function from outside of this world");
}

static void move_in_mirror_f_scope(lk_obj_t *self, lk_scope_t *local) {
    (void)self;
    lk_scope_t *world = get_asking_world(local);

    check_function(LK_FUNC(ARG(0)), world, false);

    if (world != NULL && LK_SCOPE(ARG(1))->world != world)
        lk_vm_raise_cstr(VM, "Cannot move a function outside of this world");

    RETURN(move_func(LK_FUNC(ARG(0)), LK_SCOPE(ARG(1)), false));
}

static void move_with_mirror_f_scope(lk_obj_t *self, lk_scope_t *local) {
    (void)self;
    check_function(LK_FUNC(ARG(0)), get_asking_world(local), true);
    RETURN(move_func(LK_FUNC(ARG(0)), LK_SCOPE(ARG(1)), true));
}

// The code of a function on its own, which runs without its arguments
// For code from before a ? at the end of a name meant that it's True or False
static void loosen_mirror(lk_obj_t *self, lk_scope_t *local) {
    lk_scope_t *scope = check_mirror(self)->scope;

    check_visible(MIRROR, scope);

    if (scope->world != scope)
        lk_vm_raise_cstr(VM, "Only a sealed world can have names that mean something else");

    scope->is_loose = true;
    RETURN(self);
}

// For code from before lists and maps remembered the type of the variable or field that they're in
static void loosen_types_mirror(lk_obj_t *self, lk_scope_t *local) {
    lk_scope_t *scope = check_mirror(self)->scope;

    check_visible(MIRROR, scope);

    if (scope->world != scope)
        lk_vm_raise_cstr(VM, "Only a sealed world can have lists that forget their type");

    scope->has_loose_types = VM->has_loose_types = true;
    RETURN(self);
}

static void body_mirror_f(lk_obj_t *self, lk_scope_t *local) {
    lk_lfunc_t *func = lk_func_check_link(ARG(0));

    (void)self;
    check_function(LK_FUNC(func), get_asking_world(local), false);

    lk_lfunc_t *result = lk_lfunc_new(VM, func->scope, func->first);

    lk_obj_add_ref(LK_OBJ(result), LK_OBJ(func->scope));
    RETURN(result);
}

void lk_mirror_lib_init(lk_vm_t *vm) {
    lk_obj_t *mirror = vm->t_mirror, *scope = vm->t_scope, *str = vm->t_str, *obj = vm->t_obj, *f = vm->t_func;

    lk_global_set("Mirror", mirror);
    lk_obj_set_cfunc_lk(mirror, "of", of_mirror_scope, scope, NULL);
    lk_obj_set_cfunc_lk(mirror, "=", assign_mirror_str_obj, str, obj, NULL);
    lk_obj_set_cfunc_lk(mirror, "args", args_mirror, NULL);
    lk_obj_set_cfunc_lk(mirror, "body", body_mirror_f, f, NULL);
    lk_obj_set_cfunc_lk(mirror, "bound", bound_mirror_f, f, NULL);
    lk_obj_set_cfunc_lk(mirror, "caller", caller_mirror, NULL);
    lk_obj_set_cfunc_lk(mirror, "define", define_mirror_str_obj, str, obj, NULL);
    lk_obj_set_cfunc_lk(mirror, "file", file_mirror, NULL);
    lk_obj_set_cfunc_lk(mirror, "freeze", freeze_mirror, NULL);
    lk_obj_set_cfunc_lk(mirror, "frozen?", is_frozen_mirror, NULL);
    lk_obj_set_cfunc_lk(mirror, "function", function_mirror, NULL);
    lk_obj_set_cfunc_lk(mirror, "get", get_mirror_str, str, NULL);
    lk_obj_set_cfunc_lk(mirror, "give", give_mirror_map, vm->t_map, NULL);
    lk_obj_set_cfunc_lk(mirror, "home", home_mirror_f, f, NULL);
    lk_obj_set_cfunc_lk(mirror, "line", line_mirror, NULL);
    lk_obj_set_cfunc_lk(mirror, "loosen", loosen_mirror, NULL);
    lk_obj_set_cfunc_lk(mirror, "loosen_types", loosen_types_mirror, NULL);
    lk_obj_set_cfunc_lk(mirror, "message", message_mirror, NULL);
    lk_obj_set_cfunc_lk(mirror, "move_in", move_in_mirror_f_scope, f, scope, NULL);
    lk_obj_set_cfunc_lk(mirror, "move_with", move_with_mirror_f_scope, f, scope, NULL);
    lk_obj_set_cfunc_lk(mirror, "names", names_mirror, NULL);
    lk_obj_set_cfunc_lk(mirror, "parent", parent_mirror, NULL);
    lk_obj_set_cfunc_lk(mirror, "place", place_mirror_f, f, NULL);
    lk_obj_set_cfunc_lk(mirror, "put", put_mirror_str_obj, str, obj, NULL);
    lk_obj_set_cfunc_lk(mirror, "raise", raise_mirror_str, str, NULL);
    lk_obj_set_cfunc_lk(mirror, "receiver", receiver_mirror, NULL);
    lk_obj_set_cfunc_lk(mirror, "scope", scope_mirror, NULL);
    lk_obj_set_cfunc_lk(mirror, "set", set_mirror_str_obj, str, obj, NULL);
    lk_obj_set_cfunc_lk(mirror, "share", share_mirror_scope, scope, NULL);
    lk_obj_set_cfunc_lk(mirror, "shares?", shares_mirror_scope, scope, NULL);
    lk_obj_set_cfunc_lk(mirror, "swap", swap_mirror_scope, scope, NULL);
}
