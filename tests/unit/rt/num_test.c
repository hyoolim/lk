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
    num_to_cstr(num, cstr);
    return cstr;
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
}

GREATEST_MAIN_DEFS();

int main(int argc, char **argv) {
    GREATEST_MAIN_BEGIN();
    RUN_SUITE(num);
    GREATEST_MAIN_END();
}
