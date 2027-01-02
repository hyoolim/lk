// Finds calls that decided something, waited, and then changed what they decided by although another call had changed
// it in the meantime:
//
//   if(coupon.uses.size < coupon.most) { reply := fetch(pay); coupon.uses.push!(order) }
//
// Only madi try --overlaps turns this on, with the lines where the program decides something. While it's on, all code
// runs without compact steps and without doing calls at once, since those say nothing about what they read. When it's
// off, nothing is kept.
//
// A look is what a call read on one of those lines: a variable, a field, or what's in a list or map. Reading the same
// again after the wait makes it new, since whoever looks again knows what changed. A change by another call marks it,
// and one by the same call is where it goes wrong, or the end of it.
#include "overlap.h"
#include "lib.h"
#include "task.h"

enum { NOTHING = -1 };

struct madi_overlap_call {
    int starter; // The call that started it with ~, or 0
    int waits;   // How often it had to wait
    int told;    // The same when somebody asked last what it decided by
};

struct madi_decided {
    int line;
    madi_str_t *name; // Of the variable or field that it's about
};

struct madi_look {
    struct madi_look *next;
    madi_obj_t *owner;
    madi_str_t *name; // Of a variable or field, or NULL for what's in a list or map
    madi_obj_t *item; // Its key if it's only about one, or NULL
    int call, line, waits;
    uint64_t order; // Every look has a higher one
    bool is_changed;
};

// info
static int find_call(madi_vm_t *vm) {
    if (vm->task != NULL && !vm->task->is_main)
        return vm->task->watched;

    // With C code in the middle, the call is the one that this loop started from
    for (struct madi_rescue *r = vm->rescue; r != NULL; r = r->prev) {
        if (r->task != NULL && !r->task->is_main)
            return r->task->watched;
    }

    return 0;
}

// What a call starts with ~ is a part of it
static bool is_part_of(struct madi_overlap *all, int call, int whole) {
    for (; call != 0; call = all->calls[call].starter) {
        if (call == whole)
            return true;
    }

    return false;
}

// Whether it has the variables of a function that still runs. No other call changes those, and there are many
static bool is_running(madi_vm_t *vm, madi_obj_t *owner) {
    for (madi_scope_t *s = vm->current_scope; s != NULL && MADI_OBJ_IS_SCOPE(owner); s = s->caller) {
        if (MADI_OBJ(s) == owner)
            return true;
    }

    return false;
}

// The line of the program that led to this, or NOTHING if it's one like uses.push!(3), which reads the list only to
// change it
static int find_line(madi_vm_t *vm, bool is_look) {
    for (madi_scope_t *s = vm->current_scope; s != NULL; s = s->caller) {
        madi_instr_t *at = s->current;

        if (at == NULL || s->origin != MADI_ORIGIN_PROGRAM)
            continue;

        for (int i = 0; is_look && at != NULL && i < 3; i++, at = at->prev) {
            if (at->v != NULL && !MADI_IS_DIRECT(at->v) && at->type >= MADI_INSTR_TYPE_APPLY_MSG &&
                at->type <= MADI_INSTR_TYPE_SLOT_MSG && MADI_OBJ_IS_TYPE(at->v, vm->t_str) &&
                VEC_COUNT(MADI_SEQ_DATA(at->v)) > 1 && vec_str_get(MADI_SEQ_DATA(at->v), -1) == '!')
                return NOTHING;
        }

        return s->current->line;
    }

    return NOTHING;
}

static bool is_same(madi_obj_t *a, madi_obj_t *b) {
    madi_vm_t *vm = MADI_VM_OF(a);

    if (MADI_OBJ_IS_TYPE(a, vm->t_num) || MADI_OBJ_IS_TYPE(b, vm->t_num))
        return MADI_OBJ_IS_TYPE(a, vm->t_num) && MADI_OBJ_IS_TYPE(b, vm->t_num) &&
               num_cmp(MADI_NUM(a)->data, MADI_NUM(b)->data) == 0;

    return madi_obj_key_cmp(a, b) == 0;
}

// Without a name it's about what's in a list or map, which has none
static bool is_decision(struct madi_overlap *all, int line, madi_str_t *name) {
    int from = 0, to = all->decision_count;

    while (from < to) {
        int middle = (from + to) / 2;

        if (all->decisions[middle].line < line)
            from = middle + 1;
        else
            to = middle;
    }

    for (; from < all->decision_count && all->decisions[from].line == line; from++) {
        if (name == NULL || is_same(MADI_OBJ(all->decisions[from].name), MADI_OBJ(name)))
            return true;
    }

    return false;
}

// A file and the module that others get from it are two scopes with the same variables
static bool is_same_owner(madi_obj_t *a, madi_obj_t *b) {
    return a == b || (MADI_OBJ_IS_SCOPE(a) && MADI_OBJ_IS_SCOPE(b) && a->o.slots != NULL && a->o.slots == b->o.slots);
}

static struct madi_look **find_list(struct madi_overlap *all, madi_obj_t *owner) {
    if (MADI_OBJ_IS_SCOPE(owner))
        return &all->looks[0];

    return &all->looks[((uintptr_t)owner >> 4) * 31 % MADI_LOOK_LISTS];
}

// Whether changing one of them can change the other. A change of a whole map is one of each item, and the other way
// around
static bool is_about(struct madi_look *look, madi_obj_t *owner, madi_str_t *name, madi_obj_t *item) {
    if (!is_same_owner(look->owner, owner) || (look->name == NULL) != (name == NULL))
        return false;

    if (name != NULL)
        return is_same(MADI_OBJ(look->name), MADI_OBJ(name));

    return look->item == NULL || item == NULL || is_same(look->item, item);
}

// Only texts and numbers can be told apart for sure
static madi_obj_t *to_item(madi_vm_t *vm, madi_obj_t *owner, madi_obj_t *key) {
    return key != NULL && MADI_OBJ_IS_TYPE(owner, vm->t_map) &&
                   (MADI_OBJ_IS_TYPE(key, vm->t_str) || MADI_OBJ_IS_TYPE(key, vm->t_num))
               ? key
               : NULL;
}

// update
static void forget(struct madi_look **at) {
    struct madi_look *look = *at;

    *at = look->next;
    mem_free(look);
}

void madi_overlap_forget_all(struct madi_overlap *all) {
    if (all->decisions == NULL)
        return;

    for (int i = 0; i < MADI_LOOK_LISTS; i++) {
        while (all->looks[i] != NULL)
            forget(&all->looks[i]);
    }

    mem_free(all->looks);
    mem_free(all->decisions);
    mem_free(all->calls);
    *all = (struct madi_overlap){0};
}

void madi_overlap_start_call(madi_vm_t *vm, madi_task_t *t, madi_task_t *from) {
    struct madi_overlap *all = &vm->overlap;

    if (!all->is_on)
        return;

    if (all->call_count + 1 >= all->call_space) {
        all->call_space = all->call_space * 2 + 64;
        all->calls = mem_resize(all->calls, sizeof(*all->calls) * (size_t)all->call_space);
    }

    t->watched = ++all->call_count;
    all->calls[t->watched] = (struct madi_overlap_call){.starter = from != NULL && !from->is_main ? from->watched : 0};
}

void madi_overlap_end_call(madi_vm_t *vm, madi_task_t *t) {
    for (int i = 0; t->watched != 0 && i < MADI_LOOK_LISTS; i++) {
        for (struct madi_look **at = &vm->overlap.looks[i]; *at != NULL;) {
            if ((*at)->call == t->watched)
                forget(at);
            else
                at = &(*at)->next;
        }
    }

    t->watched = 0;
}

void madi_overlap_wait(madi_vm_t *vm, madi_task_t *t) {
    if (t->watched != 0)
        vm->overlap.calls[t->watched].waits++;
}

// The key is the name of a slot, or what's looked up in a map. Without one it's about all of a list or map
void madi_overlap_look(madi_vm_t *vm, madi_obj_t *owner, madi_obj_t *key, bool is_item) {
    struct madi_overlap *all = &vm->overlap;
    int call = find_call(vm), line = call != 0 ? find_line(vm, true) : NOTHING;

    madi_str_t *name = is_item || key == NULL ? NULL : MADI_STR(key);

    if (line == NOTHING || !is_decision(all, line, name) || is_running(vm, owner))
        return;

    madi_obj_t *item = is_item ? to_item(vm, owner, key) : NULL;
    struct madi_look **list = find_list(all, owner), *look = *list;

    while (look != NULL &&
           !(look->call == call && is_about(look, owner, name, item) && (look->item == NULL) == (item == NULL)))
        look = look->next;

    if (look == NULL) {
        look = mem_alloc(sizeof(*look));
        look->next = *list;
        *list = look;
    }

    // A scope that something has is never used again for another call
    owner->o.mark.isref = true;

    if (key != NULL)
        key->o.mark.isref = true;

    *look = (struct madi_look){.next = look->next,
                               .owner = owner,
                               .name = name,
                               .item = item,
                               .call = call,
                               .line = line,
                               .waits = all->calls[call].waits,
                               .order = ++all->look_count};
}

// A variable or field. If nothing is called on the list or map in it, as in lines ++ extras, it's about what's in there
// too. Otherwise that call says what it looks at. One like left -= 1 only reads it to change it
void madi_overlap_read(madi_vm_t *vm, madi_scope_t *self, madi_obj_t *owner, madi_obj_t *name, madi_obj_t *value) {
    madi_instr_t *next = self->next;
    bool is_called =
        next != NULL && (next->type == MADI_INSTR_TYPE_APPLY_MSG || next->type == MADI_INSTR_TYPE_SLOT_MSG);

    if (madi_scope_is_update(next))
        return;

    madi_overlap_look(vm, owner, name, false);

    if (!is_called && (MADI_OBJ_IS_TYPE(value, vm->t_list) || MADI_OBJ_IS_TYPE(value, vm->t_map)))
        madi_overlap_look(vm, value, NULL, true);
}

static void add_found(madi_vm_t *vm, struct madi_look *look) {
    madi_list_t *one = madi_list_new(vm);

    vec_ptr_push(MADI_SEQ_DATA(one), MADI_OBJ(madi_num_new_from_int(vm, look->line)));
    vec_ptr_push(MADI_SEQ_DATA(one), MADI_OBJ(madi_num_new_from_int(vm, find_line(vm, false))));
    vec_ptr_push(MADI_SEQ_DATA(one), look->is_changed ? vm->t_true : vm->t_false);
    vec_ptr_push(MADI_SEQ_DATA(one), look->name != NULL ? MADI_OBJ(look->name) : vm->t_nil);
    vec_ptr_push(MADI_SEQ_DATA(one), MADI_OBJ(madi_num_new_from_int(vm, look->call)));
    vec_ptr_push(MADI_SEQ_DATA(vm->overlap.found), MADI_OBJ(one));
}

static void change(madi_vm_t *vm, int call, madi_obj_t *owner, madi_str_t *name, madi_obj_t *item) {
    struct madi_overlap *all = &vm->overlap;

    for (struct madi_look **at = find_list(all, owner); *at != NULL;) {
        struct madi_look *look = *at;

        if (!is_about(look, owner, name, item)) {
            at = &look->next;

        } else if (!is_part_of(all, call, look->call)) {
            look->is_changed = true;
            at = &look->next;

        } else {
            if (look->waits < all->calls[look->call].waits)
                add_found(vm, look);

            forget(at);
        }
    }
}

// Something is about to change. The name is the one of the slot, or NULL for what's in it
void madi_overlap_change(madi_vm_t *vm, madi_obj_t *owner, madi_str_t *name) {
    struct madi_overlap *all = &vm->overlap;
    int call = find_call(vm);

    all->last = owner;

    if (name == NULL) {
        change(vm, call, owner, NULL, to_item(vm, owner, all->key));
        return;
    }

    // Whoever gives a field another list also decided by what was in the one before
    struct madi_slot *slot = madi_obj_get_slot(owner, MADI_OBJ(name));
    madi_obj_t *inside = slot != NULL ? madi_obj_get_value_from_slot(owner, slot) : NULL;

    change(vm, call, owner, name, NULL);

    if (inside != NULL && (MADI_OBJ_IS_TYPE(inside, vm->t_list) || MADI_OBJ_IS_TYPE(inside, vm->t_map)))
        change(vm, call, inside, NULL, NULL);
}

// gc
void madi_overlap_mark(madi_vm_t *vm, void (*mark)(madi_obj_t *)) {
    mark(MADI_OBJ(vm->overlap.found));
    mark(MADI_OBJ(vm->overlap.names));

    for (int i = 0; vm->overlap.looks != NULL && i < MADI_LOOK_LISTS; i++) {
        for (struct madi_look *look = vm->overlap.looks[i]; look != NULL; look = look->next) {
            mark(look->owner);
            mark(MADI_OBJ(look->name));
            mark(look->item);
        }
    }
}

// ext map - funcs
static int compare_lines(const void *a, const void *b) {
    return ((const struct madi_decided *)a)->line - ((const struct madi_decided *)b)->line;
}

// Starts with where the program decides something, each as [line, name of the field or variable]
static void overlaps_vm_list(madi_obj_t *self, madi_scope_t *local) {
    madi_vm_t *vm = MADI_VM;
    struct madi_overlap *all = &vm->overlap;
    vec_t *list = MADI_SEQ_DATA(MADI_ARG(0));

    madi_overlap_forget_all(all);
    all->looks = mem_alloc(sizeof(*all->looks) * MADI_LOOK_LISTS);
    memset(all->looks, 0, sizeof(*all->looks) * MADI_LOOK_LISTS);
    all->decisions = mem_alloc(sizeof(*all->decisions) * (size_t)(VEC_COUNT(list) + 1));
    all->names = MADI_LIST(MADI_ARG(0));

    for (int i = 0; i < VEC_COUNT(list); i++) {
        vec_t *one = MADI_SEQ_DATA(vec_ptr_get(list, i));

        all->decisions[all->decision_count++] =
            (struct madi_decided){MADI_NUM_TO_INDEX(vec_ptr_get(one, 0)), MADI_STR(vec_ptr_get(one, 1))};
    }

    qsort(all->decisions, (size_t)all->decision_count, sizeof(*all->decisions), compare_lines);
    all->found = madi_list_new(vm);
    MADI_RETURN(MADI_NIL);
}

// Whether calls that start from now on are looked at. Gives what it was before
static void look_at_overlaps_vm_bool(madi_obj_t *self, madi_scope_t *local) {
    madi_vm_t *vm = MADI_VM;
    bool was_on = vm->overlap.is_on;

    vm->overlap.is_on = vm->overlap.decisions != NULL && MADI_ARG(0) == vm->t_true;

    // Compact steps say nothing about what they do
    if (vm->overlap.is_on)
        madi_vm_leave_exec(vm);

    MADI_RETURN(was_on ? vm->t_true : vm->t_false);
}

// What was decided and then changed since the last time, each with the two lines and whether another call changed it in
// between, the name of the variable or field, or Nil for what's in a list or map, and the number of the call
static void found_overlaps_vm(madi_obj_t *self, madi_scope_t *local) {
    madi_vm_t *vm = MADI_VM;
    madi_list_t *found = vm->overlap.found;

    vm->overlap.found = madi_list_new(vm);
    MADI_RETURN(found != NULL ? found : madi_list_new(vm));
}

static madi_list_t *describe(madi_vm_t *vm, struct madi_look *look) {
    madi_list_t *one = madi_list_new(vm);

    vec_ptr_push(MADI_SEQ_DATA(one), MADI_OBJ(madi_num_new_from_int(vm, look->call)));
    vec_ptr_push(MADI_SEQ_DATA(one), MADI_OBJ(madi_num_new_from_int(vm, look->line)));
    vec_ptr_push(MADI_SEQ_DATA(one), MADI_OBJ_IS_SCOPE(look->owner) ? vm->t_nil : look->owner);
    vec_ptr_push(MADI_SEQ_DATA(one), look->name != NULL ? MADI_OBJ(look->name) : vm->t_nil);
    vec_ptr_push(MADI_SEQ_DATA(one), look->item != NULL ? look->item : vm->t_nil);
    vec_ptr_push(MADI_SEQ_DATA(one), look->is_changed ? vm->t_true : vm->t_false);
    vec_ptr_push(MADI_SEQ_DATA(one), MADI_OBJ(madi_num_new_from_int(vm, vm->overlap.calls[look->call].waits)));
    return one;
}

static int compare_looks(const void *a, const void *b) {
    const struct madi_look *x = *(struct madi_look *const *)a, *y = *(struct madi_look *const *)b;

    return x->call != y->call ? x->call - y->call : x->order < y->order ? -1 : 1;
}

// What a call that waits right now has decided by, or all of them that had to wait since the last time if it's 0. Each
// has the number of the call, the line, the object, the name of the field or variable, the key in a map, whether
// another call changed it since, and how often the call waited by now
static void waiting_overlaps_vm_num(madi_obj_t *self, madi_scope_t *local) {
    madi_vm_t *vm = MADI_VM;
    struct madi_overlap *all = &vm->overlap;
    int call = MADI_NUM_TO_INDEX(MADI_ARG(0));
    madi_list_t *result = madi_list_new(vm);
    struct madi_look **found = NULL;
    size_t count = 0, space = 0;

    for (int i = 0; all->looks != NULL && i < MADI_LOOK_LISTS; i++) {
        for (struct madi_look *look = all->looks[i]; look != NULL; look = look->next) {
            struct madi_overlap_call *c = &all->calls[look->call];

            if (look->waits == c->waits || (call == 0 ? c->told == c->waits : look->call != call))
                continue;

            if (count == space) {
                space = space * 2 + 64;
                found = mem_resize(found, sizeof(struct madi_look *) * space);
            }

            found[count++] = look;
        }
    }

    // Where they are depends on the addresses of the objects
    if (count > 1)
        qsort(found, count, sizeof(struct madi_look *), compare_looks);

    for (size_t i = 0; i < count; i++)
        vec_ptr_push(MADI_SEQ_DATA(result), MADI_OBJ(describe(vm, found[i])));

    for (size_t i = 0; call == 0 && i < count; i++)
        all->calls[found[i]->call].told = all->calls[found[i]->call].waits;

    if (found != NULL)
        mem_free(found);

    MADI_RETURN(result);
}

// How many calls were started by now. Each has a number, which starts at 1
static void started_overlaps_vm(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(madi_num_new_from_int(MADI_VM, MADI_VM->overlap.call_count));
}

// Data that was found so far. The marks are the ones of the garbage collector, which doesn't run in between
static struct {
    madi_obj_t **items;
    size_t length, capacity;
} found;

static void visit(madi_obj_t *v) {
    if (v == NULL || MADI_IS_DIRECT(v) || v->o.mark.is_marked || MADI_OBJ_IS_INSTR(v) || MADI_OBJ_IS_FUNC(v) ||
        MADI_OBJ_IS_TASK(v) || v->o.view == MADI_VIEW(MADI_VM_OF(v)->t_view))
        return;

    // Only the ones that it starts from, since functions lead to all others
    if (MADI_OBJ_IS_SCOPE(v) && found.length > 0)
        return;

    if (found.length == found.capacity) {
        found.capacity = found.capacity * 2 + 1024;
        found.items = mem_resize(found.items, sizeof(madi_obj_t *) * found.capacity);
    }

    v->o.mark.is_marked = true;
    found.items[found.length++] = v;
}

// Whether the variables of a scope lead to an object, through lists, maps and fields. What only
// one call knows can't be changed by others
static void leads_to_vm_obj_obj(madi_obj_t *self, madi_scope_t *local) {
    madi_vm_t *vm = MADI_VM;
    madi_obj_t *to = MADI_ARG(1);

    found.length = 0;
    visit(MADI_ARG(0));

    for (size_t i = 0; i < found.length && !to->o.mark.is_marked; i++) {
        madi_obj_t *v = found.items[i];

        if (v->o.slots != NULL) {
            MADI_SLOTS_EACH(v->o.slots, name, slot, {
                if (MADI_SLOT_GET_TYPE(slot) != MADI_SLOT_TYPE_CFIELD)
                    visit(slot->value.obj);
            });
        }

        if (!MADI_OBJ_IS_SCOPE(v) && v->o.view->mark_func != NULL)
            v->o.view->mark_func(v, visit);
    }

    bool does = to->o.mark.is_marked;

    for (size_t i = 0; i < found.length; i++)
        found.items[i]->o.mark.is_marked = false;

    MADI_RETURN(does ? vm->t_true : vm->t_false);
}

void madi_overlap_lib_init(madi_vm_t *vm) {
    madi_obj_set_cfunc_madi(vm->t_vm, "overlaps", overlaps_vm_list, vm->t_list, NULL);
    madi_obj_set_cfunc_madi(vm->t_vm, "look at overlaps", look_at_overlaps_vm_bool, vm->t_bool, NULL);
    madi_obj_set_cfunc_madi(vm->t_vm, "found overlaps", found_overlaps_vm, NULL);
    madi_obj_set_cfunc_madi(vm->t_vm, "waiting overlaps", waiting_overlaps_vm_num, vm->t_num, NULL);
    madi_obj_set_cfunc_madi(vm->t_vm, "leads to", leads_to_vm_obj_obj, vm->t_obj, vm->t_obj, NULL);
    madi_obj_set_cfunc_madi(vm->t_vm, "started overlaps", started_overlaps_vm, NULL);
}
