// Takes requests from browsers and sends replies, for many of them at once. What to reply is up to
// stdlib/replay/serve.madi
#include "server.h"
#include "http.h"
#include "lib.h"
#include "task.h"
#include "text.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <signal.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

// Elsewhere the socket has SO_NOSIGPIPE
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

enum {
    MAX_HEAD = 64 * 1024,
    MAX_BODY = 10 * 1024 * 1024,
    MAX_VISITORS = 1000, // Others wait in the queue of the system
    CHUNK = 64 * 1024,
    MAX_READ_AT_ONCE = 1024 * 1024 // Then it's the turn of the others
};
static const double SECONDS_TO_ASK = 30, SECONDS_BETWEEN = 60, SECONDS_TO_TAKE = 60;

// type
struct buffer {
    char *data;
    size_t size, capacity;
};

struct visitor {
    int64_t id; // Of the request
    int fd;
    enum { VISITOR_ASKS, VISITOR_WAITS, VISITOR_TAKES } state;
    struct buffer in, out;
    size_t out_at;
    struct http_head head;
    struct http_chunks chunks;
    bool has_head, is_head, is_kept, is_done, is_leaving;
    bool has_more; // What comes after its last request is here already
    double until;
    int file; // -1 without one. It's sent after what's in out
    int64_t file_left;
    struct visitor *next;
};

struct server {
    int fd, port;
    int64_t last_id;
    double rests_until; // When there were too many open files
    struct visitor *first;
    struct pollfd *polled;
    size_t capacity;
};

typedef struct {
    struct madi_common o;
    struct server *server;
} madi_server_t;

#define SERVER(self) (((madi_server_t *)(self))->server)

// Tells the server to stop, see on_signal
static int stop_pipe[2] = {-1, -1};

static double now(void) {
    struct timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

static void add_data(struct buffer *to, const char *data, size_t size) {
    if (size > to->capacity - to->size) {
        size_t capacity = to->capacity < 512 ? 1024 : to->capacity * 2;

        while (capacity - to->size < size)
            capacity *= 2;

        to->data = realloc(to->data, capacity);
        to->capacity = capacity;

        if (to->data == NULL)
            BUG("Out of memory");
    }

    if (size > 0)
        memcpy(to->data + to->size, data, size);

    to->size += size;
}

static void remove_first(struct buffer *from, size_t size) {
    from->size -= size;

    if (from->size > 0)
        memmove(from->data, from->data + size, from->size);

    // One big upload shouldn't take memory for as long as someone looks at a page
    if (from->size == 0 && from->capacity > CHUNK) {
        free(from->data);
        *from = (struct buffer){0};
    }
}

static void close_file(struct visitor *v) {
    if (v->file >= 0)
        close(v->file);

    v->file = -1;
    v->file_left = 0;
}

static void free_visitor(struct visitor *v) {
    close(v->fd);
    close_file(v);
    free(v->in.data);
    free(v->out.data);
    free(v);
}

static void close_server(struct server *s) {
    if (s->fd >= 0)
        close(s->fd);

    s->fd = -1;

    while (s->first != NULL) {
        struct visitor *v = s->first;

        s->first = v->next;
        free_visitor(v);
    }
}

static void free_server(madi_obj_t *self) {
    if (SERVER(self) != NULL) {
        close_server(SERVER(self));
        free(SERVER(self)->polled);
        free(SERVER(self));
    }
}

static void set_nonblocking(int fd) {
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
    fcntl(fd, F_SETFD, FD_CLOEXEC);
}

static void on_signal(int number) {
    int err = errno;

    (void)number;

    // It only fails if there's one to read already
    if (write(stop_pipe[1], "", 1) < 0)
        errno = err;

    errno = err;
}

// Lets wait say so when someone presses Ctrl-C or the system wants it to end
static void take_signals_server(madi_obj_t *self) {
    madi_isolate_refuse(MADI_VM, "wait for visitors");

    if (stop_pipe[0] >= 0 || pipe(stop_pipe) == -1)
        return;

    set_nonblocking(stop_pipe[0]);
    set_nonblocking(stop_pipe[1]);

    // The second one ends the program right away, in case it's busy
    struct sigaction action = {.sa_handler = on_signal, .sa_flags = SA_RESETHAND};

    sigaction(SIGINT, &action, NULL);
    sigaction(SIGTERM, &action, NULL);
}

// Starts to send what's in out. The ones without a request in front of them get closed
static void send_out(struct visitor *v, bool is_kept) {
    v->state = VISITOR_TAKES;
    v->is_kept = is_kept;
    v->out_at = 0;
    v->until = now() + SECONDS_TO_TAKE;
}

static void add_text(struct buffer *to, const char *text) {
    add_data(to, text, strlen(text));
}

static void add_first_lines(struct buffer *to, int status, int64_t size, bool has_size, bool is_kept) {
    char text[256], date[64];
    time_t seconds = time(NULL);
    struct tm t;

    gmtime_r(&seconds, &t);
    strftime(date, sizeof(date), "%a, %d %b %Y %H:%M:%S GMT", &t);
    snprintf(text, sizeof(text), "HTTP/1.1 %d %s\r\nDate: %s\r\n", status, http_reason(status), date);
    add_text(to, text);

    if (has_size) {
        snprintf(text, sizeof(text), "Content-Length: %lld\r\n", (long long)size);
        add_text(to, text);
    }

    if (!is_kept)
        add_text(to, "Connection: close\r\n");
}

// For a request that can't be read
static void refuse(struct visitor *v, int status) {
    const char *reason = http_reason(status);

    v->out.size = 0;
    add_first_lines(&v->out, status, (int64_t)strlen(reason), true, false);
    add_text(&v->out, "Content-Type: text/plain\r\n\r\n");
    add_text(&v->out, reason);
    v->in.size = 0;
    send_out(v, false);
}

// Returns whether there's a whole request
static bool has_request(struct visitor *v) {
    if (!v->has_head) {
        if (v->in.size == 0)
            return false;

        int result = http_read_head(v->in.data, v->in.size, MAX_HEAD, &v->head);

        if (result == HTTP_MORE)
            return false;

        if (result != HTTP_DONE || v->head.body_size > MAX_BODY) {
            refuse(v, result != HTTP_DONE ? result : 413);
            return false;
        }

        v->has_head = true;
        v->chunks = (struct http_chunks){0};

        if (v->head.wants_continue && v->in.size == v->head.size) {
            static const char text[] = "HTTP/1.1 100 Continue\r\n\r\n";

            // There's always room for that, since nothing else is on its way
            if (send(v->fd, text, sizeof(text) - 1, MSG_NOSIGNAL) < 0)
                return false;
        }
    }

    if (!v->head.is_chunked)
        return v->in.size - v->head.size >= v->head.body_size;

    struct http_chunks *c = &v->chunks;
    char *body = v->in.data + v->head.size;
    size_t size = v->in.size - v->head.size;
    int result = http_read_chunks(body, size, MAX_BODY, c);

    if (result != HTTP_DONE && result != HTTP_MORE) {
        refuse(v, result);
        return false;
    }

    // Leaves out what's between the content and what wasn't read yet. What comes after the last chunk is the next
    // request
    if (c->read_at > c->write_at) {
        memmove(body + c->write_at, body + c->read_at, size - c->read_at);
        v->in.size -= c->read_at - c->write_at;
        c->read_at = c->write_at;
    }

    v->head.body_size = c->write_at;
    return result == HTTP_DONE;
}

static void read_from(struct visitor *v) {
    char data[CHUNK];
    size_t total = 0;

    while (total < MAX_READ_AT_ONCE) {
        ssize_t size = recv(v->fd, data, sizeof(data), 0);

        if (size < 0 && errno == EINTR)
            continue;

        if (size < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
            return;

        if (size <= 0) {
            v->is_done = true;
            return;
        }

        // What comes after one that couldn't be read is only taken so that the reply arrives
        if (!v->is_leaving) {
            if (v->in.size == 0 && !v->has_head)
                v->until = now() + SECONDS_TO_ASK;

            add_data(&v->in, data, (size_t)size);

            if (v->has_head)
                v->until = now() + SECONDS_TO_ASK;
        }

        total += (size_t)size;

        if ((size_t)size < sizeof(data))
            return;
    }
}

// Sends as much as the visitor takes
static void write_to(struct visitor *v) {
    size_t total = 0;

    while (total < MAX_READ_AT_ONCE) {
        if (v->out_at == v->out.size) {
            v->out.size = v->out_at = 0;

            if (v->file_left == 0)
                break;

            char data[CHUNK];
            size_t wanted = v->file_left < CHUNK ? (size_t)v->file_left : CHUNK;
            ssize_t size = read(v->file, data, wanted);

            // It got shorter in the meantime, and only ending early says so
            if (size <= 0) {
                v->is_done = true;
                return;
            }

            add_data(&v->out, data, (size_t)size);
            v->file_left -= size;
        }

        ssize_t size = send(v->fd, v->out.data + v->out_at, v->out.size - v->out_at, MSG_NOSIGNAL);

        if (size < 0 && errno == EINTR)
            continue;

        if (size < 0) {
            v->is_done = errno != EAGAIN && errno != EWOULDBLOCK;
            return;
        }

        v->out_at += (size_t)size;
        v->until = now() + SECONDS_TO_TAKE;
        total += (size_t)size;
    }

    if (v->out.size > v->out_at || v->file_left > 0)
        return;

    remove_first(&v->out, v->out.size);
    close_file(v);

    if (v->is_kept) {
        v->state = VISITOR_ASKS;
        v->until = now() + (v->in.size > 0 ? SECONDS_TO_ASK : SECONDS_BETWEEN);
        v->has_more = v->in.size > 0;

    } else if (!v->is_leaving) {
        // Closing it right away could take back what was sent, if there's something that wasn't read
        shutdown(v->fd, SHUT_WR);
        v->is_leaving = true;
        v->in.size = 0;
        v->state = VISITOR_ASKS;
        v->until = now() + 2;
    }
}

static struct server *get_server(madi_obj_t *self) {
    if (SERVER(self) == NULL || SERVER(self)->fd < 0)
        madi_vm_raise_cstr(MADI_VM, "This server is closed");

    return SERVER(self);
}

// Gives a server for a port of this computer, or with True for everyone who can reach it. 0 is any port that's free
static void new_vm_server(madi_obj_t *self, madi_scope_t *local) {
    int port = MADI_NUM_TO_INDEX(MADI_ARG(0)), yes = 1;

    if (port < 0 || port > UINT16_MAX)
        madi_vm_raise_cstr(MADI_VM, "A port is a number from 0 to 65535");

    struct sockaddr_in address = {.sin_family = AF_INET, .sin_port = htons((uint16_t)port)};
    socklen_t size = sizeof(address);
    int fd = socket(AF_INET, SOCK_STREAM, 0);

    address.sin_addr.s_addr = htonl(MADI_ARG(1) == MADI_TRUE ? INADDR_ANY : INADDR_LOOPBACK);

    if (fd == -1)
        madi_vm_raise_errno(MADI_VM);

    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));

    if (bind(fd, (struct sockaddr *)&address, size) == -1 || listen(fd, 128) == -1 ||
        getsockname(fd, (struct sockaddr *)&address, &size) == -1) {
        int err = errno;

        close(fd);
        errno = err;
        madi_vm_raise_errno(MADI_VM);
    }

    set_nonblocking(fd);

    madi_obj_t *result = madi_obj_alloc(MADI_VM->t_server);
    struct server *s = SERVER(result) = calloc(1, sizeof(struct server));

    if (s == NULL)
        BUG("Out of memory");

    s->fd = fd;
    s->port = ntohs(address.sin_port);
    MADI_RETURN(result);
}

static void port_server(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(madi_num_new_from_int(MADI_VM, get_server(self)->port));
}

static void push(madi_list_t *list, madi_obj_t *v) {
    vec_ptr_push(MADI_SEQ_DATA(list), madi_obj_add_ref(MADI_OBJ(list), v));
}

static bool is_text(const char *data, size_t size) {
    const uint8_t *at = (const uint8_t *)data, *end = at + size;

    while (at < end) {
        int taken = text_char_size(at, end);

        if (taken == 0)
            return false;

        at += taken;
    }

    return true;
}

static madi_obj_t *is_text_vm_str(madi_obj_t *self, madi_obj_t *text) {
    vec_t *data = MADI_SEQ_DATA(text);

    return is_text(data->first, (size_t)VEC_COUNT(data)) ? MADI_TRUE : MADI_FALSE;
}

// A number for the request, its method, address, headers as text, body, and whether the last two are UTF-8
static void push_request(madi_vm_t *vm, madi_list_t *results, struct server *s, struct visitor *v) {
    madi_list_t *result = madi_list_new(vm);
    const char *data = v->in.data;

    push(results, MADI_OBJ(result));
    v->id = ++s->last_id;
    v->is_head = v->head.method_size == 4 && memcmp(data + v->head.target_at - 5, "HEAD", 4) == 0;
    v->state = VISITOR_WAITS;
    push(result, MADI_OBJ(madi_num_new_from_int(vm, v->id)));
    push(result,
         MADI_OBJ(
             madi_str_new_from_data(vm, data + v->head.target_at - v->head.method_size - 1, (int)v->head.method_size)));
    push(result, MADI_OBJ(madi_str_new_from_data(vm, data + v->head.target_at, (int)v->head.target_size)));
    push(result, MADI_OBJ(madi_str_new_from_data(vm, data + v->head.headers_at, (int)v->head.headers_size)));
    push(result, MADI_OBJ(madi_str_new_from_data(vm, data + v->head.size, (int)v->head.body_size)));
    push(result,
         is_text(data + v->head.headers_at, v->head.headers_size) && is_text(data + v->head.size, v->head.body_size)
             ? vm->t_true
             : vm->t_false);
    remove_first(&v->in, v->head.size + v->head.body_size);
    v->has_head = false;
}

static void accept_all(struct server *s, size_t count) {
    while (count++ < MAX_VISITORS) {
        int fd = accept(s->fd, NULL, NULL), yes = 1;

        if (fd < 0) {
            if (errno == EMFILE || errno == ENFILE)
                s->rests_until = now() + 1;

            return;
        }

        struct visitor *v = calloc(1, sizeof(struct visitor));

        if (v == NULL)
            BUG("Out of memory");

        set_nonblocking(fd);
        setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &yes, sizeof(yes));

#ifdef SO_NOSIGPIPE
        setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &yes, sizeof(yes));
#endif

        v->fd = fd;
        v->file = -1;
        v->until = now() + SECONDS_TO_ASK;

        // Behind the others, so everyone gets a turn
        struct visitor **at = &s->first;

        while (*at != NULL)
            at = &(*at)->next;

        *at = v;
    }
}

// Waits until there's a request, something to read from STDIN if the second argument is True, or the seconds are over.
// Returns the requests, whether there's something to read, and whether someone wants to stop the server
static void wait_server(madi_obj_t *self, madi_scope_t *local) {
    struct server *s = get_server(self);
    double left = MADI_NUM_TO_DOUBLE(MADI_ARG(0)), until = now() + (left > 0 ? left : 0);
    bool takes_input = MADI_ARG(1) == MADI_TRUE, has_input = false, is_stopped = false, is_first = true;
    madi_list_t *result = madi_list_new(MADI_VM), *requests = madi_list_new(MADI_VM);

    // Keeps them while others are made
    madi_scope_stack_push(local, MADI_OBJ(result));
    madi_scope_stack_push(local, MADI_OBJ(requests));

    while (VEC_COUNT(MADI_SEQ_DATA(requests)) == 0 && !has_input && !is_stopped) {
        double at = now(), next = until;
        size_t count = 0;

        if (!is_first && at >= until)
            break;

        is_first = false;

        for (struct visitor *v = s->first; v != NULL; v = v->next)
            count++;

        if (count + 3 > s->capacity) {
            s->capacity = (count + 3) * 2;
            s->polled = realloc(s->polled, s->capacity * sizeof(struct pollfd));

            if (s->polled == NULL)
                BUG("Out of memory");
        }

        struct pollfd *polled = s->polled;
        size_t i = 3;

        if (s->rests_until > at && s->rests_until < next)
            next = s->rests_until;

        polled[0] = (struct pollfd){.fd = count < MAX_VISITORS && at >= s->rests_until ? s->fd : -1, .events = POLLIN};
        polled[1] = (struct pollfd){.fd = takes_input ? STDIN_FILENO : -1, .events = POLLIN};
        polled[2] = (struct pollfd){.fd = stop_pipe[0], .events = POLLIN};

        for (struct visitor *v = s->first; v != NULL; v = v->next) {
            // One that waits for a reply is only looked at to see if it left. What else it sends has to wait
            polled[i++] = (struct pollfd){.fd = v->is_done ? -1 : v->fd,
                                          .events = v->state == VISITOR_ASKS    ? POLLIN
                                                    : v->state == VISITOR_TAKES ? POLLOUT
                                                                                : 0};

            if (v->state != VISITOR_WAITS && v->until < next)
                next = v->until;

            // The next request can be here already
            if (v->has_more)
                next = at;
        }

        double wait = next > at ? next - at : 0;

        if (poll(polled, (nfds_t)i, wait > 3600 ? 3600 * 1000 : (int)(wait * 1000 + 0.999)) < 0) {
            if (errno != EINTR)
                madi_vm_raise_errno(MADI_VM);

            continue;
        }

        has_input = polled[1].revents != 0;
        is_stopped = polled[2].revents != 0;
        at = now();
        i = 3;

        for (struct visitor *v = s->first; v != NULL; v = v->next) {
            short happened = polled[i++].revents;

            if ((happened & (POLLERR | POLLNVAL)) != 0 || ((happened & POLLHUP) != 0 && (happened & POLLIN) == 0))
                v->is_done = true;

            else if (v->state == VISITOR_TAKES && (happened & POLLOUT) != 0)
                write_to(v);

            else if (v->state == VISITOR_ASKS && (happened & (POLLIN | POLLHUP)) != 0)
                read_from(v);

            if (!v->is_done && v->state == VISITOR_ASKS && !v->is_leaving &&
                ((happened & POLLIN) != 0 || v->has_more)) {
                v->has_more = false;

                if (has_request(v))
                    push_request(MADI_VM, requests, s, v);
            }

            if (v->state != VISITOR_WAITS && at >= v->until) {
                // Who was in the middle of asking hears about it
                if (v->state == VISITOR_ASKS && !v->is_leaving && (v->in.size > 0 || v->has_head) && !v->is_done)
                    refuse(v, 408);

                else
                    v->is_done = true;
            }
        }

        for (struct visitor **from = &s->first; *from != NULL;) {
            struct visitor *v = *from;

            if (v->is_done && v->state != VISITOR_WAITS) {
                *from = v->next;
                free_visitor(v);

            } else
                from = &v->next;
        }

        if (polled[0].revents != 0)
            accept_all(s, count);
    }

    push(result, MADI_OBJ(requests));
    push(result, has_input ? MADI_TRUE : MADI_FALSE);
    push(result, is_stopped ? MADI_TRUE : MADI_FALSE);
    MADI_RETURN(result);
}

static struct visitor *find_visitor(struct server *s, int64_t id) {
    for (struct visitor *v = s->first; v != NULL; v = v->next) {
        if (v->id == id && v->state == VISITOR_WAITS)
            return v;
    }

    return NULL;
}

// Starts the reply to a request, and closes the file if that isn't needed. Gives False if the visitor left already
static madi_obj_t *reply(madi_vm_t *vm, madi_scope_t *local, struct server *s, vec_t *body, int file, int64_t size) {
    struct visitor *v = find_visitor(s, MADI_NUM(MADI_ARG(0))->data.i);
    int status = MADI_NUM_TO_INDEX(MADI_ARG(1));
    vec_t *lines = MADI_SEQ_DATA(MADI_ARG(2));
    bool has_size = status >= 200 && status != 204 && status != 304, is_there = v != NULL && !v->is_done;

    // Someone who left is closed on the next occasion
    if (v != NULL)
        v->state = VISITOR_TAKES;

    if (is_there) {
        v->out.size = 0;
        add_first_lines(&v->out, status, size, has_size, v->head.is_kept);
        add_data(&v->out, lines->first, (size_t)VEC_COUNT(lines));
        add_text(&v->out, "\r\n");

        if (has_size && !v->is_head && body != NULL)
            add_data(&v->out, body->first, (size_t)VEC_COUNT(body));

        if (has_size && !v->is_head && file >= 0) {
            v->file = file;
            v->file_left = size;
            file = -1;
        }

        send_out(v, v->head.is_kept);
    }

    if (file >= 0)
        close(file);

    return is_there ? vm->t_true : vm->t_false;
}

// With the number of the request, the status, lines for the headers and a body
static void reply_server(madi_obj_t *self, madi_scope_t *local) {
    vec_t *body = MADI_SEQ_DATA(MADI_ARG(3));

    MADI_RETURN(reply(MADI_VM, local, get_server(self), body, -1, VEC_COUNT(body)));
}

// With a file instead, of which it sends so many bytes from a place on
static void reply_file_server(madi_obj_t *self, madi_scope_t *local) {
    struct server *s = get_server(self);
    int64_t start = MADI_NUM(MADI_ARG(4))->data.i, size = MADI_NUM(MADI_ARG(5))->data.i;
    int file = open(MADI_STR_TO_CSTR(MADI_ARG(3)), O_RDONLY | O_CLOEXEC);
    struct stat info;

    if (file < 0)
        madi_vm_raise_errno(MADI_VM);

    if (fstat(file, &info) == -1 || !S_ISREG(info.st_mode) || start < 0 || size < 0 || start > info.st_size - size ||
        lseek(file, start, SEEK_SET) == -1) {
        close(file);
        madi_vm_raise_cstr(MADI_VM, "Cannot send that part of %s", MADI_ARG(3));
    }

    MADI_RETURN(reply(MADI_VM, local, s, NULL, file, size));
}

// Whether someone can type
static madi_obj_t *terminalQuestion_server(madi_obj_t *self) {
    return isatty(STDIN_FILENO) ? MADI_TRUE : MADI_FALSE;
}

// Waits a bit for visitors who still take what was sent to them, and then closes it
static void close_server_madi(madi_obj_t *self, madi_scope_t *local) {
    struct server *s = SERVER(self);
    double until = now() + 5;

    while (s != NULL && s->fd >= 0 && now() < until) {
        struct pollfd one = {.fd = -1, .events = POLLOUT};
        struct visitor *v = s->first;

        while (v != NULL && (v->state != VISITOR_TAKES || v->is_done))
            v = v->next;

        if (v == NULL)
            break;

        one.fd = v->fd;

        if (poll(&one, 1, 1000) == 1)
            write_to(v);

        else
            v->is_done = true;
    }

    if (s != NULL)
        close_server(s);

    MADI_RETURN(MADI_NIL);
}

// The next two are for programs without pages, which wait for messages of a queue instead. Others go on in the meantime,
// and they give whether it happened within so many seconds
//
// Somebody types something, or nobody can anymore
static void wait_input_vm_num(madi_obj_t *self, madi_scope_t *local) {
    // Otherwise a second line that's already here would be in a buffer, where poll doesn't see it
    setvbuf(stdin, NULL, _IONBF, 0);
    MADI_VM->wait_on = madi_task_new_watch(MADI_VM, STDIN_FILENO, POLLIN, MADI_NUM_TO_DOUBLE(MADI_ARG(0)));
}

// Somebody presses Ctrl-C, or the system wants it to end
static void wait_stop_vm_num(madi_obj_t *self, madi_scope_t *local) {
    take_signals_server(self);
    MADI_VM->wait_on = madi_task_new_watch(MADI_VM, stop_pipe[0], POLLIN, MADI_NUM_TO_DOUBLE(MADI_ARG(0)));
}

// bind all c funcs to madi equiv
void madi_server_lib_init(madi_vm_t *vm) {
    madi_obj_t *server = vm->t_server = madi_obj_alloc_type(vm->t_obj, sizeof(madi_server_t));
    madi_obj_t *str = vm->t_str, *num = vm->t_num;

    madi_obj_set_free_func(server, free_server);
    madi_obj_set_cfunc_creturn(vm->t_vm, "is text", is_text_vm_str, str, NULL);
    madi_obj_set_cfunc_madi(vm->t_vm, "new server", new_vm_server, num, vm->t_bool, NULL);
    madi_obj_set_cfunc_madi(vm->t_vm, "wait for input", wait_input_vm_num, num, NULL);
    madi_obj_set_cfunc_madi(vm->t_vm, "wait for stop", wait_stop_vm_num, num, NULL);
    madi_obj_set_cfunc_creturn(vm->t_vm, "terminal?", terminalQuestion_server, NULL);
    madi_obj_set_cfunc_madi(server, "port", port_server, NULL);
    madi_obj_set_cfunc_madi(server, "wait", wait_server, num, vm->t_bool, NULL);
    madi_obj_set_cfunc_madi(server, "reply", reply_server, num, num, str, str, NULL);
    madi_obj_set_cfunc_madi(server, "reply_file", reply_file_server, num, num, str, str, num, num, NULL);
    madi_obj_set_cfunc_cvoid(server, "take_signals", take_signals_server, NULL);
    madi_obj_set_cfunc_creturn(server, "terminal?", terminalQuestion_server, NULL);
    madi_obj_set_cfunc_madi(server, "close", close_server_madi, NULL);
}
