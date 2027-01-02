// Values as text, to see whether they changed. A long session does this for every variable after every step, so it
// has to be quick. Past.show in stdlib/past/values.madi does the same for everything that's not here
#include "lib.h"
#include <stdlib.h>

enum { MAX_DEPTH = 8, MAX_OBJ_DEPTH = 3, MAX_READABLE = 100000 };

struct show {
    vec_t *text;
    bool is_data;     // Only what can be copied, and nothing with code or variables of its own
    bool is_readable; // On one line for people, with something for every kind of object
};

static bool add_value(struct show *self, madi_obj_t *v, int depth);

// info
static void add_cstr(struct show *self, const char *s) {
    for (; *s != '\0'; s++)
        vec_str_push(self->text, (unsigned char)*s);
}

static void add_str(struct show *self, madi_obj_t *s) {
    vec_concat(self->text, MADI_SEQ_DATA(s));
}

// Without what has a parent of its own, like Meters := Number.new, since that can have another to_string
static bool is_plain(madi_obj_t *v, madi_obj_t *type) {
    return v->o.view->type == type && v != type;
}

static int compare_str(const void *a, const void *b) {
    return vec_cmp(MADI_SEQ_DATA(*(madi_obj_t *const *)a), MADI_SEQ_DATA(*(madi_obj_t *const *)b));
}

static void sort_strs(vec_t *strs) {
    qsort(strs->first, (size_t)VEC_COUNT(strs), sizeof(madi_obj_t *), compare_str);
}

static bool add_scope(struct show *self, madi_scope_t *scope, int depth) {
    madi_vm_t *vm = MADI_VM_OF(scope);
    vec_t *names = vec_ptr_alloc();
    bool is_shown = true;

    scope = scope->scope != NULL ? scope->scope : scope;

    if (scope->o.slots != NULL)
        MADI_SLOTS_EACH(scope->o.slots, name, slot, vec_ptr_push(names, name));

    sort_strs(names);
    add_cstr(self, "{ ");

    for (int i = 0; i < VEC_COUNT(names) && is_shown; i++) {
        madi_obj_t *name = VEC_AT_PTR(names, i);
        struct madi_slot *slot = madi_obj_get_slot(MADI_OBJ(scope), name);

        add_cstr(self, i > 0 ? "; " : "");
        add_str(self, name);
        add_cstr(self, " = ");
        is_shown =
            add_value(self, slot != NULL ? madi_obj_get_value_from_slot(MADI_OBJ(scope), slot) : vm->t_nil, depth + 1);
    }

    vec_free(names);
    add_cstr(self, " }");
    return is_shown;
}

static bool add_map(struct show *self, madi_obj_t *map, int depth) {
    madi_vm_t *vm = MADI_VM_OF(map);
    vec_t *keys = MADI_SEQ_DATA(madi_map_keys(MADI_MAP(map)));
    bool is_text = true;

    VEC_EACH_PTR(keys, i, k, is_text = is_text && is_plain(k, vm->t_str));

    if (is_text)
        sort_strs(keys);

    add_cstr(self, "{ ");

    for (int i = 0; i < VEC_COUNT(keys); i++) {
        madi_obj_t *key = VEC_AT_PTR(keys, i);

        add_cstr(self, i > 0 ? "; " : "");

        if (is_text)
            add_str(self, key);

        else if (!add_value(self, key, depth + 1))
            return false;

        add_cstr(self, " = ");

        if (!add_value(self, madi_map_get(MADI_MAP(map), key), depth + 1))
            return false;
    }

    add_cstr(self, " }");
    return true;
}

// What other types added to a record
static bool add_added(struct show *self, madi_obj_t *record, bool is_first, int depth) {
    vec_t *names = madi_record_get_added(record);
    madi_obj_t *more = MADI_RECORD(record)->more;
    bool is_shown = true;

    for (int i = 0; i < VEC_COUNT(names) && is_shown; i++) {
        madi_obj_t *name = VEC_AT_PTR(names, i);

        add_cstr(self, i == 0 && is_first ? "" : "; ");
        add_str(self, name);
        add_cstr(self, " = ");
        is_shown = add_value(self, madi_obj_get_value_from_slot(more, madi_obj_get_slot(more, name)), depth + 1);
    }

    vec_free(names);
    return is_shown;
}

static bool add_record(struct show *self, madi_obj_t *record, int depth) {
    madi_vm_t *vm = MADI_VM_OF(record);
    madi_obj_t *type = madi_obj_parent(record);
    struct madi_slot *name = madi_obj_find_slot(type, MADI_OBJ(vm->str_class), false, NULL);

    // A copy of a lens would show another record
    if (!MADI_OBJ_IS_DECLARED(type) || name == NULL || (self->is_data && MADI_OBJ_IS_LENS(record)) ||
        madi_record_has_private(type))
        return false;

    struct madi_shape *shape = MADI_RECORD(type)->shape;

    add_str(self, madi_obj_get_value_from_slot(type, name));
    add_cstr(self, " { ");

    for (int i = 0; i < shape->field_count; i++) {
        struct madi_slot *slot = madi_obj_get_slot(record, MADI_OBJ(shape->fields[i].name));

        if (slot == NULL)
            return false;

        add_cstr(self, i > 0 ? "; " : "");
        add_str(self, MADI_OBJ(shape->fields[i].name));
        add_cstr(self, " = ");

        if (!add_value(self, madi_obj_get_value_from_slot(record, slot), depth + 1))
            return false;
    }

    if (!add_added(self, record, shape->field_count == 0, depth))
        return false;

    add_cstr(self, " }");
    return true;
}

// Text on one line, with the quote that ends it marked
static void add_line(struct show *self, madi_obj_t *s) {
    const char *text = MADI_STR_TO_CSTR(s);

    for (int i = 0; i < VEC_COUNT(MADI_SEQ_DATA(s)); i++) {
        if (text[i] == '\n')
            add_cstr(self, "\\n");

        else {
            if (text[i] == '\'')
                add_cstr(self, "\\");

            vec_str_push(self->text, (unsigned char)text[i]);
        }
    }
}

// Any other object, by the name of its type and what it has itself
static void add_obj(struct show *self, madi_obj_t *v, int depth) {
    madi_vm_t *vm = MADI_VM_OF(v);
    struct madi_slot *name = madi_obj_find_slot(v, MADI_OBJ(vm->str_class), false, NULL);
    madi_obj_t *class = name != NULL ? madi_obj_get_value_from_slot(v, name) : NULL;
    int count = 0;

    // A Set keeps what's in it as the keys of a map
    struct madi_slot *items =
        v->o.slots != NULL ? madi_obj_get_slot(v, MADI_OBJ(madi_str_new_from_cstr(vm, "_items"))) : NULL;

    if (items != NULL && is_plain(madi_obj_get_value_from_slot(v, items), vm->t_map)) {
        add_cstr(self, "Set.new(");
        add_value(self, MADI_OBJ(madi_map_keys(MADI_MAP(madi_obj_get_value_from_slot(v, items)))), depth + 1);
        add_cstr(self, ")");
        return;
    }

    if (class != NULL && MADI_OBJ_IS_TYPE(class, vm->t_str))
        add_str(self, class);
    else
        add_cstr(self, "Object");

    if (v->o.slots == NULL || depth > MAX_OBJ_DEPTH || MADI_OBJ_IS_DECLARED(v) || MADI_OBJ_IS_LIMIT(v))
        return;

    MADI_SLOTS_EACH(v->o.slots, key, slot, {
        if (MADI_SLOT_GET_TYPE(slot) != MADI_SLOT_TYPE_OBJ || key == MADI_OBJ(vm->str_type) ||
            vec_str_get(MADI_SEQ_DATA(key), 0) == '_')
            continue;

        madi_obj_t *value = madi_obj_get_value_from_slot(v, slot);

        // An error knows which code it's from
        if (MADI_OBJ_IS_FUNC(value) || MADI_OBJ_IS_INSTR(value))
            continue;

        add_cstr(self, count++ == 0 ? " { " : "; ");
        add_str(self, key);
        add_cstr(self, " = ");
        add_value(self, value, depth + 1);
    });

    if (count > 0)
        add_cstr(self, " }");
}

// Returns false for something that it can't show
static bool add_value(struct show *self, madi_obj_t *v, int depth) {
    madi_vm_t *vm = MADI_VM_OF(v);

    if (depth > MAX_DEPTH || (self->is_readable && VEC_COUNT(self->text) > MAX_READABLE)) {
        add_cstr(self, "...");

    } else if (MADI_OBJ_IS_FUNC(v)) {
        add_cstr(self, "a function");
        return !self->is_data;

    } else if (MADI_OBJ_IS_SCOPE(v)) {
        return !self->is_data && v != vm->t_scope && add_scope(self, MADI_SCOPE(v), depth);

    } else if (v == vm->t_nil || v == vm->t_true || v == vm->t_false) {
        add_cstr(self, v == vm->t_nil ? "Nil" : v == vm->t_true ? "True" : "False");

    } else if (is_plain(v, vm->t_str)) {
        add_cstr(self, "'");

        if (self->is_readable)
            add_line(self, v);
        else
            add_str(self, v);

        add_cstr(self, "'");

    } else if (is_plain(v, vm->t_int) || is_plain(v, vm->t_float)) {
        char cstr[NUM_CSTR_SIZE];

        num_to_cstr(MADI_NUM(v)->data, cstr);
        add_cstr(self, cstr);

    } else if (is_plain(v, vm->t_char)) {
        add_cstr(self, self->is_readable ? "0c" : "");
        text_push(self->text, MADI_CHAR_DATA(v));

    } else if (is_plain(v, vm->t_list)) {
        add_cstr(self, "[");

        for (int i = 0; i < VEC_COUNT(MADI_SEQ_DATA(v)); i++) {
            add_cstr(self, i > 0 ? ", " : "");

            if (!add_value(self, VEC_AT_PTR(MADI_SEQ_DATA(v), i), depth + 1))
                return false;
        }

        add_cstr(self, "]");

    } else if (is_plain(v, vm->t_map)) {
        return add_map(self, v, depth);

    } else if (MADI_OBJ_IS_INSTANCE(v) &&
               !(self->is_readable && (MADI_OBJ_IS_LENS(v) || madi_record_has_private(madi_obj_parent(v))))) {
        return add_record(self, v, depth);

    } else if (self->is_readable) {
        add_obj(self, v, depth);

    } else {
        return false;
    }

    return true;
}

// A value for people who look at what a program did, see watch.c
madi_str_t *madi_show_readable(madi_obj_t *v) {
    madi_str_t *result = madi_str_new(MADI_VM_OF(v));
    struct show show = {.text = MADI_SEQ_DATA(result), .is_readable = true};

    add_value(&show, v, 0);
    return result;
}

bool madi_show_is_data(madi_obj_t *v) {
    struct show show = {.text = MADI_SEQ_DATA(madi_str_new(MADI_VM_OF(v))), .is_data = true};

    return add_value(&show, v, 0);
}

enum same { SAME, OTHER, UNKNOWN };

static enum same compare_values(madi_obj_t *a, madi_obj_t *b, int depth);

static enum same compare_texts(madi_obj_t *a, madi_obj_t *b, int depth) {
    struct show x = {.text = MADI_SEQ_DATA(madi_str_new(MADI_VM_OF(a)))};
    struct show y = {.text = MADI_SEQ_DATA(madi_str_new(MADI_VM_OF(b)))};

    if (!add_value(&x, a, depth) || !add_value(&y, b, depth))
        return UNKNOWN;

    return vec_cmp(x.text, y.text) == 0 ? SAME : OTHER;
}

static enum same compare_maps(madi_obj_t *a, madi_obj_t *b, int depth) {
    madi_vm_t *vm = MADI_VM_OF(a);
    vec_t *keys = MADI_SEQ_DATA(madi_map_keys(MADI_MAP(a)));
    vec_t *others = MADI_SEQ_DATA(madi_map_keys(MADI_MAP(b)));
    bool is_text = true;

    if (VEC_COUNT(keys) != VEC_COUNT(others))
        return OTHER;

    VEC_EACH_PTR(keys, i, k, is_text = is_text && is_plain(k, vm->t_str));

    VEC_EACH_PTR(keys, i, k, {
        // The order of keys that aren't texts can be seen
        madi_obj_t *key = is_text ? k : VEC_AT_PTR(others, i);
        enum same same = is_text ? SAME : compare_values(k, key, depth + 1);

        if (same != SAME)
            return same;

        madi_obj_t *v = madi_map_get(MADI_MAP(b), key);

        if (v == NULL)
            return OTHER;

        same = compare_values(madi_map_get(MADI_MAP(a), k), v, depth + 1);

        if (same != SAME)
            return same;
    });

    return SAME;
}

static enum same compare_records(madi_obj_t *a, madi_obj_t *b, int depth) {
    madi_obj_t *x = madi_obj_parent(a), *y = madi_obj_parent(b);

    if (!MADI_OBJ_IS_DECLARED(x) || !MADI_OBJ_IS_DECLARED(y) || MADI_RECORD(a)->more != NULL ||
        MADI_RECORD(b)->more != NULL || madi_record_has_private(x) || madi_record_has_private(y))
        return compare_texts(a, b, depth);

    struct madi_shape *mine = MADI_RECORD(x)->shape, *theirs = MADI_RECORD(y)->shape;
    struct madi_slot *name = madi_obj_find_slot(x, MADI_OBJ(MADI_VM_OF(a)->str_class), false, NULL);
    struct madi_slot *other = madi_obj_find_slot(y, MADI_OBJ(MADI_VM_OF(b)->str_class), false, NULL);

    if (name == NULL || other == NULL || mine->field_count != theirs->field_count ||
        compare_str(&(madi_obj_t *){madi_obj_get_value_from_slot(x, name)},
                    &(madi_obj_t *){madi_obj_get_value_from_slot(y, other)}) != 0)
        return compare_texts(a, b, depth);

    for (int i = 0; i < mine->field_count; i++) {
        struct madi_slot *v = madi_obj_get_slot(a, MADI_OBJ(mine->fields[i].name));
        struct madi_slot *w = madi_obj_get_slot(b, MADI_OBJ(theirs->fields[i].name));

        if (v == NULL || w == NULL ||
            compare_str(&(madi_obj_t *){MADI_OBJ(mine->fields[i].name)},
                        &(madi_obj_t *){MADI_OBJ(theirs->fields[i].name)}) != 0)
            return compare_texts(a, b, depth);

        enum same same =
            compare_values(madi_obj_get_value_from_slot(a, v), madi_obj_get_value_from_slot(b, w), depth + 1);

        if (same != SAME)
            return same;
    }

    return SAME;
}

static bool is_single(madi_obj_t *v, madi_vm_t *vm) {
    return v == vm->t_nil || v == vm->t_true || v == vm->t_false;
}

// Whether two values would be shown as the same text, without writing it down
static enum same compare_values(madi_obj_t *a, madi_obj_t *b, int depth) {
    madi_vm_t *vm = MADI_VM_OF(a);

    if (depth > MAX_DEPTH)
        return SAME;

    if (is_single(a, vm) && is_single(b, MADI_VM_OF(b)))
        return a == b ? SAME : OTHER;

    if (is_plain(a, vm->t_str) && is_plain(b, vm->t_str))
        return compare_str(&a, &b) == 0 ? SAME : OTHER;

    if (is_plain(a, vm->t_int) && is_plain(b, vm->t_int))
        return num_cmp(MADI_NUM(a)->data, MADI_NUM(b)->data) == 0 ? SAME : compare_texts(a, b, depth);

    if (is_plain(a, vm->t_map) && is_plain(b, vm->t_map))
        return compare_maps(a, b, depth);

    if (MADI_OBJ_IS_INSTANCE(a) && MADI_OBJ_IS_INSTANCE(b))
        return compare_records(a, b, depth);

    if (!is_plain(a, vm->t_list) || !is_plain(b, vm->t_list))
        return compare_texts(a, b, depth);

    vec_t *x = MADI_SEQ_DATA(a), *y = MADI_SEQ_DATA(b);

    if (VEC_COUNT(x) != VEC_COUNT(y))
        return OTHER;

    for (int i = 0; i < VEC_COUNT(x); i++) {
        enum same same = compare_values(VEC_AT_PTR(x, i), VEC_AT_PTR(y, i), depth + 1);

        if (same != SAME)
            return same;
    }

    return SAME;
}

// ext map - funcs
static void show(madi_obj_t *self, madi_scope_t *local, int depth, bool is_data) {
    madi_str_t *result = madi_str_new(MADI_VM);
    struct show show = {.text = MADI_SEQ_DATA(result), .is_data = is_data};
    MADI_RETURN(add_value(&show, MADI_ARG(0), depth) ? MADI_OBJ(result) : MADI_NIL);
}

static void show_vm_obj_num(madi_obj_t *self, madi_scope_t *local) {
    show(self, local, MADI_NUM_TO_INDEX(MADI_ARG(1)), false);
}

// Nil if there's something that it can't show
static void show_same_vm_obj_obj(madi_obj_t *self, madi_scope_t *local) {
    enum same same = compare_values(MADI_ARG(0), MADI_ARG(1), 0);

    MADI_RETURN(same == UNKNOWN ? MADI_NIL : same == SAME ? MADI_TRUE : MADI_FALSE);
}

// The last two types that were seen to have the same name
struct same_types {
    madi_obj_t *a;
    madi_obj_t *b;
};

static bool are_same_types(madi_obj_t *a, madi_obj_t *b, struct same_types *known) {
    if (a == known->a && b == known->b)
        return true;

    if (!MADI_OBJ_IS_DECLARED(a) || !MADI_OBJ_IS_DECLARED(b))
        return false;

    struct madi_slot *name = madi_obj_find_slot(a, MADI_OBJ(MADI_VM_OF(a)->str_class), false, NULL);
    struct madi_slot *other = madi_obj_find_slot(b, MADI_OBJ(MADI_VM_OF(b)->str_class), false, NULL);

    if (name == NULL || other == NULL ||
        compare_str(&(madi_obj_t *){madi_obj_get_value_from_slot(a, name)},
                    &(madi_obj_t *){madi_obj_get_value_from_slot(b, other)}) != 0)
        return false;

    *known = (struct same_types){.a = a, .b = b};
    return true;
}

// Nearly all records of a type share one
static bool are_same_names(madi_layout_t *a, madi_layout_t *b) {
    if (a == b)
        return true;

    if (a->count != b->count)
        return false;

    for (int i = 0; i < a->count; i++) {
        if (!madi_layout_has_name_at(b, i, a->names[i].name, a->names[i].hash))
            return false;
    }

    return true;
}

// Says no if it isn't sure. Nearly everything is the same, and this finds that out without making any objects
static bool is_surely_same(madi_obj_t *a, madi_obj_t *b, int depth, struct same_types *known) {
    madi_vm_t *vm = MADI_VM_OF(a);

    if (depth > MAX_DEPTH)
        return false;

    if (is_single(a, vm))
        return a == b;

    if (is_plain(a, vm->t_str))
        return is_plain(b, vm->t_str) && compare_str(&a, &b) == 0;

    if (is_plain(a, vm->t_int))
        return is_plain(b, vm->t_int) && num_cmp(MADI_NUM(a)->data, MADI_NUM(b)->data) == 0;

    if (is_plain(a, vm->t_list)) {
        if (!is_plain(b, vm->t_list) || VEC_COUNT(MADI_SEQ_DATA(a)) != VEC_COUNT(MADI_SEQ_DATA(b)))
            return false;

        for (int i = 0; i < VEC_COUNT(MADI_SEQ_DATA(a)); i++) {
            if (!is_surely_same(VEC_AT_PTR(MADI_SEQ_DATA(a), i), VEC_AT_PTR(MADI_SEQ_DATA(b), i), depth + 1, known))
                return false;
        }

        return true;
    }

    if (is_plain(a, vm->t_map)) {
        if (!is_plain(b, vm->t_map) || ht_length(MADI_MAP_DATA(a)) != ht_length(MADI_MAP_DATA(b)))
            return false;

        HT_EACH(MADI_MAP_DATA(a), item, {
            ht_item_t *other = ht_get_hashed(MADI_MAP_DATA(b), item->key, item->hash);

            if (other == NULL)
                return false;

            struct madi_map_entry *x = HT_ITEM_VALUE_PTR(item);
            struct madi_map_entry *y = HT_ITEM_VALUE_PTR(other);

            // The order of keys that aren't texts can be seen
            if (x->order != y->order && !is_plain(MADI_OBJ(item->key), vm->t_str))
                return false;

            if (!is_surely_same(x->value, y->value, depth + 1, known))
                return false;
        });

        return true;
    }

    if (!MADI_OBJ_IS_INSTANCE(a) || !MADI_OBJ_IS_INSTANCE(b) || MADI_RECORD(a)->more != NULL ||
        MADI_RECORD(b)->more != NULL || a->o.slots == NULL || b->o.slots == NULL ||
        !are_same_names(a->o.slots->layout, b->o.slots->layout) ||
        !are_same_types(madi_obj_parent(a), madi_obj_parent(b), known))
        return false;

    for (int i = 0; i < a->o.slots->layout->count; i++) {
        if (!is_surely_same(madi_obj_get_value_from_slot(a, &a->o.slots->items[i]),
                            madi_obj_get_value_from_slot(b, &b->o.slots->items[i]),
                            depth + 1,
                            known))
            return false;
    }

    return true;
}

static bool is_variable(madi_obj_t *v) {
    return !MADI_OBJ_IS_CALLABLE(v) && !MADI_OBJ_IS_SCOPE(v) && !MADI_OBJ_IS_DECLARED(v) && !MADI_OBJ_IS_LIMIT(v);
}

// The names of the variables in two modules that aren't the same, of those that both have. A large program has
// thousands of functions, and this runs after every step of a recording
static void show_other_names_vm_scope_scope(madi_obj_t *self, madi_scope_t *local) {
    madi_obj_t *a = MADI_ARG(0), *b = MADI_ARG(1);
    madi_list_t *result = madi_list_new(MADI_VM);
    struct same_types known = {0};

    if (a->o.slots != NULL)
        MADI_SLOTS_EACH(a->o.slots, name, slot, {
            madi_obj_t *v = madi_obj_get_value_from_slot(a, slot);

            if (is_variable(v)) {
                struct madi_slot *other = madi_obj_get_slot(b, name);

                if (other != NULL) {
                    madi_obj_t *w = madi_obj_get_value_from_slot(b, other);

                    if (!is_surely_same(v, w, 0, &known) && compare_values(v, w, 0) != SAME)
                        vec_ptr_push(MADI_SEQ_DATA(result), madi_obj_clone(name));
                }
            }
        });

    MADI_RETURN(result);
}

// Where two lists are different, as far as both go, or for two maps the keys of the first one, or the fields of two
// records. Items that it can't show are in there too
static void show_others_vm_obj_obj(madi_obj_t *self, madi_scope_t *local) {
    madi_vm_t *vm = MADI_VM;
    madi_obj_t *a = MADI_ARG(0), *b = MADI_ARG(1);
    madi_list_t *result = madi_list_new(vm);

    if (is_plain(a, vm->t_list) && is_plain(b, vm->t_list)) {
        vec_t *x = MADI_SEQ_DATA(a), *y = MADI_SEQ_DATA(b);

        for (int i = 0; i < VEC_COUNT(x) && i < VEC_COUNT(y); i++) {
            if (compare_values(VEC_AT_PTR(x, i), VEC_AT_PTR(y, i), 0) != SAME)
                vec_ptr_push(MADI_SEQ_DATA(result), madi_num_new_from_int(vm, i));
        }

        MADI_RETURN(result);
    }

    // Fields that both have, unless other types added some
    if (MADI_OBJ_IS_INSTANCE(a) && MADI_OBJ_IS_INSTANCE(b) && MADI_OBJ_IS_DECLARED(madi_obj_parent(a)) &&
        MADI_RECORD(a)->more == NULL && MADI_RECORD(b)->more == NULL) {
        struct madi_shape *shape = MADI_RECORD(madi_obj_parent(a))->shape;

        for (int i = 0; i < shape->field_count; i++) {
            madi_obj_t *name = MADI_OBJ(shape->fields[i].name);
            struct madi_slot *v = madi_obj_get_slot(a, name), *w = madi_obj_get_slot(b, name);

            if (v != NULL && w != NULL &&
                compare_values(madi_obj_get_value_from_slot(a, v), madi_obj_get_value_from_slot(b, w), 0) != SAME)
                vec_ptr_push(MADI_SEQ_DATA(result), name);
        }

        MADI_RETURN(result);
    }

    if (!is_plain(a, vm->t_map) || !is_plain(b, vm->t_map)) {
        MADI_RETURN(MADI_NIL);
    }

    VEC_EACH_PTR(MADI_SEQ_DATA(madi_map_keys(MADI_MAP(a))), i, k, {
        madi_obj_t *v = madi_map_get(MADI_MAP(b), k);

        if (v == NULL || compare_values(madi_map_get(MADI_MAP(a), k), v, 0) != SAME)
            vec_ptr_push(MADI_SEQ_DATA(result), k);
    });

    MADI_RETURN(result);
}

static void show_data_vm_obj(madi_obj_t *self, madi_scope_t *local) {
    show(self, local, 0, true);
}

// The items of a list, each with its size in front. So one that starts like another has the same items first
static void show_items_vm_list(madi_obj_t *self, madi_scope_t *local) {
    madi_str_t *result = madi_str_new(MADI_VM), *item = madi_str_new(MADI_VM);
    struct show show_all = {.text = MADI_SEQ_DATA(result)}, show_item = {.text = MADI_SEQ_DATA(item)};

    for (int i = 0; i < VEC_COUNT(MADI_SEQ_DATA(MADI_ARG(0))); i++) {
        char size[NUM_CSTR_SIZE];

        vec_clear(show_item.text);

        if (!add_value(&show_item, VEC_AT_PTR(MADI_SEQ_DATA(MADI_ARG(0)), i), 0)) {
            MADI_RETURN(MADI_NIL);
        }

        num_to_cstr(num_from_int(text_length(show_item.text)), size);
        add_cstr(&show_all, size);
        add_cstr(&show_all, ":");
        vec_concat(show_all.text, show_item.text);
    }

    MADI_RETURN(result);
}

// bind all c funcs to madi equiv
void madi_show_lib_init(madi_vm_t *vm) {
    madi_obj_t *tvm = vm->t_vm, *obj = vm->t_obj;

    madi_obj_set_cfunc_madi(tvm, "show", show_vm_obj_num, obj, vm->t_num, NULL);
    madi_obj_set_cfunc_madi(tvm, "show same", show_same_vm_obj_obj, obj, obj, NULL);
    madi_obj_set_cfunc_madi(tvm, "show others", show_others_vm_obj_obj, obj, obj, NULL);
    madi_obj_set_cfunc_madi(
        tvm, "show other names", show_other_names_vm_scope_scope, MADI_OBJ(vm->t_scope), MADI_OBJ(vm->t_scope), NULL);
    madi_obj_set_cfunc_madi(tvm, "show data", show_data_vm_obj, obj, NULL);
    madi_obj_set_cfunc_madi(tvm, "show items", show_items_vm_list, vm->t_list, NULL);
}
