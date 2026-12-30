#include "lib.h"
#include <dlfcn.h>

// cfield offsets are relative to madi_obj_t*, so madi_common must be at offset 0
_Static_assert(offsetof(madi_obj_t, o) == 0, "madi_common must be first member of madi_obj_t for cfield offsets");

// type
void madi_dl_type_init(madi_vm_t *vm) {
    vm->t_dl = madi_obj_alloc_type(vm->t_obj, sizeof(madi_obj_t));
}

// new
void madi_dl_init_with_path_and_func(madi_obj_t *self, madi_str_t *path, madi_str_t *funcname) {
    union {
        void *p;
        void (*f)(madi_vm_t *vm);
    } func;
    void *dl = dlopen(vec_str_tocstr(VEC(path)), RTLD_NOW);

    if (dl == NULL)
        madi_vm_raise_cstr(VM, "Cannot load a library: %s", madi_str_new_from_cstr(VM, dlerror()));

    // The types it adds outlive this object, so it's never closed
    madi_obj_set_slot_by_cstr(self, "dl", NULL, MADI_OBJ(madi_cptr_new(VM, dl, NULL)));
    func.p = dlsym(dl, vec_str_tocstr(VEC(funcname)));

    if (func.p == NULL)
        madi_vm_raise_cstr(VM, "Cannot find %s in the library %s", funcname, path);

    func.f(VM);
}

// bind all c funcs to madi equiv
void madi_dl_lib_init(madi_vm_t *vm) {
    madi_obj_t *dl = vm->t_dl, *str = vm->t_str;
    madi_global_set("DynamicLibrary", dl);

    // new
    madi_obj_set_cfunc_cvoid(dl, "init!", madi_dl_init_with_path_and_func, str, str, NULL);
}

// update
void madi_object_set(madi_obj_t *parent, const char *k, madi_obj_t *v) {
    madi_vm_t *vm = MADI_VM(parent);
    madi_str_t *k_kc = madi_str_new_from_cstr(vm, k);
    madi_obj_setslot(parent, MADI_OBJ(k_kc), vm->t_obj, v);
}

void madi_global_set(const char *k, madi_obj_t *v) {
    madi_object_set(MADI_OBJ(MADI_VM(v)->global), k, v);
}

void madi_obj_set_cfield(madi_obj_t *self, const char *k, madi_obj_t *t, size_t offset) {
    madi_vm_t *vm = MADI_VM(self);
    madi_str_t *k_kc = madi_str_new_from_cstr(vm, k);
    struct madi_slot *slot = madi_obj_setslot(MADI_OBJ(self), MADI_OBJ(k_kc), t, vm->t_nil);
    assert(offset >=
           sizeof(struct madi_common)); // cfield offsets are relative to madi_obj_t*, so must clear madi_common
    MADI_SLOT_SETTYPE(slot, MADI_SLOTTYPE_CFIELDLKOBJ);
    slot->value.coffset = offset;
}
