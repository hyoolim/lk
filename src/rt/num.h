#ifndef NUM_H
#define NUM_H
#include "vec.h"

typedef enum { NUM_TYPE_INVALID, NUM_TYPE_TOO_BIG, NUM_TYPE_INT, NUM_TYPE_DOUBLE } num_type_t;

typedef struct {
    num_type_t type; // Always int or double once made
    union {
        int64_t i;
        double d;
    };
} num_t;

#define NUM_CSTR_SIZE 32
#define NUM_UNORDERED 2

// new
num_type_t num_new(vec_t *str, num_t *res);

static inline num_t num_from_int(int64_t i) {
    return (num_t){.type = NUM_TYPE_INT, .i = i};
}

static inline num_t num_from_double(double d) {
    return (num_t){.type = NUM_TYPE_DOUBLE, .d = d};
}

// math - false when the result doesn't fit in an int. Check for zero before dividing
bool num_add(num_t a, num_t b, num_t *res);
bool num_subtract(num_t a, num_t b, num_t *res);
bool num_multiply(num_t a, num_t b, num_t *res);
bool num_divide(num_t a, num_t b, num_t *res);
bool num_floor_divide(num_t a, num_t b, num_t *res);
bool num_mod(num_t a, num_t b, num_t *res);
bool num_to_int(double d, num_t *res);

// info
static inline double num_to_double(num_t self) {
    return self.type == NUM_TYPE_DOUBLE ? self.d : (double)self.i;
}

int num_cmp(num_t a, num_t b);
int num_to_cstr(num_t self, char *cstr); // Returns its length
#endif
