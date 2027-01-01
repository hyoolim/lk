#include "num.h"
#include <inttypes.h>
#include <math.h>
#include <string.h>

// 2^63, the first double that is too big for an int
#define INT_LIMIT 9223372036854775808.0

// new
static bool is_digit(uint32_t c) {
    return c >= '0' && c <= '9';
}

static int hex_value(uint32_t c) {
    return is_digit(c)            ? (int)(c - '0')
           : c >= 'a' && c <= 'f' ? (int)(c - 'a') + 10
           : c >= 'A' && c <= 'F' ? (int)(c - 'A') + 10
                                  : -1;
}

// Adds to the negative side, which has room for one more number
static bool push_digit(int64_t *i, int base, int digit) {
    return !__builtin_mul_overflow(*i, base, i) && !__builtin_sub_overflow(*i, digit, i);
}

static num_type_t finish_int(int64_t i, bool is_negative, num_t *res) {
    if (!is_negative && i == INT64_MIN)
        return NUM_TYPE_TOO_BIG;

    *res = num_from_int(is_negative ? i : -i);
    return NUM_TYPE_INT;
}

static num_type_t new_hex(const char *cstr, bool is_negative, num_t *res) {
    int64_t i = 0;

    if (*cstr == '\0')
        return NUM_TYPE_INVALID;

    for (const char *c = cstr; *c != '\0'; c++) {
        if (hex_value((uint8_t)*c) < 0)
            return NUM_TYPE_INVALID;
    }

    for (; *cstr != '\0'; cstr++) {
        if (!push_digit(&i, 16, hex_value((uint8_t)*cstr)))
            return NUM_TYPE_TOO_BIG;
    }

    return finish_int(i, is_negative, res);
}

static num_type_t new_from_cstr(const char *cstr, num_t *res) {
    const char *c = cstr;
    bool is_negative = *c == '-', is_int = true, is_too_big = false;
    int64_t i = 0;
    int digits = 0;

    if (is_negative)
        c++;

    if (strcmp(c, "inf") == 0) {
        *res = num_from_double(is_negative ? -INFINITY : INFINITY);
        return NUM_TYPE_DOUBLE;
    }

    if (c[0] == '0' && c[1] == 'x')
        return new_hex(c + 2, is_negative, res);

    for (; is_digit((uint8_t)*c); c++, digits++) {
        if (!is_too_big && !push_digit(&i, 10, *c - '0'))
            is_too_big = true;
    }

    if (*c == '.') {
        is_int = false;

        for (c++; is_digit((uint8_t)*c); c++)
            digits++;
    }

    if (digits == 0)
        return NUM_TYPE_INVALID;

    if (*c == 'e') {
        is_int = false;
        c++;

        if (*c == '-' || *c == '+')
            c++;

        if (!is_digit((uint8_t)*c))
            return NUM_TYPE_INVALID;

        while (is_digit((uint8_t)*c))
            c++;
    }

    if (*c != '\0')
        return NUM_TYPE_INVALID;

    if (is_int)
        return is_too_big ? NUM_TYPE_TOO_BIG : finish_int(i, is_negative, res);

    // Always gives the nearest double
    double d = strtod(cstr, NULL);

    if (isinf(d))
        return NUM_TYPE_TOO_BIG;

    *res = num_from_double(d);
    return NUM_TYPE_DOUBLE;
}

num_type_t num_new(vec_t *str, num_t *res) {
    int length = VEC_COUNT(str), count = 0;
    char *cstr = mem_alloc((size_t)length + 1);
    num_type_t type = NUM_TYPE_INVALID;

    for (int i = 0; i < length; i++) {
        uint32_t c = vec_str_get(str, i);

        // Underscores only go after digits
        if (c == '_' && count > 0 && hex_value((uint8_t)cstr[count - 1]) >= 0)
            continue;

        if (c == '_' || c == '\0' || c > 127)
            goto done;

        cstr[count++] = (char)c;
    }

    cstr[count] = '\0';
    type = new_from_cstr(cstr, res);
done:
    mem_free(cstr);
    return type;
}

// math
#define IS_INTS(a, b) ((a).type == NUM_TYPE_INT && (b).type == NUM_TYPE_INT)
#define DEFINE_MATH(name, op, builtin) \
    bool name(num_t a, num_t b, num_t *res) { \
        if (IS_INTS(a, b)) { \
            res->type = NUM_TYPE_INT; \
            return !builtin(a.i, b.i, &res->i); \
        } \
\
        *res = num_from_double(num_to_double(a) op num_to_double(b)); \
        return true; \
    }

DEFINE_MATH(num_add, +, __builtin_add_overflow)
DEFINE_MATH(num_subtract, -, __builtin_sub_overflow)
DEFINE_MATH(num_multiply, *, __builtin_mul_overflow)

bool num_divide(num_t a, num_t b, num_t *res) {
    *res = num_from_double(num_to_double(a) / num_to_double(b));
    return true;
}

// Works out both together so that a == a // b * b + a % b, give or take rounding
static void divide_doubles(double a, double b, double *quotient, double *remainder) {
    double mod = fmod(a, b), div = (a - mod) / b;

    if (mod != 0 && (mod < 0) != (b < 0)) {
        mod += b;
        div -= 1;
    }

    double floored = floor(div);

    *quotient = div - floored > 0.5 ? floored + 1 : floored;
    *remainder = mod;
}

bool num_floor_divide(num_t a, num_t b, num_t *res) {
    if (IS_INTS(a, b)) {
        // Also stops the processor from trapping
        if (a.i == INT64_MIN && b.i == -1)
            return false;

        *res = num_from_int(a.i / b.i - (a.i % b.i != 0 && (a.i < 0) != (b.i < 0)));
        return true;
    }

    double quotient, remainder;

    divide_doubles(num_to_double(a), num_to_double(b), &quotient, &remainder);
    *res = num_from_double(quotient);
    return true;
}

bool num_mod(num_t a, num_t b, num_t *res) {
    if (IS_INTS(a, b)) {
        // INT64_MIN % -1 traps
        int64_t mod = b.i == -1 ? 0 : a.i % b.i;

        *res = num_from_int(mod != 0 && (mod < 0) != (b.i < 0) ? mod + b.i : mod);
        return true;
    }

    double quotient, remainder;

    divide_doubles(num_to_double(a), num_to_double(b), &quotient, &remainder);
    *res = num_from_double(remainder);
    return true;
}

bool num_to_int(double d, num_t *res) {
    if (!(d >= -INT_LIMIT && d < INT_LIMIT))
        return false;

    *res = num_from_int((int64_t)d);
    return true;
}

// info
// Compares without rounding the int to a double
static int cmp_int_double(int64_t i, double d) {
    if (isnan(d))
        return NUM_UNORDERED;
    if (d >= INT_LIMIT)
        return -1;
    if (d < -INT_LIMIT)
        return 1;

    int64_t whole = (int64_t)d;
    double fraction = d - (double)whole;

    if (i != whole)
        return i < whole ? -1 : 1;

    return fraction > 0 ? -1 : fraction < 0 ? 1 : 0;
}

// -1, 0, 1, or NUM_UNORDERED if either is not a number
int num_cmp(num_t a, num_t b) {
    if (IS_INTS(a, b))
        return (a.i > b.i) - (a.i < b.i);

    if (a.type == NUM_TYPE_INT)
        return cmp_int_double(a.i, b.d);

    if (b.type == NUM_TYPE_INT) {
        int cmp = cmp_int_double(b.i, a.d);
        return cmp == NUM_UNORDERED ? cmp : -cmp;
    }

    return isnan(a.d) || isnan(b.d) ? NUM_UNORDERED : (a.d > b.d) - (a.d < b.d);
}

// Writes the shortest digits that num_new reads back as the same number, using up to NUM_CSTR_SIZE bytes
int num_to_cstr(num_t self, char *cstr) {
    if (self.type == NUM_TYPE_INT) {
        // Faster than snprintf, and programs do this a lot
        char digits[24], *first = digits + sizeof(digits);
        uint64_t left = self.i < 0 ? 0 - (uint64_t)self.i : (uint64_t)self.i;

        do {
            *--first = (char)('0' + left % 10);
            left /= 10;
        } while (left > 0);

        if (self.i < 0)
            *--first = '-';

        int length = (int)(digits + sizeof(digits) - first);

        memcpy(cstr, first, (size_t)length);
        cstr[length] = '\0';
        return length;
    }

    // The sign of nan differs between processors
    if (!isfinite(self.d)) {
        strcpy(cstr, isnan(self.d) ? "nan" : self.d < 0 ? "-inf" : "inf");
        return (int)strlen(cstr);
    }

    char digits[NUM_CSTR_SIZE], *start = cstr;

    // 17 digits are always enough
    for (int precision = 14; precision <= 16; precision++) {
        snprintf(digits, sizeof(digits), "%.*e", precision, self.d);

        if (strtod(digits, NULL) == self.d)
            break;
    }

    // Take -d.ddde+dd apart
    char *from = digits, *e = strchr(digits, 'e');
    int exponent = atoi(e + 1), count = 0;

    if (*from == '-')
        *cstr++ = *from++;

    for (char *c = from; c < e; c++) {
        if (*c != '.')
            from[count++] = *c;
    }

    while (count > 1 && from[count - 1] == '0')
        count--;

    if (exponent < -6 || exponent > 15) {
        *cstr++ = from[0];

        if (count > 1) {
            *cstr++ = '.';
            memcpy(cstr, from + 1, (size_t)count - 1);
            cstr += count - 1;
        }

        return (int)(cstr - start) + sprintf(cstr, "e%d", exponent);
    }

    for (int i = exponent < 0 ? exponent : 0; i <= exponent || i < count; i++) {
        if (i == exponent + 1)
            *cstr++ = '.';
        *cstr++ = i >= 0 && i < count ? from[i] : '0';
    }

    if (count <= exponent + 1) {
        *cstr++ = '.';
        *cstr++ = '0';
    }

    *cstr = '\0';
    return (int)(cstr - start);
}
