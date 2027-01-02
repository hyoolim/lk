#include "lib.h"
#define MIRROR (MADI_MIRROR(self))

// ext map - types
static MADI_OBJ_DEF_MARK_FUNC(mark_mirror) {
    mark(MADI_OBJ(MIRROR->scope));
    mark(MADI_OBJ(MIRROR->frame));
    mark(MADI_OBJ(MIRROR->world));
}

void madi_mirror_type_init(madi_vm_t *vm) {
    vm->t_mirror = madi_obj_alloc_type(vm->t_obj, sizeof(madi_mirror_t));
    madi_obj_set_mark_func(vm->t_mirror, mark_mirror);
}

// new
madi_mirror_t *madi_mirror_new(madi_vm_t *vm, madi_scope_t *frame, madi_scope_t *world) {
    madi_mirror_t *self = MADI_MIRROR(madi_obj_alloc(vm->t_mirror));

    // Global is the only scope that doesn't point to itself
    self->scope = frame->scope != NULL ? frame->scope : frame;
    self->frame = frame;
    madi_scope_bind(frame);
    self->world = world;

    // Also keeps both from being recycled
    madi_obj_add_ref(MADI_OBJ(self), MADI_OBJ(self->scope));
    madi_obj_add_ref(MADI_OBJ(self), MADI_OBJ(self->frame));

    if (world != NULL)
        madi_obj_add_ref(MADI_OBJ(self), MADI_OBJ(world));

    return self;
}

// ext map - funcs
static madi_mirror_t *check_mirror(madi_obj_t *self) {
    if (MIRROR->scope == NULL)
        madi_vm_raise_cstr(MADI_VM, "Mirror has nothing to show without a scope, like in Mirror.of(SCOPE)");

    return MIRROR;
}

// A program can hold a scope from the outside, like one that a word returned. It can use the variables,
// but not follow the scope to where it came from
static bool is_visible(madi_mirror_t *self, madi_scope_t *scope) {
    return self->world == NULL || self->world == scope->world;
}

static void check_visible(madi_mirror_t *self, madi_scope_t *scope) {
    if (!is_visible(self, scope))
        madi_vm_raise_cstr(MADI_VM_OF(self), "Cannot change how a scope outside of this world works");
}

static madi_obj_t *mirror_or_nil(madi_mirror_t *self, madi_scope_t *frame) {
    madi_vm_t *vm = MADI_VM_OF(self);

    if (frame == NULL || !is_visible(self, self->frame) || !is_visible(self, frame))
        return vm->t_nil;

    return MADI_OBJ(madi_mirror_new(vm, frame, self->world));
}

// Finds which world is asking. Functions on Mirror and Madi ask for whoever called them
static madi_scope_t *get_asking_world(madi_scope_t *local) {
    madi_vm_t *vm = MADI_VM_OF(local);
    madi_scope_t *frame = local->caller;

    while (frame->world == NULL && frame->caller != NULL && frame->self != NULL &&
           (MADI_OBJ_IS_TYPE(frame->self, vm->t_mirror) || MADI_OBJ_IS_TYPE(frame->self, vm->t_madi)))
        frame = frame->caller;

    return frame->world != NULL && frame->world->has_mirror ? NULL : frame->world;
}

static void of_mirror_scope(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(madi_mirror_new(MADI_VM, MADI_SCOPE(MADI_ARG(0)), get_asking_world(local)));
}

// Lets the code that asks, such as a file, use the private names of Madi, which is for testing them
static void look_inside_mirror(madi_obj_t *self, madi_scope_t *local) {
    madi_scope_t *file = local->caller->scope;

    if (get_asking_world(local) != NULL)
        madi_vm_raise_cstr(MADI_VM, "Only the program that you start can look inside of Madi");

    while (!file->is_code && file->parent != NULL)
        file = file->parent;

    file->looks_inside = true;
    MADI_RETURN(self);
}

// Variables
static void get_mirror_str(madi_obj_t *self, madi_scope_t *local) {
    madi_obj_t *scope = MADI_OBJ(check_mirror(self)->scope);
    struct madi_slot *slot = madi_obj_get_slot(scope, MADI_ARG(0));

    MADI_RETURN(slot != NULL ? madi_obj_get_value_from_slot(scope, slot) : MADI_NIL);
}

static void names_mirror(madi_obj_t *self, madi_scope_t *local) {
    madi_slots_t *slots = check_mirror(self)->scope->o.slots;
    madi_list_t *names = madi_list_new(MADI_VM);

    if (slots != NULL)
        MADI_SLOTS_EACH(slots, name, slot, vec_ptr_push(MADI_SEQ_DATA(names), madi_obj_clone(name)));

    MADI_RETURN(names);
}

// Of the variables that have something other than a function, a scope or Nil
static void data_names_mirror(madi_obj_t *self, madi_scope_t *local) {
    madi_obj_t *scope = MADI_OBJ(check_mirror(self)->scope);
    madi_list_t *names = madi_list_new(MADI_VM);

    if (scope->o.slots != NULL) {
        MADI_SLOTS_EACH(scope->o.slots, name, slot, {
            madi_obj_t *v = madi_obj_get_value_from_slot(scope, slot);

            if (v != MADI_NIL && !MADI_OBJ_IS_CALLABLE(v) && !MADI_OBJ_IS_SCOPE(v))
                vec_ptr_push(MADI_SEQ_DATA(names), madi_obj_clone(name));
        });
    }

    MADI_RETURN(names);
}

static void set_mirror_str_obj(madi_obj_t *self, madi_scope_t *local) {
    madi_obj_t *scope = MADI_OBJ(check_mirror(self)->scope);

    struct madi_slot *slot = madi_obj_get_slot(scope, MADI_ARG(0));

    MADI_RETURN(madi_obj_assign(scope, slot, MADI_STR(MADI_ARG(0)), MADI_ARG(1), true));
}

// Like :=, for a name that's only known while the program runs
static void define_mirror_str_obj(madi_obj_t *self, madi_scope_t *local) {
    madi_obj_t *scope = MADI_OBJ(check_mirror(self)->scope), *k = madi_obj_clone(MADI_ARG(0)), *v = MADI_ARG(1);

    if (madi_scope_is_reserved(MADI_STR(k)))
        madi_vm_raise_cstr(MADI_VM, "Cannot define %s, which is reserved", k);

    if (madi_obj_get_slot(scope, k) != NULL)
        madi_vm_raise_cstr(MADI_VM, "Cannot redefine %s", k);

    struct madi_slot *slot = madi_obj_set_slot(scope, k, MADI_VM->t_obj, v);

    // A type of functions, such as MadiFunction, stays as it is
    if (MADI_OBJ_IS_CALLABLE(v)) {
        MADI_SLOT_SET_OPTION(slot, MADI_SLOT_OPTION_AUTOSEND);
        madi_func_set_assigned(MADI_FUNC(v));
    }

    MADI_RETURN(v);
}

// Has definitions in this scope use the values in the map instead of their own
static void give_mirror_map(madi_obj_t *self, madi_scope_t *local) {
    madi_scope_t *scope = check_mirror(self)->scope;

    check_visible(MIRROR, scope);
    madi_obj_check_change(MADI_OBJ(scope));
    scope->given = MADI_MAP(madi_obj_add_ref(MADI_OBJ(scope), MADI_ARG(0)));
    MADI_RETURN(self);
}

static madi_slots_t *get_slots(madi_scope_t *scope) {
    if (scope->o.slots == NULL) {
        scope->o.slots = madi_slots_alloc(MADI_VM_OF(scope));
        scope->o.slots->is_frozen = madi_obj_is_frozen(MADI_OBJ(scope));
    }

    return scope->o.slots;
}

static madi_scope_t *check_other(madi_obj_t *self, madi_obj_t *other) {
    madi_scope_t *scope = MADI_SCOPE(other);

    check_visible(MIRROR, check_mirror(self)->scope);
    check_visible(MIRROR, scope);
    madi_obj_check_change(MADI_OBJ(MIRROR->scope));
    madi_obj_check_change(other);
    return scope;
}

// Its variables are at least as old as the ones that it got
static void keep_older(madi_scope_t *self, madi_scope_t *other) {
    if (other->o.made < self->o.made)
        self->o.made = other->o.made;
}

// Has this scope use the variables of the other one from here on. What was in it is gone
static void share_mirror_scope(madi_obj_t *self, madi_scope_t *local) {
    madi_slots_t *shared = madi_slots_retain(get_slots(check_other(self, MADI_ARG(0))));

    MADI_VM->lookup_version++;

    if (MIRROR->scope->o.slots != NULL)
        madi_slots_free(MIRROR->scope->o.slots);

    MIRROR->scope->o.slots = shared;
    keep_older(MIRROR->scope, MADI_SCOPE(MADI_ARG(0)));
    MADI_RETURN(self);
}

// The scopes stay who they are, also for everything that shares their variables
static void swap_mirror_scope(madi_obj_t *self, madi_scope_t *local) {
    madi_slots_t *other = get_slots(check_other(self, MADI_ARG(0)));

    MADI_VM->lookup_version++;
    madi_slots_swap(get_slots(MIRROR->scope), other);
    keep_older(MIRROR->scope, MADI_SCOPE(MADI_ARG(0)));
    keep_older(MADI_SCOPE(MADI_ARG(0)), MIRROR->scope);
    MADI_RETURN(self);
}

// Like =, but also for a constant
static void put_mirror_str_obj(madi_obj_t *self, madi_scope_t *local) {
    madi_obj_t *scope = MADI_OBJ(check_mirror(self)->scope);
    struct madi_slot *slot = madi_obj_get_slot(scope, MADI_ARG(0));

    check_visible(MIRROR, MIRROR->scope);

    if (slot == NULL)
        madi_vm_raise_cstr(MADI_VM, "Cannot find slot named %s", MADI_ARG(0));

    madi_obj_check_change(scope);
    madi_obj_set_value_on_slot(scope, slot, MADI_ARG(1));
    MADI_RETURN(MADI_ARG(1));
}

// The scope that a function was made in, or Nil
static void home_mirror_f(madi_obj_t *self, madi_scope_t *local) {
    madi_scope_t *scope = MADI_OBJ_IS_LFUNC(MADI_ARG(0)) ? MADI_LFUNC(MADI_ARG(0))->scope : NULL;

    (void)self;
    MADI_RETURN(scope != NULL && get_asking_world(local) == NULL ? MADI_OBJ(scope) : MADI_NIL);
}

// The object that a function from rex@bark remembers, or Nil
static void bound_mirror_f(madi_obj_t *self, madi_scope_t *local) {
    madi_obj_t *bound = MADI_FUNC(MADI_ARG(0))->cf.bound;

    (void)self;
    MADI_RETURN(bound != NULL && get_asking_world(local) == NULL ? bound : MADI_NIL);
}

// The scope itself, which only the host can have
static void scope_mirror(madi_obj_t *self, madi_scope_t *local) {
    madi_scope_t *scope = check_mirror(self)->scope;
    MADI_RETURN(MIRROR->world == NULL && get_asking_world(local) == NULL ? MADI_OBJ(scope) : MADI_NIL);
}

// Where the code of a function starts, which tells it from the others in the same program
static void place_mirror_f(madi_obj_t *self, madi_scope_t *local) {
    madi_instr_t *first = MADI_OBJ_IS_LFUNC(MADI_ARG(0)) ? MADI_LFUNC(MADI_ARG(0))->first : NULL;
    madi_list_t *place = madi_list_new(MADI_VM);

    if (first != NULL) {
        vec_ptr_push(MADI_SEQ_DATA(place), MADI_OBJ(madi_num_new_from_int(MADI_VM, first->line)));
        vec_ptr_push(MADI_SEQ_DATA(place), MADI_OBJ(madi_num_new_from_int(MADI_VM, first->column)));
    }

    MADI_RETURN(place);
}

static void shares_mirror_scope(madi_obj_t *self, madi_scope_t *local) {
    madi_slots_t *slots = check_mirror(self)->scope->o.slots;
    MADI_RETURN(MADI_OBJ(MIRROR->scope) == MADI_ARG(0) || (slots != NULL && slots == MADI_ARG(0)->o.slots)
                    ? MADI_TRUE
                    : MADI_FALSE);
}

// Where names are looked up next
static void parent_mirror(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(mirror_or_nil(MIRROR, check_mirror(self)->scope->parent));
}

static void set_parent(madi_obj_t *self, madi_scope_t *parent) {
    madi_scope_t *scope = check_mirror(self)->scope;

    madi_obj_check_change(MADI_OBJ(scope));
    check_visible(MIRROR, scope);

    if (parent != NULL)
        check_visible(MIRROR, parent);

    for (madi_scope_t *s = parent; s != NULL; s = s->parent) {
        if (s == scope)
            madi_vm_raise_cstr(MADI_VM, "Cannot make a scope its own ancestor");
    }

    if (parent != NULL)
        madi_obj_add_ref(MADI_OBJ(scope), MADI_OBJ(parent));

    scope->parent = parent;
}

// Runs for 'mirror.parent = scope', since that's the only part of a mirror that can be assigned
static void assign_mirror_str_obj(madi_obj_t *self, madi_scope_t *local) {
    madi_obj_t *parent = MADI_ARG(1);

    if (vec_str_cmp_cstr(MADI_SEQ_DATA(MADI_ARG(0)), "parent") != 0)
        madi_vm_raise_cstr(MADI_VM, "Cannot assign to %s on a mirror", MADI_STR(MADI_ARG(0)));

    if (MADI_OBJ_IS_TYPE(parent, MADI_VM->t_mirror))
        set_parent(self, check_mirror(parent)->scope);

    else if (MADI_OBJ_IS_SCOPE(parent))
        set_parent(self, MADI_SCOPE(parent));

    else if (parent == MADI_NIL)
        set_parent(self, NULL);

    else
        madi_vm_raise_cstr(MADI_VM, "Only a scope can be a parent");

    MADI_RETURN(parent);
}

// Freezing is permanent and only covers the scope itself, not the values in it
static void freeze_mirror(madi_obj_t *self, madi_scope_t *local) {
    check_visible(check_mirror(self), MIRROR->scope);
    madi_obj_check_reach(MADI_OBJ(MIRROR->scope), NULL);
    madi_obj_freeze(MADI_OBJ(MIRROR->scope));
    MADI_RETURN(self);
}

static void is_frozen_mirror(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(madi_obj_is_frozen(MADI_OBJ(check_mirror(self)->scope)) ? MADI_TRUE : MADI_FALSE);
}

// The call in progress
static void args_mirror(madi_obj_t *self, madi_scope_t *local) {
    madi_scope_t *frame = check_mirror(self)->frame;
    madi_list_t *args = madi_list_new(MADI_VM);

    if (is_visible(MIRROR, frame) && VEC_IS_INIT(&frame->stack)) {
        vec_assign(MADI_SEQ_DATA(args), &frame->stack);
        vec_limit(MADI_SEQ_DATA(args), frame->argc);
    }

    MADI_RETURN(args);
}

static void caller_mirror(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(mirror_or_nil(MIRROR, check_mirror(self)->frame->caller));
}

static void function_mirror(madi_obj_t *self, madi_scope_t *local) {
    madi_obj_t *func = check_mirror(self)->frame->func;
    MADI_RETURN(func != NULL && is_visible(MIRROR, MIRROR->frame) ? func : MADI_NIL);
}

static void receiver_mirror(madi_obj_t *self, madi_scope_t *local) {
    madi_obj_t *receiver = check_mirror(self)->frame->receiver;
    MADI_RETURN(receiver != NULL && is_visible(MIRROR, MIRROR->frame) ? receiver : MADI_NIL);
}

// Where the code is
static madi_instr_t *get_current(madi_obj_t *self) {
    madi_scope_t *frame = check_mirror(self)->frame;
    return is_visible(MIRROR, frame) ? frame->current : NULL;
}

static void file_mirror(madi_obj_t *self, madi_scope_t *local) {
    madi_instr_t *current = get_current(self);
    MADI_RETURN(current != NULL && current->rsrc != NULL ? madi_obj_clone(MADI_OBJ(current->rsrc)) : MADI_NIL);
}

static void line_mirror(madi_obj_t *self, madi_scope_t *local) {
    madi_instr_t *current = get_current(self);
    MADI_RETURN(current != NULL ? MADI_OBJ(madi_num_new_from_int(MADI_VM, current->line)) : MADI_NIL);
}

static void message_mirror(madi_obj_t *self, madi_scope_t *local) {
    madi_instr_t *current = get_current(self);
    madi_obj_t *message = current != NULL ? MADI_OBJ(madi_instr_message(MADI_OBJ(current))) : MADI_NIL;

    // The code still needs its own
    MADI_RETURN(message != MADI_NIL ? madi_obj_clone(message) : MADI_NIL);
}

// Shows the error where the code in that scope is, for a mistake that was made there and only found later
static void raise_mirror_str(madi_obj_t *self, madi_scope_t *local) {
    madi_instr_t *current = get_current(self);

    if (current != NULL)
        MADI_VM->current_instr = current;

    madi_vm_raise_cstr(MADI_VM, "%s", MADI_ARG(0));
}

// Functions
static madi_func_t *move_func(madi_func_t *func, madi_scope_t *scope, bool is_in_front) {
    madi_vm_t *vm = MADI_VM_OF(func);

    if (MADI_OBJ_IS_GFUNC(MADI_OBJ(func))) {
        madi_gfunc_t *result = MADI_GFUNC(madi_obj_clone(MADI_OBJ(func)));

        VEC_EACH_PTR(result->funcs,
                     i,
                     f,
                     vec_ptr_set(result->funcs,
                                 i,
                                 madi_obj_add_ref(MADI_OBJ(result), MADI_OBJ(move_func(f, scope, is_in_front)))));
        return MADI_FUNC(result);
    }

    madi_lfunc_t *result = MADI_LFUNC(madi_obj_clone(MADI_OBJ(madi_func_check_madi_code(MADI_OBJ(func)))));

    if (is_in_front) {
        madi_scope_t *home = result->scope;
        madi_scope_t *front = MADI_SCOPE(madi_obj_alloc(MADI_OBJ(vm->t_scope)));

        // Share the variables instead of changing the parent, so the words keep looking where they did
        front->o.slots = madi_slots_retain(get_slots(scope));
        front->type = MADI_SCOPE_TYPE_RETURN;
        front->scope = front;
        front->receiver = MADI_OBJ(front);
        front->parent = home;
        front->world = home->world;
        front->o.made = scope->o.made;
        madi_scope_stay_in(front, home);

        // So that return leaves the function that the code was written in
        front->self = home->self;
        front->func = home->func;
        front->return_to = home->return_to;
        front->result = home->result;
        front->is_finished = home->is_finished;
        scope = front;
    }

    result->scope = MADI_SCOPE(madi_obj_add_ref(MADI_OBJ(result), MADI_OBJ(scope)));
    return MADI_FUNC(result);
}

// Otherwise a program could give its own names to a function from the outside, and see what that does with them
static void check_function(madi_func_t *func, madi_scope_t *world, bool is_in_front) {
    if (world == NULL)
        return;

    if (MADI_OBJ_IS_GFUNC(MADI_OBJ(func))) {
        VEC_EACH_PTR(MADI_GFUNC(func)->funcs, i, f, check_function(f, world, is_in_front));
        return;
    }

    madi_scope_t *home = MADI_OBJ_IS_LFUNC(MADI_OBJ(func)) ? MADI_LFUNC(func)->scope : NULL;

    // Parsed code isn't in any scope yet, so it's in an empty world of its own
    if (home != NULL && home->world != world && (is_in_front || home->world == NULL || home->world != home))
        madi_vm_raise_cstr(MADI_VM_OF(func),
                           world->is_file ? "Mirror cannot move a function from outside of this module. For that, make "
                                            "the words with Language"
                                          : "Cannot move a function from outside of this world");
}

static void move_in_mirror_f_scope(madi_obj_t *self, madi_scope_t *local) {
    (void)self;
    madi_scope_t *world = get_asking_world(local);

    check_function(MADI_FUNC(MADI_ARG(0)), world, false);

    if (world != NULL && MADI_SCOPE(MADI_ARG(1))->world != world)
        madi_vm_raise_cstr(MADI_VM, "Cannot move a function outside of this world");

    MADI_RETURN(move_func(MADI_FUNC(MADI_ARG(0)), MADI_SCOPE(MADI_ARG(1)), false));
}

static void move_with_mirror_f_scope(madi_obj_t *self, madi_scope_t *local) {
    (void)self;
    check_function(MADI_FUNC(MADI_ARG(0)), get_asking_world(local), true);
    MADI_RETURN(move_func(MADI_FUNC(MADI_ARG(0)), MADI_SCOPE(MADI_ARG(1)), true));
}

// The code of a function on its own, which runs without its arguments
// For code from before a ? at the end of a name meant that it's True or False
static void loosen_mirror(madi_obj_t *self, madi_scope_t *local) {
    madi_scope_t *scope = check_mirror(self)->scope;

    check_visible(MIRROR, scope);

    if (scope->world != scope)
        madi_vm_raise_cstr(MADI_VM, "Only a sealed world can have names that mean something else");

    scope->is_loose = true;
    MADI_RETURN(self);
}

// For code from before lists and maps remembered the type of the variable or field that they're in
static void loosen_types_mirror(madi_obj_t *self, madi_scope_t *local) {
    madi_scope_t *scope = check_mirror(self)->scope;

    check_visible(MIRROR, scope);

    if (scope->world != scope)
        madi_vm_raise_cstr(MADI_VM, "Only a sealed world can have lists that forget their type");

    scope->has_loose_types = MADI_VM->has_loose_types = true;
    MADI_RETURN(self);
}

// For code from before && and || only took True and False
static void loosen_logic_mirror(madi_obj_t *self, madi_scope_t *local) {
    madi_scope_t *scope = check_mirror(self)->scope;

    check_visible(MIRROR, scope);

    if (scope->world != scope)
        madi_vm_raise_cstr(MADI_VM, "Only a sealed world can have an && that takes anything");

    scope->has_loose_logic = MADI_VM->has_loose_logic = true;
    MADI_RETURN(self);
}

// For code from before x : Integer was an error until it got a value, and before , and ; had their own places
static void loosen_marks_mirror(madi_obj_t *self, madi_scope_t *local) {
    madi_scope_t *scope = check_mirror(self)->scope;

    check_visible(MIRROR, scope);

    if (scope->world != scope)
        madi_vm_raise_cstr(MADI_VM, "Only a sealed world can show values as they were");

    scope->has_loose_marks = MADI_VM->has_loose_marks = true;
    MADI_RETURN(self);
}

// For code from before text never changed
static void loosen_text_mirror(madi_obj_t *self, madi_scope_t *local) {
    madi_scope_t *scope = check_mirror(self)->scope;

    check_visible(MIRROR, scope);

    if (scope->world != scope)
        madi_vm_raise_cstr(MADI_VM, "Only a sealed world can have text that changes");

    scope->has_loose_text = MADI_VM->has_loose_text = true;
    MADI_RETURN(self);
}

// For code from before a character was a text
static void loosen_characters_mirror(madi_obj_t *self, madi_scope_t *local) {
    madi_scope_t *scope = check_mirror(self)->scope;

    check_visible(MIRROR, scope);

    if (scope->world != scope)
        madi_vm_raise_cstr(MADI_VM, "Only a sealed world can have characters");

    scope->has_loose_chars = MADI_VM->has_loose_chars = true;
    MADI_RETURN(self);
}

// For code from before at(1, 3), find, remove! and others did what they do now
static void loosen_methods_mirror(madi_obj_t *self, madi_scope_t *local) {
    madi_scope_t *scope = check_mirror(self)->scope;

    check_visible(MIRROR, scope);

    if (scope->world != scope)
        madi_vm_raise_cstr(MADI_VM, "Only a sealed world can have methods that do something else");

    scope->has_loose_methods = MADI_VM->has_loose_methods = true;
    MADI_RETURN(self);
}

// Whether whoever called the method that asks has code like that
static void has_old_methods_vm(madi_obj_t *self, madi_scope_t *local) {
    madi_scope_t *world = MADI_VM->has_loose_methods ? local->caller->scope->caller->world : NULL;

    (void)self;
    MADI_RETURN(world != NULL && world->has_loose_methods ? MADI_TRUE : MADI_FALSE);
}

// Whether code like that is anywhere above
static void has_old_caller_vm(madi_obj_t *self, madi_scope_t *local) {
    (void)self;
    MADI_RETURN(madi_vm_has_old_caller(MADI_VM) ? MADI_TRUE : MADI_FALSE);
}

// For code from before the type of a name said whether it gives a function or calls it
static void loosen_functions_mirror(madi_obj_t *self, madi_scope_t *local) {
    madi_scope_t *scope = check_mirror(self)->scope;

    check_visible(MIRROR, scope);

    if (scope->world != scope)
        madi_vm_raise_cstr(MADI_VM, "Only a sealed world can have types that don't say what a name gives");

    scope->has_loose_functions = MADI_VM->has_loose_functions = true;
    MADI_RETURN(self);
}

// Whether what asked runs in a world with other marks
static void has_old_marks_vm(madi_obj_t *self, madi_scope_t *local) {
    (void)self;
    MADI_RETURN(madi_obj_has_old_marks(MADI_VM, local) ? MADI_TRUE : MADI_FALSE);
}

static void body_mirror_f(madi_obj_t *self, madi_scope_t *local) {
    madi_lfunc_t *func = madi_func_check_madi_code(MADI_ARG(0));

    (void)self;
    check_function(MADI_FUNC(func), get_asking_world(local), false);

    madi_lfunc_t *result = madi_lfunc_new(MADI_VM, func->scope, func->first);

    madi_obj_add_ref(MADI_OBJ(result), MADI_OBJ(func->scope));
    MADI_RETURN(result);
}

void madi_mirror_lib_init(madi_vm_t *vm) {
    madi_obj_t *mirror = vm->t_mirror, *scope = vm->t_scope, *str = vm->t_str, *obj = vm->t_obj, *f = vm->t_func;

    madi_global_set("Mirror", mirror);
    madi_obj_set_cfunc_madi(mirror, "of", of_mirror_scope, scope, NULL);
    madi_obj_set_cfunc_madi(mirror, "=", assign_mirror_str_obj, str, obj, NULL);
    madi_obj_set_cfunc_madi(mirror, "args", args_mirror, NULL);
    madi_obj_set_cfunc_madi(mirror, "body", body_mirror_f, f, NULL);
    madi_obj_set_cfunc_madi(mirror, "bound", bound_mirror_f, f, NULL);
    madi_obj_set_cfunc_madi(mirror, "caller", caller_mirror, NULL);
    madi_obj_set_cfunc_madi(mirror, "data_names", data_names_mirror, NULL);
    madi_func_set_leaf(mirror, "data_names");
    madi_obj_set_cfunc_madi(mirror, "define", define_mirror_str_obj, str, obj, NULL);
    madi_obj_set_cfunc_madi(mirror, "file", file_mirror, NULL);
    madi_obj_set_cfunc_madi(mirror, "freeze", freeze_mirror, NULL);
    madi_obj_set_cfunc_madi(mirror, "frozen?", is_frozen_mirror, NULL);
    madi_obj_set_cfunc_madi(mirror, "function", function_mirror, NULL);
    madi_obj_set_cfunc_madi(mirror, "get", get_mirror_str, str, NULL);
    madi_func_set_leaf(mirror, "get");
    madi_obj_set_cfunc_madi(mirror, "give", give_mirror_map, vm->t_map, NULL);
    madi_obj_set_cfunc_madi(mirror, "home", home_mirror_f, f, NULL);
    madi_obj_set_cfunc_madi(mirror, "line", line_mirror, NULL);
    madi_obj_set_cfunc_madi(mirror, "look_inside", look_inside_mirror, NULL);
    madi_obj_set_cfunc_madi(mirror, "loosen", loosen_mirror, NULL);
    madi_obj_set_cfunc_madi(mirror, "loosen_functions", loosen_functions_mirror, NULL);
    madi_obj_set_cfunc_madi(mirror, "loosen_logic", loosen_logic_mirror, NULL);
    madi_obj_set_cfunc_madi(mirror, "loosen_marks", loosen_marks_mirror, NULL);
    madi_obj_set_cfunc_madi(MADI_VM_OF(mirror)->t_vm, "old marks", has_old_marks_vm, NULL);
    madi_obj_set_cfunc_madi(mirror, "loosen_text", loosen_text_mirror, NULL);
    madi_obj_set_cfunc_madi(MADI_VM_OF(mirror)->t_vm, "old methods", has_old_methods_vm, NULL);
    madi_obj_set_cfunc_madi(MADI_VM_OF(mirror)->t_vm, "old caller", has_old_caller_vm, NULL);
    madi_obj_set_cfunc_madi(mirror, "loosen_methods", loosen_methods_mirror, NULL);
    madi_obj_set_cfunc_madi(mirror, "loosen_characters", loosen_characters_mirror, NULL);
    madi_obj_set_cfunc_madi(mirror, "loosen_types", loosen_types_mirror, NULL);
    madi_obj_set_cfunc_madi(mirror, "message", message_mirror, NULL);
    madi_obj_set_cfunc_madi(mirror, "move_in", move_in_mirror_f_scope, f, scope, NULL);
    madi_obj_set_cfunc_madi(mirror, "move_with", move_with_mirror_f_scope, f, scope, NULL);
    madi_obj_set_cfunc_madi(mirror, "names", names_mirror, NULL);
    madi_func_set_leaf(mirror, "names");
    madi_obj_set_cfunc_madi(mirror, "parent", parent_mirror, NULL);
    madi_obj_set_cfunc_madi(mirror, "place", place_mirror_f, f, NULL);
    madi_obj_set_cfunc_madi(mirror, "put", put_mirror_str_obj, str, obj, NULL);
    madi_obj_set_cfunc_madi(mirror, "raise", raise_mirror_str, str, NULL);
    madi_obj_set_cfunc_madi(mirror, "receiver", receiver_mirror, NULL);
    madi_obj_set_cfunc_madi(mirror, "scope", scope_mirror, NULL);
    madi_obj_set_cfunc_madi(mirror, "set", set_mirror_str_obj, str, obj, NULL);
    madi_obj_set_cfunc_madi(mirror, "share", share_mirror_scope, scope, NULL);
    madi_obj_set_cfunc_madi(mirror, "shares?", shares_mirror_scope, scope, NULL);
    madi_obj_set_cfunc_madi(mirror, "throw", raise_mirror_str, str, NULL);
    madi_obj_set_cfunc_madi(mirror, "swap", swap_mirror_scope, scope, NULL);
}
