#include "curl.h"
#include <dlfcn.h>

#define DEFINE(result, name, arguments) result(*name) arguments;
CURL_FUNCTIONS(DEFINE)

const char *madi_curl_load(void) {
#ifdef __APPLE__
    static const char *const names[] = {"/usr/lib/libcurl.4.dylib", "libcurl.4.dylib"};
#else
    static const char *const names[] = {"libcurl.so.4", "libcurl-gnutls.so.4", "libcurl.so"};
#endif

    void *library = NULL;

    for (size_t at = 0; library == NULL && at < sizeof(names) / sizeof(*names); at++)
        library = dlopen(names[at], RTLD_NOW | RTLD_LOCAL);

    if (library == NULL)
        return "Web requests and encrypted connections need libcurl, which isn't on this computer. On Ubuntu, sudo apt "
               "install libcurl4 adds it";

#define FIND(result, name, arguments) \
    if ((*(void **)&name = dlsym(library, #name)) == NULL) \
        return "Web requests and encrypted connections need libcurl 7.66 or newer, and the one on this computer is " \
               "older";

    CURL_FUNCTIONS(FIND)
    curl_global_init(CURL_GLOBAL_DEFAULT);
    return NULL;
}
