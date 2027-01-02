#include "lib.h"
#include "task.h"
#include <stdarg.h>

// pointer tagging: lowest bit of parent ptr used as multi-parent flag
_Static_assert(_Alignof(madi_obj_t) >= 2, "madi_obj_t must be at least 2-byte aligned for pointer tagging");

// ext map - types
void madi_obj_type_init(madi_vm_t *vm) {
    madi_obj_t *o = vm->t_obj = mem_alloc(sizeof(madi_obj_t));
    o->o.vm = vm;
    o->o.view = mem_alloc(sizeof(madi_view_t));
    memset(o->o.view, 0, sizeof(madi_view_t));
    o->o.view->size = sizeof(madi_obj_t);
    vec_ptr_push(o->o.view->ancestors = vec_ptr_alloc(), o);
    o->o.view->type = o;
    o->o.view->native = o;
}

static vec_t *get_ancestors(madi_obj_t *self);
static madi_obj_t *get_type_slot(madi_obj_t *self);

// Some types made in C only have slots like any other object
static bool has_data(madi_obj_t *self) {
    return self->o.view->size > sizeof(madi_obj_t);
}

// C reads the data of a List where a List is needed, and it can't be added later
static bool lacks_data_of(madi_obj_t *self, madi_obj_t *type) {
    return has_data(type) && !madi_obj_has_data_of(self, type->o.view->native);
}

// A function in a slot gets called by its name, unless that has a type like Function. return leaves it either way
void madi_obj_name_func(struct madi_slot *slot, madi_obj_t *func, madi_str_t *comment, bool is_called) {
    if (is_called)
        MADI_SLOT_SET_OPTION(slot, MADI_SLOT_OPTION_AUTOSEND);

    // The type of all functions isn't one to leave, and new ones get what it says
    if (MADI_OBJ_IS_ITSELF(func))
        return;

    madi_func_set_assigned(MADI_FUNC(func));

    if (!madi_obj_is_frozen(func))
        MADI_FUNC(func)->cf.doc = comment;
}

// In older recordings, a name called its function whatever its type was, and an argument without one gave it
bool madi_obj_has_loose_functions(madi_vm_t *vm, madi_scope_t *scope) {
    return vm->has_loose_functions && scope->world != NULL && scope->world->has_loose_functions;
}

// Whether the name of a variable with this type calls the function v. If the function itself fits, it's what was asked
// for. Otherwise the type is about what it gives
static bool is_called_by_name(madi_scope_t *local, madi_obj_t *check, bool is_kept, madi_obj_t *v) {
    madi_vm_t *vm = MADI_VM_OF(local);

    // One that was started with ~ is about what it gives
    if (check == vm->t_answer || madi_obj_has_loose_functions(vm, local) || (madi_task_of(v) != NULL && !is_kept))
        return true;

    return check == NULL || check == vm->t_obj ? !is_kept : !madi_check_fits(v, check);
}

// Same function, with what the type of its name says about what it gives
madi_obj_t *madi_obj_give_type(madi_scope_t *local, madi_str_t *k, madi_obj_t *check, madi_obj_t *v) {
    madi_vm_t *vm = MADI_VM_OF(local);

    if (check == NULL || check == vm->t_obj || check == vm->t_answer || madi_task_of(v) != NULL ||
        madi_check_fits(v, check))
        return v;

    if (madi_obj_has_loose_functions(vm, local))
        madi_vm_raise_cstr(vm, "%s", madi_check_explain(vm, k, "", NULL, check, v));

    // The ? of its name says that and more
    if (madi_check_for_name(local, k, vm->t_obj) == vm->t_answer)
        return MADI_OBJ(madi_func_make_answer(MADI_FUNC(v)));

    if (!madi_func_takes(MADI_FUNC(v), 0))
        madi_vm_raise_cstr(
            vm,
            "%s has to give %s by its name alone, and this function needs arguments. Write its type with "
            "->, as in %s := { a -> Integer | ... }, or %s : Function to keep it",
            k,
            madi_check_describe_check(check),
            k,
            k);

    return MADI_OBJ(madi_func_make_giving(MADI_FUNC(v), check, k));
}

// ext map - funcs
static struct madi_slot *
set_slot(madi_obj_t *self, madi_obj_t *k, madi_obj_t *check, madi_obj_t *v, bool is_kept, int options);

static madi_obj_t *
define(madi_obj_t *self, madi_scope_t *local, madi_obj_t *k, madi_obj_t *check, madi_obj_t *v, bool is_typed) {
    if (MADI_OBJ_IS_SCOPE(self) && madi_scope_is_reserved(MADI_STR(k)))
        madi_vm_raise_cstr(MADI_VM, "Cannot define %s, which is reserved", k);

    // A text in the code is the same one every time
    if (self->o.view == MADI_VM->t_str->o.view && self != MADI_VM->t_str && !MADI_VM->has_loose_text)
        madi_vm_raise_cstr(MADI_VM, "A text never changes, so it cannot have a %s", k);

    bool is_done = madi_made_is_done(self, local->caller->current);

    if (self->o.slots != NULL && madi_obj_get_slot(self, k) != NULL) {
        if (is_done)
            return madi_obj_get_value_from_slot(self, madi_obj_get_slot(self, k));

        madi_vm_raise_cstr(MADI_VM, "Cannot redefine %s", k);
    }

    // Someone may want to know what the program does with another value
    if (MADI_OBJ_IS_SCOPE(self) && MADI_SCOPE(self)->given != NULL) {
        madi_obj_t *given = madi_map_get(MADI_SCOPE(self)->given, k);

        if (given != NULL)
            v = given;
    }

    check = madi_check_for_name(local, MADI_STR(k), check);

    bool is_called = MADI_OBJ_IS_CALLABLE(v) && is_called_by_name(local, check, is_typed, v);
    int options = (is_typed && check == MADI_VM->t_obj ? MADI_SLOT_OPTION_KEEPS : 0) |
                  (is_called ? MADI_SLOT_OPTION_AUTOSEND : 0);

    if (is_called)
        v = madi_obj_give_type(local, MADI_STR(k), check, v);

    struct madi_slot *slot = set_slot(self, k, check, v, true, options);

    v = madi_obj_get_value_from_slot(self, slot);

    if (MADI_OBJ_IS_CALLABLE(v))
        madi_obj_name_func(slot, v, local->caller->current->prev->comment, is_called);

    return v;
}

// Older recordings are from when x : Integer was Nil until it got a value, and when records and lists were shown with
// other marks between what's in them
bool madi_obj_has_old_marks(madi_vm_t *vm, madi_scope_t *scope) {
    if (!vm->has_loose_marks)
        return false;

    // What shows a value can be in a file of the library, which is a world of its own
    for (; scope != NULL; scope = scope->caller) {
        if (scope->world != NULL && scope->world->has_loose_marks)
            return true;
    }

    return false;
}

// x : Integer
static void Ddefine_obj_str_obj(madi_obj_t *self, madi_scope_t *local) {
    madi_obj_t *v = define(self, local, MADI_ARG(0), MADI_ARG(1), MADI_NIL, true);
    struct madi_slot *slot = madi_obj_get_slot(self, MADI_ARG(0));

    if (v == MADI_NIL && slot != NULL && MADI_SLOT_GET_TYPE(slot) == MADI_SLOT_TYPE_OBJ &&
        !madi_check_fits(MADI_NIL, slot->check) && !madi_obj_has_old_marks(MADI_VM, local))
        MADI_SLOT_SET_TYPE(slot, MADI_SLOT_TYPE_EMPTY);

    MADI_RETURN(v);
}

noreturn void madi_obj_raise_empty(madi_vm_t *vm, madi_obj_t *name, struct madi_slot *slot) {
    madi_vm_raise_cstr(vm,
                       "%s has no value yet. Give it %s first, or put a ? after its type if it can be Nil",
                       name,
                       madi_check_describe_check(slot->check));
}

static void Ddefine_and_assignB_obj_str_obj(madi_obj_t *self, madi_scope_t *local) {
    if (MADI_ARG(1) == MADI_NIL &&
        madi_check_for_name(local, MADI_STR(MADI_ARG(0)), MADI_VM->t_obj) == MADI_VM->t_answer)
        madi_vm_raise_cstr(
            MADI_VM, "%s", madi_check_explain(MADI_VM, MADI_STR(MADI_ARG(0)), "", NULL, MADI_VM->t_answer, MADI_NIL));

    MADI_RETURN(define(self, local, MADI_ARG(0), MADI_VM->t_obj, MADI_ARG(1), false));
}

static void Ddefine_and_assignB_obj_str_obj_obj(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(define(self, local, MADI_ARG(0), MADI_ARG(1), MADI_ARG(2), true));
}

// x : Integer = Nil
static void Ddeclare_and_assignB_obj_str_obj_obj(madi_obj_t *self, madi_scope_t *local) {
    if (MADI_ARG(2) == MADI_NIL && !madi_check_fits(MADI_NIL, MADI_ARG(1)))
        madi_vm_raise_cstr(
            MADI_VM, "%s", madi_check_explain(MADI_VM, MADI_STR(MADI_ARG(0)), "", NULL, MADI_ARG(1), MADI_NIL));

    MADI_GOTO(Ddefine_and_assignB_obj_str_obj_obj);
}

static void DassignB_obj_str_obj(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(madi_obj_assign(self, madi_obj_get_slot(self, MADI_ARG(0)), MADI_STR(MADI_ARG(0)), MADI_ARG(1), false));
}

struct define_part {
    madi_obj_t *self;
    madi_scope_t *local;
};

static void define_part(void *data, madi_str_t *name, madi_obj_t *check, madi_obj_t *v, bool is_typed) {
    struct define_part *to = data;
    madi_vm_t *vm = MADI_VM_OF(name);

    // A name like open? says that by itself
    if (check == NULL || check == vm->t_answer)
        check = vm->t_obj;

    // Nobody needs it, and there can be more than one
    if (vec_str_cmp_cstr(MADI_SEQ_DATA(name), "_") != 0)
        define(to->self, to->local, MADI_OBJ(name), check, v, is_typed);
}

// [name, sum] := list, where the parser makes a function of what's on the left
static void take_apart_obj_f_obj(madi_obj_t *self, madi_scope_t *local) {
    struct define_part to = {.self = self, .local = local};

    madi_func_take_apart(MADI_FUNC(MADI_ARG(0)), MADI_ARG(1), define_part, &to);
    MADI_RETURN(MADI_ARG(1));
}

static void Did_obj(madi_obj_t *self, madi_scope_t *local) {
    self = madi_record_get_whole(self);

    // Counted instead of using the address, so that a program gives the same numbers every time
    if (self->o.mark.id == 0) {
        if (MADI_VM->last_id == UINT32_MAX)
            madi_vm_raise_cstr(MADI_VM, "Too many objects were numbered");

        self->o.mark.id = ++MADI_VM->last_id;

        // The next one gets another number now
        MADI_VM->has_changed = true;
    }

    MADI_RETURN(madi_num_new_from_int(MADI_VM, self->o.mark.id));
}

static void eq_obj_obj(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(self == MADI_ARG(0) ? MADI_TRUE : MADI_FALSE);
}

// A lens shows the same object
static void is_same_obj_obj(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(madi_record_get_whole(self) == madi_record_get_whole(MADI_ARG(0)) ? MADI_TRUE : MADI_FALSE);
}

static void Dretrieve_obj_str(madi_obj_t *self, madi_scope_t *local) {
    struct madi_slot *slot = madi_obj_find_slot(self, MADI_ARG(0), local->is_bare, NULL);

    if (slot != NULL)
        MADI_RETURN(madi_obj_get_value_from_slot(self, slot));
    else
        MADI_RETURN(MADI_NIL);
}

// What the ones of a type have by this name
static void Dmember_obj_str(madi_obj_t *self, madi_scope_t *local) {
    struct madi_slot *slot = madi_obj_find_member(self, MADI_ARG(0), NULL);

    if (slot != NULL)
        MADI_RETURN(madi_obj_get_value_from_slot(self, slot));
    else
        MADI_RETURN(MADI_NIL);
}

// For names that are only known while running, such as the fields in JSON
static void Dset_slot_obj_str_obj(madi_obj_t *self, madi_scope_t *local) {
    if (MADI_OBJ_IS_INSTANCE(self))
        madi_vm_raise_cstr(MADI_VM, "Cannot change which fields a record has");

    madi_obj_set_slot(self, madi_obj_clone(MADI_ARG(0)), MADI_VM->t_obj, MADI_ARG(1));
    MADI_RETURN(MADI_ARG(1));
}

static void Dself_obj(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(self);
}

// True for List, and not for a list
static void is_itself_obj(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(MADI_OBJ_IS_ITSELF(self) ? MADI_TRUE : MADI_FALSE);
}

static void Dslots_obj(madi_obj_t *self, madi_scope_t *local) {
    madi_list_t *slots = madi_list_new(MADI_VM);

    if (self->o.slots != NULL) {
        // The slots still need their own names
        MADI_SLOTS_EACH(self->o.slots, name, slot, vec_ptr_push(MADI_SEQ_DATA(slots), madi_obj_clone(name)));
    }
    MADI_RETURN(slots);
}

static void Dalloc_obj(madi_obj_t *self, madi_scope_t *local) {
    madi_obj_t *result = madi_obj_alloc(self);

    // Nothing can refuse the first name of a new object, unless it's a record
    if (result->o.slots == NULL && !MADI_OBJ_IS_RECORD(result) && !MADI_OBJ_IS_SCOPE(result)) {
        result->o.slots = madi_slots_alloc(MADI_VM);
        *madi_slots_set(result->o.slots, MADI_VM, MADI_OBJ(MADI_VM->str_type)) =
            (struct madi_slot){.check = MADI_VM->t_obj, .value.obj = madi_obj_add_ref(result, self)};

    } else {
        madi_obj_set_slot(result, MADI_OBJ(MADI_VM->str_type), MADI_VM->t_obj, self);
    }

    MADI_RETURN(result);
}

// Records only have the fields of their type
static void check_open(madi_obj_t *self) {
    if (MADI_OBJ_IS_INSTANCE(self))
        madi_vm_raise_cstr(MADI_VM, "Cannot change which fields a record has");
}

// Only for the library. What a program makes has its parents in front, as in type(Comparable) { ... }
static void Dalso_obj_obj(madi_obj_t *self, madi_scope_t *local) {
    check_open(self);

    if (!madi_made_is_done(self, local->caller->current))
        madi_obj_extend(self, MADI_ARG(0));

    MADI_RETURN(self);
}

static void ancestor_obj_obj(madi_obj_t *self, madi_scope_t *local) {
    bool is_type =
        MADI_OBJ_IS_LIMIT(MADI_ARG(0)) ? madi_check_fits(self, MADI_ARG(0)) : MADI_OBJ_IS_TYPE(self, MADI_ARG(0));
    MADI_RETURN(is_type ? MADI_VM->t_true : MADI_VM->t_false);
}

static void ancestors_obj(madi_obj_t *self, madi_scope_t *local) {
    vec_t *ancestors = get_ancestors(self);

    if (ancestors != NULL) {
        MADI_RETURN(madi_list_new_from_darray(MADI_VM, ancestors));

    } else {
        madi_vm_raise_cstr(MADI_VM, "Cannot put the parents in order");
    }
}

static void clone_obj(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(madi_obj_clone(self));
}

static void do_obj_f(madi_obj_t *self, madi_scope_t *local);
static void extend_obj_f(madi_obj_t *self, madi_scope_t *local) {
    madi_lfunc_t *block = madi_func_check_madi_code(MADI_ARG(0));

    if (madi_made_is_done(self, block->first))
        MADI_RETURN(self);

    // In the basics a dot is for the type and for what's made from it. Something like JSON is only an object
    if (local->caller->origin == MADI_ORIGIN_BASICS ? !madi_record_is_members(self, block)
                                                    : !MADI_OBJ_IS_ITSELF(self)) {
        if (local->caller->origin == MADI_ORIGIN_PROGRAM && !MADI_OBJ_IS_SCOPE(self))
            madi_vm_raise_cstr(MADI_VM, "extend adds methods to a type, and %s isn't one", madi_check_describe(self));

        MADI_GOTO(do_obj_f);
        return;
    }

    madi_record_extend(self, block, local);
    MADI_RETURN(self);
}

static void do_obj_f(madi_obj_t *self, madi_scope_t *local) {
    madi_lfunc_t *lf = madi_func_check_madi_code(MADI_ARG(0));
    madi_scope_t *fr = madi_scope_new(MADI_VM);
    fr->first = fr->next = lf->first;
    fr->receiver = fr->self = self;
    fr->func = MADI_OBJ(lf);
    fr->type = MADI_SCOPE_TYPE_DO;

    // Without an end it would use up all the memory
    if (++fr->do_depth > 10000)
        madi_vm_raise_cstr(MADI_VM, "Too many things inside of each other");

    fr->return_to = local->return_to;
    fr->parent = lf->scope;
    fr->world = lf->scope->world;
    madi_scope_stay_in(fr, lf->scope);
    madi_obj_add_ref(MADI_OBJ(fr), self);
    MADI_VM->go_on = fr;
}

static void Dimport_obj_obj(madi_obj_t *self, madi_scope_t *local) {
    check_open(self);
    madi_obj_copy_slots(self, MADI_ARG(0));
    MADI_RETURN(self);
}

// Fields made in C are places in the data of an object
static bool has_cfields(madi_obj_t *self) {
    if (self->o.slots != NULL) {
        MADI_SLOTS_EACH(self->o.slots, name, slot, {
            if (MADI_SLOT_GET_TYPE(slot) == MADI_SLOT_TYPE_CFIELD)
                return true;
        });
    }

    return false;
}

// Older recordings have as for all objects. It gave another object with the same slots
static void Das_obj_obj(madi_obj_t *self, madi_scope_t *local) {
    if (MADI_OBJ_IS_RECORD(self) || MADI_OBJ_IS_RECORD(MADI_ARG(0)))
        madi_vm_raise_cstr(MADI_VM, "A record cannot become another type");

    madi_obj_t *result = madi_obj_alloc(MADI_ARG(0));

    // The slots are shared, so they have to work for both
    if (lacks_data_of(result, self) && has_cfields(self))
        madi_vm_raise_cstr(MADI_VM, "Cannot use %s as %s", madi_check_describe(self), madi_check_describe(MADI_ARG(0)));

    if (result->o.slots != NULL) {
        madi_slots_free(result->o.slots);
        result->o.slots = NULL;
    }
    if (self->o.slots != NULL)
        result->o.slots = madi_slots_retain(self->o.slots);

    // Changing one of them changes both
    result->o.made = self->o.made;

    MADI_RETURN(result);
}

static void parents_obj(madi_obj_t *self, madi_scope_t *local) {
    if (MADI_OBJ_OWNS_VIEW(self) && MADI_OBJ_HAS_PARENTS(self)) {
        MADI_RETURN(madi_list_new_from_darray(MADI_VM, MADI_OBJ_PARENTS(self)));

    } else {
        madi_list_t *ret = madi_list_new(MADI_VM);
        madi_obj_t *parent = madi_obj_parent(self);

        if (parent != NULL)
            vec_ptr_push(MADI_SEQ_DATA(ret), parent);

        MADI_RETURN(ret);
    }
}

static void parent_obj(madi_obj_t *self, madi_scope_t *local) {
    madi_obj_t *parent = madi_obj_parent(self);
    MADI_RETURN(parent != NULL ? parent : MADI_NIL);
}

// Changes some of what a scope has, as in Core.with { .write := ... }. Records have their own
static void with_obj_f(madi_obj_t *self, madi_scope_t *local) {
    if (!MADI_OBJ_IS_SCOPE(self)) {
        if (!MADI_OBJ_IS_ITSELF(self))
            madi_vm_raise_cstr(MADI_VM, "Only a record has with, and this is %s", madi_check_describe(self));

        if (self == MADI_VM->t_obj)
            madi_vm_raise_cstr(MADI_VM, "There is no Object.with. To make a type, write Dog := type { name : String }");

        madi_record_raise_is_type(self);
    }

    madi_obj_t *result = madi_obj_alloc(self);

    madi_obj_set_slot(result, MADI_OBJ(MADI_VM->str_type), MADI_VM->t_obj, self);
    do_obj_f(madi_obj_add_ref(MADI_OBJ(local), result), local);
}

void madi_obj_lib_init(madi_vm_t *vm) {
    madi_obj_t *obj = vm->t_obj, *str = vm->t_str, *f = vm->t_func;
    madi_global_set("Object", obj);
    madi_obj_set_cfunc_madi(obj, ".", Dself_obj, NULL);
    madi_obj_set_cfunc_madi(obj, ":", Ddefine_obj_str_obj, str, obj, NULL);
    madi_obj_set_cfunc_madi(obj, ":=", Ddefine_and_assignB_obj_str_obj, str, obj, NULL);
    madi_func_set_basic(obj, ":=", MADI_BASIC_DEFINE, false);
    madi_obj_set_cfunc_madi(obj, ":=", Ddeclare_and_assignB_obj_str_obj_obj, str, obj, obj, NULL);
    madi_obj_set_cfunc_madi(vm->t_scope, "[]:=", take_apart_obj_f_obj, f, obj, NULL);
    madi_obj_set_cfunc_madi(obj, "=", DassignB_obj_str_obj, str, obj, NULL);
    madi_obj_set_cfunc_madi(obj, "_id", Did_obj, NULL);
    madi_obj_set_cfunc_madi(obj, "==", eq_obj_obj, obj, NULL);
    madi_obj_set_cfunc_madi(obj, "same_object?", is_same_obj_obj, obj, NULL);
    madi_obj_set_cfunc_madi(obj, "_retrieve", Dretrieve_obj_str, str, NULL);
    madi_obj_set_cfunc_madi(obj, "_member", Dmember_obj_str, str, NULL);
    madi_obj_set_cfunc_madi(obj, "_set_slot", Dset_slot_obj_str_obj, str, obj, NULL);
    madi_obj_set_cfunc_madi(obj, "_slots", Dslots_obj, NULL);
    madi_obj_set_cfunc_madi(obj, "_itself?", is_itself_obj, NULL);
    madi_obj_set_cfunc_madi(obj, "_alloc", Dalloc_obj, NULL);
    madi_obj_set_cfunc_madi(obj, "_as", Das_obj_obj, obj, NULL);
    madi_obj_set_cfunc_madi(obj, "_also", Dalso_obj_obj, obj, NULL);
    madi_obj_set_cfunc_madi(obj, "ancestor?", ancestor_obj_obj, obj, NULL);
    madi_obj_set_cfunc_madi(obj, "ancestors", ancestors_obj, NULL);
    madi_obj_set_cfunc_madi(obj, "clone", clone_obj, NULL);
    madi_obj_set_cfunc_madi(obj, "do", do_obj_f, f, NULL);
    madi_obj_set_cfunc_madi(obj, "extend", extend_obj_f, f, NULL);
    madi_obj_set_cfunc_madi(obj, "_import", Dimport_obj_obj, obj, NULL);
    madi_obj_set_cfunc_madi(obj, "is?", ancestor_obj_obj, obj, NULL);
    madi_obj_set_cfunc_madi(obj, "parents", parents_obj, NULL);
    madi_obj_set_cfunc_madi(obj, "parent", parent_obj, NULL);

    // The same for a record that can have a field with that name
    madi_obj_set_cfunc_madi(obj, "_parent", parent_obj, NULL);
    madi_obj_set_cfunc_madi(obj, "with", with_obj_f, f, NULL);

    // What they give
    madi_obj_set_cfunc_result(obj, vm->t_bool, "==", "same_object?", "ancestor?", "is?", NULL);
    madi_obj_set_cfunc_result(obj, vm->t_list, "ancestors", "parents", "_slots", NULL);
}

// new
static madi_view_t *view_new(madi_view_t *proto, madi_vm_t *vm) {
    madi_view_t *tag = mem_alloc(sizeof(madi_view_t));

    memcpy(tag, proto, sizeof(madi_view_t));
    tag->o.vm = vm;
    tag->o.view = vm->t_view != NULL ? MADI_VIEW(vm->t_view) : NULL;
    memset(&tag->o.mark, 0, sizeof(tag->o.mark));
    tag->type = NULL;
    tag->ancestors = NULL;

    if (vm->gc != NULL)
        madi_gc_add_view(vm->gc, tag);

    return tag;
}

madi_obj_t *madi_obj_alloc_type(madi_obj_t *parent, size_t s) {
    madi_vm_t *vm = MADI_VM_OF(parent);
    madi_obj_t *self = mem_alloc(s);
    madi_view_t *tag = view_new(parent->o.view, vm);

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
        madi_gc_add(vm->gc, self);

    return self;
}

// Data is copied from source, which can be the parent or one of its instances
static madi_obj_t *alloc_from(madi_obj_t *parent, madi_obj_t *source) {
    madi_vm_t *vm = MADI_VM_OF(parent);
    madi_obj_t *self = mem_alloc(parent->o.view->size);

    self->o.vm = vm;
    self->o.made = vm->moment;
    self->o.view = parent->o.view;

    if (parent->o.view->alloc_func != NULL)
        parent->o.view->alloc_func(self, source);

    if (vm->gc != NULL)
        madi_gc_add(vm->gc, self);

    return self;
}

// For a type that only has slots to fill in
madi_obj_t *madi_obj_alloc_with(madi_obj_t *parent, madi_slots_t *slots) {
    madi_vm_t *vm = MADI_VM_OF(parent);
    madi_obj_t *self = mem_alloc(parent->o.view->size);

    self->o.vm = vm;
    self->o.made = vm->moment;
    self->o.view = parent->o.view;
    self->o.slots = slots;
    madi_gc_add(vm->gc, self);
    return self;
}

madi_obj_t *madi_obj_alloc(madi_obj_t *parent) {
    return alloc_from(parent, parent);
}

madi_obj_t *madi_obj_clone(madi_obj_t *self) {
    // Most values are just their data
    if (self->o.slots == NULL && !MADI_OBJ_OWNS_VIEW(self))
        return alloc_from(self->o.view->type, self);

    madi_obj_t *view_type = self->o.view->type;
    madi_obj_t *type = MADI_OBJ_IS_SCOPE(self) ? NULL : get_type_slot(self);
    madi_obj_t *result = alloc_from(MADI_OBJ_OWNS_VIEW(self) ? madi_obj_parent(self) : view_type, self);

    if (type != NULL)
        madi_obj_set_slot(result, MADI_OBJ(MADI_VM->str_type), MADI_VM->t_obj, type);

    return result;
}

// Has to come before anything that changes where lookups end
static void check_watched(madi_obj_t *self) {
    if (self->o.mark.is_watched || (self->o.slots != NULL && self->o.slots->is_watched))
        MADI_VM->lookup_version++;
}

void madi_obj_just_free(madi_obj_t *self) {
    madi_view_t *tag = self->o.view;

    // Something else could be made in the same place
    if (self->o.mark.is_watched)
        MADI_VM->lookup_version++;

    if (tag->free_func != NULL)
        tag->free_func(self);
    if (self->o.slots != NULL) {
        if (self->o.slots->layout->is_watched)
            MADI_VM->lookup_version++;

        madi_slots_free(self->o.slots);
    }

    mem_free(self);
}

// update - tag
#define MADI_OBJ_IMPL_VIEW_SETTER(t, field) \
    MADI_OBJ_DEF_VIEW_SETTER(t, field) { \
        if (self->o.view->type != self) { \
            self->o.view = view_new(self->o.view, MADI_VM_OF(self)); \
            self->o.view->type = self; \
        } \
        self->o.view->field = field; \
    } \
    MADI_OBJ_DEF_VIEW_SETTER(t, field)

MADI_OBJ_IMPL_VIEW_SETTER(madi_view_alloc_func_t *, alloc_func);
MADI_OBJ_IMPL_VIEW_SETTER(madi_view_mark_func_t *, mark_func);
MADI_OBJ_IMPL_VIEW_SETTER(madi_view_free_func_t *, free_func);

// update
void madi_obj_copy_slots(madi_obj_t *self, madi_obj_t *from) {
    madi_obj_check_change(self);

    if (from->o.slots == NULL || from->o.slots == self->o.slots)
        return;

    check_watched(self);

    MADI_GC_NOTE_CODE(self);

    if (self->o.slots == NULL)
        self->o.slots = madi_slots_alloc(MADI_VM);

    // A record can have one without setting it
    if (MADI_OBJ_IS_SCOPE(self) && !MADI_OBJ_IS_SCOPE(from))
        MADI_VM->has_hooks = true;

    struct madi_slot *type = MADI_OBJ_IS_SCOPE(self) ? NULL : madi_obj_get_slot(from, MADI_OBJ(MADI_VM->str_type));
    bool is_data_missing = lacks_data_of(self, from);

    MADI_SLOTS_EACH(from->o.slots, name, at, {
        madi_obj_t *v = madi_obj_get_value_from_slot(from, at);
        struct madi_slot slot = *at;

        // It would only hide the type that self already has
        if (at == type && lacks_data_of(self, v))
            continue;

        if (MADI_SLOT_GET_TYPE(&slot) == MADI_SLOT_TYPE_LINK) {
            slot.type_and_option = MADI_SLOT_TYPE_OBJ;
            slot.value.obj = v;
        }

        // Fields made in C are places in the data of an object
        if (is_data_missing && MADI_SLOT_GET_TYPE(&slot) == MADI_SLOT_TYPE_CFIELD) {
            MADI_SLOT_SET_TYPE(&slot, MADI_SLOT_TYPE_OBJ);
            slot.value.obj = v;
        }

        madi_obj_add_ref(self, v);
        *madi_slots_set(self->o.slots, MADI_VM, name) = slot;
    });
}

// Permanent, and only covers the object itself
void madi_obj_freeze(madi_obj_t *self) {
    self->o.mark.is_frozen = true;

    if (self->o.slots != NULL)
        self->o.slots->is_frozen = true;
}

// See freeze_code_vm_scope
void madi_obj_check_code_change(madi_vm_t *vm, struct madi_slot *slot, madi_str_t *name) {
    if (MADI_SLOT_HAS_OPTION(slot, MADI_SLOT_OPTION_FROZEN))
        madi_vm_raise_cstr(vm, "%s can't change once the program is loaded", name);
}

bool madi_obj_is_frozen(madi_obj_t *self) {
    return self->o.mark.is_frozen || (self->o.slots != NULL && self->o.slots->is_frozen);
}

// What was passed to an isolate. Changes would never get back to whoever passed it
static void check_copy(madi_obj_t *self) {
    if (self->o.mark.is_copy)
        madi_vm_raise_cstr(MADI_VM,
                           "Cannot change what came from outside of the isolate, since that's only a copy. Make a new "
                           "one and give that back");
}

void madi_obj_check_change(madi_obj_t *self) {
    check_copy(self);

    if (madi_obj_is_frozen(self))
        madi_vm_raise_cstr(MADI_VM, "Cannot change something frozen");

    madi_obj_check_reach(self, NULL);
    MADI_OBJ_NOTE_CHANGE(MADI_VM, self);
}

// If the code that runs is part of a function whose name ends with ?, and this was already there when that was called
// Has nothing of its own, except for the name that it gets from a definition like Newline := '\n'
bool madi_obj_is_only_named(madi_obj_t *self) {
    return self->o.slots == NULL ||
           (self->o.slots->layout->count == 1 && madi_obj_get_slot(self, MADI_OBJ(MADI_VM->str_class)) != NULL);
}

bool madi_obj_is_out_of_reach(madi_obj_t *self) {
    // There's no scope yet while the first types are made
    return MADI_VM->current_scope != NULL &&
           self->o.made < (MADI_VM->exec != NULL ? MADI_VM->exec_limit : MADI_VM->current_scope->limit);
}

// The name is the one of the slot that changes, or NULL
void madi_obj_check_reach(madi_obj_t *self, madi_str_t *name) {
    if (MADI_VM->overlap.is_on)
        madi_overlap_change(MADI_VM, self, name);

    if (!madi_obj_is_out_of_reach(self))
        return;

    // The scope that runs says why, and compact steps go on without one
    madi_vm_leave_exec(MADI_VM);
    madi_obj_raise_reach(self, name, MADI_VM->current_scope->limit, MADI_VM->current_scope->reason);
}

noreturn void madi_obj_raise_reach(madi_obj_t *self, madi_str_t *name, uint64_t limit, enum madi_reason why) {
    const char *reason = why == MADI_REASON_CONDITION   ? "the condition of a type can only change what it made"
                         : why == MADI_REASON_READ_ONLY ? "a read_only function can only change what it made"
                         : why == MADI_REASON_COPIES
                             ? "each copy of this isolate would then have another one. Only one without copies can "
                               "keep something"
                         : why == MADI_REASON_DRAWING ? "this is drawn again after every step. Change it in an on"
                         // Outside of those and functions with a ?, that's the only thing with a limit
                         : limit == 1 ? "a file cannot change what other files use too"
                                      : "a function whose name ends with ? can only change what it made";

    if (name == NULL)
        name = madi_str_new_from_cstr(MADI_VM, "something older");

    madi_vm_raise_cstr(MADI_VM, "Cannot change %s here, since %s", name, madi_str_new_from_cstr(MADI_VM, reason));
}

static madi_str_t *get_class(madi_obj_t *self) {
    struct madi_slot *slot = madi_obj_get_slot_from_any(self, MADI_OBJ(MADI_VM->str_class));
    return MADI_STR(madi_obj_get_value_from_slot(self, slot));
}

void madi_obj_extend(madi_obj_t *self, madi_obj_t *parent) {
    vec_t *parents;
    madi_view_t *old_view = self->o.view;

    madi_obj_check_change(self);

    if (parent == self || madi_obj_is_a(parent, self))
        madi_vm_raise_cstr(MADI_VM, "Cannot have itself as a parent");

    if (MADI_OBJ_IS_DECLARED(parent) && MADI_RECORD(parent)->shape->field_count > 0)
        madi_vm_raise_cstr(MADI_VM,
                           "%s has fields, so it has to come first, as in type(%s) { }",
                           get_class(parent),
                           get_class(parent));

    // Without fields there's only what the slots have
    if (!MADI_OBJ_IS_DECLARED(parent) && lacks_data_of(self, parent))
        madi_vm_raise_cstr(MADI_VM, "Cannot add %s to %s", madi_check_describe(parent), madi_check_describe(self));

    if (MADI_OBJ_OWNS_VIEW(self) && MADI_OBJ_HAS_PARENTS(self)) {
        parents = vec_clone(MADI_OBJ_PARENTS(self));

    } else {
        madi_obj_t *old_parent = madi_obj_parent(self);
        parents = vec_ptr_alloc();

        if (old_parent != NULL)
            vec_ptr_push(parents, old_parent);
    }

    MADI_GC_NOTE_CODE(self);

    // Instances share views, so always detach before changing
    self->o.view = view_new(self->o.view, MADI_VM_OF(self));
    self->o.view->type = self;
    self->o.view->parent =
        MADI_OBJ((ptrdiff_t)parents | 1); // Lowest bit = multi-parent flag; requires 2-byte alignment
    vec_ptr_unshift(parents, parent);
    MADI_VM->parents_version++;
    MADI_VM->lookup_version++;

    if (!madi_obj_calc_ancestors(self)) {
        self->o.view = old_view;
        madi_vm_raise_cstr(MADI_VM, "Cannot add a parent that orders its own parents in another way");
    }
}

// For a type that doesn't have any yet. Takes the list
void madi_obj_set_parents(madi_obj_t *self, vec_t *parents) {
    self->o.view->parent = MADI_OBJ((ptrdiff_t)parents | 1);
    MADI_VM->parents_version++;
    MADI_VM->lookup_version++;
    madi_obj_calc_ancestors(self);
}

static void set_value(madi_obj_t *self, struct madi_slot *slot, madi_obj_t *v, bool is_kept);

static struct madi_slot *
set_slot(madi_obj_t *self, madi_obj_t *k, madi_obj_t *check, madi_obj_t *v, bool is_kept, int options) {
    struct madi_slot *slot = madi_obj_get_slot(self, k);

    if (slot == NULL && MADI_OBJ_IS_INSTANCE(self))
        madi_record_raise_no_field(self, MADI_STR(k));

    if (MADI_OBJ_IS_DECLARED(self) && MADI_RECORD(self)->shape->is_closed)
        madi_vm_raise_cstr(MADI_VM, "Cannot add %s to a type that's already in use", k);

    check_copy(self);

    if (madi_obj_is_frozen(self))
        madi_vm_raise_cstr(
            MADI_VM, slot != NULL ? "Cannot change %s, which is frozen" : "Cannot define %s in something frozen", k);

    // Something can get a name without being any different
    if (k != MADI_OBJ(MADI_VM->str_class))
        madi_obj_check_reach(self, MADI_STR(k));

    if (slot == NULL) {
        uint32_t first = vec_str_get(MADI_SEQ_DATA(k), 0);

        check_watched(self);
        MADI_GC_NOTE_CODE(self);

        if (self->o.slots == NULL) {
            self->o.slots = madi_slots_alloc(MADI_VM);
        }
        slot = madi_slots_set(self->o.slots, MADI_VM_OF(self), MADI_OBJ(k));

        if (MADI_OBJ_IS_SCOPE(self) && self != MADI_VM->t_scope && MADI_VM->core != NULL &&
            self != MADI_OBJ(MADI_VM->core))
            MADI_VM->shadows |= madi_vm_name_bit(k);

        slot->check = check;
        MADI_OBJ_NOTE_CHANGE(MADI_VM, self);

        if (first == '_' && (vec_str_cmp_cstr(MADI_SEQ_DATA(k), "_on_assign") == 0 ||
                             vec_str_cmp_cstr(MADI_SEQ_DATA(k), "_on_define") == 0))
            MADI_VM->has_hooks = true;

        // In case the value doesn't fit
        slot->value.obj = MADI_VM_OF(self)->t_nil;

        if ('A' <= first && first <= 'Z') {
            MADI_SLOT_SET_OPTION(slot, MADI_SLOT_OPTION_READONLY);

            // What's frozen keeps the name that it has
            if (!madi_obj_is_frozen(v) && !MADI_OBJ_IS_INSTANCE(v) && !madi_made_keeps_name(v)) {
                madi_obj_set_slot(
                    v, MADI_OBJ(MADI_VM_OF(self)->str_class), MADI_OBJ(MADI_VM_OF(self)->t_str), MADI_OBJ(k));

                // The slot has the same text as its name, and wouldn't be found anymore if that changed
                madi_obj_freeze(k);
            }

            // An object that names itself got another slot, which can move this one
            slot = madi_obj_get_slot(self, k);
        }
    }
    MADI_SLOT_SET_OPTION(slot, options);
    set_value(self, slot, v, is_kept);

    // Its methods can be about the type itself, as in { other : Dog | ... }, which has a name now. An argument only
    // gives it to someone else, and couldn't wait for that
    if (is_kept && MADI_OBJ_IS_DECLARED(v) && MADI_RECORD(v)->shape->late_count > 0) {
        madi_record_add_late(v, false);
        slot = madi_obj_get_slot(self, k);
    }

    return slot;
}

struct madi_slot *madi_obj_set_slot(madi_obj_t *self, madi_obj_t *k, madi_obj_t *check, madi_obj_t *v) {
    return set_slot(self, k, check, v, true, 0);
}

// A list is only checked when it's an argument, and forgets nothing that it could hold before
void madi_obj_set_argument(madi_obj_t *self, madi_obj_t *k, madi_obj_t *check, madi_obj_t *v, int options) {
    set_slot(self, k, check, v, false, options);
}

struct madi_slot *madi_obj_set_slot_by_cstr(madi_obj_t *self, const char *k, madi_obj_t *check, madi_obj_t *v) {
    madi_vm_t *vm = MADI_VM_OF(self);
    return madi_obj_set_slot(
        self, MADI_OBJ(madi_str_share_name(madi_str_new_from_cstr(vm, k))), check != NULL ? check : vm->t_obj, v);
}

madi_obj_t *madi_obj_get_value_by_cstr(madi_obj_t *self, const char *k) {
    struct madi_slot *slot = madi_obj_get_slot_from_any(self, MADI_OBJ(madi_str_new_from_cstr(MADI_VM_OF(self), k)));

    return slot != NULL ? madi_obj_get_value_from_slot(self, slot) : NULL;
}

static madi_str_t *get_slot_name(madi_obj_t *self, struct madi_slot *slot) {
    MADI_SLOTS_EACH(self->o.slots, key, at, {
        if (at == slot)
            return MADI_STR(key);
    });

    return MADI_VM->str_class;
}

// Lists and maps remember the type of the variable or field that they're in
void madi_obj_keep_type(madi_obj_t *self, struct madi_slot *slot, madi_obj_t *v) {
    if (!MADI_OBJ_IS_LIMIT(slot->check) || !madi_check_has_part(slot->check) || madi_task_of(v) != NULL)
        return;

    madi_str_t *name = get_slot_name(self, slot);

    if (MADI_OBJ_IS_INSTANCE(self))
        madi_record_keep(self, slot->check, name, v);

    else if (!madi_hold_is_off(MADI_VM, MADI_OBJ_IS_SCOPE(self) ? MADI_SCOPE(self)->world : NULL))
        madi_hold_keep(v, slot->check, name, NULL, NULL);
}

static void set_value(madi_obj_t *self, struct madi_slot *slot, madi_obj_t *v, bool is_kept) {
    madi_vm_t *vm = MADI_VM_OF(self);

    if (v == NULL)
        v = vm->t_nil;

    if (MADI_SLOT_GET_TYPE(slot) == MADI_SLOT_TYPE_LINK) {
        madi_record_set_link(self, slot, v);
        return;
    }

    // A variable is Nil until it gets a value, but every field of a record has one
    if ((v == vm->t_nil && !MADI_OBJ_IS_INSTANCE(self)) || madi_check_fits(v, slot->check) ||
        // Its name calls it, and what it gives is what has to fit
        (MADI_SLOT_HAS_OPTION(slot, MADI_SLOT_OPTION_AUTOSEND) && MADI_OBJ_IS_CALLABLE(v) &&
         !MADI_OBJ_IS_INSTANCE(self)) ||
        // The name checks it when it's read
        (vm->has_calls && !MADI_OBJ_IS_INSTANCE(self) && madi_task_of(v) != NULL)) {
        // One that was started with ~ is about what it gives
        if (slot->check == vm->t_answer && MADI_OBJ_IS_FUNC(v) && madi_task_of(v) == NULL)
            v = MADI_OBJ(madi_func_make_answer(MADI_FUNC(v)));

        // Nothing has changed yet if one of them breaks
        if (MADI_OBJ_IS_INSTANCE(self))
            madi_record_check_rules(self, slot, v, NULL);

        madi_obj_add_ref(self, v);
        MADI_OBJ_NOTE_VALUE(vm, self, slot, v);

        // Other values are read every time, but this one says where to look next. The compact steps also remember what
        // methods do
        if (self->o.slots != NULL && self->o.slots->is_watched &&
            ((MADI_OBJ_IS_FUNC(v) &&
              (!MADI_OBJ_IS_SCOPE(self) || self == MADI_OBJ(vm->t_scope) || self == MADI_OBJ(vm->core))) ||
             slot == madi_obj_get_slot(self, MADI_OBJ(vm->str_type))))
            vm->lookup_version++;

        if (MADI_SLOT_GET_TYPE(slot) == MADI_SLOT_TYPE_CFIELD) {
            if (v == vm->t_nil)
                v = NULL;
            *(madi_obj_t **)((ptrdiff_t)self + slot->value.field_offset) = v;

        } else {
            slot->value.obj = v;

            if (MADI_SLOT_GET_TYPE(slot) == MADI_SLOT_TYPE_EMPTY && v != vm->t_nil)
                MADI_SLOT_SET_TYPE(slot, MADI_SLOT_TYPE_OBJ);
        }

        if (is_kept && MADI_OBJ_IS_LIMIT(slot->check))
            madi_obj_keep_type(self, slot, v);

    } else {
        madi_str_t *name = get_slot_name(self, slot), *owner = NULL;

        if (MADI_OBJ_IS_INSTANCE(self))
            owner = MADI_STR(madi_obj_get_value_by_cstr(madi_obj_parent(self), "_CLASS"));

        madi_vm_raise_cstr(vm, "%s", madi_check_explain(vm, name, " of ", owner, slot->check, v));
    }
}

void madi_obj_set_value_on_slot(madi_obj_t *self, struct madi_slot *slot, madi_obj_t *v) {
    set_value(self, slot, v, true);
}

// A variable is Nil until it gets a value, but it can only go back to that if its type has a ?
static void check_nil(madi_obj_t *self, struct madi_slot *slot, madi_str_t *k) {
    if (!MADI_OBJ_IS_INSTANCE(self) && MADI_SLOT_GET_TYPE(slot) != MADI_SLOT_TYPE_CFIELD &&
        !madi_check_fits(MADI_NIL, slot->check))
        madi_vm_raise_cstr(MADI_VM, "%s", madi_check_explain(MADI_VM, k, "", NULL, slot->check, MADI_NIL));
}

// Only the code that has a variable can put a function behind its type. From outside, price : Integer takes a number
madi_obj_t *madi_obj_assign(madi_obj_t *self, struct madi_slot *slot, madi_str_t *k, madi_obj_t *v, bool is_own) {
    if (slot == NULL && MADI_OBJ_IS_INSTANCE(self)) {
        madi_record_check_method(self, k);
        madi_record_raise_no_field(self, k);
    }

    if (slot == NULL)
        madi_vm_raise_cstr(MADI_VM, "Cannot assign to undefined slot %s", k);

    check_copy(self);

    if (madi_obj_is_frozen(self))
        madi_vm_raise_cstr(MADI_VM, "Cannot change %s, which is frozen", k);

    madi_obj_check_code_change(MADI_VM, slot, k);

    if (MADI_SLOT_HAS_OPTION(slot, MADI_SLOT_OPTION_READONLY))
        madi_vm_raise_cstr(MADI_VM, "Cannot assign to readonly slot %s", k);

    madi_obj_check_reach(self, k);

    if (v == MADI_NIL)
        check_nil(self, slot, k);

    // A function in a field is a value like any other, and only runs when it's called
    bool is_func = MADI_OBJ_IS_CALLABLE(v) && !MADI_OBJ_IS_INSTANCE(self);

    if (is_func) {
        madi_scope_t *at = MADI_VM->current_scope;
        bool is_kept = MADI_SLOT_HAS_OPTION(slot, MADI_SLOT_OPTION_KEEPS) ||
                       (slot->check != MADI_VM->t_obj && slot->check != NULL && slot->check != MADI_VM->t_answer),
             is_called = is_called_by_name(at, slot->check, is_kept, v) && (is_own || !is_kept);

        if (is_called)
            v = madi_obj_give_type(at, k, slot->check, v);

        // An argument says what it is from here on
        MADI_SLOT_CLEAR_OPTION(slot, MADI_SLOT_OPTION_ARGUMENT | MADI_SLOT_OPTION_AUTOSEND);

        if (is_called)
            MADI_SLOT_SET_OPTION(slot, MADI_SLOT_OPTION_AUTOSEND);
    }

    madi_obj_set_value_on_slot(self, slot, v);
    v = madi_obj_get_value_from_slot(self, slot);

    if (is_func)
        madi_func_set_assigned(MADI_FUNC(v));

    return v;
}

static vec_t *get_ancestors(madi_obj_t *self) {
    // A list on a shared view belongs to the type, not to self
    if (!MADI_OBJ_OWNS_VIEW(self) || self->o.view->ancestors == NULL ||
        self->o.view->ancestors_version != MADI_VM->parents_version)
        madi_obj_calc_ancestors(self);

    return MADI_OBJ_OWNS_VIEW(self) ? self->o.view->ancestors : NULL;
}

static bool has_obj(vec_t *self, madi_obj_t *obj) {
    VEC_EACH_PTR(self, i, v, if (v == (void *)obj) return true);
    return false;
}

// For a type with parents, whose order doesn't matter, since two that have the same method are an error. Every one
// comes before its own parents
static vec_t *order_ancestors(madi_obj_t *self, vec_t *parents) {
    vec_t *all = vec_ptr_alloc(), *result = vec_ptr_alloc();

    for (int i = 0; i < VEC_COUNT(parents); i++) {
        vec_t *ancestors = get_ancestors(VEC_AT_PTR(parents, i));

        if (ancestors != NULL)
            VEC_EACH_PTR(ancestors, j, one, if (!has_obj(all, one)) vec_ptr_push(all, one));
    }

    vec_ptr_push(result, self);

    while (VEC_COUNT(all) > 0) {
        int at = 0;

        for (; at < VEC_COUNT(all) - 1; at++) {
            bool is_parent = false;

            VEC_EACH_PTR(all, i, other, {
                if (other != VEC_AT_PTR(all, at) && madi_obj_is_a(other, VEC_AT_PTR(all, at)))
                    is_parent = true;
            });

            if (!is_parent)
                break;
        }

        vec_ptr_push(result, VEC_AT_PTR(all, at));
        vec_ptr_remove(all, at);
    }

    vec_free(all);
    return result;
}

static void set_ancestors(madi_obj_t *self, vec_t *ancestors) {
    if (self->o.view->ancestors != NULL)
        vec_free(self->o.view->ancestors);

    self->o.view->ancestors = ancestors;
    self->o.view->ancestors_version = MADI_VM->parents_version;
}

int madi_obj_calc_ancestors(madi_obj_t *self) {
    if (MADI_OBJ_IS_DECLARED(self) && MADI_OBJ_HAS_PARENTS(self)) {
        set_ancestors(self, order_ancestors(self, MADI_OBJ_PARENTS(self)));
        return 1;
    }

    madi_obj_t *cand = NULL, *parent = madi_obj_parent(self);
    vec_t *il, *pars, *newancs = vec_ptr_alloc(), *ol = vec_ptr_alloc();
    int candi, j, k, olc, ilc;

    if (MADI_OBJ_OWNS_VIEW(self) && MADI_OBJ_HAS_PARENTS(self)) {
        pars = vec_clone(MADI_OBJ_PARENTS(self));

    } else {
        pars = vec_ptr_alloc();

        if (parent != NULL)
            vec_ptr_push(pars, parent);
    }

    il = vec_ptr_alloc();
    vec_ptr_push(il, self);
    vec_ptr_push(ol, il);

    for (candi = 0; candi < VEC_COUNT(pars); candi++) {
        vec_t *parancs = get_ancestors(VEC_AT_PTR(pars, candi));

        if (parancs == NULL)
            return 0;

        vec_ptr_push(ol, vec_clone(parancs));
    }

    vec_ptr_push(ol, pars);

startover:
    for (candi = 0, olc = VEC_COUNT(ol); candi < olc; candi++) {
        il = VEC_AT_PTR(ol, candi);

        if (VEC_COUNT(il) < 1)
            continue;
        cand = VEC_AT_PTR(il, 0);

        for (j = 0; j < olc; j++) {
            il = VEC_AT_PTR(ol, j);

            for (k = 1, ilc = VEC_COUNT(il); k < ilc; k++) {
                if (cand == VEC_AT_PTR(il, k)) {
                    cand = NULL;
                    goto nextcandidate;
                }
            }
        }

        vec_ptr_push(newancs, cand);

        for (j = 0; j < olc; j++) {
            il = VEC_AT_PTR(ol, j);

            for (k = 0, ilc = VEC_COUNT(il); k < ilc; k++) {
                if (cand == vec_ptr_get(il, k))
                    vec_ptr_remove(il, k--);
            }
        }

        goto startover;
    nextcandidate:;
    }
    for (j = 0; j < VEC_COUNT(ol); j++)
        vec_free(VEC_AT_PTR(ol, j));
    vec_free(ol);

    if (cand == NULL) {
        vec_free(newancs);
        return 0;

    } else {
        // Detach before storing ancestors, since instances share views
        if (!MADI_OBJ_OWNS_VIEW(self)) {
            self->o.view = view_new(self->o.view, MADI_VM_OF(self));
            self->o.view->type = self;
            self->o.view->parent = parent;
        }

        // A type without fields can be added to anything, and that doesn't make a record of it
        if (!MADI_OBJ_IS_RECORD(self)) {
            for (j = VEC_COUNT(newancs) - 1; j >= 0; j--) {
                if (VEC_AT_PTR(newancs, j) == (void *)MADI_VM->t_record)
                    vec_ptr_remove(newancs, j);
            }
        }

        set_ancestors(self, newancs);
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
static bool is_leaf(madi_obj_t *type, const char *name) {
    madi_vm_t *vm = MADI_VM_OF(type);

    if (type == vm->t_obj)
        return is_one_of(name,
                         "_alloc",
                         "clone",
                         "==",
                         "same_object?",
                         "=",
                         "is?",
                         "_id",
                         "_itself?",
                         "_retrieve",
                         "_slots",
                         "ancestors",
                         "parent",
                         NULL);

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

    bool is_update =
        (name[strlen(name) - 1] == '=' && strchr("=<>!", name[0]) == NULL) || strcmp(name, "_replace_read") == 0;

    // The one that gives every item as an argument
    bool is_splat = type == vm->t_list && name[0] == '*';

    return !is_update && !is_splat;
}

static madi_cfunc_t *add_cfunc(madi_obj_t *self, const char *name, madi_cfunc_madi_t *cfunc, va_list *args) {
    madi_vm_t *vm = MADI_VM_OF(self);
    madi_str_t *nameobj = madi_str_share_name(madi_str_new_from_cstr(vm, name));
    madi_cfunc_t *cfuncobj = madi_cfunc_new(vm, cfunc, 0, 0);

    if (has_data(self))
        cfuncobj->native = self->o.view->native;

    cfuncobj->is_leaf = is_leaf(self, name);

    struct madi_slot *slot = madi_obj_get_slot(self, MADI_OBJ(nameobj));

    if (slot != NULL) {
        madi_obj_t *old = madi_obj_get_value_from_slot(self, slot);

        if (MADI_OBJ_IS_FUNC(old)) {
            old = MADI_OBJ(madi_func_combine(MADI_FUNC(old), MADI_FUNC(cfuncobj)));
        }
        madi_obj_set_value_on_slot(self, slot, old);

    } else {
        slot = madi_obj_set_slot(self, MADI_OBJ(nameobj), vm->t_func, MADI_OBJ(cfuncobj));
    }
    MADI_SLOT_SET_OPTION(slot, MADI_SLOT_OPTION_AUTOSEND);

    if (madi_check_for_name(vm->core, nameobj, vm->t_obj) == vm->t_answer)
        cfuncobj->cf.result = madi_obj_add_ref(MADI_OBJ(cfuncobj), vm->t_bool);

    for (int i = 0;; i++) {
        madi_obj_t *arg = va_arg(*args, madi_obj_t *);

        if (arg == NULL) {
            cfuncobj->cf.min_argc = cfuncobj->cf.max_argc = i;
            break;
        }
        if (arg == (madi_obj_t *)-1) {
            cfuncobj->cf.max_argc = INT_MAX;
            break;
        }
        vec_ptr_set(cfuncobj->cf.sigs, i, madi_sig_new(vm, NULL, arg));
    }
    return cfuncobj;
}

void madi_obj_set_cfunc_madi(madi_obj_t *self, const char *name, madi_cfunc_madi_t *cfunc, ...) {
    va_list args;
    va_start(args, cfunc);
    add_cfunc(self, name, cfunc, &args);
    va_end(args);
}

void madi_obj_set_cfunc_creturn(madi_obj_t *self, const char *name, ...) {
    va_list args;
    va_start(args, name);
    add_cfunc(self, name, va_arg(args, madi_cfunc_madi_t *), &args)->cc = MADI_CFUNC_CC_CRETURN;
    va_end(args);
}

void madi_obj_set_cfunc_cvoid(madi_obj_t *self, const char *name, ...) {
    va_list args;
    va_start(args, name);
    add_cfunc(self, name, va_arg(args, madi_cfunc_madi_t *), &args)->cc = MADI_CFUNC_CC_CVOID;
    va_end(args);
}

// Says what the methods with these names give, like the -> of a function in Madi. That's for madi check and whoever
// reads the documentation. Only debug builds check that it's true
void madi_obj_set_cfunc_result(madi_obj_t *self, madi_obj_t *result, ...) {
    va_list names;
    const char *name;

    va_start(names, result);

    while ((name = va_arg(names, const char *)) != NULL) {
        struct madi_slot *slot = madi_obj_get_slot(self, MADI_OBJ(madi_str_new_from_cstr(MADI_VM, name)));
        madi_func_t *func = slot != NULL ? MADI_FUNC(madi_obj_get_value_from_slot(self, slot)) : NULL;

        if (func == NULL)
            BUG("Only a method that's there can say what it gives");

        if (MADI_OBJ_IS_GFUNC(MADI_OBJ(func))) {
            VEC_EACH_PTR(MADI_GFUNC(func)->funcs, i, f, MADI_FUNC(f)->cf.result = madi_obj_add_ref(f, result));

        } else {
            func->cf.result = madi_obj_add_ref(MADI_OBJ(func), result);
        }
    }

    va_end(names);
}

// info
// The slot can be shared by 'as' or changed by hand. C reads the data of whatever is a List, so a type
// that needs data which self doesn't have isn't its type. Everything that asks for a type relies on this
static madi_obj_t *get_type_slot(madi_obj_t *self) {
    madi_slots_t *slots = self->o.slots;
    struct madi_slot *slot =
        slots != NULL && slots->layout->type_at >= 0 ? &slots->items[slots->layout->type_at] : NULL;
    madi_obj_t *type = slot != NULL ? madi_obj_get_value_from_slot(self, slot) : NULL;

    return type != NULL && type != MADI_VM->t_nil && !lacks_data_of(self, type) ? type : NULL;
}

// Instances share a view with the native type that they're made from, so the view alone can't tell
// a dog from any other object. That's what the _type slot is for. Returns the main parent when there are many
madi_obj_t *madi_obj_parent(madi_obj_t *self) {
    madi_obj_t *type;

    if (MADI_OBJ_OWNS_VIEW(self)) {
        if (MADI_OBJ_HAS_PARENTS(self))
            return VEC_COUNT(MADI_OBJ_PARENTS(self)) > 0 ? vec_ptr_get(MADI_OBJ_PARENTS(self), -1) : NULL;

        return self->o.view->parent;
    }

    // Slots on a scope are variables, which are free to be named _type
    if (!MADI_OBJ_IS_SCOPE(self) && (type = get_type_slot(self)) != NULL)
        return type;

    return self->o.view->type;
}

// Returns the native type if it's unrelated to the _type slot, which happens after using 'as'
static madi_obj_t *get_foreign_view_type(madi_obj_t *self) {
    madi_obj_t *view_type = self->o.view->type;
    madi_obj_t *type;

    if (view_type == NULL || view_type == self || (type = get_type_slot(self)) == NULL)
        return NULL;
    if (type->o.view == self->o.view || madi_obj_is_a(type, view_type))
        return NULL;

    return view_type;
}

void madi_lookup_init(struct madi_lookup *self, madi_obj_t *start, bool is_view_first, bool is_climbing) {
    self->at = start;
    self->ancestors = NULL;
    self->ancestor_at = 0;
    self->is_view_first = is_view_first;
    self->is_climbing = is_climbing;
}

madi_obj_t *madi_lookup_next(struct madi_lookup *self) {
    madi_obj_t *at = self->at;

    if (self->ancestors != NULL) {
        if (++self->ancestor_at >= VEC_COUNT(self->ancestors))
            return NULL;

        return VEC_AT_PTR(self->ancestors, self->ancestor_at);
    }

    if (MADI_OBJ_IS_SCOPE(at)) {
        if (self->is_climbing && MADI_SCOPE(at)->parent != NULL)
            return self->at = MADI_OBJ(MADI_SCOPE(at)->parent);

    } else if (self->is_view_first) {
        self->is_view_first = false;
        madi_obj_t *view_type = get_foreign_view_type(at);

        if (view_type != NULL)
            return view_type;
    }

    if (MADI_OBJ_OWNS_VIEW(at) && MADI_OBJ_HAS_PARENTS(at) && (self->ancestors = get_ancestors(at)) != NULL)
        return madi_lookup_next(self);

    return self->at = madi_obj_parent(at);
}

int madi_obj_is_a(madi_obj_t *self, madi_obj_t *t) {
    struct madi_lookup lookup;
    int dist = 1;

    madi_lookup_init(&lookup, self, false, false);

    for (madi_obj_t *o = self; o != NULL; o = madi_lookup_next(&lookup), dist++) {
        if (o == t)
            return dist;
    }

    madi_obj_t *view_type = get_foreign_view_type(self);

    return view_type != NULL ? madi_obj_is_a(view_type, t) : 0;
}

struct madi_slot *madi_obj_get_slot(madi_obj_t *self, madi_obj_t *k) {
    madi_slots_t *slots = self->o.slots;

    return slots != NULL && slots->layout->count > 0 ? madi_slots_get(slots, k, madi_obj_hash_code(k)) : NULL;
}

// Names from the code share their characters, and most are right where they belong
struct madi_slot *madi_obj_get_slot_hashed(madi_obj_t *self, madi_obj_t *k, uint32_t hash) {
    return self->o.slots != NULL ? madi_slots_get(self->o.slots, k, hash) : NULL;
}

// Makes lookup_version go up when it's gone, or when it changes where lookups end
void madi_obj_watch(madi_obj_t *self) {
    self->o.mark.is_watched = true;

    if (self->o.slots != NULL)
        self->o.slots->is_watched = true;
}

// Also goes past where something was found, since that decides what the parents of a type are
void madi_obj_watch_all(madi_obj_t *self) {
    struct madi_lookup lookup;

    madi_lookup_init(&lookup, self, true, false);

    for (madi_obj_t *i = self; i != NULL; i = madi_lookup_next(&lookup)) {
        // Others with the same view only have the rest in common
        if (i != self || MADI_OBJ_OWNS_VIEW(self))
            madi_obj_watch(i);
    }

    madi_obj_watch(MADI_OBJ(self->o.view));
}

// Same as madi_obj_find_slot without climbing, but remembers where it was found
struct madi_slot *madi_obj_find_cached(madi_obj_t *self, madi_instr_t *msg, madi_obj_t **owner) {
    struct madi_cache *cache = &msg->cache;
    madi_vm_t *vm = MADI_VM;
    bool is_itself = MADI_OBJ_IS_ITSELF(self);

    // What's made from a type has the same view, but may not find the same
    madi_obj_t *type = is_itself ? self : NULL;

    // What it has itself is different for each
    if (self->o.slots != NULL) {
        madi_layout_t *layout = self->o.slots->layout;
        int index = msg->own_index;

        if (msg->own != layout) {
            index = madi_layout_find(layout, msg->v, madi_instr_get_name_hash(msg));

            // One that isn't shared can change. Another scope with the same names can be a module, which has private
            // ones
            if (!layout->is_own && !(MADI_OBJ_IS_SCOPE(self) && vec_str_get(MADI_SEQ_DATA(msg->v), 0) == '_')) {
                msg->own = layout;
                msg->own_index = index;
            }
        }

        struct madi_slot *slot = index >= 0 ? &self->o.slots->items[index] : NULL;

        if (slot != NULL && MADI_SLOT_IS_FOR(slot, is_itself)) {
            if (MADI_OBJ_IS_SCOPE(self))
                madi_scope_check_private(self, MADI_STR(msg->v));

            *owner = self;
            return slot;
        }

        if (!MADI_OBJ_OWNS_VIEW(self) && !MADI_OBJ_IS_SCOPE(self))
            type = get_type_slot(self);
    }

    if (cache->version == vm->lookup_version && cache->view == self->o.view && cache->type == type) {
        *owner = cache->owner;
        return cache->slot;
    }

    struct madi_lookup lookup;
    struct madi_slot *slot = NULL;
    madi_obj_t *at;

    madi_lookup_init(&lookup, self, true, false);

    while (slot == NULL && (at = madi_lookup_next(&lookup)) != NULL) {
        slot = madi_obj_get_slot(at, msg->v);

        if (slot != NULL && !MADI_SLOT_IS_FOR(slot, is_itself))
            slot = NULL;
    }

    if (slot == NULL)
        return NULL;

    *owner = at;
    madi_obj_watch_all(self);

    // The view can be a new one by now, if the parents weren't in order yet
    *cache = (struct madi_cache){self->o.view, type, at, slot, vm->lookup_version};
    return slot;
}

// Same as madi_obj_is_a for something other than the type itself
bool madi_obj_is_a_cached(madi_obj_t *self, madi_obj_t *t, struct madi_type_cache *cache) {
    madi_obj_t *type =
        self->o.slots != NULL && !MADI_OBJ_OWNS_VIEW(self) && !MADI_OBJ_IS_SCOPE(self) ? get_type_slot(self) : NULL;

    if (cache->version == MADI_VM->lookup_version && cache->view == self->o.view && cache->type == type)
        return cache->is_type;

    bool is_type = madi_obj_is_a(self, t) != 0;

    madi_obj_watch_all(self);

    // The types can be the same while what was asked for is one of the things that share the view
    if (!MADI_OBJ_OWNS_VIEW(self))
        *cache = (struct madi_type_cache){self->o.view, type, MADI_VM->lookup_version, is_type};

    return is_type;
}

static struct madi_slot *
find_slot_for(madi_obj_t *self, madi_obj_t *k, bool is_climbing, bool is_itself, madi_obj_t **owner) {
    struct madi_lookup lookup;

    madi_lookup_init(&lookup, self, false, is_climbing);

    for (madi_obj_t *o = self; o != NULL; o = madi_lookup_next(&lookup)) {
        struct madi_slot *slot = madi_obj_get_slot(o, k);

        if (slot != NULL && MADI_SLOT_IS_FOR(slot, is_itself)) {
            if (owner != NULL)
                *owner = o;

            return slot;
        }
    }

    return NULL;
}

struct madi_slot *madi_obj_get_slot_from_any(madi_obj_t *self, madi_obj_t *k) {
    return madi_obj_find_slot(self, k, true, NULL);
}

struct madi_slot *madi_obj_find_slot(madi_obj_t *self, madi_obj_t *k, bool is_climbing, madi_obj_t **owner) {
    return find_slot_for(self, k, is_climbing, MADI_OBJ_IS_ITSELF(self), owner);
}

// Same for what's made from the type
struct madi_slot *madi_obj_find_member(madi_obj_t *type, madi_obj_t *k, madi_obj_t **owner) {
    return find_slot_for(type, k, false, false, owner);
}

// Fields made in C are places in the data of an object, and those of a lens are in the record that it shows
madi_obj_t *madi_obj_get_indirect(madi_obj_t *self, struct madi_slot *slot) {
    if (MADI_SLOT_GET_TYPE(slot) == MADI_SLOT_TYPE_LINK)
        return madi_record_get_link(self, slot);

    if (MADI_SLOT_GET_TYPE(slot) == MADI_SLOT_TYPE_EMPTY)
        return slot->value.obj;

    madi_obj_t *v = *(madi_obj_t **)((ptrdiff_t)self + slot->value.field_offset);

    return v != NULL ? v : MADI_VM->t_nil;
}

uint32_t madi_obj_hash_code(const void *k) {
    return (uint32_t)vec_hc(MADI_SEQ_DATA(k));
}

int madi_obj_key_cmp(const void *self, const void *other) {
    if (MADI_SEQ_DATA(self)->first == MADI_SEQ_DATA(other)->first &&
        VEC_COUNT(MADI_SEQ_DATA(self)) == VEC_COUNT(MADI_SEQ_DATA(other)))
        return 0;

    return !VEC_EQ(MADI_SEQ_DATA(self), MADI_SEQ_DATA(other));
}
