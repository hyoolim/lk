#include "vec.h"
#include <errno.h>

#pragma region vec

// The largest one that can be reached by doubling
enum { MAX_CAPACITY = 1 << 30 };

static struct vec_buf *vec_buf_alloc(int item_size, int capacity) {
    struct vec_buf *self;
    int c = 8;

    if (capacity > MAX_CAPACITY)
        ERR("Unable to allocate vector, since it's too long!");

    while (capacity > c)
        c *= 2;

    self = mem_alloc(sizeof(struct vec_buf) + (size_t)item_size * c);
    self->capacity = c;
    self->used = 0;
    self->item_size = item_size;
    self->ref_count = 1;
    self->place_byte = self->end_byte = 0;
    self->text_first = NULL;
    return self;
}

static void vec_buf_free(struct vec_buf *self) {
    if (--self->ref_count == 0)
        mem_free(self);
}

vec_t *vec_alloc(int item_size, int capacity) {
    vec_t *self = mem_alloc(sizeof(vec_t));
    vec_init(self, item_size, capacity);
    return self;
}

vec_t *vec_clone(vec_t *self) {
    vec_t *clone = mem_alloc(sizeof(vec_t));
    vec_copy(clone, self);
    return clone;
}

// Shallow copy — shares src's buf (COW: writes trigger a new allocation in vec_prepupdate)
void vec_copy(vec_t *self, vec_t *src) {
    (self->buf = src->buf)->ref_count++;
    self->first = src->first;
    self->length = src->length;
    self->chars = src->chars;
}

// Same as vec_copy, for a self that already holds a buf
void vec_assign(vec_t *self, vec_t *src) {
    struct vec_buf *old = self->buf;

    vec_copy(self, src);
    vec_buf_free(old);
}

void vec_init(vec_t *self, int item_size, int capacity) {
    self->buf = vec_buf_alloc(item_size, capacity);
    self->first = self->buf->items;
    self->length = 0;
    self->chars = 0;
}

void vec_fin(vec_t *self) {
    vec_buf_free(self->buf);
}

void vec_free(vec_t *self) {
    vec_buf_free(self->buf);
    mem_free(self);
}

static void vec_prepupdate(vec_t *self, int at, int new_length) {
    struct vec_buf *bd = self->buf;
    int newcap = bd->capacity, ilen = bd->item_size;
    int skipped = (int)((self->first - bd->items) / ilen); // Items cut from the front still use up capacity

    // Reclaim skipped items once they outnumber what's left, so that a queue doesn't grow forever
    if (skipped + new_length > newcap && bd->ref_count == 1 && skipped > self->length) {
        memmove(bd->items, self->first, (size_t)ilen * self->length);
        self->first = bd->items;
        skipped = 0;
    }

    if (skipped + new_length > newcap) {
        if (new_length > MAX_CAPACITY - skipped)
            ERR("Unable to resize vector, since it's too long!");

        do {
            newcap *= 2;
        } while (skipped + new_length > newcap);

        if (bd->ref_count > 1) {
            bd->ref_count--;
            bd = self->buf = vec_buf_alloc(ilen, new_length);
            memcpy(bd->items, self->first, (size_t)ilen * self->length);
            self->first = bd->items;

        } else {
            ptrdiff_t d = self->first - bd->items;
            bd = self->buf = mem_resize(bd, sizeof(struct vec_buf) + (size_t)ilen * newcap);
            bd->capacity = newcap;
            self->first = bd->items + d;
        }

        // New buffer if replacing an existing item in a shared buffer
    } else if (bd->ref_count > 1 && skipped + at < bd->used) {
        bd->ref_count--;
        bd = self->buf = vec_buf_alloc(ilen, new_length > self->length ? new_length : self->length);
        memcpy(bd->items, self->first, (size_t)ilen * self->length);
        self->first = bd->items;
    }

    bd->used = (int)(new_length + (self->first - bd->items) / ilen);
    bd->hash_length = 0;
    bd->place_byte = bd->end_byte = 0;
    self->length = new_length;
    self->chars = 0;
}

// What used to be there can still be in the buffer
static void clear_new(vec_t *self, int from, int to) {
    memset(VEC_AT(self, from), 0, (size_t)self->buf->item_size * (to - from));
}

void vec_clear(vec_t *self) {
    vec_limit(self, 0);
}

void vec_concat(vec_t *self, vec_t *other) {
    int sc = self->length, vc = other->length;
    int sl = self->buf->item_size, vl = other->buf->item_size;

    if (vc > MAX_CAPACITY - sc)
        ERR("Unable to resize vector, since it's too long!");

    vec_prepupdate(self, sc, sc + vc);

    if (sl == vl)
        memcpy(self->first + (ptrdiff_t)sl * sc, other->first, (size_t)vl * vc);
    else
        NYI("Cannot concat differently sized buffers");
}

#define SETITEM(self, t, i, v) \
    do { \
        *(t *)VEC_AT(self, i) = *(t *)v; \
    } while (0)
#define SETANYITEM(self, i, v) \
    do { \
        switch ((self)->buf->item_size) { \
        case sizeof(char): \
            SETITEM((self), char, (i), (v)); \
            break; \
        case sizeof(short): \
            SETITEM((self), short, (i), (v)); \
            break; \
        case sizeof(long): \
            SETITEM((self), long, (i), (v)); \
            break; \
        default: \
            memmove(VEC_AT(self, i), (v), (self)->buf->item_size); \
            break; \
        } \
    } while (0)

void vec_insert(vec_t *self, int at, void *value) {
    int length = self->length;

    if (at < 0)
        at += length;

    if (at < 0)
        return;

    if (at > length)
        vec_set(self, at, value);

    else {
        int ilen = self->buf->item_size;
        vec_prepupdate(self, at, length + 1);
        memmove(
            self->first + (ptrdiff_t)ilen * (at + 1), self->first + (ptrdiff_t)ilen * at, (size_t)ilen * (length - at));
    }
    SETANYITEM(self, at, value);
}

void vec_limit(vec_t *self, int limit) {
    if (limit < 0)
        limit += self->length;

    if (limit >= 0 && limit < self->length) {
        self->length = limit;
        self->chars = 0;
    }
}

void vec_offset(vec_t *self, int offset) {
    if (offset < 0)
        offset += self->length;
    if (offset == 0)
        return;

    self->chars = 0;

    if (offset < 0 || offset >= self->length)
        self->length = 0;
    else {
        self->first += (ptrdiff_t)offset * self->buf->item_size;
        self->length -= offset;
    }
}

void vec_remove(vec_t *self, int at) {
    int length = self->length;

    if (at < 0)
        at += length;

    if (at < 0 || at >= length)
        return;

    // Skips the first item instead of moving all the others, so that a list can be used as a queue
    if (at == 0) {
        vec_offset(self, 1);

    } else {
        int ilen = self->buf->item_size, new_length = length - 1;
        vec_prepupdate(self, at, new_length);

        if (at < new_length)
            memmove(self->first + (ptrdiff_t)ilen * at,
                    self->first + (ptrdiff_t)ilen * (at + 1),
                    (size_t)ilen * (new_length - at));
    }
}

void vec_resize(vec_t *self, int length) {
    int old_length = self->length;

    if (length <= old_length)
        return;

    vec_prepupdate(self, old_length, length);
    clear_new(self, old_length, length);
}

#define SWAPITEMS(t) \
    do { \
        t a; \
        t b; \
        for (; i < half; i++) { \
            a = *((t *)from + i); \
            b = *((t *)from + length - i - 1); \
            *((t *)to + i) = b; \
            *((t *)to + length - i - 1) = a; \
        } \
    } while (0)

void vec_reverse(vec_t *self) {
    struct vec_buf *bd = self->buf;
    int ilen = bd->item_size, i = 0, length = self->length, half = (length + 1) / 2;
    char *from = self->first, *to;

    if (bd->ref_count > 1) {
        vec_buf_free(bd);
        bd = self->buf = vec_buf_alloc(ilen, length);
        bd->used = length;
        to = self->first = bd->items;

    } else {
        to = from;
        bd->hash_length = 0;
        bd->place_byte = bd->end_byte = 0;
    }

    self->chars = 0;

    switch (self->buf->item_size) {
    case sizeof(char):
        SWAPITEMS(char);
        break;
    case sizeof(short):
        SWAPITEMS(short);
        break;
    case sizeof(long):
        SWAPITEMS(long);
        break;
    default: {
        char *a = mem_alloc((size_t)ilen * 2);
        char *b = a + ilen;

        for (; i < half; i++) {
            ptrdiff_t x = (ptrdiff_t)ilen * i, y = (ptrdiff_t)ilen * (length - i - 1);

            memcpy(a, from + x, ilen);
            memcpy(b, from + y, ilen);
            memcpy(to + x, b, ilen);
            memcpy(to + y, a, ilen);
        }

        mem_free(a);
    }
    }
}

void vec_set(vec_t *self, int at, void *value) {
    int length = self->length;

    if (at < 0)
        at += length;

    if (at < 0)
        return;

    if (at >= MAX_CAPACITY)
        ERR("Unable to resize vector, since it's too long!");

    // What it leaves out in between changes too, and others that share the buffer can have items there
    vec_prepupdate(self, at < length ? at : length, at >= length ? at + 1 : length);

    if (at > length)
        clear_new(self, length, at);

    SETANYITEM(self, at, value);
}

void vec_set_range(vec_t *self, int start, int end, vec_t *other) {
    int length = self->length, count = other->length;
    size_t item_size = (size_t)self->buf->item_size;

    if (start < 0)
        start += length;
    if (end < 0)
        end += length;

    // There's nothing to replace after the end
    if (end > length)
        end = length;

    // Same for one that ends before it starts
    if (end < start)
        end = start;

    if (start < 0 || (count == 0 && end == start))
        return;

    if (count > MAX_CAPACITY - length)
        ERR("Unable to resize vector, since it's too long!");

    // Both can be the same, or share their items
    vec_t with;
    vec_copy(&with, other);

    if (start > length) {
        vec_resize(self, start);
        length = start;
    }

    vec_prepupdate(self, start, length - (end - start) + count);
    memmove(VEC_AT(self, start + count), VEC_AT(self, end), item_size * (length - end));
    memcpy(VEC_AT(self, start), with.first, item_size * count);
    vec_fin(&with);
}

void vec_slice(vec_t *self, int offset, int limit) {
    vec_offset(self, offset);
    vec_limit(self, limit);

    struct vec_buf *old = self->buf;

    // A small part of a big one that others use would make them copy all of it for their next change
    if (old->ref_count > 1 && self->length < old->used / 2) {
        size_t size = (size_t)old->item_size * self->length;

        self->buf = vec_buf_alloc(old->item_size, self->length > 0 ? self->length : 1);
        self->buf->used = self->length;
        memcpy(self->buf->items, self->first, size);
        self->first = self->buf->items;
        vec_buf_free(old);
    }
}

// Both have to be inside
void vec_swap(vec_t *self, int a, int b) {
    int item_size = self->buf->item_size;

    // Copies the buffer if others share it
    vec_prepupdate(self, 0, self->length);

    char *x = VEC_AT(self, a), *y = VEC_AT(self, b);

    for (int i = 0; i < item_size; i++) {
        char t = x[i];
        x[i] = y[i];
        y[i] = t;
    }
}

int vec_cmp(const vec_t *self, const vec_t *other) {
    if (self == other)
        return 0;
    else {
        int sc = self->length, oc = other->length, d = sc - oc;

        if (self->first == other->first)
            return d;
        else {
            int m = d > 0 ? oc : sc;

            if (self->buf->item_size == other->buf->item_size) {
                int rd = memcmp(self->first, other->first, (size_t)self->buf->item_size * m);
                return rd == 0 ? d : rd;

            } else {
                abort();
            }
        }
    }
}

// Negative ones count from the end, like positions do
static int get_start(const vec_t *self, int offset) {
    if (offset < 0)
        offset += self->length;

    return offset < 0 ? 0 : offset;
}

int vec_find_vec(const vec_t *self, const vec_t *pattern, int offset) {
    int self_length = self->length, pattern_length = pattern->length;

    offset = get_start(self, offset);

    if (pattern_length == 0)
        return offset < self_length ? offset : -1;
    if (pattern_length > self_length)
        return -1;
    if (pattern_length == 1)
        return vec_str_find(self, vec_str_get(pattern, 0), offset);
    else {
        switch (self->buf->item_size) {
        case sizeof(uint8_t): {
            // Boyer-Moore-Horspool
            uint8_t *s = (uint8_t *)self->first;
            uint8_t *p = (uint8_t *)pattern->first;
            int i, j, k, skip[256];

            for (k = 0; k < 256; k++)
                skip[k] = pattern_length;

            for (k = 0; k < pattern_length - 1; k++)
                skip[p[k]] = pattern_length - k - 1;

            if (offset > self_length - pattern_length)
                return -1;

            for (k = offset + pattern_length - 1; k < self_length; k += skip[s[k] & 255]) {
                for (j = pattern_length - 1, i = k; j >= 0 && s[i] == p[j]; j--)
                    i--;

                if (j == -1)
                    return i + 1;
            }
            break;
        }
        default:
            BUG("Invalid item size in vec_find_vec\n");
        }
        return -1;
    }
}

void *vec_get(const vec_t *self, int at) {
    int length = self->length;

    if (at < 0)
        at += length;
    return at < 0 || at >= length ? NULL : VEC_AT(self, at);
}

int vec_hc(const vec_t *self) {
    struct vec_buf *buf = self->buf;

    if (self->length > 0 && self->length == buf->hash_length && self->first == buf->hash_first)
        return buf->hash;

    register const uint8_t *beg = (uint8_t *)self->first;
    register const uint8_t *end = beg + (ptrdiff_t)self->buf->item_size * self->length;
    uint32_t bits = 5381;

    for (; beg < end; beg++) {
        bits += bits << 5;
        bits += *beg;
    }

    // Negative ones lose their sign
    int hc = (int)((bits & 0x80000000u ? 0u - bits : bits) & INT_MAX);

    buf->hash = hc;
    buf->hash_length = self->length;
    buf->hash_first = self->first;
    return hc;
}

bool vec_print_to_stream(const vec_t *self, FILE *stream) {
    size_t length = (size_t)self->length;

    return length == 0 || fwrite(self->first, self->buf->item_size, length, stream) == length;
}

#pragma endregion
#pragma region string

#define UNTIL(check) \
    do { \
        int i, c = 64; \
        vec_t *self = vec_alloc(sizeof(uint8_t), c); \
        int ch; \
        for (i = 0; (ch = fgetc(stream)) != EOF; i++) { \
            if (i >= c) { \
                do { \
                    c *= 2; \
                } while (i >= c); \
                self->buf = mem_resize(self->buf, sizeof(struct vec_buf) + (size_t)self->buf->item_size * c); \
                self->buf->capacity = (c); \
                self->first = (self)->buf->items; \
            } \
            ((char *)self->first)[i] = ch; \
            if ((check)) \
                break; \
        } \
        self->length = self->buf->used = ch == EOF ? i : i + 1; \
        return self; \
    } while (0)

vec_t *vec_str_alloc(void) {
    return vec_alloc(sizeof(uint8_t), 10);
}

vec_t *vec_str_alloc_from_cstr(const char *cstr) {
    return vec_str_alloc_from_data(cstr, (int)strlen(cstr));
}

vec_t *vec_str_alloc_from_data(const void *data, int length) {
    vec_t *self = vec_alloc(sizeof(uint8_t), length);
    memcpy(self->first, data, length);
    self->buf->used = self->length = length;
    return self;
}

// Replaces everything in a self that already holds a buf
void vec_str_set_data(vec_t *self, const void *data, int length) {
    struct vec_buf *buf = vec_buf_alloc(sizeof(uint8_t), length);

    memcpy(buf->items, data, (size_t)length);
    buf->used = length;
    vec_buf_free(self->buf);
    *self = (vec_t){.buf = buf, .first = buf->items, .length = length};
}

vec_t *vec_str_alloc_from_file(FILE *stream) {
    if (fseek(stream, 0, SEEK_END) == 0) {
        long size;

        // Directories can be opened too, and are as long as it gets
        if ((size = ftell(stream)) >= 0 && size <= MAX_CAPACITY && fseek(stream, 0, SEEK_SET) == 0) {
            vec_t *self = vec_alloc(sizeof(uint8_t), (int)size);
            self->length = self->buf->used = (int)fread(self->first, 1, size, stream);

            // On macOS this is where a directory fails
            if (ferror(stream)) {
                vec_free(self);
                return NULL;
            }

            return self;
        }

        return NULL;
    }

    // Pipes and terminals have no size, so take what's left of them
    if (errno != ESPIPE)
        return NULL;

    UNTIL(false);
}

// Whether nothing is left. Someone who types only waits once, since the character stays for whoever reads next
bool vec_is_stream_at_end(FILE *stream) {
    int ch = feof(stream) ? EOF : fgetc(stream);

    return ch == EOF || ungetc(ch, stream) == EOF;
}

vec_t *vec_str_alloc_from_file_until_char(FILE *stream, uint32_t pattern) {
    if (vec_is_stream_at_end(stream))
        return NULL;

    UNTIL((uint32_t)ch == pattern);
}

vec_t *vec_str_alloc_from_file_with_length(FILE *stream, size_t length) {
    vec_t *self = vec_alloc(1, (int)length);
    self->length = self->buf->used = (int)fread(self->first, 1, length, stream);
    return self;
}

vec_t *vec_str_alloc_from_file_until_charset(FILE *stream, const charset_t *pattern) {
    if (vec_is_stream_at_end(stream))
        return NULL;

    UNTIL(charset_has(pattern, ch));
}

#define INSERTUINT(self, t, i, v) \
    do { \
        t nv = (v); \
        vec_insert(self, (i), (void *)&nv); \
    } while (0);

void vec_str_insert(vec_t *self, int at, uint32_t value) {
    switch (self->buf->item_size) {
    case sizeof(uint8_t):
        INSERTUINT(self, uint8_t, at, value);
        break;
    case sizeof(uint16_t):
        INSERTUINT(self, uint16_t, at, value);
        break;
    case sizeof(uint32_t):
        INSERTUINT(self, uint32_t, at, value);
        break;
    default:
        BUG("Invalid item size in vec_str_insert\n");
    }
}

uint32_t vec_str_pop(vec_t *self) {
    return vec_str_remove(self, self->length - 1);
}

void vec_str_push(vec_t *self, uint32_t value) {
    vec_str_set(self, self->length, value);
}

uint32_t vec_str_remove(vec_t *self, int at) {
    uint32_t v = vec_str_get(self, at);
    vec_remove(self, at);
    return v;
}

#define SETUINT(self, t, i, v) \
    do { \
        t nv = (v); \
        vec_set(self, (i), (void *)&nv); \
    } while (0);

void vec_str_set(vec_t *self, int at, uint32_t value) {
    switch (self->buf->item_size) {
    case sizeof(uint8_t):
        SETUINT(self, uint8_t, at, value);
        break;
    case sizeof(uint16_t):
        SETUINT(self, uint16_t, at, value);
        break;
    case sizeof(uint32_t):
        SETUINT(self, uint32_t, at, value);
        break;
    default:
        BUG("Invalid item size in vec_str_set\n");
    }
}

uint32_t vec_str_peek(vec_t *self) {
    return vec_str_get((self), (self)->length - 1);
}

const char *vec_str_to_cstr(vec_t *self) {
    int chars = self->chars;

    vec_str_set(self, self->length, '\0');
    self->length--;
    self->chars = chars;
    return self->first;
}

#define COMPARECSTRING(type) \
    do { \
        for (; sb < sbend; sb += ilen, other++) { \
            cd = *(type *)sb - *other; \
            if (cd != 0) \
                return cd; \
        } \
    } while (0)

int vec_str_cmp_cstr(const vec_t *self, const char *other) {
    int sc = self->length, oc = (int)strlen(other), d = sc - oc;
    int length = d > 0 ? oc : sc;
    int ilen = self->buf->item_size;
    uint8_t *sb = (uint8_t *)self->first, *sbend = sb + (ptrdiff_t)length * ilen;
    int cd;

    if (ilen == sizeof(uint8_t))
        COMPARECSTRING(uint8_t);
    else if (ilen == sizeof(uint16_t))
        COMPARECSTRING(uint16_t);
    else if (ilen == sizeof(uint32_t))
        COMPARECSTRING(uint32_t);
    else
        BUG("Invalid item size in vec_str_cmp_cstr\n");
    return d;
}

#define MATCHCHAR(type) \
    do { \
        for (; offset < c; offset++) \
            if (((type *)buf)[offset] == pattern) \
                return offset; \
    } while (0)

int vec_str_find(const vec_t *self, uint32_t pattern, int offset) {
    void *buf = self->first;
    int c = self->length;

    offset = get_start(self, offset);

    switch (self->buf->item_size) {
    case sizeof(uint8_t):
        MATCHCHAR(uint8_t);
        break;
    case sizeof(uint16_t):
        MATCHCHAR(uint16_t);
        break;
    case sizeof(uint32_t):
        MATCHCHAR(uint32_t);
        break;
    default:
        BUG("Invalid item size in vec_str_find\n");
    }
    return -1;
}

uint32_t vec_str_get(const vec_t *self, int at) {
    void *vptr = vec_get(self, at);

    if (vptr == NULL)
        return 0;
    switch (self->buf->item_size) {
    case sizeof(uint8_t):
        return *(uint8_t *)vptr;
    case sizeof(uint16_t):
        return *(uint16_t *)vptr;
    case sizeof(uint32_t):
        return *(uint32_t *)vptr;
    default:
        BUG("Invalid item size in vec_str_get\n");
    }
}

#define MATCHCHARSET(type) \
    do { \
        for (; offset < c; offset++) \
            if (charset_has(pattern, ((type *)buf)[offset])) \
                return offset; \
    } while (0)

int vec_str_find_charset(const vec_t *self, const charset_t *pattern, int offset) {
    void *buf = self->first;
    int c = self->length;

    offset = get_start(self, offset);

    switch (self->buf->item_size) {
    case sizeof(uint8_t):
        MATCHCHARSET(uint8_t);
        break;
    case sizeof(uint16_t):
        MATCHCHARSET(uint16_t);
        break;
    case sizeof(uint32_t):
        MATCHCHARSET(uint32_t);
        break;
    default:
        BUG("Invalid array item length!");
    }
    return -1;
}

#pragma endregion
#pragma region ptr list

void vec_ptr_init(vec_t *self) {
    vec_init(self, sizeof(void *), 10);
}

vec_t *vec_ptr_alloc(void) {
    return vec_ptr_alloc_with_capacity(10);
}

vec_t *vec_ptr_alloc_with_capacity(int capacity) {
    return vec_alloc(sizeof(void *), capacity);
}

void vec_ptr_insert(vec_t *self, int at, void *value) {
    vec_insert(self, at, (void *)&value);
}

void *vec_ptr_remove(vec_t *self, int at) {
    void *item = vec_ptr_get(self, at);
    vec_remove(self, at);
    return item;
}

void vec_ptr_set(vec_t *self, int at, void *value) {
    vec_set(self, at, (void *)&value);
}

void *vec_ptr_shift(vec_t *self) {
    return vec_ptr_remove(self, 0);
}

void vec_ptr_unshift(vec_t *self, void *value) {
    vec_ptr_insert(self, 0, value);
}

void *vec_ptr_peek(vec_t *self) {
    return vec_ptr_get((self), (self)->length - 1);
}

void *vec_ptr_get(const vec_t *self, int at) {
    void **vptr = (void **)vec_get(self, at);
    return vptr != NULL ? *vptr : NULL;
}

#pragma endregion
