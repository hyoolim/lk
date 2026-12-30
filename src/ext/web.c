// Carries web requests with libcurl. What a program may ask for, redirects and secrets are up to stdlib/Web.madi
#include "lib.h"
#include <curl/curl.h>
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
    struct curl_slist *headers;
    struct bytes head;
    struct bytes body;
    char error[CURL_ERROR_SIZE];
    bool is_too_big;
    struct transfer *next;
};

struct carrier {
    CURLM *multi;
    struct transfer *first;
};

typedef struct {
    struct lk_common o;
    struct carrier *carrier;
} lk_web_t;

#define CARRIER(v) (((lk_web_t *)(v))->carrier)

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
    free(t);
}

static void free_web(lk_obj_t *self) {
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

// ext map - funcs
static struct carrier *get_carrier(lk_obj_t *self) {
    if (CARRIER(self) == NULL) {
        CARRIER(self) = calloc(1, sizeof(struct carrier));

        if (CARRIER(self) == NULL || (CARRIER(self)->multi = curl_multi_init()) == NULL)
            BUG("Out of memory");
    }

    return CARRIER(self);
}

static char *copy_bytes(lk_obj_t *string, size_t *length) {
    vec_t *from = VEC(string);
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

// Starts a request with an id, method, address, list of headers such as 'accept: text/plain', and a body
static void send_web(lk_obj_t *self, lk_scope_t *local) {
    struct carrier *carrier = get_carrier(self);

    VEC_EACH_PTR(VEC(ARG(3)), i, v, {
        if (!LK_OBJ_ISTYPE(LK_OBJ(v), VM->t_str))
            lk_vm_raise_cstr(VM, "A header must be a String");
    });

    struct transfer *t = calloc(1, sizeof(struct transfer));

    if (t == NULL || (t->easy = curl_easy_init()) == NULL)
        BUG("Out of memory");

    size_t length;
    char *method = copy_bytes(ARG(1), &length), *url = copy_bytes(ARG(2), &length);

    t->id = LK_NUMBER(ARG(0))->data.i;
    t->next = carrier->first;
    carrier->first = t;
    curl_easy_setopt(t->easy, CURLOPT_PRIVATE, t);
    curl_easy_setopt(t->easy, CURLOPT_URL, url);
    curl_easy_setopt(t->easy, CURLOPT_ERRORBUFFER, t->error);
    curl_easy_setopt(t->easy, CURLOPT_WRITEFUNCTION, on_body);
    curl_easy_setopt(t->easy, CURLOPT_WRITEDATA, t);
    curl_easy_setopt(t->easy, CURLOPT_HEADERFUNCTION, on_header);
    curl_easy_setopt(t->easy, CURLOPT_HEADERDATA, t);
    curl_easy_setopt(t->easy, CURLOPT_SUPPRESS_CONNECT_HEADERS, 1L);
    curl_easy_setopt(t->easy, CURLOPT_USERAGENT, "Madi");
    curl_easy_setopt(t->easy, CURLOPT_ACCEPT_ENCODING, "");
    curl_easy_setopt(t->easy, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(t->easy, CURLOPT_TIMEOUT, 30L);

    // Web.madi follows them, since each one may lead to another site
    curl_easy_setopt(t->easy, CURLOPT_FOLLOWLOCATION, 0L);

#if LIBCURL_VERSION_NUM >= 0x075500
    curl_easy_setopt(t->easy, CURLOPT_PROTOCOLS_STR, "http,https");
#else
    curl_easy_setopt(t->easy, CURLOPT_PROTOCOLS, (long)(CURLPROTO_HTTP | CURLPROTO_HTTPS));
#endif

    char *body = copy_bytes(ARG(4), &length);

    if (strcmp(method, "HEAD") == 0) {
        curl_easy_setopt(t->easy, CURLOPT_NOBODY, 1L);

    } else if (length > 0 || (strcmp(method, "GET") != 0 && strcmp(method, "DELETE") != 0)) {
        curl_easy_setopt(t->easy, CURLOPT_POSTFIELDSIZE_LARGE, (curl_off_t)length);
        curl_easy_setopt(t->easy, CURLOPT_COPYPOSTFIELDS, body);
    }

    curl_easy_setopt(t->easy, CURLOPT_CUSTOMREQUEST, method);
    free(method);
    free(url);
    free(body);

    // Otherwise a longer body waits for the server to say that it wants it
    t->headers = add_header(t->headers, "Expect:");
    VEC_EACH_PTR(VEC(ARG(3)), i, v, {
        char *line = copy_bytes(v, &length);

        t->headers = add_header(t->headers, line);
        free(line);
    });

    curl_easy_setopt(t->easy, CURLOPT_HTTPHEADER, t->headers);

    if (curl_multi_add_handle(carrier->multi, t->easy) != CURLM_OK)
        BUG("Cannot start a request");

    RETURN(self);
}

static lk_obj_t *new_str(lk_vm_t *vm, struct bytes *from) {
    return LK_OBJ(lk_str_new_from_data(vm, from->length > 0 ? from->first : "", (int)from->length));
}

static void push(lk_list_t *list, lk_obj_t *v) {
    vec_ptr_push(VEC(list), lk_obj_add_ref(LK_OBJ(list), v));
}

// An id, what went wrong or Nil, status, where it redirects to or Nil, headers as text, and the body
static lk_list_t *new_result(lk_vm_t *vm, struct transfer *t, CURLcode code) {
    lk_list_t *result = lk_list_new(vm);
    const char *problem = t->is_too_big         ? "The reply is too big"
                          : t->error[0] != '\0' ? t->error
                                                : curl_easy_strerror(code);
    char *redirect = NULL;
    long status = 0;

    curl_easy_getinfo(t->easy, CURLINFO_RESPONSE_CODE, &status);
    curl_easy_getinfo(t->easy, CURLINFO_REDIRECT_URL, &redirect);
    push(result, LK_OBJ(lk_num_new_from_int(vm, t->id)));
    push(result, code != CURLE_OK ? LK_OBJ(lk_str_new_from_cstr(vm, problem)) : vm->t_nil);
    push(result, LK_OBJ(lk_num_new_from_int(vm, status)));
    push(result, redirect != NULL ? LK_OBJ(lk_str_new_from_cstr(vm, redirect)) : vm->t_nil);
    push(result, new_str(vm, &t->head));
    push(result, new_str(vm, &t->body));
    return result;
}

// Waits until something has arrived, there's something to read if the second argument is True, or the seconds are
// over. Returns what has arrived, in that order
static void wait_web(lk_obj_t *self, lk_scope_t *local) {
    struct carrier *carrier = get_carrier(self);
    lk_list_t *results = lk_list_new(VM);
    struct curl_waitfd input = {.fd = STDIN_FILENO, .events = CURL_WAIT_POLLIN};
    double seconds = CNUMBER(ARG(0));
    int running = 0, left = 0;
    CURLMsg *message;

    // Keeps it while others are made
    lk_scope_stack_push(local, LK_OBJ(results));

    curl_multi_perform(carrier->multi, &running);

    // Running is 0 for what's done already, and there's no reason to wait then
    if ((message = curl_multi_info_read(carrier->multi, &left)) == NULL) {
        curl_multi_poll(carrier->multi, &input, ARG(1) == TRUE ? 1 : 0, (int)(seconds * 1000), NULL);
        curl_multi_perform(carrier->multi, &running);
        message = curl_multi_info_read(carrier->multi, &left);
    }

    while (message != NULL) {
        struct transfer *t;

        curl_easy_getinfo(message->easy_handle, CURLINFO_PRIVATE, &t);
        push(results, LK_OBJ(new_result(VM, t, message->data.result)));
        free_transfer(carrier, t);
        message = curl_multi_info_read(carrier->multi, &left);
    }

    RETURN(results);
}

// Whether reading a line wouldn't have to wait
static void has_input_web(lk_obj_t *self, lk_scope_t *local) {
    struct pollfd input = {.fd = STDIN_FILENO, .events = POLLIN};

    RETURN(poll(&input, 1, 0) > 0 ? TRUE : FALSE);
}

// Otherwise a second line that's already here would be in a buffer, where poll doesn't see it
static void watch_input_web(lk_obj_t *self, lk_scope_t *local) {
    setvbuf(stdin, NULL, _IONBF, 0);
    RETURN(self);
}

void lk_web_libinit(lk_vm_t *vm) {
    lk_obj_t *web = lk_obj_alloc_type(vm->t_obj, sizeof(lk_web_t));
    lk_obj_t *str = vm->t_str, *integer = vm->t_int;

    curl_global_init(CURL_GLOBAL_DEFAULT);
    lk_obj_set_free_func(web, free_web);
    lk_global_set("WebCarrier", web);
    lk_obj_set_cfunc_lk(web, "send", send_web, integer, str, str, vm->t_list, str, NULL);
    lk_obj_set_cfunc_lk(web, "wait", wait_web, vm->t_num, vm->t_bool, NULL);
    lk_obj_set_cfunc_lk(web, "input?", has_input_web, NULL);
    lk_obj_set_cfunc_lk(web, "watch_input", watch_input_web, NULL);
}
