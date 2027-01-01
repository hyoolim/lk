// Carries web requests with libcurl. What a program may ask for, redirects and secrets are up to stdlib/web.madi
#include "curl.h"
#include "lib.h"
#include <dlfcn.h>
#include <math.h>
#include <poll.h>
#include <unistd.h>

enum { MAX_BODY = 32 * 1024 * 1024, MAX_HEADERS = 256 * 1024 };

// type
struct bytes {
    char *first;
    size_t length;
};

struct transfer {
    int64_t id;
    CURL *easy;

    // Headers of a request, or who a mail goes to
    struct curl_slist *headers;
    struct bytes head;
    struct bytes body;

    // A mail, and how much of it is gone already
    struct bytes mail;
    size_t sent;
    char error[CURL_ERROR_SIZE];
    bool is_too_big;

    // Whether wait gives what's there so far, and not only the whole body
    bool is_stream;
    struct transfer *next;
};

struct carrier {
    CURLM *multi;
    struct transfer *first;
};

typedef struct {
    struct madi_common o;
    struct carrier *carrier;
} madi_web_t;

#define CARRIER(v) (((madi_web_t *)(v))->carrier)

#define DECLARE(result, name, arguments) static result(*name) arguments;
CURL_FUNCTIONS(DECLARE)

// Finds libcurl on this computer. Returns what's wrong, or NULL
static const char *load_curl(void) {
#ifdef __APPLE__
    static const char *const names[] = {"/usr/lib/libcurl.4.dylib", "libcurl.4.dylib"};
#else
    static const char *const names[] = {"libcurl.so.4", "libcurl-gnutls.so.4", "libcurl.so"};
#endif

    void *library = NULL;

    for (size_t at = 0; library == NULL && at < sizeof(names) / sizeof(*names); at++)
        library = dlopen(names[at], RTLD_NOW | RTLD_LOCAL);

    if (library == NULL)
        return "Web requests need libcurl, which isn't on this computer. On Ubuntu, sudo apt install libcurl4 adds it";

#define FIND(result, name, arguments) \
    if ((*(void **)&name = dlsym(library, #name)) == NULL) \
        return "Web requests need libcurl 7.66 or newer, and the one on this computer is older";

    CURL_FUNCTIONS(FIND)
    return NULL;
}

static void free_transfer(struct carrier *carrier, struct transfer *t) {
    for (struct transfer **at = &carrier->first; *at != NULL; at = &(*at)->next) {
        if (*at == t) {
            *at = t->next;
            break;
        }
    }

    curl_multi_remove_handle(carrier->multi, t->easy);
    curl_easy_cleanup(t->easy);
    curl_slist_free_all(t->headers);
    free(t->head.first);
    free(t->body.first);
    free(t->mail.first);
    free(t);
}

static void free_web(madi_obj_t *self) {
    struct carrier *carrier = CARRIER(self);

    if (carrier == NULL)
        return;

    while (carrier->first != NULL)
        free_transfer(carrier, carrier->first);

    curl_multi_cleanup(carrier->multi);
    free(carrier);
}

// Called by libcurl
static bool add_bytes(struct bytes *to, const char *data, size_t length, size_t limit) {
    if (length > limit - to->length)
        return false;

    if (length == 0)
        return true;

    char *first = realloc(to->first, to->length + length);

    if (first == NULL)
        return false;

    memcpy(first + to->length, data, length);
    to->first = first;
    to->length += length;
    return true;
}

static size_t on_body(char *data, size_t size, size_t count, void *transfer) {
    struct transfer *t = transfer;

    t->is_too_big = !add_bytes(&t->body, data, size * count, MAX_BODY);
    return t->is_too_big ? 0 : size * count;
}

static size_t on_header(char *data, size_t size, size_t count, void *transfer) {
    struct transfer *t = transfer;

    // A server can send more than one set of headers, such as with 100 Continue. Only the last one counts
    if (size * count >= 5 && memcmp(data, "HTTP/", 5) == 0)
        t->head.length = 0;

    t->is_too_big = !add_bytes(&t->head, data, size * count, MAX_HEADERS);
    return t->is_too_big ? 0 : size * count;
}

static size_t on_read(char *to, size_t size, size_t count, void *transfer) {
    struct transfer *t = transfer;
    size_t left = t->mail.length - t->sent, length = size * count < left ? size * count : left;

    memcpy(to, t->mail.first + t->sent, length);
    t->sent += length;
    return length;
}

// ext map - funcs
static struct carrier *get_carrier(madi_obj_t *self) {
    if (CARRIER(self) == NULL) {
        CARRIER(self) = calloc(1, sizeof(struct carrier));

        if (CARRIER(self) == NULL || (CARRIER(self)->multi = curl_multi_init()) == NULL)
            BUG("Out of memory");
    }

    return CARRIER(self);
}

static char *copy_bytes(madi_obj_t *string, size_t *length) {
    vec_t *from = MADI_SEQ_DATA(string);
    char *result = malloc(VEC_COUNT(from) + 1);

    if (result == NULL)
        BUG("Out of memory");

    for (int i = 0; i < VEC_COUNT(from); i++)
        result[i] = (char)vec_str_get(from, i);

    result[ *length = VEC_COUNT(from)] = '\0';
    return result;
}

static struct curl_slist *add_header(struct curl_slist *headers, const char *line) {
    struct curl_slist *result = curl_slist_append(headers, line);

    if (result == NULL)
        BUG("Out of memory");

    return result;
}

static void check_strings(madi_vm_t *vm, madi_obj_t *list, const char *problem) {
    VEC_EACH_PTR(MADI_SEQ_DATA(list), i, v, {
        if (!MADI_OBJ_IS_TYPE(MADI_OBJ(v), vm->t_str))
            madi_vm_raise_cstr(vm, problem);
    });
}

static struct curl_slist *add_lines(struct curl_slist *to, madi_obj_t *list) {
    size_t length;

    VEC_EACH_PTR(MADI_SEQ_DATA(list), i, v, {
        char *line = copy_bytes(v, &length);

        to = add_header(to, line);
        free(line);
    });

    return to;
}

// What requests and mails have in common
static struct transfer *
new_transfer(struct carrier *carrier, int64_t id, madi_obj_t *address, const char *protocols, long old_protocols) {
    struct transfer *t = calloc(1, sizeof(struct transfer));

    if (t == NULL || (t->easy = curl_easy_init()) == NULL)
        BUG("Out of memory");

    size_t length;
    char *url = copy_bytes(address, &length);

    t->id = id;
    t->next = carrier->first;
    carrier->first = t;
    curl_easy_setopt(t->easy, CURLOPT_PRIVATE, t);
    curl_easy_setopt(t->easy, CURLOPT_URL, url);
    curl_easy_setopt(t->easy, CURLOPT_ERRORBUFFER, t->error);
    curl_easy_setopt(t->easy, CURLOPT_WRITEFUNCTION, on_body);
    curl_easy_setopt(t->easy, CURLOPT_WRITEDATA, t);
    curl_easy_setopt(t->easy, CURLOPT_HEADERFUNCTION, on_header);
    curl_easy_setopt(t->easy, CURLOPT_HEADERDATA, t);
    curl_easy_setopt(t->easy, CURLOPT_CONNECTTIMEOUT, 10L);

    // Before 7.85 there's only the other one
    if (curl_easy_setopt(t->easy, CURLOPT_PROTOCOLS_STR, protocols) != CURLE_OK)
        curl_easy_setopt(t->easy, CURLOPT_PROTOCOLS, old_protocols);

    free(url);
    return t;
}

static void start_transfer(struct carrier *carrier, struct transfer *t) {
    if (curl_multi_add_handle(carrier->multi, t->easy) != CURLM_OK)
        BUG("Cannot start a request");
}

// Starts a request with an id, method, address, list of headers such as 'accept: text/plain', and a body. Then come
// the seconds that it may take, and whether the reply is a stream. That may take longer, as long as something comes
static void send_web(madi_obj_t *self, madi_scope_t *local) {
    struct carrier *carrier = get_carrier(self);

    check_strings(MADI_VM, MADI_ARG(3), "A header must be a String");

    struct transfer *t = new_transfer(
        carrier, MADI_NUM(MADI_ARG(0))->data.i, MADI_ARG(2), "http,https", (long)(CURLPROTO_HTTP | CURLPROTO_HTTPS));
    double seconds = fmin(fmax(MADI_NUM_TO_DOUBLE(MADI_ARG(5)), 0.001), 1000000);
    size_t length;
    char *method = copy_bytes(MADI_ARG(1), &length);

    t->is_stream = MADI_ARG(6) == MADI_TRUE;
    curl_easy_setopt(t->easy, CURLOPT_SUPPRESS_CONNECT_HEADERS, 1L);
    curl_easy_setopt(t->easy, CURLOPT_USERAGENT, "Madi");
    curl_easy_setopt(t->easy, CURLOPT_ACCEPT_ENCODING, "");

    if (t->is_stream) {
        curl_easy_setopt(t->easy, CURLOPT_LOW_SPEED_LIMIT, 1L);
        curl_easy_setopt(t->easy, CURLOPT_LOW_SPEED_TIME, (long)ceil(seconds));

    } else
        curl_easy_setopt(t->easy, CURLOPT_TIMEOUT_MS, (long)ceil(seconds * 1000));

    // web.madi follows them, since each one may lead to another site
    curl_easy_setopt(t->easy, CURLOPT_FOLLOWLOCATION, 0L);

    char *body = copy_bytes(MADI_ARG(4), &length);

    if (strcmp(method, "HEAD") == 0) {
        curl_easy_setopt(t->easy, CURLOPT_NOBODY, 1L);

    } else if (length > 0 || (strcmp(method, "GET") != 0 && strcmp(method, "DELETE") != 0)) {
        curl_easy_setopt(t->easy, CURLOPT_POSTFIELDSIZE_LARGE, (int64_t)length);
        curl_easy_setopt(t->easy, CURLOPT_COPYPOSTFIELDS, body);
    }

    curl_easy_setopt(t->easy, CURLOPT_CUSTOMREQUEST, method);
    free(method);
    free(body);

    // Otherwise a longer body waits for the server to say that it wants it
    t->headers = add_lines(add_header(t->headers, "Expect:"), MADI_ARG(3));
    curl_easy_setopt(t->easy, CURLOPT_HTTPHEADER, t->headers);
    start_transfer(carrier, t);
    MADI_RETURN(self);
}

// Starts a mail with an id, the address of the server, who it's from, a list of who gets it, and the whole message.
// Then come a name and password, which are empty if the server needs none, and how much it has to be encrypted: 0 not
// at all, 1 if the server can, 3 or it isn't sent
static void send_mail_web(madi_obj_t *self, madi_scope_t *local) {
    struct carrier *carrier = get_carrier(self);

    check_strings(MADI_VM, MADI_ARG(3), "An address must be a String");

    struct transfer *t = new_transfer(
        carrier, MADI_NUM(MADI_ARG(0))->data.i, MADI_ARG(1), "smtp,smtps", (long)(CURLPROTO_SMTP | CURLPROTO_SMTPS));
    size_t length;
    char *from = copy_bytes(MADI_ARG(2), &length), *user = copy_bytes(MADI_ARG(5), &length);
    char *password = copy_bytes(MADI_ARG(6), &length);

    t->headers = add_lines(NULL, MADI_ARG(3));
    t->mail.first = copy_bytes(MADI_ARG(4), &t->mail.length);
    curl_easy_setopt(t->easy, CURLOPT_TIMEOUT_MS, 60000L);
    curl_easy_setopt(t->easy, CURLOPT_MAIL_FROM, from);
    curl_easy_setopt(t->easy, CURLOPT_MAIL_RCPT, t->headers);
    curl_easy_setopt(t->easy, CURLOPT_USE_SSL, (long)MADI_NUM(MADI_ARG(7))->data.i);
    curl_easy_setopt(t->easy, CURLOPT_UPLOAD, 1L);
    curl_easy_setopt(t->easy, CURLOPT_READFUNCTION, on_read);
    curl_easy_setopt(t->easy, CURLOPT_READDATA, t);
    curl_easy_setopt(t->easy, CURLOPT_INFILESIZE_LARGE, (int64_t)t->mail.length);

    if (*user != '\0') {
        curl_easy_setopt(t->easy, CURLOPT_USERNAME, user);
        curl_easy_setopt(t->easy, CURLOPT_PASSWORD, password);
    }

    free(from);
    free(user);
    free(password);
    start_transfer(carrier, t);
    MADI_RETURN(self);
}

static madi_obj_t *new_str(madi_vm_t *vm, struct bytes *from) {
    return MADI_OBJ(madi_str_new_from_data(vm, from->length > 0 ? from->first : "", (int)from->length));
}

static void push(madi_list_t *list, madi_obj_t *v) {
    vec_ptr_push(MADI_SEQ_DATA(list), madi_obj_add_ref(MADI_OBJ(list), v));
}

// An id, what went wrong or Nil, status, where it redirects to or Nil, headers as text, and the body
static madi_list_t *new_result(madi_vm_t *vm, struct transfer *t, CURLcode code) {
    madi_list_t *result = madi_list_new(vm);
    const char *problem = t->is_too_big         ? "The reply is too big"
                          : t->error[0] != '\0' ? t->error
                                                : curl_easy_strerror(code);
    char *redirect = NULL;
    long status = 0;

    curl_easy_getinfo(t->easy, CURLINFO_RESPONSE_CODE, &status);
    curl_easy_getinfo(t->easy, CURLINFO_REDIRECT_URL, &redirect);
    push(result, MADI_OBJ(madi_num_new_from_int(vm, t->id)));
    push(result, code != CURLE_OK ? MADI_OBJ(madi_str_new_from_cstr(vm, problem)) : vm->t_nil);
    push(result, MADI_OBJ(madi_num_new_from_int(vm, status)));
    push(result, redirect != NULL ? MADI_OBJ(madi_str_new_from_cstr(vm, redirect)) : vm->t_nil);
    push(result, new_str(vm, &t->head));
    push(result, new_str(vm, &t->body));
    return result;
}

// Adds what has come of streams since the last time: an id, headers as text, and that part. It ends after a line, so
// that no character is split. A server that says no has no parts. Returns whether there was something
static bool push_parts(madi_vm_t *vm, struct carrier *carrier, madi_list_t *results) {
    bool has_any = false;

    for (struct transfer *t = carrier->first; t != NULL; t = t->next) {
        long status = 0;
        size_t length = t->body.length;

        if (!t->is_stream || length == 0)
            continue;

        curl_easy_getinfo(t->easy, CURLINFO_RESPONSE_CODE, &status);

        if (status < 200 || status > 299)
            continue;

        // A \r at the end could be the first half of a \r\n
        while (length > 0 && t->body.first[length - 1] != '\n' &&
               !(t->body.first[length - 1] == '\r' && length < t->body.length))
            length--;

        if (length == 0)
            continue;

        struct bytes part = {.first = t->body.first, .length = length};
        madi_list_t *result = madi_list_new(vm);

        push(results, MADI_OBJ(result));
        push(result, MADI_OBJ(madi_num_new_from_int(vm, t->id)));
        push(result, new_str(vm, &t->head));
        push(result, new_str(vm, &part));
        t->body.length -= length;
        memmove(t->body.first, t->body.first + length, t->body.length);
        has_any = true;
    }

    return has_any;
}

// Waits until something has arrived, there's something to read if the second argument is True, or the seconds are
// over. Returns what has arrived, in that order. The parts of streams have less in them than what's complete
static void wait_web(madi_obj_t *self, madi_scope_t *local) {
    struct carrier *carrier = get_carrier(self);
    madi_list_t *results = madi_list_new(MADI_VM);
    struct curl_waitfd input = {.fd = STDIN_FILENO, .events = CURL_WAIT_POLLIN};
    double seconds = MADI_NUM_TO_DOUBLE(MADI_ARG(0));
    int running = 0, left = 0;
    CURLMsg *message;

    // Keeps it while others are made
    madi_scope_stack_push(local, MADI_OBJ(results));

    curl_multi_perform(carrier->multi, &running);

    bool has_parts = push_parts(MADI_VM, carrier, results);

    // Running is 0 for what's done already, and there's no reason to wait then
    if ((message = curl_multi_info_read(carrier->multi, &left)) == NULL && !has_parts) {
        curl_multi_poll(carrier->multi, &input, MADI_ARG(1) == MADI_TRUE ? 1 : 0, (int)(seconds * 1000), NULL);
        curl_multi_perform(carrier->multi, &running);
        push_parts(MADI_VM, carrier, results);
        message = curl_multi_info_read(carrier->multi, &left);
    }

    while (message != NULL) {
        struct transfer *t;

        curl_easy_getinfo(message->easy_handle, CURLINFO_PRIVATE, &t);
        push(results, MADI_OBJ(new_result(MADI_VM, t, message->data.result)));
        free_transfer(carrier, t);
        message = curl_multi_info_read(carrier->multi, &left);
    }

    MADI_RETURN(results);
}

// Whether reading a line wouldn't have to wait
static void has_input_web(madi_obj_t *self, madi_scope_t *local) {
    struct pollfd input = {.fd = STDIN_FILENO, .events = POLLIN};

    MADI_RETURN(poll(&input, 1, 0) > 0 ? MADI_TRUE : MADI_FALSE);
}

// Otherwise a second line that's already here would be in a buffer, where poll doesn't see it
static void watch_input_web(madi_obj_t *self, madi_scope_t *local) {
    setvbuf(stdin, NULL, _IONBF, 0);
    MADI_RETURN(self);
}

void madi_web_libinit(madi_vm_t *vm) {
    const char *problem = load_curl();

    if (problem != NULL)
        madi_vm_raise_cstr(vm, problem);

    madi_obj_t *web = madi_obj_alloc_type(vm->t_obj, sizeof(madi_web_t));
    madi_obj_t *str = vm->t_str, *integer = vm->t_int;

    curl_global_init(CURL_GLOBAL_DEFAULT);
    madi_obj_set_free_func(web, free_web);
    madi_global_set("WebCarrier", web);
    madi_obj_set_cfunc_madi(web, "send", send_web, integer, str, str, vm->t_list, str, vm->t_num, vm->t_bool, NULL);
    madi_obj_set_cfunc_madi(
        web, "send_mail", send_mail_web, integer, str, str, vm->t_list, str, str, str, integer, NULL);
    madi_obj_set_cfunc_madi(web, "wait", wait_web, vm->t_num, vm->t_bool, NULL);
    madi_obj_set_cfunc_madi(web, "input?", has_input_web, NULL);
    madi_obj_set_cfunc_madi(web, "watch_input", watch_input_web, NULL);
}
