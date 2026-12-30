#include "lib.h"
#include <errno.h>
#include <sys/stat.h>
#include <unistd.h>

// type
static void close_fd(void *ptr) {
    fclose((FILE *)ptr);
}

void lk_file_type_init(lk_vm_t *vm) {
    vm->t_file = lk_obj_alloc_type(vm->t_obj, sizeof(lk_obj_t));
    vm->t_stdin = lk_obj_alloc(vm->t_file);
    vm->t_stdout = lk_obj_alloc(vm->t_file);
    vm->t_stderr = lk_obj_alloc(vm->t_file);
    lk_obj_set_slot_by_cstr(vm->t_stdin, "fd", NULL, LK_OBJ(lk_cptr_new(vm, stdin, NULL)));
    lk_obj_set_slot_by_cstr(vm->t_stdout, "fd", NULL, LK_OBJ(lk_cptr_new(vm, stdout, NULL)));
    lk_obj_set_slot_by_cstr(vm->t_stderr, "fd", NULL, LK_OBJ(lk_cptr_new(vm, stderr, NULL)));
}

// Pipes have one too. NULL if it's closed, or was never open
FILE *lk_file_get_stream(lk_obj_t *self) {
    lk_obj_t *fd = lk_obj_get_value_by_cstr(self, "fd");

    return fd != NULL && LK_OBJ_ISTYPE(fd, VM->t_cptr) ? LK_CPTR(fd)->ptr : NULL;
}

FILE *lk_file_check_stream(lk_obj_t *self) {
    FILE *stream = lk_file_get_stream(self);

    if (stream == NULL)
        lk_vm_raise_cstr(VM, "Cannot use something that isn't open");

    return stream;
}

int lk_file_check_length(lk_num_t *length) {
    int count = CSIZE(length);

    if (count < 0)
        lk_vm_raise_cstr(LK_VM(length), "Cannot read less than nothing");

    return count;
}

// The end is fine, but not something like reading from a file that's only open for writing
lk_str_t *lk_file_check_read(lk_obj_t *self, vec_t *read) {
    FILE *stream = lk_file_check_stream(self);

    if (ferror(stream)) {
        int err = errno;

        clearerr(stream);

        if (read != NULL)
            vec_free(read);

        errno = err;
        lk_vm_raise_errno(VM);
    }

    return lk_str_new_from_read(VM, read);
}

static lk_str_t *get_path(lk_obj_t *self) {
    lk_obj_t *path = lk_obj_get_value_by_cstr(self, "path");

    if (path == NULL || !LK_OBJ_ISTYPE(path, VM->t_str))
        lk_vm_raise_cstr(VM, "Cannot use a file without a path");

    return LK_STRING(path);
}

// new
lk_obj_t *lk_file_new_with_path(lk_vm_t *vm, lk_str_t *path) {
    lk_obj_t *self = lk_obj_alloc(vm->t_file);
    lk_file_init(self, path);
    return self;
}

void lk_file_init(lk_obj_t *self, lk_str_t *path) {
    lk_str_t *filepath = path;
    lk_str_t *name;
    int at = 0, nextat;

    if (vec_str_get(VEC(path), 0) != '/') {
        char buf[1000];

        if (getcwd(buf, 1000) != NULL) {
            lk_str_t *abs = lk_str_new_from_cstr(VM, buf);
            vec_concat(VEC(abs), VEC(VM->str_filesep));
            vec_concat(VEC(abs), VEC(path));
            filepath = abs;
        }
    }

    while ((nextat = vec_str_find(VEC(filepath), '/', at)) > -1) {
        at = nextat + 1;
    }

    name = lk_str_new_from_darray(VM, VEC(filepath));
    vec_offset(VEC(name), at);

    lk_obj_set_slot_by_cstr(self, "path", NULL, LK_OBJ(filepath));
    lk_obj_set_slot_by_cstr(self, "name", NULL, LK_OBJ(name));
}

// update
void lk_file_close(lk_obj_t *self) {
    FILE *fd = lk_file_get_stream(self);

    if (fd != NULL) {
        // It's closed even if that fails, and can't be closed again
        LK_CPTR(lk_obj_get_value_by_cstr(self, "fd"))->ptr = NULL;

        if (fclose(fd) != 0)
            lk_vm_raise_errno(VM);
    }
}

void lk_file_delete(lk_obj_t *self) {
    lk_str_t *path = get_path(self);

    if (remove(CSTRING(path)) != 0)
        lk_vm_raise_errno(VM);
}

void lk_file_flush(lk_obj_t *self) {
    FILE *stream = lk_file_get_stream(self);

    if (stream != NULL && fflush(stream) != 0)
        lk_vm_raise_errno(VM);
}

void lk_file_move_str(lk_obj_t *self, lk_str_t *dest) {
    lk_str_t *path = get_path(self);

    if (rename(CSTRING(path), CSTRING(dest)) != 0)
        lk_vm_raise_errno(VM);
}

void lk_file_open(lk_obj_t *self, lk_str_t *mode) {
    lk_str_t *path = get_path(self);
    FILE *fd;

    if (lk_file_get_stream(self) != NULL)
        lk_vm_raise_cstr(VM, "Cannot open something that's already open");

    fd = fopen(CSTRING(path), CSTRING(mode));

    if (fd == NULL)
        lk_vm_raise_errno(VM);

    lk_obj_set_slot_by_cstr(self, "fd", NULL, LK_OBJ(lk_cptr_new(VM, fd, close_fd)));
}

void lk_file_write_str(lk_obj_t *self, lk_str_t *text) {
    FILE *stream = lk_file_check_stream(self);

    if (!vec_print_tostream(VEC(text), stream)) {
        int err = errno;

        // Reading would take it for its own mistake
        clearerr(stream);
        errno = err;
        lk_vm_raise_errno(VM);
    }
}

// info
lk_bool_t *lk_file_is_directory(lk_obj_t *self) {
    lk_str_t *path = get_path(self);
    struct stat info;

    return stat(CSTRING(path), &info) == 0 && S_ISDIR(info.st_mode) ? TRUE : FALSE;
}

lk_bool_t *lk_file_is_executable(lk_obj_t *self) {
    lk_str_t *path = get_path(self);

    return access(CSTRING(path), X_OK) == 0 ? TRUE : FALSE;
}

lk_bool_t *lk_file_is_exists(lk_obj_t *self) {
    lk_str_t *path = get_path(self);

    return access(CSTRING(path), F_OK) == 0 ? TRUE : FALSE;
}

lk_str_t *lk_file_read_num(lk_obj_t *self, lk_num_t *length) {
    return lk_file_check_read(
        self, vec_str_alloc_from_file_with_length(lk_file_check_stream(self), lk_file_check_length(length)));
}

lk_str_t *lk_file_read_all(lk_obj_t *self) {
    FILE *stream = lk_file_check_stream(self);
    lk_str_t *text = lk_file_check_read(self, vec_str_alloc_from_file(stream));
    struct stat info;

    // Linux opens a directory like a file, and says that it's as long as it gets
    if (LK_OBJ(text) == NIL) {
        errno = fstat(fileno(stream), &info) == 0 && S_ISDIR(info.st_mode) ? EISDIR : EFBIG;
        lk_vm_raise_errno(VM);
    }

    return text;
}

lk_str_t *lk_file_read_until_char(lk_obj_t *self, lk_char_t *until) {
    return lk_file_check_read(self, vec_str_alloc_from_file_until_char(lk_file_check_stream(self), CHAR(until)));
}

lk_str_t *lk_file_read_until_charset(lk_obj_t *self, lk_charset_t *until) {
    return lk_file_check_read(self, vec_str_alloc_from_file_until_charset(lk_file_check_stream(self), CHARSET(until)));
}

lk_bool_t *lk_file_is_readable(lk_obj_t *self) {
    lk_str_t *path = get_path(self);

    return access(CSTRING(path), R_OK) == 0 ? TRUE : FALSE;
}

lk_num_t *lk_file_size(lk_obj_t *self) {
    lk_str_t *path = get_path(self);
    struct stat info;

    if (stat(CSTRING(path), &info) != 0)
        lk_vm_raise_errno(VM);

    return lk_num_new_from_int(VM, (int64_t)info.st_size);
}

lk_bool_t *lk_file_is_writable(lk_obj_t *self) {
    lk_str_t *path = get_path(self);

    return access(CSTRING(path), W_OK) == 0 ? TRUE : FALSE;
}

// bind all c funcs to lk equiv
void lk_file_lib_init(lk_vm_t *vm) {
    lk_obj_t *file = vm->t_file, *str = vm->t_str, *num = vm->t_num, *ch = vm->t_char, *charset = vm->t_charset;

    lk_global_set("File", file);

    // new
    lk_obj_set_cfunc_cvoid(file, "init!", lk_file_init, str, NULL);

    // update
    lk_obj_set_cfunc_cvoid(file, "close!", lk_file_close, NULL);
    lk_obj_set_cfunc_cvoid(file, "delete!", lk_file_delete, NULL);
    lk_obj_set_cfunc_cvoid(file, "flush!", lk_file_flush, NULL);
    lk_obj_set_cfunc_cvoid(file, "move!", lk_file_move_str, str, NULL);
    lk_obj_set_cfunc_cvoid(file, "open", lk_file_open, str, NULL);
    lk_obj_set_cfunc_cvoid(file, "write", lk_file_write_str, str, NULL);

    // info
    lk_obj_set_cfunc_creturn(file, "directory?", lk_file_is_directory, NULL);
    lk_obj_set_cfunc_creturn(file, "executable?", lk_file_is_executable, NULL);
    lk_obj_set_cfunc_creturn(file, "exists?", lk_file_is_exists, NULL);
    lk_obj_set_cfunc_creturn(file, "read", lk_file_read_num, num, NULL);
    lk_obj_set_cfunc_creturn(file, "readAll", lk_file_read_all, NULL);
    lk_obj_set_cfunc_creturn(file, "readUntil", lk_file_read_until_char, ch, NULL);
    lk_obj_set_cfunc_creturn(file, "readUntil", lk_file_read_until_charset, charset, NULL);
    lk_obj_set_cfunc_creturn(file, "readable?", lk_file_is_readable, NULL);
    lk_obj_set_cfunc_creturn(file, "size", lk_file_size, NULL);
    lk_obj_set_cfunc_creturn(file, "writable?", lk_file_is_writable, NULL);

    // standard pipes
    lk_global_set("STDIN", vm->t_stdin);
    lk_global_set("STDOUT", vm->t_stdout);
    lk_global_set("STDERR", vm->t_stderr);

    // What they give
    lk_obj_set_cfunc_result(file, vm->t_bool, "directory?", "executable?", "exists?", "readable?", "writable?", NULL);
    lk_obj_set_cfunc_result(file, vm->t_int, "size", NULL);
}
