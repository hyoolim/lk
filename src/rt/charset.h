#ifndef CHARSET_H
#define CHARSET_H
#include "common.h"

// type
typedef struct {
    int cap;
    uint32_t *data;
    uint32_t max;
    uint32_t min;
    int size;
} charset_t;
#define CHARSET_DATA(self) ((uint32_t *)((ptrdiff_t)(self)->data & ~1))
#define CHARSET_IS_INVERTED(self) ((ptrdiff_t)(self)->data & 1)

// new
charset_t *charset_alloc(void);
void charset_copy(charset_t *self, charset_t *from);
void charset_fin(charset_t *self);
void charset_free(charset_t *self);
void charset_init(charset_t *self);
charset_t *charset_new(void);

// update
void charset_add_chars(charset_t *self, uint32_t from, uint32_t to);
void charset_add_charset(charset_t *self, charset_t *other);
void charset_invert(charset_t *self);
void charset_subtract_charset(charset_t *self, charset_t *other);

// info
int charset_has(const charset_t *self, uint32_t achar);

// delayed due to cross-dependency
#include "vec.h"
void charset_add_darray(charset_t *self, vec_t *str);
void charset_subtract_darray(charset_t *self, vec_t *str);
vec_t *charset_to_str(const charset_t *self);
#endif
