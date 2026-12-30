#include "made.h"
#include "lib.h"
#include "task.h"

// Longer functions aren't there to make types, and looking up all of their names would take a while
enum { MAX_NAMES = 2000 };

#define MADE(v) (LK_RECORD(v)->shape->made)

// The function that return would leave, or NULL outside of any
static lk_scope_t *find_home(lk_scope_t *scope) {
    for (; scope != NULL && scope->func != NULL; scope = scope->parent) {
        if (scope->unbound != NULL)
            return NULL;

        if (CHKOPT(LK_FUNC(scope->func)->cf.opts, LK_FUNCOASSIGNED))
            return scope;
    }

    return NULL;
}

static bool is_definition(lk_instr_t *instr) {
    return instr->type == LK_INSTRTYPE_SCOPEMSG && lk_instr_get_name_kind(instr) == LK_NAMEKIND_DEFINE &&
           instr->next != NULL && instr->next->type == LK_INSTRTYPE_APPLY && instr->next->v != NULL;
}

// Adds all names in the code, and those that it defines. They can be the same
static void add_names(lk_instr_t *instr, vec_t *names, vec_t *own) {
    if (instr != NULL)
        lk_vm_check_stack(LK_VM(instr));

    for (; instr != NULL && VEC_COUNT(names) <= MAX_NAMES; instr = instr->next) {
        if (is_definition(instr))
            vec_ptr_push(own, LK_INSTR(instr->next->v)->v);

        else if (instr->type == LK_INSTRTYPE_SCOPEMSG)
            vec_ptr_push(names, instr->v);

        if (instr->type == LK_INSTRTYPE_APPLY || instr->type == LK_INSTRTYPE_LIST)
            add_names(LK_INSTR(instr->v), names, own);

        else if (instr->type == LK_INSTRTYPE_FUNC) {
            add_names(LK_LFUNC(instr->v)->cf.sigdef, names, own);
            add_names(LK_LFUNC(instr->v)->cf.resultdef, names, own);
            add_names(LK_LFUNC(instr->v)->first, names, own);
        }
    }
}

// Something that the function defines later could also be a name outside of it, like in
// Stack := stack_of(Integer), but it isn't about that one
static lk_obj_t *find_value(lk_scope_t *scope, lk_scope_t *home, lk_obj_t *name, vec_t *own) {
    for (;; scope = scope->parent) {
        struct lk_slot *slot = lk_obj_getslot(LK_OBJ(scope), name);

        if (slot != NULL)
            return lk_obj_get_value_from_slot(LK_OBJ(scope), slot);

        if (scope == home)
            break;
    }

    VEC_EACH_PTR(own, i, one, if (VEC_EQ(VEC(LK_OBJ(one)), VEC(name))) return NULL);

    lk_obj_t *owner = NULL;
    struct lk_slot *slot = home->parent != NULL ? lk_obj_find_slot(LK_OBJ(home->parent), name, true, &owner) : NULL;

    return slot != NULL ? lk_obj_get_value_from_slot(owner, slot) : NULL;
}

// Adds what every name in the function was. Returns false if that's too much
static bool add_values(struct lk_made *self, lk_scope_t *scope, lk_scope_t *home) {
    vec_t *names = vec_ptr_alloc(), *own = vec_ptr_alloc();

    add_names(home->first, names, own);
    VEC_EACH_PTR(names, i, name, {
        lk_obj_t *v = find_value(scope, home, name, own);

        vec_ptr_push(self->values, v);

        if (v != NULL && LK_OBJ_ISDECLARED(v))
            self->hash = self->hash * 31 + (uint32_t)((uintptr_t)v >> 4);
    });
    vec_ptr_push(self->values, home->self);

    bool is_all = VEC_COUNT(names) <= MAX_NAMES;

    vec_free(names);
    vec_free(own);
    return is_all;
}

// new
static uint32_t hash_pointer(const void *v) {
    return (uint32_t)((uintptr_t)v >> 4);
}

// Describes a call of type, or gives NULL if it's not in a function
struct lk_made *lk_made_read(lk_scope_t *local, lk_lfunc_t *block) {
    lk_vm_t *vm = LK_VM(local);
    lk_scope_t *scope = local->caller->scope, *home = scope != NULL ? find_home(scope) : NULL,
               *block_home = find_home(block->scope);

    if (home == NULL || block_home == NULL || lk_hold_is_off(vm, scope->world))
        return NULL;

    struct lk_made *self = mem_alloc(sizeof(struct lk_made));

    self->place = local->caller->current;
    self->code = block->first;
    self->world = lk_scope_find_world(scope);
    self->scope = scope;
    self->home = home;
    self->values = vec_ptr_alloc();
    self->done = vec_ptr_alloc();
    self->hash = hash_pointer(self->place) * 31 + hash_pointer(self->code);

    // The block can come from another function, like the one for action
    if (!add_values(self, scope, home) || (block_home != home && !add_values(self, block->scope, block_home))) {
        lk_made_free(self);
        return NULL;
    }

    return self;
}

void lk_made_mark(struct lk_made *self, void (*mark)(lk_obj_t *)) {
    mark(LK_OBJ(self->place));
    mark(LK_OBJ(self->code));
    mark(LK_OBJ(self->world));
    mark(LK_OBJ(self->scope));
    mark(LK_OBJ(self->home));
    VEC_EACH_PTR(self->values, i, v, mark(v));
    VEC_EACH_PTR(self->done, i, v, mark(v));
}

void lk_made_add(struct lk_made *self, lk_obj_t *type) {
    lk_obj_t **bucket = &LK_VM(type)->made[self->hash % LK_MADE_BUCKETS];

    self->type = type;
    self->next = *bucket;

    if (*bucket != NULL)
        MADE(*bucket)->prev = type;

    *bucket = type;
    MADE(type) = self;
    lk_obj_add_ref(type, LK_OBJ(self->scope));
    lk_obj_add_ref(type, LK_OBJ(self->home));
}

void lk_made_free(struct lk_made *self) {
    if (self->type != NULL) {
        if (self->prev != NULL)
            MADE(self->prev)->next = self->next;
        else
            LK_VM(self->type)->made[self->hash % LK_MADE_BUCKETS] = self->next;

        if (self->next != NULL)
            MADE(self->next)->prev = self->prev;
    }

    vec_free(self->values);
    vec_free(self->done);
    mem_free(self);
}

// info
static int get_depth(lk_scope_t *scope, lk_scope_t *from) {
    int depth = 0;

    for (lk_scope_t *i = from; i != NULL; i = i->parent, depth++) {
        if (i == scope)
            return depth;
    }

    return -1;
}

static bool is_same_value(struct lk_made *self, lk_obj_t *a, struct lk_made *other, lk_obj_t *b) {
    if (a == b)
        return true;

    if (a == NULL || b == NULL)
        return false;

    // One that's defined in there is new every time, but has the same code
    if (LK_OBJ_ISLFUNC(a) && LK_OBJ_ISLFUNC(b) && lk_task_of(a) == NULL && lk_task_of(b) == NULL &&
        LK_LFUNC(a)->first == LK_LFUNC(b)->first) {
        int depth = get_depth(LK_LFUNC(a)->scope, self->scope);
        return depth >= 0 && depth == get_depth(LK_LFUNC(b)->scope, other->scope) &&
               get_depth(LK_LFUNC(a)->scope, self->scope) <= get_depth(self->home, self->scope);
    }

    return lk_check_is_same(a, b);
}

static bool is_same(struct lk_made *self, struct lk_made *other) {
    if (self->hash != other->hash || self->place != other->place || self->code != other->code ||
        self->world != other->world || VEC_COUNT(self->values) != VEC_COUNT(other->values))
        return false;

    VEC_EACH_PTR(self->values, i, v, {
        if (!is_same_value(self, v, other, VEC_ATPTR(other->values, i)))
            return false;
    });
    return true;
}

// Returns the type that the same call made before, or NULL
lk_obj_t *lk_made_find(struct lk_made *self) {
    lk_vm_t *vm = LK_VM(self->scope);

    for (lk_obj_t *i = vm->made[self->hash % LK_MADE_BUCKETS]; i != NULL; i = MADE(i)->next) {
        if (MADE(i)->is_ready && is_same(self, MADE(i))) {
            MADE(i)->is_shared = true;
            return i;
        }
    }

    return NULL;
}

// Whether two functions have the same code, and every name in it is the same for both. It's for the conditions of
// types, which are new every time that the code around them runs, but can't change anything
bool lk_made_is_same_code(lk_obj_t *a, lk_obj_t *b) {
    if (a == b)
        return true;

    if (LK_OBJ_ISGFUNC(a) && LK_OBJ_ISGFUNC(b)) {
        vec_t *cases = LK_GFUNC(a)->funcs, *others = LK_GFUNC(b)->funcs;

        if (VEC_COUNT(cases) != VEC_COUNT(others))
            return false;

        VEC_EACH_PTR(cases, i, one, {
            if (!lk_made_is_same_code(one, VEC_ATPTR(others, i)))
                return false;
        });
        return true;
    }

    if (!LK_OBJ_ISLFUNC(a) || !LK_OBJ_ISLFUNC(b) || LK_LFUNC(a)->first != LK_LFUNC(b)->first)
        return false;

    lk_scope_t *scope = LK_LFUNC(a)->scope, *other_scope = LK_LFUNC(b)->scope;

    if (scope == other_scope)
        return true;

    struct lk_made self = {.scope = scope, .home = find_home(scope)};
    struct lk_made other = {.scope = other_scope, .home = find_home(other_scope)};

    if (self.home == NULL || other.home == NULL || self.home->self != other.home->self)
        return false;

    vec_t *names = vec_ptr_alloc(), *own = vec_ptr_alloc();

    add_names(LK_LFUNC(a)->cf.sigdef, names, own);
    add_names(LK_LFUNC(a)->first, names, own);

    bool is_same = VEC_COUNT(names) <= MAX_NAMES;

    for (int i = 0; is_same && i < VEC_COUNT(names); i++) {
        lk_obj_t *name = VEC_ATPTR(names, i);

        is_same = is_same_value(
            &self, find_value(scope, self.home, name, own), &other, find_value(other_scope, other.home, name, own));
    }

    vec_free(names);
    vec_free(own);
    return is_same;
}

static struct lk_made *get_made(lk_obj_t *type) {
    return LK_OBJ_ISDECLARED(type) ? MADE(type) : NULL;
}

// The function that made the type goes on after that, and may add methods to it. They're already there the next time
bool lk_made_is_done(lk_obj_t *type, lk_instr_t *place) {
    struct lk_made *self = get_made(type);

    if (self == NULL || place == NULL)
        return false;

    if (self->is_shared)
        VEC_EACH_PTR(self->done, i, v, if (v == (void *)place) return true);

    vec_ptr_push(self->done, lk_obj_add_ref(type, LK_OBJ(place)));
    return false;
}

// It's called like the first variable that it was in
bool lk_made_keeps_name(lk_obj_t *type) {
    struct lk_made *self = get_made(type);

    return self != NULL && self->is_shared && lk_obj_getslot(type, LK_OBJ(LK_VM(type)->str_type)) != NULL;
}
