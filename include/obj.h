#ifndef LK_OBJ_H
#define LK_OBJ_H
#include "slots.h"
#include "types.h"

// type
struct lk_cache;

// Whether something with this view and type is what an argument has to be, like lk_cache
struct lk_typecache {
    lk_view_t *view;
    lk_obj_t *type;
    unsigned int version;
    bool is_type;
};
struct lk_obj {
    struct lk_common o;
};
#define LK_SLOT(v) ((struct lk_slot *)(v))
#define LK_SLOT_TYPEMASK ((1 << 4) - 1)
#define LK_SLOT_OPTIONMASK (~LK_SLOT_TYPEMASK)
#define LK_SLOT_GETTYPE(self) ((self)->typeandoption & LK_SLOT_TYPEMASK)
#define LK_SLOT_SETTYPE(self, type) ((self)->typeandoption = ((self)->typeandoption & LK_SLOT_OPTIONMASK) | (type))
#define LK_SLOT_SETOPTION(self, option) ((self)->typeandoption |= (option))
#define LK_SLOT_CHECKOPTION(self, option) ((self)->typeandoption & (option))

// ext map
void lk_obj_type_init(lk_vm_t *vm);
void lk_obj_lib_init(lk_vm_t *vm);

// new
lk_obj_t *lk_obj_alloc_type(lk_obj_t *parent, size_t s);
lk_obj_t *lk_obj_alloc(lk_obj_t *parent);
lk_obj_t *lk_obj_alloc_with(lk_obj_t *parent, lk_slots_t *slots);
lk_obj_t *lk_obj_clone(lk_obj_t *self);
void lk_obj_just_free(lk_obj_t *self);

// update - view
#define LK_OBJ_DEFVIEWSETTER(t, field) void lk_obj_set_##field(lk_obj_t *self, t field)
LK_OBJ_DEFVIEWSETTER(lk_viewallocfunc_t *, alloc_func);
LK_OBJ_DEFVIEWSETTER(lk_viewmarkfunc_t *, mark_func);
LK_OBJ_DEFVIEWSETTER(lk_viewfreefunc_t *, free_func);

// update
void lk_obj_extend(lk_obj_t *self, lk_obj_t *parent);
struct lk_slot *lk_obj_setslot(lk_obj_t *self, lk_obj_t *k, lk_obj_t *check, lk_obj_t *v);
void lk_obj_set_argument(lk_obj_t *self, lk_obj_t *k, lk_obj_t *check, lk_obj_t *v);
struct lk_slot *lk_obj_set_slot_by_cstr(lk_obj_t *self, const char *k, lk_obj_t *check, lk_obj_t *v);
lk_obj_t *lk_obj_get_value_by_cstr(lk_obj_t *self, const char *k);
void lk_obj_watch(lk_obj_t *self);
void lk_obj_watch_all(lk_obj_t *self);
void lk_obj_copy_slots(lk_obj_t *self, lk_obj_t *from);
void lk_obj_freeze(lk_obj_t *self);
bool lk_obj_is_frozen(lk_obj_t *self);
void lk_obj_check_change(lk_obj_t *self);
bool lk_obj_is_only_named(lk_obj_t *self);
bool lk_obj_is_out_of_reach(lk_obj_t *self);
void lk_obj_check_reach(lk_obj_t *self, lk_str_t *name);
void lk_obj_set_value_on_slot(lk_obj_t *self, struct lk_slot *slot, lk_obj_t *v);
void lk_obj_keep_type(lk_obj_t *self, struct lk_slot *slot, lk_obj_t *v);
lk_obj_t *lk_obj_assign(lk_obj_t *self, struct lk_slot *slot, lk_str_t *k, lk_obj_t *v);
int lk_obj_calc_ancestors(lk_obj_t *self);
void lk_obj_set_cfunc_lk(lk_obj_t *self, const char *name, lk_cfunc_lk_t *cfunc, ...);
void lk_obj_set_cfunc_creturn(lk_obj_t *self, const char *name, ...);
void lk_obj_set_cfunc_cvoid(lk_obj_t *self, const char *name, ...);
void lk_obj_set_cfunc_result(lk_obj_t *self, lk_obj_t *result, ...);

// info
// Visits every object that self gets its slots from, nearest first. Climbing a scope visits the scopes
// around it, and otherwise only its type
struct lk_lookup {
    lk_obj_t *at;
    vec_t *ancestors; // Set once the walk reaches an object with many parents
    int ancestor_at;
    bool is_view_first;
    bool is_climbing;
};
void lk_lookup_init(struct lk_lookup *self, lk_obj_t *start, bool is_view_first, bool is_climbing);
lk_obj_t *lk_lookup_next(struct lk_lookup *self);
lk_obj_t *lk_obj_parent(lk_obj_t *self);
int lk_obj_isa(lk_obj_t *self, lk_obj_t *t);
bool lk_obj_isa_cached(lk_obj_t *self, lk_obj_t *t, struct lk_typecache *cache);
struct lk_slot *lk_obj_getslot(lk_obj_t *self, lk_obj_t *k);
struct lk_slot *lk_obj_find_cached(lk_obj_t *self, lk_instr_t *msg, lk_obj_t **owner);
struct lk_slot *lk_obj_get_slot_hashed(lk_obj_t *self, lk_obj_t *k, uint32_t hash);
struct lk_slot *lk_obj_get_slot_from_any(lk_obj_t *self, lk_obj_t *k);
struct lk_slot *lk_obj_find_slot(lk_obj_t *self, lk_obj_t *k, bool is_climbing, lk_obj_t **owner);
uint32_t lk_obj_hash_code(const void *k);
int lk_obj_key_cmp(const void *self, const void *other);
#define LK_OBJ_ISTYPE(self, t) \
    ((self) == (t) || (t) == LK_VM(self)->t_obj || ((self)->o.view->type == (t)) || lk_obj_isa((self), (t)))
#define LK_OBJ_OWNSVIEW(self) ((self)->o.view->type == LK_OBJ(self))
#define LK_OBJ_HASPARENTS(self) ((ptrdiff_t)((self)->o.view->parent) & 1)
#define LK_OBJ_PARENTS(self) ((vec_t *)((ptrdiff_t)((self)->o.view->parent) & ~1))
#define LK_OBJ_ISCFUNC(self) (((self)->o.view->kinds & LK_VIEWKIND_CFUNC) != 0)
#define LK_OBJ_ISSCOPE(self) (((self)->o.view->kinds & LK_VIEWKIND_SCOPE) != 0)
#define LK_OBJ_ISGFUNC(self) (((self)->o.view->kinds & LK_VIEWKIND_GFUNC) != 0)
#define LK_OBJ_ISFUNC(self) (((self)->o.view->kinds & LK_VIEWKIND_FUNC) != 0)
#define LK_OBJ_ISLFUNC(self) (((self)->o.view->kinds & LK_VIEWKIND_LFUNC) != 0)
#define LK_OBJ_ISCALLABLE(self) (LK_OBJ_ISFUNC(self) && (self)->o.view->type != (lk_obj_t *)(self))
#define LK_OBJ_ISINSTR(self) (((self)->o.view->kinds & LK_VIEWKIND_INSTR) != 0)

void lk_obj_name_func(struct lk_slot *slot, lk_obj_t *func, lk_str_t *comment);
lk_obj_t *lk_obj_new_from_direct(lk_obj_t *owner, lk_obj_t *v);
lk_obj_t *lk_obj_get_cfield(lk_obj_t *self, struct lk_slot *slot);

static inline lk_obj_t *lk_obj_get_value_from_slot(lk_obj_t *self, struct lk_slot *slot) {
    if (LK_SLOT_GETTYPE(slot) == LK_SLOTTYPE_CFIELDLKOBJ)
        return lk_obj_get_cfield(self, slot);

    if (IS_DIRECT(slot->value.lkobj))
        return slot->value.lkobj = lk_obj_new_from_direct(self, slot->value.lkobj);

    return slot->value.lkobj;
}
#endif
