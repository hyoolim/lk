#include "lib.h"
#include <dlfcn.h>

// cfield offsets are relative to madi_obj_t*, so madi_common must be at offset 0
_Static_assert(offsetof(madi_obj_t, o) == 0, "madi_common must be first member of madi_obj_t for cfield offsets");

// type
void madi_dl_type_init(madi_vm_t *vm) {
    vm->t_dl = madi_obj_alloc_type(vm->t_obj, sizeof(madi_obj_t));
}

// new
void madi_dl_init_with_path_and_func(madi_obj_t *self, madi_str_t *path, madi_str_t *func_name) {
    union {
        void *p;
        void (*f)(madi_vm_t *vm);
    } func;
    void *dl = dlopen(vec_str_to_cstr(MADI_SEQ_DATA(path)), RTLD_NOW);

    if (dl == NULL)
        madi_vm_raise_cstr(MADI_VM, "Cannot load a library: %s", madi_str_new_from_cstr(MADI_VM, dlerror()));

    // The types it adds outlive this object, so it's never closed
    madi_obj_set_slot_by_cstr(self, "dl", NULL, MADI_OBJ(madi_cptr_new(MADI_VM, dl, NULL)));
    func.p = dlsym(dl, vec_str_to_cstr(MADI_SEQ_DATA(func_name)));

    if (func.p == NULL)
        madi_vm_raise_cstr(MADI_VM, "Cannot find %s in the library %s", func_name, path);

    func.f(MADI_VM);
}

// bind all c funcs to madi equiv
void madi_dl_lib_init(madi_vm_t *vm) {
    madi_obj_t *dl = vm->t_dl, *str = vm->t_str;
    madi_global_set("DynamicLibrary", dl);

    // new
    madi_obj_set_cfunc_cvoid(dl, "_init!", madi_dl_init_with_path_and_func, str, str, NULL);
}

// update
void madi_obj_set_by_cstr(madi_obj_t *parent, const char *k, madi_obj_t *v) {
    madi_vm_t *vm = MADI_VM_OF(parent);
    madi_str_t *k_kc = madi_str_new_from_cstr(vm, k);
    madi_obj_set_slot(parent, MADI_OBJ(k_kc), vm->t_obj, v);
}

void madi_global_set(const char *k, madi_obj_t *v) {
    madi_obj_set_by_cstr(MADI_OBJ(MADI_VM_OF(v)->global), k, v);
}

void madi_obj_set_cfield(madi_obj_t *self, const char *k, madi_obj_t *t, size_t offset) {
    madi_vm_t *vm = MADI_VM_OF(self);
    madi_str_t *k_kc = madi_str_new_from_cstr(vm, k);
    struct madi_slot *slot = madi_obj_set_slot(MADI_OBJ(self), MADI_OBJ(k_kc), t, vm->t_nil);
    assert(offset >=
           sizeof(struct madi_common)); // cfield offsets are relative to madi_obj_t*, so must clear madi_common
    MADI_SLOT_SET_TYPE(slot, MADI_SLOT_TYPE_CFIELD);
    slot->value.field_offset = offset;
}
