#include "lib.h"
#include <errno.h>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

// type
static void close_pipe_fd(void *ptr) {
    pclose((FILE *)ptr);
}

void madi_pipe_type_init(madi_vm_t *vm) {
    vm->t_pipe = madi_obj_alloc_type(vm->t_obj, sizeof(madi_obj_t));
}

// update
void madi_pipe_close(madi_obj_t *self) {
    FILE *fd = madi_file_get_stream(self);

    if (fd != NULL) {
        // It's closed even if that fails, and can't be closed again
        MADI_CPTR(madi_obj_get_value_by_cstr(self, "fd"))->ptr = NULL;

        int status = pclose(fd);

        if (status == -1)
            madi_vm_raise_errno(MADI_VM);

        if (status != 0) {
            char how[40];

            if (WIFSIGNALED(status))
                snprintf(how, sizeof(how), "was stopped by signal %i", WTERMSIG(status));

            else
                snprintf(how, sizeof(how), "failed with status %i", WEXITSTATUS(status));

            madi_vm_raise_cstr(MADI_VM, "The command of the pipe %s", madi_str_new_from_cstr(MADI_VM, how));
        }
    }
}

void madi_pipe_flush(madi_obj_t *self) {
    FILE *stream = madi_file_get_stream(self);

    if (stream != NULL && fflush(stream) != 0)
        madi_vm_raise_errno(MADI_VM);
}

void madi_pipe_init(madi_obj_t *self, madi_str_t *cmd) {
    madi_obj_set_slot_by_cstr(self, "cmd", NULL, MADI_OBJ(cmd));
}

void madi_pipe_open(madi_obj_t *self, madi_str_t *mode) {
    madi_obj_t *cmd = madi_obj_get_value_by_cstr(self, "cmd");
    FILE *fd;

    if (cmd == NULL || !MADI_OBJ_IS_TYPE(cmd, MADI_VM->t_str))
        madi_vm_raise_cstr(MADI_VM, "Cannot open a pipe without a command");

    if (madi_file_get_stream(self) != NULL)
        madi_vm_raise_cstr(MADI_VM, "Cannot open something that's already open");

    fd = popen(MADI_STR_TO_CSTR(cmd), MADI_STR_TO_CSTR(mode));

    if (fd == NULL)
        madi_vm_raise_errno(MADI_VM);

    // Another program that's started in the meantime would keep it open
    fcntl(fileno(fd), F_SETFD, FD_CLOEXEC);
    madi_obj_set_slot_by_cstr(self, "fd", NULL, MADI_OBJ(madi_cptr_new(MADI_VM, fd, close_pipe_fd)));
}

void madi_pipe_write(madi_obj_t *self, madi_str_t *text) {
    if (!vec_print_to_stream(MADI_SEQ_DATA(text), madi_file_check_stream(self)))
        madi_vm_raise_errno(MADI_VM);
}

// info
madi_str_t *madi_pipe_read(madi_obj_t *self, madi_num_t *length) {
    return madi_file_check_read(
        self, text_alloc_from_file_with_length(madi_file_check_stream(self), madi_file_check_length(length)));
}

static madi_str_t *read_bytes_pipe(madi_obj_t *self, madi_num_t *length) {
    return madi_file_check_read(
        self, vec_str_alloc_from_file_with_length(madi_file_check_stream(self), madi_file_check_length(length)));
}

madi_str_t *madi_pipe_read_all(madi_obj_t *self) {
    return madi_file_check_read(self, vec_str_alloc_from_file(madi_file_check_stream(self)));
}

madi_str_t *madi_pipe_read_until_char(madi_obj_t *self, madi_char_t *until) {
    return madi_file_check_read(self,
                                text_alloc_from_file_until_char(madi_file_check_stream(self), MADI_CHAR_DATA(until)));
}

madi_str_t *madi_pipe_read_until_charset(madi_obj_t *self, madi_charset_t *until) {
    return madi_file_check_read(
        self, text_alloc_from_file_until_charset(madi_file_check_stream(self), MADI_CHARSET_DATA(until)));
}

// bind all c funcs to madi equiv
void madi_pipe_lib_init(madi_vm_t *vm) {
    madi_obj_t *pipe = vm->t_pipe, *str = vm->t_str, *num = vm->t_num, *ch = vm->t_char, *charset = vm->t_charset;

    madi_global_set("Pipe", pipe);

    // update
    madi_obj_set_cfunc_cvoid(pipe, "close!", madi_pipe_close, NULL);
    madi_obj_set_cfunc_cvoid(pipe, "flush!", madi_pipe_flush, NULL);
    madi_obj_set_cfunc_cvoid(pipe, "_init!", madi_pipe_init, str, NULL);
    madi_obj_set_cfunc_cvoid(pipe, "open", madi_pipe_open, str, NULL);
    madi_obj_set_cfunc_cvoid(pipe, "write", madi_pipe_write, str, NULL);

    // info
    madi_obj_set_cfunc_creturn(pipe, "read", madi_pipe_read, num, NULL);
    madi_obj_set_cfunc_creturn(pipe, "read_all", madi_pipe_read_all, NULL);
    madi_obj_set_cfunc_creturn(pipe, "read_bytes", read_bytes_pipe, num, NULL);
    madi_obj_set_cfunc_creturn(pipe, "read_until", madi_file_read_until, str, NULL);
    madi_obj_set_cfunc_creturn(pipe, "read_until", madi_pipe_read_until_char, ch, NULL);
    madi_obj_set_cfunc_creturn(pipe, "read_until", madi_pipe_read_until_charset, charset, NULL);
}
