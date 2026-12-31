#include "http.h"
#include <stdint.h>
#include <string.h>
#include <strings.h>

enum { MAX_LINE_OF_CHUNK = 1024 };

static bool is_digit(char ch) {
    return ch >= '0' && ch <= '9';
}

// What names of methods and headers are made of
static bool is_token(const char *text, size_t size) {
    for (size_t i = 0; i < size; i++) {
        char ch = text[i], lower = (char)(ch | 0x20);

        if (!is_digit(ch) && !(lower >= 'a' && lower <= 'z') && (ch == '\0' || strchr("!#$%&'*+-.^_`|~", ch) == NULL))
            return false;
    }

    return size > 0;
}

static bool is_same(const char *text, size_t size, const char *other) {
    return size == strlen(other) && strncasecmp(text, other, size) == 0;
}

// The next part of a list with commas, without the spaces around it
static bool next_part(const char **text, size_t *size, const char **part, size_t *part_size) {
    if (*size == 0)
        return false;

    const char *comma = memchr(*text, ',', *size);
    size_t taken = comma != NULL ? (size_t)(comma - *text) : *size;

    *part = *text;
    *part_size = taken;

    while (*part_size > 0 && (**part == ' ' || **part == '\t')) {
        (*part)++;
        (*part_size)--;
    }

    while (*part_size > 0 && ((*part)[*part_size - 1] == ' ' || (*part)[*part_size - 1] == '\t'))
        (*part_size)--;

    taken += comma != NULL;
    *text += taken;
    *size -= taken;
    return true;
}

static int read_first_line(const char *line, size_t size, struct http_head *head) {
    const char *space = memchr(line, ' ', size);

    if (space == NULL || !is_token(line, (size_t)(space - line)))
        return 400;

    head->method_size = (size_t)(space - line);
    head->target_at = head->method_size + 1;

    const char *target = line + head->target_at, *second = memchr(target, ' ', size - head->target_at);

    if (second == NULL || second == target)
        return 400;

    head->target_size = (size_t)(second - target);

    for (size_t i = 0; i < head->target_size; i++) {
        if (target[i] < '!' || target[i] > '~')
            return 400;
    }

    const char *version = second + 1;
    size_t version_size = size - (size_t)(version - line);

    if (version_size != 8 || memcmp(version, "HTTP/", 5) != 0 || !is_digit(version[5]) || version[6] != '.' ||
        !is_digit(version[7]))
        return 400;

    if (version[5] != '1')
        return 505;

    head->is_kept = version[7] != '0';
    return HTTP_DONE;
}

int http_read_head(const char *data, size_t size, size_t max_size, struct http_head *head) {
    memset(head, 0, sizeof(*head));

    // Some send an empty line in front
    size_t at = size >= 2 && data[0] == '\r' && data[1] == '\n' ? 2 : 0;
    size_t start = at;
    int hosts = 0, lengths = 0;
    bool is_first = true, is_old = false;

    for (;;) {
        const char *end = memchr(data + at, '\n', size - at);

        if (end == NULL)
            return size >= max_size ? 431 : HTTP_MORE;

        size_t next = (size_t)(end - data) + 1;

        if (next > max_size)
            return 431;

        if (next - at < 2 || data[next - 2] != '\r')
            return 400;

        const char *line = data + at;
        size_t line_size = next - at - 2;

        if (is_first) {
            int result = read_first_line(line, line_size, head);

            if (result != HTTP_DONE)
                return result;

            head->target_at += start;
            head->headers_at = next;
            is_old = !head->is_kept;
            is_first = false;
            at = next;
            continue;
        }

        if (line_size == 0) {
            head->headers_size = at - head->headers_at;
            head->size = next;
            break;
        }

        const char *colon = memchr(line, ':', line_size);

        if (colon == NULL || !is_token(line, (size_t)(colon - line)))
            return 400;

        size_t name_size = (size_t)(colon - line), value_size;
        const char *rest = colon + 1, *value, *part;
        size_t rest_size = line_size - name_size - 1, part_size;

        for (size_t i = 0; i < rest_size; i++) {
            unsigned char ch = (unsigned char)rest[i];

            if ((ch < ' ' && ch != '\t') || ch == 0x7f)
                return 400;
        }

        if (is_same(line, name_size, "host"))
            hosts++;

        else if (is_same(line, name_size, "content-length")) {
            value = rest;
            value_size = rest_size;

            while (value_size > 0 && (*value == ' ' || *value == '\t')) {
                value++;
                value_size--;
            }

            while (value_size > 0 && (value[value_size - 1] == ' ' || value[value_size - 1] == '\t'))
                value_size--;

            if (value_size == 0 || ++lengths > 1)
                return 400;

            for (size_t i = 0; i < value_size; i++) {
                if (!is_digit(value[i]))
                    return 400;

                // Too big for anyone, and the same for the server
                head->body_size =
                    head->body_size > SIZE_MAX / 20 ? SIZE_MAX / 2 : head->body_size * 10 + (size_t)(value[i] - '0');
            }

        } else if (is_same(line, name_size, "transfer-encoding")) {
            while (next_part(&rest, &rest_size, &part, &part_size)) {
                if (head->is_chunked)
                    return 400;

                if (!is_same(part, part_size, "chunked"))
                    return 501;

                head->is_chunked = true;
            }

        } else if (is_same(line, name_size, "connection")) {
            while (next_part(&rest, &rest_size, &part, &part_size)) {
                if (is_same(part, part_size, "close"))
                    head->is_kept = false;
            }

        } else if (is_same(line, name_size, "expect")) {
            while (next_part(&rest, &rest_size, &part, &part_size))
                head->wants_continue |= is_same(part, part_size, "100-continue");
        }

        at = next;
    }

    if (hosts > 1 || (hosts == 0 && !is_old) || (head->is_chunked && (lengths > 0 || is_old)))
        return 400;

    return HTTP_DONE;
}

static int hex_digit(char ch) {
    char lower = (char)(ch | 0x20);

    return is_digit(ch) ? ch - '0' : lower >= 'a' && lower <= 'f' ? lower - 'a' + 10 : -1;
}

int http_read_chunks(char *data, size_t size, size_t max_size, struct http_chunks *c) {
    for (;;) {
        if (c->state == HTTP_CHUNK_DATA) {
            size_t taken = size - c->read_at < c->left ? size - c->read_at : c->left;

            memmove(data + c->write_at, data + c->read_at, taken);
            c->read_at += taken;
            c->write_at += taken;
            c->left -= taken;

            if (c->left > 0)
                return HTTP_MORE;

            c->state = HTTP_CHUNK_END;
        }

        const char *line = data + c->read_at, *end = memchr(line, '\n', size - c->read_at);

        if (end == NULL)
            return size - c->read_at > MAX_LINE_OF_CHUNK ? 400 : HTTP_MORE;

        size_t line_size = (size_t)(end - line);

        if (line_size == 0 || line_size > MAX_LINE_OF_CHUNK || line[line_size - 1] != '\r')
            return 400;

        line_size--;
        c->read_at += line_size + 2;

        if (c->state == HTTP_CHUNK_END) {
            if (line_size != 0)
                return 400;

            c->state = HTTP_CHUNK_SIZE;

        } else if (c->state == HTTP_CHUNK_LAST) {
            // Headers after the body don't get used
            if (line_size == 0)
                return HTTP_DONE;

        } else {
            size_t digits = 0;

            while (digits < line_size && hex_digit(line[digits]) >= 0) {
                if (digits == 8)
                    return 413;

                c->left = c->left * 16 + (size_t)hex_digit(line[digits++]);
            }

            if (digits == 0 ||
                (digits < line_size && line[digits] != ';' && line[digits] != ' ' && line[digits] != '\t'))
                return 400;

            if (c->left > max_size - c->write_at)
                return 413;

            c->state = c->left == 0 ? HTTP_CHUNK_LAST : HTTP_CHUNK_DATA;
        }
    }
}

const char *http_reason(int status) {
    static const struct {
        int status;
        const char *reason;
    } reasons[] = {
        {200, "OK"},
        {201, "Created"},
        {202, "Accepted"},
        {204, "No Content"},
        {206, "Partial Content"},
        {301, "Moved Permanently"},
        {302, "Found"},
        {303, "See Other"},
        {304, "Not Modified"},
        {307, "Temporary Redirect"},
        {308, "Permanent Redirect"},
        {400, "Bad Request"},
        {401, "Unauthorized"},
        {403, "Forbidden"},
        {404, "Not Found"},
        {405, "Method Not Allowed"},
        {408, "Request Timeout"},
        {409, "Conflict"},
        {410, "Gone"},
        {411, "Length Required"},
        {413, "Content Too Large"},
        {415, "Unsupported Media Type"},
        {416, "Range Not Satisfiable"},
        {422, "Unprocessable Content"},
        {429, "Too Many Requests"},
        {431, "Request Header Fields Too Large"},
        {500, "Internal Server Error"},
        {501, "Not Implemented"},
        {503, "Service Unavailable"},
        {505, "HTTP Version Not Supported"},
    };

    for (size_t i = 0; i < sizeof(reasons) / sizeof(reasons[0]); i++) {
        if (reasons[i].status == status)
            return reasons[i].reason;
    }

    return "";
}
