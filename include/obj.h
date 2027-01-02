#ifndef MADI_OBJ_H
#define MADI_OBJ_H
#include "slots.h"
#include "types.h"

// type
struct madi_cache;

// Whether something with this view and type is what an argument has to be, like madi_cache
struct madi_type_cache {
    madi_view_t *view;
    madi_obj_t *type;
    unsigned int version;
    bool is_type;
};
struct madi_obj {
    struct madi_common o;
};
#define MADI_SLOT_TYPE_MASK ((1 << 4) - 1)
#define MADI_SLOT_OPTION_MASK (~MADI_SLOT_TYPE_MASK)
#define MADI_SLOT_GET_TYPE(self) ((self)->type_and_option & MADI_SLOT_TYPE_MASK)
#define MADI_SLOT_SET_TYPE(self, type) \
    ((self)->type_and_option = ((self)->type_and_option & MADI_SLOT_OPTION_MASK) | (type))
#define MADI_SLOT_SET_OPTION(self, option) ((self)->type_and_option |= (option))
#define MADI_SLOT_CLEAR_OPTION(self, option) ((self)->type_and_option &= ~(option))
#define MADI_SLOT_HAS_OPTION(self, option) ((self)->type_and_option & (option))

// ext map
void madi_obj_type_init(madi_vm_t *vm);
void madi_obj_lib_init(madi_vm_t *vm);

// new
madi_obj_t *madi_obj_alloc_type(madi_obj_t *parent, size_t s);
madi_obj_t *madi_obj_alloc(madi_obj_t *parent);
madi_obj_t *madi_obj_alloc_with(madi_obj_t *parent, madi_slots_t *slots);
madi_obj_t *madi_obj_clone(madi_obj_t *self);
void madi_obj_just_free(madi_obj_t *self);

// update - view
#define MADI_OBJ_DEF_VIEW_SETTER(t, field) void madi_obj_set_##field(madi_obj_t *self, t field)
MADI_OBJ_DEF_VIEW_SETTER(madi_view_alloc_func_t *, alloc_func);
MADI_OBJ_DEF_VIEW_SETTER(madi_view_mark_func_t *, mark_func);
MADI_OBJ_DEF_VIEW_SETTER(madi_view_free_func_t *, free_func);

// update
void madi_obj_extend(madi_obj_t *self, madi_obj_t *parent);
void madi_obj_set_parents(madi_obj_t *self, vec_t *parents);
struct madi_slot *madi_obj_set_slot(madi_obj_t *self, madi_obj_t *k, madi_obj_t *check, madi_obj_t *v);
void madi_obj_set_argument(madi_obj_t *self, madi_obj_t *k, madi_obj_t *check, madi_obj_t *v, int options);
struct madi_slot *madi_obj_set_slot_by_cstr(madi_obj_t *self, const char *k, madi_obj_t *check, madi_obj_t *v);
madi_obj_t *madi_obj_get_value_by_cstr(madi_obj_t *self, const char *k);
void madi_obj_watch(madi_obj_t *self);
void madi_obj_watch_all(madi_obj_t *self);
void madi_obj_copy_slots(madi_obj_t *self, madi_obj_t *from);
void madi_obj_freeze(madi_obj_t *self);
void madi_obj_check_code_change(madi_vm_t *vm, struct madi_slot *slot, madi_str_t *name);
bool madi_obj_is_frozen(madi_obj_t *self);
void madi_obj_check_change(madi_obj_t *self);
bool madi_obj_is_only_named(madi_obj_t *self);
bool madi_obj_is_out_of_reach(madi_obj_t *self);

// Has to come with everything that changes something, see note_changes_vm
#define MADI_OBJ_NOTE_CHANGE(vm, self) \
    do { \
        if ((self)->o.made < (vm)->noted_since) \
            (vm)->has_changed = true; \
    } while (0)

// Same for a variable or field that's about to get a value. Many programs set some back to Nil before every step, and
// that's no change if they still are, or are again at the end. A function can have got another case
#define MADI_OBJ_NOTE_VALUE(vm, self, slot, v) \
    do { \
        if (((slot)->value.obj != (v) || MADI_SLOT_GET_TYPE(slot) != MADI_SLOT_TYPE_OBJ || \
             (!MADI_IS_DIRECT(v) && MADI_OBJ_IS_FUNC(v))) && \
            (self)->o.made < (vm)->noted_since && !(vm)->has_changed) \
            madi_note_slot(vm, self, slot); \
    } while (0)
void madi_obj_check_reach(madi_obj_t *self, madi_str_t *name);
void madi_obj_set_value_on_slot(madi_obj_t *self, struct madi_slot *slot, madi_obj_t *v);
void madi_obj_keep_type(madi_obj_t *self, struct madi_slot *slot, madi_obj_t *v);
madi_obj_t *madi_obj_assign(madi_obj_t *self, struct madi_slot *slot, madi_str_t *k, madi_obj_t *v, bool is_own);
madi_obj_t *madi_obj_give_type(madi_scope_t *local, madi_str_t *k, madi_obj_t *check, madi_obj_t *v);
int madi_obj_calc_ancestors(madi_obj_t *self);
void madi_obj_set_cfunc_madi(madi_obj_t *self, const char *name, madi_cfunc_madi_t *cfunc, ...);
void madi_obj_set_cfunc_creturn(madi_obj_t *self, const char *name, ...);
void madi_obj_set_cfunc_cvoid(madi_obj_t *self, const char *name, ...);
void madi_obj_set_cfunc_result(madi_obj_t *self, madi_obj_t *result, ...);

// info
// Visits every object that self gets its slots from, nearest first. Climbing a scope visits the scopes
// around it, and otherwise only its type
struct madi_lookup {
    madi_obj_t *at;
    vec_t *ancestors; // Set once the walk reaches an object with many parents
    int ancestor_at;
    bool is_view_first;
    bool is_climbing;
};
void madi_lookup_init(struct madi_lookup *self, madi_obj_t *start, bool is_view_first, bool is_climbing);
madi_obj_t *madi_lookup_next(struct madi_lookup *self);
madi_obj_t *madi_obj_parent(madi_obj_t *self);
int madi_obj_is_a(madi_obj_t *self, madi_obj_t *t);
bool madi_obj_is_a_cached(madi_obj_t *self, madi_obj_t *t, struct madi_type_cache *cache);
struct madi_slot *madi_obj_get_slot(madi_obj_t *self, madi_obj_t *k);
struct madi_slot *madi_obj_find_cached(madi_obj_t *self, madi_instr_t *msg, madi_obj_t **owner);
struct madi_slot *madi_obj_get_slot_hashed(madi_obj_t *self, madi_obj_t *k, uint32_t hash);
struct madi_slot *madi_obj_get_slot_from_any(madi_obj_t *self, madi_obj_t *k);
struct madi_slot *madi_obj_find_slot(madi_obj_t *self, madi_obj_t *k, bool is_climbing, madi_obj_t **owner);
struct madi_slot *madi_obj_find_member(madi_obj_t *type, madi_obj_t *k, madi_obj_t **owner);
uint32_t madi_obj_hash_code(const void *k);
int madi_obj_key_cmp(const void *self, const void *other);
#define MADI_OBJ_IS_TYPE(self, t) \
    ((self) == (t) || (t) == MADI_VM_OF(self)->t_obj || ((self)->o.view->type == (t)) || madi_obj_is_a((self), (t)))
#define MADI_OBJ_OWNS_VIEW(self) ((self)->o.view->type == MADI_OBJ(self))

// Whether it's a type and not made from one. Objects like JSON are both, so they count as made from Object. Nil is
// both too
#define MADI_OBJ_IS_ITSELF(self) ((self)->o.view->native == MADI_OBJ(self) && MADI_OBJ(self) != MADI_VM_OF(self)->t_nil)

// Whether something finds the slot of a type, see MADI_SLOT_OPTION_MEMBER
#define MADI_SLOT_IS_FOR(slot, is_itself) \
    (!MADI_SLOT_HAS_OPTION(slot, MADI_SLOT_OPTION_MEMBER | MADI_SLOT_OPTION_OWN) || \
     MADI_SLOT_HAS_OPTION(slot, (is_itself) ? MADI_SLOT_OPTION_OWN : MADI_SLOT_OPTION_MEMBER))
#define MADI_OBJ_HAS_PARENTS(self) ((ptrdiff_t)((self)->o.view->parent) & 1)
#define MADI_OBJ_PARENTS(self) ((vec_t *)((ptrdiff_t)((self)->o.view->parent) & ~1))
#define MADI_OBJ_IS_CFUNC(self) (((self)->o.view->kinds & MADI_VIEW_KIND_CFUNC) != 0)
#define MADI_OBJ_IS_SCOPE(self) (((self)->o.view->kinds & MADI_VIEW_KIND_SCOPE) != 0)
#define MADI_OBJ_IS_GFUNC(self) (((self)->o.view->kinds & MADI_VIEW_KIND_GFUNC) != 0)
#define MADI_OBJ_IS_FUNC(self) (((self)->o.view->kinds & MADI_VIEW_KIND_FUNC) != 0)
#define MADI_OBJ_IS_LFUNC(self) (((self)->o.view->kinds & MADI_VIEW_KIND_LFUNC) != 0)
#define MADI_OBJ_IS_CALLABLE(self) (MADI_OBJ_IS_FUNC(self) && (self)->o.view->type != (madi_obj_t *)(self))
#define MADI_OBJ_IS_INSTR(self) (((self)->o.view->kinds & MADI_VIEW_KIND_INSTR) != 0)

void madi_obj_name_func(struct madi_slot *slot, madi_obj_t *func, madi_str_t *comment, bool is_called);
bool madi_obj_has_loose_functions(madi_vm_t *vm, madi_scope_t *scope);
madi_obj_t *madi_obj_new_from_direct(madi_obj_t *owner, madi_obj_t *v);
madi_obj_t *madi_obj_get_indirect(madi_obj_t *self, struct madi_slot *slot);
bool madi_obj_has_old_marks(madi_vm_t *vm, madi_scope_t *scope);
noreturn void madi_obj_raise_empty(madi_vm_t *vm, madi_obj_t *name, struct madi_slot *slot);

static inline madi_obj_t *madi_obj_get_value_from_slot(madi_obj_t *self, struct madi_slot *slot) {
    if (MADI_SLOT_GET_TYPE(slot) != MADI_SLOT_TYPE_OBJ)
        return madi_obj_get_indirect(self, slot);

    if (MADI_IS_DIRECT(slot->value.obj))
        return slot->value.obj = madi_obj_new_from_direct(self, slot->value.obj);

    return slot->value.obj;
}
#endif
