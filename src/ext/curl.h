#ifndef MADI_CURL_H
#define MADI_CURL_H

// The part of libcurl that web.c and connection.c use. The library itself is the one of the computer, and is only
// looked for once a program makes a web request or encrypts a connection. So building Madi needs nothing, and mistakes
// in HTTPS are fixed by the updates of the computer. The names and numbers are those of curl/curl.h, which never change
// them

#include <stddef.h>
#include <stdint.h>

typedef void CURL;
typedef void CURLM;
typedef int CURLcode;
typedef int curl_socket_t;

struct curl_slist;

struct curl_waitfd {
    int fd;
    short events;
    short revents;
};

typedef struct {
    int msg;
    CURL *easy_handle;

    union {
        void *whatever;
        CURLcode result;
    } data;
} CURLMsg;

enum {
    CURLE_OK = 0,
    CURLE_AGAIN = 81,
    CURLM_OK = 0,
    CURLMSG_DONE = 1,
    CURL_SOCKOPT_ALREADY_CONNECTED = 2,
    CURL_WAIT_POLLIN = 1,
    CURL_GLOBAL_DEFAULT = 3,
    CURL_ERROR_SIZE = 256
};

enum {
    CURLOPT_LOW_SPEED_LIMIT = 19,
    CURLOPT_LOW_SPEED_TIME = 20,
    CURLOPT_SSLVERSION = 32,
    CURLOPT_NOBODY = 44,
    CURLOPT_UPLOAD = 46,
    CURLOPT_FOLLOWLOCATION = 52,
    CURLOPT_SSL_VERIFYPEER = 64,
    CURLOPT_CONNECTTIMEOUT = 78,
    CURLOPT_SSL_VERIFYHOST = 81,
    CURLOPT_USE_SSL = 119,
    CURLOPT_CONNECT_ONLY = 141,
    CURLOPT_TIMEOUT_MS = 155,
    CURLOPT_PROTOCOLS = 181,
    CURLOPT_SSL_ENABLE_ALPN = 226,
    CURLOPT_SUPPRESS_CONNECT_HEADERS = 265,
    CURLOPT_WRITEDATA = 10001,
    CURLOPT_URL = 10002,
    CURLOPT_PROXY = 10004,
    CURLOPT_READDATA = 10009,
    CURLOPT_ERRORBUFFER = 10010,
    CURLOPT_USERAGENT = 10018,
    CURLOPT_HTTPHEADER = 10023,
    CURLOPT_HEADERDATA = 10029,
    CURLOPT_CUSTOMREQUEST = 10036,
    CURLOPT_CAINFO = 10065,
    CURLOPT_ACCEPT_ENCODING = 10102,
    CURLOPT_PRIVATE = 10103,
    CURLOPT_OPENSOCKETDATA = 10164,
    CURLOPT_COPYPOSTFIELDS = 10165,
    CURLOPT_USERNAME = 10173,
    CURLOPT_PASSWORD = 10174,
    CURLOPT_MAIL_FROM = 10186,
    CURLOPT_MAIL_RCPT = 10187,
    CURLOPT_RESOLVE = 10203,
    CURLOPT_PROTOCOLS_STR = 10318,
    CURLOPT_WRITEFUNCTION = 20011,
    CURLOPT_READFUNCTION = 20012,
    CURLOPT_HEADERFUNCTION = 20079,
    CURLOPT_SOCKOPTFUNCTION = 20148,
    CURLOPT_OPENSOCKETFUNCTION = 20163,
    CURLOPT_CLOSESOCKETFUNCTION = 20208,
    CURLOPT_INFILESIZE_LARGE = 30115,
    CURLOPT_POSTFIELDSIZE_LARGE = 30120,
};

enum { CURLPROTO_HTTP = 1, CURLPROTO_HTTPS = 2, CURLPROTO_SMTP = 1 << 16, CURLPROTO_SMTPS = 1 << 17 };
enum { CURL_SSLVERSION_MAX_TLSv1_2 = 6 << 16 };
enum { CURLUSESSL_TRY = 1, CURLUSESSL_ALL = 3 };
enum { CURLINFO_PRIVATE = 0x100015, CURLINFO_REDIRECT_URL = 0x10001f, CURLINFO_RESPONSE_CODE = 0x200002 };

// Functions with ... have to be declared with it, since some computers pass those arguments in another way
#define CURL_FUNCTIONS(F) \
    F(CURLcode, curl_global_init, (long flags)) \
    F(CURL *, curl_easy_init, (void)) \
    F(void, curl_easy_cleanup, (CURL *)) \
    F(CURLcode, curl_easy_setopt, (CURL *, int option, ...)) \
    F(CURLcode, curl_easy_getinfo, (CURL *, int info, ...)) \
    F(CURLcode, curl_easy_send, (CURL *, const void *, size_t, size_t *)) \
    F(CURLcode, curl_easy_recv, (CURL *, void *, size_t, size_t *)) \
    F(const char *, curl_easy_strerror, (CURLcode)) \
    F(CURLM *, curl_multi_init, (void)) \
    F(int, curl_multi_cleanup, (CURLM *)) \
    F(int, curl_multi_add_handle, (CURLM *, CURL *)) \
    F(int, curl_multi_remove_handle, (CURLM *, CURL *)) \
    F(int, curl_multi_perform, (CURLM *, int *running)) \
    F(int, curl_multi_poll, (CURLM *, struct curl_waitfd *, unsigned count, int milliseconds, int *ready)) \
    F(CURLMsg *, curl_multi_info_read, (CURLM *, int *left)) \
    F(struct curl_slist *, curl_slist_append, (struct curl_slist *, const char *)) \
    F(void, curl_slist_free_all, (struct curl_slist *))

#define CURL_DECLARE(result, name, arguments) extern result(*name) arguments;
CURL_FUNCTIONS(CURL_DECLARE)

// Finds it on this computer, and returns what's wrong, or NULL
const char *madi_curl_load(void);

#endif
