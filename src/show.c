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

// Without what has a parent of its own, like Meters := Number.new, since that can have another toString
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

        add_cstr(self, i > 0 ? ", " : "");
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

        add_cstr(self, i > 0 ? ", " : "");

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

// What views added to a record
static bool add_added(struct show *self, madi_obj_t *record, bool is_first, int depth) {
    vec_t *names = madi_record_get_added(record);
    madi_obj_t *more = MADI_RECORD(record)->more;
    bool is_shown = true;

    for (int i = 0; i < VEC_COUNT(names) && is_shown; i++) {
        madi_obj_t *name = VEC_AT_PTR(names, i);

        add_cstr(self, i == 0 && is_first ? "" : ", ");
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

    // A copy of a view would show another record
    if (!MADI_OBJ_IS_DECLARED(type) || name == NULL || (self->is_data && MADI_OBJ_IS_LENS(record)))
        return false;

    struct madi_shape *shape = MADI_RECORD(type)->shape;

    add_str(self, madi_obj_get_value_from_slot(type, name));
    add_cstr(self, " { ");

    for (int i = 0; i < shape->field_count; i++) {
        struct madi_slot *slot = madi_obj_get_slot(record, MADI_OBJ(shape->fields[i].name));

        if (slot == NULL)
            return false;

        add_cstr(self, i > 0 ? ", " : "");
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

        add_cstr(self, count++ == 0 ? " { " : ", ");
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

    } else if (MADI_OBJ_IS_INSTANCE(v) && !(self->is_readable && MADI_OBJ_IS_LENS(v))) {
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

// ext map - funcs
static void show(madi_obj_t *self, madi_scope_t *local, int depth, bool is_data) {
    madi_str_t *result = madi_str_new(MADI_VM);
    struct show show = {.text = MADI_SEQ_DATA(result), .is_data = is_data};
    MADI_RETURN(add_value(&show, MADI_ARG(0), depth) ? MADI_OBJ(result) : MADI_NIL);
}

static void show_vm_obj_num(madi_obj_t *self, madi_scope_t *local) {
    show(self, local, MADI_NUM_TO_INDEX(MADI_ARG(1)), false);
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
    madi_obj_set_cfunc_madi(tvm, "show data", show_data_vm_obj, obj, NULL);
    madi_obj_set_cfunc_madi(tvm, "show items", show_items_vm_list, vm->t_list, NULL);
}
