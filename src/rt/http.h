#ifndef HTTP_H
#define HTTP_H
#include <stdbool.h>
#include <stddef.h>

// Reads what a browser sends, as in RFC 9112. It's strict, since a server in front that reads something strange in
// another way could be made to let a second request through

enum { HTTP_MORE = 0, HTTP_DONE = 1 }; // Everything else is the status to answer with

struct http_head {
    size_t size; // Of all of it, up to where the body starts
    size_t method_size;
    size_t target_at, target_size;
    size_t headers_at, headers_size;
    size_t body_size;
    bool is_chunked, is_kept, wants_continue;
};

// Where it is in a body that comes in chunks. Starts with zeros
struct http_chunks {
    size_t read_at;  // What's before was read
    size_t write_at; // And its content put together ends here
    size_t left;     // Of the chunk
    enum { HTTP_CHUNK_SIZE, HTTP_CHUNK_DATA, HTTP_CHUNK_END, HTTP_CHUNK_LAST } state;
};

int http_read_head(const char *data, size_t size, size_t max_size, struct http_head *head);

// Puts the content of the chunks together at the start of the data
int http_read_chunks(char *data, size_t size, size_t max_size, struct http_chunks *chunks);

const char *http_reason(int status);
#endif
