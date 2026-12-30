// Values as text, to see whether they changed. A long session does this for every variable after every step, so it
// has to be quick. Past.show in stdlib/Past.madi does the same for everything that's not here
#include "lib.h"
#include <stdlib.h>

enum { MAX_DEPTH = 8 };

struct show {
    vec_t *text;
    bool is_data; // Only what can be copied, and nothing with code or variables of its own
};

static bool add_value(struct show *self, lk_obj_t *v, int depth);

// info
static void add_cstr(struct show *self, const char *s) {
    for (; *s != '\0'; s++)
        vec_str_push(self->text, (unsigned char)*s);
}

static void add_str(struct show *self, lk_obj_t *s) {
    vec_concat(self->text, VEC(s));
}

// Without what has a parent of its own, like Meters := Number.new, since that can have another toString
static bool is_plain(lk_obj_t *v, lk_obj_t *type) {
    return v->o.view->type == type && v != type;
}

static int compare_str(const void *a, const void *b) {
    return vec_cmp(VEC(*(lk_obj_t *const *)a), VEC(*(lk_obj_t *const *)b));
}

static void sort_strs(vec_t *strs) {
    qsort(strs->first, (size_t)VEC_COUNT(strs), sizeof(lk_obj_t *), compare_str);
}

static bool add_scope(struct show *self, lk_scope_t *scope, int depth) {
    lk_vm_t *vm = LK_VM(scope);
    vec_t *names = vec_ptr_alloc();
    bool is_shown = true;

    scope = scope->scope != NULL ? scope->scope : scope;

    if (scope->o.slots != NULL)
        LK_SLOTS_EACH(scope->o.slots, name, slot, vec_ptr_push(names, name));

    sort_strs(names);
    add_cstr(self, "{ ");

    for (int i = 0; i < VEC_COUNT(names) && is_shown; i++) {
        lk_obj_t *name = VEC_ATPTR(names, i);
        struct lk_slot *slot = lk_obj_getslot(LK_OBJ(scope), name);

        add_cstr(self, i > 0 ? ", " : "");
        add_str(self, name);
        add_cstr(self, " = ");
        is_shown =
            add_value(self, slot != NULL ? lk_obj_get_value_from_slot(LK_OBJ(scope), slot) : vm->t_nil, depth + 1);
    }

    vec_free(names);
    add_cstr(self, " }");
    return is_shown;
}

static bool add_map(struct show *self, lk_obj_t *map, int depth) {
    lk_vm_t *vm = LK_VM(map);
    vec_t *keys = VEC(lk_map_keys(LK_MAP(map)));
    bool is_text = true;

    VEC_EACH_PTR(keys, i, k, is_text = is_text && is_plain(k, vm->t_str));

    if (is_text)
        sort_strs(keys);

    add_cstr(self, "{ ");

    for (int i = 0; i < VEC_COUNT(keys); i++) {
        lk_obj_t *key = VEC_ATPTR(keys, i);

        add_cstr(self, i > 0 ? ", " : "");

        if (is_text)
            add_str(self, key);

        else if (!add_value(self, key, depth + 1))
            return false;

        add_cstr(self, " = ");

        if (!add_value(self, lk_map_get(LK_MAP(map), key), depth + 1))
            return false;
    }

    add_cstr(self, " }");
    return true;
}

static bool add_record(struct show *self, lk_obj_t *record, int depth) {
    lk_vm_t *vm = LK_VM(record);
    lk_obj_t *type = lk_obj_parent(record);
    struct lk_slot *name = lk_obj_find_slot(type, LK_OBJ(vm->str_type), false, NULL);

    if (!LK_OBJ_ISDECLARED(type) || name == NULL)
        return false;

    struct lk_shape *shape = LK_RECORD(type)->shape;

    add_str(self, lk_obj_get_value_from_slot(type, name));
    add_cstr(self, " { ");

    for (int i = 0; i < shape->field_count; i++) {
        struct lk_slot *slot = lk_obj_getslot(record, LK_OBJ(shape->fields[i].name));

        if (slot == NULL)
            return false;

        add_cstr(self, i > 0 ? ", " : "");
        add_str(self, LK_OBJ(shape->fields[i].name));
        add_cstr(self, " = ");

        if (!add_value(self, lk_obj_get_value_from_slot(record, slot), depth + 1))
            return false;
    }

    add_cstr(self, " }");
    return true;
}

// Returns false for something that it can't show
static bool add_value(struct show *self, lk_obj_t *v, int depth) {
    lk_vm_t *vm = LK_VM(v);

    if (depth > MAX_DEPTH) {
        add_cstr(self, "...");

    } else if (LK_OBJ_ISFUNC(v)) {
        add_cstr(self, "a function");
        return !self->is_data;

    } else if (LK_OBJ_ISSCOPE(v)) {
        return !self->is_data && v != vm->t_scope && add_scope(self, LK_SCOPE(v), depth);

    } else if (v == vm->t_nil || v == vm->t_true || v == vm->t_false) {
        add_cstr(self, v == vm->t_nil ? "Nil" : v == vm->t_true ? "True" : "False");

    } else if (is_plain(v, vm->t_str)) {
        add_cstr(self, "'");
        add_str(self, v);
        add_cstr(self, "'");

    } else if (is_plain(v, vm->t_int) || is_plain(v, vm->t_float)) {
        char cstr[NUM_CSTR_SIZE];

        num_to_cstr(LK_NUMBER(v)->data, cstr);
        add_cstr(self, cstr);

    } else if (is_plain(v, vm->t_char)) {
        vec_str_push(self->text, CHAR(v));

    } else if (is_plain(v, vm->t_list)) {
        add_cstr(self, "[");

        for (int i = 0; i < VEC_COUNT(VEC(v)); i++) {
            add_cstr(self, i > 0 ? ", " : "");

            if (!add_value(self, VEC_ATPTR(VEC(v), i), depth + 1))
                return false;
        }

        add_cstr(self, "]");

    } else if (is_plain(v, vm->t_map)) {
        return add_map(self, v, depth);

    } else if (LK_OBJ_ISINSTANCE(v)) {
        return add_record(self, v, depth);

    } else {
        return false;
    }

    return true;
}

// ext map - funcs
static void show(lk_obj_t *self, lk_scope_t *local, int depth, bool is_data) {
    lk_str_t *result = lk_str_new(VM);
    struct show show = {.text = VEC(result), .is_data = is_data};
    RETURN(add_value(&show, ARG(0), depth) ? LK_OBJ(result) : NIL);
}

static void show_vm_obj_num(lk_obj_t *self, lk_scope_t *local) {
    show(self, local, CSIZE(ARG(1)), false);
}

static void show_data_vm_obj(lk_obj_t *self, lk_scope_t *local) {
    show(self, local, 0, true);
}

// The items of a list, each with its size in front. So one that starts like another has the same items first
static void show_items_vm_list(lk_obj_t *self, lk_scope_t *local) {
    lk_str_t *result = lk_str_new(VM), *item = lk_str_new(VM);
    struct show show_all = {.text = VEC(result)}, show_item = {.text = VEC(item)};

    for (int i = 0; i < VEC_COUNT(VEC(ARG(0))); i++) {
        char size[NUM_CSTR_SIZE];

        vec_clear(show_item.text);

        if (!add_value(&show_item, VEC_ATPTR(VEC(ARG(0)), i), 0)) {
            RETURN(NIL);
        }

        num_to_cstr(num_from_int(VEC_COUNT(show_item.text)), size);
        add_cstr(&show_all, size);
        add_cstr(&show_all, ":");
        vec_concat(show_all.text, show_item.text);
    }

    RETURN(result);
}

// bind all c funcs to madi equiv
void lk_show_lib_init(lk_vm_t *vm) {
    lk_obj_t *tvm = vm->t_vm, *obj = vm->t_obj;

    lk_obj_set_cfunc_lk(tvm, "show", show_vm_obj_num, obj, vm->t_num, NULL);
    lk_obj_set_cfunc_lk(tvm, "show data", show_data_vm_obj, obj, NULL);
    lk_obj_set_cfunc_lk(tvm, "show items", show_items_vm_list, vm->t_list, NULL);
}
