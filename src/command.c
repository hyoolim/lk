// Starts programs, and reads and writes what goes through their pipes. When to do which is up to stdlib/command.madi
#include "command.h"
#include "lib.h"
#include "task.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

enum { CHUNK = 64 * 1024 };

// Where what a program prints goes: where that of this one does, here, or here with its errors in between
enum { SHOWN, APART, TOGETHER };

// type
// 0 is what the program reads, 1 what it prints and 2 its errors, each -1 if it's closed
typedef struct {
    struct madi_common o;
    int fds[3];
    pid_t child; // 0 once it has ended
    int status;
    char *input;
    size_t input_length, input_at;
} madi_process_t;
#define PROCESS ((madi_process_t *)(self))

static void close_one(int *fd) {
    if (*fd >= 0)
        close(*fd);

    *fd = -1;
}

// A program that nobody waits for anymore, as after within, doesn't go on alone
static void free_process(madi_obj_t *self) {
    if (PROCESS->child > 0) {
        kill(PROCESS->child, SIGKILL);

        while (waitpid(PROCESS->child, NULL, 0) == -1 && errno == EINTR) {
        }

        for (int i = 0; i < 3; i++)
            close_one(&PROCESS->fds[i]);
    }

    free(PROCESS->input);
}

// new
static void *alloc(size_t size) {
    void *result = calloc(1, size);

    if (result == NULL)
        BUG("Out of memory");

    return result;
}

static char *copy_text(madi_obj_t *text) {
    size_t length = (size_t)VEC_COUNT(MADI_SEQ_DATA(text));
    char *result = alloc(length + 1);

    memcpy(result, MADI_STR_TO_CSTR(text), length);
    return result;
}

static void free_texts(char **texts) {
    for (char **t = texts; *t != NULL; t++)
        free(*t);

    free(texts);
}

// Ends with NULL
static char **copy_texts(madi_obj_t *list) {
    vec_t *from = MADI_SEQ_DATA(list);
    char **result = alloc(sizeof(char *) * (size_t)(VEC_COUNT(from) + 1));

    for (int i = 0; i < VEC_COUNT(from); i++)
        result[i] = copy_text(MADI_OBJ(vec_ptr_get(from, i)));

    return result;
}

// Ours, but with the NAME=value in changes in place of those with the same name
static char **mix_environment(char **changes) {
    size_t count = 0;

    for (char **e = environ; *e != NULL; e++)
        count++;

    for (char **c = changes; *c != NULL; c++)
        count++;

    char **result = alloc(sizeof(char *) * (count + 1));
    size_t at = 0;

    for (char **e = environ; *e != NULL; e++) {
        bool is_changed = false;

        for (char **c = changes; *c != NULL; c++) {
            size_t name = strcspn(*c, "=") + 1;

            is_changed = is_changed || strncmp(*e, *c, name) == 0;
        }

        if (!is_changed)
            result[at++] = *e;
    }

    for (char **c = changes; *c != NULL; c++)
        result[at++] = *c;

    return result;
}

// Other programs that are started don't get these. The numbers from 0 to 2 are for the streams of the program, which
// could be free if ours were closed
static bool open_pipe(int fds[2]) {
    if (pipe(fds) != 0) {
        fds[0] = fds[1] = -1;
        return false;
    }

    for (int i = 0; i < 2; i++) {
        int fd = fcntl(fds[i], F_DUPFD_CLOEXEC, 3);
        int err = errno;

        close(fds[i]);
        fds[i] = fd;

        if (fd == -1) {
            close_one(&fds[1]);
            close_one(&fds[0]);
            errno = err;
            return false;
        }
    }

    return true;
}

// Never returns. Whatever goes wrong here goes to the one who started it, as a number
static noreturn void become(char **args, char **env, const char *folder, int streams[3], int problem) {
    int err = 0;

    for (int i = 0; i < 3 && err == 0; i++) {
        if (streams[i] >= 0 && dup2(streams[i], i) == -1)
            err = errno;
    }

    if (err == 0 && *folder != '\0' && chdir(folder) != 0)
        err = -errno;

    if (err == 0) {
        signal(SIGPIPE, SIG_DFL);
        environ = env;
        execvp(args[0], args);
        err = errno;
    }

    while (write(problem, &err, sizeof(err)) == -1 && errno == EINTR) {
    }

    _exit(127);
}

// Starts a program with its arguments, the folder it runs in or '', a list of NAME=value, its input, and where what
// it prints goes. If that's not here, it also reads what this program does
static void start_vm(madi_obj_t *self, madi_scope_t *local) {
    int mode = MADI_NUM_TO_INDEX(MADI_ARG(4));
    int pipes[4][2] = {{-1, -1}, {-1, -1}, {-1, -1}, {-1, -1}};
    int err = 0;

    for (int i = mode == SHOWN ? 3 : 0; i < 4 && err == 0; i++) {
        if (!(i == 2 && mode == TOGETHER) && !open_pipe(pipes[i]))
            err = errno;
    }

    char **args = copy_texts(MADI_ARG(0));
    char **changes = copy_texts(MADI_ARG(2));
    char **env = mix_environment(changes);
    char *folder = copy_text(MADI_ARG(1));
    pid_t child = -1;

    // What's waiting to be written comes before what the program prints
    fflush(NULL);

    if (err == 0 && (child = fork()) == 0) {
        int streams[3] = {pipes[0][0], pipes[1][1], pipes[mode == TOGETHER ? 1 : 2][1]};

        become(args, env, folder, streams, pipes[3][1]);
    }

    if (err == 0 && child == -1)
        err = errno;

    free_texts(args);
    free_texts(changes);
    free(env);
    free(folder);
    close_one(&pipes[0][0]);
    close_one(&pipes[1][1]);
    close_one(&pipes[2][1]);
    close_one(&pipes[3][1]);

    // Closes by itself once the program runs
    if (err == 0) {
        while (read(pipes[3][0], &err, sizeof(err)) == -1 && errno == EINTR) {
        }

        if (err != 0) {
            while (waitpid(child, NULL, 0) == -1 && errno == EINTR) {
            }
        }
    }

    close_one(&pipes[3][0]);

    if (err != 0) {
        close_one(&pipes[0][1]);
        close_one(&pipes[1][0]);
        close_one(&pipes[2][0]);

        madi_obj_t *what = err < 0 ? MADI_ARG(1) : vec_ptr_get(MADI_SEQ_DATA(MADI_ARG(0)), 0);

        madi_vm_raise_cstr(MADI_VM,
                           "Cannot %s %s: %s",
                           madi_str_new_from_cstr(MADI_VM, err < 0 ? "run something in" : "run"),
                           what,
                           madi_str_new_from_cstr(MADI_VM, strerror(abs(err))));
    }

    madi_obj_t *result = madi_obj_alloc(MADI_VM->t_process);
    madi_process_t *p = (madi_process_t *)result;

    p->child = child;
    p->fds[0] = pipes[0][1];
    p->fds[1] = pipes[1][0];
    p->fds[2] = pipes[2][0];

    for (int i = 0; i < 3; i++) {
        if (p->fds[i] >= 0)
            fcntl(p->fds[i], F_SETFL, fcntl(p->fds[i], F_GETFL) | O_NONBLOCK);
    }

    p->input = copy_text(MADI_ARG(3));
    p->input_length = (size_t)VEC_COUNT(MADI_SEQ_DATA(MADI_ARG(3)));
    MADI_RETURN(result);
}

// update
static int *get_fd(madi_obj_t *self, madi_obj_t *which) {
    int i = MADI_NUM_TO_INDEX(which);

    if (i < 0 || i > 2)
        madi_vm_raise_cstr(MADI_VM, "A program has the streams 0, 1 and 2");

    return &PROCESS->fds[i];
}

// Gives True once the stream is ready, or False after so many seconds. Others can go on in the meantime
static void wait_process(madi_obj_t *self, madi_scope_t *local) {
    int fd = *get_fd(self, MADI_ARG(0));

    if (fd < 0)
        MADI_RETURN(MADI_TRUE);

    MADI_VM->wait_on = madi_task_new_watch(
        MADI_VM, fd, MADI_NUM_TO_INDEX(MADI_ARG(0)) == 0 ? POLLOUT : POLLIN, MADI_NUM_TO_DOUBLE(MADI_ARG(1)));
}

// What's there now, or Nil at the end
static void read_process(madi_obj_t *self, madi_scope_t *local) {
    int *fd = get_fd(self, MADI_ARG(0));
    char data[CHUNK];
    ssize_t length = *fd < 0 ? 0 : read(*fd, data, sizeof(data));

    if (length > 0)
        MADI_RETURN(madi_str_new_from_data(MADI_VM, data, (int)length));

    if (length < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR))
        MADI_RETURN(madi_str_new(MADI_VM));

    if (length < 0)
        madi_vm_raise_errno(MADI_VM);

    close_one(fd);
    MADI_RETURN(MADI_NIL);
}

// Writes as much of the input as it takes, and gives whether there's more
static void write_process(madi_obj_t *self, madi_scope_t *local) {
    int *fd = &PROCESS->fds[0];

    if (*fd >= 0 && PROCESS->input_at < PROCESS->input_length) {
        struct sigaction ignored = {.sa_handler = SIG_IGN}, old;

        // It may have ended without reading all of it, which is fine and shouldn't end this program
        sigaction(SIGPIPE, &ignored, &old);
        ssize_t length = write(*fd, PROCESS->input + PROCESS->input_at, PROCESS->input_length - PROCESS->input_at);
        int err = errno;

        sigaction(SIGPIPE, &old, NULL);

        if (length > 0)
            PROCESS->input_at += (size_t)length;

        if (length >= 0 || err == EAGAIN || err == EWOULDBLOCK || err == EINTR) {
            if (PROCESS->input_at < PROCESS->input_length)
                MADI_RETURN(MADI_TRUE);
        }
    }

    close_one(fd);
    MADI_RETURN(MADI_FALSE);
}

static void kill_process(madi_obj_t *self, madi_scope_t *local) {
    if (PROCESS->child > 0)
        kill(PROCESS->child, SIGKILL);

    // Something that it started could still have them
    for (int i = 0; i < 3; i++)
        close_one(&PROCESS->fds[i]);

    MADI_RETURN(self);
}

// The exit status, or Nil while it runs. When a signal ended it, that's 128 plus the signal, like in a shell
static void status_process(madi_obj_t *self, madi_scope_t *local) {
    if (PROCESS->child > 0) {
        int status;
        pid_t ended = waitpid(PROCESS->child, &status, WNOHANG);

        if (ended == 0 || (ended == -1 && errno == EINTR))
            MADI_RETURN(MADI_NIL);

        // VirtualMachine.wait can have taken it
        PROCESS->status = ended == -1 ? 0 : WIFSIGNALED(status) ? 128 + WTERMSIG(status) : WEXITSTATUS(status);
        PROCESS->child = 0;

        for (int i = 0; i < 3; i++)
            close_one(&PROCESS->fds[i]);
    }

    MADI_RETURN(madi_num_new_from_int(MADI_VM, PROCESS->status));
}

// bind all c funcs to madi equiv
void madi_command_lib_init(madi_vm_t *vm) {
    madi_obj_t *process = vm->t_process = madi_obj_alloc_type(vm->t_obj, sizeof(madi_process_t));
    madi_obj_t *str = vm->t_str, *num = vm->t_num, *list = vm->t_list;

    // Those of the type itself, which isn't a program
    for (int i = 0; i < 3; i++)
        ((madi_process_t *)process)->fds[i] = -1;

    madi_obj_set_free_func(process, free_process);
    madi_obj_set_cfunc_madi(vm->t_vm, "start program", start_vm, list, str, list, str, num, NULL);
    madi_obj_set_cfunc_madi(process, "wait", wait_process, num, num, NULL);
    madi_obj_set_cfunc_madi(process, "read", read_process, num, NULL);
    madi_obj_set_cfunc_madi(process, "write", write_process, NULL);
    madi_obj_set_cfunc_madi(process, "kill", kill_process, NULL);
    madi_obj_set_cfunc_madi(process, "status", status_process, NULL);
}
