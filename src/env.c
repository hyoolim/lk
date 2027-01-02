#include "lib.h"
#include <unistd.h>

// ext map - funcs
static void at_env_str_obj(madi_obj_t *self, madi_scope_t *local) {
    const char *k = vec_str_to_cstr(MADI_SEQ_DATA(MADI_ARG(0)));
    const char *v = getenv(k);
    MADI_RETURN(v != NULL ? MADI_OBJ(madi_str_new_from_cstr(MADI_VM, v)) : MADI_ARG(1));
}

static void at_env_str(madi_obj_t *self, madi_scope_t *local) {
    const char *k = vec_str_to_cstr(MADI_SEQ_DATA(MADI_ARG(0)));
    const char *v = getenv(k);
    MADI_RETURN(v != NULL ? MADI_OBJ(madi_str_new_from_cstr(MADI_VM, v)) : MADI_NIL);
}

extern char **environ;

static void keys_env(madi_obj_t *self, madi_scope_t *local) {
    madi_list_t *keys = madi_list_new(MADI_VM);

    for (int i = 0; environ[i] != NULL; i++) {
        const char *v = environ[i];
        int j;

        for (j = 0; v[j] != '\0' && v[j] != '='; j++) {
        }
        vec_ptr_push(MADI_SEQ_DATA(keys), madi_str_new_from_data(MADI_VM, v, j));
    }
    MADI_RETURN(keys);
}

void madi_env_ext_init(madi_vm_t *vm) {
    madi_obj_t *obj = vm->t_obj, *str = vm->t_str;
    madi_obj_t *env = madi_obj_alloc_type(obj, sizeof(madi_env_t));
    madi_global_set("Environment", env);
    madi_obj_set_cfunc_madi(env, "at", at_env_str, str, NULL);
    madi_obj_set_cfunc_madi(env, "at", at_env_str_obj, str, obj, NULL);
    madi_obj_set_cfunc_madi(env, "keys", keys_env, NULL);
}
