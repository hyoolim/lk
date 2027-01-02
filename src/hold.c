#include "hold.h"
#include "lib.h"
#include "task.h"

// ext map - types
static MADI_OBJ_DEF_MARK_FUNC(mark_hold) {
    mark(MADI_HOLD(self)->item);
    mark(MADI_HOLD(self)->key);
    mark(MADI_OBJ(MADI_HOLD(self)->name));
    mark(MADI_HOLD(self)->owner);
    mark(MADI_OBJ(MADI_HOLD(self)->next));
    mark(MADI_OBJ(MADI_HOLD(self)->inside));
}

void madi_hold_type_init(madi_vm_t *vm) {
    vm->t_hold = madi_obj_alloc_type(vm->t_obj, sizeof(madi_hold_t));
    madi_obj_set_mark_func(vm->t_hold, mark_hold);
}

// Which part of the type is about what's in the list or map, or NULL if there's none
static madi_obj_t *find_part(madi_obj_t *v, madi_obj_t *check) {
    while (MADI_OBJ_IS_LIMIT(check)) {
        madi_limit_t *limit = MADI_LIMIT(check);

        if (limit->item != NULL)
            return v != limit->holder && MADI_OBJ_IS_TYPE(v, limit->holder) ? check : NULL;

        if (limit->values != NULL) {
            madi_obj_t *found = NULL;

            // An empty list could be any of list_of(Integer) and list_of(String), so it stays as it is
            VEC_EACH_PTR(MADI_SEQ_DATA(limit->values), i, one, {
                if (!madi_check_fits(v, one))
                    continue;

                if (found != NULL)
                    return NULL;

                found = one;
            });

            if (found == NULL)
                return NULL;

            check = found;

        } else {
            check = limit->base != NULL ? limit->base : limit->holder;

            if (check == NULL)
                return NULL;
        }
    }

    return NULL;
}

struct place {
    madi_str_t *name;
    madi_obj_t *owner;
    bool is_inside;
    madi_hold_t **shared; // Where the one for other lists in the same place is, or NULL
};

static madi_hold_t *get_hold(madi_vm_t *vm, struct place *place, madi_obj_t *key, madi_obj_t *item, madi_hold_t *next) {
    madi_hold_t *shared = place->shared != NULL ? *place->shared : NULL;

    if (shared != NULL && shared->item == item && shared->key == key && next == NULL)
        return shared;

    madi_hold_t *self = MADI_HOLD(madi_obj_alloc(vm->t_hold));

    self->item = item;
    self->key = key;
    self->name = place->name;
    self->owner = place->owner;
    self->is_inside = place->is_inside;
    self->next = next;

    if (shared == NULL && place->shared != NULL && next == NULL)
        *place->shared = self;

    return self;
}

// Whether everything that it takes has to fit the other types too
static bool is_within(madi_hold_t *self, madi_obj_t *key, madi_obj_t *item) {
    return madi_check_is_within(self->item, item) &&
           (key == NULL || madi_check_is_within(self->key != NULL ? self->key : MADI_VM_OF(self)->t_obj, key));
}

static void keep(madi_obj_t *v, madi_obj_t *check, struct place *place);

static void keep_inside(madi_hold_t *self, madi_obj_t *v) {
    struct place place = {.name = self->name, .owner = self->owner, .is_inside = true, .shared = &self->inside};

    keep(madi_task_get_value(v), self->item, &place);
}

static void keep(madi_obj_t *v, madi_obj_t *check, struct place *place) {
    madi_obj_t *part = find_part(v, check);

    if (part == NULL)
        return;

    madi_vm_t *vm = MADI_VM_OF(v);
    madi_obj_t *item = MADI_LIMIT(part)->item, *key = MADI_LIMIT(part)->key;
    bool is_list = MADI_OBJ_IS_TYPE(v, vm->t_list);
    madi_hold_t **at = is_list ? &((struct madi_held_list *)v)->hold : &MADI_MAP(v)->hold;

    for (madi_hold_t *i = *at; i != NULL; i = i->next) {
        if (is_within(i, key, item))
            return;
    }

    // What's frozen can't get anything else, but the lists in it can. In a function whose name ends with ?, that's also
    // so for everything older, which it has to leave as it was
    madi_hold_t *hold = get_hold(vm, place, key, item, *at);

    if (!madi_obj_is_frozen(v) && !madi_obj_is_out_of_reach(v))
        *at = hold;

    if (!madi_check_has_part(item))
        return;

    if (is_list) {
        VEC_EACH_PTR(MADI_SEQ_DATA(v), i, one, keep_inside(hold, one));

    } else {
        HT_EACH(MADI_MAP_DATA(v), i, keep_inside(hold, HT_ITEM_VALUE(madi_obj_t *, i)));
    }
}

// For what was put in a variable or field with a type, and fits it. The lists and maps in it that the type says
// something about check what they get from here on
void madi_hold_keep(madi_obj_t *v, madi_obj_t *check, madi_str_t *name, madi_obj_t *owner, madi_hold_t **shared) {
    struct place place = {.name = name, .owner = owner, .shared = shared};

    keep(v, check, &place);
}

// The key is NULL for a list
void madi_hold_check_item(madi_hold_t *self, madi_obj_t *key, madi_obj_t *v) {
    v = madi_task_get_value(v);

    for (madi_hold_t *i = self; i != NULL; i = i->next) {
        if (key != NULL && i->key != NULL && !madi_check_fits(key, i->key))
            madi_vm_raise_cstr(MADI_VM_OF(self), "%s", madi_check_explain_hold(i, key, true));

        if (!madi_check_fits(v, i->item))
            madi_vm_raise_cstr(MADI_VM_OF(self), "%s", madi_check_explain_hold(i, v, false));
    }

    for (madi_hold_t *i = self; i != NULL; i = i->next) {
        if (madi_check_has_part(i->item))
            keep_inside(i, v);
    }
}

// What a list or map can hold, or NULL for anything
madi_hold_t *madi_hold_of(madi_obj_t *v) {
    madi_vm_t *vm = MADI_VM_OF(v);

    if (madi_obj_has_data_of(v, vm->t_list))
        return madi_list_get_hold(v);

    return madi_obj_has_data_of(v, vm->t_map) ? MADI_MAP(v)->hold : NULL;
}

// If that's certain without looking at everything
bool madi_hold_has_only(madi_hold_t *self, madi_obj_t *key, madi_obj_t *item) {
    if (self == NULL || !madi_check_is_lasting(item) || (key != NULL && !madi_check_is_lasting(key)))
        return false;

    for (madi_hold_t *i = self; i != NULL; i = i->next) {
        if (is_within(i, key, item))
            return true;
    }

    return false;
}

// Older recordings are from when lists forgot their type. The world is the one that the variable or type is from
bool madi_hold_is_off(madi_vm_t *vm, madi_scope_t *world) {
    if (!vm->has_loose_types)
        return false;

    if (world != NULL && world->has_loose_types)
        return true;

    world = madi_scope_find_world(vm->current_scope);
    return world != NULL && world->has_loose_types;
}

// A list or map that can hold anything again, until it's put somewhere else. For changed code, whose types are others
static void forget_type_vm_obj(madi_obj_t *self, madi_scope_t *local) {
    madi_obj_t *v = MADI_ARG(0);

    if (madi_obj_has_data_of(v, MADI_VM->t_list))
        ((struct madi_held_list *)v)->hold = NULL;

    else if (madi_obj_has_data_of(v, MADI_VM->t_map))
        MADI_MAP(v)->hold = NULL;

    MADI_RETURN(MADI_NIL);
}

// bind all c funcs to madi equiv
void madi_hold_lib_init(madi_vm_t *vm) {
    madi_obj_set_cfunc_madi(vm->t_vm, "forget type", forget_type_vm_obj, vm->t_obj, NULL);
}
