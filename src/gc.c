#include "lib.h"
#include "task.h"
#define PREFETCH_DISTANCE 6

// ext map - types
void madi_gc_type_init(madi_vm_t *vm) {
    madi_gc_t *gc = MADI_GC(madi_obj_alloc_type(vm->t_obj, sizeof(madi_gc_t)));

    // Everything after these two is added when it's made
    vm->gc = gc;
    gc->max_new_values = MADI_GC_MIN_NEW_VALUES;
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

static void mark(madi_obj_t *self) {
    if (self == NULL || self->o.mark.is_marked)
        return;

    self->o.mark.is_marked = true;
    add(&MADI_VM_OF(self)->gc->pending, self);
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

static void mark_all(madi_gc_t *self) {
    madi_vm_t *vm = MADI_VM_OF(self);

    // Scopes that the next calls would use again go away with the rest
    vm->spare = vm->current_scope->child = NULL;

    // Each has one name more than the layout that it's made from
    for (madi_layout_t *layout = vm->layouts; layout != NULL; layout = layout->next)
        mark(layout->names[layout->count - 1].name);

    mark(vm->t_obj);
    mark(vm->t_hold);
    mark(vm->t_open);
    mark(vm->t_snapshot);
    mark(vm->t_process);
    mark(vm->t_server);
    mark(MADI_OBJ(vm->watch.rsrc));
    mark(MADI_OBJ(vm->watch.events));
    mark(MADI_OBJ(vm->watch.often));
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

    // A list, since a chain of objects can be longer than the stack is deep. In the order that they were found,
    // which is close to the order that they were made in, and faster than the other way around
    for (size_t i = 0; i < self->pending.length; i++) {
        prefetch(&self->pending, i);
        mark_inside(self->pending.items[i]);
    }

    clear(&self->pending);
}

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
    mark_all(self);
    madi_task_forget_unmarked(MADI_VM_OF(self));

    // Freeing an object reads its view, so views go last
    free_unmarked(&self->values);
    free_unmarked(&self->views);

    // It takes as long as there are objects in use, so waiting for as many new ones keeps the cost of each steady
    self->max_new_values = self->values.length > MADI_GC_MIN_NEW_VALUES ? self->values.length : MADI_GC_MIN_NEW_VALUES;
}

void madi_gc_free_all(madi_gc_t *self) {
    madi_vm_t *vm = MADI_VM_OF(self);

    // Freeing self takes its lists with it
    struct madi_gc_list values = self->values, views = self->views;

    // Nothing is marked
    free_unmarked(&values);
    free_unmarked(&views);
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

// Returns how many were made since the last time
size_t madi_gc_take_made(madi_gc_t *self) {
    size_t made = self->new_values - self->pretended_values;

    self->new_values = self->pretended_values = 0;
    return made;
}

// info
size_t madi_gc_count(madi_gc_t *self) {
    return self->values.length + self->views.length;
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
    madi_obj_set_cfunc_cvoid(gc, "collect!", madi_gc_ask, NULL);

    // info
    madi_obj_set_cfunc_creturn(gc, "object_count", object_count_gc, NULL);
    madi_obj_set_cfunc_creturn(gc, "byte_count", byte_count_gc, NULL);
}
