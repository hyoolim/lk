#include "lib.h"
#include <dirent.h>
#include <errno.h>
#include <sys/stat.h>
#include <unistd.h>

// type
void lk_dir_type_init(lk_vm_t *vm) {
    vm->t_dir = lk_obj_alloc_type(vm->t_obj, sizeof(lk_obj_t));
}

// Directory itself and objects that skip init! don't have a path
static lk_str_t *get_path(lk_obj_t *self) {
    lk_obj_t *path = lk_obj_get_value_by_cstr(self, "path");

    if (path == NULL || !LK_OBJ_ISTYPE(path, VM->t_str))
        lk_vm_raise_cstr(VM, "Cannot use a directory without a path");

    return LK_STRING(path);
}

// update
void lk_dir_create(lk_obj_t *self) {
    lk_str_t *path = get_path(self);
    struct stat info;

    if (mkdir(CSTRING(path), S_IRWXU | S_IRWXG | S_IRWXO) == 0)
        return;

    int mkdir_errno = errno;

    // It's fine if it's already there
    if (mkdir_errno == EEXIST && stat(CSTRING(path), &info) == 0 && S_ISDIR(info.st_mode))
        return;

    errno = mkdir_errno;
    lk_vm_raise_errno(VM);
}

void lk_dir_work(lk_obj_t *self) {
    lk_str_t *path = get_path(self);

    if (chdir(CSTRING(path)) != 0) {
        lk_vm_raise_errno(VM);
    }
}

// info
// What's in there, as text
lk_list_t *lk_dir_names(lk_obj_t *self) {
    lk_str_t *path = get_path(self);
    lk_list_t *names = lk_list_new(VM);
    DIR *dd = opendir(CSTRING(path));
    struct dirent *entry;

    // Only one that doesn't exist looks empty
    if (dd == NULL && errno != ENOENT)
        lk_vm_raise_errno(VM);

    while (dd != NULL) {
        errno = 0;

        if ((entry = readdir(dd)) == NULL) {
            int read_errno = errno;

            closedir(dd);

            if (read_errno != 0) {
                errno = read_errno;
                lk_vm_raise_errno(VM);
            }
            break;

        } else if (strcmp(entry->d_name, ".") != 0 && strcmp(entry->d_name, "..") != 0) {
            vec_ptr_push(VEC(names), lk_str_new_from_cstr(VM, entry->d_name));
        }
    }

    return names;
}

// bind all c funcs to madi equiv
void lk_dir_lib_init(lk_vm_t *vm) {
    lk_obj_t *dir = vm->t_dir;

    lk_global_set("Directory", dir);

    // update
    lk_obj_set_cfunc_cvoid(dir, "create!", lk_dir_create, NULL);
    lk_obj_set_cfunc_cvoid(dir, "work!", lk_dir_work, NULL);

    // info
    lk_obj_set_cfunc_creturn(dir, "_names", lk_dir_names, NULL);
}
