#include "hold.h"
#include "lib.h"
#include "task.h"

// ext map - types
static LK_OBJ_DEFMARKFUNC(mark_hold) {
    mark(LK_HOLD(self)->item);
    mark(LK_OBJ(LK_HOLD(self)->name));
    mark(LK_HOLD(self)->owner);
    mark(LK_OBJ(LK_HOLD(self)->next));
    mark(LK_OBJ(LK_HOLD(self)->inside));
}

void lk_hold_type_init(lk_vm_t *vm) {
    vm->t_hold = lk_obj_alloc_type(vm->t_obj, sizeof(lk_hold_t));
    lk_obj_set_mark_func(vm->t_hold, mark_hold);
}

// Which part of the type is about what's in the list or map, or NULL if there's none
static lk_obj_t *find_part(lk_obj_t *v, lk_obj_t *check) {
    while (LK_OBJ_ISLIMIT(check)) {
        lk_limit_t *limit = LK_LIMIT(check);

        if (limit->item != NULL)
            return v != limit->holder && LK_OBJ_ISTYPE(v, limit->holder) ? check : NULL;

        if (limit->values != NULL) {
            lk_obj_t *found = NULL;

            // An empty list could be any of list_of(Integer) and list_of(String), so it stays as it is
            VEC_EACH_PTR(VEC(limit->values), i, one, {
                if (!lk_check_fits(v, one))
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
    lk_str_t *name;
    lk_obj_t *owner;
    bool is_inside;
    lk_hold_t **shared; // Where the one for other lists in the same place is, or NULL
};

static lk_hold_t *get_hold(lk_vm_t *vm, struct place *place, lk_obj_t *item, lk_hold_t *next) {
    lk_hold_t *shared = place->shared != NULL ? *place->shared : NULL;

    if (shared != NULL && shared->item == item && next == NULL)
        return shared;

    lk_hold_t *self = LK_HOLD(lk_obj_alloc(vm->t_hold));

    self->item = item;
    self->name = place->name;
    self->owner = place->owner;
    self->is_inside = place->is_inside;
    self->next = next;

    if (shared == NULL && place->shared != NULL && next == NULL)
        *place->shared = self;

    return self;
}

static void keep(lk_obj_t *v, lk_obj_t *check, struct place *place);

static void keep_inside(lk_hold_t *self, lk_obj_t *v) {
    struct place place = {.name = self->name, .owner = self->owner, .is_inside = true, .shared = &self->inside};

    keep(lk_task_get_value(v), self->item, &place);
}

static void keep(lk_obj_t *v, lk_obj_t *check, struct place *place) {
    lk_obj_t *part = find_part(v, check);

    if (part == NULL)
        return;

    lk_vm_t *vm = LK_VM(v);
    lk_obj_t *item = LK_LIMIT(part)->item;
    bool is_list = LK_OBJ_ISTYPE(v, vm->t_list);
    lk_hold_t **at = is_list ? &((struct lk_held_list *)v)->hold : &LK_MAP(v)->hold;

    for (lk_hold_t *i = *at; i != NULL; i = i->next) {
        if (lk_check_is_within(i->item, item))
            return;
    }

    // What's frozen can't get anything else, but the lists in it can. In a function whose name ends with ?, that's also
    // so for everything older, which it has to leave as it was
    lk_hold_t *hold = get_hold(vm, place, item, *at);

    if (!lk_obj_is_frozen(v) && !lk_obj_is_out_of_reach(v))
        *at = hold;

    if (!lk_check_has_part(item))
        return;

    if (is_list) {
        VEC_EACH_PTR(VEC(v), i, one, keep_inside(hold, one));

    } else {
        HT_EACH(QPHASH(v), i, keep_inside(hold, HT_ITEM_VALUE(lk_obj_t *, i)));
    }
}

// For what was put in a variable or field with a type, and fits it. The lists and maps in it that the type says
// something about check what they get from here on
void lk_hold_keep(lk_obj_t *v, lk_obj_t *check, lk_str_t *name, lk_obj_t *owner, lk_hold_t **shared) {
    struct place place = {.name = name, .owner = owner, .shared = shared};

    keep(v, check, &place);
}

void lk_hold_check_item(lk_hold_t *self, lk_obj_t *v) {
    v = lk_task_get_value(v);

    for (lk_hold_t *i = self; i != NULL; i = i->next) {
        if (!lk_check_fits(v, i->item))
            lk_vm_raise_cstr(LK_VM(self), "%s", lk_check_explain_hold(i, v));
    }

    for (lk_hold_t *i = self; i != NULL; i = i->next) {
        if (lk_check_has_part(i->item))
            keep_inside(i, v);
    }
}

// What a list or map can hold, or NULL for anything
lk_hold_t *lk_hold_of(lk_obj_t *v) {
    lk_vm_t *vm = LK_VM(v);

    if (lk_obj_has_data_of(v, vm->t_list))
        return lk_list_get_hold(v);

    return lk_obj_has_data_of(v, vm->t_map) ? LK_MAP(v)->hold : NULL;
}

// If that's certain without looking at everything
bool lk_hold_has_only(lk_hold_t *self, lk_obj_t *item) {
    if (self == NULL || !lk_check_is_lasting(item))
        return false;

    for (lk_hold_t *i = self; i != NULL; i = i->next) {
        if (lk_check_is_within(i->item, item))
            return true;
    }

    return false;
}

// Older recordings are from when lists forgot their type. The world is the one that the variable or type is from
bool lk_hold_is_off(lk_vm_t *vm, lk_scope_t *world) {
    if (!vm->has_loose_types)
        return false;

    if (world != NULL && world->has_loose_types)
        return true;

    world = lk_scope_find_world(vm->currscope);
    return world != NULL && world->has_loose_types;
}
