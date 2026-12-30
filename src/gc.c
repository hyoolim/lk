#include "lib.h"
#include "task.h"
#define PREFETCH_DISTANCE 6

// ext map - types
void lk_gc_type_init(lk_vm_t *vm) {
    lk_gc_t *gc = LK_GC(lk_obj_alloc_type(vm->t_obj, sizeof(lk_gc_t)));

    // Everything after these two is added when it's made
    vm->gc = gc;
    gc->max_newvalues = LK_GC_MIN_NEWVALUES;
    lk_gc_add(gc, vm->t_obj);
    lk_gc_add(gc, LK_OBJ(gc));
}

// update
static void add(struct lk_gc_list *self, lk_obj_t *v) {
    if (self->length == self->capacity) {
        self->capacity = self->capacity > 0 ? self->capacity * 2 : 1024;

        // Not using mem_resize, so that byte_count only has what the program uses
        self->items = realloc(self->items, sizeof(lk_obj_t *) * self->capacity);

        if (self->items == NULL)
            ERR("Unable to allocate mem!");
    }

    self->items[self->length++] = v;
}

static void clear(struct lk_gc_list *self) {
    free(self->items);
    *self = (struct lk_gc_list){0};
}

// Objects are all over the memory, and waiting for them is most of the work
static void prefetch(struct lk_gc_list *self, size_t at) {
    if (at + PREFETCH_DISTANCE < self->length)
        __builtin_prefetch(self->items[at + PREFETCH_DISTANCE]);
}

void lk_gc_add(lk_gc_t *self, lk_obj_t *v) {
    self->newvalues++;
    add(&self->values, v);
}

void lk_gc_add_view(lk_gc_t *self, lk_view_t *view) {
    add(&self->views, LK_OBJ(view));
}

lk_obj_t *lk_obj_add_ref(lk_obj_t *self, lk_obj_t *v) {
    (void)self;
    v->o.mark.isref = 1;
    return v;
}

void lk_gc_pause(lk_gc_t *self) {
    self->isrunning = 0;
}

void lk_gc_resume(lk_gc_t *self) {
    self->isrunning = 1;
}

static void mark(lk_obj_t *self) {
    if (self == NULL || self->o.mark.is_marked)
        return;

    self->o.mark.is_marked = true;
    add(&LK_VM(self)->gc->pending, self);
}

static void mark_inside(lk_obj_t *self) {
    mark(LK_OBJ(self->o.view));

    if (self->o.slots != NULL) {
        lk_layout_t *layout = self->o.slots->layout;

        LK_SLOTS_EACH(self->o.slots, name, slot, {
            // The others are in mark_all
            if (layout->is_own)
                mark(name);

            mark(slot->check);

            if (LK_SLOT_GETTYPE(slot) == LK_SLOTTYPE_CFIELDLKOBJ)
                mark(lk_obj_get_value_from_slot(self, slot));
            else if (!IS_DIRECT(slot->value.lkobj))
                mark(slot->value.lkobj);
        });
    }

    if (self->o.view->mark_func != NULL)
        self->o.view->mark_func(self, mark);
}

static void mark_all(lk_gc_t *self) {
    lk_vm_t *vm = LK_VM(self);

    // Scopes that the next calls would use again go away with the rest
    vm->spare = vm->currscope->child = NULL;

    // Each has one name more than the layout that it's made from
    for (lk_layout_t *layout = vm->layouts; layout != NULL; layout = layout->next)
        mark(layout->names[layout->count - 1].name);

    mark(vm->t_obj);
    mark(vm->t_hold);
    mark(LK_OBJ(self));
    mark(LK_OBJ(vm->global));
    mark(LK_OBJ(vm->currscope));
    mark(LK_OBJ(vm->currinstr));
    lk_task_mark_all(vm, mark);
    lk_vm_mark_exec(vm, mark);

    for (struct lk_rsrcchain *rsrc = vm->rsrc; rsrc != NULL; rsrc = rsrc->prev)
        mark(LK_OBJ(rsrc->rsrc));

    // A list, since a chain of objects can be longer than the stack is deep. In the order that they were found,
    // which is close to the order that they were made in, and faster than the other way around
    for (size_t i = 0; i < self->pending.length; i++) {
        prefetch(&self->pending, i);
        mark_inside(self->pending.items[i]);
    }

    clear(&self->pending);
}

static void free_unmarked(struct lk_gc_list *self) {
    size_t length = 0;

    for (size_t i = 0; i < self->length; i++) {
        lk_obj_t *v = self->items[i];

        prefetch(self, i);

        if (v->o.mark.is_marked) {
            v->o.mark.is_marked = false;
            self->items[length++] = v;

        } else {
            lk_obj_just_free(v);
        }
    }

    self->length = length;
}

// Marks everything that's still in use and frees the rest, all in one go. The program can't change anything
// in between, so nothing else has to tell when it does
void lk_gc_collect(lk_gc_t *self) {
    mark_all(self);
    lk_task_forget_unmarked(LK_VM(self));

    // Freeing an object reads its view, so views go last
    free_unmarked(&self->values);
    free_unmarked(&self->views);

    // It takes as long as there are objects in use, so waiting for as many new ones keeps the cost of each steady
    self->max_newvalues = self->values.length > LK_GC_MIN_NEWVALUES ? self->values.length : LK_GC_MIN_NEWVALUES;
}

void lk_gc_free_all(lk_gc_t *self) {
    lk_vm_t *vm = LK_VM(self);

    // Freeing self takes its lists with it
    struct lk_gc_list values = self->values, views = self->views;

    // Nothing is marked
    free_unmarked(&values);
    free_unmarked(&views);
    clear(&values);
    clear(&views);

    // All views share this one
    lk_obj_just_free(vm->t_view);
}

#ifdef LK_GC_STRESS
static int get_setting(const char *name) {
    const char *value = getenv(name);
    return value != NULL ? atoi(value) : 0;
}

// Collects at bad moments, to find what isn't kept alive. LK_GC_FULL=n does it every n instructions
void lk_gc_stress(lk_gc_t *self) {
    static int full = -1, count = 0;

    if (full == -1)
        full = get_setting("LK_GC_FULL");

    if (full > 0 && ++count >= full) {
        count = 0;
        lk_gc_ask(self);
    }
}
#endif

// Cleans up before the next instruction, since C code can still be using what's not marked
void lk_gc_ask(lk_gc_t *self) {
    self->newvalues = self->max_newvalues + 1;
}

// info
size_t lk_gc_count(lk_gc_t *self) {
    return self->values.length + self->views.length;
}

static lk_num_t *object_count_gc(lk_gc_t *self) {
    return lk_num_new_from_int(VM, (int64_t)lk_gc_count(self));
}

static lk_num_t *byte_count_gc(lk_gc_t *self) {
    return lk_num_new_from_int(VM, (int64_t)mem_alloc_used());
}

// bind all c funcs to madi equiv
void lk_gc_lib_init(lk_vm_t *vm) {
    lk_obj_t *gc = LK_OBJ(vm->gc);
    lk_global_set("GarbageCollector", gc);

    // update
    lk_obj_set_cfunc_cvoid(gc, "pause!", lk_gc_pause, NULL);
    lk_obj_set_cfunc_cvoid(gc, "resume!", lk_gc_resume, NULL);
    lk_obj_set_cfunc_cvoid(gc, "collect!", lk_gc_ask, NULL);

    // info
    lk_obj_set_cfunc_creturn(gc, "object_count", object_count_gc, NULL);
    lk_obj_set_cfunc_creturn(gc, "byte_count", byte_count_gc, NULL);
}
