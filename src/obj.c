#include "lib.h"
#include "task.h"
#include <stdarg.h>

// pointer tagging: lowest bit of parent ptr used as multi-parent flag
_Static_assert(_Alignof(lk_obj_t) >= 2, "lk_obj_t must be at least 2-byte aligned for pointer tagging");

// ext map - types
void lk_obj_type_init(lk_vm_t *vm) {
    lk_obj_t *o = vm->t_obj = mem_alloc(sizeof(lk_obj_t));
    o->o.vm = vm;
    o->o.view = mem_alloc(sizeof(lk_view_t));
    memset(o->o.view, 0, sizeof(lk_view_t));
    o->o.view->size = sizeof(lk_obj_t);
    vec_ptr_push(o->o.view->ancestors = vec_ptr_alloc(), o);
    o->o.view->type = o;
    o->o.view->native = o;
}

static vec_t *get_ancestors(lk_obj_t *self);
static lk_obj_t *get_type_slot(lk_obj_t *self);

// Some types made in C only have slots like any other object
static bool has_data(lk_obj_t *self) {
    return self->o.view->size > sizeof(lk_obj_t);
}

// C reads the data of a List where a List is needed, and it can't be added later
static bool lacks_data_of(lk_obj_t *self, lk_obj_t *type) {
    return has_data(type) && !lk_obj_has_data_of(self, type->o.view->native);
}

// A function in a slot gets called by its name, and return leaves it
void lk_obj_name_func(struct lk_slot *slot, lk_obj_t *func, lk_str_t *comment) {
    LK_SLOT_SETOPTION(slot, LK_SLOTOPTION_AUTOSEND);
    SETOPT(LK_FUNC(func)->cf.opts, LK_FUNCOASSIGNED);

    if (!lk_obj_is_frozen(func))
        LK_FUNC(func)->cf.doc = comment;
}

// ext map - funcs
static lk_obj_t *define(lk_obj_t *self, lk_scope_t *local, lk_obj_t *k, lk_obj_t *check, lk_obj_t *v) {
    if (LK_OBJ_ISSCOPE(self) && lk_scope_is_reserved(LK_STRING(k)))
        lk_vm_raise_cstr(VM, "Cannot define %s, which is reserved", k);

    bool is_done = lk_made_is_done(self, local->caller->current);

    if (self->o.slots != NULL && lk_obj_getslot(self, k) != NULL) {
        if (is_done)
            return lk_obj_get_value_from_slot(self, lk_obj_getslot(self, k));

        lk_vm_raise_cstr(VM, "Cannot redefine %s", k);
    }

    // Someone may want to know what the program does with another value
    if (LK_OBJ_ISSCOPE(self) && LK_SCOPE(self)->given != NULL) {
        lk_obj_t *given = lk_map_get(LK_SCOPE(self)->given, k);

        if (given != NULL)
            v = given;
    }

    check = lk_check_for_name(local, LK_STRING(k), check);

    struct lk_slot *slot = lk_obj_setslot(self, k, check, v);

    v = lk_obj_get_value_from_slot(self, slot);

    if (LK_OBJ_ISFUNC(v))
        lk_obj_name_func(slot, v, local->caller->current->prev->comment);

    return v;
}

static void Ddefine_obj_str_obj(lk_obj_t *self, lk_scope_t *local) {
    RETURN(define(self, local, ARG(0), ARG(1), NIL));
}

static void Ddefine_and_assignB_obj_str_obj(lk_obj_t *self, lk_scope_t *local) {
    if (ARG(1) == NIL && lk_check_for_name(local, LK_STRING(ARG(0)), VM->t_obj) == VM->t_answer)
        lk_vm_raise_cstr(VM, "%s", lk_check_explain(VM, LK_STRING(ARG(0)), "", NULL, VM->t_answer, NIL));

    RETURN(define(self, local, ARG(0), VM->t_obj, ARG(1)));
}

static void Ddefine_and_assignB_obj_str_obj_obj(lk_obj_t *self, lk_scope_t *local) {
    RETURN(define(self, local, ARG(0), ARG(1), ARG(2)));
}

// x : Integer = Nil
static void Ddeclare_and_assignB_obj_str_obj_obj(lk_obj_t *self, lk_scope_t *local) {
    if (ARG(2) == NIL && !lk_check_fits(NIL, ARG(1)))
        lk_vm_raise_cstr(VM, "%s", lk_check_explain(VM, LK_STRING(ARG(0)), "", NULL, ARG(1), NIL));

    GOTO(Ddefine_and_assignB_obj_str_obj_obj);
}

static void DassignB_obj_str_obj(lk_obj_t *self, lk_scope_t *local) {
    RETURN(lk_obj_assign(self, lk_obj_getslot(self, ARG(0)), LK_STRING(ARG(0)), ARG(1)));
}

static void Did_obj(lk_obj_t *self, lk_scope_t *local) {
    // Counted instead of using the address, so that a program gives the same numbers every time
    if (self->o.mark.id == 0) {
        if (VM->last_id == UINT32_MAX)
            lk_vm_raise_cstr(VM, "Too many objects were numbered");

        self->o.mark.id = ++VM->last_id;
    }

    RETURN(lk_num_new_from_int(VM, self->o.mark.id));
}

static void eq_obj_obj(lk_obj_t *self, lk_scope_t *local) {
    RETURN(self == ARG(0) ? TRUE : FALSE);
}

static void Dretrieve_obj_str(lk_obj_t *self, lk_scope_t *local) {
    struct lk_slot *slot = lk_obj_find_slot(self, ARG(0), local->is_bare, NULL);

    if (slot != NULL)
        RETURN(lk_obj_get_value_from_slot(self, slot));
    else
        RETURN(NIL);
}

// For names that are only known while running, such as the fields in JSON
static void Dset_slot_obj_str_obj(lk_obj_t *self, lk_scope_t *local) {
    if (LK_OBJ_ISINSTANCE(self))
        lk_vm_raise_cstr(VM, "Cannot change which fields a record has");

    lk_obj_setslot(self, lk_obj_clone(ARG(0)), VM->t_obj, ARG(1));
    RETURN(ARG(1));
}

static void Dself_obj(lk_obj_t *self, lk_scope_t *local) {
    RETURN(self);
}

static void Dslots_obj(lk_obj_t *self, lk_scope_t *local) {
    lk_list_t *slots = lk_list_new(VM);

    if (self->o.slots != NULL) {
        // The slots still need their own names
        LK_SLOTS_EACH(self->o.slots, name, slot, vec_ptr_push(VEC(slots), lk_obj_clone(name)));
    }
    RETURN(slots);
}

static void alloc_obj(lk_obj_t *self, lk_scope_t *local) {
    lk_obj_t *result = lk_obj_alloc(self);

    // Nothing can refuse the first name of a new object, unless it's a record
    if (result->o.slots == NULL && !LK_OBJ_ISRECORD(result) && !LK_OBJ_ISSCOPE(result)) {
        result->o.slots = lk_slots_alloc(VM);
        *lk_slots_set(result->o.slots, VM, LK_OBJ(VM->str_lktype)) =
            (struct lk_slot){.check = VM->t_obj, .value.lkobj = lk_obj_add_ref(result, self)};

    } else {
        lk_obj_setslot(result, LK_OBJ(VM->str_lktype), VM->t_obj, self);
    }

    RETURN(result);
}

// Records only have the fields of their type
static void check_open(lk_obj_t *self) {
    if (LK_OBJ_ISINSTANCE(self))
        lk_vm_raise_cstr(VM, "Cannot change which fields a record has");
}

static void also_obj_obj(lk_obj_t *self, lk_scope_t *local) {
    check_open(self);

    if (!lk_made_is_done(self, local->caller->current))
        lk_obj_extend(self, ARG(0));

    RETURN(self);
}

static void ancestor_obj_obj(lk_obj_t *self, lk_scope_t *local) {
    bool is_type = LK_OBJ_ISLIMIT(ARG(0)) ? lk_check_fits(self, ARG(0)) : LK_OBJ_ISTYPE(self, ARG(0));
    RETURN(is_type ? VM->t_true : VM->t_false);
}

static void ancestors_obj(lk_obj_t *self, lk_scope_t *local) {
    vec_t *ancestors = get_ancestors(self);

    if (ancestors != NULL) {
        RETURN(lk_list_new_from_darray(VM, ancestors));

    } else {
        lk_vm_raise_cstr(VM, "Cannot put the parents in order");
    }
}

static void clone_obj(lk_obj_t *self, lk_scope_t *local) {
    RETURN(lk_obj_clone(self));
}

static void do_obj_f(lk_obj_t *self, lk_scope_t *local);
static void extend_obj_f(lk_obj_t *self, lk_scope_t *local) {
    if (lk_made_is_done(self, lk_func_check_link(ARG(0))->first))
        RETURN(self);

    GOTO(do_obj_f);
}

static void do_obj_f(lk_obj_t *self, lk_scope_t *local) {
    lk_lfunc_t *lf = lk_func_check_link(ARG(0));
    lk_scope_t *fr = lk_scope_new(VM);
    fr->first = fr->next = lf->first;
    fr->receiver = fr->self = self;
    fr->func = LK_OBJ(lf);
    fr->type = LK_SCOPETYPE_DO;

    // Without an end it would use up all the memory
    if (++fr->do_depth > 10000)
        lk_vm_raise_cstr(VM, "Too many things inside of each other");

    fr->returnto = local->returnto;
    fr->parent = lf->scope;
    fr->world = lf->scope->world;
    lk_scope_stay_in(fr, lf->scope);
    lk_obj_add_ref(LK_OBJ(fr), self);
    VM->go_on = fr;
}

static void import_obj_obj(lk_obj_t *self, lk_scope_t *local) {
    check_open(self);
    lk_obj_copy_slots(self, ARG(0));
    RETURN(self);
}

// Fields made in C are places in the data of an object
static bool has_cfields(lk_obj_t *self) {
    if (self->o.slots != NULL) {
        LK_SLOTS_EACH(self->o.slots, name, slot, {
            if (LK_SLOT_GETTYPE(slot) == LK_SLOTTYPE_CFIELDLKOBJ)
                return true;
        });
    }

    return false;
}

static void as_obj_obj(lk_obj_t *self, lk_scope_t *local) {
    if (LK_OBJ_ISRECORD(self) || LK_OBJ_ISRECORD(ARG(0)))
        lk_vm_raise_cstr(VM, "A record cannot become another type");

    lk_obj_t *result = lk_obj_alloc(ARG(0));

    // The slots are shared, so they have to work for both
    if (lacks_data_of(result, self) && has_cfields(self))
        lk_vm_raise_cstr(VM, "Cannot use %s as %s", lk_check_describe(self), lk_check_describe(ARG(0)));

    if (result->o.slots != NULL) {
        lk_slots_free(result->o.slots);
        result->o.slots = NULL;
    }
    if (self->o.slots != NULL)
        result->o.slots = lk_slots_retain(self->o.slots);

    // Changing one of them changes both
    result->o.made = self->o.made;

    RETURN(result);
}

static void parents_obj(lk_obj_t *self, lk_scope_t *local) {
    if (LK_OBJ_OWNSVIEW(self) && LK_OBJ_HASPARENTS(self)) {
        RETURN(lk_list_new_from_darray(VM, LK_OBJ_PARENTS(self)));

    } else {
        lk_list_t *ret = lk_list_new(VM);
        lk_obj_t *parent = lk_obj_parent(self);

        if (parent != NULL)
            vec_ptr_push(VEC(ret), parent);

        RETURN(ret);
    }
}

static void parent_obj(lk_obj_t *self, lk_scope_t *local) {
    lk_obj_t *parent = lk_obj_parent(self);
    RETURN(parent != NULL ? parent : NIL);
}

static void with_obj_f(lk_obj_t *self, lk_scope_t *local) {
    lk_obj_t *result = lk_obj_alloc(self);

    lk_obj_setslot(result, LK_OBJ(VM->str_lktype), VM->t_obj, self);
    do_obj_f(lk_obj_add_ref(LK_OBJ(local), result), local);
}

void lk_obj_lib_init(lk_vm_t *vm) {
    lk_obj_t *obj = vm->t_obj, *str = vm->t_str, *f = vm->t_func;
    lk_global_set("Object", obj);
    lk_obj_set_cfunc_lk(obj, ".", Dself_obj, NULL);
    lk_obj_set_cfunc_lk(obj, ":", Ddefine_obj_str_obj, str, obj, NULL);
    lk_obj_set_cfunc_lk(obj, ":=", Ddefine_and_assignB_obj_str_obj, str, obj, NULL);
    lk_func_set_basic(obj, ":=", LK_BASIC_DEFINE, false);
    lk_obj_set_cfunc_lk(obj, ":=", Ddeclare_and_assignB_obj_str_obj_obj, str, obj, obj, NULL);
    lk_obj_set_cfunc_lk(obj, "=", DassignB_obj_str_obj, str, obj, NULL);
    lk_obj_set_cfunc_lk(obj, "_id", Did_obj, NULL);
    lk_obj_set_cfunc_lk(obj, "==", eq_obj_obj, obj, NULL);
    lk_obj_set_cfunc_lk(obj, "_retrieve", Dretrieve_obj_str, str, NULL);
    lk_obj_set_cfunc_lk(obj, "_set_slot", Dset_slot_obj_str_obj, str, obj, NULL);
    lk_obj_set_cfunc_lk(obj, "_slots", Dslots_obj, NULL);
    lk_obj_set_cfunc_lk(obj, "alloc", alloc_obj, NULL);
    lk_obj_set_cfunc_lk(obj, "as", as_obj_obj, obj, NULL);
    lk_obj_set_cfunc_lk(obj, "also", also_obj_obj, obj, NULL);
    lk_obj_set_cfunc_lk(obj, "ancestor?", ancestor_obj_obj, obj, NULL);
    lk_obj_set_cfunc_lk(obj, "ancestors", ancestors_obj, NULL);
    lk_obj_set_cfunc_lk(obj, "clone", clone_obj, NULL);
    lk_obj_set_cfunc_lk(obj, "do", do_obj_f, f, NULL);
    lk_obj_set_cfunc_lk(obj, "extend", extend_obj_f, f, NULL);
    lk_obj_set_cfunc_lk(obj, "import", import_obj_obj, obj, NULL);
    lk_obj_set_cfunc_lk(obj, "is?", ancestor_obj_obj, obj, NULL);
    lk_obj_set_cfunc_lk(obj, "parents", parents_obj, NULL);
    lk_obj_set_cfunc_lk(obj, "parent", parent_obj, NULL);
    lk_obj_set_cfunc_lk(obj, "with", with_obj_f, f, NULL);

    // What they give
    lk_obj_set_cfunc_result(obj, vm->t_bool, "==", "ancestor?", "is?", NULL);
    lk_obj_set_cfunc_result(obj, vm->t_list, "ancestors", "parents", "_slots", NULL);
}

// new
static lk_view_t *view_new(lk_view_t *proto, lk_vm_t *vm) {
    lk_view_t *tag = mem_alloc(sizeof(lk_view_t));

    memcpy(tag, proto, sizeof(lk_view_t));
    tag->o.vm = vm;
    tag->o.view = vm->t_view != NULL ? LK_VIEW(vm->t_view) : NULL;
    memset(&tag->o.mark, 0, sizeof(tag->o.mark));
    tag->type = NULL;
    tag->ancestors = NULL;

    if (vm->gc != NULL)
        lk_gc_add_view(vm->gc, tag);

    return tag;
}

lk_obj_t *lk_obj_alloc_type(lk_obj_t *parent, size_t s) {
    lk_vm_t *vm = LK_VM(parent);
    lk_obj_t *self = mem_alloc(s);
    lk_view_t *tag = view_new(parent->o.view, vm);

    tag->parent = parent;
    tag->native = self;
    tag->native_parent = parent->o.view->native;
    tag->size = s;
    tag->type = self;
    self->o.vm = vm;
    self->o.made = vm->moment;
    self->o.view = tag;

    if (tag->alloc_func != NULL)
        tag->alloc_func(self, parent);

    if (vm->gc != NULL)
        lk_gc_add(vm->gc, self);

    return self;
}

// Data is copied from source, which can be the parent or one of its instances
static lk_obj_t *alloc_from(lk_obj_t *parent, lk_obj_t *source) {
    lk_vm_t *vm = LK_VM(parent);
    lk_obj_t *self = mem_alloc(parent->o.view->size);

    self->o.vm = vm;
    self->o.made = vm->moment;
    self->o.view = parent->o.view;

    if (parent->o.view->alloc_func != NULL)
        parent->o.view->alloc_func(self, source);

    if (vm->gc != NULL)
        lk_gc_add(vm->gc, self);

    return self;
}

// For a type that only has slots to fill in
lk_obj_t *lk_obj_alloc_with(lk_obj_t *parent, lk_slots_t *slots) {
    lk_vm_t *vm = LK_VM(parent);
    lk_obj_t *self = mem_alloc(parent->o.view->size);

    self->o.vm = vm;
    self->o.made = vm->moment;
    self->o.view = parent->o.view;
    self->o.slots = slots;
    lk_gc_add(vm->gc, self);
    return self;
}

lk_obj_t *lk_obj_alloc(lk_obj_t *parent) {
    return alloc_from(parent, parent);
}

lk_obj_t *lk_obj_clone(lk_obj_t *self) {
    // Most values are just their data
    if (self->o.slots == NULL && !LK_OBJ_OWNSVIEW(self))
        return alloc_from(self->o.view->type, self);

    lk_obj_t *view_type = self->o.view->type;
    lk_obj_t *type = LK_OBJ_ISSCOPE(self) ? NULL : get_type_slot(self);
    lk_obj_t *result = alloc_from(LK_OBJ_OWNSVIEW(self) ? lk_obj_parent(self) : view_type, self);

    if (type != NULL)
        lk_obj_setslot(result, LK_OBJ(VM->str_lktype), VM->t_obj, type);

    return result;
}

// Has to come before anything that changes where lookups end
static void check_watched(lk_obj_t *self) {
    if (self->o.mark.is_watched || (self->o.slots != NULL && self->o.slots->is_watched))
        VM->lookup_version++;
}

void lk_obj_just_free(lk_obj_t *self) {
    lk_view_t *tag = self->o.view;

    // Something else could be made in the same place
    if (self->o.mark.is_watched)
        VM->lookup_version++;

    if (tag->free_func != NULL)
        tag->free_func(self);
    if (self->o.slots != NULL) {
        if (self->o.slots->layout->is_watched)
            VM->lookup_version++;

        lk_slots_free(self->o.slots);
    }

    mem_free(self);
}

// update - tag
#define LK_OBJ_IMPLVIEWSETTER(t, field) \
    LK_OBJ_DEFVIEWSETTER(t, field) { \
        if (self->o.view->type != self) { \
            self->o.view = view_new(self->o.view, LK_VM(self)); \
            self->o.view->type = self; \
        } \
        self->o.view->field = field; \
    } \
    LK_OBJ_DEFVIEWSETTER(t, field)

LK_OBJ_IMPLVIEWSETTER(lk_viewallocfunc_t *, alloc_func);
LK_OBJ_IMPLVIEWSETTER(lk_viewmarkfunc_t *, mark_func);
LK_OBJ_IMPLVIEWSETTER(lk_viewfreefunc_t *, free_func);

// update
void lk_obj_copy_slots(lk_obj_t *self, lk_obj_t *from) {
    lk_obj_check_change(self);

    if (from->o.slots == NULL || from->o.slots == self->o.slots)
        return;

    check_watched(self);

    if (self->o.slots == NULL)
        self->o.slots = lk_slots_alloc(VM);

    // A record can have one without setting it
    if (LK_OBJ_ISSCOPE(self) && !LK_OBJ_ISSCOPE(from))
        VM->has_hooks = true;

    struct lk_slot *type = LK_OBJ_ISSCOPE(self) ? NULL : lk_obj_getslot(from, LK_OBJ(VM->str_lktype));
    bool is_data_missing = lacks_data_of(self, from);

    LK_SLOTS_EACH(from->o.slots, name, at, {
        lk_obj_t *v = lk_obj_get_value_from_slot(from, at);
        struct lk_slot slot = *at;

        // It would only hide the type that self already has
        if (at == type && lacks_data_of(self, v))
            continue;

        // Fields made in C are places in the data of an object
        if (is_data_missing && LK_SLOT_GETTYPE(&slot) == LK_SLOTTYPE_CFIELDLKOBJ) {
            LK_SLOT_SETTYPE(&slot, LK_SLOTTYPE_LKOBJ);
            slot.value.lkobj = v;
        }

        lk_obj_add_ref(self, v);
        *lk_slots_set(self->o.slots, VM, name) = slot;
    });
}

// Permanent, and only covers the object itself
void lk_obj_freeze(lk_obj_t *self) {
    self->o.mark.is_frozen = true;

    if (self->o.slots != NULL)
        self->o.slots->is_frozen = true;
}

bool lk_obj_is_frozen(lk_obj_t *self) {
    return self->o.mark.is_frozen || (self->o.slots != NULL && self->o.slots->is_frozen);
}

void lk_obj_check_change(lk_obj_t *self) {
    if (lk_obj_is_frozen(self))
        lk_vm_raise_cstr(VM, "Cannot change something frozen");

    lk_obj_check_reach(self, NULL);
}

// If the code that runs is part of a function whose name ends with ?, and this was already there when that was called
// Has nothing of its own, except for the name that it gets from a definition like Newline := '\n'
bool lk_obj_is_only_named(lk_obj_t *self) {
    return self->o.slots == NULL ||
           (self->o.slots->layout->count == 1 && lk_obj_getslot(self, LK_OBJ(VM->str_type)) != NULL);
}

bool lk_obj_is_out_of_reach(lk_obj_t *self) {
    // There's no scope yet while the first types are made
    return VM->currscope != NULL && self->o.made < (VM->exec != NULL ? VM->exec_limit : VM->currscope->limit);
}

// The name is the one of the slot that changes, or NULL
void lk_obj_check_reach(lk_obj_t *self, lk_str_t *name) {
    if (!lk_obj_is_out_of_reach(self))
        return;

    // The scope that runs says why, and compact steps go on without one
    lk_vm_leave_exec(VM);

    const char *reason = VM->currscope->is_condition ? "the condition of a type can only change what it made"
                         // Outside of those and functions with a ?, that's the only thing with a limit
                         : VM->currscope->limit == 1 ? "a file cannot change what other files use too"
                                                     : "a function whose name ends with ? can only change what it made";

    if (name == NULL)
        name = lk_str_new_from_cstr(VM, "something older");

    lk_vm_raise_cstr(VM, "Cannot change %s here, since %s", name, lk_str_new_from_cstr(VM, reason));
}

void lk_obj_extend(lk_obj_t *self, lk_obj_t *parent) {
    vec_t *parents;
    lk_view_t *old_view = self->o.view;

    lk_obj_check_change(self);

    if (parent == self || lk_obj_isa(parent, self))
        lk_vm_raise_cstr(VM, "Cannot have itself as a parent");

    if (lacks_data_of(self, parent))
        lk_vm_raise_cstr(VM, "Cannot add %s to %s", lk_check_describe(parent), lk_check_describe(self));

    if (LK_OBJ_OWNSVIEW(self) && LK_OBJ_HASPARENTS(self)) {
        parents = vec_clone(LK_OBJ_PARENTS(self));

    } else {
        lk_obj_t *old_parent = lk_obj_parent(self);
        parents = vec_ptr_alloc();

        if (old_parent != NULL)
            vec_ptr_push(parents, old_parent);
    }

    // Instances share views, so always detach before changing
    self->o.view = view_new(self->o.view, LK_VM(self));
    self->o.view->type = self;
    self->o.view->parent = LK_OBJ((ptrdiff_t)parents | 1); // Lowest bit = multi-parent flag; requires 2-byte alignment
    vec_ptr_unshift(parents, parent);
    VM->parents_version++;
    VM->lookup_version++;

    if (!lk_obj_calc_ancestors(self)) {
        self->o.view = old_view;
        lk_vm_raise_cstr(VM, "Cannot add a parent that orders its own parents in another way");
    }
}

static void set_value(lk_obj_t *self, struct lk_slot *slot, lk_obj_t *v, bool is_kept);

static struct lk_slot *set_slot(lk_obj_t *self, lk_obj_t *k, lk_obj_t *check, lk_obj_t *v, bool is_kept) {
    struct lk_slot *slot = lk_obj_getslot(self, k);

    if (slot == NULL && LK_OBJ_ISINSTANCE(self))
        lk_record_raise_no_field(self, LK_STRING(k));

    if (LK_OBJ_ISDECLARED(self) && LK_RECORD(self)->shape->is_closed)
        lk_vm_raise_cstr(VM, "Cannot add %s to a type that's already in use", k);

    if (lk_obj_is_frozen(self))
        lk_vm_raise_cstr(
            VM, slot != NULL ? "Cannot change %s, which is frozen" : "Cannot define %s in something frozen", k);

    // Something can get a name without being any different
    if (k != LK_OBJ(VM->str_type))
        lk_obj_check_reach(self, LK_STRING(k));

    if (slot == NULL) {
        uint32_t first = vec_str_get(VEC(k), 0);

        check_watched(self);

        if (self->o.slots == NULL) {
            self->o.slots = lk_slots_alloc(VM);
        }
        slot = lk_slots_set(self->o.slots, LK_VM(self), LK_OBJ(k));

        if (LK_OBJ_ISSCOPE(self) && self != VM->t_scope && VM->core != NULL && self != LK_OBJ(VM->core))
            VM->shadows |= lk_vm_name_bit(k);

        slot->check = check;

        if (first == '_' &&
            (vec_str_cmp_cstr(VEC(k), "_on_assign") == 0 || vec_str_cmp_cstr(VEC(k), "_on_define") == 0))
            VM->has_hooks = true;

        // In case the value doesn't fit
        slot->value.lkobj = LK_VM(self)->t_nil;

        if ('A' <= first && first <= 'Z') {
            LK_SLOT_SETOPTION(slot, LK_SLOTOPTION_READONLY);

            // What's frozen keeps the name that it has
            if (!lk_obj_is_frozen(v) && !LK_OBJ_ISINSTANCE(v) && !lk_made_keeps_name(v)) {
                lk_obj_setslot(v, LK_OBJ(LK_VM(self)->str_type), LK_OBJ(LK_VM(self)->t_str), LK_OBJ(k));

                // The slot has the same text as its name, and wouldn't be found anymore if that changed
                lk_obj_freeze(k);
            }

            // An object that names itself got another slot, which can move this one
            slot = lk_obj_getslot(self, k);
        }
    }
    set_value(self, slot, v, is_kept);
    return slot;
}

struct lk_slot *lk_obj_setslot(lk_obj_t *self, lk_obj_t *k, lk_obj_t *check, lk_obj_t *v) {
    return set_slot(self, k, check, v, true);
}

// A list is only checked when it's an argument, and forgets nothing that it could hold before
void lk_obj_set_argument(lk_obj_t *self, lk_obj_t *k, lk_obj_t *check, lk_obj_t *v) {
    set_slot(self, k, check, v, false);
}

struct lk_slot *lk_obj_set_slot_by_cstr(lk_obj_t *self, const char *k, lk_obj_t *check, lk_obj_t *v) {
    lk_vm_t *vm = LK_VM(self);
    return lk_obj_setslot(
        self, LK_OBJ(lk_str_share_name(lk_str_new_from_cstr(vm, k))), check != NULL ? check : vm->t_obj, v);
}

lk_obj_t *lk_obj_get_value_by_cstr(lk_obj_t *self, const char *k) {
    struct lk_slot *slot = lk_obj_get_slot_from_any(self, LK_OBJ(lk_str_new_from_cstr(LK_VM(self), k)));

    return slot != NULL ? lk_obj_get_value_from_slot(self, slot) : NULL;
}

static lk_str_t *get_slot_name(lk_obj_t *self, struct lk_slot *slot) {
    LK_SLOTS_EACH(self->o.slots, key, at, {
        if (at == slot)
            return LK_STRING(key);
    });

    return VM->str_type;
}

// Lists and maps remember the type of the variable or field that they're in
void lk_obj_keep_type(lk_obj_t *self, struct lk_slot *slot, lk_obj_t *v) {
    if (!LK_OBJ_ISLIMIT(slot->check) || !lk_check_has_part(slot->check) || lk_task_of(v) != NULL)
        return;

    lk_str_t *name = get_slot_name(self, slot);

    if (LK_OBJ_ISINSTANCE(self))
        lk_record_keep(self, slot->check, name, v);

    else if (!lk_hold_is_off(VM, LK_OBJ_ISSCOPE(self) ? LK_SCOPE(self)->world : NULL))
        lk_hold_keep(v, slot->check, name, NULL, NULL);
}

static void set_value(lk_obj_t *self, struct lk_slot *slot, lk_obj_t *v, bool is_kept) {
    lk_vm_t *vm = LK_VM(self);

    if (v == NULL)
        v = vm->t_nil;

    // A variable is Nil until it gets a value, but every field of a record has one
    if ((v == vm->t_nil && !LK_OBJ_ISINSTANCE(self)) || lk_check_fits(v, slot->check) ||
        // The name checks it when it's read
        (vm->has_calls && !LK_OBJ_ISINSTANCE(self) && lk_task_of(v) != NULL)) {
        // One that was started with ~ is about what it gives
        if (slot->check == vm->t_answer && LK_OBJ_ISFUNC(v) && lk_task_of(v) == NULL)
            v = LK_OBJ(lk_func_make_answer(LK_FUNC(v)));

        // Nothing has changed yet if one of them breaks
        if (LK_OBJ_ISINSTANCE(self))
            lk_record_check_rules(self, slot, v, NULL);

        lk_obj_add_ref(self, v);

        // Other values are read every time, but this one says where to look next. The compact steps also remember what
        // methods do
        if (self->o.slots != NULL && self->o.slots->is_watched &&
            ((LK_OBJ_ISFUNC(v) && (!LK_OBJ_ISSCOPE(self) || self == LK_OBJ(vm->t_scope) || self == LK_OBJ(vm->core))) ||
             slot == lk_obj_getslot(self, LK_OBJ(vm->str_lktype))))
            vm->lookup_version++;

        if (LK_SLOT_GETTYPE(slot) == LK_SLOTTYPE_CFIELDLKOBJ) {
            if (v == vm->t_nil)
                v = NULL;
            *(lk_obj_t **)((ptrdiff_t)self + slot->value.coffset) = v;

        } else {
            slot->value.lkobj = v;
        }

        if (is_kept && LK_OBJ_ISLIMIT(slot->check))
            lk_obj_keep_type(self, slot, v);

    } else {
        lk_str_t *name = get_slot_name(self, slot), *owner = NULL;

        if (LK_OBJ_ISINSTANCE(self))
            owner = LK_STRING(lk_obj_get_value_by_cstr(lk_obj_parent(self), "_CLASS"));

        lk_vm_raise_cstr(vm, "%s", lk_check_explain(vm, name, " of ", owner, slot->check, v));
    }
}

void lk_obj_set_value_on_slot(lk_obj_t *self, struct lk_slot *slot, lk_obj_t *v) {
    set_value(self, slot, v, true);
}

// A variable is Nil until it gets a value, but it can only go back to that if its type has a ?
static void check_nil(lk_obj_t *self, struct lk_slot *slot, lk_str_t *k) {
    if (!LK_OBJ_ISINSTANCE(self) && LK_SLOT_GETTYPE(slot) != LK_SLOTTYPE_CFIELDLKOBJ &&
        !lk_check_fits(NIL, slot->check))
        lk_vm_raise_cstr(VM, "%s", lk_check_explain(VM, k, "", NULL, slot->check, NIL));
}

lk_obj_t *lk_obj_assign(lk_obj_t *self, struct lk_slot *slot, lk_str_t *k, lk_obj_t *v) {
    if (slot == NULL && LK_OBJ_ISINSTANCE(self))
        lk_record_raise_no_field(self, k);

    if (slot == NULL)
        lk_vm_raise_cstr(VM, "Cannot assign to undefined slot %s", k);

    if (lk_obj_is_frozen(self))
        lk_vm_raise_cstr(VM, "Cannot change %s, which is frozen", k);

    if (LK_SLOT_CHECKOPTION(slot, LK_SLOTOPTION_READONLY))
        lk_vm_raise_cstr(VM, "Cannot assign to readonly slot %s", k);

    lk_obj_check_reach(self, k);

    if (v == NIL)
        check_nil(self, slot, k);

    lk_obj_set_value_on_slot(self, slot, v);
    v = lk_obj_get_value_from_slot(self, slot);

    // A function in a field is a value like any other, and only runs when it's called
    if (LK_OBJ_ISFUNC(v) && !LK_OBJ_ISINSTANCE(self)) {
        LK_SLOT_SETOPTION(slot, LK_SLOTOPTION_AUTOSEND);
        SETOPT(LK_FUNC(v)->cf.opts, LK_FUNCOASSIGNED);
    }

    return v;
}

static vec_t *get_ancestors(lk_obj_t *self) {
    // A list on a shared view belongs to the type, not to self
    if (!LK_OBJ_OWNSVIEW(self) || self->o.view->ancestors == NULL ||
        self->o.view->ancestors_version != VM->parents_version)
        lk_obj_calc_ancestors(self);

    return LK_OBJ_OWNSVIEW(self) ? self->o.view->ancestors : NULL;
}

int lk_obj_calc_ancestors(lk_obj_t *self) {
    lk_obj_t *cand = NULL, *parent = lk_obj_parent(self);
    vec_t *il, *pars, *newancs = vec_ptr_alloc(), *ol = vec_ptr_alloc();
    int candi, j, k, olc, ilc;

    if (LK_OBJ_OWNSVIEW(self) && LK_OBJ_HASPARENTS(self)) {
        pars = vec_clone(LK_OBJ_PARENTS(self));

    } else {
        pars = vec_ptr_alloc();

        if (parent != NULL)
            vec_ptr_push(pars, parent);
    }

    il = vec_ptr_alloc();
    vec_ptr_push(il, self);
    vec_ptr_push(ol, il);

    for (candi = 0; candi < VEC_COUNT(pars); candi++) {
        vec_t *parancs = get_ancestors(VEC_ATPTR(pars, candi));

        if (parancs == NULL)
            return 0;

        vec_ptr_push(ol, vec_clone(parancs));
    }

    vec_ptr_push(ol, pars);

startover:
    for (candi = 0, olc = VEC_COUNT(ol); candi < olc; candi++) {
        il = VEC_ATPTR(ol, candi);

        if (VEC_COUNT(il) < 1)
            continue;
        cand = VEC_ATPTR(il, 0);

        for (j = 0; j < olc; j++) {
            il = VEC_ATPTR(ol, j);

            for (k = 1, ilc = VEC_COUNT(il); k < ilc; k++) {
                if (cand == VEC_ATPTR(il, k)) {
                    cand = NULL;
                    goto nextcandidate;
                }
            }
        }

        vec_ptr_push(newancs, cand);

        for (j = 0; j < olc; j++) {
            il = VEC_ATPTR(ol, j);

            for (k = 0, ilc = VEC_COUNT(il); k < ilc; k++) {
                if (cand == vec_ptr_get(il, k))
                    vec_ptr_remove(il, k--);
            }
        }

        goto startover;
    nextcandidate:;
    }
    for (j = 0; j < VEC_COUNT(ol); j++)
        vec_free(VEC_ATPTR(ol, j));
    vec_free(ol);

    if (cand == NULL) {
        vec_free(newancs);
        return 0;

    } else {
        // Detach before storing ancestors, since instances share views
        if (!LK_OBJ_OWNSVIEW(self)) {
            self->o.view = view_new(self->o.view, LK_VM(self));
            self->o.view->type = self;
            self->o.view->parent = parent;
        }

        vec_t *oldancs = self->o.view->ancestors;

        if (oldancs != NULL)
            vec_free(oldancs);
        self->o.view->ancestors = newancs;
        self->o.view->ancestors_version = VM->parents_version;
        return 1;
    }
}

static bool is_one_of(const char *name, ...) {
    va_list args;
    bool is_found = false;

    va_start(args, name);

    for (const char *i; !is_found && (i = va_arg(args, const char *)) != NULL;)
        is_found = strcmp(name, i) == 0;

    va_end(args);
    return is_found;
}

// Whether a function only looks at its arguments and gives a result, so that the compact steps can call it without
// making a scope for it. Those of plain values do, except for ones like += that write to where the value came from
static bool is_leaf(lk_obj_t *type, const char *name) {
    lk_vm_t *vm = LK_VM(type);

    if (type == vm->t_obj)
        return is_one_of(
            name, "alloc", "clone", "==", "=", "is?", "_id", "_retrieve", "_slots", "ancestors", "parent", NULL);

    // Library functions ask how many arguments a block takes
    if (type == vm->t_func || type == vm->t_gfunc || type == vm->t_sig)
        return is_one_of(name,
                         "minimum_argument_size",
                         "maximum_argument_size",
                         "result",
                         "signature",
                         "last_argument",
                         "functions",
                         "name",
                         "check",
                         NULL);

    if (type != vm->t_num && type != vm->t_str && type != vm->t_seq && type != vm->t_list && type != vm->t_map &&
        type != vm->t_char)
        return false;

    bool is_update = name[strlen(name) - 1] == '=' && strchr("=<>!", name[0]) == NULL;

    // The one that gives every item as an argument
    bool is_splat = type == vm->t_list && name[0] == '*';

    return !is_update && !is_splat;
}

static lk_cfunc_t *lk_obj_setcfunc(lk_obj_t *self, const char *name, lk_cfunc_lk_t *cfunc, va_list *args) {
    lk_vm_t *vm = LK_VM(self);
    lk_str_t *nameobj = lk_str_share_name(lk_str_new_from_cstr(vm, name));
    lk_cfunc_t *cfuncobj = lk_cfunc_new(vm, cfunc, 0, 0);

    if (has_data(self))
        cfuncobj->native = self->o.view->native;

    cfuncobj->is_leaf = is_leaf(self, name);

    struct lk_slot *slot = lk_obj_getslot(self, LK_OBJ(nameobj));

    if (slot != NULL) {
        lk_obj_t *old = lk_obj_get_value_from_slot(self, slot);

        if (LK_OBJ_ISFUNC(old)) {
            old = LK_OBJ(lk_func_combine(LK_FUNC(old), LK_FUNC(cfuncobj)));
        }
        lk_obj_set_value_on_slot(self, slot, old);

    } else {
        slot = lk_obj_setslot(self, LK_OBJ(nameobj), vm->t_func, LK_OBJ(cfuncobj));
    }
    LK_SLOT_SETOPTION(slot, LK_SLOTOPTION_AUTOSEND);

    if (lk_check_for_name(vm->core, nameobj, vm->t_obj) == vm->t_answer)
        cfuncobj->cf.result = lk_obj_add_ref(LK_OBJ(cfuncobj), vm->t_bool);

    for (int i = 0;; i++) {
        lk_obj_t *arg = va_arg(*args, lk_obj_t *);

        if (arg == NULL) {
            cfuncobj->cf.minargc = cfuncobj->cf.maxargc = i;
            break;
        }
        if (arg == (lk_obj_t *)-1) {
            cfuncobj->cf.maxargc = INT_MAX;
            break;
        }
        vec_ptr_set(cfuncobj->cf.sigs, i, lk_sig_new(vm, NULL, arg));
    }
    return cfuncobj;
}

void lk_obj_set_cfunc_lk(lk_obj_t *self, const char *name, lk_cfunc_lk_t *cfunc, ...) {
    va_list args;
    va_start(args, cfunc);
    lk_obj_setcfunc(self, name, cfunc, &args);
    va_end(args);
}

void lk_obj_set_cfunc_creturn(lk_obj_t *self, const char *name, ...) {
    va_list args;
    va_start(args, name);
    lk_obj_setcfunc(self, name, va_arg(args, lk_cfunc_lk_t *), &args)->cc = LK_CFUNC_CC_CRETURN;
    va_end(args);
}

void lk_obj_set_cfunc_cvoid(lk_obj_t *self, const char *name, ...) {
    va_list args;
    va_start(args, name);
    lk_obj_setcfunc(self, name, va_arg(args, lk_cfunc_lk_t *), &args)->cc = LK_CFUNC_CC_CVOID;
    va_end(args);
}

// Says what the methods with these names give, like the -> of a function in Madi. That's for madi check and whoever
// reads the documentation. Only debug builds check that it's true
void lk_obj_set_cfunc_result(lk_obj_t *self, lk_obj_t *result, ...) {
    va_list names;
    const char *name;

    va_start(names, result);

    while ((name = va_arg(names, const char *)) != NULL) {
        struct lk_slot *slot = lk_obj_getslot(self, LK_OBJ(lk_str_new_from_cstr(VM, name)));
        lk_func_t *func = slot != NULL ? LK_FUNC(lk_obj_get_value_from_slot(self, slot)) : NULL;

        if (func == NULL)
            BUG("Only a method that's there can say what it gives");

        if (LK_OBJ_ISGFUNC(LK_OBJ(func))) {
            VEC_EACH_PTR(LK_GFUNC(func)->funcs, i, f, LK_FUNC(f)->cf.result = lk_obj_add_ref(f, result));

        } else {
            func->cf.result = lk_obj_add_ref(LK_OBJ(func), result);
        }
    }

    va_end(names);
}

// info
// The slot can be shared by 'as' or changed by hand. C reads the data of whatever is a List, so a type
// that needs data which self doesn't have isn't its type. Everything that asks for a type relies on this
static lk_obj_t *get_type_slot(lk_obj_t *self) {
    lk_slots_t *slots = self->o.slots;
    struct lk_slot *slot = slots != NULL && slots->layout->type_at >= 0 ? &slots->items[slots->layout->type_at] : NULL;
    lk_obj_t *type = slot != NULL ? lk_obj_get_value_from_slot(self, slot) : NULL;

    return type != NULL && type != VM->t_nil && !lacks_data_of(self, type) ? type : NULL;
}

// Instances share a view with the native type that they're made from, so the view alone can't tell
// a dog from any other object. That's what the _type slot is for. Returns the main parent when there are many
lk_obj_t *lk_obj_parent(lk_obj_t *self) {
    lk_obj_t *type;

    if (LK_OBJ_OWNSVIEW(self)) {
        if (LK_OBJ_HASPARENTS(self))
            return VEC_COUNT(LK_OBJ_PARENTS(self)) > 0 ? vec_ptr_get(LK_OBJ_PARENTS(self), -1) : NULL;

        return self->o.view->parent;
    }

    // Slots on a scope are variables, which are free to be named _type
    if (!LK_OBJ_ISSCOPE(self) && (type = get_type_slot(self)) != NULL)
        return type;

    return self->o.view->type;
}

// Returns the native type if it's unrelated to the _type slot, which happens after using 'as'
static lk_obj_t *get_foreign_view_type(lk_obj_t *self) {
    lk_obj_t *view_type = self->o.view->type;
    lk_obj_t *type;

    if (view_type == NULL || view_type == self || (type = get_type_slot(self)) == NULL)
        return NULL;
    if (type->o.view == self->o.view || lk_obj_isa(type, view_type))
        return NULL;

    return view_type;
}

void lk_lookup_init(struct lk_lookup *self, lk_obj_t *start, bool is_view_first, bool is_climbing) {
    self->at = start;
    self->ancestors = NULL;
    self->ancestor_at = 0;
    self->is_view_first = is_view_first;
    self->is_climbing = is_climbing;
}

lk_obj_t *lk_lookup_next(struct lk_lookup *self) {
    lk_obj_t *at = self->at;

    if (self->ancestors != NULL) {
        if (++self->ancestor_at >= VEC_COUNT(self->ancestors))
            return NULL;

        return VEC_ATPTR(self->ancestors, self->ancestor_at);
    }

    if (LK_OBJ_ISSCOPE(at)) {
        if (self->is_climbing && LK_SCOPE(at)->parent != NULL)
            return self->at = LK_OBJ(LK_SCOPE(at)->parent);

    } else if (self->is_view_first) {
        self->is_view_first = false;
        lk_obj_t *view_type = get_foreign_view_type(at);

        if (view_type != NULL)
            return view_type;
    }

    if (LK_OBJ_OWNSVIEW(at) && LK_OBJ_HASPARENTS(at) && (self->ancestors = get_ancestors(at)) != NULL)
        return lk_lookup_next(self);

    return self->at = lk_obj_parent(at);
}

int lk_obj_isa(lk_obj_t *self, lk_obj_t *t) {
    struct lk_lookup lookup;
    int dist = 1;

    lk_lookup_init(&lookup, self, false, false);

    for (lk_obj_t *o = self; o != NULL; o = lk_lookup_next(&lookup), dist++) {
        if (o == t)
            return dist;
    }

    lk_obj_t *view_type = get_foreign_view_type(self);

    return view_type != NULL ? lk_obj_isa(view_type, t) : 0;
}

struct lk_slot *lk_obj_getslot(lk_obj_t *self, lk_obj_t *k) {
    lk_slots_t *slots = self->o.slots;

    return slots != NULL && slots->layout->count > 0 ? lk_slots_get(slots, k, lk_obj_hash_code(k)) : NULL;
}

// Names from the code share their characters, and most are right where they belong
struct lk_slot *lk_obj_get_slot_hashed(lk_obj_t *self, lk_obj_t *k, uint32_t hash) {
    return self->o.slots != NULL ? lk_slots_get(self->o.slots, k, hash) : NULL;
}

// Makes lookup_version go up when it's gone, or when it changes where lookups end
void lk_obj_watch(lk_obj_t *self) {
    self->o.mark.is_watched = true;

    if (self->o.slots != NULL)
        self->o.slots->is_watched = true;
}

// Also goes past where something was found, since that decides what the parents of a type are
void lk_obj_watch_all(lk_obj_t *self) {
    struct lk_lookup lookup;

    lk_lookup_init(&lookup, self, true, false);

    for (lk_obj_t *i = self; i != NULL; i = lk_lookup_next(&lookup)) {
        // Others with the same view only have the rest in common
        if (i != self || LK_OBJ_OWNSVIEW(self))
            lk_obj_watch(i);
    }

    lk_obj_watch(LK_OBJ(self->o.view));
}

// Same as lk_obj_find_slot without climbing, but remembers where it was found
struct lk_slot *lk_obj_find_cached(lk_obj_t *self, lk_instr_t *msg, lk_obj_t **owner) {
    struct lk_cache *cache = &msg->cache;
    lk_vm_t *vm = VM;
    lk_obj_t *type = NULL;

    // What it has itself is different for each
    if (self->o.slots != NULL) {
        lk_layout_t *layout = self->o.slots->layout;
        int index = msg->own_index;

        if (msg->own != layout) {
            index = lk_layout_find(layout, msg->v, lk_instr_get_name_hash(msg));

            // One that isn't shared can change
            if (!layout->is_own) {
                msg->own = layout;
                msg->own_index = index;
            }
        }

        struct lk_slot *slot = index >= 0 ? &self->o.slots->items[index] : NULL;

        if (slot != NULL) {
            *owner = self;
            return slot;
        }

        if (!LK_OBJ_OWNSVIEW(self) && !LK_OBJ_ISSCOPE(self))
            type = get_type_slot(self);
    }

    if (cache->version == vm->lookup_version && cache->view == self->o.view && cache->type == type) {
        *owner = cache->owner;
        return cache->slot;
    }

    struct lk_lookup lookup;
    struct lk_slot *slot = NULL;
    lk_obj_t *at;

    lk_lookup_init(&lookup, self, true, false);

    while (slot == NULL && (at = lk_lookup_next(&lookup)) != NULL)
        slot = lk_obj_getslot(at, msg->v);

    if (slot == NULL)
        return NULL;

    *owner = at;
    lk_obj_watch_all(self);

    // The view can be a new one by now, if the parents weren't in order yet
    *cache = (struct lk_cache){self->o.view, type, at, slot, vm->lookup_version};
    return slot;
}

// Same as lk_obj_isa for something other than the type itself
bool lk_obj_isa_cached(lk_obj_t *self, lk_obj_t *t, struct lk_typecache *cache) {
    lk_obj_t *type =
        self->o.slots != NULL && !LK_OBJ_OWNSVIEW(self) && !LK_OBJ_ISSCOPE(self) ? get_type_slot(self) : NULL;

    if (cache->version == VM->lookup_version && cache->view == self->o.view && cache->type == type)
        return cache->is_type;

    bool is_type = lk_obj_isa(self, t) != 0;

    lk_obj_watch_all(self);

    // The types can be the same while what was asked for is one of the things that share the view
    if (!LK_OBJ_OWNSVIEW(self))
        *cache = (struct lk_typecache){self->o.view, type, VM->lookup_version, is_type};

    return is_type;
}

struct lk_slot *lk_obj_get_slot_from_any(lk_obj_t *self, lk_obj_t *k) {
    return lk_obj_find_slot(self, k, true, NULL);
}

struct lk_slot *lk_obj_find_slot(lk_obj_t *self, lk_obj_t *k, bool is_climbing, lk_obj_t **owner) {
    struct lk_lookup lookup;

    lk_lookup_init(&lookup, self, false, is_climbing);

    for (lk_obj_t *o = self; o != NULL; o = lk_lookup_next(&lookup)) {
        struct lk_slot *slot = lk_obj_getslot(o, k);

        if (slot != NULL) {
            if (owner != NULL)
                *owner = o;

            return slot;
        }
    }

    return NULL;
}

// For fields made in C, which are places in the data of an object
lk_obj_t *lk_obj_get_cfield(lk_obj_t *self, struct lk_slot *slot) {
    lk_obj_t *v = *(lk_obj_t **)((ptrdiff_t)self + slot->value.coffset);

    return v != NULL ? v : VM->t_nil;
}

uint32_t lk_obj_hash_code(const void *k) {
    return (uint32_t)vec_hc(VEC(k));
}

int lk_obj_key_cmp(const void *self, const void *other) {
    if (VEC(self)->first == VEC(other)->first && VEC_COUNT(VEC(self)) == VEC_COUNT(VEC(other)))
        return 0;

    return !VEC_EQ(VEC(self), VEC(other));
}
