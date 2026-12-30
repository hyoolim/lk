#include "lib.h"

#include "greatest.h"

static madi_vm_t *vm;

static madi_obj_t *name_new(const char *start, int i) {
    char name[32];

    snprintf(name, sizeof(name), "%s%d", start, i);
    return MADI_OBJ(madi_str_new_from_cstr(vm, name));
}

static struct madi_slot *find(madi_slots_t *self, const char *start, int i) {
    madi_obj_t *name = name_new(start, i);
    return madi_slots_get(self, name, madi_obj_hash_code(name));
}

static void add(madi_slots_t *self, const char *start, int i) {
    madi_slots_set(self, vm, name_new(start, i))->value.lkobj = MADI_OBJ(madi_num_new_from_int(vm, i));
}

static bool has(madi_slots_t *self, const char *start, int i) {
    struct madi_slot *slot = find(self, start, i);
    return slot != NULL && MADI_NUMBER(slot->value.lkobj)->data.i == i;
}

TEST finds_every_name(int count) {
    madi_slots_t *self = madi_slots_alloc(vm);

    for (int i = 0; i < count; i++) {
        ASSERT_EQ(NULL, find(self, "n", i));
        add(self, "n", i);

        for (int before = 0; before <= i; before++)
            ASSERT(has(self, "n", before));
    }

    ASSERT_EQ(count, self->layout->count);
    ASSERT_EQ(NULL, find(self, "other", 1));

    // In the order that they were added in
    int at = 0;

    MADI_SLOTS_EACH(self, name, slot, {
        ASSERT_EQ(0, madi_obj_key_cmp(name, name_new("n", at)));
        ASSERT_EQ(at, MADI_NUMBER(slot->value.lkobj)->data.i);
        at++;
    });

    ASSERT_EQ(count, at);
    madi_slots_free(self);
    PASS();
}

TEST same_names_share_a_layout(void) {
    madi_slots_t *a = madi_slots_alloc(vm), *b = madi_slots_alloc(vm);

    for (int i = 0; i < 6; i++) {
        add(a, "s", i);
        add(b, "s", i);
        ASSERT_EQ(a->layout, b->layout);
    }

    // Setting one again adds nothing
    madi_layout_t *before = a->layout;
    madi_slots_set(a, vm, name_new("s", 3));
    ASSERT_EQ(before, a->layout);

    add(a, "x", 1);
    add(b, "y", 1);
    ASSERT(a->layout != b->layout);
    ASSERT(has(a, "x", 1) && find(a, "y", 1) == NULL);
    ASSERT(has(b, "y", 1) && find(b, "x", 1) == NULL);

    madi_slots_clear(a, vm);
    ASSERT_EQ(vm->no_layout, a->layout);
    ASSERT_EQ(NULL, find(a, "s", 0));
    add(a, "s", 0);
    ASSERT(has(a, "s", 0));
    madi_slots_free(a);
    madi_slots_free(b);
    PASS();
}

TEST many_names_need_their_own(void) {
    madi_slots_t *a = madi_slots_alloc(vm), *b = madi_slots_alloc(vm);

    for (int i = 0; i < 100; i++) {
        add(a, "m", i);
        add(b, "m", i);
    }

    ASSERT(a->layout->is_own && b->layout->is_own && a->layout != b->layout);
    add(a, "only", 1);
    ASSERT_EQ(NULL, find(b, "only", 1));

    // Clearing it lets it share again
    madi_slots_clear(a, vm);
    add(a, "m", 0);
    ASSERT(!a->layout->is_own);
    madi_slots_free(a);
    madi_slots_free(b);
    PASS();
}

// A program can make up names forever
TEST made_up_names_stay_few(void) {
    for (int i = 0; i < 2000; i++) {
        madi_slots_t *self = madi_slots_alloc(vm);

        add(self, "made_up", i);
        ASSERT(has(self, "made_up", i));
        add(self, "more", i);
        ASSERT(has(self, "made_up", i) && has(self, "more", i));
        madi_slots_free(self);
    }

    ASSERT(vm->no_layout->more_count <= 256);
    PASS();
}

TEST swaps(int a_count, int b_count) {
    madi_slots_t *a = madi_slots_alloc(vm), *b = madi_slots_alloc(vm);

    for (int i = 0; i < a_count; i++)
        add(a, "a", i);

    for (int i = 0; i < b_count; i++)
        add(b, "b", i);

    madi_slots_swap(a, b);
    ASSERT_EQ(b_count, a->layout->count);
    ASSERT_EQ(a_count, b->layout->count);

    for (int i = 0; i < a_count; i++)
        ASSERT(has(b, "a", i));

    for (int i = 0; i < b_count; i++)
        ASSERT(has(a, "b", i));

    // Each still has room for more
    add(a, "new", 1);
    add(b, "new", 2);
    ASSERT(has(a, "new", 1) && has(b, "new", 2));
    madi_slots_free(a);
    madi_slots_free(b);
    PASS();
}

GREATEST_MAIN_DEFS();

int main(int argc, char **argv) {
    GREATEST_MAIN_BEGIN();
    vm = madi_vm_new();
    RUN_TESTp(finds_every_name, 0);
    RUN_TESTp(finds_every_name, 5);
    RUN_TESTp(finds_every_name, 24);
    RUN_TESTp(finds_every_name, 25);
    RUN_TESTp(finds_every_name, 300);
    RUN_TEST(same_names_share_a_layout);
    RUN_TEST(many_names_need_their_own);
    RUN_TEST(made_up_names_stay_few);
    RUN_TESTp(swaps, 2, 3);
    RUN_TESTp(swaps, 2, 9);
    RUN_TESTp(swaps, 9, 2);
    RUN_TESTp(swaps, 40, 0);
    RUN_TESTp(swaps, 40, 50);
    madi_vm_free(vm);
    GREATEST_MAIN_END();
}
