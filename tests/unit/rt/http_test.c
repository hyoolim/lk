#include "greatest.h"
#include "http.h"
#include <stdint.h>
#include <stdlib.h>

static struct http_head head;

static int read_head(const char *text) {
    return http_read_head(text, strlen(text), 1000, &head);
}

TEST reads_a_head(void) {
    const char *text =
        "POST /orders?a=1 HTTP/1.1\r\nHost: a.com\r\ncontent-LENGTH:  12 \r\nExpect: 100-continue\r\n\r\nrest";

    ASSERT_EQ(HTTP_DONE, read_head(text));
    ASSERT_EQ(4, head.method_size);
    ASSERT_STRN_EQ("/orders?a=1", text + head.target_at, head.target_size);
    ASSERT_STRN_EQ("Host", text + head.headers_at, 4);
    ASSERT_STRN_EQ("\r\nrest", text + head.headers_at + head.headers_size, 6);
    ASSERT_STR_EQ("rest", text + head.size);
    ASSERT_EQ(12, head.body_size);
    ASSERT(head.is_kept && head.wants_continue && !head.is_chunked);
    ASSERT_EQ(HTTP_DONE, read_head("\r\nGET / HTTP/1.0\r\n\r\n"));
    ASSERT(!head.is_kept);
    ASSERT_EQ(HTTP_DONE,
              read_head("GET / HTTP/1.1\r\nHost:\r\nConnection: a, Close\r\nTransfer-Encoding: Chunked\r\n\r\n"));
    ASSERT(!head.is_kept && head.is_chunked);
    PASS();
}

TEST waits_for_the_rest(void) {
    const char *text = "GET / HTTP/1.1\r\nHost: a.com\r\n\r\n";

    for (size_t i = 0; i < strlen(text); i++)
        ASSERT_EQ(HTTP_MORE, http_read_head(text, i, 1000, &head));

    ASSERT_EQ(431, http_read_head(text, 20, 20, &head));
    ASSERT_EQ(431, http_read_head(text, strlen(text), 20, &head));
    PASS();
}

// Two readers that take one of these in different ways could be made to see different requests
TEST refuses_what_is_not_clear(void) {
    static const struct {
        int status;
        const char *text;
    } all[] = {
        {400, "GET / HTTP/1.1\n\n"},
        {400, "GET / HTTP/1.1\r\n\r\n"},
        {400, "GET  / HTTP/1.1\r\n"},
        {400, "GET / HTTP/1.1 \r\n"},
        {400, "GET /\r\n"},
        {400, "GET /\xc3\xa9 HTTP/1.1\r\n"},
        {400, "G(T / HTTP/1.1\r\n"},
        {400, "GET / http/1.1\r\n"},
        {505, "GET / HTTP/2.0\r\n"},
        {400, "GET / HTTP/1.1\r\nHost : a\r\n"},
        {400, "GET / HTTP/1.1\r\nHost: a\r\n b\r\n"},
        {400, "GET / HTTP/1.1\r\nHost: a\r\nHost: a\r\n\r\n"},
        {400, "GET / HTTP/1.1\r\nHost: a\rb\r\n"},
        {400, "GET / HTTP/1.1\r\nno colon\r\n"},
        {400, "POST / HTTP/1.1\r\nContent-Length: +5\r\n"},
        {400, "POST / HTTP/1.1\r\nContent-Length: 5, 5\r\n"},
        {400, "POST / HTTP/1.1\r\nContent-Length:\r\n"},
        {400, "POST / HTTP/1.1\r\nContent-Length: 5\r\nContent-Length: 5\r\n"},
        {400, "POST / HTTP/1.1\r\nHost: a\r\nContent-Length: 5\r\nTransfer-Encoding: chunked\r\n\r\n"},
        {400, "POST / HTTP/1.0\r\nTransfer-Encoding: chunked\r\n\r\n"},
        {400, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked, chunked\r\n"},
        {501, "POST / HTTP/1.1\r\nTransfer-Encoding: gzip, chunked\r\n"},
    };

    for (size_t i = 0; i < sizeof(all) / sizeof(all[0]); i++)
        ASSERT_EQ_FMTm(all[i].text, all[i].status, read_head(all[i].text), "%d");

    ASSERT_EQ(HTTP_DONE, read_head("POST / HTTP/1.1\r\nHost: a\r\nContent-Length: 99999999999999999999999999\r\n\r\n"));
    ASSERT(head.body_size > SIZE_MAX / 20);
    PASS();
}

static int read_chunks(const char *text, size_t step, char *data, struct http_chunks *chunks) {
    int result = HTTP_MORE;

    memset(chunks, 0, sizeof(*chunks));
    strcpy(data, text);

    for (size_t size = step; result == HTTP_MORE && size < strlen(text) + step; size += step)
        result = http_read_chunks(data, size < strlen(text) ? size : strlen(text), 100, chunks);

    return result;
}

TEST reads_chunks(void) {
    char data[200];
    struct http_chunks chunks;
    const char *text = "5;a=b\r\nHello\r\nC\r\n, it's\r\nme.!\r\n0\r\nMore: 1\r\n\r\nGET";

    // However it arrives
    for (size_t step = 1; step <= strlen(text); step++) {
        ASSERT_EQ(HTTP_DONE, read_chunks(text, step, data, &chunks));
        ASSERT_EQ(17, chunks.write_at);
        ASSERT_STRN_EQ("Hello, it's\r\nme.!", data, 17);
        ASSERT_STR_EQ("GET", data + chunks.read_at);
    }

    ASSERT_EQ(400, read_chunks("5\nHello", 7, data, &chunks));
    ASSERT_EQ(400, read_chunks("x\r\n", 1, data, &chunks));
    ASSERT_EQ(400, read_chunks("\r\n", 1, data, &chunks));
    ASSERT_EQ(400, read_chunks("1\r\nabc\r\n", 1, data, &chunks));
    ASSERT_EQ(413, read_chunks("65\r\n", 1, data, &chunks));
    ASSERT_EQ(413, read_chunks("fffffffffffffffff\r\n", 1, data, &chunks));
    ASSERT_EQ(HTTP_MORE, read_chunks("5\r\nHello\r\n0\r\n", 1, data, &chunks));
    PASS();
}

// Changes of good requests, in memory that ends right behind them
TEST survives_anything(void) {
    const char *text =
        "POST /a HTTP/1.1\r\nHost: a\r\nTransfer-Encoding: chunked\r\nConnection: close\r\n\r\n5\r\nHello\r\n0\r\n\r\n";
    size_t size = strlen(text);

    srand(1);

    for (int i = 0; i < 100000; i++) {
        size_t cut = (size_t)rand() % (size + 1);
        char *data = malloc(cut + 1), *exact;

        memcpy(data, text, cut);

        for (int k = rand() % 4; k > 0 && cut > 0; k--)
            data[(size_t)rand() % cut] = "\r\n :,;0a\x7f\xff\t"[rand() % 11];

        exact = realloc(data, cut > 0 ? cut : 1);

        if (http_read_head(exact, cut, 1000, &head) == HTTP_DONE) {
            struct http_chunks chunks = {0};

            ASSERT(head.size <= cut && head.headers_at + head.headers_size <= cut);
            http_read_chunks(exact + head.size, cut - head.size, 100, &chunks);
            ASSERT(chunks.write_at <= chunks.read_at && chunks.read_at <= cut - head.size);
        }

        free(exact);
    }

    PASS();
}

GREATEST_MAIN_DEFS();

int main(int argc, char **argv) {
    GREATEST_MAIN_BEGIN();
    RUN_TEST(reads_a_head);
    RUN_TEST(waits_for_the_rest);
    RUN_TEST(refuses_what_is_not_clear);
    RUN_TEST(reads_chunks);
    RUN_TEST(survives_anything);
    GREATEST_MAIN_END();
}
