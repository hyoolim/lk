#include "text.h"
#include "case_tables.h"

#define FIRST(self) ((const uint8_t *)(self)->first)
#define END(self) (FIRST(self) + (self)->length)

// Such as ASCII, where positions of characters and bytes are the same
#define IS_SINGLE(self) (text_length(self) == (self)->length)
#define IS_REST(byte) (((byte) & 0xc0) == 0x80)

#pragma region characters

int text_char_size(const uint8_t *at, const uint8_t *end) {
    int size = at[0] < 0x80 ? 1 : at[0] < 0xc2 ? 0 : at[0] < 0xe0 ? 2 : at[0] < 0xf0 ? 3 : at[0] < 0xf5 ? 4 : 0;

    if (size > end - at)
        return 0;

    for (int i = 1; i < size; i++) {
        if (!IS_REST(at[i]))
            return 0;
    }

    // Written longer than needed, half of a character, or too big
    if ((at[0] == 0xe0 && at[1] < 0xa0) || (at[0] == 0xed && at[1] > 0x9f) || (at[0] == 0xf0 && at[1] < 0x90) ||
        (at[0] == 0xf4 && at[1] > 0x8f))
        return 0;

    return size;
}

int text_read(const uint8_t *at, const uint8_t *end, uint32_t *c) {
    if (at[0] < 0x80) {
        *c = at[0];
        return 1;
    }

    switch (text_char_size(at, end)) {
    case 2:
        *c = (at[0] & 0x1fu) << 6 | (at[1] & 0x3fu);
        return 2;
    case 3:
        *c = (at[0] & 0x0fu) << 12 | (at[1] & 0x3fu) << 6 | (at[2] & 0x3fu);
        return 3;
    case 4:
        *c = (at[0] & 0x07u) << 18 | (at[1] & 0x3fu) << 12 | (at[2] & 0x3fu) << 6 | (at[3] & 0x3fu);
        return 4;
    default:
        *c = TEXT_BYTE + at[0];
        return 1;
    }
}

bool text_is_char(int64_t c) {
    return 0 <= c && c <= TEXT_LAST && (c < 0xd800 || c > 0xdfff || (TEXT_BYTE + 0x80 <= c && c <= TEXT_BYTE + 0xff));
}

int text_write(uint8_t *to, uint32_t c) {
    if (c < 0x80) {
        to[0] = (uint8_t)c;
        return 1;
    }

    if (TEXT_BYTE + 0x80 <= c && c <= TEXT_BYTE + 0xff) {
        to[0] = (uint8_t)(c - TEXT_BYTE);
        return 1;
    }

    if (c < 0x800) {
        to[0] = (uint8_t)(0xc0 | c >> 6);
        to[1] = (uint8_t)(0x80 | (c & 0x3f));
        return 2;
    }

    if (c < 0x10000) {
        to[0] = (uint8_t)(0xe0 | c >> 12);
        to[1] = (uint8_t)(0x80 | (c >> 6 & 0x3f));
        to[2] = (uint8_t)(0x80 | (c & 0x3f));
        return 3;
    }

    to[0] = (uint8_t)(0xf0 | c >> 18);
    to[1] = (uint8_t)(0x80 | (c >> 12 & 0x3f));
    to[2] = (uint8_t)(0x80 | (c >> 6 & 0x3f));
    to[3] = (uint8_t)(0x80 | (c & 0x3f));
    return 4;
}

int text_cmp_char(uint32_t c, const vec_t *text) {
    uint8_t bytes[4];
    int size = text_write(bytes, c), other = text->length;
    int cmp = memcmp(bytes, text->first, (size_t)(size < other ? size : other));

    return cmp != 0 ? cmp : size - other;
}

int text_cmp_bytes(uint32_t a, uint32_t b) {
    uint8_t left[4], right[4];
    int size = text_write(left, a), other = text_write(right, b);
    int cmp = memcmp(left, right, (size_t)(size < other ? size : other));

    return cmp != 0 ? cmp : size - other;
}

#pragma endregion
#pragma region positions

static const uint8_t *go_right(const uint8_t *at, const uint8_t *end) {
    int size = *at < 0x80 ? 1 : text_char_size(at, end);

    return at + (size > 0 ? size : 1);
}

// Gives the same characters as going right, since a character never starts inside of another one
static const uint8_t *go_left(const uint8_t *first, const uint8_t *at) {
    const uint8_t *start = at - 1;

    if (!IS_REST(*start))
        return start;

    for (int size = 2; size <= 4 && at - size >= first; size++) {
        if (!IS_REST(at[-size]))
            return text_char_size(at - size, at) == size ? at - size : start;
    }

    return start;
}

// False in the middle of a character
static bool is_start(const vec_t *self, int byte) {
    if (byte <= 0 || byte >= self->length || !IS_REST(FIRST(self)[byte]))
        return true;

    for (int i = byte - 1; i >= 0 && i >= byte - 3; i--) {
        if (!IS_REST(FIRST(self)[i]))
            return i + text_char_size(FIRST(self) + i, END(self)) <= byte;
    }

    return true;
}

// The information in a buffer is about one text, and others can start elsewhere in it
static void use_buffer(const vec_t *self) {
    struct vec_buf *buf = self->buf;

    if (buf->text_first != self->first) {
        buf->text_first = self->first;
        buf->place_byte = buf->end_byte = 0;
    }
}

int text_count(const vec_t *self) {
    use_buffer(self);

    if (self->buf->end_byte == self->length)
        return ((vec_t *)self)->chars = self->buf->end_at;

    const uint8_t *at = FIRST(self), *end = END(self);
    int count = 0;

    while (at < end) {
        // Most text is ASCII, so this goes over eight at a time
        for (uint64_t eight; end - at >= 8; at += 8, count += 8) {
            memcpy(&eight, at, 8);

            if ((eight & 0x8080808080808080u) != 0)
                break;
        }

        if (at < end) {
            at = go_right(at, end);
            count++;
        }
    }

    // It's the same text, only with something that's known about it now
    ((vec_t *)self)->chars = count;
    self->buf->end_byte = self->length;
    self->buf->end_at = count;
    return count;
}

// A place in a text, as both a position of a character and of a byte
struct place {
    int at;
    int byte;
};

// The last place is remembered, since the next one is often close to it
static struct place get_last(const vec_t *self) {
    const struct vec_buf *buf = self->buf;

    use_buffer(self);

    if (buf->place_byte == 0 || buf->place_byte > self->length)
        return (struct place){0, 0};

    return (struct place){buf->place_at, buf->place_byte};
}

static void set_last(const vec_t *self, struct place place) {
    self->buf->place_at = place.at;
    self->buf->place_byte = place.byte;
}

// Returns the byte where a character starts. The position has to be from 0 to the length
static int to_byte(const vec_t *self, int at) {
    int length = text_length(self);

    if (length == self->length)
        return at;

    // Going there doesn't say where the next one is
    if (at == 0 || at == length)
        return at == 0 ? 0 : self->length;

    struct place place = get_last(self);

    if (at < place.at / 2)
        place = (struct place){0, 0};

    else if (at > place.at && length - at < at - place.at)
        place = (struct place){length, self->length};

    const uint8_t *first = FIRST(self), *end = END(self), *c = first + place.byte;

    for (; place.at < at; place.at++)
        c = go_right(c, end);

    for (; place.at > at; place.at--)
        c = go_left(first, c);

    place.byte = (int)(c - first);
    set_last(self, place);
    return place.byte;
}

// The other way around, for a byte where a character starts
static int from_byte(const vec_t *self, int byte) {
    if (IS_SINGLE(self))
        return byte;

    struct place place = get_last(self);

    if (place.byte > byte)
        place = (struct place){0, 0};

    const uint8_t *end = END(self), *c = FIRST(self) + place.byte, *to = FIRST(self) + byte;

    for (; c < to; place.at++)
        c = go_right(c, end);

    place.byte = byte;
    set_last(self, place);
    return place.at;
}

#pragma endregion
#pragma region info

bool text_get(const vec_t *self, int at, uint32_t *c) {
    int length = text_length(self);

    if (at < 0)
        at += length;

    if (at < 0 || at >= length)
        return false;

    text_read(FIRST(self) + to_byte(self, at), END(self), c);
    return true;
}

// Returns the byte to start from, or -1 if that's after the end. Negative ones count from the end
static int get_start(const vec_t *self, int from) {
    int length = text_length(self);

    if (from < 0)
        from += length;

    return from >= length ? -1 : from <= 0 ? 0 : to_byte(self, from);
}

int text_find_byte(const vec_t *self, const vec_t *pattern, int byte) {
    // Half of a character can only be found where it's broken in the text too
    while ((byte = vec_find_vec(self, pattern, byte)) >= 0) {
        if (is_start(self, byte) && is_start(self, byte + pattern->length))
            return byte;

        if (++byte >= self->length)
            break;
    }

    return -1;
}

int text_find(const vec_t *self, const vec_t *pattern, int from) {
    int byte = get_start(self, from);

    byte = byte < 0 ? -1 : text_find_byte(self, pattern, byte);
    return byte < 0 ? -1 : from_byte(self, byte);
}

int text_find_char(const vec_t *self, uint32_t c, int from) {
    if (c < 0x80) {
        int byte = get_start(self, from);

        byte = byte < 0 ? -1 : vec_str_find(self, c, byte);
        return byte < 0 ? -1 : from_byte(self, byte);
    }

    vec_t *pattern = vec_str_alloc();

    text_push(pattern, c);

    int at = text_find(self, pattern, from);

    vec_free(pattern);
    return at;
}

int text_find_charset(const vec_t *self, const charset_t *pattern, int from) {
    int byte = get_start(self, from);

    if (byte < 0)
        return -1;

    const uint8_t *at = FIRST(self) + byte, *end = END(self);

    while (at < end) {
        uint32_t c;
        int size = text_read(at, end, &c);

        if (charset_has(pattern, c))
            return from_byte(self, (int)(at - FIRST(self)));

        at += size;
    }

    return -1;
}

#pragma endregion
#pragma region update

void text_slice_bytes(vec_t *self, int from, int length) {
    bool is_single = self->chars != 0 && IS_SINGLE(self);

    vec_slice(self, from, length);
    self->chars = is_single ? length : 0;
}

void text_concat(vec_t *self, vec_t *other) {
    int length = self->length, chars = self->chars, more = other->length;

    // Only worth it if someone asks for it, but then it saves going through all of it for every change
    if (more > 0 && (chars != 0 || (length == 0 && other->chars != 0)))
        chars += text_length(other);

    vec_concat(self, other);

    // Two halves can become one character
    self->chars = more == 0 || is_start(self, length) ? chars : 0;
}

// Keeps the characters from one position up to another
static void keep(vec_t *self, int start, int end) {
    int length = text_length(self);

    if (start == 0 && end == length)
        return;

    int first = to_byte(self, start), last = to_byte(self, end);

    vec_limit(self, last);
    vec_offset(self, first);
    self->chars = end - start;
}

void text_limit(vec_t *self, int limit) {
    int length = text_length(self);

    if (limit < 0)
        limit += length;

    if (limit >= 0 && limit < length)
        keep(self, 0, limit);
}

void text_offset(vec_t *self, int offset) {
    int length = text_length(self);

    if (offset < 0)
        offset += length;

    if (offset < 0 || offset > length)
        offset = length;

    keep(self, offset, length);
}

void text_slice(vec_t *self, int offset, int limit) {
    int length = text_length(self);

    if (offset < 0)
        offset += length;

    if (offset < 0 || offset > length)
        offset = length;

    if (limit < 0)
        limit += length - offset;

    // Both at once, since what's known about places is lost when it starts elsewhere
    keep(self, offset, limit >= 0 && limit < length - offset ? offset + limit : length);

    // Doesn't change it, but gives a small part its own buffer
    vec_slice(self, 0, self->length);
}

void text_push(vec_t *self, uint32_t c) {
    uint8_t bytes[4];
    int size = text_write(bytes, c);

    for (int i = 0; i < size; i++)
        vec_str_push(self, bytes[i]);
}

// Upper and lower case. The tables have no letters of ASCII, which are most of all text
static int32_t get_distance(const struct range *ranges, int count, uint32_t c) {
    int low = 0, high = count;

    while (low < high) {
        int middle = (low + high) / 2;

        if (c > ranges[middle].last)
            low = middle + 1;
        else
            high = middle;
    }

    if (low == count || c < ranges[low].first || (int32_t)(c - ranges[low].first) % ranges[low].step != 0)
        return 0;

    return ranges[low].by;
}

#define COUNT_OF(table) ((int)(sizeof(table) / sizeof((table)[0])))

static bool has_case(uint32_t c) {
    return ('a' <= c && c <= 'z') || ('A' <= c && c <= 'Z') || get_distance(to_upper, COUNT_OF(to_upper), c) != 0 ||
           get_distance(to_lower, COUNT_OF(to_lower), c) != 0;
}

static void set_case(vec_t *self, bool is_upper) {
    if (IS_SINGLE(self)) {
        uint8_t first = is_upper ? 'a' : 'A';

        for (int i = 0; i < self->length; i++) {
            uint32_t c = vec_str_get(self, i);

            if (first <= c && c <= first + 25u)
                vec_str_set(self, i, is_upper ? c - 'a' + 'A' : c - 'A' + 'a');
        }

        return;
    }

    enum { SIGMA = 0x3a3, LAST_SIGMA = 0x3c2 };
    const struct range *ranges = is_upper ? to_upper : to_lower;
    int count = is_upper ? COUNT_OF(to_upper) : COUNT_OF(to_lower);
    const struct longer *longer = is_upper ? to_longer_upper : to_longer_lower;
    int longer_count = is_upper ? COUNT_OF(to_longer_upper) : COUNT_OF(to_longer_lower);
    vec_t *result = vec_alloc(sizeof(uint8_t), self->length);
    bool is_in_word = false;
    uint32_t c, next;

    for (const uint8_t *at = FIRST(self), *end = END(self); at < end;) {
        at += text_read(at, end, &c);
        uint32_t new = c + (uint32_t)get_distance(ranges, count, c);

        if (c < 0x80) {
            if (is_upper ? 'a' <= c && c <= 'z' : 'A' <= c && c <= 'Z')
                new = is_upper ? c - 'a' + 'A' : c - 'A' + 'a';

        } else if (new == c) {
            const struct longer *found = NULL;

            for (int i = 0; i < longer_count && found == NULL; i++) {
                if (longer[i].from == c)
                    found = &longer[i];
            }

            if (found != NULL) {
                for (int i = 0; i < 2; i++)
                    text_push(result, found->to[i]);

                new = found->to[2];
                is_in_word = true;

                if (new == 0)
                    continue;
            }
        }

        // Greek has another one at the end of a word
        if (!is_upper && c == SIGMA && is_in_word && (at == end || (text_read(at, end, &next) > 0 && !has_case(next))))
            new = LAST_SIGMA;

        is_in_word = !is_upper && has_case(c);
        text_push(result, new);
    }

    vec_assign(self, result);
    vec_free(result);
}

void text_set_lower(vec_t *self) {
    set_case(self, false);
}

void text_set_upper(vec_t *self) {
    set_case(self, true);
}

void text_reverse(vec_t *self) {
    if (IS_SINGLE(self)) {
        vec_reverse(self);
        return;
    }

    vec_t *result = vec_alloc(sizeof(uint8_t), self->length);

    vec_resize(result, self->length);
    uint8_t *to = (uint8_t *)result->first + self->length;

    for (const uint8_t *at = FIRST(self), *end = END(self), *next; at < end; at = next) {
        next = go_right(at, end);
        to -= next - at;
        memcpy(to, at, (size_t)(next - at));
    }

    vec_assign(self, result);
    vec_free(result);
}

static void replace(vec_t *self, int start, int end, const void *data, int size) {
    vec_t *with = vec_str_alloc_from_data(data, size);

    vec_set_range(self, start, end, with);
    vec_free(with);
}

void text_set(vec_t *self, int at, uint32_t c) {
    uint8_t bytes[4];
    int size = text_write(bytes, c), length = text_length(self);

    if (at < 0)
        at += length;

    if (at < 0)
        return;

    if (at < length) {
        int start = to_byte(self, at), end = to_byte(self, at + 1);

        if (size == 1 && end - start == 1)
            vec_set(self, start, bytes);

        else
            replace(self, start, end, bytes, size);

        return;
    }

    // What's skipped to get there is 0
    int64_t needed = (int64_t)self->length + (at - length);

    if (needed > self->length)
        vec_resize(self, needed < INT_MAX ? (int)needed : INT_MAX);

    text_push(self, c);
}

void text_set_range(vec_t *self, int start, int end, vec_t *other) {
    int length = text_length(self);

    if (start < 0)
        start += length;

    if (end < 0)
        end += length;

    // There's nothing to replace after the end, or in a range that ends before it starts
    if (end > length)
        end = length;

    if (end < start)
        end = start;

    int first = to_byte(self, start), last = to_byte(self, end);

    // The other one can be the same text
    replace(self, first, last, other->first, other->length);
}

void text_swap(vec_t *self, int x, int y) {
    if (IS_SINGLE(self)) {
        vec_swap(self, x, y);
        return;
    }

    uint32_t at_x, at_y;

    text_get(self, x, &at_x);
    text_get(self, y, &at_y);
    text_set(self, x, at_y);
    text_set(self, y, at_x);
}

#pragma endregion
#pragma region files

// Reads the bytes of one character. If they turn out not to be one, it leaves all but the first for the next read
static bool read_char(FILE *stream, vec_t *to, uint32_t *c) {
    uint8_t bytes[4];
    int first = fgetc(stream), count = 1;

    if (first == EOF)
        return false;

    bytes[0] = (uint8_t)first;

    int size = first < 0xc2 ? 1 : first < 0xe0 ? 2 : first < 0xf0 ? 3 : first < 0xf5 ? 4 : 1;

    while (count < size) {
        int next = fgetc(stream);

        if (next == EOF)
            break;

        bytes[count++] = (uint8_t)next;

        if (!IS_REST(next))
            break;
    }

    size = text_read(bytes, bytes + count, c);

    while (count > size)
        ungetc(bytes[--count], stream);

    for (int i = 0; i < size; i++)
        vec_str_push(to, bytes[i]);

    return true;
}

vec_t *text_alloc_from_file_until_char(FILE *stream, uint32_t pattern) {
    if (pattern < 0x80)
        return vec_str_alloc_from_file_until_char(stream, pattern);

    if (vec_is_stream_at_end(stream))
        return NULL;

    vec_t *self = vec_str_alloc();
    uint32_t c;

    while (read_char(stream, self, &c) && c != pattern) {
    }

    return self;
}

vec_t *text_alloc_from_file_until_charset(FILE *stream, const charset_t *pattern) {
    if (vec_is_stream_at_end(stream))
        return NULL;

    vec_t *self = vec_str_alloc();
    uint32_t c;

    while (read_char(stream, self, &c) && !charset_has(pattern, c)) {
    }

    return self;
}

// How many bytes there are of a character at the end that may go on
static int get_unfinished(const vec_t *self) {
    const uint8_t *end = END(self);

    for (int count = 1; count <= 3 && count <= self->length; count++) {
        uint8_t byte = end[-count];

        if (!IS_REST(byte))
            return count < (byte < 0xc2 ? 1 : byte < 0xe0 ? 2 : byte < 0xf0 ? 3 : 4) ? count : 0;
    }

    return 0;
}

vec_t *text_alloc_from_file_with_length(FILE *stream, int length) {
    // Every character has at least one byte
    vec_t *self = vec_str_alloc_from_file_with_length(stream, (size_t)length);

    if (self->length < length)
        return self;

    for (int count = get_unfinished(self); count > 0; count--)
        ungetc((int)vec_str_pop(self), stream);

    uint32_t c;

    for (int left = length - text_length(self); left > 0 && read_char(stream, self, &c); left--) {
    }

    return self;
}

#pragma endregion
