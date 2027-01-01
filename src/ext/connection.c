// Connections to databases and other servers, which can be encrypted at any moment. When to wait for what is up to
// stdlib/connection.madi
//
// The encryption is the one of libcurl, so that the updates of the computer also fix that. It gets a connection that's
// already there, and believes it's for a website. But it never sends a request, and only passes on bytes
#include "curl.h"
#include "lib.h"
#include "task.h"
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

enum { CHUNK = 64 * 1024 };

// type
typedef struct {
    struct madi_common o;
    struct addrinfo *addresses, *address; // All of them, and the next one to try
    int fd;
    bool is_open; // Since 0 is a file too
    bool has_ended;

    // While the encryption is agreed on inside of another protocol, libcurl has one end of a pipe instead of the
    // connection, and we have the other one
    bool has_pipe, is_inside;
    int pipe[2];
    CURLM *multi;
    CURL *easy;
    struct curl_slist *names;
    char error[CURL_ERROR_SIZE];
    char *input, *output;
    size_t input_at, input_length, output_at, output_length;
} madi_line_t;
#define LINE ((madi_line_t *)(self))

static void stop_encrypting(madi_line_t *line) {
    if (line->easy != NULL) {
        curl_multi_remove_handle(line->multi, line->easy);
        curl_easy_cleanup(line->easy);
        curl_slist_free_all(line->names);
    }

    if (line->multi != NULL)
        curl_multi_cleanup(line->multi);

    line->easy = NULL;
    line->multi = NULL;
    line->names = NULL;
}

static void hang_up(madi_line_t *line) {
    stop_encrypting(line);

    if (line->has_pipe)
        close(line->pipe[0]);

    if (line->is_inside)
        close(line->pipe[1]);

    line->has_pipe = line->is_inside = false;

    if (line->is_open)
        close(line->fd);

    line->is_open = false;
}

static void forget_addresses(madi_line_t *line) {
    if (line->addresses != NULL)
        freeaddrinfo(line->addresses);

    line->addresses = line->address = NULL;
}

static void free_line(madi_obj_t *self) {
    hang_up(LINE);
    forget_addresses(LINE);
    free(LINE->input);
    free(LINE->output);
}

static void check_open(madi_obj_t *self) {
    if (!LINE->is_open)
        madi_vm_raise_cstr(MADI_VM, "This connection is closed");
}

static madi_str_t *new_text(madi_vm_t *vm, const char *text) {
    return madi_str_new_from_cstr(vm, text);
}

// connect
static void look_up_line_str_int(madi_obj_t *self, madi_scope_t *local) {
    struct addrinfo wanted = {.ai_family = AF_UNSPEC, .ai_socktype = SOCK_STREAM};
    char port[32];

    snprintf(port, sizeof(port), "%d", MADI_NUM_TO_INDEX(MADI_ARG(1)));
    forget_addresses(LINE);

    int problem = getaddrinfo(MADI_STR_TO_CSTR(MADI_ARG(0)), port, &wanted, &LINE->addresses);

    if (problem != 0) {
        LINE->addresses = NULL;
        MADI_RETURN(new_text(MADI_VM, gai_strerror(problem)));
    }

    LINE->address = LINE->addresses;
    MADI_RETURN(MADI_NIL);
}

static int open_socket(const struct addrinfo *address) {
    int fd = socket(address->ai_family, address->ai_socktype, address->ai_protocol), yes = 1;

    if (fd == -1)
        return -1;

    // Programs that this one starts don't get it. A question is often only a few bytes, and shouldn't wait for more
    fcntl(fd, F_SETFD, FD_CLOEXEC);
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &yes, sizeof(yes));
    setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &yes, sizeof(yes));
#ifdef SO_NOSIGPIPE
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &yes, sizeof(yes));
#endif

    if (connect(fd, address->ai_addr, address->ai_addrlen) == -1 && errno != EINPROGRESS) {
        int err = errno;

        close(fd);
        errno = err;
        return -1;
    }

    return fd;
}

// Starts to connect to the next address. Returns True if that may work, what's wrong, or Nil if there's none left
static void try_next_line(madi_obj_t *self, madi_scope_t *local) {
    hang_up(LINE);

    if (LINE->address == NULL) {
        forget_addresses(LINE);
        MADI_RETURN(MADI_NIL);
    }

    LINE->fd = open_socket(LINE->address);
    LINE->address = LINE->address->ai_next;

    if (LINE->fd == -1)
        MADI_RETURN(new_text(MADI_VM, strerror(errno)));

    LINE->is_open = true;
    MADI_RETURN(MADI_TRUE);
}

// Once it can be written to. Returns what's wrong, or Nil
static void problem_line(madi_obj_t *self, madi_scope_t *local) {
    int problem = 0;
    socklen_t size = sizeof(problem);

    check_open(self);
    getsockopt(LINE->fd, SOL_SOCKET, SO_ERROR, &problem, &size);

    if (problem != 0)
        MADI_RETURN(new_text(MADI_VM, strerror(problem)));

    forget_addresses(LINE);
    MADI_RETURN(MADI_NIL);
}

// wait
// Gives whether it's ready for writing, or otherwise for reading, within so many seconds. Others go on in the meantime
static void wait_line_bool_num(madi_obj_t *self, madi_scope_t *local) {
    check_open(self);
    MADI_VM->wait_on = madi_task_new_watch(
        MADI_VM, LINE->fd, MADI_ARG(0) == MADI_TRUE ? POLLOUT : POLLIN, MADI_NUM_TO_DOUBLE(MADI_ARG(1)));
}

// The same, but nobody else goes on
static void wait_alone_line_bool_num(madi_obj_t *self, madi_scope_t *local) {
    struct pollfd fd = {.fd = LINE->fd, .events = MADI_ARG(0) == MADI_TRUE ? POLLOUT : POLLIN};
    double seconds = MADI_NUM_TO_DOUBLE(MADI_ARG(1));
    int limit = !(seconds > 0) ? 0 : seconds < 86400 ? (int)(seconds * 1000) + 1 : 86400 * 1000;

    check_open(self);
    fflush(stdout);
    MADI_RETURN(poll(&fd, 1, limit) > 0 ? MADI_TRUE : MADI_FALSE);
}

// encrypt
// Called by libcurl
static curl_socket_t give_socket(void *line, int purpose, void *address) {
    (void)purpose;
    (void)address;

    madi_line_t *self = line;

    return self->has_pipe ? self->pipe[0] : self->fd;
}

static int keep_connected(void *line, curl_socket_t fd, int purpose) {
    (void)line;
    (void)fd;
    (void)purpose;
    return CURL_SOCKOPT_ALREADY_CONNECTED;
}

// It's ours, and closed in hang_up
static int leave_open(void *line, curl_socket_t fd) {
    (void)line;
    (void)fd;
    return 0;
}

static void open_pipe(madi_line_t *line) {
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, line->pipe) == -1)
        madi_vm_raise_errno(MADI_VM_OF(line));

    line->has_pipe = line->is_inside = true;

    for (int i = 0; i < 2; i++) {
        fcntl(line->pipe[i], F_SETFD, FD_CLOEXEC);
        fcntl(line->pipe[i], F_SETFL, fcntl(line->pipe[i], F_GETFL) | O_NONBLOCK);
    }
}

// Begins to encrypt, with the address as in https://db.example.com:5432/, where that name is, as in
// db.example.com:5432:127.0.0.1 or '', a file with the certificates to trust or '', and whether to check anything.
// The name of the server is looked up already, and libcurl would do it again otherwise. The last one says whether
// what both sides agree on goes inside of another protocol, where give and get pass it on
static void encrypt_line_str_str_str_bool_bool(madi_obj_t *self, madi_scope_t *local) {
    check_open(self);

    if (LINE->easy != NULL)
        madi_vm_raise_cstr(MADI_VM, "This connection is encrypted already");

    if (LINE->input_length > LINE->input_at)
        madi_vm_raise_cstr(MADI_VM,
                           "The server said something before the encryption, which someone else could have added");

    const char *problem = madi_curl_load();

    if (problem != NULL)
        madi_vm_raise_cstr(MADI_VM, problem);

    if ((LINE->multi = curl_multi_init()) == NULL || (LINE->easy = curl_easy_init()) == NULL)
        BUG("Out of memory");

    const char *where = MADI_STR_TO_CSTR(MADI_ARG(1)), *trusted = MADI_STR_TO_CSTR(MADI_ARG(2));
    long checks = MADI_ARG(3) == MADI_TRUE;

    LINE->error[0] = '\0';
    curl_easy_setopt(LINE->easy, CURLOPT_URL, MADI_STR_TO_CSTR(MADI_ARG(0)));
    curl_easy_setopt(LINE->easy, CURLOPT_CONNECT_ONLY, 1L);
    curl_easy_setopt(LINE->easy, CURLOPT_PROXY, "");
    curl_easy_setopt(LINE->easy, CURLOPT_ERRORBUFFER, LINE->error);

    // Otherwise it says that it talks HTTP, and Postgres hangs up
    curl_easy_setopt(LINE->easy, CURLOPT_SSL_ENABLE_ALPN, 0L);
    curl_easy_setopt(LINE->easy, CURLOPT_SSL_VERIFYPEER, checks);
    curl_easy_setopt(LINE->easy, CURLOPT_SSL_VERIFYHOST, checks * 2);
    curl_easy_setopt(LINE->easy, CURLOPT_OPENSOCKETDATA, LINE);
    curl_easy_setopt(LINE->easy, CURLOPT_OPENSOCKETFUNCTION, give_socket);
    curl_easy_setopt(LINE->easy, CURLOPT_SOCKOPTFUNCTION, keep_connected);
    curl_easy_setopt(LINE->easy, CURLOPT_CLOSESOCKETFUNCTION, leave_open);

    if (MADI_ARG(4) == MADI_TRUE) {
        open_pipe(LINE);

        // With a newer version, the server would still say something afterwards
        curl_easy_setopt(LINE->easy, CURLOPT_SSLVERSION, (long)CURL_SSLVERSION_MAX_TLSv1_2);
    }

    if (*where != '\0') {
        LINE->names = curl_slist_append(NULL, where);
        curl_easy_setopt(LINE->easy, CURLOPT_RESOLVE, LINE->names);
    }

    if (*trusted != '\0')
        curl_easy_setopt(LINE->easy, CURLOPT_CAINFO, trusted);

    if (curl_multi_add_handle(LINE->multi, LINE->easy) != CURLM_OK)
        BUG("Cannot start to encrypt");

    MADI_RETURN(self);
}

// Goes on with that. Returns True once it's done, False if it has to wait, or what's wrong
static void go_on_line(madi_obj_t *self, madi_scope_t *local) {
    int running = 0, left = 0;

    check_open(self);

    if (LINE->easy == NULL)
        madi_vm_raise_cstr(MADI_VM, "This connection isn't encrypted");

    curl_multi_perform(LINE->multi, &running);

    CURLMsg *message = curl_multi_info_read(LINE->multi, &left);

    if (message == NULL || message->msg != CURLMSG_DONE)
        MADI_RETURN(MADI_FALSE);

    CURLcode code = message->data.result;

    if (code == CURLE_OK)
        MADI_RETURN(MADI_TRUE);

    madi_str_t *problem = new_text(MADI_VM, LINE->error[0] != '\0' ? LINE->error : curl_easy_strerror(code));

    hang_up(LINE);
    MADI_RETURN(problem);
}

static void check_inside(madi_obj_t *self) {
    check_open(self);

    if (!LINE->is_inside)
        madi_vm_raise_cstr(MADI_VM, "This connection isn't being encrypted inside of another protocol");
}

// What libcurl wants to tell the server, or ''
static void give_line(madi_obj_t *self, madi_scope_t *local) {
    check_inside(self);

    char data[CHUNK];
    ssize_t length = recv(LINE->pipe[1], data, sizeof(data), 0);

    MADI_RETURN(madi_str_new_from_data(MADI_VM, data, length > 0 ? (int)length : 0));
}

// What the server answered to that
static void get_line_str(madi_obj_t *self, madi_scope_t *local) {
    vec_t *text = MADI_SEQ_DATA(MADI_ARG(0));
    size_t size = (size_t)VEC_COUNT(text);

    check_inside(self);

    if (size > 0 && send(LINE->pipe[1], text->first, size, 0) != (ssize_t)size)
        madi_vm_raise_cstr(MADI_VM, "The server said too much while agreeing on the encryption");

    MADI_RETURN(self);
}

// From here on it's as if the connection had been encrypted right away. What libcurl knows by the number of the pipe is
// the connection now
static void end_inside_line(madi_obj_t *self, madi_scope_t *local) {
    check_inside(self);

    struct pollfd ends[] = {{.fd = LINE->pipe[0], .events = POLLIN}, {.fd = LINE->pipe[1], .events = POLLIN}};

    if (poll(ends, 2, 0) != 0)
        madi_vm_raise_cstr(MADI_VM, "The server said something after the encryption was agreed on");

    if (dup2(LINE->fd, LINE->pipe[0]) == -1)
        madi_vm_raise_errno(MADI_VM);

    fcntl(LINE->pipe[0], F_SETFD, FD_CLOEXEC);
    close(LINE->pipe[1]);
    LINE->is_inside = false;
    MADI_RETURN(MADI_NIL);
}

// read
// Leaves room for another CHUNK at the end
static void make_room(madi_line_t *line) {
    size_t left = line->input_length - line->input_at;

    if (left > 0 && line->input_at > 0)
        memmove(line->input, line->input + line->input_at, left);

    line->input_at = 0;
    line->input_length = left;
    line->input = realloc(line->input, left + CHUNK);

    if (line->input == NULL)
        BUG("Out of memory");
}

// Whether that went wrong because the other side is gone. libcurl doesn't say it, and how it's called depends on
// whether it shows while sending or while reading. New versions also send nothing anymore once they know that the other
// side won't, when the connection itself still looks fine. This skips what's left, since nobody can go on with it
// anyway
static bool is_gone(madi_line_t *line) {
    struct pollfd one = {.fd = line->fd, .events = POLLOUT};
    char left[1024];
    ssize_t length = 0;

    if (line->has_ended || (poll(&one, 1, 0) > 0 && (one.revents & (POLLHUP | POLLERR)) != 0))
        return true;

    for (int i = 0; i < 1024; i++) {
        length = recv(line->fd, left, sizeof(left), 0);

        if (length <= 0)
            break;
    }

    return length == 0 || (length == -1 && (errno == ECONNRESET || errno == EPIPE));
}

// What's left of an answer would look like the next one, so nobody can go on with it
static noreturn void raise_broke(madi_obj_t *self, madi_scope_t *local, const char *problem) {
    madi_str_t *text = new_text(MADI_VM, problem);

    madi_scope_stack_push(local, MADI_OBJ(text));
    hang_up(LINE);
    madi_vm_raise_cstr(MADI_VM, "The connection broke: %s", text);
}

// Returns how many bytes there are, 0 at the end, or -1 if nothing is there yet. Otherwise problem is what's wrong
static ssize_t receive(madi_line_t *line, char *to, const char **problem) {
    if (line->easy != NULL && !line->is_inside) {
        size_t length = 0;
        CURLcode code = curl_easy_recv(line->easy, to, CHUNK, &length);

        if (code == CURLE_OK)
            return (ssize_t)length;

        if (code == CURLE_AGAIN)
            return -1;

        // Many servers hang up without a goodbye. Some libraries say that it ended then, and others that it broke
        char next;

        if (recv(line->fd, &next, 1, MSG_PEEK) == 0)
            return 0;

        *problem = curl_easy_strerror(code);
        return -1;
    }

    ssize_t length = recv(line->fd, to, CHUNK, 0);

    if (length == -1 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)
        *problem = strerror(errno);

    return length;
}

// Takes in what has arrived. Returns False if that was nothing yet, and Nil if the other side is gone
static void receive_line(madi_obj_t *self, madi_scope_t *local) {
    const char *problem = NULL;
    bool is_first = true;

    check_open(self);

    // Some of what's encrypted can be in libcurl already, where poll doesn't see it. So this goes on until there's
    // nothing, but not for so long that others never get a turn
    for (int i = 0; i < 16 && !LINE->has_ended; i++) {
        make_room(LINE);

        ssize_t length = receive(LINE, LINE->input + LINE->input_length, &problem);

        if (problem != NULL) {
            if (is_gone(LINE))
                MADI_RETURN(MADI_NIL);

            raise_broke(self, local, problem);
        }

        if (length < 0)
            break;

        LINE->input_length += (size_t)length;
        LINE->has_ended = length == 0;
        is_first = false;
    }

    MADI_RETURN(is_first ? MADI_FALSE : MADI_TRUE);
}

static void ended_line(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(LINE->has_ended ? MADI_TRUE : MADI_FALSE);
}

static void held_line(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(madi_num_new_from_int(MADI_VM, (int64_t)(LINE->input_length - LINE->input_at)));
}

static madi_str_t *take(madi_obj_t *self, size_t count) {
    madi_str_t *result = madi_str_new_from_data(MADI_VM, count > 0 ? LINE->input + LINE->input_at : "", (int)count);

    LINE->input_at += count;
    return result;
}

// That many bytes, or Nil if there are fewer
static void take_line_int(madi_obj_t *self, madi_scope_t *local) {
    int64_t count = MADI_NUM(MADI_ARG(0))->data.i;

    if (count < 0)
        madi_vm_raise_cstr(MADI_VM, "Cannot read fewer than 0 bytes");

    if ((uint64_t)count > LINE->input_length - LINE->input_at)
        MADI_RETURN(MADI_NIL);

    MADI_RETURN(take(self, (size_t)count));
}

// Up to the end of the line, which it skips, or Nil if that isn't there yet
static void take_line_line(madi_obj_t *self, madi_scope_t *local) {
    size_t length = LINE->input_length - LINE->input_at;
    const char *from = LINE->input + LINE->input_at, *end = length == 0 ? NULL : memchr(from, '\n', length);

    if (end == NULL)
        MADI_RETURN(MADI_NIL);

    size_t size = (size_t)(end - from), skipped = size > 0 && end[-1] == '\r' ? 2 : 1;
    madi_str_t *result = take(self, size + 1 - skipped);

    LINE->input_at += skipped;
    MADI_RETURN(result);
}

// write
static void add_line_str(madi_obj_t *self, madi_scope_t *local) {
    vec_t *text = MADI_SEQ_DATA(MADI_ARG(0));
    size_t size = (size_t)VEC_COUNT(text), left = LINE->output_length - LINE->output_at;

    check_open(self);

    if (left > 0 && LINE->output_at > 0)
        memmove(LINE->output, LINE->output + LINE->output_at, left);

    LINE->output_at = 0;
    LINE->output_length = left + size;
    LINE->output = realloc(LINE->output, left + size + 1);

    if (LINE->output == NULL)
        BUG("Out of memory");

    if (size > 0)
        memcpy(LINE->output + left, text->first, size);

    MADI_RETURN(self);
}

static ssize_t send_some(madi_line_t *line, const char *from, size_t count, const char **problem) {
    if (line->easy != NULL && !line->is_inside) {
        size_t length = 0;
        CURLcode code = curl_easy_send(line->easy, from, count, &length);

        if (code == CURLE_OK)
            return (ssize_t)length;

        if (code != CURLE_AGAIN)
            *problem = curl_easy_strerror(code);

        return -1;
    }

#ifdef MSG_NOSIGNAL
    int flags = MSG_NOSIGNAL;
#else
    int flags = 0;
#endif
    ssize_t length = send(line->fd, from, count, flags);

    if (length == -1 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)
        *problem = strerror(errno);

    return length;
}

// Sends as much as it takes, and returns whether that was everything, or Nil if the other side is gone
static void send_line(madi_obj_t *self, madi_scope_t *local) {
    const char *problem = NULL;

    check_open(self);

    while (LINE->output_at < LINE->output_length) {
        ssize_t length =
            send_some(LINE, LINE->output + LINE->output_at, LINE->output_length - LINE->output_at, &problem);

        if (problem != NULL) {
            if (is_gone(LINE))
                MADI_RETURN(MADI_NIL);

            raise_broke(self, local, problem);
        }

        if (length < 0)
            MADI_RETURN(MADI_FALSE);

        LINE->output_at += (size_t)length;
    }

    MADI_RETURN(MADI_TRUE);
}

static void close_line(madi_obj_t *self, madi_scope_t *local) {
    hang_up(LINE);
    forget_addresses(LINE);
    MADI_RETURN(MADI_NIL);
}

static void open_question_line(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(LINE->is_open ? MADI_TRUE : MADI_FALSE);
}

static void encrypted_question_line(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(LINE->easy != NULL ? MADI_TRUE : MADI_FALSE);
}

void madi_connection_libinit(madi_vm_t *vm) {
    madi_obj_t *line = madi_obj_alloc_type(vm->t_obj, sizeof(madi_line_t));
    madi_obj_t *str = vm->t_str, *integer = vm->t_int, *boolean = vm->t_bool;

    madi_obj_set_free_func(line, free_line);
    madi_global_set("ConnectionLine", line);
    madi_obj_set_cfunc_madi(line, "look_up", look_up_line_str_int, str, integer, NULL);
    madi_obj_set_cfunc_madi(line, "try_next", try_next_line, NULL);
    madi_obj_set_cfunc_madi(line, "problem", problem_line, NULL);
    madi_obj_set_cfunc_madi(line, "wait", wait_line_bool_num, boolean, vm->t_num, NULL);
    madi_obj_set_cfunc_madi(line, "wait_alone", wait_alone_line_bool_num, boolean, vm->t_num, NULL);
    madi_obj_set_cfunc_madi(line, "encrypt", encrypt_line_str_str_str_bool_bool, str, str, str, boolean, boolean, NULL);
    madi_obj_set_cfunc_madi(line, "go_on", go_on_line, NULL);
    madi_obj_set_cfunc_madi(line, "give", give_line, NULL);
    madi_obj_set_cfunc_madi(line, "get", get_line_str, str, NULL);
    madi_obj_set_cfunc_madi(line, "end_inside", end_inside_line, NULL);
    madi_obj_set_cfunc_madi(line, "receive", receive_line, NULL);
    madi_obj_set_cfunc_madi(line, "ended?", ended_line, NULL);
    madi_obj_set_cfunc_madi(line, "held", held_line, NULL);
    madi_obj_set_cfunc_madi(line, "take", take_line_int, integer, NULL);
    madi_obj_set_cfunc_madi(line, "take_line", take_line_line, NULL);
    madi_obj_set_cfunc_madi(line, "add", add_line_str, str, NULL);
    madi_obj_set_cfunc_madi(line, "send", send_line, NULL);
    madi_obj_set_cfunc_madi(line, "close", close_line, NULL);
    madi_obj_set_cfunc_madi(line, "open?", open_question_line, NULL);
    madi_obj_set_cfunc_madi(line, "encrypted?", encrypted_question_line, NULL);
}
