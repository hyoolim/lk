#include "lib.h"
#include "task.h"
#define PREFETCH_DISTANCE 6

// Once everything is marked, what isn't goes away. Most of what's alive in a big program is its own code, which stays
// until the end and never changes, so looking at it every time would be most of the work. Code, texts and numbers that
// are alive when all of it was marked are settled: later collections neither look inside of it nor free it. Only some
// of it leads to anything else, such as the steps of a function to its types, and that's in changed. From time to time,
// everything is looked at again, also to free code that nothing uses anymore

// ext map - types
void madi_gc_type_init(madi_vm_t *vm) {
    madi_gc_t *gc = MADI_GC(madi_obj_alloc_type(vm->t_obj, sizeof(madi_gc_t)));

    // Everything after these two is added when it's made
    vm->gc = gc;
    gc->max_new_values = MADI_GC_MIN_NEW_VALUES;
    gc->is_full = true;
    madi_gc_add(gc, vm->t_obj);
    madi_gc_add(gc, MADI_OBJ(gc));
}

// update
static void add(struct madi_gc_list *self, madi_obj_t *v) {
    if (self->length == self->capacity) {
        self->capacity = self->capacity > 0 ? self->capacity * 2 : 1024;

        // Not using mem_resize, so that byte_count only has what the program uses
        self->items = realloc(self->items, sizeof(madi_obj_t *) * self->capacity);

        if (self->items == NULL)
            ERR("Unable to allocate mem!");
    }

    self->items[self->length++] = v;
}

static void clear(struct madi_gc_list *self) {
    free(self->items);
    *self = (struct madi_gc_list){0};
}

// Objects are all over the memory, and waiting for them is most of the work
static void prefetch(struct madi_gc_list *self, size_t at) {
    if (at + PREFETCH_DISTANCE < self->length)
        __builtin_prefetch(self->items[at + PREFETCH_DISTANCE]);
}

void madi_gc_add(madi_gc_t *self, madi_obj_t *v) {
    self->new_values++;
    add(&self->values, v);
}

void madi_gc_add_view(madi_gc_t *self, madi_view_t *view) {
    add(&self->views, MADI_OBJ(view));
}

madi_obj_t *madi_obj_add_ref(madi_obj_t *self, madi_obj_t *v) {
    (void)self;
    v->o.mark.isref = 1;
    return v;
}

void madi_gc_pause(madi_gc_t *self) {
    self->is_running = 0;
}

void madi_gc_resume(madi_gc_t *self) {
    self->is_running = 1;
}

static _Thread_local struct madi_gc_list *to_look;

// Only looks at it later, since it has to come from the memory first
static void mark(madi_obj_t *self) {
    if (self != NULL)
        add(to_look, self);
}

static void mark_inside(madi_obj_t *self) {
    mark(MADI_OBJ(self->o.view));

    if (self->o.slots != NULL) {
        madi_layout_t *layout = self->o.slots->layout;

        MADI_SLOTS_EACH(self->o.slots, name, slot, {
            // The others are in mark_all
            if (layout->is_own)
                mark(name);

            mark(slot->check);

            if (MADI_SLOT_GET_TYPE(slot) == MADI_SLOT_TYPE_CFIELD)
                mark(madi_obj_get_value_from_slot(self, slot));
            else if (!MADI_IS_DIRECT(slot->value.obj))
                mark(slot->value.obj);
        });
    }

    if (self->o.view->mark_func != NULL)
        self->o.view->mark_func(self, mark);
}

// Until nothing is left in pending. Those on their way from the memory wait in a ring
static void mark_pending(madi_gc_t *self) {
    enum { WAITING = 16, CACHE_LINE = 64 };
    madi_obj_t *ring[WAITING] = {0};

    // The last one in the ring can add some too
    for (unsigned at = 0, empty = 0; empty < WAITING || self->pending.length > 0; at = (at + 1) % WAITING) {
        madi_obj_t *v = ring[at];

        ring[at] = NULL;
        empty++;

        if (self->pending.length > 0) {
            ring[at] = self->pending.items[--self->pending.length];
            __builtin_prefetch(ring[at]);
            __builtin_prefetch((char *)ring[at] + CACHE_LINE);
            empty = 0;
        }

        if (v != NULL && !v->o.mark.is_marked && v->o.mark.settled == 0) {
            v->o.mark.is_marked = true;
            mark_inside(v);
        }
    }
}

static void mark_all(madi_gc_t *self) {
    madi_vm_t *vm = MADI_VM_OF(self);

    to_look = &self->pending;

    // Scopes that the next calls would use again go away with the rest
    vm->spare = vm->current_scope->child = NULL;

    // Each has one name more than the layout that it's made from
    for (madi_layout_t *layout = vm->layouts; layout != self->last_layout; layout = layout->next)
        mark(layout->names[layout->count - 1].name);

    for (size_t i = 0; i < self->names.length; i++)
        mark(self->names.items[i]);

    for (int i = 0; i < MADI_VM_LETTERS; i++)
        mark(vm->letters[i]);

    mark(vm->t_obj);
    mark(vm->t_hold);
    mark(vm->t_open);
    mark(vm->t_snapshot);
    mark(vm->t_process);
    mark(vm->t_server);
    mark(MADI_OBJ(vm->watch.rsrc));
    mark(MADI_OBJ(vm->watch.events));
    mark(MADI_OBJ(vm->watch.often));
    madi_overlap_mark(vm, mark);
    mark(vm->t_start);
    mark(MADI_OBJ(self));
    mark(MADI_OBJ(vm->global));
    mark(MADI_OBJ(vm->current_scope));
    mark(MADI_OBJ(vm->current_instr));
    madi_task_mark_all(vm, mark);
    madi_vm_mark_exec(vm, mark);
    madi_mark_notes(vm, mark);

    for (struct madi_rsrc_chain *rsrc = vm->rsrc; rsrc != NULL; rsrc = rsrc->prev)
        mark(MADI_OBJ(rsrc->rsrc));

    for (size_t i = 0; i < self->changed.length; i++)
        mark_inside(self->changed.items[i]);

    // A list, since a chain of objects can be longer than the stack is deep
    mark_pending(self);
    clear(&self->pending);
}

// Code, and plain values, which lead to nothing else. For a function, that's the one in the code, which the others are
// copies of. Long texts aren't worth keeping for longer than they're needed
static bool can_settle(madi_obj_t *v) {
    enum { LONG = 1000 };
    madi_vm_t *vm = MADI_VM_OF(v);
    madi_view_t *view = v->o.view;

    if (v->o.slots != NULL || view->type == v)
        return false;

    if (view == vm->t_str->o.view)
        return VEC_COUNT(MADI_SEQ_DATA(v)) < LONG;

    return (view->kinds & MADI_VIEW_KIND_INSTR) != 0 ||
           ((view->kinds & MADI_VIEW_KIND_LFUNC) != 0 && MADI_LFUNC(v)->scope == NULL) || view == vm->t_int->o.view ||
           view == vm->t_float->o.view || view == vm->t_char->o.view;
}

static _Thread_local bool is_leading_out;

static void find_way_out(madi_obj_t *v) {
    if (v != NULL && v->o.mark.settled == 0)
        is_leading_out = true;
}

void madi_gc_note_settled(madi_obj_t *self) {
    self->o.mark.settled = 2;
    add(&MADI_VM->gc->changed, self);
}

// Once only what's alive is left
static void settle_all(madi_gc_t *self) {
    size_t length = 0;

    for (size_t i = 0; i < self->values.length; i++) {
        madi_obj_t *v = self->values.items[i];

        prefetch(&self->values, i);

        if (can_settle(v)) {
            v->o.mark.settled = 1;
            add(&self->settled, v);

        } else {
            self->values.items[length++] = v;
        }
    }

    self->values.length = length;

    for (size_t i = 0; i < self->settled.length; i++) {
        madi_obj_t *v = self->settled.items[i];

        prefetch(&self->settled, i);
        is_leading_out = false;

        if (v->o.view->mark_func != NULL)
            v->o.view->mark_func(v, find_way_out);

        if (is_leading_out || (MADI_OBJ_IS_INSTR(v) && (madi_unit_has_makers(MADI_INSTR(v)->unit) ||
                                                        madi_unit_has_makers(MADI_INSTR(v)->unit_real))))
            madi_gc_note_settled(v);
    }

    // The newest come first, and none of them goes away
    self->last_layout = MADI_VM->layouts;

    for (madi_layout_t *layout = self->last_layout; layout != NULL; layout = layout->next) {
        madi_obj_t *name = layout->names[layout->count - 1].name;

        if (name->o.mark.settled != 1)
            add(&self->names, name);
    }
}

static void unsettle_all(madi_gc_t *self) {
    for (size_t i = 0; i < self->settled.length; i++) {
        prefetch(&self->settled, i);
        self->settled.items[i]->o.mark.settled = 0;
        add(&self->values, self->settled.items[i]);
    }

    self->settled.length = self->changed.length = self->names.length = 0;
    self->last_layout = NULL;
}

#ifdef MADI_GC_STRESS
// Something settled that leads to other objects without being in changed would lose them
static void check_settled(madi_gc_t *self) {
    for (size_t i = 0; i < self->settled.length; i++) {
        madi_obj_t *v = self->settled.items[i];

        is_leading_out = v->o.slots != NULL || MADI_OBJ_OWNS_VIEW(v);

        if (v->o.view->mark_func != NULL)
            v->o.view->mark_func(v, find_way_out);

        if (is_leading_out && v->o.mark.settled != 2)
            BUG("code changed, and the garbage collector doesn't know");
    }
}
#endif

static void free_unmarked(struct madi_gc_list *self) {
    size_t length = 0;

    for (size_t i = 0; i < self->length; i++) {
        madi_obj_t *v = self->items[i];

        prefetch(self, i);

        if (v->o.mark.is_marked) {
            v->o.mark.is_marked = false;
            self->items[length++] = v;

        } else {
            madi_obj_just_free(v);
        }
    }

    self->length = length;
}

// Marks everything that's still in use and frees the rest, all in one go. The program can't change anything
// in between, so nothing else has to tell when it does
void madi_gc_collect(madi_gc_t *self) {
    bool is_full = self->is_full;

    self->made += self->new_values - self->pretended_values;

#ifdef MADI_GC_STRESS
    check_settled(self);
#endif

    if (is_full)
        unsettle_all(self);

    mark_all(self);
    madi_task_forget_unmarked(MADI_VM_OF(self));

    // Freeing an object reads its view, so views go last
    free_unmarked(&self->values);
    free_unmarked(&self->views);

    // While there's more and more, as when a program is read, nothing is known to stay
    bool is_growing = is_full && self->values.length > self->last_count + self->last_count / 4;

    if (is_full) {
        self->last_count = self->values.length;
        self->made = 0;

        if (!is_growing)
            settle_all(self);
    }

    size_t alive = self->values.length + self->changed.length;

    // Either more code was read since then, or there's just more to do anyway
    if (is_full)
        self->enough_values = alive + alive / 2 + MADI_GC_MIN_NEW_VALUES;

    self->is_full = is_growing || alive > self->enough_values || self->made > (alive + self->settled.length) * 8;

    // Settled code counts too, although it isn't looked at. It takes much of the memory that an object in there does,
    // so waiting for as many new ones at most doubles what's used, and the more code there is, the less often it's
    // needed
    size_t count = alive + self->settled.length;

    self->max_new_values = count > MADI_GC_MIN_NEW_VALUES ? count : MADI_GC_MIN_NEW_VALUES;
}

void madi_gc_free_all(madi_gc_t *self) {
    madi_vm_t *vm = MADI_VM_OF(self);

    // Freeing self takes its lists with it
    struct madi_gc_list values = self->values, views = self->views;

    struct madi_gc_list settled = self->settled, changed = self->changed, names = self->names;

    // Nothing is marked
    free_unmarked(&values);
    free_unmarked(&settled);
    free_unmarked(&views);
    clear(&settled);
    clear(&changed);
    clear(&names);
    clear(&values);
    clear(&views);

    // All views share this one
    madi_obj_just_free(vm->t_view);
}

#ifdef MADI_GC_STRESS
static int get_setting(const char *name) {
    const char *value = getenv(name);
    return value != NULL ? atoi(value) : 0;
}

// Collects at bad moments, to find what isn't kept alive. MADI_GC_FULL=n does it every n instructions
void madi_gc_stress(madi_gc_t *self) {
    static _Thread_local int full = -1, count = 0;

    if (full == -1)
        full = get_setting("MADI_GC_FULL");

    if (full > 0 && ++count >= full) {
        count = 0;
        madi_gc_ask(self);
    }
}
#endif

// Cleans up before the next instruction, since C code can still be using what's not marked
void madi_gc_ask(madi_gc_t *self) {
    size_t enough = self->max_new_values + 1;

    if (self->new_values < enough) {
        self->pretended_values += enough - self->new_values;
        self->new_values = enough;
    }
}

static void collect_gc(madi_gc_t *self) {
    self->is_full = true;
    madi_gc_ask(self);
}

// Returns how many were made since the last time
size_t madi_gc_take_made(madi_gc_t *self) {
    size_t made = self->new_values - self->pretended_values;

    self->new_values = self->pretended_values = 0;
    return made;
}

// info
size_t madi_gc_count(madi_gc_t *self) {
    return self->values.length + self->settled.length + self->views.length;
}

static madi_num_t *object_count_gc(madi_gc_t *self) {
    return madi_num_new_from_int(MADI_VM, (int64_t)madi_gc_count(self));
}

static madi_num_t *byte_count_gc(madi_gc_t *self) {
    return madi_num_new_from_int(MADI_VM, (int64_t)mem_alloc_used());
}

// bind all c funcs to madi equiv
void madi_gc_lib_init(madi_vm_t *vm) {
    madi_obj_t *gc = MADI_OBJ(vm->gc);
    madi_global_set("GarbageCollector", gc);

    // update
    madi_obj_set_cfunc_cvoid(gc, "pause!", madi_gc_pause, NULL);
    madi_obj_set_cfunc_cvoid(gc, "resume!", madi_gc_resume, NULL);
    madi_obj_set_cfunc_cvoid(gc, "collect!", collect_gc, NULL);

    // info
    madi_obj_set_cfunc_creturn(gc, "object_count", object_count_gc, NULL);
    madi_obj_set_cfunc_creturn(gc, "byte_count", byte_count_gc, NULL);
}
