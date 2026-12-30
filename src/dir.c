#include "lib.h"
#include <dirent.h>
#include <errno.h>
#include <sys/stat.h>
#include <unistd.h>

// type
void madi_dir_type_init(madi_vm_t *vm) {
    vm->t_dir = madi_obj_alloc_type(vm->t_obj, sizeof(madi_obj_t));
}

// Directory itself and objects that skip init! don't have a path
static madi_str_t *get_path(madi_obj_t *self) {
    madi_obj_t *path = madi_obj_get_value_by_cstr(self, "path");

    if (path == NULL || !MADI_OBJ_IS_TYPE(path, MADI_VM->t_str))
        madi_vm_raise_cstr(MADI_VM, "Cannot use a directory without a path");

    return MADI_STR(path);
}

// update
void madi_dir_create(madi_obj_t *self) {
    madi_str_t *path = get_path(self);
    struct stat info;

    if (mkdir(MADI_STR_TO_CSTR(path), S_IRWXU | S_IRWXG | S_IRWXO) == 0)
        return;

    int mkdir_errno = errno;

    // It's fine if it's already there
    if (mkdir_errno == EEXIST && stat(MADI_STR_TO_CSTR(path), &info) == 0 && S_ISDIR(info.st_mode))
        return;

    errno = mkdir_errno;
    madi_vm_raise_errno(MADI_VM);
}

void madi_dir_work(madi_obj_t *self) {
    madi_str_t *path = get_path(self);

    if (chdir(MADI_STR_TO_CSTR(path)) != 0) {
        madi_vm_raise_errno(MADI_VM);
    }
}

// info
// What's in there, as text
madi_list_t *madi_dir_names(madi_obj_t *self) {
    madi_str_t *path = get_path(self);
    madi_list_t *names = madi_list_new(MADI_VM);
    DIR *dd = opendir(MADI_STR_TO_CSTR(path));
    struct dirent *entry;

    // Only one that doesn't exist looks empty
    if (dd == NULL && errno != ENOENT)
        madi_vm_raise_errno(MADI_VM);

    while (dd != NULL) {
        errno = 0;

        if ((entry = readdir(dd)) == NULL) {
            int read_errno = errno;

            closedir(dd);

            if (read_errno != 0) {
                errno = read_errno;
                madi_vm_raise_errno(MADI_VM);
            }
            break;

        } else if (strcmp(entry->d_name, ".") != 0 && strcmp(entry->d_name, "..") != 0) {
            vec_ptr_push(MADI_SEQ_DATA(names), madi_str_new_from_cstr(MADI_VM, entry->d_name));
        }
    }

    return names;
}

// bind all c funcs to madi equiv
void madi_dir_lib_init(madi_vm_t *vm) {
    madi_obj_t *dir = vm->t_dir;

    madi_global_set("Directory", dir);

    // update
    madi_obj_set_cfunc_cvoid(dir, "create!", madi_dir_create, NULL);
    madi_obj_set_cfunc_cvoid(dir, "work!", madi_dir_work, NULL);

    // info
    madi_obj_set_cfunc_creturn(dir, "_names", madi_dir_names, NULL);
}
