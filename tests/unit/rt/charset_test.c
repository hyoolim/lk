#include "../../../src/rt/charset.h"
#include "greatest.h"

// Compares every operation with the same one on a plain list of characters
#define CHARS 12

static uint32_t seed = 1;

static int next_random(int limit) {
    seed = seed * 1103515245 + 12345;
    return (int)((seed >> 16) % (uint32_t)limit);
}

static bool is_same(charset_t *set, const bool *expected) {
    uint32_t *data = CHARSET_DATA(set);

    for (int i = 0; i < CHARS; i++) {
        if (charset_has(set, 'a' + i) != expected[i])
            return false;
    }

    // Ranges are in order, and neither overlap nor touch
    for (int i = 0; i < set->size; i++) {
        if (i % 2 == 1 ? data[i] < data[i - 1] : i > 0 && data[i] <= data[i - 1] + 1)
            return false;
    }

    return set->size % 2 == 0 && set->size <= set->cap;
}

static vec_t *new_text(const char *text) {
    vec_t *result = vec_str_alloc();

    for (; *text != '\0'; text++)
        vec_str_push(result, *text);

    return result;
}

static void fill(charset_t *set, bool *expected) {
    charset_init(set);

    for (int i = 0; i < CHARS; i++) {
        expected[i] = next_random(2) == 1;

        if (expected[i])
            charset_add_chars(set, 'a' + i, 'a' + i);
    }

    if (next_random(2) == 1) {
        charset_invert(set);

        for (int i = 0; i < CHARS; i++)
            expected[i] = !expected[i];
    }
}

TEST change_ranges_like_a_list(void) {
    for (int round = 0; round < 20000; round++) {
        charset_t set;
        bool expected[CHARS];
        fill(&set, expected);
        ASSERT(is_same(&set, expected));

        for (int step = 0; step < 6; step++) {
            int from = next_random(CHARS), to = from + next_random(CHARS - from);
            char code[] = {(char)('a' + from), '-', (char)('a' + to), '\0'};
            bool is_adding = next_random(2) == 1;
            vec_t *text = new_text(code);
            (is_adding ? charset_add_darray : charset_subtract_darray)(&set, text);
            vec_free(text);

            for (int i = from; i <= to; i++)
                expected[i] = is_adding;

            ASSERT(is_same(&set, expected));
        }

        charset_fin(&set);
    }

    PASS();
}

TEST combine_like_lists(void) {
    for (int round = 0; round < 20000; round++) {
        charset_t a, b;
        bool in_a[CHARS], in_b[CHARS];
        bool is_adding = next_random(2) == 1;
        fill(&a, in_a);
        fill(&b, in_b);
        (is_adding ? charset_add_charset : charset_subtract_charset)(&a, &b);

        for (int i = 0; i < CHARS; i++)
            in_a[i] = is_adding ? in_a[i] || in_b[i] : in_a[i] && !in_b[i];

        ASSERT(is_same(&a, in_a));
        ASSERT(is_same(&b, in_b));
        charset_fin(&a);
        charset_fin(&b);
    }

    PASS();
}

TEST combine_with_itself(void) {
    for (int round = 0; round < 100; round++) {
        charset_t set;
        bool expected[CHARS], nothing[CHARS] = {false};
        fill(&set, expected);
        charset_add_charset(&set, &set);
        ASSERT(is_same(&set, expected));
        charset_subtract_charset(&set, &set);
        ASSERT(is_same(&set, nothing));
        charset_fin(&set);
    }

    PASS();
}

TEST highest_character(void) {
    charset_t set;
    charset_init(&set);
    charset_add_chars(&set, 5, UINT32_MAX);
    charset_add_chars(&set, 9, 10);
    ASSERT_EQ(2, set.size);
    charset_add_chars(&set, 0, UINT32_MAX);
    ASSERT_EQ(2, set.size);
    charset_add_chars(&set, 0, 0);
    ASSERT_EQ(2, set.size);
    charset_fin(&set);
    PASS();
}

SUITE(charset) {
    RUN_TEST(change_ranges_like_a_list);
    RUN_TEST(combine_like_lists);
    RUN_TEST(combine_with_itself);
    RUN_TEST(highest_character);
}

GREATEST_MAIN_DEFS();

int main(int argc, char **argv) {
    GREATEST_MAIN_BEGIN();
    RUN_SUITE(charset);
    GREATEST_MAIN_END();
}
