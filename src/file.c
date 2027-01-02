#include "lib.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

// type
static void close_fd(void *ptr) {
    fclose((FILE *)ptr);
}

// What new files can't have. It can only be read by changing it, so that's done before there are other threads
static mode_t usual_mask;
static bool has_mask;

void madi_file_type_init(madi_vm_t *vm) {
    if (!has_mask) {
        usual_mask = umask(0);
        umask(usual_mask);
        has_mask = true;
    }

    vm->t_file = madi_obj_alloc_type(vm->t_obj, sizeof(madi_obj_t));
    vm->t_stdin = madi_obj_alloc(vm->t_file);
    vm->t_stdout = madi_obj_alloc(vm->t_file);
    vm->t_stderr = madi_obj_alloc(vm->t_file);
    madi_obj_set_slot_by_cstr(vm->t_stdin, "fd", NULL, MADI_OBJ(madi_cptr_new(vm, stdin, NULL)));
    madi_obj_set_slot_by_cstr(vm->t_stdout, "fd", NULL, MADI_OBJ(madi_cptr_new(vm, stdout, NULL)));
    madi_obj_set_slot_by_cstr(vm->t_stderr, "fd", NULL, MADI_OBJ(madi_cptr_new(vm, stderr, NULL)));
}

// Pipes have one too. NULL if it's closed, or was never open
FILE *madi_file_get_stream(madi_obj_t *self) {
    madi_obj_t *fd = madi_obj_get_value_by_cstr(self, "fd");

    return fd != NULL && MADI_OBJ_IS_TYPE(fd, MADI_VM->t_cptr) ? MADI_CPTR(fd)->ptr : NULL;
}

FILE *madi_file_check_stream(madi_obj_t *self) {
    FILE *stream = madi_file_get_stream(self);

    if (stream == NULL)
        madi_vm_raise_cstr(MADI_VM, "Cannot use something that isn't open");

    return stream;
}

int madi_file_check_length(madi_num_t *length) {
    int count = MADI_NUM_TO_INDEX(length);

    if (count < 0)
        madi_vm_raise_cstr(MADI_VM_OF(length), "Cannot read less than nothing");

    return count;
}

// The end is fine, but not something like reading from a file that's only open for writing
madi_str_t *madi_file_check_read(madi_obj_t *self, vec_t *read) {
    FILE *stream = madi_file_check_stream(self);

    if (ferror(stream)) {
        int err = errno;

        clearerr(stream);

        if (read != NULL)
            vec_free(read);

        errno = err;
        madi_vm_raise_errno(MADI_VM);
    }

    return madi_str_new_from_read(MADI_VM, read);
}

static madi_str_t *get_path(madi_obj_t *self) {
    madi_obj_t *path = madi_obj_get_value_by_cstr(self, "path");

    if (path == NULL || !MADI_OBJ_IS_TYPE(path, MADI_VM->t_str))
        madi_vm_raise_cstr(MADI_VM, "Cannot use a file without a path");

    return MADI_STR(path);
}

// Returns the path from the root of the disk
madi_str_t *madi_file_to_absolute(madi_vm_t *vm, madi_str_t *path) {
    char buf[1000];

    if (vec_str_get(MADI_SEQ_DATA(path), 0) == '/' || getcwd(buf, sizeof(buf)) == NULL)
        return path;

    madi_str_t *result = madi_str_new_from_cstr(vm, buf);

    vec_concat(MADI_SEQ_DATA(result), MADI_SEQ_DATA(vm->str_file_separator));
    vec_concat(MADI_SEQ_DATA(result), MADI_SEQ_DATA(path));
    return result;
}

static void absolute_file_str(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(madi_file_to_absolute(MADI_VM, MADI_STR(MADI_ARG(0))));
}

// The path without any links in it, or Nil if there's nothing. On a Mac, /tmp is one too
static void real_file_str(madi_obj_t *self, madi_scope_t *local) {
    char *found = realpath(MADI_STR_TO_CSTR(MADI_ARG(0)), NULL);

    if (found == NULL)
        MADI_RETURN(MADI_NIL);

    madi_str_t *result = madi_str_new_from_cstr(MADI_VM, found);

    free(found);
    MADI_RETURN(result);
}

// Raises an error such as "Cannot copy /tmp/a: No such file or directory", from errno
noreturn void madi_file_raise(madi_vm_t *vm, const char *what, madi_str_t *path) {
    madi_vm_raise_cstr(
        vm, "Cannot %s %s: %s", madi_str_new_from_cstr(vm, what), path, madi_str_new_from_cstr(vm, strerror(errno)));
}

// update
void madi_file_close(madi_obj_t *self) {
    FILE *fd = madi_file_get_stream(self);

    if (fd != NULL) {
        // It's closed even if that fails, and can't be closed again
        MADI_CPTR(madi_obj_get_value_by_cstr(self, "fd"))->ptr = NULL;

        if (fclose(fd) != 0)
            madi_vm_raise_errno(MADI_VM);
    }
}

void madi_file_delete(madi_obj_t *self) {
    madi_str_t *path = get_path(self);

    if (remove(MADI_STR_TO_CSTR(path)) != 0)
        madi_vm_raise_errno(MADI_VM);
}

// Copies what's in one file to the end of another one. Closes both, and leaves the reason in errno if it can't
static bool copy_stream(int from, int to) {
    char data[64 * 1024];
    ssize_t length = 0;
    int err = 0;

    while (err == 0 && (length = read(from, data, sizeof(data))) != 0) {
        if (length < 0) {
            if (errno != EINTR)
                err = errno;

            continue;
        }

        for (ssize_t at = 0; at < length && err == 0;) {
            ssize_t written = write(to, data + at, (size_t)(length - at));

            if (written >= 0)
                at += written;

            else if (errno != EINTR)
                err = errno;
        }
    }

    close(from);

    // Some disks only say here that they're full
    if (close(to) != 0 && err == 0)
        err = errno;

    errno = err;
    return err == 0;
}

// With the same permissions, and over a file that's already there
static void copy_file_str(madi_obj_t *self, madi_scope_t *local) {
    madi_str_t *path = get_path(self);
    madi_obj_t *dest = MADI_ARG(0);
    struct stat info, old;
    int from = open(MADI_STR_TO_CSTR(path), O_RDONLY | O_CLOEXEC);

    if (from < 0)
        madi_file_raise(MADI_VM, "copy", path);

    if (fstat(from, &info) != 0 || S_ISDIR(info.st_mode)) {
        close(from);
        errno = EISDIR;
        madi_file_raise(MADI_VM, "copy", path);
    }

    // Opening it to write would empty it
    if (stat(MADI_STR_TO_CSTR(dest), &old) == 0 && old.st_dev == info.st_dev && old.st_ino == info.st_ino) {
        close(from);
        madi_vm_raise_cstr(MADI_VM, "Cannot copy %s to itself", path);
    }

    int to = open(MADI_STR_TO_CSTR(dest), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, info.st_mode & 0777);

    if (to < 0) {
        int err = errno;

        close(from);
        errno = err;
        madi_file_raise(MADI_VM, "copy to", MADI_STR(dest));
    }

    if (!copy_stream(from, to))
        madi_file_raise(MADI_VM, "copy to", MADI_STR(dest));

    MADI_RETURN(self);
}

// Writes text to a stream and closes that. Leaves the reason in errno if it can't
static bool write_and_close(madi_obj_t *text, FILE *stream) {
    int err = vec_print_to_stream(MADI_SEQ_DATA(text), stream) ? 0 : errno;

    if (fclose(stream) != 0 && err == 0)
        err = errno;

    errno = err;
    return err == 0;
}

// Writes a whole file. The text goes to a new one next to it, which then takes its place. So whoever reads it gets
// either all of the old text or all of the new one, also if this stops halfway
static void replace_file_str_str(madi_obj_t *self, madi_scope_t *local) {
    madi_str_t *path = MADI_STR(MADI_ARG(0));
    madi_obj_t *text = MADI_ARG(1);
    char *real = realpath(MADI_STR_TO_CSTR(path), NULL); // A link stays one
    const char *name = real != NULL ? real : MADI_STR_TO_CSTR(path);
    struct stat info;
    bool is_there = stat(name, &info) == 0;
    char *other = NULL;
    int fd = -1;

    // Not for something like /dev/stdout, and a file from someone else would become ours
    if (!is_there || (S_ISREG(info.st_mode) && info.st_uid == geteuid() && access(name, W_OK) == 0)) {
        size_t size = strlen(name) + sizeof(".XXXXXX");

        if ((other = malloc(size)) == NULL)
            BUG("Out of memory");

        snprintf(other, size, "%s.XXXXXX", name);
        fd = mkstemp(other);
    }

    bool is_done;

    if (fd >= 0) {
        FILE *stream = fdopen(fd, "w");

        is_done = fchmod(fd, is_there ? info.st_mode & 07777 : 0666 & ~usual_mask) == 0;
        is_done = write_and_close(text, stream) && is_done && rename(other, name) == 0;

        if (!is_done) {
            int err = errno;

            unlink(other);
            errno = err;
        }

    } else {
        // The folder may not take new files, or the name may be too long for more letters
        FILE *stream = fopen(name, "w");

        is_done = stream != NULL && write_and_close(text, stream);
    }

    int err = errno;

    free(other);
    free(real);
    errno = err;

    if (!is_done)
        madi_file_raise(MADI_VM, "write", path);

    MADI_RETURN(self);
}

void madi_file_flush(madi_obj_t *self) {
    FILE *stream = madi_file_get_stream(self);

    if (stream != NULL && fflush(stream) != 0)
        madi_vm_raise_errno(MADI_VM);
}

void madi_file_move(madi_obj_t *self, madi_str_t *dest) {
    madi_str_t *path = get_path(self);

    if (rename(MADI_STR_TO_CSTR(path), MADI_STR_TO_CSTR(dest)) != 0)
        madi_vm_raise_errno(MADI_VM);
}

void madi_file_open(madi_obj_t *self, madi_str_t *mode) {
    madi_str_t *path = get_path(self);
    FILE *fd;

    if (madi_file_get_stream(self) != NULL)
        madi_vm_raise_cstr(MADI_VM, "Cannot open something that's already open");

    fd = fopen(MADI_STR_TO_CSTR(path), MADI_STR_TO_CSTR(mode));

    if (fd == NULL)
        madi_file_raise(MADI_VM, "open", path);

    madi_obj_set_slot_by_cstr(self, "fd", NULL, MADI_OBJ(madi_cptr_new(MADI_VM, fd, close_fd)));
}

void madi_file_write(madi_obj_t *self, madi_str_t *text) {
    FILE *stream = madi_file_check_stream(self);

    if (!vec_print_to_stream(MADI_SEQ_DATA(text), stream)) {
        int err = errno;

        // Reading would take it for its own mistake
        clearerr(stream);
        errno = err;
        madi_vm_raise_errno(MADI_VM);
    }
}

// Whether there's something to read within so many seconds, which is also the case at the end. From then on nothing is
// read ahead, since that wouldn't be seen here. So call this before reading anything
static void waits_file_num(madi_obj_t *self, madi_scope_t *local) {
    FILE *stream = madi_file_check_stream(self);
    struct pollfd fd = {.fd = fileno(stream), .events = POLLIN};
    double seconds = MADI_NUM_TO_DOUBLE(MADI_ARG(0));

    // The longest that poll can wait is 24 days
    int limit = seconds < 0 ? -1 : seconds < INT_MAX / 1000 ? (int)(seconds * 1000) : INT_MAX;

    setvbuf(stream, NULL, _IONBF, 0);
    MADI_RETURN(poll(&fd, 1, limit) > 0 ? MADI_TRUE : MADI_FALSE);
}

// info
madi_bool_t *madi_file_is_directory(madi_obj_t *self) {
    madi_str_t *path = get_path(self);
    struct stat info;

    return stat(MADI_STR_TO_CSTR(path), &info) == 0 && S_ISDIR(info.st_mode) ? MADI_TRUE : MADI_FALSE;
}

// Whether it's a link itself, wherever that leads
static madi_bool_t *is_link_file(madi_obj_t *self) {
    madi_str_t *path = get_path(self);
    struct stat info;

    return lstat(MADI_STR_TO_CSTR(path), &info) == 0 && S_ISLNK(info.st_mode) ? MADI_TRUE : MADI_FALSE;
}

// When it was last written, in seconds since the start of 1970
static madi_num_t *modified_file(madi_obj_t *self) {
    madi_str_t *path = get_path(self);
    struct stat info;

    if (stat(MADI_STR_TO_CSTR(path), &info) != 0)
        madi_vm_raise_errno(MADI_VM);

#ifdef __APPLE__
    struct timespec at = info.st_mtimespec;
#else
    struct timespec at = info.st_mtim;
#endif

    return madi_num_new_from_double(MADI_VM, (double)at.tv_sec + (double)at.tv_nsec / 1e9);
}

madi_bool_t *madi_file_is_executable(madi_obj_t *self) {
    madi_str_t *path = get_path(self);

    return access(MADI_STR_TO_CSTR(path), X_OK) == 0 ? MADI_TRUE : MADI_FALSE;
}

madi_bool_t *madi_file_exists(madi_obj_t *self) {
    madi_str_t *path = get_path(self);

    return access(MADI_STR_TO_CSTR(path), F_OK) == 0 ? MADI_TRUE : MADI_FALSE;
}

madi_str_t *madi_file_read(madi_obj_t *self, madi_num_t *length) {
    return madi_file_check_read(
        self, text_alloc_from_file_with_length(madi_file_check_stream(self), madi_file_check_length(length)));
}

static madi_str_t *read_bytes_file(madi_obj_t *self, madi_num_t *length) {
    return madi_file_check_read(
        self, vec_str_alloc_from_file_with_length(madi_file_check_stream(self), madi_file_check_length(length)));
}

madi_str_t *madi_file_read_all(madi_obj_t *self) {
    FILE *stream = madi_file_check_stream(self);
    madi_str_t *text = madi_file_check_read(self, vec_str_alloc_from_file(stream));
    struct stat info;

    // Linux opens a directory like a file, and says that it's as long as it gets
    if (MADI_OBJ(text) == MADI_NIL) {
        errno = fstat(fileno(stream), &info) == 0 && S_ISDIR(info.st_mode) ? EISDIR : EFBIG;
        madi_vm_raise_errno(MADI_VM);
    }

    return text;
}

madi_str_t *madi_file_read_until(madi_obj_t *self, madi_str_t *until) {
    uint32_t c;

    if (!madi_str_get_char(MADI_OBJ(until), &c))
        madi_vm_raise_cstr(MADI_VM, "read_until needs one character or a CharacterSet, not '%s'", until);

    return madi_file_check_read(self, text_alloc_from_file_until_char(madi_file_check_stream(self), c));
}

madi_str_t *madi_file_read_until_char(madi_obj_t *self, madi_char_t *until) {
    return madi_file_check_read(self,
                                text_alloc_from_file_until_char(madi_file_check_stream(self), MADI_CHAR_DATA(until)));
}

madi_str_t *madi_file_read_until_charset(madi_obj_t *self, madi_charset_t *until) {
    return madi_file_check_read(
        self, text_alloc_from_file_until_charset(madi_file_check_stream(self), MADI_CHARSET_DATA(until)));
}

madi_bool_t *madi_file_is_readable(madi_obj_t *self) {
    madi_str_t *path = get_path(self);

    return access(MADI_STR_TO_CSTR(path), R_OK) == 0 ? MADI_TRUE : MADI_FALSE;
}

madi_num_t *madi_file_size(madi_obj_t *self) {
    madi_str_t *path = get_path(self);
    struct stat info;

    if (stat(MADI_STR_TO_CSTR(path), &info) != 0)
        madi_vm_raise_errno(MADI_VM);

    return madi_num_new_from_int(MADI_VM, (int64_t)info.st_size);
}

madi_bool_t *madi_file_is_writable(madi_obj_t *self) {
    madi_str_t *path = get_path(self);

    return access(MADI_STR_TO_CSTR(path), W_OK) == 0 ? MADI_TRUE : MADI_FALSE;
}

// bind all c funcs to madi equiv
void madi_file_lib_init(madi_vm_t *vm) {
    madi_obj_t *file = vm->t_file, *str = vm->t_str, *num = vm->t_num, *ch = vm->t_char, *charset = vm->t_charset;

    madi_global_set("File", file);

    madi_obj_set_cfunc_madi(file, "_absolute", absolute_file_str, str, NULL);
    madi_obj_set_cfunc_madi(file, "_real", real_file_str, str, NULL);
    madi_obj_set_cfunc_madi(file, "_replace", replace_file_str_str, str, str, NULL);
    madi_obj_set_cfunc_madi(file, "_waits?", waits_file_num, num, NULL);

    // update
    madi_obj_set_cfunc_cvoid(file, "close!", madi_file_close, NULL);
    madi_obj_set_cfunc_madi(file, "copy!", copy_file_str, str, NULL);
    madi_obj_set_cfunc_cvoid(file, "delete!", madi_file_delete, NULL);
    madi_obj_set_cfunc_cvoid(file, "flush!", madi_file_flush, NULL);
    madi_obj_set_cfunc_cvoid(file, "move!", madi_file_move, str, NULL);
    madi_obj_set_cfunc_cvoid(file, "open", madi_file_open, str, NULL);
    madi_obj_set_cfunc_cvoid(file, "write", madi_file_write, str, NULL);

    // info
    madi_obj_set_cfunc_creturn(file, "_modified", modified_file, NULL);
    madi_obj_set_cfunc_creturn(file, "link?", is_link_file, NULL);
    madi_obj_set_cfunc_creturn(file, "directory?", madi_file_is_directory, NULL);
    madi_obj_set_cfunc_creturn(file, "executable?", madi_file_is_executable, NULL);
    madi_obj_set_cfunc_creturn(file, "exists?", madi_file_exists, NULL);
    madi_obj_set_cfunc_creturn(file, "read", madi_file_read, num, NULL);
    madi_obj_set_cfunc_creturn(file, "read_all", madi_file_read_all, NULL);
    madi_obj_set_cfunc_creturn(file, "read_bytes", read_bytes_file, num, NULL);
    madi_obj_set_cfunc_creturn(file, "read_until", madi_file_read_until, str, NULL);
    madi_obj_set_cfunc_creturn(file, "read_until", madi_file_read_until_char, ch, NULL);
    madi_obj_set_cfunc_creturn(file, "read_until", madi_file_read_until_charset, charset, NULL);
    madi_obj_set_cfunc_creturn(file, "readable?", madi_file_is_readable, NULL);
    madi_obj_set_cfunc_creturn(file, "size", madi_file_size, NULL);
    madi_obj_set_cfunc_creturn(file, "writable?", madi_file_is_writable, NULL);

    // standard pipes
    madi_global_set("STDIN", vm->t_stdin);
    madi_global_set("STDOUT", vm->t_stdout);
    madi_global_set("STDERR", vm->t_stderr);

    // What they give
    madi_obj_set_cfunc_result(
        file, vm->t_bool, "directory?", "executable?", "exists?", "link?", "readable?", "writable?", NULL);
    madi_obj_set_cfunc_result(file, vm->t_int, "size", NULL);
}
