#include "lib.h"
#include <errno.h>
#include <sys/wait.h>
#include <unistd.h>

// type
static void close_pipe_fd(void *ptr) {
    pclose((FILE *)ptr);
}

void lk_pipe_type_init(lk_vm_t *vm) {
    vm->t_pipe = lk_obj_alloc_type(vm->t_obj, sizeof(lk_obj_t));
}

// update
void lk_pipe_close(lk_obj_t *self) {
    FILE *fd = lk_file_get_stream(self);

    if (fd != NULL) {
        // It's closed even if that fails, and can't be closed again
        LK_CPTR(lk_obj_get_value_by_cstr(self, "fd"))->ptr = NULL;

        int status = pclose(fd);

        if (status == -1)
            lk_vm_raise_errno(VM);

        if (status != 0) {
            char how[40];

            if (WIFSIGNALED(status))
                snprintf(how, sizeof(how), "was stopped by signal %i", WTERMSIG(status));

            else
                snprintf(how, sizeof(how), "failed with status %i", WEXITSTATUS(status));

            lk_vm_raise_cstr(VM, "The command of the pipe %s", lk_str_new_from_cstr(VM, how));
        }
    }
}

void lk_pipe_flush(lk_obj_t *self) {
    FILE *stream = lk_file_get_stream(self);

    if (stream != NULL && fflush(stream) != 0)
        lk_vm_raise_errno(VM);
}

void lk_pipe_init(lk_obj_t *self, lk_str_t *cmd) {
    lk_obj_set_slot_by_cstr(self, "cmd", NULL, LK_OBJ(cmd));
}

void lk_pipe_open(lk_obj_t *self, lk_str_t *mode) {
    lk_obj_t *cmd = lk_obj_get_value_by_cstr(self, "cmd");
    FILE *fd;

    if (cmd == NULL || !LK_OBJ_ISTYPE(cmd, VM->t_str))
        lk_vm_raise_cstr(VM, "Cannot open a pipe without a command");

    if (lk_file_get_stream(self) != NULL)
        lk_vm_raise_cstr(VM, "Cannot open something that's already open");

    fd = popen(CSTRING(cmd), CSTRING(mode));

    if (fd == NULL)
        lk_vm_raise_errno(VM);

    lk_obj_set_slot_by_cstr(self, "fd", NULL, LK_OBJ(lk_cptr_new(VM, fd, close_pipe_fd)));
}

void lk_pipe_write_str(lk_obj_t *self, lk_str_t *text) {
    if (!vec_print_tostream(VEC(text), lk_file_check_stream(self)))
        lk_vm_raise_errno(VM);
}

// info
lk_str_t *lk_pipe_read_num(lk_obj_t *self, lk_num_t *length) {
    return lk_file_check_read(
        self, text_alloc_from_file_with_length(lk_file_check_stream(self), lk_file_check_length(length)));
}

static lk_str_t *read_bytes_pipe(lk_obj_t *self, lk_num_t *length) {
    return lk_file_check_read(
        self, vec_str_alloc_from_file_with_length(lk_file_check_stream(self), lk_file_check_length(length)));
}

lk_str_t *lk_pipe_read_all(lk_obj_t *self) {
    return lk_file_check_read(self, vec_str_alloc_from_file(lk_file_check_stream(self)));
}

lk_str_t *lk_pipe_read_until_char(lk_obj_t *self, lk_char_t *until) {
    return lk_file_check_read(self, text_alloc_from_file_until_char(lk_file_check_stream(self), CHAR(until)));
}

lk_str_t *lk_pipe_read_until_charset(lk_obj_t *self, lk_charset_t *until) {
    return lk_file_check_read(self, text_alloc_from_file_until_charset(lk_file_check_stream(self), CHARSET(until)));
}

// bind all c funcs to madi equiv
void lk_pipe_lib_init(lk_vm_t *vm) {
    lk_obj_t *pipe = vm->t_pipe, *str = vm->t_str, *num = vm->t_num, *ch = vm->t_char, *charset = vm->t_charset;

    lk_global_set("Pipe", pipe);

    // update
    lk_obj_set_cfunc_cvoid(pipe, "close!", lk_pipe_close, NULL);
    lk_obj_set_cfunc_cvoid(pipe, "flush!", lk_pipe_flush, NULL);
    lk_obj_set_cfunc_cvoid(pipe, "init!", lk_pipe_init, str, NULL);
    lk_obj_set_cfunc_cvoid(pipe, "open", lk_pipe_open, str, NULL);
    lk_obj_set_cfunc_cvoid(pipe, "write", lk_pipe_write_str, str, NULL);

    // info
    lk_obj_set_cfunc_creturn(pipe, "read", lk_pipe_read_num, num, NULL);
    lk_obj_set_cfunc_creturn(pipe, "readAll", lk_pipe_read_all, NULL);
    lk_obj_set_cfunc_creturn(pipe, "readBytes", read_bytes_pipe, num, NULL);
    lk_obj_set_cfunc_creturn(pipe, "readUntil", lk_pipe_read_until_char, ch, NULL);
    lk_obj_set_cfunc_creturn(pipe, "readUntil", lk_pipe_read_until_charset, charset, NULL);
}
