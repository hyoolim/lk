#ifndef LK_VIEW_H
#define LK_VIEW_H
#include "types.h"

// type
struct lk_view {
    struct lk_common o;
    size_t size;
    lk_obj_t *parent;
    lk_obj_t *type;   // back-reference to the type object that owns this view
    lk_obj_t *native; // The type made in C that says what data this has
    lk_obj_t *native_parent;
    vec_t *ancestors;
    unsigned int ancestors_version; // Outdated when behind lk_vm.parents_version
    lk_viewallocfunc_t *alloc_func;
    lk_viewmarkfunc_t *mark_func;
    lk_viewfreefunc_t *free_func;
};
#define LK_VIEW(obj) ((lk_view_t *)(obj))

// init
void lk_view_type_init(lk_vm_t *vm);

// Whether it has the data that C functions of a native type read. Every call to one asks for this
static inline bool lk_obj_has_data_of(lk_obj_t *self, lk_obj_t *native) {
    for (lk_obj_t *i = self->o.view->native; i != NULL; i = i->o.view->native_parent) {
        if (i == native)
            return true;
    }

    return false;
}
#endif
