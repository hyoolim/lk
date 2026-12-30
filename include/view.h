#ifndef MADI_VIEW_H
#define MADI_VIEW_H
#include "types.h"

// type
struct madi_view {
    struct madi_common o;
    size_t size;
    uint8_t kinds; // Which of the types below it's made from
    madi_obj_t *parent;
    madi_obj_t *type;   // back-reference to the type object that owns this view
    madi_obj_t *native; // The type made in C that says what data this has
    madi_obj_t *native_parent;
    vec_t *ancestors;
    unsigned int ancestors_version; // Outdated when behind madi_vm.parents_version
    madi_view_alloc_func_t *alloc_func;
    madi_view_mark_func_t *mark_func;
    madi_view_free_func_t *free_func;
};
enum madi_view_kind {
    MADI_VIEW_KIND_SCOPE = 1 << 0,
    MADI_VIEW_KIND_FUNC = 1 << 1,
    MADI_VIEW_KIND_CFUNC = 1 << 2,
    MADI_VIEW_KIND_GFUNC = 1 << 3,
    MADI_VIEW_KIND_LFUNC = 1 << 4,
    MADI_VIEW_KIND_INSTR = 1 << 5,
    MADI_VIEW_KIND_RECORD = 1 << 6,
    MADI_VIEW_KIND_LIMIT = 1 << 7
};
#define MADI_VIEW(obj) ((madi_view_t *)(obj))

// init
void madi_view_type_init(madi_vm_t *vm);

// Whether it has the data that C functions of a native type read. Every call to one asks for this
static inline bool madi_obj_has_data_of(madi_obj_t *self, madi_obj_t *native) {
    for (madi_obj_t *i = self->o.view->native; i != NULL; i = i->o.view->native_parent) {
        if (i == native)
            return true;
    }

    return false;
}
#endif
