#include "../../../src/rt/text.h"
#include "greatest.h"
#include <string.h>

// Compares random changes of a text with the same changes of a list of characters
enum { MOST = 400 };

struct model {
    uint32_t items[MOST];
    int length;
};

static const uint32_t choices[] = {'a', 'b', 0, 0xe9, 0x7ff, 0x800, 0xb9c8, 0xffff, 0x1f600, TEXT_LAST};
static uint32_t seed = 1;

static int pick(int limit) {
    seed = seed * 1103515245u + 12345u;
    return (int)((seed >> 8) % (uint32_t)limit);
}

static uint32_t pick_char(void) {
    return choices[pick(sizeof(choices) / sizeof(choices[0]))];
}

static vec_t *to_text(const struct model *model) {
    vec_t *text = vec_str_alloc();

    for (int i = 0; i < model->length; i++)
        text_push(text, model->items[i]);

    return text;
}

static void replace(struct model *self, int start, int end, const struct model *with) {
    struct model old = *self;

    memcpy(self->items + start, with->items, sizeof(uint32_t) * with->length);
    memcpy(self->items + start + with->length, old.items + end, sizeof(uint32_t) * (old.length - end));
    self->length = start + with->length + old.length - end;
}

static int find(const struct model *self, const struct model *pattern, int from) {
    for (int i = from; i < self->length; i++) {
        int j = 0;

        while (j < pattern->length && i + j < self->length && self->items[i + j] == pattern->items[j])
            j++;

        if (j == pattern->length)
            return i;
    }

    return -1;
}

TEST changes_like_a_list(void) {
    for (int round = 0; round < 300; round++) {
        struct model model = {.length = 0};
        vec_t *text = vec_str_alloc(), *shared = NULL;
        struct model before = {.length = 0};

        for (int step = 0; step < 60; step++) {
            int start = pick(model.length + 1), end = start + pick(model.length - start + 1);
            struct model more = {.length = pick(4)};

            for (int i = 0; i < more.length; i++)
                more.items[i] = pick_char();

            vec_t *more_text = to_text(&more);

            // Changes to one of them can't show in the other one
            if (pick(6) == 0) {
                if (shared != NULL)
                    vec_free(shared);

                shared = vec_clone(text);
                before = model;
            }

            switch (pick(9)) {
            case 0:
            case 1:
                text_concat(text, more_text);
                replace(&model, model.length, model.length, &more);
                break;
            case 2:
                text_set_range(text, start, end, more_text);
                replace(&model, start, end, &more);
                break;
            case 3:
                if (start < model.length) {
                    model.items[start] = pick_char();
                    text_set(text, start, model.items[start]);
                }
                break;
            case 4:
                text_reverse(text);
                for (int i = 0; i < model.length / 2; i++) {
                    uint32_t c = model.items[i];
                    model.items[i] = model.items[model.length - 1 - i];
                    model.items[model.length - 1 - i] = c;
                }
                break;
            case 5:
                if (pick(5) == 0) {
                    text_slice(text, start, end - start);
                    memmove(model.items, model.items + start, sizeof(uint32_t) * (end - start));
                    model.length = end - start;
                }
                break;
            case 6:
                ASSERT_EQ(find(&model, &more, start), text_find(text, more_text, start));
                break;
            default:
                for (int i = 0; i < 3 && model.length > 0; i++) {
                    int at = pick(model.length);
                    uint32_t c, last;

                    ASSERT(text_get(text, at, &c));
                    ASSERT(text_get(text, at - model.length, &last));
                    ASSERT_EQ(model.items[at], c);
                    ASSERT_EQ(model.items[at], last);
                }
            }

            vec_free(more_text);

            if (pick(2) == 0)
                ASSERT_EQ(model.length, text_length(text));
        }

        vec_t *expected = to_text(&model);

        ASSERT(VEC_EQ(expected, text));
        ASSERT_EQ(model.length, text_length(text));
        vec_free(expected);

        if (shared != NULL) {
            expected = to_text(&before);
            ASSERT(VEC_EQ(expected, shared));
            ASSERT_EQ(before.length, text_length(shared));
            vec_free(expected);
            vec_free(shared);
        }

        vec_free(text);
    }

    PASS();
}

// Random bytes, most of which aren't UTF-8. Going through them from both ends has to give the same characters
TEST broken_text_keeps_its_bytes(void) {
    static const uint8_t bytes[] = {'a', 0x80, 0xbf, 0xc3, 0xa9, 0xe0, 0xe1, 0xed, 0x9f, 0xa0, 0xf0, 0x90, 0xf4, 0xff};

    for (int round = 0; round < 3000; round++) {
        vec_t *text = vec_str_alloc(), *again = vec_str_alloc();

        for (int i = pick(12); i > 0; i--)
            vec_str_push(text, bytes[pick(sizeof(bytes))]);

        int length = text_length(text);

        for (int i = 0; i < length; i++) {
            uint32_t c, same;

            ASSERT(text_get(text, i, &c));
            text_push(again, c);

            // Without knowing where it was last
            vec_t *copy = vec_str_alloc_from_data(text->first, text->length);
            ASSERT(text_get(copy, i - length, &same));
            ASSERT_EQ(c, same);
            vec_free(copy);
        }

        ASSERT(VEC_EQ(text, again));

        // Reading it in parts gives all of it, and never more characters than asked for
        FILE *file = tmpfile();
        ASSERT(file != NULL);
        vec_print_to_stream(text, file);
        rewind(file);
        vec_clear(again);

        for (int left = length; left > 0;) {
            int asked = 1 + pick(3);
            vec_t *part = text_alloc_from_file_with_length(file, asked);

            ASSERT_EQ(asked < left ? asked : left, text_length(part));
            left -= text_length(part);
            vec_concat(again, part);
            vec_free(part);
        }

        ASSERT(VEC_EQ(text, again));
        fclose(file);
        vec_free(again);
        vec_free(text);
    }

    PASS();
}

SUITE(text) {
    RUN_TEST(changes_like_a_list);
    RUN_TEST(broken_text_keeps_its_bytes);
}

GREATEST_MAIN_DEFS();

int main(int argc, char **argv) {
    GREATEST_MAIN_BEGIN();
    RUN_SUITE(text);
    GREATEST_MAIN_END();
}
