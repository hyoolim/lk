#include "lib.h"
#define MIRROR (LK_MIRROR(self))

// ext map - types
static LK_OBJ_DEFMARKFUNC(mark_mirror) {
    mark(LK_OBJ(MIRROR->scope));
    mark(LK_OBJ(MIRROR->frame));
}

void lk_mirror_type_init(lk_vm_t *vm) {
    vm->t_mirror = lk_obj_alloc_type(vm->t_obj, sizeof(lk_mirror_t));
    lk_obj_set_mark_func(vm->t_mirror, mark_mirror);
}

// new
lk_mirror_t *lk_mirror_new(lk_vm_t *vm, lk_scope_t *frame) {
    lk_mirror_t *self = LK_MIRROR(lk_obj_alloc(vm->t_mirror));

    // Global is the only scope that doesn't point to itself
    self->scope = frame->scope != NULL ? frame->scope : frame;
    self->frame = frame;

    // Also keeps both from being recycled
    lk_obj_add_ref(LK_OBJ(self), LK_OBJ(self->scope));
    lk_obj_add_ref(LK_OBJ(self), LK_OBJ(self->frame));
    return self;
}

// ext map - funcs
static lk_mirror_t *check_mirror(lk_obj_t *self) {
    if (MIRROR->scope == NULL)
        lk_vm_raise_cstr(VM, "Mirror has nothing to show without a scope, like in Mirror.of(SCOPE)");

    return MIRROR;
}

static lk_obj_t *mirror_or_nil(lk_vm_t *vm, lk_scope_t *frame) {
    return frame != NULL ? LK_OBJ(lk_mirror_new(vm, frame)) : vm->t_nil;
}

static void of_mirror_scope(lk_obj_t *self, lk_scope_t *local) {
    RETURN(lk_mirror_new(VM, LK_SCOPE(ARG(0))));
}

// Variables
static void get_mirror_str(lk_obj_t *self, lk_scope_t *local) {
    lk_obj_t *scope = LK_OBJ(check_mirror(self)->scope);
    struct lk_slot *slot = lk_obj_getslot(scope, ARG(0));

    RETURN(slot != NULL ? lk_obj_get_value_from_slot(scope, slot) : NIL);
}

static void names_mirror(lk_obj_t *self, lk_scope_t *local) {
    ht_t *slots = check_mirror(self)->scope->o.slots;
    lk_list_t *names = lk_list_new(VM);

    if (slots != NULL)
        HT_EACH(slots, i, vec_ptr_push(VEC(names), (void *)i->key););

    RETURN(names);
}

static void set_mirror_str_obj(lk_obj_t *self, lk_scope_t *local) {
    lk_obj_t *scope = LK_OBJ(check_mirror(self)->scope);

    RETURN(lk_obj_assign(scope, lk_obj_getslot(scope, ARG(0)), LK_STRING(ARG(0)), ARG(1)));
}

// Where names are looked up next
static void parent_mirror(lk_obj_t *self, lk_scope_t *local) {
    RETURN(mirror_or_nil(VM, check_mirror(self)->scope->parent));
}

static void set_parent(lk_obj_t *self, lk_scope_t *parent) {
    lk_scope_t *scope = check_mirror(self)->scope;

    lk_obj_check_change(LK_OBJ(scope));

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
    lk_obj_freeze(LK_OBJ(check_mirror(self)->scope));
    RETURN(self);
}

static void is_frozen_mirror(lk_obj_t *self, lk_scope_t *local) {
    RETURN(lk_obj_is_frozen(LK_OBJ(check_mirror(self)->scope)) ? TRUE : FALSE);
}

// The call in progress
static void args_mirror(lk_obj_t *self, lk_scope_t *local) {
    lk_scope_t *frame = check_mirror(self)->frame;
    lk_list_t *args = lk_list_new(VM);

    if (VEC_ISINIT(&frame->stack)) {
        vec_assign(VEC(args), &frame->stack);
        vec_limit(VEC(args), frame->argc);
    }

    RETURN(args);
}

static void caller_mirror(lk_obj_t *self, lk_scope_t *local) {
    RETURN(mirror_or_nil(VM, check_mirror(self)->frame->caller));
}

static void function_mirror(lk_obj_t *self, lk_scope_t *local) {
    lk_obj_t *func = check_mirror(self)->frame->func;
    RETURN(func != NULL ? func : NIL);
}

static void receiver_mirror(lk_obj_t *self, lk_scope_t *local) {
    lk_obj_t *receiver = check_mirror(self)->frame->receiver;
    RETURN(receiver != NULL ? receiver : NIL);
}

// Where the code is
static void file_mirror(lk_obj_t *self, lk_scope_t *local) {
    lk_instr_t *current = check_mirror(self)->frame->current;
    RETURN(current != NULL && current->rsrc != NULL ? LK_OBJ(current->rsrc) : NIL);
}

static void line_mirror(lk_obj_t *self, lk_scope_t *local) {
    lk_instr_t *current = check_mirror(self)->frame->current;
    RETURN(current != NULL ? LK_OBJ(lk_num_new(VM, current->line)) : NIL);
}

static void message_mirror(lk_obj_t *self, lk_scope_t *local) {
    lk_instr_t *current = check_mirror(self)->frame->current;
    RETURN(current != NULL ? LK_OBJ(lk_instr_message(LK_OBJ(current))) : NIL);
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

    if (LK_OBJ_ISCFUNC(LK_OBJ(func)) || LK_LFUNC(func)->scope == NULL)
        lk_vm_raise_cstr(vm, "Only a function written in Link can move to another scope");

    lk_lfunc_t *result = LK_LFUNC(lk_obj_clone(LK_OBJ(func)));

    if (is_in_front) {
        lk_scope_t *home = result->scope;
        lk_scope_t *front = LK_SCOPE(lk_obj_alloc(LK_OBJ(vm->t_scope)));

        // Share the variables instead of changing the parent, so the words keep looking where they did
        if (scope->o.slots == NULL) {
            scope->o.slots = ht_alloc(sizeof(struct lk_slot), lk_obj_hash_code, lk_obj_key_cmp);
            scope->o.slots->is_frozen = lk_obj_is_frozen(LK_OBJ(scope));
        }

        front->o.slots = ht_retain(scope->o.slots);
        front->type = LK_SCOPETYPE_RETURN;
        front->scope = front;
        front->receiver = LK_OBJ(front);
        front->parent = home;

        // So that return leaves the function that the code was written in
        front->self = home->self;
        front->func = home->func;
        front->returnto = home->returnto;
        scope = front;
    }

    result->scope = LK_SCOPE(lk_obj_add_ref(LK_OBJ(result), LK_OBJ(scope)));
    return LK_FUNC(result);
}

static void move_in_mirror_f_scope(lk_obj_t *self, lk_scope_t *local) {
    (void)self;
    RETURN(move_func(LK_FUNC(ARG(0)), LK_SCOPE(ARG(1)), false));
}

static void move_with_mirror_f_scope(lk_obj_t *self, lk_scope_t *local) {
    (void)self;
    RETURN(move_func(LK_FUNC(ARG(0)), LK_SCOPE(ARG(1)), true));
}

void lk_mirror_lib_init(lk_vm_t *vm) {
    lk_obj_t *mirror = vm->t_mirror, *scope = vm->t_scope, *str = vm->t_str, *obj = vm->t_obj, *f = vm->t_func;

    lk_global_set("Mirror", mirror);
    lk_obj_set_cfunc_lk(mirror, "of", of_mirror_scope, scope, NULL);
    lk_obj_set_cfunc_lk(mirror, "=", assign_mirror_str_obj, str, obj, NULL);
    lk_obj_set_cfunc_lk(mirror, "args", args_mirror, NULL);
    lk_obj_set_cfunc_lk(mirror, "caller", caller_mirror, NULL);
    lk_obj_set_cfunc_lk(mirror, "file", file_mirror, NULL);
    lk_obj_set_cfunc_lk(mirror, "freeze", freeze_mirror, NULL);
    lk_obj_set_cfunc_lk(mirror, "frozen?", is_frozen_mirror, NULL);
    lk_obj_set_cfunc_lk(mirror, "function", function_mirror, NULL);
    lk_obj_set_cfunc_lk(mirror, "get", get_mirror_str, str, NULL);
    lk_obj_set_cfunc_lk(mirror, "line", line_mirror, NULL);
    lk_obj_set_cfunc_lk(mirror, "message", message_mirror, NULL);
    lk_obj_set_cfunc_lk(mirror, "move_in", move_in_mirror_f_scope, f, scope, NULL);
    lk_obj_set_cfunc_lk(mirror, "move_with", move_with_mirror_f_scope, f, scope, NULL);
    lk_obj_set_cfunc_lk(mirror, "names", names_mirror, NULL);
    lk_obj_set_cfunc_lk(mirror, "parent", parent_mirror, NULL);
    lk_obj_set_cfunc_lk(mirror, "receiver", receiver_mirror, NULL);
    lk_obj_set_cfunc_lk(mirror, "set", set_mirror_str_obj, str, obj, NULL);
}
