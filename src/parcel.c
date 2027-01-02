// Copies values for another thread. Every thread has an interpreter of its own, and none of them can look at the
// objects of another one. So one writes a value as bytes, and the other makes the same value from them.
//
// Types aren't copied. They're numbers in the bytes, and whoever writes them gets a list of the types in that order.
// It's up to the library to say which ones they are on the other side, see _isolate.madi.
//
// Lists, maps, records and objects get a number when they first appear, so that the same one is the same one again
// after that, and one can be in itself. Text is only copied
#include "parcel.h"
#include "lib.h"
#include "task.h"

enum tag {
    TAG_NIL,
    TAG_TRUE,
    TAG_FALSE,
    TAG_SMALL, // A whole number in one byte
    TAG_INT,
    TAG_DOUBLE,
    TAG_CHAR,
    TAG_LETTER,
    TAG_TEXT,
    TAG_LIST,
    TAG_INTS, // A list with nothing but whole numbers
    TAG_DOUBLES,
    TAG_MAP,
    TAG_RECORD,
    TAG_FIELDS, // Comes before the first record with these fields, and says what they are
    TAG_VIEW,
    TAG_OBJECT,
    TAG_TYPE,
    TAG_CHARSET,
    TAG_PLACE, // Where an error is from
    TAG_SAME   // One that was there already
};

// Bytes
static void reserve(struct madi_parcel *self, size_t size) {
    if (self->length + size <= self->capacity)
        return;

    size_t capacity = self->capacity > 0 ? self->capacity * 2 : 64;

    while (capacity < self->length + size)
        capacity *= 2;

    self->data = realloc(self->data, capacity);
    self->capacity = capacity;

    if (self->data == NULL)
        ERR("Unable to allocate mem!");
}

static void put_data(struct madi_parcel *self, const void *data, size_t size) {
    if (size == 0)
        return;

    reserve(self, size);
    memcpy(self->data + self->length, data, size);
    self->length += size;
}

static void put_tag(struct madi_parcel *self, enum tag tag) {
    reserve(self, 1);
    self->data[self->length++] = (uint8_t)tag;
}

static void put_count(struct madi_parcel *self, uint32_t count) {
    put_data(self, &count, sizeof(count));
}

static void free_parcel(madi_obj_t *self) {
    free(MADI_PARCEL(self)->data);
}

void madi_parcel_type_init(madi_vm_t *vm) {
    vm->t_parcel = madi_obj_alloc_type(vm->t_obj, sizeof(struct madi_parcel));
    madi_obj_set_free_func(vm->t_parcel, free_parcel);
}

// Frees the data later
madi_obj_t *madi_parcel_new(madi_vm_t *vm, uint8_t *data, size_t length) {
    madi_obj_t *self = madi_obj_alloc(vm->t_parcel);

    MADI_PARCEL(self)->data = data;
    MADI_PARCEL(self)->length = MADI_PARCEL(self)->capacity = length;
    return self;
}

// Writing
#pragma region writing
// Which number something has
struct numbers {
    struct number {
        const void *key;
        uint32_t value;
    } *items;
    size_t mask;
    uint32_t count;
};

struct writer {
    madi_vm_t *vm;
    struct madi_parcel *parcel;
    madi_list_t *types;
    madi_str_t *problem; // How an error starts
    madi_obj_t *inside;  // The record or object that it's at, or NULL
    struct numbers seen, type_numbers, layouts;
};

static struct number *find_number(struct numbers *self, const void *key) {
    size_t i = (size_t)(((uint64_t)(uintptr_t)key >> 4) * 0x9e3779b97f4a7c15u >> 20) & self->mask;

    while (self->items[i].key != NULL && self->items[i].key != key)
        i = (i + 1) & self->mask;

    return &self->items[i];
}

// Returns whether it had one, and gives it the next one if not
static bool has_number(struct numbers *self, const void *key, uint32_t *number) {
    if (self->items == NULL || self->count * 2 > self->mask) {
        struct numbers old = *self;

        self->mask = old.items == NULL ? 15 : old.mask * 2 + 1;
        self->items = calloc(self->mask + 1, sizeof(struct number));

        if (self->items == NULL)
            ERR("Unable to allocate mem!");

        for (size_t i = 0; old.items != NULL && i <= old.mask; i++) {
            if (old.items[i].key != NULL)
                *find_number(self, old.items[i].key) = old.items[i];
        }

        free(old.items);
    }

    struct number *found = find_number(self, key);

    if (found->key != NULL) {
        *number = found->value;
        return true;
    }

    *found = (struct number){.key = key, .value = self->count};
    *number = self->count++;
    return false;
}

// Errors leave C without freeing what's in the tables, so this comes before madi_vm_check_stack
static bool is_too_deep(madi_vm_t *vm) {
    return vm->stack_start - (char *)__builtin_frame_address(0) > (ptrdiff_t)vm->stack_limit;
}

static void free_writer(struct writer *self) {
    free(self->seen.items);
    free(self->type_numbers.items);
    free(self->layouts.items);
}

static noreturn void refuse(struct writer *self, madi_obj_t *v) {
    madi_vm_t *vm = self->vm;
    madi_str_t *problem = self->problem;

    free_writer(self);

    bool is_pointer = MADI_OBJ_IS_TYPE(v, vm->t_cptr);

    if (MADI_OBJ_IS_FUNC(v) || MADI_OBJ_IS_SCOPE(v) || is_pointer) {
        const char *what = MADI_OBJ_IS_FUNC(v) ? "a function" : is_pointer ? "something open" : "a scope or module";

        if (self->inside != NULL)
            madi_vm_raise_cstr(vm,
                               "%s %s, since that has %s in it. Only values can go there, such as numbers, text, "
                               "lists, maps and records",
                               problem,
                               madi_check_describe(self->inside),
                               madi_str_new_from_cstr(vm, what));

        madi_vm_raise_cstr(vm,
                           "%s %s. Only values can go there, such as numbers, text, lists, maps and records",
                           problem,
                           madi_str_new_from_cstr(vm, what));
    }

    madi_vm_raise_cstr(vm, "%s %s, which can't be copied", problem, madi_check_describe(v));
}

static void put_type(struct writer *self, madi_obj_t *type) {
    uint32_t number;

    if (!has_number(&self->type_numbers, type, &number))
        vec_ptr_push(MADI_SEQ_DATA(self->types), madi_obj_add_ref(MADI_OBJ(self->types), type));

    put_count(self->parcel, number);
}

static void put_text(struct madi_parcel *self, vec_t *text) {
    put_count(self, (uint32_t)VEC_COUNT(text));
    put_data(self, text->first, (size_t)VEC_COUNT(text));
}

static void put_num(struct madi_parcel *self, num_t num) {
    if (num.type == NUM_TYPE_DOUBLE) {
        put_tag(self, TAG_DOUBLE);
        put_data(self, &num.d, sizeof(num.d));

    } else if (num.i >= INT8_MIN && num.i <= INT8_MAX) {
        int8_t small = (int8_t)num.i;

        put_tag(self, TAG_SMALL);
        put_data(self, &small, sizeof(small));

    } else {
        put_tag(self, TAG_INT);
        put_data(self, &num.i, sizeof(num.i));
    }
}

static void put_value(struct writer *self, madi_obj_t *v);

static bool is_plain_num(madi_obj_t *v, num_type_t type) {
    madi_vm_t *vm = MADI_VM_OF(v);

    return (v->o.view == vm->t_int->o.view || v->o.view == vm->t_float->o.view) && v->o.slots == NULL &&
           MADI_NUM(v)->data.type == type;
}

static bool is_int(madi_obj_t *v) {
    return MADI_IS_INT(v) || (!MADI_IS_DIRECT(v) && is_plain_num(v, NUM_TYPE_INT));
}

static void put_list(struct writer *self, vec_t *items) {
    struct madi_parcel *parcel = self->parcel;
    int count = VEC_COUNT(items), ints = 0, doubles = 0;
    madi_obj_t **first = (madi_obj_t **)items->first;

    while (ints < count && is_int(first[ints]))
        ints++;

    if (ints == 0)
        while (doubles < count && !MADI_IS_DIRECT(first[doubles]) && is_plain_num(first[doubles], NUM_TYPE_DOUBLE))
            doubles++;

    if (count > 0 && ints == count) {
        put_tag(parcel, TAG_INTS);
        put_count(parcel, (uint32_t)count);
        reserve(parcel, sizeof(int64_t) * (size_t)count);

        for (int i = 0; i < count; i++) {
            int64_t one = MADI_IS_INT(first[i]) ? MADI_TO_INT(first[i]) : MADI_NUM(first[i])->data.i;
            put_data(parcel, &one, sizeof(one));
        }

    } else if (count > 0 && doubles == count) {
        put_tag(parcel, TAG_DOUBLES);
        put_count(parcel, (uint32_t)count);
        reserve(parcel, sizeof(double) * (size_t)count);

        for (int i = 0; i < count; i++)
            put_data(parcel, &MADI_NUM(first[i])->data.d, sizeof(double));

    } else {
        put_tag(parcel, TAG_LIST);
        put_count(parcel, (uint32_t)count);

        for (int i = 0; i < count; i++)
            put_value(self, first[i]);
    }
}

static void put_map(struct writer *self, madi_obj_t *v) {
    vec_t *keys = MADI_SEQ_DATA(madi_map_keys(MADI_MAP(v)));

    put_tag(self->parcel, TAG_MAP);
    put_count(self->parcel, (uint32_t)VEC_COUNT(keys));
    VEC_EACH_PTR(keys, i, key, {
        put_value(self, key);
        put_value(self, madi_map_get(MADI_MAP(v), key));
    });
}

// What views added, as if it came from JSON. A view that knows the type of one looks at it later
static void put_more(struct writer *self, madi_obj_t *more) {
    if (more == NULL) {
        put_count(self->parcel, 0);
        return;
    }

    put_count(self->parcel, (uint32_t)more->o.slots->layout->count);
    MADI_SLOTS_EACH(more->o.slots, name, slot, {
        put_text(self->parcel, MADI_SEQ_DATA(name));
        put_value(self, slot->value.obj);
    });
}

static void put_record(struct writer *self, madi_obj_t *v) {
    madi_slots_t *slots = v->o.slots;
    uint32_t number;

    // One that only belongs to this record can be freed and made again in the same place
    if (slots->layout->is_own || !has_number(&self->layouts, slots->layout, &number)) {
        number = UINT32_MAX;
        put_tag(self->parcel, TAG_FIELDS);
        put_count(self->parcel, (uint32_t)slots->layout->count);
        MADI_SLOTS_EACH(slots, name, slot, {
            (void)slot;
            put_text(self->parcel, MADI_SEQ_DATA(name));
        });
    }

    put_tag(self->parcel, TAG_RECORD);
    put_type(self, v->o.view->type);
    put_count(self->parcel, number);
    MADI_SLOTS_EACH(slots, name, slot, put_value(self, slot->value.obj));
    put_more(self, MADI_RECORD(v)->more);
}

static void put_object(struct writer *self, madi_obj_t *v) {
    int count = 0;

    if (v->o.slots != NULL)
        MADI_SLOTS_EACH(v->o.slots, name, slot, {
            if (MADI_SLOT_GET_TYPE(slot) != MADI_SLOT_TYPE_OBJ)
                refuse(self, v);

            count++;
        });

    put_tag(self->parcel, TAG_OBJECT);
    put_type(self, v->o.view->type);
    put_count(self->parcel, (uint32_t)count);

    if (count > 0)
        MADI_SLOTS_EACH(v->o.slots, name, slot, {
            put_text(self->parcel, MADI_SEQ_DATA(name));
            put_value(self, slot->value.obj);
        });
}

static void put_place(struct writer *self, madi_instr_t *instr) {
    put_tag(self->parcel, TAG_PLACE);
    put_count(self->parcel, (uint32_t)instr->line);
    put_count(self->parcel, (uint32_t)instr->column);

    if (instr->rsrc != NULL)
        put_text(self->parcel, MADI_SEQ_DATA(instr->rsrc));
    else
        put_count(self->parcel, 0);
}

// Whether others find it by its name. A list with one is still a list
static bool has_name(madi_obj_t *v) {
    return MADI_OBJ_OWNS_VIEW(v) || (v->o.view->size == sizeof(madi_obj_t) && v->o.slots != NULL &&
                                     madi_obj_get_slot(v, MADI_OBJ(MADI_VM_OF(v)->str_class)) != NULL);
}

static void put_inside(struct writer *self, madi_obj_t *v, void (*put)(struct writer *, madi_obj_t *)) {
    madi_obj_t *outer = self->inside;

    self->inside = v;
    put(self, v);
    self->inside = outer;
}

static void put_value(struct writer *self, madi_obj_t *v) {
    madi_vm_t *vm = self->vm;
    struct madi_parcel *parcel = self->parcel;
    uint32_t number;

    if (MADI_IS_INT(v)) {
        put_num(parcel, num_from_int(MADI_TO_INT(v)));
        return;
    }

    if (MADI_IS_CHAR(v)) {
        put_tag(parcel, TAG_LETTER);
        put_count(parcel, MADI_TO_CHAR(v));
        return;
    }

    v = madi_task_get_value(v);

    if (v == NULL || v == vm->t_nil) {
        put_tag(parcel, TAG_NIL);
        return;
    }

    if (v == vm->t_true || v == vm->t_false) {
        put_tag(parcel, v == vm->t_true ? TAG_TRUE : TAG_FALSE);
        return;
    }

    if (is_plain_num(v, NUM_TYPE_INT) || is_plain_num(v, NUM_TYPE_DOUBLE)) {
        put_num(parcel, MADI_NUM(v)->data);
        return;
    }

    if (has_name(v) && !MADI_OBJ_IS_SCOPE(v)) {
        put_tag(parcel, TAG_TYPE);
        put_type(self, v);
        return;
    }

    if (MADI_OBJ_IS_FUNC(v) || MADI_OBJ_IS_SCOPE(v) || MADI_OBJ_IS_LIMIT(v))
        refuse(self, v);

    if (MADI_OBJ_IS_INSTR(v)) {
        put_place(self, MADI_INSTR(v));
        return;
    }

    if (madi_obj_has_data_of(v, vm->t_num)) {
        put_num(parcel, MADI_NUM(v)->data);
        return;
    }

    if (madi_obj_has_data_of(v, vm->t_char)) {
        put_tag(parcel, TAG_CHAR);
        put_count(parcel, MADI_CHAR_DATA(v));
        return;
    }

    if (madi_obj_has_data_of(v, vm->t_str)) {
        put_tag(parcel, TAG_TEXT);
        put_text(parcel, MADI_SEQ_RAW_DATA(v));
        return;
    }

    if (madi_obj_has_data_of(v, vm->t_charset)) {
        put_tag(parcel, TAG_CHARSET);
        put_text(parcel, MADI_SEQ_DATA(madi_charset_to_str(v)));
        return;
    }

    if (has_number(&self->seen, v, &number)) {
        put_tag(parcel, TAG_SAME);
        put_count(parcel, number);
        return;
    }

    if (is_too_deep(vm)) {
        free_writer(self);
        madi_vm_check_stack(vm);
    }

    if (MADI_OBJ_IS_LENS(v)) {
        put_tag(parcel, TAG_VIEW);
        put_type(self, v->o.view->type);
        put_value(self, MADI_RECORD(v)->more);

    } else if (MADI_OBJ_IS_INSTANCE(v)) {
        put_inside(self, v, put_record);

    } else if (madi_obj_has_data_of(v, vm->t_list)) {
        put_list(self, MADI_SEQ_RAW_DATA(v));

    } else if (madi_obj_has_data_of(v, vm->t_map)) {
        put_map(self, v);

    } else if (v->o.view->size == sizeof(madi_obj_t)) {
        put_inside(self, v, put_object);

    } else {
        refuse(self, v);
    }
}
#pragma endregion

// Reading
#pragma region reading
struct fields {
    madi_obj_t **names;
    int count;
    madi_obj_t *type; // The type that checks is about, or NULL
    madi_slots_t *slots;
};

struct reader {
    madi_vm_t *vm;
    const uint8_t *at, *end;
    vec_t *types;
    bool is_frozen;
    vec_t *seen;
    struct fields *fields;
    int field_count, layout_count;
    int *layouts; // Which of the fields has the number
    const char *problem;
    madi_obj_t *about;
};

static void free_reader(struct reader *self) {
    for (int i = 0; i < self->field_count; i++) {
        mem_free(self->fields[i].names);

        if (self->fields[i].slots != NULL)
            madi_slots_free(self->fields[i].slots);
    }

    free(self->fields);
    free(self->layouts);
    vec_free(self->seen);
}

static void get_data(struct reader *self, void *data, size_t size) {
    assert((size_t)(self->end - self->at) >= size);
    memcpy(data, self->at, size);
    self->at += size;
}

static uint32_t get_count(struct reader *self) {
    uint32_t count;

    get_data(self, &count, sizeof(count));
    return count;
}

static madi_str_t *get_text(struct reader *self) {
    uint32_t length = get_count(self);
    madi_str_t *text = madi_str_new_from_data(self->vm, self->at, (int)length);

    self->at += length;
    return text;
}

static madi_obj_t *get_name(struct reader *self) {
    madi_obj_t *name = MADI_OBJ(madi_str_share_name(get_text(self)));

    madi_obj_freeze(name);
    return name;
}

// Everything that came from another thread is only a copy, and changing it would do nothing there
static madi_obj_t *finish(struct reader *self, madi_obj_t *v) {
    if (self->is_frozen) {
        madi_obj_freeze(v);
        v->o.mark.is_copy = true;
    }

    return v;
}

static madi_obj_t *get_value(struct reader *self);

static void get_fields(struct reader *self) {
    int count = (int)get_count(self);
    struct fields fields = {.count = count, .names = mem_alloc(sizeof(madi_obj_t *) * (size_t)(count + 1))};

    for (int i = 0; i < count; i++)
        fields.names[i] = get_name(self);

    self->fields = realloc(self->fields, sizeof(struct fields) * (size_t)(self->field_count + 1));

    if (self->fields == NULL)
        ERR("Unable to allocate mem!");

    self->fields[self->field_count++] = fields;
}

// What a record of the type has before it gets its values
static madi_slots_t *make_slots(struct reader *self, struct fields *fields, madi_obj_t *type) {
    madi_vm_t *vm = self->vm;
    struct madi_shape *shape = MADI_RECORD(type)->shape;
    madi_slots_t *slots = madi_slots_alloc(vm);

    madi_record_close(type);

    for (int i = 0; i < fields->count; i++) {
        struct madi_field *found = NULL;

        for (int j = 0; j < shape->field_count && found == NULL; j++) {
            if (madi_obj_key_cmp(shape->fields[j].name, fields->names[i]) == 0)
                found = &shape->fields[j];
        }

        if (found == NULL) {
            self->problem = "%s has other fields there, so the file with it must have changed";
            self->about = type;
        }

        *madi_slots_set(slots, vm, found != NULL ? MADI_OBJ(found->name) : fields->names[i]) =
            (struct madi_slot){.type_and_option = MADI_SLOT_TYPE_OBJ,
                               .check = found != NULL ? found->check : vm->t_obj,
                               .value.obj = vm->t_nil};
    }

    return slots;
}

static madi_obj_t *get_record(struct reader *self) {
    madi_vm_t *vm = self->vm;
    madi_obj_t *type = vec_ptr_get(self->types, (int)get_count(self));
    uint32_t number = get_count(self);

    if (number != UINT32_MAX && (int)number == self->layout_count) {
        self->layouts = realloc(self->layouts, sizeof(int) * (size_t)(self->layout_count + 1));

        if (self->layouts == NULL)
            ERR("Unable to allocate mem!");

        self->layouts[self->layout_count++] = self->field_count - 1;
    }

    int at = number != UINT32_MAX ? self->layouts[number] : self->field_count - 1;
    struct fields *fields = &self->fields[at];

    if (fields->type != type) {
        if (fields->slots != NULL)
            madi_slots_free(fields->slots);

        fields->slots = make_slots(self, fields, type);
        fields->type = type;
    }

    madi_slots_t *slots;
    int count = fields->count;

    if (!fields->slots->layout->is_own) {
        slots = madi_slots_alloc_from(fields->slots);

    } else {
        slots = madi_slots_alloc(vm);
        madi_slots_put(slots, fields->slots->layout, fields->slots->items);
    }

    madi_obj_t *v = madi_obj_alloc_with(type, slots);

    vec_ptr_push(self->seen, v);

    // Reading a value can add to self->fields
    for (int i = 0; i < count; i++) {
        struct madi_slot *slot = &slots->items[i];
        madi_obj_t *value = madi_obj_add_ref(v, get_value(self));

        slot->value.obj = value;

        if (!self->is_frozen && MADI_OBJ_IS_LIMIT(slot->check))
            madi_obj_keep_type(v, slot, value);
    }

    for (uint32_t more = get_count(self); more > 0; more--) {
        madi_obj_t *name = get_name(self);

        madi_record_add_raw(v, name, get_value(self));
    }

    return finish(self, v);
}

static madi_obj_t *get_object(struct reader *self) {
    madi_obj_t *v = madi_obj_alloc(vec_ptr_get(self->types, (int)get_count(self)));

    vec_ptr_push(self->seen, v);

    for (uint32_t count = get_count(self); count > 0; count--) {
        madi_obj_t *name = get_name(self);

        if (v->o.slots == NULL)
            v->o.slots = madi_slots_alloc(self->vm);

        madi_obj_t *value = madi_obj_add_ref(v, get_value(self));

        *madi_slots_set(v->o.slots, self->vm, name) =
            (struct madi_slot){.type_and_option = MADI_SLOT_TYPE_OBJ, .check = self->vm->t_obj, .value.obj = value};
    }

    return finish(self, v);
}

static madi_obj_t *get_list(struct reader *self, enum tag tag) {
    madi_vm_t *vm = self->vm;
    int count = (int)get_count(self);
    madi_list_t *v = madi_list_new(vm);
    vec_t *items = MADI_SEQ_RAW_DATA(v);

    vec_ptr_push(self->seen, v);

    for (int i = 0; i < count; i++) {
        madi_obj_t *one;

        if (tag == TAG_INTS) {
            int64_t number;

            get_data(self, &number, sizeof(number));

            if (MADI_FITS_INT(number)) {
                one = (madi_obj_t *)MADI_FROM_INT(number);
                v->o.mark.has_direct = true;

            } else {
                one = MADI_OBJ(madi_num_new_from_int(vm, number));
            }

        } else if (tag == TAG_DOUBLES) {
            double number;

            get_data(self, &number, sizeof(number));
            one = MADI_OBJ(madi_num_new_from_double(vm, number));

        } else {
            one = get_value(self);
        }

        if (!MADI_IS_DIRECT(one))
            madi_obj_add_ref(MADI_OBJ(v), one);

        vec_ptr_push(items, one);
    }

    return finish(self, MADI_OBJ(v));
}

static madi_obj_t *get_map(struct reader *self) {
    madi_map_t *v = madi_map_new(self->vm);

    vec_ptr_push(self->seen, v);

    for (uint32_t count = get_count(self); count > 0; count--) {
        madi_obj_t *key = get_value(self);

        // The map can have this one without a copy
        if (MADI_OBJ_IS_TYPE(key, self->vm->t_str))
            madi_obj_freeze(key);

        madi_map_set(v, key, get_value(self));
    }

    return finish(self, MADI_OBJ(v));
}

static madi_obj_t *get_place(struct reader *self) {
    madi_instr_t *v = MADI_INSTR(madi_obj_alloc(self->vm->t_instr));

    v->type = MADI_INSTR_TYPE_NONE;
    v->start = v->end = -1;
    v->line = (int)get_count(self);
    v->column = (int)get_count(self);
    v->rsrc = MADI_STR(madi_obj_add_ref(MADI_OBJ(v), MADI_OBJ(get_text(self))));
    return MADI_OBJ(v);
}

static madi_obj_t *get_value(struct reader *self) {
    madi_vm_t *vm = self->vm;
    uint8_t tag;

    if (is_too_deep(vm)) {
        free_reader(self);
        madi_vm_check_stack(vm);
    }

    get_data(self, &tag, 1);

    switch ((enum tag)tag) {
    case TAG_NIL:
        return vm->t_nil;
    case TAG_TRUE:
        return vm->t_true;
    case TAG_FALSE:
        return vm->t_false;

    case TAG_SMALL: {
        int8_t small;

        get_data(self, &small, sizeof(small));
        return MADI_OBJ(madi_num_new_from_int(vm, small));
    }

    case TAG_INT: {
        int64_t i;

        get_data(self, &i, sizeof(i));
        return MADI_OBJ(madi_num_new_from_int(vm, i));
    }

    case TAG_DOUBLE: {
        double d;

        get_data(self, &d, sizeof(d));
        return MADI_OBJ(madi_num_new_from_double(vm, d));
    }

    case TAG_LETTER:
        return madi_str_new_from_char(vm, get_count(self));
    case TAG_CHAR:
        return MADI_OBJ(madi_char_new(vm, get_count(self)));
    case TAG_TEXT:
        return finish(self, MADI_OBJ(get_text(self)));
    case TAG_LIST:
    case TAG_INTS:
    case TAG_DOUBLES:
        return get_list(self, (enum tag)tag);
    case TAG_MAP:
        return get_map(self);

    case TAG_FIELDS:
        get_fields(self);
        return get_value(self);

    case TAG_RECORD:
        return get_record(self);

    case TAG_VIEW: {
        madi_obj_t *v = madi_obj_alloc(vec_ptr_get(self->types, (int)get_count(self)));

        vec_ptr_push(self->seen, v);
        MADI_RECORD(v)->is_lens = true;
        MADI_RECORD(v)->more = madi_obj_add_ref(v, get_value(self));
        return v;
    }

    case TAG_OBJECT:
        return get_object(self);
    case TAG_TYPE:
        return vec_ptr_get(self->types, (int)get_count(self));

    case TAG_CHARSET: {
        madi_obj_t *v = MADI_OBJ(madi_charset_new(vm));

        madi_charset_init_str(v, get_text(self));
        return finish(self, v);
    }

    case TAG_PLACE:
        return get_place(self);
    case TAG_SAME:
        return vec_ptr_get(self->seen, (int)get_count(self));
    }

    BUG("Unknown tag");
}
#pragma endregion

// ext map - funcs
// Writes a value, and adds the types that it needs to the list: _write(value, types, how an error starts). Its name
// has it wait for calls that are in there, see is_looking_inside
static void write_parcel_obj_list_str(madi_obj_t *self, madi_scope_t *local) {
    madi_obj_t *parcel = madi_parcel_new(MADI_VM, NULL, 0);
    struct writer w = {.vm = MADI_VM,
                       .parcel = MADI_PARCEL(parcel),
                       .types = MADI_LIST(MADI_ARG(1)),
                       .problem = MADI_STR(MADI_ARG(2))};

    madi_obj_add_ref(MADI_OBJ(local), parcel);
    put_value(&w, MADI_ARG(0));
    free_writer(&w);
    MADI_RETURN(parcel);
}

static madi_obj_t *read_parcel(madi_obj_t *self, vec_t *types, bool is_frozen) {
    madi_vm_t *vm = MADI_VM;

    if (MADI_PARCEL(self)->data == NULL)
        madi_vm_raise_cstr(vm, "There's nothing in the parcel");

    // Types look at what their fields can be, which can run code. This does it before anything would have to be freed
    // after an error
    for (int i = 0; i < VEC_COUNT(types); i++) {
        madi_obj_t *type = VEC_AT_PTR(types, i);

        if (MADI_OBJ_IS_DECLARED(type))
            madi_record_close(type);
    }

    struct reader r = {.vm = vm,
                       .at = MADI_PARCEL(self)->data,
                       .end = MADI_PARCEL(self)->data + MADI_PARCEL(self)->length,
                       .types = types,
                       .is_frozen = is_frozen,
                       .seen = vec_ptr_alloc()};
    madi_obj_t *v = get_value(&r);

    free_reader(&r);

    if (r.problem != NULL)
        madi_vm_raise_cstr(vm, r.problem, madi_check_describe(r.about));

    return v;
}

// For numbers, text, lists and maps, which need no types
madi_obj_t *madi_parcel_read_plain(madi_obj_t *self) {
    return read_parcel(self, MADI_SEQ_DATA(madi_list_new(MADI_VM)), false);
}

// Makes the value again: read(types, whether it can't be changed)
static void read_parcel_list_bool(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(read_parcel(self, MADI_SEQ_DATA(MADI_ARG(0)), MADI_ARG(1) == MADI_TRUE));
}

static void size_parcel(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(madi_num_new_from_int(MADI_VM, (int64_t)MADI_PARCEL(self)->length));
}

// Where whoever needs the type can find it: its name, as in Date or Web.Reply, and the path of its module, or Nil if
// it's in the library. Gives Nil for one that has no name in any of them. Modules is a list of [path, module]
static madi_obj_t *find_named(madi_obj_t *from, madi_obj_t *name) {
    struct madi_slot *slot = madi_obj_get_slot(from, name);

    return slot != NULL && MADI_SLOT_GET_TYPE(slot) == MADI_SLOT_TYPE_OBJ && !MADI_IS_DIRECT(slot->value.obj)
               ? slot->value.obj
               : NULL;
}

static madi_list_t *make_place(madi_vm_t *vm, madi_str_t *name, madi_obj_t *path) {
    madi_list_t *result = madi_list_new(vm);

    vec_ptr_push(MADI_SEQ_DATA(result), madi_obj_clone(MADI_OBJ(name)));
    vec_ptr_push(MADI_SEQ_DATA(result), path);
    return result;
}

static void find_type_parcel_obj_list(madi_obj_t *self, madi_scope_t *local) {
    madi_vm_t *vm = MADI_VM;
    madi_obj_t *type = MADI_ARG(0), *global = MADI_OBJ(vm->global);
    madi_obj_t *name = type->o.slots != NULL ? find_named(type, MADI_OBJ(vm->str_class)) : NULL;

    if (name == NULL || !MADI_OBJ_IS_TYPE(name, vm->t_str))
        MADI_RETURN(vm->t_nil);

    if (find_named(global, name) == type || find_named(MADI_OBJ(vm->core), name) == type)
        MADI_RETURN(make_place(vm, MADI_STR(name), vm->t_nil));

    VEC_EACH_PTR(MADI_SEQ_DATA(MADI_ARG(1)), i, pair, {
        vec_t *data = MADI_SEQ_DATA(pair);

        if (find_named(VEC_AT_PTR(data, 1), name) == type)
            MADI_RETURN(make_place(vm, MADI_STR(name), VEC_AT_PTR(data, 0)));
    });

    MADI_SLOTS_EACH(global->o.slots, library, slot, {
        madi_obj_t *v = find_named(global, library);

        if (v != NULL && MADI_SLOT_HAS_OPTION(slot, MADI_SLOT_OPTION_READONLY) && v->o.slots != NULL &&
            find_named(v, name) == type) {
            madi_str_t *way = madi_str_new_from_darray(vm, MADI_SEQ_DATA(library));

            vec_str_push(MADI_SEQ_DATA(way), '.');
            vec_concat(MADI_SEQ_DATA(way), MADI_SEQ_DATA(name));
            MADI_RETURN(make_place(vm, way, vm->t_nil));
        }
    });
    MADI_RETURN(vm->t_nil);
}

void madi_parcel_lib_init(madi_vm_t *vm) {
    madi_obj_t *parcel = vm->t_parcel, *obj = vm->t_obj, *list = vm->t_list;

    madi_obj_set_slot_by_cstr(vm->t_vm, "parcel", NULL, parcel);
    madi_obj_set_cfunc_madi(parcel, "_write", write_parcel_obj_list_str, obj, list, vm->t_str, NULL);
    madi_obj_set_cfunc_madi(parcel, "read", read_parcel_list_bool, list, vm->t_bool, NULL);
    madi_obj_set_cfunc_madi(parcel, "size", size_parcel, NULL);
    madi_obj_set_cfunc_madi(parcel, "find_type", find_type_parcel_obj_list, obj, list, NULL);
}
