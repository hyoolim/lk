// What a program is like at some moment, as text, so that it can go on from there later or somewhere else.
//
// Code isn't part of it. Whoever reads the text starts the same code first, which makes the same things in the same
// order. So what was there when it started only needs a number, and what's in it if that has changed since. Everything
// newer is in the text as a whole:
//
//   roots #0 #1            what the caller asked for
//   #0 scope total = 5     something from the start, with what's in it now
//   #7 list #3 1           something new
//
// Functions are the place of their code and the variables around them. What's in the library is there by name, as in
// @Core.Comparable, and words that the caller knows are ~random
#include "state.h"
#include "lib.h"
#include "task.h"
#include <errno.h>
#include <stdlib.h>

// type
// What was there at the start
struct madi_start {
    struct madi_common o;
    madi_obj_t **items;
    madi_view_t **views; // Which they had
    uint64_t *hashes;    // Of what was in them
    uint64_t contents;   // The same for all of them, but without the way to what's in the library
    uint64_t shape;      // What kinds of things they are, which only depends on the code
    int length;
    uint64_t moment; // Everything newer was made after it
    ht_t numbers;    // Where each of them is in items
};
#define START(self) ((struct madi_start *)(self))

// A way to something in the library: where it is, and the step from there
struct path {
    madi_obj_t *obj;
    int from; // Or -1 for one that has a name itself
    enum { PATH_NAME, PATH_SLOT, PATH_CASE, PATH_HOME, PATH_PARENT, PATH_FIELD, PATH_ITEM, PATH_ORIGIN } kind;
    madi_obj_t *name;
    int at;
};

struct code {
    madi_obj_t *owner; // A function in the library, or NULL for one of the codes
    int code;
    int at;
};

struct writer {
    madi_vm_t *vm;
    struct madi_start *start; // Or NULL if this is about the start itself
    madi_obj_t **items;
    int length, capacity;
    ht_t numbers;
    bool *is_seen; // For each item, whether it's in the queue or was
    int *queue;    // Items in the order that someone gets to them
    int queue_length;
    ht_t known;           // Names of what the caller knows
    ht_t paths;           // Which of the paths leads to something
    ht_t codes;           // Where code is, by its first instruction
    ht_t instrs;          // And where each instruction is, which only errors need
    madi_list_t *sources; // The codes
    ht_t slots;           // Who wrote slots that more than one object has
    struct path *path;
    int path_length, path_capacity;
    bool has_all_codes;
    bool is_brief;   // Leaves out the way to something in the library, which depends on what else is loaded
    bool has_limits; // Something in there can only change what's new enough, so all of them say when they were made
    vec_t *text;
    const char *problem; // Why it can't be written, or NULL
    madi_obj_t *about;
};

// What a function finds out about itself
enum { KNOWN_LATER = MADI_FUNC_IS_CHECKED | MADI_FUNC_IS_READY };

static uint32_t hash_pointer(const void *key) {
    return (uint32_t)(((uint64_t)(uintptr_t)key >> 4) * 0x9e3779b97f4a7c15u >> 32);
}

static int compare_pointer(const void *a, const void *b) {
    return a != b;
}

static void init_table(ht_t *self, size_t size) {
    memset(self, 0, sizeof(*self));
    ht_init(self, (int)size, hash_pointer, compare_pointer);
}

static void *grow(void *items, size_t size) {
    items = realloc(items, size);

    if (items == NULL)
        ERR("Unable to allocate mem!");

    return items;
}

static void free_start(madi_obj_t *self) {
    free(START(self)->items);
    free(START(self)->views);
    free(START(self)->hashes);

    if (START(self)->numbers.data != NULL)
        ht_fin(&START(self)->numbers);
}

static MADI_OBJ_DEF_MARK_FUNC(mark_start) {
    for (int i = 0; i < START(self)->length; i++)
        mark(START(self)->items[i]);
}

void madi_state_type_init(madi_vm_t *vm) {
    vm->t_start = madi_obj_alloc_type(vm->t_obj, sizeof(struct madi_start));
    madi_obj_set_mark_func(vm->t_start, mark_start);
    madi_obj_set_free_func(vm->t_start, free_start);
}

// Code
// Numbers all functions in some code, in the order that they're written in. Or with visit_instr, everything in it
struct walk {
    void (*visit)(void *data, madi_lfunc_t *code, int at);
    void (*visit_instr)(void *data, madi_instr_t *instr, int at);
    void *data;
    int count, instr_count;
};

static void walk_func(struct walk *self, madi_lfunc_t *func);

static void walk_code(struct walk *self, madi_instr_t *instr) {
    if (instr != NULL)
        madi_vm_check_stack(MADI_VM_OF(instr));

    for (; instr != NULL; instr = instr->next) {
        if (self->visit_instr != NULL)
            self->visit_instr(self->data, instr, self->instr_count++);

        if (instr->v == NULL)
            continue;

        if (MADI_OBJ_IS_INSTR(instr->v))
            walk_code(self, MADI_INSTR(instr->v));

        else if (instr->type == MADI_INSTR_TYPE_FUNC && MADI_OBJ_IS_LFUNC(instr->v))
            walk_func(self, MADI_LFUNC(instr->v));
    }
}

static void walk_func(struct walk *self, madi_lfunc_t *func) {
    if (self->visit != NULL)
        self->visit(self->data, func, self->count++);

    walk_code(self, func->cf.sig_def);
    walk_code(self, func->cf.result_def);
    walk_code(self, func->first);

    if (func->cases != NULL)
        VEC_EACH_PTR(MADI_SEQ_DATA(func->cases), i, one, walk_func(self, MADI_LFUNC(one)));
}

// Copies of a function share this, whatever scope they're in. NULL if there's no code at all
static void *get_key(madi_lfunc_t *func) {
    return func->first != NULL           ? (void *)func->first
           : func->cf.sig_def != NULL    ? (void *)func->cf.sig_def
           : func->cf.result_def != NULL ? (void *)func->cf.result_def
                                         : NULL;
}

struct add_codes {
    struct writer *writer;
    struct code place;
};

static void add_code(void *data, madi_lfunc_t *func, int at) {
    struct add_codes *add = data;
    void *key = get_key(func);

    if (key == NULL || ht_get(&add->writer->codes, key) != NULL)
        return;

    add->place.at = at;
    *(struct code *)ht_set(&add->writer->codes, key) = add->place;
}

static void add_instr(void *data, madi_instr_t *instr, int at) {
    struct add_codes *add = data;

    if (ht_get(&add->writer->instrs, instr) != NULL)
        return;

    add->place.at = at;
    *(struct code *)ht_set(&add->writer->instrs, instr) = add->place;
}

// The library
static void add_path(struct writer *self, madi_obj_t *v, int from, int kind, madi_obj_t *name, int at) {
    madi_vm_t *vm = self->vm;

    if (v == NULL || MADI_IS_DIRECT(v) || v == vm->t_nil || v == vm->t_true || v == vm->t_false ||
        ht_get(&self->paths, v) != NULL)
        return;

    // What the program made can be in there too, such as a word that it gave to the library
    if (ht_get(&self->numbers, v) != NULL || ht_get(&self->known, v) != NULL)
        return;

    if (self->path_length == self->path_capacity) {
        self->path_capacity = self->path_capacity > 0 ? self->path_capacity * 2 : 4096;
        self->path = grow(self->path, sizeof(struct path) * (size_t)self->path_capacity);
    }

    // Words of the library can be in front of what a program made, which has to stay the same ones
    if (v->o.slots != NULL && v->o.slots->refc > 1 && ht_get(&self->slots, v->o.slots) == NULL)
        *(madi_obj_t **)ht_set(&self->slots, v->o.slots) = v;

    *(int *)ht_set(&self->paths, v) = self->path_length;
    self->path[self->path_length++] = (struct path){.obj = v, .from = from, .kind = kind, .name = name, .at = at};
}

static void follow_paths(struct writer *self, int from) {
    for (int i = from; i < self->path_length; i++) {
        madi_obj_t *v = self->path[i].obj;

        if (v->o.slots != NULL) {
            MADI_SLOTS_EACH(v->o.slots, name, slot, {
                if (MADI_SLOT_GET_TYPE(slot) == MADI_SLOT_TYPE_OBJ)
                    add_path(self, slot->value.obj, i, PATH_SLOT, name, 0);
            });
        }

        if (MADI_OBJ_IS_GFUNC(v) && v != self->vm->t_gfunc) {
            VEC_EACH_PTR(MADI_GFUNC(v)->funcs, at, f, add_path(self, f, i, PATH_CASE, NULL, at));

        } else if (MADI_OBJ_IS_LFUNC(v)) {
            add_path(self, MADI_OBJ(MADI_LFUNC(v)->scope), i, PATH_HOME, NULL, 0);

        } else if (MADI_OBJ_IS_SCOPE(v)) {
            add_path(self, MADI_OBJ(MADI_SCOPE(v)->parent), i, PATH_PARENT, NULL, 0);

        } else if (MADI_OBJ_IS_DECLARED(v)) {
            struct madi_shape *shape = MADI_RECORD(v)->shape;

            for (int at = 0; at < shape->field_count; at++)
                add_path(self, shape->fields[at].check, i, PATH_FIELD, NULL, at);

        } else if (MADI_OBJ_IS_LIMIT(v)) {
            add_path(self, MADI_LIMIT(v)->base, i, PATH_ORIGIN, NULL, 0);
            add_path(self, MADI_LIMIT(v)->item, i, PATH_ITEM, NULL, 0);

        } else if (madi_obj_has_data_of(v, self->vm->t_list)) {
            VEC_EACH_PTR(MADI_SEQ_RAW_DATA(v), at, one, add_path(self, one, i, PATH_CASE, NULL, at));
        }
    }
}

static void find_library(struct writer *self, madi_list_t *libraries) {
    VEC_EACH_PTR(MADI_SEQ_DATA(libraries), i, pair, {
        vec_t *data = MADI_SEQ_DATA(pair);
        int from = self->path_length;

        // What's in the ones before it doesn't depend on whoever asks, unlike the last ones
        add_path(self, VEC_AT_PTR(data, 1), -1, PATH_NAME, VEC_AT_PTR(data, 0), 0);
        follow_paths(self, from);
    });
}

// Writing
static void write_cstr(struct writer *self, const char *s) {
    for (; *s != '\0'; s++)
        vec_str_push(self->text, (unsigned char)*s);
}

static void write_int(struct writer *self, int64_t i) {
    char cstr[NUM_CSTR_SIZE];

    num_to_cstr(num_from_int(i), cstr);
    write_cstr(self, cstr);
}

static bool is_plain_name(vec_t *text) {
    uint8_t *at = (uint8_t *)text->first;

    for (int i = 0; i < VEC_COUNT(text); i++) {
        if (!(at[i] == '_' || at[i] == '?' || at[i] == '!' || (at[i] >= '0' && at[i] <= '9') ||
              (at[i] >= 'a' && at[i] <= 'z') || (at[i] >= 'A' && at[i] <= 'Z')))
            return false;
    }

    return VEC_COUNT(text) > 0;
}

static void write_text(struct writer *self, vec_t *text) {
    uint8_t *at = (uint8_t *)text->first;

    write_cstr(self, "'");

    for (int i = 0; i < VEC_COUNT(text); i++) {
        if (at[i] == '\n')
            write_cstr(self, "\\n");

        else if (at[i] == '\r')
            write_cstr(self, "\\r");

        else {
            if (at[i] == '\\' || at[i] == '\'')
                write_cstr(self, "\\");

            vec_str_push(self->text, at[i]);
        }
    }

    write_cstr(self, "'");
}

static void write_name(struct writer *self, madi_obj_t *name) {
    vec_t *text = MADI_SEQ_DATA(name);

    if (is_plain_name(text))
        vec_concat(self->text, text);
    else
        write_text(self, text);
}

static void refuse(struct writer *self, const char *problem, madi_obj_t *about) {
    if (self->problem == NULL) {
        self->problem = problem;
        self->about = about;
    }
}

static void write_path(struct writer *self, int i) {
    static const char *kinds[] = {
        [PATH_CASE] = "[",
        [PATH_HOME] = "^home",
        [PATH_PARENT] = "^parent",
        [PATH_FIELD] = "^field[",
        [PATH_ITEM] = "^item",
        [PATH_ORIGIN] = "^base",
    };
    struct path *path = &self->path[i];

    if (self->is_brief) {
        write_cstr(self, "@");
        return;
    }

    if (path->from >= 0)
        write_path(self, path->from);

    if (path->kind == PATH_NAME) {
        write_cstr(self, "@");
        write_name(self, path->name);

    } else if (path->kind == PATH_SLOT) {
        write_cstr(self, ".");
        write_name(self, path->name);

    } else {
        write_cstr(self, kinds[path->kind]);

        if (path->kind == PATH_CASE || path->kind == PATH_FIELD) {
            write_int(self, path->at);
            write_cstr(self, "]");
        }
    }
}

static int add_item(struct writer *self, madi_obj_t *v) {
    if (self->length == self->capacity) {
        self->capacity = self->capacity > 0 ? self->capacity * 2 : 256;
        self->items = grow(self->items, sizeof(madi_obj_t *) * (size_t)self->capacity);
        self->is_seen = grow(self->is_seen, sizeof(bool) * (size_t)self->capacity);
        self->queue = grow(self->queue, sizeof(int) * (size_t)self->capacity);
    }

    *(int *)ht_set(&self->numbers, v) = self->length;
    self->items[self->length] = v;
    self->is_seen[self->length] = false;
    return self->length++;
}

static void write_item_number(struct writer *self, int i) {
    write_cstr(self, "#");
    write_int(self, i);

    if (!self->is_seen[i]) {
        self->is_seen[i] = true;
        self->queue[self->queue_length++] = i;
    }
}

static bool is_plain_value(madi_obj_t *v, madi_obj_t *type) {
    return v->o.view->type == type && v != type && v->o.slots == NULL;
}

static void write_ref(struct writer *self, madi_obj_t *v) {
    madi_vm_t *vm = self->vm;
    ht_item_t *found;

    if (v == NULL) {
        write_cstr(self, "-");

    } else if (MADI_IS_INT(v)) {
        write_int(self, MADI_TO_INT(v));

    } else if (MADI_IS_CHAR(v)) {
        write_cstr(self, "l");
        write_int(self, MADI_TO_CHAR(v));

    } else if (v == vm->t_nil || v == vm->t_true || v == vm->t_false) {
        write_cstr(self, v == vm->t_nil ? "Nil" : v == vm->t_true ? "True" : "False");

    } else if (is_plain_value(v, vm->t_int) || is_plain_value(v, vm->t_float)) {
        char cstr[NUM_CSTR_SIZE];

        num_to_cstr(MADI_NUM(v)->data, cstr);
        write_cstr(self, cstr);

    } else if (is_plain_value(v, vm->t_char)) {
        write_cstr(self, "c");
        write_int(self, MADI_CHAR_DATA(v));

    } else if ((found = ht_get(&self->numbers, v)) != NULL) {
        write_item_number(self, HT_ITEM_VALUE(int, found));

    } else if ((found = ht_get(&self->known, v)) != NULL) {
        write_cstr(self, "~");
        write_name(self, HT_ITEM_VALUE(madi_obj_t *, found));

    } else if ((found = ht_get(&self->paths, v)) != NULL) {
        write_path(self, HT_ITEM_VALUE(int, found));

    } else {
        write_item_number(self, add_item(self, v));
    }
}

static void write_next(struct writer *self, madi_obj_t *v) {
    write_cstr(self, " ");
    write_ref(self, v);
}

static void write_number(struct writer *self, int64_t i) {
    write_cstr(self, " ");
    write_int(self, i);
}

// Counted from the start, but 0 and 1 mean something
static void write_moment(struct writer *self, uint64_t moment) {
    uint64_t start = self->start->moment;

    write_number(self, (int64_t)(moment <= 1 ? moment : moment <= start ? 2 : moment - start + 1));
}

// Most programs never need the ones in the library
static void add_library(struct writer *self, struct walk walk) {
    for (int i = 0; i < self->path_length; i++) {
        madi_obj_t *v = self->path[i].obj;

        if (MADI_OBJ_IS_LFUNC(v) && v != self->vm->t_lfunc) {
            struct add_codes add = {.writer = self, .place.owner = v};

            walk.data = &add;
            walk.count = walk.instr_count = 0;
            walk_func(&walk, MADI_LFUNC(v));
        }
    }
}

static void add_sources(struct writer *self, struct walk walk) {
    for (int i = 0; i < VEC_COUNT(MADI_SEQ_DATA(self->sources)); i++) {
        struct add_codes add = {.writer = self, .place.code = i};

        walk.data = &add;
        walk.count = walk.instr_count = 0;
        walk_func(&walk, MADI_LFUNC(VEC_AT_PTR(MADI_SEQ_DATA(self->sources), i)));
    }
}

// The line tells if another version of the library has something else there
static void write_place(struct writer *self, struct code *place, madi_instr_t *instr) {
    write_cstr(self, " code ");

    if (place->owner == NULL) {
        write_int(self, place->code);
        write_number(self, place->at);
        return;
    }

    write_ref(self, place->owner);

    if (!self->is_brief) {
        write_number(self, place->at);
        write_number(self, instr->line);
    }
}

static void write_instr(struct writer *self, madi_instr_t *instr) {
    if (self->instrs.data == NULL) {
        init_table(&self->instrs, sizeof(struct code));
        add_sources(self, (struct walk){.visit_instr = add_instr});
        add_library(self, (struct walk){.visit_instr = add_instr});
    }

    ht_item_t *found = ht_get(&self->instrs, instr);

    if (found != NULL)
        write_place(self, HT_ITEM_VALUE_PTR(found), instr);
    else
        refuse(self, "Cannot save an error from outside of the program", MADI_OBJ(instr));
}

static void write_code(struct writer *self, madi_lfunc_t *func) {
    void *key = get_key(func);
    ht_item_t *found = key != NULL ? ht_get(&self->codes, key) : NULL;

    if (key == NULL) {
        write_cstr(self, " empty");
        return;
    }

    if (found == NULL && !self->has_all_codes) {
        self->has_all_codes = true;
        add_library(self, (struct walk){.visit = add_code});
        found = ht_get(&self->codes, key);
    }

    if (found == NULL) {
        refuse(self, "Cannot save a function whose code is from outside of the program", MADI_OBJ(func));
        return;
    }

    write_place(self, HT_ITEM_VALUE_PTR(found), key);
}

static void write_slots(struct writer *self, madi_obj_t *v) {
    madi_slots_t *slots = v->o.slots;

    // An object that's used again can have empty ones
    if (slots == NULL || (slots->layout->count == 0 && slots->refc == 1 && !slots->is_frozen))
        return;

    if (slots->refc > 1) {
        ht_item_t *found = ht_get(&self->slots, slots);

        if (found != NULL && HT_ITEM_VALUE(madi_obj_t *, found) != v) {
            write_cstr(self, " shares");
            write_next(self, HT_ITEM_VALUE(madi_obj_t *, found));
            return;
        }

        if (found == NULL)
            *(madi_obj_t **)ht_set(&self->slots, slots) = v;
    }

    if (slots->is_frozen)
        write_cstr(self, " frozen_slots");

    write_cstr(self, " {");
    MADI_SLOTS_EACH(slots, name, slot, {
        if (MADI_SLOT_GET_TYPE(slot) == MADI_SLOT_TYPE_CFIELD) {
            refuse(self, "Cannot save", v);
            return;
        }

        write_cstr(self, " ");
        write_name(self, name);

        if (slot->type_and_option != 0) {
            write_cstr(self, "/");
            write_int(self, slot->type_and_option);
        }

        if (slot->check != self->vm->t_obj) {
            write_cstr(self, ":");
            write_ref(self, slot->check);
        }

        write_cstr(self, "=");

        // A link only has what was read last
        write_ref(self, MADI_SLOT_GET_TYPE(slot) == MADI_SLOT_TYPE_LINK ? self->vm->t_nil : slot->value.obj);
    });
    write_cstr(self, " }");
}

static void write_function(struct writer *self, madi_obj_t *v) {
    struct madi_common_func *cf = &MADI_FUNC(v)->cf;

    write_number(self, cf->opts & ~KNOWN_LATER);
    write_number(self, cf->min_argc);
    write_number(self, cf->max_argc);
    write_next(self, cf->result);
    write_next(self, cf->bound);
    write_next(self, MADI_OBJ(cf->origin));
    write_next(self, MADI_OBJ(cf->rest));

    // The code has this one, so whether it's frozen depends on what others did with it
    if (cf->doc != NULL) {
        write_cstr(self, " ");
        write_text(self, MADI_SEQ_DATA(cf->doc));
    } else {
        write_cstr(self, " -");
    }
}

static void write_list(struct writer *self, vec_t *items) {
    write_cstr(self, " [");

    if (items != NULL)
        VEC_EACH_PTR(items, i, one, write_next(self, one));

    write_cstr(self, " ]");
}

// Another type than what's usual for something like that
static void write_other_type(struct writer *self, madi_obj_t *v, madi_obj_t *usual) {
    if (v->o.view->type != usual) {
        write_cstr(self, " <");
        write_ref(self, v->o.view->type);
    }
}

// Only says what the type leads to, since it can't be made again without its code
static void write_type(struct writer *self, madi_obj_t *v) {
    write_cstr(self, " type");

    if (MADI_OBJ_HAS_PARENTS(v))
        write_list(self, MADI_OBJ_PARENTS(v));
    else
        write_next(self, v->o.view->parent);

    if (!MADI_OBJ_IS_DECLARED(v))
        return;

    struct madi_shape *shape = MADI_RECORD(v)->shape;

    write_next(self, MADI_OBJ(shape->block->scope));

    for (int i = 0; i < shape->field_count; i++)
        write_next(self, shape->fields[i].check);

    for (int i = 0; i < shape->rule_count; i++)
        write_next(self, MADI_OBJ(shape->rules[i].func));

    write_cstr(self, shape->is_closed ? " closed" : "");
}

// Everything that's in an object, after its number
static void write_item(struct writer *self, madi_obj_t *v, bool is_new) {
    madi_vm_t *vm = self->vm;

    // A type can't be made again without its code
    if (MADI_OBJ_OWNS_VIEW(v)) {
        if (is_new)
            refuse(self, "Cannot save a type that was made after the start:", v);

        write_type(self, v);

    } else if (MADI_OBJ_IS_SCOPE(v)) {
        madi_scope_t *scope = MADI_SCOPE(v);

        madi_scope_bind(scope);

        if (scope->has_started || scope->ending != NULL)
            refuse(self, "Cannot save while something waits", v);

        write_cstr(self, " scope");

        if (is_new && scope->module != NULL)
            refuse(self, "Cannot save a module that was loaded after the start", v);

        write_number(self, scope->type);
        write_next(self, MADI_OBJ(scope->parent));
        write_next(self, MADI_OBJ(scope->world));
        write_next(self, scope->self);

        // Only matters while it runs, and depends on how often it did. For a block it's where it was called, which
        // could be in the library
        if (scope->type == MADI_SCOPE_TYPE_DO)
            write_next(self, scope->self);

        else
            write_next(self,
                       scope->receiver != NULL && MADI_OBJ_IS_SCOPE(scope->receiver) ? MADI_OBJ(scope)
                                                                                     : scope->receiver);

        write_next(self, scope->func);
        write_next(self, scope->result);
        write_number(self, scope->origin);
        write_next(self, scope->scope != scope ? MADI_OBJ(scope->scope) : NULL);
        write_next(self, MADI_OBJ(scope->given));

        // Such as the one that the code had before a change
        if (is_new && scope->world == scope) {
            write_cstr(self, " world");
            write_number(self,
                         scope->is_loose | scope->has_loose_types << 1 | scope->has_loose_logic << 2 |
                             scope->is_file << 3 | scope->has_loose_marks << 4 | scope->has_loose_text << 5 |
                             scope->has_loose_methods << 6 | scope->has_loose_chars << 7 |
                             scope->has_loose_functions << 8);
        }

        if (is_new && scope->limit != 0) {
            self->has_limits = true;
            write_cstr(self, " limited");
            write_moment(self, scope->limit);
            write_moment(self, scope->promise);
            write_number(self, scope->reason);
        }

    } else if (MADI_OBJ_IS_INSTR(v)) {
        write_cstr(self, " instruction");
        write_instr(self, MADI_INSTR(v));

    } else if (MADI_OBJ_IS_GFUNC(v)) {
        write_cstr(self, " cases");
        write_function(self, v);
        write_list(self, MADI_GFUNC(v)->funcs);

    } else if (MADI_OBJ_IS_CFUNC(v)) {
        madi_task_t *task = madi_task_of(v);
        write_cstr(self, task != NULL ? " done" : " builtin");

        if (task != NULL) {
            if (task->state != MADI_TASK_DONE)
                refuse(self, "Cannot save while something waits", v);

            write_next(self, task->value);

        } else {
            if (is_new && MADI_FUNC(v)->cf.origin == NULL)
                refuse(self, "Cannot save", v);

            write_function(self, v);
        }

    } else if (MADI_OBJ_IS_LFUNC(v)) {
        write_cstr(self, " function");
        write_code(self, MADI_LFUNC(v));
        write_next(self, MADI_OBJ(MADI_LFUNC(v)->scope));
        write_function(self, v);
        write_list(self, MADI_FUNC(v)->cf.sigs);

    } else if (madi_obj_has_data_of(v, vm->t_sig)) {
        write_cstr(self, " argument");
        write_next(self, MADI_OBJ(MADI_SIG(v)->name));
        write_next(self, MADI_SIG(v)->check);
        write_next(self, MADI_OBJ(MADI_SIG(v)->parts));
        write_next(self, MADI_OBJ(MADI_SIG(v)->rest));
        write_number(self, MADI_SIG(v)->is_self | MADI_SIG(v)->is_typed << 1);

    } else if (MADI_OBJ_IS_RECORD(v)) {
        write_cstr(self, MADI_OBJ_IS_LENS(v) ? " view" : " record");
        write_next(self, v->o.view->type);
        write_next(self, MADI_RECORD(v)->more);

    } else if (MADI_OBJ_IS_LIMIT(v)) {
        madi_limit_t *limit = MADI_LIMIT(v);

        write_cstr(self, " limit");
        write_next(self, limit->base);
        write_next(self, MADI_OBJ(limit->values));
        write_next(self, limit->holder);
        write_next(self, limit->item);
        write_next(self, limit->key);
        write_next(self, limit->low);
        write_next(self, limit->high);
        write_next(self, MADI_OBJ(limit->phrase));
        write_next(self, MADI_OBJ(limit->condition));

    } else if (madi_obj_has_data_of(v, vm->t_list)) {
        write_cstr(self, " list");
        write_other_type(self, v, vm->t_list);
        write_next(self, MADI_OBJ(madi_list_get_hold(v)));
        VEC_EACH_PTR(MADI_SEQ_RAW_DATA(v), i, one, write_next(self, one));

    } else if (madi_obj_has_data_of(v, vm->t_seq) && MADI_SEQ_RAW_DATA(v)->buf->item_size == sizeof(uint8_t)) {
        write_cstr(self, " text");
        write_other_type(self, v, vm->t_str);
        write_cstr(self, " ");
        write_text(self, MADI_SEQ_RAW_DATA(v));

    } else if (madi_obj_has_data_of(v, vm->t_map)) {
        write_cstr(self, " map");
        write_other_type(self, v, vm->t_map);
        write_next(self, MADI_OBJ(MADI_MAP(v)->hold));

        // The numbers of what was removed don't matter
        VEC_EACH_PTR(MADI_SEQ_DATA(madi_map_keys(MADI_MAP(v))), i, key, {
            write_next(self, key);
            write_next(self, madi_map_get(MADI_MAP(v), key));
        });

    } else if (madi_obj_has_data_of(v, vm->t_open)) {
        write_cstr(self, " open");
        write_next(self, MADI_OPEN(v)->type);
        write_next(self, MADI_OPEN(v)->outer);

    } else if (madi_obj_has_data_of(v, vm->t_hold)) {
        write_cstr(self, " holds");
        write_next(self, MADI_HOLD(v)->item);
        write_next(self, MADI_HOLD(v)->key);
        write_next(self, MADI_OBJ(MADI_HOLD(v)->name));
        write_next(self, MADI_HOLD(v)->owner);
        write_next(self, MADI_OBJ(MADI_HOLD(v)->next));
        write_next(self, MADI_OBJ(MADI_HOLD(v)->inside));
        write_number(self, MADI_HOLD(v)->is_inside);

    } else if (madi_obj_has_data_of(v, vm->t_charset)) {
        write_cstr(self, " characters");
        write_other_type(self, v, vm->t_charset);
        write_cstr(self, " ");
        write_text(self, MADI_SEQ_DATA(madi_charset_to_str(v)));

    } else if (madi_obj_has_data_of(v, vm->t_mirror)) {
        write_cstr(self, " mirror");
        write_next(self, MADI_OBJ(MADI_MIRROR(v)->frame));
        write_next(self, MADI_OBJ(MADI_MIRROR(v)->world));

    } else if (madi_obj_has_data_of(v, vm->t_num)) {
        char cstr[NUM_CSTR_SIZE];

        num_to_cstr(MADI_NUM(v)->data, cstr);
        write_cstr(self, " number");
        write_other_type(self, v, vm->t_num);
        write_cstr(self, " ");
        write_cstr(self, cstr);

    } else if (madi_obj_has_data_of(v, vm->t_char)) {
        write_cstr(self, " character");
        write_other_type(self, v, vm->t_char);
        write_number(self, MADI_CHAR_DATA(v));

    } else if (MADI_OBJ_IS_TASK(v)) {
        write_cstr(self, " task");
        refuse(self, "Cannot save while something waits", v);

    } else if (v->o.view->size == sizeof(madi_obj_t)) {
        write_cstr(self, " object");
        write_other_type(self, v, vm->t_obj);

    } else {
        refuse(self, "Cannot save", v);
    }

    write_slots(self, v);

    // Arguments are part of the code too
    if (v->o.mark.is_frozen && !madi_obj_has_data_of(v, vm->t_sig))
        write_cstr(self, " frozen");

    if (v->o.mark.id != 0) {
        write_cstr(self, " id");
        write_number(self, v->o.mark.id);
    }

    if (is_new && self->has_limits) {
        write_cstr(self, " made");
        write_moment(self, v->o.made);
    }
}

static int get_kind_length(vec_t *text) {
    int i = 1;

    while (i < VEC_COUNT(text) && text->first[i] != ' ')
        i++;

    return i;
}

static uint64_t hash_text(vec_t *text, int from, int to) {
    uint64_t hash = 14695981039346656037u;

    for (int i = from; i < to; i++)
        hash = (hash ^ (uint8_t)text->first[i]) * 1099511628211u;

    return hash;
}

static void add_known(struct writer *self, madi_list_t *known) {
    VEC_EACH_PTR(MADI_SEQ_DATA(known), i, pair, {
        vec_t *data = MADI_SEQ_DATA(pair);
        madi_obj_t *v = VEC_AT_PTR(data, 1);

        if (ht_get(&self->numbers, v) == NULL && ht_get(&self->known, v) == NULL)
            *(madi_obj_t **)ht_set(&self->known, v) = VEC_AT_PTR(data, 0);

        if (v->o.slots != NULL && v->o.slots->refc > 1 && ht_get(&self->slots, v->o.slots) == NULL)
            *(madi_obj_t **)ht_set(&self->slots, v->o.slots) = v;
    });
}

static void init_writer(struct writer *self,
                        madi_vm_t *vm,
                        struct madi_start *start,
                        madi_list_t *known,
                        madi_list_t *codes,
                        madi_list_t *libraries) {
    *self = (struct writer){.vm = vm, .start = start, .text = vec_str_alloc()};
    init_table(&self->numbers, sizeof(int));
    init_table(&self->known, sizeof(madi_obj_t *));
    init_table(&self->paths, sizeof(int));
    init_table(&self->codes, sizeof(struct code));
    init_table(&self->slots, sizeof(madi_obj_t *));

    if (start != NULL) {
        for (int i = 0; i < start->length; i++)
            add_item(self, start->items[i]);
    }

    add_known(self, known);
    find_library(self, libraries);

    self->sources = codes;
    add_sources(self, (struct walk){.visit = add_code});
}

static void free_writer(struct writer *self) {
    ht_fin(&self->numbers);
    ht_fin(&self->known);
    ht_fin(&self->paths);
    ht_fin(&self->codes);
    ht_fin(&self->slots);

    if (self->instrs.data != NULL)
        ht_fin(&self->instrs);

    free(self->items);
    free(self->is_seen);
    free(self->queue);
    free(self->path);
    vec_free(self->text);
}

static void check_problem(struct writer *self) {
    if (self->problem == NULL)
        return;

    madi_vm_t *vm = self->vm;
    const char *problem = self->problem;
    madi_obj_t *about = self->about;

    free_writer(self);
    madi_vm_raise_cstr(vm,
                       strcmp(problem, "Cannot save") == 0 || strchr(problem, ':') != NULL ? "%s %s" : "%s",
                       madi_str_new_from_cstr(vm, problem),
                       madi_check_describe(about));
}

// ext map - funcs
static madi_list_t *check_codes(madi_obj_t *codes) {
    VEC_EACH_PTR(MADI_SEQ_DATA(codes), i, code, {
        if (MADI_IS_DIRECT(code) || !MADI_OBJ_IS_LFUNC(MADI_OBJ(code)))
            madi_vm_raise_cstr(MADI_VM_OF(codes), "Only a function written in Madi has code");
    });
    return MADI_LIST(codes);
}

static struct madi_start *get_start(madi_obj_t *v) {
    if (!MADI_OBJ_IS_TYPE(v, MADI_VM_OF(v)->t_start))
        madi_vm_raise_cstr(MADI_VM_OF(v), "This needs what remember start gave");

    return START(v);
}

// Remembers what the roots lead to, which a program has after it started. With what another one gave, it's only about
// what isn't part of that yet: remember start(before, roots, known, codes, libraries)
static void remember_start_vm(madi_obj_t *self, madi_scope_t *local) {
    struct madi_start *before = MADI_ARG(0) != MADI_NIL ? get_start(MADI_ARG(0)) : NULL;
    struct madi_start *result = START(madi_obj_alloc(MADI_VM->t_start));
    struct writer w;

    madi_obj_add_ref(MADI_OBJ(local), MADI_OBJ(result));
    init_table(&result->numbers, sizeof(int));
    init_writer(&w, MADI_VM, before, MADI_LIST(MADI_ARG(2)), check_codes(MADI_ARG(3)), MADI_LIST(MADI_ARG(4)));

    int first = w.length;

    for (int i = 0; i < first; i++)
        w.is_seen[i] = true;

    // Which numbers they get depends on this order
    VEC_EACH_PTR(MADI_SEQ_DATA(MADI_ARG(1)), i, root, write_ref(&w, root));

    size_t capacity = 0;

    for (int at = 0; at < w.queue_length; at++) {
        int i = w.queue[at];

        if (i >= (int)capacity) {
            capacity = (size_t)w.capacity;
            result->hashes = grow(result->hashes, sizeof(uint64_t) * capacity);
            result->views = grow(result->views, sizeof(madi_view_t *) * capacity);
        }

        vec_clear(w.text);
        write_item(&w, w.items[i], false);
        result->views[i] = w.items[i]->o.view;
        result->hashes[i] = hash_text(w.text, 0, VEC_COUNT(w.text));
        result->shape = (result->shape ^ hash_text(w.text, 0, get_kind_length(w.text))) * 1099511628211u;

        vec_clear(w.text);
        w.is_brief = true;
        write_item(&w, w.items[i], false);
        w.is_brief = false;
        result->contents = (result->contents ^ hash_text(w.text, 0, VEC_COUNT(w.text))) * 1099511628211u;
    }

    if (first > 0) {
        if (capacity == 0) {
            result->hashes = grow(NULL, sizeof(uint64_t) * (size_t)first);
            result->views = grow(NULL, sizeof(madi_view_t *) * (size_t)first);
        }

        // What's known about those is from when they were new
        result->shape ^= before->shape;
        result->contents ^= before->contents;
        memcpy(result->hashes, before->hashes, sizeof(uint64_t) * (size_t)first);
        memcpy(result->views, before->views, sizeof(madi_view_t *) * (size_t)first);
    }

    result->moment = ++MADI_VM->moment;
    result->items = w.items;
    result->length = w.length;
    w.items = NULL;

    for (int i = 0; i < result->length; i++)
        *(int *)ht_set(&result->numbers, result->items[i]) = i;

    // Something that can't be saved only matters if it's still there later
    free_writer(&w);
    MADI_RETURN(result);
}

// A text for what was there at the start, which is the same if the same code starts again. The first one is only about
// what kinds of things there were
static void check_start_vm(madi_obj_t *self, madi_scope_t *local) {
    struct madi_start *start = get_start(MADI_ARG(0));
    char cstr[64];

    snprintf(cstr, sizeof(cstr), "%d-%016llx", start->length, (unsigned long long)start->shape);

    madi_list_t *result = madi_list_new(MADI_VM);

    vec_ptr_push(MADI_SEQ_DATA(result), madi_str_new_from_cstr(MADI_VM, cstr));
    snprintf(cstr, sizeof(cstr), "%016llx", (unsigned long long)start->contents);
    vec_ptr_push(MADI_SEQ_DATA(result), madi_str_new_from_cstr(MADI_VM, cstr));
    MADI_RETURN(result);
}

static void write_state(struct writer *self, madi_list_t *roots, bool has_all) {
    struct madi_start *start = self->start;

    write_cstr(self, "roots");
    VEC_EACH_PTR(MADI_SEQ_DATA(roots), i, root, write_next(self, root));
    write_cstr(self, "\n");

    for (int at = 0; at < self->queue_length && self->problem == NULL; at++) {
        int i = self->queue[at], from = VEC_COUNT(self->text);
        madi_obj_t *v = self->items[i];

        write_cstr(self, "#");
        write_int(self, i);

        int after = VEC_COUNT(self->text);

        write_item(self, v, i >= start->length);

        if (i < start->length) {
            if (v->o.view != start->views[i] && MADI_OBJ_OWNS_VIEW(v))
                refuse(self, "Cannot save a type that changed after the start:", v);

            // Still like it was at the start
            if (!has_all && hash_text(self->text, after, VEC_COUNT(self->text)) == start->hashes[i]) {
                vec_limit(self->text, from);
                continue;
            }
        }

        write_cstr(self, "\n");
    }
}

// To tell if someone changed a text. That could make objects that can't be
static void check_text_vm_str(madi_obj_t *self, madi_scope_t *local) {
    vec_t *text = MADI_SEQ_DATA(MADI_ARG(0));
    char cstr[32];

    snprintf(cstr, sizeof(cstr), "%016llx", (unsigned long long)hash_text(text, 0, VEC_COUNT(text)));
    MADI_RETURN(madi_str_new_from_cstr(MADI_VM, cstr));
}

// Gives the roots and everything that they lead to as text: save state(start, roots, known, codes, libraries, all).
// With all, that's also what's still like it was at the start
static void save_state_vm(madi_obj_t *self, madi_scope_t *local) {
    struct madi_start *start = get_start(MADI_ARG(0));
    struct writer w;

    init_writer(&w, MADI_VM, start, MADI_LIST(MADI_ARG(2)), check_codes(MADI_ARG(3)), MADI_LIST(MADI_ARG(4)));

    bool has_all = MADI_ARG(5) == MADI_TRUE;

    write_state(&w, MADI_LIST(MADI_ARG(1)), has_all);

    // The ones before it need to say when they were made too
    if (w.has_limits && w.problem == NULL) {
        free_writer(&w);
        init_writer(&w, MADI_VM, start, MADI_LIST(MADI_ARG(2)), check_codes(MADI_ARG(3)), MADI_LIST(MADI_ARG(4)));
        w.has_limits = true;
        write_state(&w, MADI_LIST(MADI_ARG(1)), has_all);
    }

    check_problem(&w);

    madi_str_t *result = madi_str_new_from_darray(MADI_VM, w.text);

    free_writer(&w);
    MADI_RETURN(result);
}

// Reading
struct line {
    int number;
    const char *at; // What comes after the number
};

struct reader {
    madi_vm_t *vm;
    madi_obj_t **items;
    int length, count;    // How many there are, and how many of those are from the start
    uint64_t start, last; // Moments
    struct line *lines;
    int line_count;
    const char *at, *end;
    madi_list_t *known, *codes, *libraries;
    vec_t *funcs;      // For each code, all functions in it
    madi_obj_t *owner; // The function of the library that these are from
    vec_t *owner_funcs;
    vec_t *shares; // Pairs of an object and the one that it has the slots of
    const char *problem;
    madi_str_t *missing; // From the library
};

static void fail(struct reader *self, const char *problem) {
    if (self->problem == NULL)
        self->problem = problem;
}

static const char *DAMAGED = "Cannot read the saved state, since it was changed or is from another version of Madi";

static bool skip(struct reader *self, const char *s) {
    size_t length = strlen(s);

    if ((size_t)(self->end - self->at) < length || strncmp(self->at, s, length) != 0)
        return false;

    self->at += length;
    return true;
}

static bool is_name_char(char c) {
    return c == '_' || c == '?' || c == '!' || (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') ||
           (c >= 'A' && c <= 'Z');
}

// After a space or at the end, so that one word isn't the start of another
static bool skip_word(struct reader *self, const char *s) {
    const char *from = self->at;

    if (skip(self, " ") && skip(self, s) && (self->at == self->end || *self->at == ' ' || *self->at == '\n'))
        return true;

    self->at = from;
    return false;
}

static int64_t read_int(struct reader *self) {
    skip(self, " ");

    char *end;
    long long i = strtoll(self->at, &end, 10);

    if (end == self->at)
        fail(self, DAMAGED);

    self->at = end;
    return i;
}

static madi_str_t *read_text(struct reader *self) {
    vec_t *text = vec_str_alloc();

    if (self->at < self->end && *self->at == '\'') {
        for (self->at++; self->at < self->end && *self->at != '\''; self->at++) {
            char c = *self->at;

            if (c == '\\' && self->at + 1 < self->end) {
                c = *++self->at;
                c = c == 'n' ? '\n' : c == 'r' ? '\r' : c;
            }

            vec_str_push(text, (uint8_t)c);
        }

        if (!skip(self, "'"))
            fail(self, DAMAGED);

    } else {
        for (; self->at < self->end && is_name_char(*self->at); self->at++)
            vec_str_push(text, (uint8_t)*self->at);
    }

    return madi_str_new_from_read(self->vm, text);
}

static madi_obj_t *find_named(struct reader *self, madi_list_t *pairs, madi_str_t *name) {
    VEC_EACH_PTR(MADI_SEQ_DATA(pairs), i, pair, {
        vec_t *data = MADI_SEQ_DATA(pair);

        if (VEC_EQ(MADI_SEQ_DATA(VEC_AT_PTR(data, 0)), MADI_SEQ_DATA(name)))
            return VEC_AT_PTR(data, 1);
    });
    fail(self, DAMAGED);
    return self->vm->t_nil;
}

// Returns NULL if there's nothing
static madi_obj_t *read_step(struct reader *self, madi_obj_t *from) {
    if (skip(self, ".")) {
        struct madi_slot *slot = madi_obj_get_slot(from, MADI_OBJ(read_text(self)));
        return slot != NULL ? madi_obj_get_value_from_slot(from, slot) : NULL;
    }

    if (skip(self, "^home"))
        return MADI_OBJ_IS_LFUNC(from) ? MADI_OBJ(MADI_LFUNC(from)->scope) : NULL;

    if (skip(self, "^parent"))
        return MADI_OBJ_IS_SCOPE(from) ? MADI_OBJ(MADI_SCOPE(from)->parent) : NULL;

    if (skip(self, "^item"))
        return MADI_OBJ_IS_LIMIT(from) ? MADI_LIMIT(from)->item : NULL;

    if (skip(self, "^base"))
        return MADI_OBJ_IS_LIMIT(from) ? MADI_LIMIT(from)->base : NULL;

    bool is_field = skip(self, "^field[");

    if (!is_field && !skip(self, "["))
        return NULL;

    int64_t at = read_int(self);

    if (!skip(self, "]") || at < 0)
        return NULL;

    if (is_field) {
        if (!MADI_OBJ_IS_DECLARED(from) || at >= MADI_RECORD(from)->shape->field_count)
            return NULL;

        // Only looked up once the type is used
        madi_record_close(from);
        return MADI_RECORD(from)->shape->fields[at].check;
    }

    vec_t *items = MADI_OBJ_IS_GFUNC(from)                        ? MADI_GFUNC(from)->funcs
                   : madi_obj_has_data_of(from, self->vm->t_list) ? MADI_SEQ_DATA(from)
                                                                  : NULL;

    return items != NULL && at < VEC_COUNT(items) ? VEC_AT_PTR(items, at) : NULL;
}

static madi_obj_t *read_ref(struct reader *self) {
    madi_vm_t *vm = self->vm;

    skip(self, " ");

    if (self->at >= self->end) {
        fail(self, DAMAGED);
        return vm->t_nil;
    }

    if (skip(self, "Nil"))
        return vm->t_nil;

    if (skip(self, "True"))
        return vm->t_true;

    if (skip(self, "False"))
        return vm->t_false;

    if (skip(self, "#")) {
        int64_t i = read_int(self);

        if (i >= 0 && i < self->length && self->items[i] != NULL)
            return self->items[i];

        fail(self, DAMAGED);
        return vm->t_nil;
    }

    if (skip(self, "~"))
        return find_named(self, self->known, read_text(self));

    if (skip(self, "@")) {
        const char *from = self->at;
        madi_obj_t *v = find_named(self, self->libraries, read_text(self));

        while (v != NULL && self->at < self->end && (*self->at == '.' || *self->at == '^' || *self->at == '['))
            v = read_step(self, v);

        if (v == NULL) {
            if (self->problem == NULL)
                self->missing = madi_str_new_from_data(vm, from, (int)(self->at - from));

            fail(self, "Cannot read the saved state, since the library of Madi has no %s here");
        }

        return v != NULL ? v : vm->t_nil;
    }

    if (*self->at == 'l') {
        self->at++;
        return madi_str_new_from_char(vm, (uint32_t)read_int(self));
    }

    if (*self->at == 'c') {
        self->at++;
        return MADI_OBJ(madi_char_new(vm, (uint32_t)read_int(self)));
    }

    if (*self->at == '-' && (self->at + 1 == self->end || strchr(" =\n", self->at[1]) != NULL)) {
        self->at++;
        return NULL;
    }

    char *end;
    double d = strtod(self->at, &end);

    if (end == self->at) {
        fail(self, DAMAGED);
        return vm->t_nil;
    }

    const char *from = self->at;
    bool is_int = true;

    for (const char *i = from; i < end; i++)
        is_int = is_int && (*i == '-' || (*i >= '0' && *i <= '9'));

    self->at = end;
    return MADI_OBJ(is_int ? madi_num_new_from_int(vm, strtoll(from, NULL, 10)) : madi_num_new_from_double(vm, d));
}

static madi_obj_t *read_other_type(struct reader *self, madi_obj_t *usual) {
    return skip(self, " <") ? read_ref(self) : usual;
}

static void add_func(void *data, madi_lfunc_t *func, int at) {
    (void)at;
    vec_ptr_push(data, func);
}

static vec_t *list_funcs(madi_lfunc_t *func) {
    vec_t *funcs = vec_ptr_alloc();
    struct walk walk = {.visit = add_func, .data = funcs};

    walk_func(&walk, func);
    return funcs;
}

struct find_instr {
    int64_t at;
    madi_instr_t *found;
};

static void find_instr(void *data, madi_instr_t *instr, int at) {
    struct find_instr *find = data;

    if (at == find->at)
        find->found = instr;
}

static const char *OTHER_LIBRARY = "Cannot read the saved state, since the library of Madi is different here";

// Where an error is from
static madi_obj_t *read_instr(struct reader *self) {
    madi_obj_t *code = NULL;

    if (!skip(self, " code ")) {
        fail(self, DAMAGED);
        return self->vm->t_nil;
    }

    bool is_library = *self->at == '@';

    if (is_library) {
        code = read_ref(self);

    } else {
        int64_t i = read_int(self);

        if (i >= 0 && i < VEC_COUNT(MADI_SEQ_DATA(self->codes)))
            code = VEC_AT_PTR(MADI_SEQ_DATA(self->codes), i);
    }

    struct find_instr find = {.at = read_int(self)};
    struct walk walk = {.visit_instr = find_instr, .data = &find};

    if (code != NULL && MADI_OBJ_IS_LFUNC(code))
        walk_func(&walk, MADI_LFUNC(code));

    if (is_library && (find.found == NULL || find.found->line != read_int(self)))
        fail(self, OTHER_LIBRARY);

    if (find.found != NULL)
        return MADI_OBJ(find.found);

    fail(self, DAMAGED);
    return self->vm->t_nil;
}

static madi_obj_t *read_code(struct reader *self) {
    madi_vm_t *vm = self->vm;

    if (skip(self, " empty"))
        return MADI_OBJ(madi_lfunc_new(vm, NULL, NULL));

    if (!skip(self, " code "))
        fail(self, DAMAGED);

    vec_t *funcs = NULL;
    bool is_library = *self->at == '@';

    if (is_library) {
        madi_obj_t *owner = read_ref(self);

        if (owner != self->owner && MADI_OBJ_IS_LFUNC(owner)) {
            if (self->owner_funcs != NULL)
                vec_free(self->owner_funcs);

            self->owner_funcs = list_funcs(MADI_LFUNC(owner));
            self->owner = owner;
        }

        funcs = self->owner_funcs;

    } else {
        int64_t code = read_int(self);

        if (code >= 0 && code < VEC_COUNT(self->funcs))
            funcs = VEC_AT_PTR(self->funcs, code);
    }

    int64_t at = read_int(self);

    madi_obj_t *func = funcs != NULL && at >= 0 && at < VEC_COUNT(funcs) ? VEC_AT_PTR(funcs, at) : NULL;

    if (is_library) {
        madi_instr_t *key = func != NULL ? get_key(MADI_LFUNC(func)) : NULL;

        if (key == NULL || key->line != read_int(self))
            fail(self, OTHER_LIBRARY);
    }

    if (func != NULL)
        return madi_obj_clone(func);

    fail(self, DAMAGED);
    return MADI_OBJ(madi_lfunc_new(vm, NULL, NULL));
}

// Makes an object without anything in it, since others can lead to it before all of those are there
static madi_obj_t *make_item(struct reader *self) {
    madi_vm_t *vm = self->vm;

    if (skip_word(self, "scope"))
        return madi_obj_alloc(MADI_OBJ(vm->t_scope));

    if (skip_word(self, "cases"))
        return MADI_OBJ(madi_gfunc_new(vm));

    if (skip_word(self, "done"))
        return madi_task_to_func(vm, madi_task_new_done(vm, vm->t_nil));

    if (skip_word(self, "builtin")) {
        for (int i = 0; i < 3; i++)
            read_int(self);

        read_ref(self);
        skip(self, " ");

        // What it's bound to may not be there yet
        while (self->at < self->end && *self->at != ' ')
            self->at++;

        madi_obj_t *origin = read_ref(self);

        if (origin == NULL || !MADI_OBJ_IS_CFUNC(origin)) {
            fail(self, DAMAGED);
            return vm->t_nil;
        }

        return madi_obj_clone(origin);
    }

    if (skip_word(self, "function"))
        return read_code(self);

    if (skip_word(self, "instruction"))
        return read_instr(self);

    if (skip_word(self, "argument"))
        return MADI_OBJ(madi_sig_new(vm, NULL, NULL));

    if (skip_word(self, "record") || skip_word(self, "view")) {
        madi_obj_t *type = read_ref(self);

        if (type == NULL || !MADI_OBJ_IS_DECLARED(type)) {
            fail(self, DAMAGED);
            return vm->t_nil;
        }

        return madi_obj_alloc(type);
    }

    static const struct {
        const char *word;
        size_t type;
    } kinds[] = {
        {"limit", offsetof(madi_vm_t, t_limit)},
        {"list", offsetof(madi_vm_t, t_list)},
        {"text", offsetof(madi_vm_t, t_str)},
        {"map", offsetof(madi_vm_t, t_map)},
        {"holds", offsetof(madi_vm_t, t_hold)},
        {"open", offsetof(madi_vm_t, t_open)},
        {"characters", offsetof(madi_vm_t, t_charset)},
        {"mirror", offsetof(madi_vm_t, t_mirror)},
        {"number", offsetof(madi_vm_t, t_num)},
        {"character", offsetof(madi_vm_t, t_char)},
        {"object", offsetof(madi_vm_t, t_obj)},
    };

    for (size_t i = 0; i < sizeof(kinds) / sizeof(*kinds); i++) {
        if (skip_word(self, kinds[i].word)) {
            madi_obj_t *type = read_other_type(self, *(madi_obj_t **)((char *)vm + kinds[i].type));

            if (type != NULL)
                return madi_obj_alloc(type);
        }
    }

    fail(self, DAMAGED);
    return vm->t_nil;
}

static void clear_slots(madi_obj_t *v) {
    if (v->o.slots != NULL) {
        v->o.slots->is_frozen = false;
        madi_slots_clear(v->o.slots, MADI_VM_OF(v));
    }
}

static void read_slots(struct reader *self, madi_obj_t *v) {
    madi_vm_t *vm = self->vm;

    if (skip_word(self, "shares")) {
        vec_ptr_push(self->shares, v);
        vec_ptr_push(self->shares, read_ref(self));
        return;
    }

    bool is_frozen = skip_word(self, "frozen_slots");

    clear_slots(v);

    if (!skip_word(self, "{"))
        return;

    if (v->o.slots == NULL)
        v->o.slots = madi_slots_alloc(vm);

    while (self->problem == NULL && !skip_word(self, "}")) {
        skip(self, " ");

        madi_obj_t *name = MADI_OBJ(madi_str_share_name(read_text(self)));
        int options = skip(self, "/") ? (int)read_int(self) : 0;
        madi_obj_t *check = skip(self, ":") ? read_ref(self) : vm->t_obj;

        if (!skip(self, "="))
            fail(self, DAMAGED);

        madi_obj_t *value = read_ref(self);

        madi_obj_freeze(name);
        name->o.mark.isref = true;

        if (value != NULL)
            value->o.mark.isref = true;

        *madi_slots_set(v->o.slots, vm, name) =
            (struct madi_slot){.type_and_option = options, .check = check, .value.obj = value};

        // Same as when they're defined
        if (MADI_OBJ_IS_SCOPE(v))
            vm->shadows |= madi_vm_name_bit(name);

        if (vec_str_cmp_cstr(MADI_SEQ_DATA(name), "_on_assign") == 0 ||
            vec_str_cmp_cstr(MADI_SEQ_DATA(name), "_on_define") == 0)
            vm->has_hooks = true;
    }

    v->o.slots->is_frozen = is_frozen;
}

static void read_function(struct reader *self, madi_obj_t *v) {
    struct madi_common_func *cf = &MADI_FUNC(v)->cf;

    cf->opts = (uint8_t)((cf->opts & KNOWN_LATER) | read_int(self));
    cf->min_argc = (int)read_int(self);
    cf->max_argc = (int)read_int(self);
    cf->result = read_ref(self);
    cf->bound = read_ref(self);
    cf->origin = MADI_FUNC(read_ref(self));
    cf->rest = MADI_SIG(read_ref(self));

    if (skip_word(self, "-"))
        cf->doc = NULL;

    else {
        skip(self, " ");
        cf->doc = read_text(self);
        cf->doc->o.mark.isref = true;
    }
}

static vec_t *read_list(struct reader *self) {
    vec_t *items = vec_ptr_alloc();

    if (!skip_word(self, "["))
        fail(self, DAMAGED);

    while (self->problem == NULL && !skip_word(self, "]"))
        vec_ptr_push(items, read_ref(self));

    return items;
}

static bool is_at_value(struct reader *self) {
    return self->at + 1 < self->end && *self->at == ' ' && self->at[1] != '{' && strncmp(self->at, " frozen", 7) != 0 &&
           strncmp(self->at, " id ", 4) != 0 && strncmp(self->at, " shares ", 8) != 0 &&
           strncmp(self->at, " made ", 6) != 0;
}

static void read_type(struct reader *self, madi_obj_t *v) {
    // The code has made all of this again
    while (self->problem == NULL) {
        if (skip_word(self, "[") || skip_word(self, "]"))
            continue;

        if (strncmp(self->at, " closed", 7) == 0 || strncmp(self->at, " ready", 6) == 0 || !is_at_value(self))
            break;

        read_ref(self);
    }

    if (skip_word(self, "closed") && self->problem == NULL)
        madi_record_close(v);
}

static uint64_t read_moment(struct reader *self) {
    int64_t moment = read_int(self);

    if (moment <= 1)
        return moment == 1;

    uint64_t result = self->start + (uint64_t)moment - 1;

    if (result > self->last)
        self->last = result;

    return result;
}

static void read_scope(struct reader *self, madi_obj_t *v, bool is_new) {
    madi_scope_t from = {.type = (int)read_int(self)};
    madi_scope_t *scope = MADI_SCOPE(v);

    from.parent = MADI_SCOPE(read_ref(self));
    from.world = MADI_SCOPE(read_ref(self));
    from.self = read_ref(self);
    from.receiver = read_ref(self);
    from.func = read_ref(self);
    from.result = read_ref(self);
    from.origin = (int)read_int(self);
    from.scope = MADI_SCOPE(read_ref(self));
    scope->given = MADI_MAP(read_ref(self));

    if (skip_word(self, "world")) {
        int64_t options = read_int(self);

        scope->is_loose = options & 1;
        scope->has_loose_types = options & 2;
        scope->has_loose_logic = options & 4;
        scope->has_loose_marks = options & 16;
        scope->has_loose_text = options & 32;
        scope->has_loose_methods = options & 64;
        scope->has_loose_chars = options & 128;
        scope->has_loose_functions = options & 256;
        scope->is_file = options & 8;
        MADI_VM_OF(scope)->has_loose_types |= scope->has_loose_types;
        MADI_VM_OF(scope)->has_loose_logic |= scope->has_loose_logic;
        MADI_VM_OF(scope)->has_loose_marks |= scope->has_loose_marks;
        MADI_VM_OF(scope)->has_loose_text |= scope->has_loose_text;
        MADI_VM_OF(scope)->has_loose_methods |= scope->has_loose_methods;
        MADI_VM_OF(scope)->has_loose_chars |= scope->has_loose_chars;
        MADI_VM_OF(scope)->has_loose_functions |= scope->has_loose_functions;
    }

    if (skip_word(self, "limited")) {
        scope->limit = read_moment(self);
        scope->promise = read_moment(self);
        scope->reason = (enum madi_reason)read_int(self);
    }

    if (!is_new)
        return;

    scope->type = from.type;
    scope->parent = from.parent;
    scope->world = from.world;
    scope->self = from.self;
    scope->receiver = from.receiver;
    scope->func = from.func;
    scope->result = from.result;
    scope->origin = from.origin;
    scope->scope = from.scope != NULL ? from.scope : scope;

    // Whatever called it isn't there anymore
    scope->is_finished = true;
}

static void read_item(struct reader *self, madi_obj_t *v, bool is_new) {
    madi_vm_t *vm = self->vm;

    if (skip_word(self, "type")) {
        read_type(self, v);

    } else if (skip_word(self, "scope")) {
        read_scope(self, v, is_new);

    } else if (skip_word(self, "instruction")) {
        read_instr(self);

    } else if (skip_word(self, "cases")) {
        read_function(self, v);

        vec_t *funcs = read_list(self);

        vec_assign(MADI_GFUNC(v)->funcs, funcs);
        vec_free(funcs);

    } else if (skip_word(self, "done")) {
        madi_obj_t *value = read_ref(self);

        madi_task_of(v)->value = value;
        vm->has_calls = true;

    } else if (skip_word(self, "builtin")) {
        read_function(self, v);

    } else if (skip_word(self, "function")) {
        read_code(self);

        MADI_LFUNC(v)->scope = MADI_SCOPE(read_ref(self));
        read_function(self, v);

        vec_t *sigs = read_list(self);

        if (is_new) {
            if (MADI_FUNC(v)->cf.sigs != NULL)
                vec_free(MADI_FUNC(v)->cf.sigs);

            MADI_FUNC(v)->cf.sigs = vec_clone(sigs);
            MADI_LFUNC(v)->is_relay_known = false;
        }

        vec_free(sigs);

    } else if (skip_word(self, "argument")) {
        MADI_SIG(v)->name = MADI_STR(read_ref(self));
        MADI_SIG(v)->check = read_ref(self);
        MADI_SIG(v)->parts = MADI_LIST(read_ref(self));
        MADI_SIG(v)->rest = MADI_SIG(read_ref(self));

        int options = (int)read_int(self);

        MADI_SIG(v)->is_self = options & 1;
        MADI_SIG(v)->is_typed = options & 2;

    } else if (skip_word(self, "record") || skip_word(self, "view")) {
        bool is_lens = self->at[-1] == 'w';
        madi_obj_t *type = read_ref(self);

        MADI_RECORD(v)->is_lens = is_lens;
        MADI_RECORD(v)->more = read_ref(self);
        v->o.view = type->o.view;

    } else if (skip_word(self, "limit")) {
        MADI_LIMIT(v)->base = read_ref(self);
        MADI_LIMIT(v)->values = MADI_LIST(read_ref(self));
        MADI_LIMIT(v)->holder = read_ref(self);
        MADI_LIMIT(v)->item = read_ref(self);
        MADI_LIMIT(v)->key = read_ref(self);
        MADI_LIMIT(v)->low = read_ref(self);
        MADI_LIMIT(v)->high = read_ref(self);
        MADI_LIMIT(v)->phrase = MADI_STR(read_ref(self));
        MADI_LIMIT(v)->condition = MADI_FUNC(read_ref(self));

    } else if (skip_word(self, "open")) {
        MADI_OPEN(v)->type = read_ref(self);
        MADI_OPEN(v)->outer = read_ref(self);

    } else if (skip_word(self, "list")) {
        read_other_type(self, NULL);

        madi_hold_t *hold = MADI_HOLD(read_ref(self));
        vec_t *items = vec_ptr_alloc();

        while (self->problem == NULL && is_at_value(self))
            vec_ptr_push(items, read_ref(self));

        vec_assign(MADI_SEQ_DATA(v), items);
        vec_free(items);
        ((struct madi_held_list *)v)->hold = hold;

    } else if (skip_word(self, "text")) {
        read_other_type(self, NULL);
        skip(self, " ");
        vec_assign(MADI_SEQ_DATA(v), MADI_SEQ_DATA(read_text(self)));

    } else if (skip_word(self, "map")) {
        read_other_type(self, NULL);

        madi_hold_t *hold = MADI_HOLD(read_ref(self));

        MADI_MAP(v)->hold = NULL;
        madi_map_clear(MADI_MAP(v));

        while (self->problem == NULL && is_at_value(self)) {
            madi_obj_t *key = read_ref(self), *value = read_ref(self);

            vec_ptr_push(self->shares, NULL);
            vec_ptr_push(self->shares, v);
            vec_ptr_push(self->shares, key);
            vec_ptr_push(self->shares, value);
        }

        MADI_MAP(v)->hold = hold;

    } else if (skip_word(self, "holds")) {
        MADI_HOLD(v)->item = read_ref(self);
        MADI_HOLD(v)->key = read_ref(self);
        MADI_HOLD(v)->name = MADI_STR(read_ref(self));
        MADI_HOLD(v)->owner = read_ref(self);
        MADI_HOLD(v)->next = MADI_HOLD(read_ref(self));
        MADI_HOLD(v)->inside = MADI_HOLD(read_ref(self));
        MADI_HOLD(v)->is_inside = read_int(self) != 0;

    } else if (skip_word(self, "characters")) {
        read_other_type(self, NULL);
        skip(self, " ");
        charset_fin(MADI_CHARSET_DATA(v));
        charset_init(MADI_CHARSET_DATA(v));
        madi_charset_init_str(v, read_text(self));

    } else if (skip_word(self, "mirror")) {
        madi_scope_t *frame = MADI_SCOPE(read_ref(self));

        MADI_MIRROR(v)->frame = frame;
        MADI_MIRROR(v)->world = MADI_SCOPE(read_ref(self));

        // The scope of a new one may not say which it's about yet
        vec_ptr_push(self->shares, v);
        vec_ptr_push(self->shares, NULL);

    } else if (skip_word(self, "number")) {
        read_other_type(self, NULL);
        MADI_NUM(v)->data = MADI_NUM(read_ref(self))->data;

    } else if (skip_word(self, "character")) {
        read_other_type(self, NULL);
        MADI_CHAR(v)->data = (uint32_t)read_int(self);

    } else if (skip_word(self, "object")) {
        read_other_type(self, NULL);

    } else {
        fail(self, DAMAGED);
    }

    read_slots(self, v);
    v->o.mark.is_frozen = skip_word(self, "frozen") || (!is_new && v->o.mark.is_frozen);

    if (skip_word(self, "id"))
        v->o.mark.id = (uint32_t)read_int(self);

    if (skip_word(self, "made"))
        v->o.made = read_moment(self);

    if (self->at != self->end)
        fail(self, DAMAGED);
}

// What needs others to be complete, in the order that it was found in
static void finish_items(struct reader *self) {
    vec_t *shares = self->shares;

    for (int i = 0; i + 1 < VEC_COUNT(shares); i += 2) {
        madi_obj_t *v = VEC_AT_PTR(shares, i), *other = VEC_AT_PTR(shares, i + 1);

        if (v == NULL) {
            i += 2;

        } else if (other == NULL) {
            madi_scope_t *frame = MADI_MIRROR(v)->frame;

            MADI_MIRROR(v)->scope = frame->scope != NULL ? frame->scope : frame;

        } else if (other->o.slots != NULL) {
            madi_slots_t *slots = madi_slots_retain(other->o.slots);

            if (v->o.slots != NULL)
                madi_slots_free(v->o.slots);

            v->o.slots = slots;
        }
    }

    // A record that's a key has to have its fields by then
    for (int i = 0; i + 1 < VEC_COUNT(shares); i += 2) {
        if (VEC_AT_PTR(shares, i) != NULL)
            continue;

        madi_map_set(MADI_MAP(VEC_AT_PTR(shares, i + 1)), VEC_AT_PTR(shares, i + 2), VEC_AT_PTR(shares, i + 3));
        i += 2;
    }
}

static void read_lines(struct reader *self, const char *from, const char *end) {
    int capacity = 0;

    while (from < end) {
        const char *to = memchr(from, '\n', (size_t)(end - from));

        self->at = from;
        self->end = to = to != NULL ? to : end;

        if (self->line_count == capacity) {
            capacity = capacity > 0 ? capacity * 2 : 256;
            self->lines = grow(self->lines, sizeof(struct line) * (size_t)capacity);
        }

        if (!skip(self, "#")) {
            fail(self, DAMAGED);
            return;
        }

        int64_t number = read_int(self);

        if (number < 0 || number > INT_MAX / 2 || (number >= self->length && number > self->length + (end - from))) {
            fail(self, DAMAGED);
            return;
        }

        if (number >= self->length) {
            self->items = grow(self->items, sizeof(madi_obj_t *) * (size_t)(number + 1));

            while (self->length <= number)
                self->items[self->length++] = NULL;
        }

        self->lines[self->line_count++] = (struct line){.number = (int)number, .at = self->at};
        from = to + 1;
    }
}

// Goes on with what save state gave: load state(start, text, known, codes, libraries). The same code has to have
// started just before. Gives the roots
static void load_state_vm(madi_obj_t *self, madi_scope_t *local) {
    struct madi_start *start = get_start(MADI_ARG(0));
    vec_t *text = MADI_SEQ_DATA(MADI_ARG(1));
    madi_vm_t *vm = MADI_VM;
    madi_list_t *roots = madi_list_new(vm);

    // Types look at what their fields can be, which runs code while the new objects aren't in anything yet
    vm->gc->holds++;

    // Reading numbers needs something at the end
    char *copy = grow(NULL, (size_t)VEC_COUNT(text) + 1);

    memcpy(copy, text->first, (size_t)VEC_COUNT(text));
    copy[VEC_COUNT(text)] = '\0';

    struct reader r = {.vm = vm,
                       .length = start->length,
                       .count = start->length,
                       .start = start->moment,
                       .last = vm->moment,
                       .known = MADI_LIST(MADI_ARG(2)),
                       .codes = check_codes(MADI_ARG(3)),
                       .libraries = MADI_LIST(MADI_ARG(4)),
                       .funcs = vec_ptr_alloc(),
                       .shares = vec_ptr_alloc()};
    const char *end = copy + VEC_COUNT(text), *first = memchr(copy, '\n', (size_t)VEC_COUNT(text));

    r.items = grow(NULL, sizeof(madi_obj_t *) * (size_t)(start->length + 1));
    memcpy(r.items, start->items, sizeof(madi_obj_t *) * (size_t)start->length);
    VEC_EACH_PTR(MADI_SEQ_DATA(r.codes), i, code, vec_ptr_push(r.funcs, list_funcs(MADI_LFUNC(code))));

    if (first == NULL || strncmp(copy, "roots", 5) != 0)
        fail(&r, DAMAGED);
    else
        read_lines(&r, first + 1, end);

    for (int i = 0; i < r.line_count && r.problem == NULL; i++) {
        struct line *line = &r.lines[i];

        if (line->number < r.count)
            continue;

        r.at = line->at;
        r.end = strchr(line->at, '\n');
        r.end = r.end != NULL ? r.end : end;
        r.items[line->number] = make_item(&r);
        r.items[line->number]->o.mark.isref = true;
    }

    for (int i = 0; i < r.line_count && r.problem == NULL; i++) {
        struct line *line = &r.lines[i];

        r.at = line->at;
        r.end = strchr(line->at, '\n');
        r.end = r.end != NULL ? r.end : end;
        read_item(&r, r.items[line->number], line->number >= r.count);
    }

    if (r.problem == NULL)
        finish_items(&r);

    if (r.problem == NULL) {
        r.at = copy + 5;
        r.end = first;

        while (r.problem == NULL && r.at < r.end) {
            madi_obj_t *root = read_ref(&r);

            vec_ptr_push(MADI_SEQ_DATA(roots), root != NULL ? root : vm->t_nil);
        }
    }

    VEC_EACH_PTR(r.funcs, i, funcs, vec_free(funcs));
    vec_free(r.funcs);
    vec_free(r.shares);

    if (r.owner_funcs != NULL)
        vec_free(r.owner_funcs);

    free(r.items);
    free(r.lines);
    free(copy);
    vm->gc->holds--;
    vm->moment = r.last;
    vm->parents_version++;
    vm->lookup_version++;

    if (r.problem != NULL)
        madi_vm_raise_cstr(vm, r.problem, r.missing);

    MADI_RETURN(roots);
}

// bind all c funcs to madi equiv
void madi_state_lib_init(madi_vm_t *vm) {
    madi_obj_t *tvm = vm->t_vm, *obj = vm->t_obj, *list = vm->t_list;

    madi_obj_set_cfunc_madi(tvm, "remember start", remember_start_vm, obj, list, list, list, list, NULL);
    madi_obj_set_cfunc_madi(tvm, "check start", check_start_vm, obj, NULL);
    madi_obj_set_cfunc_madi(tvm, "save state", save_state_vm, obj, list, list, list, list, vm->t_bool, NULL);
    madi_obj_set_cfunc_madi(tvm, "check text", check_text_vm_str, vm->t_str, NULL);
    madi_obj_set_cfunc_madi(tvm, "load state", load_state_vm, obj, vm->t_str, list, list, list, NULL);
}
