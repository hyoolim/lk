#include "charset.h"
#include "text.h"
#define CHARSET_DEFAULT_CAP 8

// pointer tagging: lowest bit of data ptr used as invert flag
_Static_assert(_Alignof(uint32_t) >= 2, "uint32_t must be at least 2-byte aligned for pointer tagging");

// new
charset_t *charset_alloc(void) {
    return mem_alloc(sizeof(charset_t));
}

void charset_copy(charset_t *self, charset_t *from) {
    memcpy(self, from, sizeof(charset_t));
    self->data = mem_alloc(sizeof(uint32_t) * self->cap);
    memcpy(CHARSET_DATA(self), CHARSET_DATA(from), sizeof(uint32_t) * self->cap);

    if (CHARSET_IS_INVERTED(from))
        charset_invert(self);
}

void charset_fin(charset_t *self) {
    mem_free(CHARSET_DATA(self));
}

void charset_free(charset_t *self) {
    charset_fin(self);
    mem_free(self);
}

void charset_init(charset_t *self) {
    self->min = UINT32_MAX;
    self->max = 0;
    self->cap = CHARSET_DEFAULT_CAP;
    self->size = 0;
    self->data = mem_alloc(sizeof(uint32_t) * self->cap);
}

charset_t *charset_new(void) {
    charset_t *self = charset_alloc();
    charset_init(self);
    return self;
}

// update
// double the internal storage space when we run out
static void resize(charset_t *self) {
    int isinverted = CHARSET_IS_INVERTED(self), newcap = self->cap;

    while (self->size >= newcap)
        newcap *= 2;

    if (newcap > self->cap) {
        self->cap = newcap;
        self->data = mem_resize(CHARSET_DATA(self), sizeof(uint32_t) * newcap);

        if (isinverted)
            charset_invert(self);
    }
}

//
#define GET(self, index) (CHARSET_DATA(self)[(index)])
#define SET(self, index, value) (CHARSET_DATA(self)[(index)] = (value))
#define INSERT(self, i, v) \
    do { \
        resize(self); \
        memmove(CHARSET_DATA(self) + (i) + 1, CHARSET_DATA(self) + (i), sizeof(uint32_t) * ((self)->size - (i))); \
        SET(self, i, v); \
        (self)->size++; \
    } while (0)
#define PUSH(self, v) \
    do { \
        resize(self); \
        SET(self, (self)->size, v); \
        (self)->size++; \
    } while (0)
#define REMOVE(self, i) \
    do { \
        memmove(CHARSET_DATA(self) + (i), CHARSET_DATA(self) + (i) + 1, sizeof(uint32_t) * ((self)->size - (i) - 1)); \
        (self)->size--; \
    } while (0)

static void charset_insert(charset_t *self, uint32_t from, uint32_t to) {
    int i = 0;
    uint32_t cf = UINT32_MAX, ct = 0;

    // swap if from and to is reversed
    if (from > to) {
        uint32_t t = from;
        from = to;
        to = t;
    }

    // where to start?
    for (; i < self->size; i += 2) {
        ct = GET(self, i + 1);

        if (from == 0 || from - 1 <= ct) {
            cf = GET(self, i);
            break;
        }
    }

    if (i < self->size) {
        if (from < cf) {

            // in between ranges
            INSERT(self, i, to);
            INSERT(self, i, from);

        } else if (to > ct) {

            // extend current
            SET(self, i + 1, to);
        }

        // charset_remove all ranges within new
        for (i += 2; i < self->size;) {
            ct = GET(self, i + 1);

            if (to <= ct) {
                cf = GET(self, i);
                break;
            }
            REMOVE(self, i);
            REMOVE(self, i);
        }

        // charset_remove extra range
        if (from < cf && cf - 1 <= to && to <= ct) {
            REMOVE(self, i);
            REMOVE(self, i);
            SET(self, i - 1, ct);
        }

    } else {
        PUSH(self, from);
        PUSH(self, to);
    }

    // reset charset min and max
    if (from < self->min)
        self->min = from;

    if (to > self->max)
        self->max = to;
}

static void charset_remove(charset_t *self, uint32_t from, uint32_t to) {

    // swap if from and to is reversed
    if (from > to) {
        uint32_t t = from;
        from = to;
        to = t;
    }

    for (int i = 0; i < self->size;) {
        uint32_t cf = GET(self, i), ct = GET(self, i + 1);

        if (to < cf)
            break;

        if (from > ct) {
            i += 2;

        } else if (cf < from && to < ct) {

            // Split current
            INSERT(self, i + 1, to + 1);
            INSERT(self, i + 1, from - 1);
            break;

        } else if (cf < from) {

            // Truncate current (right)
            SET(self, i + 1, from - 1);
            i += 2;

        } else if (to < ct) {

            // Truncate current (left)
            SET(self, i, to + 1);
            break;

        } else {
            REMOVE(self, i);
            REMOVE(self, i);
        }
    }
}

// add specified range of chars to the charset
void charset_add_chars(charset_t *self, uint32_t from, uint32_t to) {
    (CHARSET_IS_INVERTED(self) ? charset_remove : charset_insert)(self, from, to);
}

static void change_ranges(charset_t *self, const charset_t *ranges, bool is_adding) {
    uint32_t *c = CHARSET_DATA(ranges), *last = c + ranges->size;

    while (c < last) {
        uint32_t from = *c++, to = *c++;
        (is_adding ? charset_insert : charset_remove)(self, from, to);
    }
}

static void take(charset_t *self, charset_t *from) {
    charset_fin(self);
    *self = *from;
}

// add another charset to this charset
void charset_add_charset(charset_t *self, charset_t *other) {
    charset_t copy;

    // Also allows adding a charset to itself
    charset_copy(&copy, other);

    if (!CHARSET_IS_INVERTED(other)) {
        change_ranges(self, &copy, !CHARSET_IS_INVERTED(self));
        charset_fin(&copy);

    } else if (!CHARSET_IS_INVERTED(self)) {

        // Everything except what only other leaves out
        change_ranges(&copy, self, false);
        take(self, &copy);

    } else {

        // Only what both leave out stays out
        charset_t rest;
        charset_copy(&rest, self);
        change_ranges(&rest, &copy, false);
        change_ranges(self, &rest, false);
        charset_fin(&rest);
        charset_fin(&copy);
    }
}

static void change_by_darray(charset_t *self, vec_t *str, bool is_adding) {
    const uint8_t *at = (const uint8_t *)str->first, *end = at + str->length;

    while (at < end) {
        uint32_t from, to;

        at += text_read(at, end, &from);
        to = from;

        // A - at the end isn't a range
        if (end - at >= 2 && *at == '-') {
            at++;
            at += text_read(at, end, &to);
        }

        (is_adding ? charset_insert : charset_remove)(self, from, to);
    }
}

// add all the chars in the specified str to this charset
void charset_add_darray(charset_t *self, vec_t *str) {
    change_by_darray(self, str, !CHARSET_IS_INVERTED(self));
}

void charset_invert(charset_t *self) {
    self->data = CHARSET_IS_INVERTED(self) ? CHARSET_DATA(self) : (uint32_t *)((ptrdiff_t)self->data | 1);
}

// charset_remove another charset from this charset
void charset_subtract_charset(charset_t *self, charset_t *other) {
    charset_t copy;

    // Also allows taking a charset away from itself
    charset_copy(&copy, other);

    // Taking away what's in other is the same as leaving out more, and the other way around
    charset_invert(self);
    charset_add_charset(self, &copy);
    charset_invert(self);
    charset_fin(&copy);
}

// charset_remove all the chars in the specified str from this charset
void charset_subtract_darray(charset_t *self, vec_t *str) {
    change_by_darray(self, str, CHARSET_IS_INVERTED(self));
}

// info
// check to see if the charset contains the specified char
int charset_has(const charset_t *self, uint32_t achar) {
    if (self->min <= achar && achar <= self->max) {
        uint32_t from, to;
        uint32_t *curr = CHARSET_DATA(self), *last = curr + self->size;

        for (; curr < last;) {
            from = *curr++;
            to = *curr++;

            if (from <= achar && achar <= to) {
                return (int)(1 ^ CHARSET_IS_INVERTED(self));
            }
        }
    }
    return (int)(0 ^ CHARSET_IS_INVERTED(self));
}

// str representation of the str
vec_t *charset_to_str(const charset_t *self) {
    vec_t *str = vec_str_alloc();
    uint32_t from, to;
    uint32_t *curr = CHARSET_DATA(self), *last = curr + self->size;

    if (CHARSET_IS_INVERTED(self))
        text_push(str, '^');

    for (; curr < last;) {
        from = *curr++;
        to = *curr++;

        if (from == to)
            text_push(str, from);
        else {
            text_push(str, from);
            text_push(str, '-');
            text_push(str, to);
        }
    }
    return str;
}
