#include "../../../src/rt/num.h"
#include "../../../src/rt/vec.h"
#include "greatest.h"
#include <limits.h>
#include <math.h>

static num_type_t parse(const char *s, num_t *res) {
    vec_t *str = vec_str_alloc_from_cstr(s);
    num_type_t type = num_new(str, res);
    vec_free(str);
    return type;
}

/* -- int -- */

TEST int_zero(void) {
    num_t res;
    ASSERT_EQ(NUM_TYPE_INT, parse("0", &res));
    ASSERT_EQ(0, res.i);
    PASS();
}

TEST int_single_digit(void) {
    num_t res;
    ASSERT_EQ(NUM_TYPE_INT, parse("7", &res));
    ASSERT_EQ(7, res.i);
    PASS();
}

TEST int_multidigit(void) {
    num_t res;
    ASSERT_EQ(NUM_TYPE_INT, parse("12345", &res));
    ASSERT_EQ(12345, res.i);
    PASS();
}

TEST int_underscores(void) {
    num_t res;
    ASSERT_EQ(NUM_TYPE_INT, parse("1_000_000", &res));
    ASSERT_EQ(1000000, res.i);
    PASS();
}

TEST int_max(void) {
    num_t res;
    ASSERT_EQ(NUM_TYPE_INT, parse("9223372036854775807", &res));
    ASSERT_EQ(INT64_MAX, res.i);
    ASSERT_EQ(NUM_TYPE_TOO_BIG, parse("9223372036854775808", &res));
    ASSERT_EQ(NUM_TYPE_TOO_BIG, parse("99999999999999999999", &res));
    PASS();
}

TEST int_negative(void) {
    num_t res;
    ASSERT_EQ(NUM_TYPE_INT, parse("-42", &res));
    ASSERT_EQ(-42, res.i);
    ASSERT_EQ(NUM_TYPE_INT, parse("-9223372036854775808", &res));
    ASSERT_EQ(INT64_MIN, res.i);
    ASSERT_EQ(NUM_TYPE_TOO_BIG, parse("-9223372036854775809", &res));
    PASS();
}

TEST int_hex(void) {
    num_t res;
    ASSERT_EQ(NUM_TYPE_INT, parse("0xfF", &res));
    ASSERT_EQ(255, res.i);
    ASSERT_EQ(NUM_TYPE_TOO_BIG, parse("0xffffffffffffffff", &res));
    ASSERT_EQ(NUM_TYPE_INVALID, parse("0x", &res));
    ASSERT_EQ(NUM_TYPE_INVALID, parse("0xg", &res));
    PASS();
}

TEST invalid(void) {
    const char *all[] = {
        "", "-", ".", "abc", "1a", "1.2.3", "1e", "1e+", "e5", " 1", "1 ", "_1", "--1", "1.5x", "-nan", "0x1.8"};
    num_t res;

    for (size_t i = 0; i < sizeof(all) / sizeof(*all); i++)
        ASSERT_EQm(all[i], NUM_TYPE_INVALID, parse(all[i], &res));

    PASS();
}

/* -- double -- */

TEST double_simple(void) {
    num_t res;
    ASSERT_EQ(NUM_TYPE_DOUBLE, parse("1.5", &res));
    ASSERT_EQ(1.5, res.d);
    PASS();
}

TEST double_fractional_only(void) {
    num_t res;
    ASSERT_EQ(NUM_TYPE_DOUBLE, parse(".5", &res));
    ASSERT_EQ(0.5, res.d);
    PASS();
}

TEST double_trailing_dot(void) {
    num_t res;
    ASSERT_EQ(NUM_TYPE_DOUBLE, parse("1.", &res));
    ASSERT_EQ(1.0, res.d);
    PASS();
}

TEST double_underscores(void) {
    num_t res;
    ASSERT_EQ(NUM_TYPE_DOUBLE, parse("1_000.5", &res));
    ASSERT_EQ(1000.5, res.d);
    PASS();
}

TEST double_exponent(void) {
    num_t res;
    ASSERT_EQ(NUM_TYPE_DOUBLE, parse("1e3", &res));
    ASSERT_EQ(1000.0, res.d);
    ASSERT_EQ(NUM_TYPE_DOUBLE, parse("-2.5e-3", &res));
    ASSERT_EQ(-0.0025, res.d);
    ASSERT_EQ(NUM_TYPE_TOO_BIG, parse("1e999", &res));
    PASS();
}

TEST double_precision(void) {
    num_t res;
    ASSERT_EQ(NUM_TYPE_DOUBLE, parse("3.14159", &res));
    ASSERT(fabs(res.d - 3.14159) < 1e-10);
    PASS();
}

/* -- text -- */

static const char *print(num_t num) {
    static char cstr[NUM_CSTR_SIZE];
    int length = num_to_cstr(num, cstr);
    return length == (int)strlen(cstr) ? cstr : "another length";
}

TEST print_double(void) {
    ASSERT_STR_EQ("5.0", print(num_from_double(5)));
    ASSERT_STR_EQ("-0.0", print(num_from_double(-0.0)));
    ASSERT_STR_EQ("0.1", print(num_from_double(0.1)));
    ASSERT_STR_EQ("0.30000000000000004", print(num_from_double(0.1 + 0.2)));
    ASSERT_STR_EQ("-123.456", print(num_from_double(-123.456)));
    ASSERT_STR_EQ("1798436526.271961", print(num_from_double(1798436526.271961)));
    ASSERT_STR_EQ("1000000.0", print(num_from_double(1e6)));
    ASSERT_STR_EQ("1234567890123456.0", print(num_from_double(1234567890123456)));
    ASSERT_STR_EQ("1e16", print(num_from_double(1e16)));
    ASSERT_STR_EQ("0.000001", print(num_from_double(1e-6)));
    ASSERT_STR_EQ("1e-7", print(num_from_double(1e-7)));
    ASSERT_STR_EQ("-1.7976931348623157e308", print(num_from_double(-DBL_MAX)));
    ASSERT_STR_EQ("nan", print(num_from_double(-(double)NAN)));
    PASS();
}

TEST print_and_parse(void) {
    uint64_t bits = 1;

    for (int i = 0; i < 100000; i++) {
        // Every kind of double shows up, since all of the bits are random
        double d;
        num_t res;

        bits = bits * 6364136223846793005u + 1442695040888963407u;
        uint64_t mixed = bits ^ (bits >> 29);
        memcpy(&d, &mixed, sizeof(d));

        if (isnan(d))
            continue;

        const char *cstr = print(num_from_double(d));
        ASSERT_EQm(cstr, NUM_TYPE_DOUBLE, parse(cstr, &res));
        ASSERT_EQm(cstr, 0, memcmp(&d, &res.d, sizeof(d)));
    }

    PASS();
}

/* -- math -- */

TEST math_limits(void) {
    num_t max = num_from_int(INT64_MAX), min = num_from_int(INT64_MIN), one = num_from_int(1);
    num_t minus = num_from_int(-1), res;

    ASSERT_FALSE(num_add(max, one, &res));
    ASSERT_FALSE(num_subtract(min, one, &res));
    ASSERT_FALSE(num_multiply(min, minus, &res));
    ASSERT_FALSE(num_floor_divide(min, minus, &res));
    ASSERT(num_mod(min, minus, &res));
    ASSERT_EQ(0, res.i);
    ASSERT_FALSE(num_to_int(9223372036854775808.0, &res));
    ASSERT_FALSE(num_to_int((double)NAN, &res));
    ASSERT(num_to_int(-9223372036854775808.0, &res));
    ASSERT_EQ(INT64_MIN, res.i);
    PASS();
}

TEST math_compare(void) {
    num_t max = num_from_int(INT64_MAX), limit = num_from_double(9223372036854775808.0);

    ASSERT_EQ(-1, num_cmp(max, limit));
    ASSERT_EQ(1, num_cmp(limit, max));
    ASSERT_EQ(0, num_cmp(num_from_int(INT64_MIN), num_from_double(-9223372036854775808.0)));
    ASSERT_EQ(1, num_cmp(num_from_int(-1), num_from_double(-1.5)));
    ASSERT_EQ(NUM_UNORDERED, num_cmp(max, num_from_double((double)NAN)));
    PASS();
}

/* -- random -- */

// Twice as many bits as the numbers have, so that nothing is too big for it
__extension__ typedef __int128 wide_t;

static uint64_t next_bits(void) {
    static uint64_t bits = 1;

    bits = bits * 6364136223846793005u + 1442695040888963407u;
    return bits ^ (bits >> 29);
}

// Small ones, big ones, and those next to where something changes
static int64_t pick_int(void) {
    static const int64_t special[] = {0, 1, -1, INT64_MAX, INT64_MIN, INT32_MAX, INT32_MIN, (int64_t)1 << 53};
    uint64_t kind = next_bits() >> 60, bits = next_bits();

    if (kind < 4)
        return special[bits >> 61];

    // Adding wraps around as unsigned numbers
    if (kind < 6)
        return (int64_t)((uint64_t)special[bits >> 61] + (next_bits() >> 61) - 4);

    // The same number of ones with every length
    int64_t value = (int64_t)(bits >> (1 + (next_bits() >> 58) % 63));
    return kind % 2 == 0 ? value : -value;
}

static bool fits(wide_t v) {
    return v >= INT64_MIN && v <= INT64_MAX;
}

TEST random_ints_and_text(void) {
    for (int i = 0; i < 100000; i++) {
        int64_t value = pick_int();
        char expected[NUM_CSTR_SIZE], hex[NUM_CSTR_SIZE];
        uint64_t size = value < 0 ? 0 - (uint64_t)value : (uint64_t)value;
        num_t res;

        snprintf(expected, sizeof(expected), "%lld", (long long)value);
        snprintf(hex, sizeof(hex), "%s0x%llx", value < 0 ? "-" : "", (unsigned long long)size);

        const char *cstr = print(num_from_int(value));
        ASSERT_STR_EQ(expected, cstr);
        ASSERT_EQm(cstr, NUM_TYPE_INT, parse(cstr, &res));
        ASSERT_EQm(cstr, value, res.i);
        ASSERT_EQm(hex, NUM_TYPE_INT, parse(hex, &res));
        ASSERT_EQm(hex, value, res.i);
    }

    PASS();
}

// Doubles that people write, which have few digits, and those next to where the way to write them changes
TEST random_doubles_and_text(void) {
    for (int i = 0; i < 100000; i++) {
        uint64_t bits = next_bits();
        double d = (double)(bits >> (44 + bits % 20)) * pow(10, (double)(next_bits() % 45) - 22);
        num_t res;

        if (bits & 32)
            d = nextafter(d, bits & 64 ? INFINITY : -INFINITY);

        const char *cstr = print(num_from_double(bits & 16 ? -d : d));
        ASSERT(strlen(cstr) < NUM_CSTR_SIZE);
        ASSERT_EQm(cstr, NUM_TYPE_DOUBLE, parse(cstr, &res));
        ASSERT_EQm(cstr, bits & 16 ? -d : d, res.d);
    }

    PASS();
}

TEST random_math(void) {
    for (int i = 0; i < 300000; i++) {
        int64_t x = pick_int(), y = pick_int();
        num_t a = num_from_int(x), b = num_from_int(y), res, rest;
        static char message[60];

        snprintf(message, sizeof(message), "%lld and %lld", (long long)x, (long long)y);

        ASSERT_EQm(message, fits((wide_t)x + y), num_add(a, b, &res));
        ASSERTm(message, !fits((wide_t)x + y) || res.i == (wide_t)x + y);
        ASSERT_EQm(message, fits((wide_t)x - y), num_subtract(a, b, &res));
        ASSERTm(message, !fits((wide_t)x - y) || res.i == (wide_t)x - y);
        ASSERT_EQm(message, fits((wide_t)x * y), num_multiply(a, b, &res));
        ASSERTm(message, !fits((wide_t)x * y) || res.i == (wide_t)x * y);
        ASSERT_EQm(message, (x > y) - (x < y), num_cmp(a, b));

        // The rest has the sign of what it's divided by, and is closer to 0
        if (y != 0) {
            bool is_fitting = num_floor_divide(a, b, &res);

            ASSERT_EQm(message, x != INT64_MIN || y != -1, is_fitting);
            ASSERTm(message, num_mod(a, b, &rest));
            ASSERTm(message, rest.i == 0 || (rest.i < 0) == (y < 0));
            ASSERTm(message, y < 0 ? rest.i > y : rest.i < y);
            ASSERTm(message, !is_fitting || (wide_t)res.i * y + rest.i == x);
        }

        // Every double of this size is whole, so it can be compared without rounding
        double d = (double)y;
        int expected = d >= 9223372036854775808.0 ? -1 : (x > (int64_t)d) - (x < (int64_t)d);

        ASSERT_EQm(message, expected, num_cmp(a, num_from_double(d)));
        ASSERT_EQm(message, -expected, num_cmp(num_from_double(d), a));
    }

    PASS();
}

SUITE(num) {
    RUN_TEST(int_zero);
    RUN_TEST(int_single_digit);
    RUN_TEST(int_multidigit);
    RUN_TEST(int_underscores);
    RUN_TEST(int_max);
    RUN_TEST(int_negative);
    RUN_TEST(int_hex);
    RUN_TEST(invalid);
    RUN_TEST(double_simple);
    RUN_TEST(double_fractional_only);
    RUN_TEST(double_trailing_dot);
    RUN_TEST(double_underscores);
    RUN_TEST(double_exponent);
    RUN_TEST(double_precision);
    RUN_TEST(print_double);
    RUN_TEST(print_and_parse);
    RUN_TEST(math_limits);
    RUN_TEST(math_compare);
    RUN_TEST(random_ints_and_text);
    RUN_TEST(random_doubles_and_text);
    RUN_TEST(random_math);
}

GREATEST_MAIN_DEFS();

int main(int argc, char **argv) {
    GREATEST_MAIN_BEGIN();
    RUN_SUITE(num);
    GREATEST_MAIN_END();
}
