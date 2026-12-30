#ifndef MADI_OBJ_H
#define MADI_OBJ_H
#include "slots.h"
#include "types.h"

// type
struct madi_cache;

// Whether something with this view and type is what an argument has to be, like madi_cache
struct madi_typecache {
    madi_view_t *view;
    madi_obj_t *type;
    unsigned int version;
    bool is_type;
};
struct madi_obj {
    struct madi_common o;
};
#define MADI_SLOT(v) ((struct madi_slot *)(v))
#define MADI_SLOT_TYPEMASK ((1 << 4) - 1)
#define MADI_SLOT_OPTIONMASK (~MADI_SLOT_TYPEMASK)
#define MADI_SLOT_GETTYPE(self) ((self)->typeandoption & MADI_SLOT_TYPEMASK)
#define MADI_SLOT_SETTYPE(self, type) ((self)->typeandoption = ((self)->typeandoption & MADI_SLOT_OPTIONMASK) | (type))
#define MADI_SLOT_SETOPTION(self, option) ((self)->typeandoption |= (option))
#define MADI_SLOT_CHECKOPTION(self, option) ((self)->typeandoption & (option))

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
#define MADI_OBJ_DEFVIEWSETTER(t, field) void madi_obj_set_##field(madi_obj_t *self, t field)
MADI_OBJ_DEFVIEWSETTER(madi_viewallocfunc_t *, alloc_func);
MADI_OBJ_DEFVIEWSETTER(madi_viewmarkfunc_t *, mark_func);
MADI_OBJ_DEFVIEWSETTER(madi_viewfreefunc_t *, free_func);

// update
void madi_obj_extend(madi_obj_t *self, madi_obj_t *parent);
struct madi_slot *madi_obj_setslot(madi_obj_t *self, madi_obj_t *k, madi_obj_t *check, madi_obj_t *v);
void madi_obj_set_argument(madi_obj_t *self, madi_obj_t *k, madi_obj_t *check, madi_obj_t *v);
struct madi_slot *madi_obj_set_slot_by_cstr(madi_obj_t *self, const char *k, madi_obj_t *check, madi_obj_t *v);
madi_obj_t *madi_obj_get_value_by_cstr(madi_obj_t *self, const char *k);
void madi_obj_watch(madi_obj_t *self);
void madi_obj_watch_all(madi_obj_t *self);
void madi_obj_copy_slots(madi_obj_t *self, madi_obj_t *from);
void madi_obj_freeze(madi_obj_t *self);
bool madi_obj_is_frozen(madi_obj_t *self);
void madi_obj_check_change(madi_obj_t *self);
bool madi_obj_is_only_named(madi_obj_t *self);
bool madi_obj_is_out_of_reach(madi_obj_t *self);
void madi_obj_check_reach(madi_obj_t *self, madi_str_t *name);
void madi_obj_set_value_on_slot(madi_obj_t *self, struct madi_slot *slot, madi_obj_t *v);
void madi_obj_keep_type(madi_obj_t *self, struct madi_slot *slot, madi_obj_t *v);
madi_obj_t *madi_obj_assign(madi_obj_t *self, struct madi_slot *slot, madi_str_t *k, madi_obj_t *v);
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
int madi_obj_isa(madi_obj_t *self, madi_obj_t *t);
bool madi_obj_isa_cached(madi_obj_t *self, madi_obj_t *t, struct madi_typecache *cache);
struct madi_slot *madi_obj_getslot(madi_obj_t *self, madi_obj_t *k);
struct madi_slot *madi_obj_find_cached(madi_obj_t *self, madi_instr_t *msg, madi_obj_t **owner);
struct madi_slot *madi_obj_get_slot_hashed(madi_obj_t *self, madi_obj_t *k, uint32_t hash);
struct madi_slot *madi_obj_get_slot_from_any(madi_obj_t *self, madi_obj_t *k);
struct madi_slot *madi_obj_find_slot(madi_obj_t *self, madi_obj_t *k, bool is_climbing, madi_obj_t **owner);
uint32_t madi_obj_hash_code(const void *k);
int madi_obj_key_cmp(const void *self, const void *other);
#define MADI_OBJ_ISTYPE(self, t) \
    ((self) == (t) || (t) == MADI_VM(self)->t_obj || ((self)->o.view->type == (t)) || madi_obj_isa((self), (t)))
#define MADI_OBJ_OWNSVIEW(self) ((self)->o.view->type == MADI_OBJ(self))
#define MADI_OBJ_HASPARENTS(self) ((ptrdiff_t)((self)->o.view->parent) & 1)
#define MADI_OBJ_PARENTS(self) ((vec_t *)((ptrdiff_t)((self)->o.view->parent) & ~1))
#define MADI_OBJ_ISCFUNC(self) (((self)->o.view->kinds & MADI_VIEWKIND_CFUNC) != 0)
#define MADI_OBJ_ISSCOPE(self) (((self)->o.view->kinds & MADI_VIEWKIND_SCOPE) != 0)
#define MADI_OBJ_ISGFUNC(self) (((self)->o.view->kinds & MADI_VIEWKIND_GFUNC) != 0)
#define MADI_OBJ_ISFUNC(self) (((self)->o.view->kinds & MADI_VIEWKIND_FUNC) != 0)
#define MADI_OBJ_ISLFUNC(self) (((self)->o.view->kinds & MADI_VIEWKIND_LFUNC) != 0)
#define MADI_OBJ_ISCALLABLE(self) (MADI_OBJ_ISFUNC(self) && (self)->o.view->type != (madi_obj_t *)(self))
#define MADI_OBJ_ISINSTR(self) (((self)->o.view->kinds & MADI_VIEWKIND_INSTR) != 0)

void madi_obj_name_func(struct madi_slot *slot, madi_obj_t *func, madi_str_t *comment);
madi_obj_t *madi_obj_new_from_direct(madi_obj_t *owner, madi_obj_t *v);
madi_obj_t *madi_obj_get_cfield(madi_obj_t *self, struct madi_slot *slot);

static inline madi_obj_t *madi_obj_get_value_from_slot(madi_obj_t *self, struct madi_slot *slot) {
    if (MADI_SLOT_GETTYPE(slot) == MADI_SLOTTYPE_CFIELDLKOBJ)
        return madi_obj_get_cfield(self, slot);

    if (IS_DIRECT(slot->value.lkobj))
        return slot->value.lkobj = madi_obj_new_from_direct(self, slot->value.lkobj);

    return slot->value.lkobj;
}
#endif
