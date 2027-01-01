#include "slots.h"
#include "gc.h"
#include "lib.h"

enum {
    // With more names, an object gets a layout of its own. Every shared one has all of its names, so this keeps them
    // small
    MAX_SHARED_NAMES = 24,

    // Same for names that a program makes up while it runs, which could be different every time
    MAX_MORE = 256,
    MAX_SHARED = 20000
};

// Not using mem_alloc for layouts, so that byte_count only has what the program uses
static void *check(void *block) {
    if (block == NULL)
        ERR("Unable to allocate mem!");

    return block;
}

// new
static void free_layout(madi_layout_t *self) {
    free(self->names);
    free(self->table);
    free(self->more);
    free(self);
}

static void set_table(madi_layout_t *self, int at) {
    int i = (int)(self->names[at].hash & (uint32_t)self->mask);

    while (self->table[i] >= 0)
        i = (i + 1) & self->mask;

    self->table[i] = at;
}

// Has room for the names twice, so that most are right where they belong
static void make_table(madi_layout_t *self) {
    int length = 4;

    while (length < self->count * 2)
        length *= 2;

    self->mask = length - 1;
    self->table = check(realloc(self->table, sizeof(int) * (size_t)length));

    for (int i = 0; i < length; i++)
        self->table[i] = -1;

    for (int at = 0; at < self->count; at++)
        set_table(self, at);
}

static void add_name(madi_layout_t *self, madi_vm_t *vm, madi_obj_t *name, uint32_t hash) {
    uint32_t first = vec_str_get(MADI_SEQ_DATA(name), 0);

    // Something as small as possible for those that never change
    if (!self->is_own || (self->count & (self->count - 1)) == 0) {
        int capacity = self->is_own && self->count > 0 ? self->count * 2 : self->count + 1;

        self->names = check(realloc(self->names, sizeof(struct madi_layout_name) * (size_t)capacity));
    }

    if (vm->str_type != NULL && madi_obj_key_cmp(vm->str_type, name) == 0)
        self->type_at = self->count;

    self->names[self->count++] = (struct madi_layout_name){name, hash};
    self->filter |= madi_layout_filter_bit(hash);
    self->is_last_plain = first != '_' && (first < 'A' || first > 'Z');
}

static madi_layout_t *copy_with(madi_layout_t *self, madi_vm_t *vm, madi_obj_t *name, uint32_t hash, bool is_own) {
    madi_layout_t *result = check(calloc(1, sizeof(madi_layout_t)));
    int capacity = 1;

    while (capacity < self->count)
        capacity *= 2;

    result->names = check(malloc(sizeof(struct madi_layout_name) * (size_t)capacity));
    result->count = self->count;
    result->type_at = self->type_at;
    result->filter = self->filter;
    result->is_own = is_own;

    for (int i = 0; i < self->count; i++)
        result->names[i] = self->names[i];

    add_name(result, vm, name, hash);
    make_table(result);

    if (!is_own) {
        result->next = vm->layouts;
        vm->layouts = result;
        vm->layout_count++;
    }

    return result;
}

void madi_layout_init_all(madi_vm_t *vm) {
    vm->no_layout = check(calloc(1, sizeof(madi_layout_t)));
    vm->no_layout->type_at = -1;
    make_table(vm->no_layout);
}

void madi_layout_free_all(madi_vm_t *vm) {
    while (vm->layouts != NULL) {
        madi_layout_t *next = vm->layouts->next;

        free_layout(vm->layouts);
        vm->layouts = next;
    }

    free_layout(vm->no_layout);
}

static madi_slots_t *alloc_with(madi_layout_t *layout, int capacity) {
    madi_slots_t *self = mem_alloc(sizeof(madi_slots_t) + sizeof(struct madi_slot) * (size_t)capacity);

    self->layout = layout;
    self->items = self->first_items;
    self->capacity = capacity;
    self->refc = 1;
    return self;
}

madi_slots_t *madi_slots_alloc(madi_vm_t *vm) {
    return alloc_with(vm->no_layout, 4);
}

// With the same names and values, and no room for more. The layout has to be one that's shared
madi_slots_t *madi_slots_alloc_from(madi_slots_t *from) {
    assert(!from->layout->is_own);

    madi_slots_t *self = alloc_with(from->layout, from->layout->count);

    memcpy(self->items, from->items, sizeof(struct madi_slot) * (size_t)from->layout->count);
    return self;
}

void madi_slots_free(madi_slots_t *self) {
    if (--self->refc > 0)
        return;

    if (self->layout->is_own)
        free_layout(self->layout);

    if (self->items != self->first_items)
        mem_free(self->items);

    mem_free(self);
}

madi_slots_t *madi_slots_retain(madi_slots_t *self) {
    self->refc++;
    return self;
}

// info
bool madi_layout_is_name_at(madi_layout_t *self, int at, madi_obj_t *name) {
    return at < self->count && madi_layout_has_name_at(self, at, name, madi_obj_hash_code(name));
}

// update
void madi_slots_clear(madi_slots_t *self, madi_vm_t *vm) {
    if (self->layout->is_watched)
        vm->lookup_version++;

    if (self->layout->is_own)
        free_layout(self->layout);

    self->layout = vm->no_layout;
}

// Finds or makes the shared layout that also has the name, or returns NULL if there are too many
static madi_layout_t *get_more(madi_layout_t *self, madi_vm_t *vm, madi_obj_t *name, uint32_t hash) {
    if (self->last_more != NULL && madi_layout_has_name_at(self->last_more, self->count, name, hash))
        return self->last_more;

    for (int i = 0; i < self->more_count; i++) {
        if (madi_layout_has_name_at(self->more[i], self->count, name, hash))
            return self->last_more = self->more[i];
    }

    if (self->count >= MAX_SHARED_NAMES || self->more_count >= MAX_MORE || vm->layout_count >= MAX_SHARED)
        return NULL;

    if ((self->more_count & (self->more_count - 1)) == 0) {
        size_t capacity = self->more_count > 0 ? (size_t)self->more_count * 2 : 1;

        self->more = check(realloc(self->more, sizeof(madi_layout_t *) * capacity));
    }

    self->last_more = self->more[self->more_count++] = copy_with(self, vm, name, hash, false);
    return self->last_more;
}

static void set_capacity(madi_slots_t *self, int capacity) {
    struct madi_slot *items = mem_alloc(sizeof(struct madi_slot) * (size_t)capacity);

    memcpy(items, self->items, sizeof(struct madi_slot) * (size_t)self->layout->count);

    if (self->items != self->first_items)
        mem_free(self->items);

    self->items = items;
    self->capacity = capacity;
}

// Returns the slot for the name, which is a new one with only zeros if there was none
struct madi_slot *madi_slots_set(madi_slots_t *self, madi_vm_t *vm, madi_obj_t *name) {
    uint32_t hash = madi_obj_hash_code(name);
    madi_layout_t *layout = self->layout;
    int at = madi_layout_find(layout, name, hash);

    if (at >= 0)
        return &self->items[at];

    at = layout->count;

    if (at == self->capacity)
        set_capacity(self, self->capacity * 2);

    if (layout->is_own) {
        if (layout->is_watched)
            vm->lookup_version++;

        add_name(layout, vm, name, hash);

        if (layout->count * 2 > layout->mask + 1)
            make_table(layout);
        else
            set_table(layout, at);

    } else {
        madi_layout_t *more = get_more(layout, vm, name, hash);

        self->layout = more != NULL ? more : copy_with(layout, vm, name, hash, true);
    }

    self->items[at] = (struct madi_slot){0};
    return &self->items[at];
}

// Gives it a layout of its own, so that no other object with the same names looks the same to the compact steps
void madi_slots_detach(madi_slots_t *self) {
    if (self->layout->is_own)
        return;

    madi_layout_t *result = check(malloc(sizeof(madi_layout_t)));

    *result = *self->layout;
    result->names = check(malloc(sizeof(struct madi_layout_name) * (size_t)(result->count * 2 + 1)));

    if (result->count > 0)
        memcpy(result->names, self->layout->names, sizeof(struct madi_layout_name) * (size_t)result->count);

    result->table = NULL;
    result->more = NULL;
    result->more_count = 0;
    result->last_more = NULL;
    result->next = NULL;
    result->is_own = true;
    result->is_watched = true;
    make_table(result);
    self->layout = result;
}

// What's in one is in the other from here on. Whether they're frozen or watched stays
void madi_slots_swap(madi_slots_t *self, madi_slots_t *other) {
    // Those that are right here would have to be copied
    if (self->items == self->first_items)
        set_capacity(self, self->capacity);

    if (other->items == other->first_items)
        set_capacity(other, other->capacity);

    madi_slots_t old = *self;

    self->layout = other->layout;
    self->capacity = other->capacity;
    self->items = other->items;
    other->layout = old.layout;
    other->capacity = old.capacity;
    other->items = old.items;
}

// The same names for later, whatever happens to the object. Shared layouts never change, and others get a copy
madi_layout_t *madi_layout_keep(madi_layout_t *self) {
    if (!self->is_own)
        return self;

    madi_layout_t *result = check(malloc(sizeof(madi_layout_t)));

    *result = *self;
    result->names = check(malloc(sizeof(struct madi_layout_name) * (size_t)self->count * 2));
    memcpy(result->names, self->names, sizeof(struct madi_layout_name) * (size_t)self->count);
    result->table = NULL;
    result->more = NULL;

    // Another name asks for more room once the count is a power of 2, and there's always enough until then
    result->is_watched = true;
    make_table(result);
    return result;
}

void madi_layout_release(madi_layout_t *self) {
    if (self->is_own)
        free_layout(self);
}

// Replaces all of its names and values. The layout is one from madi_layout_keep, which can be used again
void madi_slots_put(madi_slots_t *self, madi_layout_t *layout, struct madi_slot *items) {
    if (self->layout->is_own)
        free_layout(self->layout);

    self->layout = madi_layout_keep(layout);

    if (self->capacity < layout->count) {
        if (self->items != self->first_items)
            mem_free(self->items);

        self->items = mem_alloc(sizeof(struct madi_slot) * (size_t)layout->count);
        self->capacity = layout->count;
    }

    if (layout->count > 0)
        memcpy(self->items, items, sizeof(struct madi_slot) * (size_t)layout->count);
}
