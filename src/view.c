#include "lib.h"

static MADI_OBJ_DEF_MARK_FUNC(mark_view) {
    madi_view_t *tag = MADI_VIEW(self);

    if ((ptrdiff_t)(tag->parent) & 1) {
        vec_t *parents = (vec_t *)((ptrdiff_t)(tag->parent) & ~1);
        VEC_EACH_PTR(parents, i, v, mark(v));
    } else if (tag->parent != NULL) {
        mark(tag->parent);
    }

    if (tag->ancestors != NULL)
        VEC_EACH_PTR(tag->ancestors, i, v, mark(v));

    if (tag->type != NULL)
        mark(tag->type);
}

static void free_view(madi_obj_t *self) {
    madi_view_t *tag = MADI_VIEW(self);

    if ((ptrdiff_t)(tag->parent) & 1)
        vec_free((vec_t *)((ptrdiff_t)(tag->parent) & ~1));
    if (tag->ancestors != NULL)
        vec_free(tag->ancestors);
}

static void retrofit_view(madi_vm_t *vm, madi_view_t *tag) {
    tag->o.vm = vm;
    tag->o.view = MADI_VIEW(vm->t_view);
    madi_gc_add_view(vm->gc, tag);
}

void madi_view_type_init(madi_vm_t *vm) {
    madi_view_t *meta = mem_alloc(sizeof(madi_view_t));

    meta->o.vm = vm;
    meta->o.view = meta;
    meta->size = sizeof(madi_view_t);
    meta->mark_func = mark_view;
    meta->free_func = free_view;
    meta->parent = vm->t_obj;
    vm->t_view = MADI_OBJ(meta);

    // Never collected, and freed after all others
    meta->o.mark.is_marked = true;

    // Fix up the two tags allocated before the GC and t_view existed
    retrofit_view(vm, vm->t_obj->o.view);
    retrofit_view(vm, vm->gc->o.view);
}
