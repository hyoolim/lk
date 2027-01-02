#ifndef TEXT_H
#define TEXT_H
#include "vec.h"

// Text is kept in UTF-8, and these work on its characters, which are the code points of Unicode. Everything else that
// takes a vector, such as vec_str_get, works on its bytes.
//
// A byte that isn't part of a character counts as one, from TEXT_BYTE + 0x80 to TEXT_BYTE + 0xff. Those are halves of
// characters in UTF-16, so they can't mean anything else. That way any bytes can be a text, and none get lost
enum { TEXT_BYTE = 0xdc00, TEXT_LAST = 0x10ffff };

// How many bytes the character at the start has, or 0 if it's not UTF-8
int text_char_size(const uint8_t *at, const uint8_t *end);

// Same, but gives the character, and 1 for a byte that isn't part of one
int text_read(const uint8_t *at, const uint8_t *end, uint32_t *c);
bool text_is_char(int64_t c);

// Writes up to four bytes, and gives how many
int text_write(uint8_t *to, uint32_t c);

// Compare a text with one character to another text, as vec_cmp does
int text_cmp_char(uint32_t c, const vec_t *text);
int text_cmp_bytes(uint32_t a, uint32_t b);

// The order of the bytes is the one of the characters, except for bytes that are none
static inline int text_cmp_chars(uint32_t a, uint32_t b) {
    return a < TEXT_BYTE && b < TEXT_BYTE ? (a > b) - (a < b) : text_cmp_bytes(a, b);
}

// info
int text_count(const vec_t *self); // Goes through all of it
bool text_get(const vec_t *self, int at, uint32_t *c);

static inline int text_length(const vec_t *self) {
    return self->chars != 0 || self->length == 0 ? self->chars : text_count(self);
}

// Positions of characters from a position of one, or -1
int text_find(const vec_t *self, const vec_t *pattern, int from);
int text_find_byte(const vec_t *self, const vec_t *pattern, int byte); // The same with bytes instead of characters
int text_find_char(const vec_t *self, uint32_t c, int from);
int text_find_charset(const vec_t *self, const charset_t *pattern, int from);

// update
void text_concat(vec_t *self, vec_t *other);
void text_limit(vec_t *self, int limit);
void text_offset(vec_t *self, int offset);
void text_push(vec_t *self, uint32_t c);
void text_reverse(vec_t *self);
void text_set_lower(vec_t *self);
void text_set_upper(vec_t *self);
void text_set(vec_t *self, int at, uint32_t c);
void text_set_range(vec_t *self, int start, int end, vec_t *other);
void text_slice_bytes(vec_t *self, int from, int length); // From where a character starts to where one ends
void text_slice(vec_t *self, int offset, int limit);
void text_swap(vec_t *self, int x, int y);

// new
vec_t *text_alloc_from_file_until_char(FILE *stream, uint32_t pattern);
vec_t *text_alloc_from_file_until_charset(FILE *stream, const charset_t *pattern);
vec_t *text_alloc_from_file_with_length(FILE *stream, int length);
#endif
