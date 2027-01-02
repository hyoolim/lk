#include "made.h"
#include "lib.h"
#include "task.h"

// Longer functions aren't there to make types, and looking up all of their names would take a while
enum { MAX_NAMES = 2000 };

// Same for what's in the arguments, and how deep that goes, since a list can be in itself
enum { MAX_PARTS = 10000, MAX_DEPTH = 100 };

#define MADE(v) (MADI_RECORD(v)->shape->made)

// The function that return would leave, or NULL outside of any
static madi_scope_t *find_home(madi_scope_t *scope) {
    for (; scope != NULL && scope->func != NULL; scope = scope->parent) {
        if (scope->unbound != NULL)
            return NULL;

        if (MADI_HAS_OPTION(MADI_FUNC(scope->func)->cf.opts, MADI_FUNC_IS_ASSIGNED))
            return scope;
    }

    return NULL;
}

static bool is_definition(madi_instr_t *instr) {
    return instr->type == MADI_INSTR_TYPE_SCOPE_MSG && madi_instr_get_name_kind(instr) == MADI_NAME_KIND_DEFINE &&
           instr->next != NULL && instr->next->type == MADI_INSTR_TYPE_APPLY && instr->next->v != NULL;
}

// The name that gets another value here, as in n = 1 and n += 1, or NULL
static madi_obj_t *get_changed(madi_instr_t *instr) {
    if (instr->type != MADI_INSTR_TYPE_SCOPE_MSG)
        return NULL;

    if (madi_scope_is_update(instr->next))
        return instr->v;

    if (madi_instr_get_name_kind(instr) != MADI_NAME_KIND_ASSIGN || instr->next == NULL ||
        instr->next->type != MADI_INSTR_TYPE_APPLY || instr->next->v == NULL ||
        MADI_INSTR(instr->next->v)->type != MADI_INSTR_TYPE_STR)
        return NULL;

    return MADI_INSTR(instr->next->v)->v;
}

// Adds all names in the code, those that it defines, and those that it changes if that's asked for. They can be the
// same
static void add_names(madi_instr_t *instr, vec_t *names, ht_t *own, ht_t *changed) {
    if (instr != NULL)
        madi_vm_check_stack(MADI_VM_OF(instr));

    for (; instr != NULL && VEC_COUNT(names) <= MAX_NAMES; instr = instr->next) {
        madi_obj_t *name = changed != NULL ? get_changed(instr) : NULL;

        if (name != NULL)
            ht_set(changed, name);

        if (is_definition(instr))
            ht_set(own, MADI_INSTR(instr->next->v)->v);

        else if (instr->type == MADI_INSTR_TYPE_SCOPE_MSG)
            vec_ptr_push(names, instr->v);

        if (instr->type == MADI_INSTR_TYPE_APPLY || instr->type == MADI_INSTR_TYPE_LIST)
            add_names(MADI_INSTR(instr->v), names, own, changed);

        else if (instr->type == MADI_INSTR_TYPE_FUNC) {
            add_names(MADI_LFUNC(instr->v)->cf.sig_def, names, own, changed);
            add_names(MADI_LFUNC(instr->v)->cf.result_def, names, own, changed);
            add_names(MADI_LFUNC(instr->v)->first, names, own, changed);
        }
    }
}

// Whether the blocks that the message gets are about another object, so that .name in there is a field of that one
static bool is_about_other(madi_instr_t *msg) {
    static const char *names[] = {"extend", "with", "do", NULL};

    for (int i = 0; msg->type == MADI_INSTR_TYPE_APPLY_MSG && names[i] != NULL; i++) {
        if (vec_str_cmp_cstr(MADI_SEQ_DATA(msg->v), names[i]) == 0)
            return true;
    }

    return false;
}

// Adds the fields of its own object that the code uses, like in .top or SELF.top
static void add_fields(madi_instr_t *instr, vec_t *fields) {
    if (instr != NULL)
        madi_vm_check_stack(MADI_VM_OF(instr));

    for (; instr != NULL && VEC_COUNT(fields) <= MAX_NAMES; instr = instr->next) {
        if (instr->type == MADI_INSTR_TYPE_SELF_MSG)
            vec_ptr_push(fields, instr->v);

        else if (instr->type == MADI_INSTR_TYPE_SCOPE_MSG && instr->next != NULL &&
                 instr->next->type == MADI_INSTR_TYPE_APPLY_MSG &&
                 vec_str_cmp_cstr(MADI_SEQ_DATA(instr->v), "SELF") == 0)
            vec_ptr_push(fields, instr->next->v);

        else if (instr->type == MADI_INSTR_TYPE_APPLY || instr->type == MADI_INSTR_TYPE_LIST)
            add_fields(MADI_INSTR(instr->v), fields);

        else if (instr->type == MADI_INSTR_TYPE_FUNC)
            add_fields(MADI_LFUNC(instr->v)->first, fields);

        if (is_about_other(instr) && instr->next != NULL && instr->next->type == MADI_INSTR_TYPE_APPLY)
            instr = instr->next;
    }
}

static uint64_t mix(uint64_t hash, uint64_t v) {
    hash = (hash ^ v) * 0x9e3779b97f4a7c15u;
    return hash ^ (hash >> 32);
}

// Whether it can be the same object with something else in it. Types can get methods, but stay the same type
static bool has_contents(madi_obj_t *v) {
    return !MADI_OBJ_OWNS_VIEW(v) && !MADI_OBJ_IS_FUNC(v) && !MADI_OBJ_IS_SCOPE(v) && !MADI_OBJ_IS_LIMIT(v) &&
           madi_task_of(v) == NULL;
}

enum { TEXT_HASH = 3 };

static uint64_t hash_text(const uint8_t *bytes, int count) {
    uint64_t hash = TEXT_HASH;

    for (int i = 0; i < count; i++)
        hash = mix(hash, bytes[i]);

    return hash;
}

// Changes when something in the value does. Left is how many parts it can still look at, and less than 0 if there are
// too many
static uint64_t hash_contents(madi_obj_t *v, int *left, int depth) {
    if (MADI_IS_INT(v))
        return mix(1, (val_t)v);

    // A text with one letter can be an object or not
    if (MADI_IS_CHAR(v)) {
        uint8_t bytes[4];

        return hash_text(bytes, text_write(bytes, MADI_TO_CHAR(v)));
    }

    if (depth > MAX_DEPTH)
        *left = 0;

    if (v == NULL || --*left < 0)
        return 0;

    madi_vm_t *vm = MADI_VM_OF(v);

    if (!has_contents(v))
        return mix(2, (uintptr_t)v);

    // A small whole number can be an object or not
    if (MADI_OBJ_IS_TYPE(v, vm->t_num)) {
        num_t num = MADI_NUM(v)->data;

        return num.type == NUM_TYPE_INT && MADI_FITS_INT(num.i) ? mix(1, MADI_FROM_INT(num.i))
                                                                : mix((uint64_t)num.type, (uint64_t)num.i);
    }

    if (MADI_OBJ_IS_TYPE(v, vm->t_char))
        return mix(1, MADI_FROM_CHAR(MADI_CHAR_DATA(v)));

    uint64_t hash = TEXT_HASH;

    // Lists and text know their type, since [] and '' aren't the same
    if (madi_obj_has_data_of(v, vm->t_str)) {
        vec_t *text = MADI_SEQ_DATA(v);

        hash = hash_text((const uint8_t *)text->first, VEC_COUNT(text));

        *left -= VEC_COUNT(text) / 16;

    } else if (madi_obj_has_data_of(v, vm->t_list)) {
        VEC_EACH_PTR(MADI_SEQ_RAW_DATA(v), i, one, {
            hash = mix(hash, hash_contents(one, left, depth + 1));

            if (*left < 0)
                return 0;
        });
        hash = mix(hash, 4);

    } else if (madi_obj_has_data_of(v, vm->t_map)) {
        // They can be in any order
        uint64_t sum = 0;

        HT_EACH(MADI_MAP_DATA(v), i, {
            sum += mix(hash_contents(MADI_OBJ(i->key), left, depth + 1),
                       hash_contents(HT_ITEM_VALUE(madi_obj_t *, i), left, depth + 1));

            if (*left < 0)
                return 0;
        });
        hash = mix(sum, 5);
    }

    // The fields of a record or object
    if (v->o.slots != NULL)
        MADI_SLOTS_EACH(v->o.slots, name, slot, {
            hash = mix(hash, hash_contents(madi_obj_get_value_from_slot(v, slot), left, depth + 1));

            if (*left < 0)
                return 0;
        });

    return hash;
}

// Something that the function defines later could also be a name outside of it, like in
// Stack := stack_of(Integer), but it isn't about that one
static madi_obj_t *find_value(madi_scope_t *scope, madi_scope_t *home, madi_obj_t *name, ht_t *own, bool *is_inside) {
    *is_inside = true;

    for (;; scope = scope->parent) {
        struct madi_slot *slot = madi_obj_get_slot(MADI_OBJ(scope), name);

        if (slot != NULL)
            return madi_obj_get_value_from_slot(MADI_OBJ(scope), slot);

        if (scope == home)
            break;
    }

    *is_inside = false;

    if (ht_get(own, name) != NULL)
        return NULL;

    madi_obj_t *owner = NULL;
    struct madi_slot *slot =
        home->parent != NULL ? madi_obj_find_slot(MADI_OBJ(home->parent), name, true, &owner) : NULL;

    return slot != NULL ? madi_obj_get_value_from_slot(owner, slot) : NULL;
}

// Adds what every name in the function was. Returns false if that's too much, or if the function changes one
static bool add_values(struct madi_made *self, madi_scope_t *scope, madi_scope_t *home) {
    vec_t *names = vec_ptr_alloc();
    ht_t *own = ht_alloc(0, madi_obj_hash_code, madi_obj_key_cmp);
    ht_t *changed = ht_alloc(0, madi_obj_hash_code, madi_obj_key_cmp);
    int left = MAX_PARTS;
    bool is_changed = false;

    add_names(home->first, names, own, changed);
    VEC_EACH_PTR(names, i, name, {
        bool is_inside;
        madi_obj_t *v = find_value(scope, home, name, own, &is_inside);

        vec_ptr_push(self->values, v);

        // Methods use the variable itself, and every call of the function has its own
        is_changed = is_changed || (is_inside && ht_get(changed, name) != NULL);

        if (v != NULL && MADI_OBJ_IS_DECLARED(v))
            self->hash = self->hash * 31 + (uint32_t)((uintptr_t)v >> 4);

        // An argument can be the same list with something else in it. What's outside of the function isn't one, and
        // methods of the type may well change it
        if (is_inside && v != NULL && left >= 0 && has_contents(v))
            self->contents = mix(self->contents, hash_contents(v, &left, 0));
    });
    vec_ptr_push(self->values, home->self);

    bool is_all = VEC_COUNT(names) <= MAX_NAMES && left >= 0 && !is_changed;

    // Like a name outside of the function, so a field that gets another value counts, and what's in its list doesn't
    if (home->self != NULL && !MADI_OBJ_IS_SCOPE(home->self)) {
        vec_clear(names);
        add_fields(home->first, names);
        is_all = is_all && VEC_COUNT(names) <= MAX_NAMES;
        VEC_EACH_PTR(names, i, name, {
            madi_obj_t *owner = NULL;
            struct madi_slot *slot = madi_obj_find_slot(home->self, name, true, &owner);

            vec_ptr_push(self->values, slot != NULL ? madi_obj_get_value_from_slot(owner, slot) : NULL);
        });
    }

    vec_free(names);
    ht_free(own);
    ht_free(changed);
    return is_all;
}

// new
static uint32_t hash_pointer(const void *v) {
    return (uint32_t)((uintptr_t)v >> 4);
}

// Describes a call of type, or gives NULL if it's not in a function
struct madi_made *madi_made_read(madi_scope_t *local, madi_lfunc_t *block) {
    madi_vm_t *vm = MADI_VM_OF(local);
    madi_scope_t *scope = local->caller->scope, *home = scope != NULL ? find_home(scope) : NULL,
                 *block_home = find_home(block->scope);

    if (home == NULL || block_home == NULL || madi_hold_is_off(vm, scope->world))
        return NULL;

    struct madi_made *self = mem_alloc(sizeof(struct madi_made));

    self->place = local->caller->current;
    self->code = block->first;
    self->world = madi_scope_find_world(scope);
    self->scope = scope;
    self->home = home;
    self->values = vec_ptr_alloc();
    self->done = vec_ptr_alloc();
    self->hash = hash_pointer(self->place) * 31 + hash_pointer(self->code);

    // The block can come from another function, like the one for action
    if (!add_values(self, scope, home) || (block_home != home && !add_values(self, block->scope, block_home))) {
        madi_made_free(self);
        return NULL;
    }

    return self;
}

void madi_made_mark(struct madi_made *self, void (*mark)(madi_obj_t *)) {
    mark(MADI_OBJ(self->place));
    mark(MADI_OBJ(self->code));
    mark(MADI_OBJ(self->world));
    mark(MADI_OBJ(self->scope));
    mark(MADI_OBJ(self->home));
    VEC_EACH_PTR(self->values, i, v, mark(v));
    VEC_EACH_PTR(self->done, i, v, mark(v));
}

void madi_made_add(struct madi_made *self, madi_obj_t *type) {
    madi_obj_t **bucket = &MADI_VM_OF(type)->made[self->hash % MADI_MADE_BUCKETS];

    self->type = type;
    self->next = *bucket;

    if (*bucket != NULL)
        MADE(*bucket)->prev = type;

    *bucket = type;
    MADE(type) = self;
    madi_obj_add_ref(type, MADI_OBJ(self->scope));
    madi_obj_add_ref(type, MADI_OBJ(self->home));
}

void madi_made_free(struct madi_made *self) {
    if (self->type != NULL) {
        if (self->prev != NULL)
            MADE(self->prev)->next = self->next;
        else
            MADI_VM_OF(self->type)->made[self->hash % MADI_MADE_BUCKETS] = self->next;

        if (self->next != NULL)
            MADE(self->next)->prev = self->prev;
    }

    vec_free(self->values);
    vec_free(self->done);
    mem_free(self);
}

// info
static int get_depth(madi_scope_t *scope, madi_scope_t *from) {
    int depth = 0;

    for (madi_scope_t *i = from; i != NULL; i = i->parent, depth++) {
        if (i == scope)
            return depth;
    }

    return -1;
}

static bool is_same_value(struct madi_made *self, madi_obj_t *a, struct madi_made *other, madi_obj_t *b) {
    if (a == b)
        return true;

    if (a == NULL || b == NULL)
        return false;

    // One that's defined in there is new every time, but has the same code
    if (MADI_OBJ_IS_LFUNC(a) && MADI_OBJ_IS_LFUNC(b) && madi_task_of(a) == NULL && madi_task_of(b) == NULL &&
        MADI_LFUNC(a)->first == MADI_LFUNC(b)->first) {
        int depth = get_depth(MADI_LFUNC(a)->scope, self->scope);
        return depth >= 0 && depth == get_depth(MADI_LFUNC(b)->scope, other->scope) &&
               get_depth(MADI_LFUNC(a)->scope, self->scope) <= get_depth(self->home, self->scope);
    }

    return madi_check_is_same(a, b);
}

static bool is_same(struct madi_made *self, struct madi_made *other) {
    if (self->hash != other->hash || self->contents != other->contents || self->place != other->place ||
        self->code != other->code || self->world != other->world || VEC_COUNT(self->values) != VEC_COUNT(other->values))
        return false;

    VEC_EACH_PTR(self->values, i, v, {
        if (!is_same_value(self, v, other, VEC_AT_PTR(other->values, i)))
            return false;
    });
    return true;
}

// Whether one of the calls around this one is still making the type, as in
// Tree := { item | type { value : item, left : Tree(item)? } }. One that had an error in it isn't ready either
static bool is_being_made(madi_obj_t *type, madi_scope_t *local) {
    for (madi_scope_t *i = local->caller; i != NULL; i = i->caller)
        VEC_EACH_PTR(&i->stack, j, v, {
            if (v == type)
                return true;
        });

    return false;
}

// Returns the type that the same call made before, or NULL
madi_obj_t *madi_made_find(struct madi_made *self, madi_scope_t *local) {
    madi_vm_t *vm = MADI_VM_OF(self->scope);

    for (madi_obj_t *i = vm->made[self->hash % MADI_MADE_BUCKETS]; i != NULL; i = MADE(i)->next) {
        if (!is_same(self, MADE(i)))
            continue;

        if (MADE(i)->is_ready) {
            MADE(i)->is_shared = true;
            return i;
        }

        if (is_being_made(i, local))
            return i;
    }

    return NULL;
}

// Whether two functions have the same code, and every name in it is the same for both. It's for the conditions of
// types, which are new every time that the code around them runs, but can't change anything
bool madi_made_is_same_code(madi_obj_t *a, madi_obj_t *b) {
    if (a == b)
        return true;

    if (MADI_OBJ_IS_GFUNC(a) && MADI_OBJ_IS_GFUNC(b)) {
        vec_t *cases = MADI_GFUNC(a)->funcs, *others = MADI_GFUNC(b)->funcs;

        if (VEC_COUNT(cases) != VEC_COUNT(others))
            return false;

        VEC_EACH_PTR(cases, i, one, {
            if (!madi_made_is_same_code(one, VEC_AT_PTR(others, i)))
                return false;
        });
        return true;
    }

    if (!MADI_OBJ_IS_LFUNC(a) || !MADI_OBJ_IS_LFUNC(b) || MADI_LFUNC(a)->first != MADI_LFUNC(b)->first)
        return false;

    madi_scope_t *scope = MADI_LFUNC(a)->scope, *other_scope = MADI_LFUNC(b)->scope;

    if (scope == other_scope)
        return true;

    struct madi_made self = {.scope = scope, .home = find_home(scope)};
    struct madi_made other = {.scope = other_scope, .home = find_home(other_scope)};

    if (self.home == NULL || other.home == NULL || self.home->self != other.home->self)
        return false;

    vec_t *names = vec_ptr_alloc();
    ht_t *own = ht_alloc(0, madi_obj_hash_code, madi_obj_key_cmp);

    add_names(MADI_LFUNC(a)->cf.sig_def, names, own, NULL);
    add_names(MADI_LFUNC(a)->cf.result_def, names, own, NULL);
    add_names(MADI_LFUNC(a)->first, names, own, NULL);

    bool is_same = VEC_COUNT(names) <= MAX_NAMES;

    for (int i = 0; is_same && i < VEC_COUNT(names); i++) {
        madi_obj_t *name = VEC_AT_PTR(names, i);
        bool is_inside;

        is_same = is_same_value(&self,
                                find_value(scope, self.home, name, own, &is_inside),
                                &other,
                                find_value(other_scope, other.home, name, own, &is_inside));
    }

    vec_free(names);
    ht_free(own);
    return is_same;
}

static struct madi_made *get_made(madi_obj_t *type) {
    return MADI_OBJ_IS_DECLARED(type) ? MADE(type) : NULL;
}

// The function that made the type goes on after that, and may add methods to it. They're already there the next time
bool madi_made_is_done(madi_obj_t *type, madi_instr_t *place) {
    struct madi_made *self = get_made(type);

    if (self == NULL || place == NULL)
        return false;

    if (self->is_shared)
        VEC_EACH_PTR(self->done, i, v, if (v == (void *)place) return true);

    vec_ptr_push(self->done, madi_obj_add_ref(type, MADI_OBJ(place)));
    return false;
}

// It's called like the first variable that it was in
bool madi_made_keeps_name(madi_obj_t *type) {
    struct madi_made *self = get_made(type);

    return self != NULL && self->is_shared && madi_obj_get_slot(type, MADI_OBJ(MADI_VM_OF(type)->str_class)) != NULL;
}
