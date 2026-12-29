#include "lib.h"

// ext map - types
void lk_gc_type_init(lk_vm_t *vm) {
    vm->gc = LK_GC(lk_obj_alloc_type(vm->t_obj, sizeof(lk_gc_t)));
    vm->gc->max_newvalues = LK_GC_MIN_NEWVALUES;
    vm->gc->unused = mem_alloc(sizeof(struct lk_objgroup));
    vm->gc->pending = mem_alloc(sizeof(struct lk_objgroup));
    vm->gc->used = mem_alloc(sizeof(struct lk_objgroup));
    vm->gc->permanent = mem_alloc(sizeof(struct lk_objgroup));
}

// update
static void free_non_views(struct lk_objgroup *self) {
    lk_obj_t *c = self->first, *n;

    for (; c != NULL; c = n) {
        n = c->o.mark.next;

        if (!LK_OBJ_ISVIEW(c)) {
            lk_objgroup_remove(c);
            lk_obj_just_free(c);
        }
    }
}

static void free_views(struct lk_objgroup *self) {
    lk_obj_t *c = self->first, *n;

    for (; c != NULL; c = n) {
        n = c->o.mark.next;
        lk_obj_just_free(c);
    }
    self->first = self->last = NULL;
}

// Freeing an object reads its view, so views must go last
void lk_gc_free_objgroup(struct lk_objgroup *self) {
    free_non_views(self);
    free_views(self);
}

void lk_gc_free_all(lk_gc_t *self) {
    lk_vm_t *vm = LK_VM(self);
    struct lk_objgroup *groups[] = {self->unused, self->pending, self->used, self->permanent};
    int c = sizeof(groups) / sizeof(groups[0]);

    // These two start outside of any group and join one only if marked
    lk_objgroup_remove(vm->t_obj);
    lk_objgroup_remove(LK_OBJ(self));

    for (int i = 0; i < c; i++)
        free_non_views(groups[i]);

    lk_obj_just_free(vm->t_obj);
    lk_obj_just_free(LK_OBJ(self));

    // The view shared by all views, itself included, must outlive the rest
    lk_objgroup_remove(vm->t_view);

    for (int i = 0; i < c; i++) {
        free_views(groups[i]);
        mem_free(groups[i]);
    }
    lk_obj_just_free(vm->t_view);
}

void lk_objgroup_remove(lk_obj_t *v) {
    struct lk_objgroup *from = v->o.mark.objgroup;
    lk_obj_t *p = v->o.mark.prev, *n = v->o.mark.next;

    if (p != NULL)
        p->o.mark.next = n;
    if (n != NULL)
        n->o.mark.prev = p;

    if (from != NULL) {
        if (from->first == v)
            from->first = n;
        if (from->last == v)
            from->last = p;
    }
}

void lk_objgroup_insert(struct lk_objgroup *self, lk_obj_t *v) {
    v->o.mark.prev = self->last;
    v->o.mark.next = NULL;
    v->o.mark.objgroup = self;

    if (self->first == NULL)
        self->first = v;
    else
        (self->last->o.mark.next = v)->o.mark.prev = self->last;
    self->last = v;
}

void lk_gc_mark_obj_pending(lk_obj_t *self) {
    lk_gc_t *gc = LK_VM(self)->gc;

    if (LK_GC_ISMARKUNUSED(gc, self)) {
        lk_objgroup_remove(self);
        lk_objgroup_insert(gc->pending, self);
    }
}

static void gc_markpendingifunused(lk_obj_t *v) {
    if (v != NULL)
        lk_gc_mark_obj_pending(v);
}

void lk_gc_mark_obj_used(lk_obj_t *self) {
    lk_gc_t *gc = LK_VM(self)->gc;

    if (LK_GC_ISMARKPENDING(gc, self)) {
        lk_objgroup_remove(self);
        lk_objgroup_insert(gc->used, self);
        gc->used_count++;

        if (LK_OBJ_HASPARENTS(self)) {
            VEC_EACH_PTR(LK_OBJ_PARENTS(self), i, v, lk_gc_mark_obj_pending(LK_OBJ(v)););

        } else {
            if (self->o.view->parent != NULL)
                lk_gc_mark_obj_pending(self->o.view->parent);
        }

        lk_gc_mark_obj_pending(LK_OBJ(self->o.view));

        if (self->o.slots != NULL) {
            struct lk_slot *slot;
            HT_EACH(self->o.slots, item, lk_gc_mark_obj_pending(LK_OBJ(item->key));
                    slot = LK_SLOT(HT_ITEM_VALUEPTR(item));
                    lk_gc_mark_obj_pending(slot->check);
                    lk_gc_mark_obj_pending(lk_obj_get_value_from_slot(self, slot)););
        }

        if (self->o.view->mark_func != NULL) {
            self->o.view->mark_func(self, gc_markpendingifunused);
        }
    }
}

lk_obj_t *lk_obj_add_ref(lk_obj_t *self, lk_obj_t *v) {
    lk_gc_t *gc = LK_VM(self)->gc;

    if (LK_GC_ISMARKUSED(gc, self))
        lk_gc_mark_obj_pending(v);
    v->o.mark.isref = 1;
    return v;
}

void lk_gc_pause(lk_gc_t *self) {
    self->isrunning = 0;
}

void lk_gc_resume(lk_gc_t *self) {
    self->isrunning = 1;
}

void lk_gc_mark(lk_gc_t *self) {
    if (self->isrunning) {
        /*
        printf("marking! - unused: %i, pending: %i, used: %i\n",
        lk_objgroup_size(self->unused),
        lk_objgroup_size(self->pending),
        lk_objgroup_size(self->used));
         */
        for (int i = 0; i < 30000 || self->is_asked; i++) {
            if (self->pending->first == NULL) {
                lk_gc_sweep(self);
                self->is_asked = false;
                break;
            }
            lk_gc_mark_obj_used(self->pending->first);
        }
    }
}

void lk_gc_sweep(lk_gc_t *self) {
    if (self->isrunning) {
        lk_vm_t *vm = LK_VM(self);
        struct lk_objgroup *unused = self->unused;
        struct lk_rsrcchain *rsrc = vm->rsrc;
        /*
        printf("sweeping! - unused: %i, used: %i\n",
        lk_objgroup_size(self->unused),
        lk_objgroup_size(self->used));
         */
        lk_gc_mark_obj_pending(LK_OBJ(vm->currscope));

        for (; rsrc != NULL; rsrc = rsrc->prev) {
            lk_gc_mark_obj_pending(LK_OBJ(rsrc->rsrc));
        }

        while (self->pending->first != NULL) {
            lk_gc_mark_obj_used(self->pending->first);
        }

        lk_gc_free_objgroup(unused);
        self->unused = self->used;
        self->used = unused;

        // Marking visits everything alive, so wait for as many new values to keep the cost of each one steady
        int alive = self->used_count;
        self->used_count = 0;
        self->max_newvalues = alive > LK_GC_MIN_NEWVALUES ? alive : LK_GC_MIN_NEWVALUES;
    }
}

#ifdef LK_GC_STRESS
static int get_setting(const char *name) {
    const char *value = getenv(name);
    return value != NULL ? atoi(value) : 0;
}

// Collects at bad moments, to find what isn't kept alive. LK_GC_FULL=n collects everything every n instructions.
// LK_GC_STEP=n marks n objects before every instruction, so that the program changes them in the middle of it
void lk_gc_stress(lk_gc_t *self) {
    static int full = -1, step = 0, count = 0;

    if (full == -1) {
        full = get_setting("LK_GC_FULL");
        step = get_setting("LK_GC_STEP");
    }

    if (!self->isrunning)
        return;

    if (full > 0 && ++count >= full) {
        count = 0;
        self->is_asked = true;
        lk_gc_mark(self);
        self->newvalues = 0;
    }

    if (step > 0 && self->pending->first == NULL && self->used->first == NULL)
        lk_gc_mark_obj_pending(LK_OBJ(LK_VM(self)->currscope));

    for (int i = 0; i < step; i++) {
        if (self->pending->first == NULL) {
            lk_gc_sweep(self);
            self->newvalues = 0;
            break;
        }

        lk_gc_mark_obj_used(self->pending->first);
    }
}
#endif

// Cleans up before the next instruction, since C code can still be using what's not marked
static void collect_gc(lk_gc_t *self) {
    self->newvalues = self->max_newvalues + 1;
    self->is_asked = self->isrunning;
}

// info
static lk_num_t *object_count_gc(lk_gc_t *self) {
    return lk_num_new_from_int(
        VM, lk_objgroup_size(self->unused) + lk_objgroup_size(self->pending) + lk_objgroup_size(self->used));
}

static lk_num_t *byte_count_gc(lk_gc_t *self) {
    return lk_num_new_from_int(VM, (int64_t)mem_alloc_used());
}

int lk_objgroup_size(struct lk_objgroup *self) {
    int c = 0;

    for (lk_obj_t *i = self->first; i != NULL; i = i->o.mark.next)
        c++;
    return c;
}

// bind all c funcs to lk equiv
void lk_gc_lib_init(lk_vm_t *vm) {
    lk_obj_t *gc = LK_OBJ(vm->gc);
    lk_global_set("GarbageCollector", gc);

    // update
    lk_obj_set_cfunc_cvoid(gc, "pause!", lk_gc_pause, NULL);
    lk_obj_set_cfunc_cvoid(gc, "resume!", lk_gc_resume, NULL);
    lk_obj_set_cfunc_cvoid(gc, "collect!", collect_gc, NULL);

    // info
    lk_obj_set_cfunc_creturn(gc, "object_count", object_count_gc, NULL);
    lk_obj_set_cfunc_creturn(gc, "byte_count", byte_count_gc, NULL);
}
