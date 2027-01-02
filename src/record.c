#include "lib.h"
#include "task.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define SHAPE(v) (MADI_RECORD(v)->shape)
#define LIMIT(v) (MADI_LIMIT(v))

static struct madi_field *get_field(madi_obj_t *type, madi_obj_t *name);
static madi_obj_t *get_slot_name(madi_obj_t *self, struct madi_slot *slot);
static bool has_name(madi_instr_t *instr, madi_str_t *name);
static madi_obj_t *get_value(madi_lfunc_t *block, madi_instr_t *first);
static void check_same_fields(madi_obj_t *type, madi_scope_t *at);
static bool is_rule(madi_instr_t *instr);
static bool is_word(madi_instr_t *instr, const char *word);

// Lists and maps in a field remember what its type says about what's in them
static void keep_in(madi_obj_t *type, struct madi_field *field, madi_obj_t *v) {
    if (MADI_OBJ_IS_LIMIT(field->check) && madi_check_has_part(field->check) && madi_task_of(v) == NULL &&
        !madi_hold_is_off(MADI_VM_OF(type), SHAPE(type)->block->scope->world))
        madi_hold_keep(v, field->check, field->name, type, &field->hold);
}

void madi_record_keep(madi_obj_t *self, madi_obj_t *check, madi_str_t *name, madi_obj_t *v) {
    madi_obj_t *type = madi_obj_parent(self);
    struct madi_field *field = get_field(type, MADI_OBJ(name));

    if (field != NULL && !madi_hold_is_off(MADI_VM_OF(self), SHAPE(type)->block->scope->world))
        madi_hold_keep(v, check, field->name, type, &field->hold);
}

// ext map - types
static void set_field(madi_obj_t *self, struct madi_field *field, madi_obj_t *v) {
    struct madi_slot *slot = madi_slots_set(self->o.slots, MADI_VM_OF(self), MADI_OBJ(field->name));

    slot->type_and_option = MADI_SLOT_TYPE_OBJ;
    slot->check = field->check;
    slot->value.obj = madi_obj_add_ref(self, v);
}

static bool is_same_text(madi_str_t *a, madi_str_t *b) {
    return a == b || vec_cmp(MADI_SEQ_DATA(a), MADI_SEQ_DATA(b)) == 0;
}

// Clones of a record have the same as what other types added to it. Leaves out one name, or none if that's NULL
static madi_obj_t *copy_more(madi_obj_t *more, madi_str_t *left_out) {
    madi_vm_t *vm = MADI_VM_OF(more);
    madi_obj_t *result = madi_obj_alloc(vm->t_obj);

    result->o.slots = madi_slots_alloc(vm);
    MADI_SLOTS_EACH(more->o.slots, name, slot, {
        if (left_out != NULL && is_same_text(MADI_STR(name), left_out))
            continue;

        madi_obj_add_ref(result, madi_obj_get_value_from_slot(more, slot));
        *madi_slots_set(result->o.slots, vm, name) = *slot;
    });
    return result;
}

static void alloc_record(madi_obj_t *self, madi_obj_t *source) {
    self->o.slots = madi_slots_alloc(MADI_VM_OF(self));

    // Types share this function, but only what's copied from a record has anything to copy
    if (MADI_OBJ_IS_INSTANCE(source)) {
        madi_obj_copy_slots(self, source);

        if (MADI_RECORD(source)->more != NULL)
            MADI_RECORD(self)->more = copy_more(MADI_RECORD(source)->more, NULL);
    }
}

static MADI_OBJ_DEF_MARK_FUNC(mark_record) {
    struct madi_shape *shape = SHAPE(self);

    mark(MADI_RECORD(self)->more);

    if (shape == NULL)
        return;

    if (shape->parents != NULL)
        VEC_EACH_PTR(shape->parents, i, v, mark(v));

    for (int i = 0; i < shape->field_count; i++) {
        mark(shape->fields[i].origin);
        mark(MADI_OBJ(shape->fields[i].name));
        mark(shape->fields[i].check);
        mark(MADI_OBJ(shape->fields[i].type));
        mark(MADI_OBJ(shape->fields[i].call));
        mark(MADI_OBJ(shape->fields[i].first));
        mark(MADI_OBJ(shape->fields[i].hold));
    }

    for (int i = 0; i < shape->rule_count; i++) {
        mark(MADI_OBJ(shape->rules[i].text));
        mark(MADI_OBJ(shape->rules[i].func));
    }

    for (int i = 0; i < shape->former_count; i++) {
        mark(MADI_OBJ(shape->formers[i].key));
        mark(MADI_OBJ(shape->formers[i].name));
    }

    mark(MADI_OBJ(shape->block));

    if (shape->made != NULL)
        madi_made_mark(shape->made, mark);

    VEC_EACH_PTR(shape->pending, i, v, mark(v));
}

static void free_record(madi_obj_t *self) {
    struct madi_shape *shape = SHAPE(self);

    if (shape == NULL)
        return;

    if (shape->fields != NULL)
        mem_free(shape->fields);

    if (shape->rules != NULL)
        mem_free(shape->rules);

    if (shape->formers != NULL)
        mem_free(shape->formers);

    if (shape->made != NULL)
        madi_made_free(shape->made);

    if (shape->parents != NULL)
        vec_free(shape->parents);

    if (shape->late != NULL)
        mem_free(shape->late);

    vec_free(shape->pending);
    mem_free(shape);
}

static void alloc_limit(madi_obj_t *self, madi_obj_t *parent) {
    LIMIT(self)->base = LIMIT(parent)->base;
    LIMIT(self)->values = LIMIT(parent)->values;
    LIMIT(self)->holder = LIMIT(parent)->holder;
    LIMIT(self)->item = LIMIT(parent)->item;
    LIMIT(self)->key = LIMIT(parent)->key;
    LIMIT(self)->low = LIMIT(parent)->low;
    LIMIT(self)->high = LIMIT(parent)->high;
    LIMIT(self)->characters = LIMIT(parent)->characters;
    LIMIT(self)->set = LIMIT(parent)->set;
    LIMIT(self)->phrase = LIMIT(parent)->phrase;
    LIMIT(self)->condition = LIMIT(parent)->condition;
}

static MADI_OBJ_DEF_MARK_FUNC(mark_limit) {
    mark(LIMIT(self)->base);
    mark(MADI_OBJ(LIMIT(self)->values));
    mark(LIMIT(self)->holder);
    mark(LIMIT(self)->item);
    mark(LIMIT(self)->key);
    mark(LIMIT(self)->low);
    mark(LIMIT(self)->high);
    mark(MADI_OBJ(LIMIT(self)->characters));
    mark(MADI_OBJ(LIMIT(self)->set));
    mark(MADI_OBJ(LIMIT(self)->phrase));
    mark(MADI_OBJ(LIMIT(self)->condition));
}

static MADI_OBJ_DEF_MARK_FUNC(mark_open) {
    mark(MADI_OPEN(self)->type);
    mark(MADI_OPEN(self)->outer);
}

void madi_record_type_init(madi_vm_t *vm) {
    vm->t_record = madi_obj_alloc_type(vm->t_obj, sizeof(madi_record_t));
    vm->t_record->o.view->kinds |= MADI_VIEW_KIND_RECORD;
    madi_obj_set_alloc_func(vm->t_record, alloc_record);
    madi_obj_set_mark_func(vm->t_record, mark_record);
    madi_obj_set_free_func(vm->t_record, free_record);

    vm->t_limit = madi_obj_alloc_type(vm->t_obj, sizeof(madi_limit_t));
    vm->t_limit->o.view->kinds |= MADI_VIEW_KIND_LIMIT;
    madi_obj_set_alloc_func(vm->t_limit, alloc_limit);
    madi_obj_set_mark_func(vm->t_limit, mark_limit);

    vm->t_open = madi_obj_alloc_type(vm->t_obj, sizeof(madi_open_t));
    madi_obj_set_mark_func(vm->t_open, mark_open);

    // What a name with a ? can have, which is True, False or a function that gives one of them
    vm->t_answer = madi_obj_alloc(vm->t_limit);
}

// Text for errors
static void add_cstr(vec_t *text, const char *s) {
    for (; *s != '\0'; s++)
        vec_str_push(text, (unsigned char)*s);
}

static void add_str(vec_t *text, madi_str_t *s) {
    for (int i = 0; i < VEC_COUNT(MADI_SEQ_DATA(s)); i++)
        vec_str_push(text, vec_str_get(MADI_SEQ_DATA(s), i));
}

static madi_str_t *get_name(madi_obj_t *type) {
    struct madi_slot *slot = madi_obj_find_slot(type, MADI_OBJ(MADI_VM_OF(type)->str_class), false, NULL);
    return MADI_STR(slot != NULL ? madi_obj_get_value_from_slot(type, slot) : MADI_OBJ(MADI_VM_OF(type)->str_class));
}

// Each %s is a madi_str_t *
static madi_str_t *fill_in(madi_vm_t *vm, const char *text, ...) {
    madi_str_t *result = madi_str_new(vm);
    va_list args;

    va_start(args, text);

    for (; *text != '\0'; text++) {
        if (text[0] == '%' && text[1] == 's') {
            add_str(MADI_SEQ_DATA(result), va_arg(args, madi_str_t *));
            text++;

        } else {
            vec_str_push(MADI_SEQ_DATA(result), (unsigned char)*text);
        }
    }

    va_end(args);
    return result;
}

static void add_kind(vec_t *text, madi_obj_t *type) {
    // Nobody writes MadiFunction or GenericFunction
    madi_str_t *name = get_name(MADI_OBJ_IS_CALLABLE(type) ? MADI_VM_OF(type)->t_func : type);

    add_cstr(text, strchr("AEIO", (int)(vec_str_get(MADI_SEQ_DATA(name), 0) & 0x7f)) != NULL ? "an " : "a ");
    add_str(text, name);
}

static void add_value(vec_t *text, madi_obj_t *v) {
    madi_vm_t *vm = MADI_VM_OF(v);

    if (v == vm->t_nil || v == vm->t_true || v == vm->t_false) {
        add_str(text, get_name(v));

    } else if (madi_task_of(v) != NULL) {
        add_cstr(text, "a call that was started with ~");

    } else if (MADI_OBJ_OWNS_VIEW(v) && !MADI_OBJ_IS_INSTANCE(v)) {
        add_cstr(text, "the type ");
        add_str(text, get_name(v));

    } else if (MADI_OBJ_IS_TYPE(v, vm->t_str)) {
        vec_t *data = MADI_SEQ_DATA(v);

        add_cstr(text, "'");

        vec_t start;

        vec_copy(&start, data);
        text_limit(&start, 40);
        vec_concat(text, &start);
        add_cstr(text, VEC_COUNT(&start) < VEC_COUNT(data) ? "...'" : "'");
        vec_fin(&start);

    } else if (MADI_OBJ_IS_TYPE(v, vm->t_num)) {
        char cstr[NUM_CSTR_SIZE];

        num_to_cstr(MADI_NUM(v)->data, cstr);
        add_cstr(text, cstr);

    } else {
        add_kind(text, v);
    }
}

madi_str_t *madi_check_describe(madi_obj_t *v) {
    madi_str_t *result = madi_str_new(MADI_VM_OF(v));

    add_value(MADI_SEQ_DATA(result), v);
    return result;
}

// Such as: 3 to 20 of a-z
static void add_characters(vec_t *text, madi_limit_t *limit) {
    if (limit->low == NULL) {
        add_cstr(text, "only ");

    } else {
        add_value(text, limit->low);

        if (num_cmp(MADI_NUM(limit->low)->data, MADI_NUM(limit->high)->data) != 0) {
            add_cstr(text, " to ");
            add_value(text, limit->high);
        }

        add_cstr(text, " of ");
    }

    add_value(text, MADI_OBJ(limit->characters));
}

static void add_check(vec_t *text, madi_obj_t *check) {
    if (MADI_OBJ_IS_LIMIT(check) && LIMIT(check)->base != NULL) {
        add_check(text, LIMIT(check)->base);
        add_cstr(text, " or Nil");

    } else if (MADI_OBJ_IS_LIMIT(check) && LIMIT(check)->values != NULL) {
        add_cstr(text, "one of ");
        VEC_EACH_PTR(MADI_SEQ_DATA(LIMIT(check)->values), i, v, if (i > 0) add_cstr(text, ", "); add_value(text, v););

    } else if (MADI_OBJ_IS_LIMIT(check) && LIMIT(check)->item != NULL) {
        add_kind(text, LIMIT(check)->holder);

        if (LIMIT(check)->key != NULL) {
            add_cstr(text, " where each key is ");
            add_check(text, LIMIT(check)->key);
            add_cstr(text, " and each value is ");

        } else {
            add_cstr(text,
                     LIMIT(check)->holder == MADI_VM_OF(check)->t_map ? " where each value is " : " where each is ");
        }

        add_check(text, LIMIT(check)->item);

    } else if (MADI_OBJ_IS_LIMIT(check) && LIMIT(check)->condition != NULL) {
        madi_obj_t *holder = LIMIT(check)->holder;

        add_check(text, holder);
        add_cstr(text,
                 !MADI_OBJ_IS_LIMIT(holder)                                              ? " with "
                 : LIMIT(holder)->condition != NULL || LIMIT(holder)->characters != NULL ? " and "
                 : LIMIT(holder)->values != NULL || LIMIT(holder)->item != NULL          ? ", with "
                                                                                         : " with ");
        add_str(text, LIMIT(check)->phrase);

    } else if (MADI_OBJ_IS_LIMIT(check) && LIMIT(check)->characters != NULL) {
        add_kind(text, LIMIT(check)->holder);
        add_cstr(text, " with ");
        add_characters(text, LIMIT(check));

    } else if (MADI_OBJ_IS_LIMIT(check) && LIMIT(check)->phrase != NULL) {
        add_str(text, LIMIT(check)->phrase);

    } else if (MADI_OBJ_IS_LIMIT(check) && LIMIT(check)->holder != NULL) {
        add_kind(text, LIMIT(check)->holder);

        if (LIMIT(check)->low != NULL) {
            add_cstr(text, " from ");
            add_value(text, LIMIT(check)->low);
        }

        if (LIMIT(check)->high != NULL) {
            add_cstr(text, " to ");
            add_value(text, LIMIT(check)->high);
        }

    } else if (madi_check_is_type(check)) {
        add_kind(text, check);

    } else {
        add_value(text, check);
    }
}

madi_str_t *madi_check_describe_check(madi_obj_t *check) {
    madi_str_t *result = madi_str_new(MADI_VM_OF(check));

    add_check(MADI_SEQ_DATA(result), check);
    return result;
}

// Returns the first value in a list or map that isn't what the others have to be, or NULL. It can also be a key
static madi_obj_t *find_misfit(madi_obj_t *v, madi_limit_t *limit, bool *is_key) {
    madi_obj_t *item = limit->item;

    *is_key = false;

    if (MADI_OBJ_IS_TYPE(v, MADI_VM_OF(v)->t_list)) {
        VEC_EACH_PTR(MADI_SEQ_DATA(v), i, one, {
            madi_obj_t *value = madi_task_get_value(MADI_OBJ(one));

            if (!madi_check_fits(value, item))
                return value;
        });
        return NULL;
    }

    HT_EACH(MADI_MAP_DATA(v), i, {
        madi_obj_t *value = madi_task_get_value(HT_ITEM_VALUE(madi_obj_t *, i));

        if (limit->key != NULL && !madi_check_fits(MADI_OBJ(i->key), limit->key)) {
            *is_key = true;
            return MADI_OBJ(i->key);
        }

        if (!madi_check_fits(value, item))
            return value;
    });

    return NULL;
}

// Whether an error says more than what type it has
static bool is_worth_showing(madi_obj_t *v) {
    madi_vm_t *vm = MADI_VM_OF(v);
    return v == vm->t_nil || v == vm->t_true || v == vm->t_false ||
           (!MADI_OBJ_OWNS_VIEW(v) && (MADI_OBJ_IS_TYPE(v, vm->t_num) || MADI_OBJ_IS_TYPE(v, vm->t_str)));
}

static madi_str_t *explain(madi_vm_t *vm,
                           madi_str_t *name,
                           const char *of,
                           madi_str_t *owner,
                           const char *must,
                           madi_obj_t *check,
                           madi_obj_t *v) {
    madi_str_t *result = madi_str_new(vm);
    vec_t *text = MADI_SEQ_DATA(result);

    add_str(text, name);

    if (owner != NULL) {
        add_cstr(text, of);
        add_str(text, owner);
    }

    add_cstr(text, must);
    add_check(text, check);

    madi_obj_t *inside = check;

    while (MADI_OBJ_IS_LIMIT(inside) && LIMIT(inside)->base != NULL)
        inside = LIMIT(inside)->base;

    // Like "must be a Date with a year after 2020", where "not a Date" would only confuse
    if (MADI_OBJ_IS_LIMIT(inside) && LIMIT(inside)->condition != NULL && !is_worth_showing(v) &&
        (MADI_OBJ_IS_INSTANCE(v) || !MADI_OBJ_OWNS_VIEW(v)) && madi_check_fits(v, LIMIT(inside)->holder)) {
        add_cstr(text, ", and this one isn't");
        return result;
    }

    add_cstr(text, ", not ");
    add_value(text, v);

    while (MADI_OBJ_IS_LIMIT(check) && (LIMIT(check)->base != NULL || LIMIT(check)->condition != NULL))
        check = LIMIT(check)->base != NULL ? LIMIT(check)->base : LIMIT(check)->holder;

    if (MADI_OBJ_IS_LIMIT(check) && LIMIT(check)->item != NULL && v != LIMIT(check)->holder &&
        MADI_OBJ_IS_TYPE(v, LIMIT(check)->holder)) {
        bool is_key;
        madi_obj_t *misfit = find_misfit(v, LIMIT(check), &is_key);

        // With a condition the items can be fine
        if (misfit != NULL) {
            add_cstr(text, is_key ? " with the key " : " with ");
            add_value(text, misfit);
        }
    }

    return result;
}

// Like "x of Player must be a Number, not 'high'"
madi_str_t *madi_check_explain(
    madi_vm_t *vm, madi_str_t *name, const char *of, madi_str_t *owner, madi_obj_t *check, madi_obj_t *v) {
    return explain(vm, name, of, owner, " must be ", check, v);
}

// Like "total must give a Number, not 'high'"
madi_str_t *madi_check_explain_result(madi_vm_t *vm, madi_str_t *name, madi_obj_t *check, madi_obj_t *v) {
    return explain(vm, name, NULL, NULL, " must give ", check, v);
}

// Like "ages needs a key that is a String, not 5"
madi_str_t *madi_check_explain_key(madi_vm_t *vm, madi_str_t *name, madi_obj_t *check, madi_obj_t *key) {
    return explain(vm, name, NULL, NULL, " needs a key that is ", check, key);
}

// Like "scores of Team can only hold an Integer, not 'high'", or "ages needs a key that is a String, not 5"
madi_str_t *madi_check_explain_hold(madi_hold_t *hold, madi_obj_t *v, bool is_key) {
    madi_vm_t *vm = MADI_VM_OF(hold);
    madi_str_t *name = madi_str_new(vm);

    if (hold->is_inside)
        add_cstr(MADI_SEQ_DATA(name), "What's in ");

    add_str(MADI_SEQ_DATA(name), hold->name);
    return explain(vm,
                   name,
                   " of ",
                   hold->owner != NULL ? get_name(hold->owner) : NULL,
                   is_key ? " needs a key that is " : " can only hold ",
                   is_key ? hold->key : hold->item,
                   v);
}

// Shows the error at the line of the code that's wrong instead of the one that's running
static noreturn void raise_at(madi_scope_t *scope, madi_instr_t *instr, madi_str_t *message) {
    madi_vm_t *vm = MADI_VM_OF(scope);

    // The scope that runs isn't made until then
    if (vm->exec != NULL) {
        bool is_running = scope == vm->current_scope;

        madi_vm_leave_exec(vm);

        if (is_running)
            scope = vm->current_scope;
    }

    if (instr != NULL)
        scope->current = vm->current_instr = instr;

    madi_vm_raise_cstr(vm, "%s", message);
}

// Conditions
// Makes a call to a condition whose arguments can be added. Whoever is checking can be in the middle of one of its own,
// so this doesn't use the scope that it would use next
static madi_scope_t *start_condition(madi_vm_t *vm) {
    madi_scope_t *outer = vm->current_scope, *root = MADI_SCOPE(madi_obj_alloc(vm->t_scope));

    root->type = MADI_SCOPE_TYPE_RETURN;
    root->scope = root;
    root->receiver = MADI_OBJ(root);
    root->caller = outer;
    vm->current_scope = root;

    // Has no code itself, and only gets the result, also if that comes from a return in a block
    madi_scope_t *args = madi_scope_new(vm);

    // An error goes on to whoever is checking
    args->caller = outer;
    return args;
}

// The kind is what errors call it. This changes nothing about what's running, and C code that checks something can't
// tell the garbage collector what it still needs, so that waits
static bool ask_condition(madi_vm_t *vm, madi_scope_t *args, madi_func_t *func, const char *kind, madi_str_t *text) {
    madi_scope_t *root = args->return_to, *outer = args->caller;
    madi_instr_t *instr = vm->current_instr;
    madi_lfunc_t *code = madi_func_check_madi_code(MADI_OBJ(func));

    if (func->cf.bound != NULL)
        args->receiver = func->cf.bound;

    args->argc = VEC_IS_INIT(&args->stack) ? VEC_COUNT(&args->stack) : 0;
    args->parent = code->scope;
    args->world = code->scope->world;
    args->self = MADI_OBJ_IS_SCOPE(args->receiver) ? code->scope->self : args->receiver;
    args->first = args->next = code->first;

    // It answers yes or no, so it has to keep the same promise as a function whose name ends with ?
    madi_scope_stay_in(args, code->scope);

    if (args->origin == MADI_ORIGIN_PROGRAM) {
        madi_scope_ask(args, MADI_REASON_CONDITION);
    }

    vm->gc->holds++;
    madi_vm_do_eval_func(vm);
    vm->gc->holds--;
    vm->current_scope = outer;

    madi_obj_t *result = madi_scope_stack_peek(root);

    if (result != vm->t_true && result != vm->t_false)
        madi_vm_raise_cstr(vm,
                           "The %s '%s' must give a Boolean, not %s",
                           madi_str_new_from_cstr(vm, kind),
                           text,
                           madi_check_describe(result));

    vm->current_instr = instr;
    return result == vm->t_true;
}

// Runs the code as a condition in another scope, for programs that look at other programs. It can make only so many
// calls
bool madi_check_try(madi_lfunc_t *code, madi_scope_t *scope, vec_t *values, int calls) {
    madi_vm_t *vm = MADI_VM_OF(code);
    madi_scope_t *args = start_condition(vm), *outer = args->caller;
    madi_lfunc_t *func = madi_lfunc_new_from_code(code);
    madi_str_t *text = madi_str_new_from_cstr(vm, "it");

    func->scope = scope;
    MADI_SET_OPTION(func->cf.opts, MADI_FUNC_IS_ASSIGNED);
    VEC_EACH_PTR(values, i, v, madi_scope_stack_push(args, v));

    if (madi_func_match(MADI_FUNC(func), args, MADI_OBJ(args)) == NULL) {
        vm->current_scope = outer;
        madi_vm_raise_cstr(vm, "The condition takes something else");
    }

    long limit = vm->call_limit;

    args->func = MADI_OBJ(func);
    vm->call_limit = vm->stat.total_scopes + calls;

    bool result = ask_condition(vm, args, MADI_FUNC(func), "condition", text);

    vm->call_limit = limit;
    return result;
}

static bool holds_for(madi_limit_t *limit, madi_obj_t *v) {
    madi_vm_t *vm = MADI_VM_OF(limit);
    madi_scope_t *args = start_condition(vm), *outer = args->caller;

    madi_scope_stack_push(args, v);
    madi_func_t *func = madi_func_match(limit->condition, args, MADI_OBJ(args));

    if (func == NULL) {
        vm->current_scope = outer;
        madi_vm_raise_cstr(vm, "The condition '%s' doesn't take %s", limit->phrase, madi_check_describe(v));
    }

    args->func = MADI_OBJ(limit->condition);
    return ask_condition(vm, args, func, "condition", limit->phrase);
}

static bool is_made_of(madi_obj_t *v, madi_limit_t *limit) {
    vec_t *text = MADI_SEQ_DATA(v);

    if (VEC_COUNT(text) == 0 || madi_charset_has_str(MADI_OBJ(limit->set), MADI_STR(v)) != MADI_VM_OF(v)->t_true)
        return false;

    if (limit->low == NULL)
        return true;

    num_t length = num_from_int(text_length(text));
    return num_cmp(length, MADI_NUM(limit->low)->data) >= 0 && num_cmp(length, MADI_NUM(limit->high)->data) <= 0;
}

// Such as Integer?, which can be checked without asking the program
bool madi_limit_is_simple(madi_obj_t *check) {
    madi_limit_t *limit = LIMIT(check);

    if (limit->condition != NULL || limit->item != NULL)
        return false;

    if (limit->values != NULL)
        VEC_EACH_PTR(MADI_SEQ_DATA(limit->values),
                     i,
                     v,
                     if (MADI_OBJ_IS_LIMIT((madi_obj_t *)v) && !madi_limit_is_simple(v)) return false);

    return (limit->base == NULL || !MADI_OBJ_IS_LIMIT(limit->base) || madi_limit_is_simple(limit->base)) &&
           (limit->holder == NULL || !MADI_OBJ_IS_LIMIT(limit->holder) || madi_limit_is_simple(limit->holder));
}

// Checks
bool madi_check_fits(madi_obj_t *v, madi_obj_t *check) {
    madi_vm_t *vm = MADI_VM_OF(v);

    if (check == vm->t_answer)
        return v == vm->t_true || v == vm->t_false || MADI_OBJ_IS_FUNC(v);

    if (MADI_OBJ_IS_LIMIT(check)) {
        if (LIMIT(check)->base != NULL)
            return v == vm->t_nil || madi_check_fits(v, LIMIT(check)->base);

        if (LIMIT(check)->values != NULL)
            VEC_EACH_PTR(MADI_SEQ_DATA(LIMIT(check)->values), i, value, if (madi_func_is_match(v, value)) return true);

        // The type itself has nothing in it, and isn't a list or map to use
        if (LIMIT(check)->item != NULL) {
            bool is_key;
            return v != LIMIT(check)->holder && MADI_OBJ_IS_TYPE(v, LIMIT(check)->holder) &&
                   (madi_hold_has_only(madi_hold_of(v), LIMIT(check)->key, LIMIT(check)->item) ||
                    find_misfit(v, LIMIT(check), &is_key) == NULL);
        }

        if (LIMIT(check)->holder == NULL || !madi_check_fits(v, LIMIT(check)->holder))
            return false;

        if (LIMIT(check)->condition != NULL)
            return holds_for(LIMIT(check), v);

        if (LIMIT(check)->characters != NULL)
            return is_made_of(v, LIMIT(check));

        return (LIMIT(check)->low == NULL || num_cmp(MADI_NUM(v)->data, MADI_NUM(LIMIT(check)->low)->data) >= 0) &&
               (LIMIT(check)->high == NULL || num_cmp(MADI_NUM(v)->data, MADI_NUM(LIMIT(check)->high)->data) <= 0);
    }

    // A record is needed where its type is named, and not the type itself
    return MADI_OBJ_IS_TYPE(v, check) && !(v == check && MADI_OBJ_IS_DECLARED(v));
}

// Whether some of it is about what's in a list or map
bool madi_check_has_part(madi_obj_t *check) {
    if (check == NULL || !MADI_OBJ_IS_LIMIT(check))
        return false;

    if (LIMIT(check)->item != NULL)
        return true;

    if (LIMIT(check)->values != NULL) {
        VEC_EACH_PTR(MADI_SEQ_DATA(LIMIT(check)->values), i, one, if (madi_check_has_part(one)) return true);
        return false;
    }

    return madi_check_has_part(LIMIT(check)->base) || madi_check_has_part(LIMIT(check)->holder);
}

// More than the name that it gets from a variable with a big first letter
static bool has_methods(madi_obj_t *self) {
    if (self->o.slots != NULL)
        MADI_SLOTS_EACH(self->o.slots, name, slot, {
            if (!VEC_EQ(MADI_SEQ_DATA(name), MADI_SEQ_DATA(MADI_VM->str_class)) &&
                !VEC_EQ(MADI_SEQ_DATA(name), MADI_SEQ_DATA(MADI_VM->str_type)))
                return true;
        });

    return false;
}

static bool is_same_or_none(madi_obj_t *a, madi_obj_t *b) {
    return a == b || (a != NULL && b != NULL && madi_check_is_same(a, b));
}

// Whether both are the same, or types that were made from the same things, such as List(Integer) and
// List(Integer). Those with methods of their own are only the same as themselves
bool madi_check_is_same(madi_obj_t *a, madi_obj_t *b) {
    madi_vm_t *vm = MADI_VM_OF(a);

    if (a == b)
        return true;

    if (!MADI_OBJ_IS_LIMIT(a) || !MADI_OBJ_IS_LIMIT(b)) {
        if (MADI_OBJ_OWNS_VIEW(a) || MADI_OBJ_OWNS_VIEW(b) || a->o.view != b->o.view || a->o.slots != NULL ||
            b->o.slots != NULL)
            return false;

        if (a->o.view == vm->t_int->o.view || a->o.view == vm->t_float->o.view)
            return num_cmp(MADI_NUM(a)->data, MADI_NUM(b)->data) == 0;

        if (a->o.view == vm->t_char->o.view)
            return MADI_CHAR_DATA(a) == MADI_CHAR_DATA(b);

        return a->o.view == vm->t_str->o.view && VEC_EQ(MADI_SEQ_DATA(a), MADI_SEQ_DATA(b));
    }

    madi_limit_t *x = LIMIT(a), *y = LIMIT(b);

    if (a == vm->t_answer || b == vm->t_answer || a == vm->t_limit || b == vm->t_limit || has_methods(a) ||
        has_methods(b))
        return false;

    if ((x->condition == NULL) != (y->condition == NULL) ||
        (x->condition != NULL && !madi_made_is_same_code(MADI_OBJ(x->condition), MADI_OBJ(y->condition))))
        return false;

    if ((x->values == NULL) != (y->values == NULL) || (x->phrase == NULL) != (y->phrase == NULL) ||
        (x->phrase != NULL && !VEC_EQ(MADI_SEQ_DATA(x->phrase), MADI_SEQ_DATA(y->phrase))))
        return false;

    if ((x->characters == NULL) != (y->characters == NULL) ||
        (x->characters != NULL && !VEC_EQ(MADI_SEQ_DATA(x->characters), MADI_SEQ_DATA(y->characters))))
        return false;

    if (x->values != NULL) {
        if (VEC_COUNT(MADI_SEQ_DATA(x->values)) != VEC_COUNT(MADI_SEQ_DATA(y->values)))
            return false;

        VEC_EACH_PTR(MADI_SEQ_DATA(x->values), i, one, {
            if (!madi_check_is_same(one, VEC_AT_PTR(MADI_SEQ_DATA(y->values), i)))
                return false;
        });
    }

    return is_same_or_none(x->base, y->base) && is_same_or_none(x->holder, y->holder) &&
           is_same_or_none(x->item, y->item) && is_same_or_none(x->key, y->key) && is_same_or_none(x->low, y->low) &&
           is_same_or_none(x->high, y->high);
}

// Whether what fits a always fits b as well, which is only true if that's certain
bool madi_check_is_within(madi_obj_t *a, madi_obj_t *b) {
    madi_vm_t *vm = MADI_VM_OF(a);

    if (b == vm->t_obj || madi_check_is_same(a, b))
        return true;

    if (a == vm->t_answer || b == vm->t_answer)
        return false;

    if (MADI_OBJ_IS_LIMIT(a) && LIMIT(a)->base != NULL)
        return MADI_OBJ_IS_LIMIT(b) && LIMIT(b)->base != NULL && madi_check_is_within(LIMIT(a)->base, b);

    if (MADI_OBJ_IS_LIMIT(a) && LIMIT(a)->values != NULL) {
        VEC_EACH_PTR(MADI_SEQ_DATA(LIMIT(a)->values), i, one, {
            if (madi_check_is_type(one) ? !madi_check_is_within(one, b) : !madi_check_fits(one, b))
                return false;
        });
        return true;
    }

    if (MADI_OBJ_IS_LIMIT(a) && LIMIT(a)->condition != NULL && madi_check_is_within(LIMIT(a)->holder, b))
        return true;

    if (MADI_OBJ_IS_LIMIT(b)) {
        madi_limit_t *limit = LIMIT(b);

        if (limit->base != NULL)
            return madi_check_is_within(a, limit->base);

        // Nothing else is known to fit a condition than what has the same one
        if (limit->condition != NULL)
            return false;

        if (limit->values != NULL) {
            VEC_EACH_PTR(MADI_SEQ_DATA(limit->values), i, one, if (madi_check_is_within(a, one)) return true);
            return false;
        }

        // The same one was found above
        if (limit->characters != NULL)
            return false;

        if (!MADI_OBJ_IS_LIMIT(a) || limit->holder == NULL || LIMIT(a)->holder == NULL)
            return false;

        if (limit->item != NULL)
            return LIMIT(a)->item != NULL && LIMIT(a)->holder == limit->holder &&
                   madi_check_is_within(LIMIT(a)->item, limit->item) &&
                   (limit->key == NULL ||
                    madi_check_is_within(LIMIT(a)->key != NULL ? LIMIT(a)->key : vm->t_obj, limit->key));

        return LIMIT(a)->item == NULL && madi_check_is_within(LIMIT(a)->holder, limit->holder) &&
               (limit->low == NULL ||
                (LIMIT(a)->low != NULL && num_cmp(MADI_NUM(LIMIT(a)->low)->data, MADI_NUM(limit->low)->data) >= 0)) &&
               (limit->high == NULL ||
                (LIMIT(a)->high != NULL && num_cmp(MADI_NUM(LIMIT(a)->high)->data, MADI_NUM(limit->high)->data) <= 0));
    }

    // List itself isn't a list to use
    if (MADI_OBJ_IS_LIMIT(a))
        return LIMIT(a)->holder != NULL && madi_check_is_within(LIMIT(a)->holder, b);

    return madi_check_is_type(a) && madi_check_is_type(b) && MADI_OBJ_IS_TYPE(a, b);
}

// Whether a value that fits always will. Text can change in place, so that it isn't one of the choices anymore
bool madi_check_is_lasting(madi_obj_t *check) {
    if (!MADI_OBJ_IS_LIMIT(check))
        return true;

    if (LIMIT(check)->values != NULL || LIMIT(check)->condition != NULL || LIMIT(check)->characters != NULL ||
        check == MADI_VM_OF(check)->t_answer)
        return false;

    if (LIMIT(check)->base != NULL)
        return madi_check_is_lasting(LIMIT(check)->base);

    if (LIMIT(check)->item != NULL)
        return madi_check_is_lasting(LIMIT(check)->item) &&
               (LIMIT(check)->key == NULL || madi_check_is_lasting(LIMIT(check)->key));

    return LIMIT(check)->holder != NULL && madi_check_is_lasting(LIMIT(check)->holder);
}

static bool is_question(madi_str_t *name) {
    uint32_t first = vec_str_get(MADI_SEQ_DATA(name), 0);
    bool is_word = first == '_' || ('a' <= first && first <= 'z') || ('A' <= first && first <= 'Z');

    return is_word && vec_str_get(MADI_SEQ_DATA(name), -1) == '?';
}

// A name that ends with ? says that it's True or False, so that's what it has to be. Returns the check for one, and
// what it already was for others
madi_obj_t *madi_check_for_name(madi_scope_t *local, madi_str_t *name, madi_obj_t *check) {
    madi_vm_t *vm = MADI_VM_OF(local);

    if (!is_question(name) || (local->world != NULL && local->world->is_loose))
        return check;

    if (check == vm->t_obj)
        return vm->t_answer;

    if (check != vm->t_bool && check != vm->t_true && check != vm->t_false)
        madi_vm_raise_cstr(vm,
                           "%s has to be a Boolean and not %s, since its name ends with ?",
                           name,
                           madi_check_describe_check(check));

    return check;
}

// How specific a check is, which decides the case of a function that's tried first
int madi_check_distance(madi_obj_t *check) {
    if (MADI_OBJ_IS_LIMIT(check)) {
        if (LIMIT(check)->base != NULL) {
            int distance = madi_check_distance(LIMIT(check)->base);
            return distance > 1 ? distance - 1 : 1;
        }

        if (LIMIT(check)->values != NULL)
            return madi_obj_is_a(VEC_AT_PTR(MADI_SEQ_DATA(LIMIT(check)->values), 0), MADI_VM_OF(check)->t_obj);

        if (LIMIT(check)->item != NULL)
            return madi_obj_is_a(LIMIT(check)->holder, MADI_VM_OF(check)->t_obj) +
                   madi_check_distance(LIMIT(check)->item) +
                   (LIMIT(check)->key != NULL ? madi_check_distance(LIMIT(check)->key) : 0);

        if (LIMIT(check)->holder != NULL)
            return madi_check_distance(LIMIT(check)->holder) + 1;
    }

    return madi_obj_is_a(check, MADI_VM_OF(check)->t_obj);
}

// Something that values can be made from, unlike 5 or a function
bool madi_check_is_type(madi_obj_t *v) {
    madi_vm_t *vm = MADI_VM_OF(v);

    if (v == vm->t_nil || MADI_OBJ_IS_INSTANCE(v))
        return false;

    return MADI_OBJ_IS_LIMIT(v) || MADI_OBJ_OWNS_VIEW(v) || madi_obj_get_slot(v, MADI_OBJ(vm->str_type)) != NULL;
}

// Fields
static struct madi_field *get_field(madi_obj_t *type, madi_obj_t *name) {
    for (int i = 0; i < SHAPE(type)->field_count; i++) {
        struct madi_field *field = &SHAPE(type)->fields[i];

        if (VEC_EQ(MADI_SEQ_DATA(field->name), MADI_SEQ_DATA(name)))
            return field;
    }

    return NULL;
}

bool madi_record_has_field(madi_obj_t *type, madi_obj_t *name) {
    return get_field(type, name) != NULL;
}

// Returns what the field accepts, or NULL if the type doesn't have it
madi_obj_t *madi_record_get_check(madi_obj_t *type, madi_obj_t *name) {
    struct madi_field *field = get_field(type, name);
    return field != NULL ? field->check : NULL;
}

// Returns one of the older names of a field, or NULL if there are no more
madi_str_t *madi_record_get_former(madi_obj_t *type, madi_str_t *name, int at) {
    struct madi_shape *shape = SHAPE(type);

    for (int i = 0; i < shape->former_count; i++) {
        if (is_same_text(shape->formers[i].name, name) && at-- == 0)
            return shape->formers[i].key;
    }

    return NULL;
}

static bool has_data(madi_obj_t *whole, madi_obj_t *more, madi_str_t *key) {
    if (!MADI_OBJ_IS_RECORD(whole))
        return madi_map_get(MADI_MAP(whole), MADI_OBJ(key)) != NULL;

    return madi_obj_get_slot(whole, MADI_OBJ(key)) != NULL ||
           (more != NULL && madi_obj_get_slot(more, MADI_OBJ(key)) != NULL);
}

// The name that the data has for a field, which is an older one if that's what is there
static madi_obj_t *get_key(madi_obj_t *whole, madi_obj_t *more, madi_obj_t *type, struct madi_field *field) {
    if (SHAPE(type)->former_count > 0 && !has_data(whole, more, field->name)) {
        madi_str_t *former;

        for (int i = 0; (former = madi_record_get_former(type, field->name, i)) != NULL; i++) {
            if (has_data(whole, more, former))
                return MADI_OBJ(former);
        }
    }

    return MADI_OBJ(field->name);
}

// Counts the letters to add, remove, replace or swap
static int get_typos(madi_str_t *a, madi_str_t *b) {
    enum { MAX = 32 };
    int rows[MAX + 1][MAX + 1], a_length = VEC_COUNT(MADI_SEQ_DATA(a)), b_length = VEC_COUNT(MADI_SEQ_DATA(b));

    if (a_length > MAX || b_length > MAX)
        return INT_MAX;

    for (int i = 0; i <= a_length; i++) {
        for (int j = 0; j <= b_length; j++) {
            if (i == 0 || j == 0) {
                rows[i][j] = i + j;
                continue;
            }

            uint32_t ac = vec_str_get(MADI_SEQ_DATA(a), i - 1), bc = vec_str_get(MADI_SEQ_DATA(b), j - 1);
            int best = rows[i - 1][j - 1] + (ac != bc);

            if (rows[i - 1][j] + 1 < best)
                best = rows[i - 1][j] + 1;

            if (rows[i][j - 1] + 1 < best)
                best = rows[i][j - 1] + 1;

            if (i > 1 && j > 1 && ac == vec_str_get(MADI_SEQ_DATA(b), j - 2) &&
                vec_str_get(MADI_SEQ_DATA(a), i - 2) == bc && rows[i - 2][j - 2] + 1 < best)
                best = rows[i - 2][j - 2] + 1;

            rows[i][j] = best;
        }
    }

    return rows[a_length][b_length];
}

// Such as the _items of a Set, which only the type itself can use
static bool is_private_name(madi_str_t *name) {
    return vec_str_get(MADI_SEQ_DATA(name), 0) == '_';
}

static madi_str_t *explain_no_field(madi_obj_t *type, madi_str_t *name) {
    struct madi_shape *shape = SHAPE(type);
    madi_str_t *result = madi_str_new(MADI_VM_OF(type)), *nearest = NULL;
    vec_t *text = MADI_SEQ_DATA(result);
    int fewest = VEC_COUNT(MADI_SEQ_DATA(name)) > 4 ? 3 : 2;

    int shown = 0;

    for (int i = 0; i < shape->field_count; i++) {
        if (is_private_name(shape->fields[i].name) && !is_private_name(name))
            continue;

        shown++;
        int typos = get_typos(name, shape->fields[i].name);

        // Every one letter name is a single typo from the others
        if (typos < fewest && typos < VEC_COUNT(MADI_SEQ_DATA(name))) {
            fewest = typos;
            nearest = shape->fields[i].name;
        }
    }

    add_str(text, get_name(type));
    add_cstr(text, " has no ");
    add_str(text, name);

    if (nearest != NULL) {
        add_cstr(text, ". Did you mean ");
        add_str(text, nearest);
        add_cstr(text, "?");

    } else if (shown > 0) {
        const char *between = ". It has ";

        for (int i = 0; i < shape->field_count; i++) {
            if (is_private_name(shape->fields[i].name) && !is_private_name(name))
                continue;

            add_cstr(text, between);
            add_str(text, shape->fields[i].name);
            between = ", ";
        }
    }

    return result;
}

void madi_record_raise_no_field(madi_obj_t *self, madi_str_t *name) {
    madi_vm_raise_cstr(MADI_VM, "%s", explain_no_field(madi_obj_parent(self), name));
}

// Finding mistakes before the code runs
// In p.x = 1 the field is the first argument
static bool is_assign(madi_instr_t *member) {
    return vec_str_cmp_cstr(MADI_SEQ_DATA(member->v), "=") == 0 && member->next != NULL && member->next->v != NULL &&
           MADI_INSTR(member->next->v)->type == MADI_INSTR_TYPE_STR;
}

static bool has_member(madi_obj_t *type, madi_instr_t *member) {
    if (is_assign(member))
        return get_field(type, MADI_INSTR(member->next->v)->v) != NULL;

    return get_field(type, member->v) != NULL || madi_obj_find_member(type, member->v, NULL) != NULL;
}

static madi_str_t *get_member_name(madi_instr_t *member) {
    return MADI_STR(is_assign(member) ? MADI_INSTR(member->next->v)->v : member->v);
}

static bool is_define(madi_instr_t *instr) {
    return instr->type == MADI_INSTR_TYPE_SCOPE_MSG && instr->next != NULL &&
           instr->next->type == MADI_INSTR_TYPE_APPLY && instr->next->v != NULL &&
           MADI_INSTR(instr->next->v)->type == MADI_INSTR_TYPE_STR &&
           (vec_str_cmp_cstr(MADI_SEQ_DATA(instr->v), ":") == 0 ||
            vec_str_cmp_cstr(MADI_SEQ_DATA(instr->v), ":=") == 0);
}

// The names in [name, sum] := list, or NULL if it's something else
static madi_instr_t *get_pattern(madi_instr_t *instr) {
    return instr->type == MADI_INSTR_TYPE_SCOPE_MSG && instr->next != NULL &&
                   instr->next->type == MADI_INSTR_TYPE_APPLY && instr->next->v != NULL &&
                   MADI_INSTR(instr->next->v)->type == MADI_INSTR_TYPE_FUNC &&
                   vec_str_cmp_cstr(MADI_SEQ_DATA(instr->v), "[]:=") == 0
               ? MADI_LFUNC(MADI_INSTR(instr->next->v)->v)->cf.sig_def
               : NULL;
}

static bool is_argument(madi_instr_t *sig_def, madi_str_t *name) {
    for (madi_instr_t *i = sig_def; i != NULL; i = i->next) {
        if (i->type == MADI_INSTR_TYPE_SCOPE_MSG && VEC_EQ(MADI_SEQ_DATA(i->v), MADI_SEQ_DATA(name)))
            return true;

        if (is_define(i) && VEC_EQ(MADI_SEQ_DATA(MADI_INSTR(i->next->v)->v), MADI_SEQ_DATA(name)))
            return true;

        // Like in { [name, sum] | ... }
        if (i->type == MADI_INSTR_TYPE_LIST && is_argument(MADI_INSTR(i->v), name))
            return true;
    }

    return false;
}

// Whether the name means something else inside of the function
static bool is_covered(madi_lfunc_t *func, madi_str_t *name) {
    if (is_argument(func->cf.sig_def, name))
        return true;

    for (madi_instr_t *i = func->first; i != NULL; i = i->next) {
        if (is_argument(get_pattern(i), name))
            return true;

        if (is_define(i) && VEC_EQ(MADI_SEQ_DATA(MADI_INSTR(i->next->v)->v), MADI_SEQ_DATA(name)))
            return true;
    }

    return false;
}

static void check_code(madi_instr_t *instr, madi_str_t *name, madi_obj_t *type, bool is_optional) {
    madi_vm_t *vm = MADI_VM_OF(type);

    for (; instr != NULL; instr = instr->next) {
        if ((instr->type == MADI_INSTR_TYPE_APPLY || instr->type == MADI_INSTR_TYPE_LIST) && instr->v != NULL)
            check_code(MADI_INSTR(instr->v), name, type, is_optional);

        else if (instr->type == MADI_INSTR_TYPE_FUNC && !is_covered(MADI_LFUNC(instr->v), name))
            check_code(MADI_LFUNC(instr->v)->first, name, type, is_optional);

        if (instr->type != MADI_INSTR_TYPE_SCOPE_MSG || !VEC_EQ(MADI_SEQ_DATA(instr->v), MADI_SEQ_DATA(name)))
            continue;

        madi_instr_t *member = instr->next;

        if (member == NULL || member->type != MADI_INSTR_TYPE_APPLY_MSG || has_member(type, member) ||
            (is_optional && madi_obj_find_slot(vm->t_nil, member->v, false, NULL) != NULL))
            continue;

        if (SHAPE(type)->is_closed)
            raise_at(vm->current_scope, member, explain_no_field(type, get_member_name(member)));

        // It can still get the method
        vec_ptr_push(SHAPE(type)->pending, madi_obj_add_ref(type, MADI_OBJ(member)));
    }
}

static void check_sigs(madi_lfunc_t *func, vec_t *sigs) {
    VEC_EACH_PTR(sigs, i, v, {
        madi_sig_t *sig = v;
        madi_obj_t *type = sig->check;
        bool is_optional = false;

        while (type != NULL && MADI_OBJ_IS_LIMIT(type)) {
            is_optional = is_optional || LIMIT(type)->base != NULL;
            type = LIMIT(type)->base != NULL        ? LIMIT(type)->base
                   : LIMIT(type)->condition != NULL ? LIMIT(type)->holder
                                                    : NULL;
        }

        if (type != NULL && !sig->is_self && MADI_OBJ_IS_DECLARED(type))
            check_code(func->first, sig->name, type, is_optional);

        if (sig->parts != NULL)
            check_sigs(func, MADI_SEQ_DATA(sig->parts));
    });
}

// Checks what the code does with arguments that have a declared type
void madi_record_check_func(madi_lfunc_t *func) {
    if (func->cf.sigs != NULL)
        check_sigs(func, func->cf.sigs);
}

// Whether some fields are only for the methods of the type, as the _items of a Set. Their names start with _
bool madi_record_has_private(madi_obj_t *type) {
    struct madi_shape *shape = SHAPE(type);

    for (int i = 0; i < shape->field_count; i++) {
        if (is_private_name(shape->fields[i].name))
            return true;
    }

    return false;
}

// Runs code as if it was in the scope, and returns its value
static madi_obj_t *run_with_self(madi_scope_t *scope, madi_instr_t *first, madi_obj_t *self) {
    madi_vm_t *vm = MADI_VM_OF(scope);
    madi_scope_t *frame = madi_scope_new(vm);

    frame->first = frame->next = first;
    frame->type = MADI_SCOPE_TYPE_APPLY;
    frame->scope = scope;
    frame->self = self;
    frame->receiver = scope->receiver;
    frame->return_to = NULL;
    frame->parent = scope;
    frame->world = scope->world;
    madi_scope_stay_in(frame, scope);
    madi_vm_do_eval_func(vm);
    return madi_scope_stack_peek(frame);
}

static madi_obj_t *run_in(madi_scope_t *scope, madi_instr_t *first) {
    return run_with_self(scope, first, scope->self);
}

// Declaring
// Returns the first name that nothing has yet, or NULL
// Whether that's the name in the arguments of a :=
static bool is_named(madi_instr_t *apply, madi_obj_t *name) {
    madi_instr_t *first = apply->v != NULL ? MADI_INSTR(apply->v) : NULL;

    return first != NULL && first->type == MADI_INSTR_TYPE_STR && is_same_text(MADI_STR(first->v), MADI_STR(name));
}

static bool defines(madi_instr_t *first, madi_obj_t *name) {
    for (madi_instr_t *i = first; i != NULL; i = i->next) {
        if (is_define(i) && is_named(i->next, name))
            return true;
    }

    return false;
}

// A program can have a type with the name of one that's there already, such as Money. So before its definition ran, the
// name is still missing. If it's the last time to look, any will do
static struct madi_slot *find_type(madi_scope_t *scope, madi_obj_t *name, bool is_last, madi_obj_t **owner) {
    struct madi_slot *slot = madi_obj_find_slot(MADI_OBJ(scope), name, true, owner);

    for (madi_scope_t *s = scope; slot != NULL && !is_last && s != NULL && MADI_OBJ(s) != *owner; s = s->parent) {
        madi_instr_t *at = s->current;

        // A file is read while it runs, so that only has the := that it's at
        if (at != NULL && at->type == MADI_INSTR_TYPE_APPLY && is_named(at, name))
            return NULL;

        if (defines(s->func != NULL && MADI_OBJ_IS_LFUNC(s->func) ? MADI_LFUNC(s->func)->first : s->first, name))
            return NULL;
    }

    return slot;
}

static madi_instr_t *find_missing(madi_scope_t *scope, madi_instr_t *instr, bool is_last) {
    madi_obj_t *owner = NULL;

    for (; instr != NULL; instr = instr->next) {
        if (instr->type == MADI_INSTR_TYPE_SCOPE_MSG && find_type(scope, instr->v, is_last, &owner) == NULL)
            return instr;

        if ((instr->type == MADI_INSTR_TYPE_APPLY || instr->type == MADI_INSTR_TYPE_LIST) && instr->v != NULL) {
            madi_instr_t *found = find_missing(scope, MADI_INSTR(instr->v), is_last);

            if (found != NULL)
                return found;
        }
    }

    return NULL;
}

static madi_instr_t *get_missing(madi_obj_t *type, struct madi_field *field) {
    if (field->origin != NULL)
        return get_missing(field->origin, get_field(field->origin, MADI_OBJ(field->name)));

    if (field->is_inferred)
        return find_missing(SHAPE(type)->block->scope, field->first, true);

    return field->call != NULL ? find_missing(SHAPE(type)->block->scope, field->call, true) : field->type;
}

static madi_str_t *explain_not_type(madi_obj_t *type, struct madi_field *field, bool is_missing) {
    madi_str_t *result = madi_str_new(MADI_VM_OF(type));
    vec_t *text = MADI_SEQ_DATA(result);

    add_str(text, field->name);
    add_cstr(text, " needs a type, ");
    add_cstr(text, is_missing ? "and there's no " : "which isn't what ");
    madi_instr_t *missing = is_missing ? get_missing(type, field) : field->type;

    add_str(text, MADI_STR(missing->v));
    add_cstr(text, is_missing ? "" : " is");
    return result;
}

// Runs the code of a type such as List(Integer)
madi_obj_t *madi_check_run(madi_scope_t *scope, madi_instr_t *first) {
    madi_obj_t *check = run_in(scope, first);

    if (!madi_check_is_type(check))
        madi_vm_raise_cstr(MADI_VM_OF(scope),
                           "After : and -> there has to be a type, and %s gives %s",
                           MADI_STR(first->v),
                           madi_check_describe(check));

    return check;
}

static madi_instr_t *find_block(madi_instr_t *i);

// What a field without a type has to be, from its default. Anything that's more than a guess has to be written
static madi_obj_t *infer_check(madi_obj_t *type, struct madi_field *field, madi_scope_t *at) {
    madi_vm_t *vm = MADI_VM_OF(type);
    madi_obj_t *v = field->value != NULL ? field->value : get_value(SHAPE(type)->block, field->first);
    bool is_float = MADI_OBJ_IS_TYPE(v, vm->t_float);

    if (v == vm->t_true || v == vm->t_false)
        return vm->t_bool;

    if (MADI_OBJ_IS_CALLABLE(v) && find_block(field->first) != NULL && field->first->type == MADI_INSTR_TYPE_SCOPE_MSG)
        raise_at(at,
                 field->type,
                 fill_in(vm,
                         "%s has to come before the type, since it makes the method %s",
                         MADI_STR(field->first->v),
                         field->name));

    if (v == vm->t_nil || MADI_OBJ_IS_FUNC(v) || MADI_OBJ_IS_LIMIT(v) ||
        (MADI_OBJ_OWNS_VIEW(v) && !MADI_OBJ_IS_INSTANCE(v)) || madi_obj_get_slot(v, MADI_OBJ(vm->str_class)) != NULL)
        raise_at(at,
                 field->type,
                 fill_in(vm,
                         MADI_OBJ_IS_FUNC(v)
                             ? "%s needs a type, as in %s : Function = ..., since its value is a function"
                             : "%s needs a type, as in %s : String?, since its value doesn't say which",
                         field->name,
                         field->name));

    if (is_float)
        return vm->t_num;

    // A type without a name is a new one every time that a function makes it, so what it's based on says more
    for (v = madi_obj_parent(v); v != vm->t_record && MADI_OBJ_IS_TYPE(v, vm->t_record); v = madi_obj_parent(v)) {
        if (v->o.slots != NULL && madi_obj_get_slot(v, MADI_OBJ(vm->str_class)) != NULL)
            break;
    }

    return v;
}

// Returns false if there's nothing with the name yet, as for a type that's in its own field
static bool find_check(madi_obj_t *type, struct madi_field *field, madi_scope_t *at, bool is_last) {
    madi_vm_t *vm = MADI_VM_OF(type);
    madi_scope_t *scope = SHAPE(type)->block->scope;

    if (field->check != NULL)
        return true;

    if (field->origin != NULL) {
        struct madi_field *same = get_field(field->origin, MADI_OBJ(field->name));

        if (!find_check(field->origin, same, at, is_last))
            return false;

        field->check = same->check;
        return true;
    }

    madi_obj_t *owner = NULL, *check;

    if (field->is_inferred) {
        if (find_missing(scope, field->first, is_last) != NULL)
            return false;

        check = infer_check(type, field, at);

    } else if (field->call != NULL) {
        if (find_missing(scope, field->call, is_last) != NULL)
            return false;

        check = madi_check_run(scope, field->call);

    } else {
        struct madi_slot *slot = find_type(scope, field->type->v, is_last, &owner);

        if (slot == NULL)
            return false;

        check = madi_obj_get_value_from_slot(owner, slot);
    }

    if (!madi_check_is_type(check))
        raise_at(at, field->type, explain_not_type(type, field, false));

    if (field->is_optional) {
        madi_limit_t *limit = LIMIT(madi_obj_alloc(vm->t_limit));

        limit->base = check;
        check = MADI_OBJ(limit);
    }

    field->check = madi_check_for_name(scope, field->name, check);
    field->value = NULL;
    return true;
}

// The type of a field can be in a file of the module that didn't run yet, or in a library that nothing used so far.
// Returns whether it's worth looking again
static bool load_missing(madi_obj_t *type, struct madi_field *field) {
    if (field->origin != NULL)
        return load_missing(field->origin, get_field(field->origin, MADI_OBJ(field->name)));

    madi_vm_t *vm = MADI_VM_OF(type);
    madi_scope_t *scope = SHAPE(type)->block->scope;
    madi_str_t *name = MADI_STR(get_missing(type, field)->v);

    return madi_vm_load_late(vm, scope, name) || madi_vm_load_library(vm, scope, name);
}

// From here on the type stays as it is, so that code can be checked against it
void madi_record_close(madi_obj_t *type) {
    madi_vm_t *vm = MADI_VM_OF(type);
    struct madi_shape *shape = SHAPE(type);
    madi_scope_t *at = vm->current_scope->caller;

    if (shape->is_closed)
        return;

    if (shape->parents != NULL)
        VEC_EACH_PTR(shape->parents, i, v, if (MADI_OBJ_IS_DECLARED(MADI_OBJ(v))) madi_record_close(v));

    madi_record_add_late(type, true);

    for (int i = 0; i < shape->field_count; i++) {
        while (!find_check(type, &shape->fields[i], at, true)) {
            if (load_missing(type, &shape->fields[i]))
                continue;

            raise_at(at, shape->fields[i].type, explain_not_type(type, &shape->fields[i], true));
        }
    }

    check_same_fields(type, at);

    VEC_EACH_PTR(shape->pending, i, v, {
        if (!has_member(type, MADI_INSTR(v)))
            raise_at(at, MADI_INSTR(v), explain_no_field(type, get_member_name(MADI_INSTR(v))));
    });

    vec_clear(shape->pending);
    shape->is_closed = true;
    madi_obj_freeze(type);

    MADI_SLOTS_EACH(type->o.slots, name, slot, {
        madi_obj_t *v = madi_obj_get_value_from_slot(type, slot);

        madi_obj_freeze(name);

        if (MADI_OBJ_IS_FUNC(v))
            madi_func_freeze(MADI_FUNC(v));

        else if (MADI_OBJ_IS_TYPE(v, vm->t_str))
            madi_obj_freeze(v);
    });
}

static noreturn void raise_not_fields(madi_scope_t *local, madi_instr_t *at) {
    madi_instr_t *args =
        at != NULL && at->next != NULL && at->next->type == MADI_INSTR_TYPE_APPLY && at->next->v != NULL
            ? MADI_INSTR(at->next->v)
            : NULL;

    if (args != NULL && args->type == MADI_INSTR_TYPE_STR &&
        (at->type == MADI_INSTR_TYPE_SCOPE_MSG || at->type == MADI_INSTR_TYPE_SELF_MSG) &&
        vec_str_cmp_cstr(MADI_SEQ_DATA(at->v), "=") == 0)
        raise_at(local->caller,
                 at,
                 fill_in(MADI_VM_OF(local),
                         at->type == MADI_INSTR_TYPE_SELF_MSG
                             ? "What a type has is made with :=, as in .%s := 5"
                             : "What a type has is made with :=, as in %s := 5, or %s : Integer = 5 with a type",
                         args->v,
                         args->v));

    raise_at(local->caller,
             at,
             madi_str_new_from_cstr(
                 MADI_VM_OF(local),
                 "A type has fields such as x : Number or x := 0, and methods such as double := { | .x * 2 }"));
}

static void check_field_name(madi_scope_t *local, madi_instr_t *at, madi_str_t *name) {
    uint32_t c = vec_str_get(MADI_SEQ_DATA(name), 0);

    if ((c < 'a' || c > 'z') && c != '_')
        raise_at(local->caller, at, fill_in(MADI_VM_OF(local), "The name of a field starts with a small letter"));
}

// Something in a type that has a value, such as count := 0, double := { | .x * 2 }, .legs := 4 or '+' += { ... }
struct madi_member {
    madi_str_t *name;
    madi_str_t *comment;
    madi_instr_t *value; // Comes after the type if it has one
    madi_instr_t *type;
    madi_instr_t *end; // What comes after it
    bool is_own;       // With a dot, so for the type itself
    bool is_case;      // With +=
    bool is_typed;
    bool is_method;    // The value is a block, or another function that's already made
    madi_obj_t *func;  // That one, or NULL
    madi_obj_t *other; // The value if it isn't a method, or NULL if nobody asked yet
};

static bool is_message(madi_instr_t *instr, enum madi_instr_type type, const char *name) {
    return instr != NULL && instr->type == type && vec_str_cmp_cstr(MADI_SEQ_DATA(instr->v), name) == 0;
}

static bool is_block(madi_instr_t *value) {
    return value->type == MADI_INSTR_TYPE_FUNC && value->next == NULL;
}

// Returns false if it's something else
static bool read_member(madi_instr_t *i, struct madi_member *self) {
    madi_instr_t *next = i->next;

    *self = (struct madi_member){.comment = i->comment, .is_own = i->type == MADI_INSTR_TYPE_SELF_MSG};

    if (next == NULL || is_rule(i) || is_word(i, "formerly"))
        return false;

    if (i->type == MADI_INSTR_TYPE_SCOPE_MSG || i->type == MADI_INSTR_TYPE_SELF_MSG) {
        if (vec_str_cmp_cstr(MADI_SEQ_DATA(i->v), ":=") == 0) {
            madi_instr_t *name = next->type == MADI_INSTR_TYPE_APPLY ? MADI_INSTR(next->v) : NULL;

            if (name == NULL || name->type != MADI_INSTR_TYPE_STR || name->next == NULL)
                return false;

            self->name = MADI_STR(name->v);
            self->value = name->next;
            self->end = next->next;

            madi_instr_t *last = self->value->next;

            while (last != NULL && (last->type == MADI_INSTR_TYPE_APPLY || last->type == MADI_INSTR_TYPE_APPLY_MSG))
                last = last->next;

            if (last != NULL) {
                self->is_typed = true;
                self->type = self->value;
                self->value = last;
            }

            self->is_method = !self->is_typed && is_block(self->value);
            return true;
        }

        self->is_case = true;

    } else if (i->type != MADI_INSTR_TYPE_STR) {
        return false;
    }

    // What's left is name += { ... } and operators, such as '+' := { ... }
    if (is_message(next, MADI_INSTR_TYPE_APPLY_MSG, "+="))
        self->is_case = true;

    else if (self->is_case || !is_message(next, MADI_INSTR_TYPE_APPLY_MSG, ":="))
        return false;

    if (next->next == NULL || next->next->type != MADI_INSTR_TYPE_APPLY || next->next->v == NULL)
        return false;

    self->name = MADI_STR(i->v);
    self->value = MADI_INSTR(next->next->v);
    self->end = next->next->next;
    self->is_method = is_block(self->value);
    return true;
}

// What comes after something in a type
static madi_instr_t *get_rest(madi_instr_t *i) {
    struct madi_member member;
    return read_member(i, &member) ? member.end : i->next != NULL ? i->next->next : NULL;
}

// The next block that a call like logged(1) { ... } gets, also in the calls inside of it. Starts after the last one
static madi_instr_t *find_block(madi_instr_t *i) {
    for (; i != NULL; i = i->next) {
        if (i->type == MADI_INSTR_TYPE_FUNC)
            return i;

        madi_instr_t *found = i->type == MADI_INSTR_TYPE_APPLY ? find_block(MADI_INSTR(i->v)) : NULL;

        if (found != NULL)
            return found;
    }

    return NULL;
}

// For blocks in a call whose result may be a method. They have a return of their own then
static void set_blocks(madi_instr_t *i, bool is_assigned) {
    for (; i != NULL; i = i->next) {
        if (i->type == MADI_INSTR_TYPE_APPLY)
            set_blocks(MADI_INSTR(i->v), is_assigned);

        else if (i->type == MADI_INSTR_TYPE_FUNC && is_assigned)
            MADI_SET_OPTION(MADI_FUNC(i->v)->cf.opts, MADI_FUNC_IS_ASSIGNED);

        else if (i->type == MADI_INSTR_TYPE_FUNC)
            MADI_CLEAR_OPTION(MADI_FUNC(i->v)->cf.opts, MADI_FUNC_IS_ASSIGNED);
    }
}

// Runs the value of something without a type. If that's a function, it's a method, as in double := logged { | .x * 2 }.
// Which object its block is about is open until it's called
static madi_obj_t *run_value(madi_obj_t *type, madi_instr_t *value, madi_scope_t *around) {
    madi_vm_t *vm = MADI_VM_OF(type);

    if (find_block(value) == NULL) {
        madi_obj_t *v = run_in(around, value);
        return MADI_OBJ_IS_CALLABLE(v) ? MADI_OBJ(madi_func_make_method(MADI_FUNC(v))) : v;
    }

    madi_open_t *open = MADI_OPEN(madi_obj_alloc(vm->t_open));
    madi_scope_t *scope = MADI_SCOPE(madi_obj_alloc(vm->t_scope));

    open->type = type;
    open->outer = madi_self_is_open(vm, around->self) ? NULL : around->self;
    scope->type = MADI_SCOPE_TYPE_RETURN;
    scope->scope = scope;
    scope->parent = around;
    scope->world = around->world;
    scope->receiver = MADI_OBJ(scope);
    scope->self = MADI_OBJ(open);
    scope->o.mark.isref = true;
    madi_scope_stay_in(scope, around);

    set_blocks(value, true);
    madi_obj_t *v = run_with_self(scope, value, around->self);

    if (MADI_OBJ_IS_CALLABLE(v))
        return MADI_OBJ(madi_func_make_method(MADI_FUNC(v)));

    set_blocks(value, false);
    return v;
}

// Whether the arguments or the result of a method have a type that isn't there yet
static bool is_sig_missing(madi_scope_t *scope, madi_instr_t *sig_def) {
    for (madi_instr_t *i = sig_def; i != NULL; i = i->next) {
        if (i->type == MADI_INSTR_TYPE_LIST && is_sig_missing(scope, MADI_INSTR(i->v)))
            return true;

        if (i->type != MADI_INSTR_TYPE_APPLY || i->v == NULL)
            continue;

        madi_instr_t *type = MADI_INSTR(i->v)->next;

        // What a default uses can come later
        if (is_message(i->prev, MADI_INSTR_TYPE_SCOPE_MSG, "[]:="))
            type = MADI_LFUNC(MADI_INSTR(i->v)->v)->cf.sig_def;

        else if (is_message(i->prev, MADI_INSTR_TYPE_SCOPE_MSG, ":="))
            type = madi_instr_get_call_end(type) != NULL ? madi_instr_copy(type, madi_instr_get_call_end(type)) : NULL;

        if (is_message(i->prev, MADI_INSTR_TYPE_SCOPE_MSG, "[]:=") ? is_sig_missing(scope, type)
                                                                   : find_missing(scope, type, false) != NULL)
            return true;
    }

    return false;
}

static bool is_missing_in_block(madi_scope_t *scope, madi_instr_t *code) {
    madi_func_t *func = MADI_FUNC(code->v);

    return is_sig_missing(scope, func->cf.sig_def) ||
           (func->cf.result_def != NULL && find_missing(scope, func->cf.result_def, false) != NULL);
}

// Same for the blocks in a call
static bool is_missing_in_call(madi_scope_t *scope, madi_instr_t *i) {
    for (; i != NULL; i = i->next) {
        if (i->type == MADI_INSTR_TYPE_FUNC
                ? is_missing_in_block(scope, i)
                : i->type == MADI_INSTR_TYPE_APPLY && is_missing_in_call(scope, MADI_INSTR(i->v)))
            return true;
    }

    return false;
}

static bool is_missing(madi_scope_t *scope, madi_instr_t *code) {
    return is_missing_in_call(scope, code) || find_missing(scope, code, false) != NULL;
}

// Same with the type of a method, as in total : Integer = { ... }
static bool is_type_missing(madi_scope_t *scope, madi_instr_t *type, madi_instr_t *code) {
    return type != NULL && find_missing(scope, madi_instr_copy(type, code), false) != NULL;
}

static void
set_member(madi_obj_t *type, madi_str_t *name, madi_obj_t *check, madi_obj_t *v, bool is_own, bool is_called) {
    if (type->o.slots == NULL)
        type->o.slots = madi_slots_alloc(MADI_VM_OF(type));

    madi_slots_detach(type->o.slots);

    struct madi_slot *slot = madi_obj_get_slot(type, MADI_OBJ(name));
    bool is_for_both = slot != NULL && MADI_SLOT_IS_FOR(slot, false) && MADI_SLOT_IS_FOR(slot, true);

    if (is_called) {
        // The function doesn't fit, but what it gives does
        bool is_about_name = check == MADI_VM_OF(type)->t_answer;

        slot = madi_obj_set_slot(type, MADI_OBJ(name), is_about_name ? check : MADI_VM_OF(type)->t_obj, v);
        slot->check = check;
        MADI_SLOT_SET_OPTION(slot, MADI_SLOT_OPTION_AUTOSEND);

    } else {
        slot = madi_obj_set_slot(type, MADI_OBJ(name), check, v);
    }

    if (!is_for_both)
        MADI_SLOT_SET_OPTION(slot, is_own ? MADI_SLOT_OPTION_OWN : MADI_SLOT_OPTION_MEMBER);
}

static madi_str_t *with_dot(madi_vm_t *vm, madi_str_t *name, bool is_own) {
    return is_own ? fill_in(vm, ".%s", name) : name;
}

// Makes the function of a method, or takes the one that's there. A case is added to what the type has, which can be
// from a parent
static void add_method(madi_obj_t *type, struct madi_late *self, madi_scope_t *scope, madi_obj_t *func) {
    madi_vm_t *vm = MADI_VM_OF(type);
    madi_obj_t *owner = NULL, *check = NULL;

    if (func == NULL)
        func = is_block(self->code) ? run_in(scope, self->code) : run_value(type, self->code, scope);

    if (!MADI_OBJ_IS_CALLABLE(func))
        madi_vm_raise_cstr(vm,
                           self->is_case ? "+= adds a case to %s, which has to be a function, not %s"
                                         : "%s would be a method, but its value is no function. It's %s",
                           with_dot(vm, self->name, self->is_own),
                           madi_check_describe(func));

    struct madi_slot *slot = self->is_own ? madi_obj_find_slot(type, MADI_OBJ(self->name), false, &owner)
                                          : madi_obj_find_member(type, MADI_OBJ(self->name), &owner);

    if (self->is_case) {
        madi_obj_t *old = slot != NULL ? madi_obj_get_value_from_slot(owner, slot) : NULL;

        if (old == NULL || !MADI_OBJ_IS_FUNC(old))
            madi_vm_raise_cstr(vm,
                               "+= adds a case, and there's no %s yet. Write := for the first one",
                               with_dot(vm, self->name, self->is_own));

        madi_func_check_new_case(MADI_FUNC(old), MADI_FUNC(func));

        // What the first one has to give, all others do too
        check = slot->check;
        func = MADI_OBJ(madi_func_combine(MADI_FUNC(old), MADI_FUNC(func)));
    }

    // Working out a type runs code, and nothing else has the function yet
    if (self->type != NULL) {
        madi_scope_stack_push(vm->current_scope, func);
        check = madi_check_run(scope, madi_instr_copy(self->type, self->code));
    }

    // Those made in C have the type of the function there
    if (self->type != NULL || check == NULL || check == vm->t_func || check == vm->t_obj)
        check = madi_check_for_name(vm->current_scope, self->name, self->type != NULL ? check : vm->t_obj);

    if (self->type != NULL && madi_check_fits(func, check))
        madi_vm_raise_cstr(vm,
                           "%s is a field with a function if its type takes one, and that type has to be there first",
                           with_dot(vm, self->name, self->is_own));

    set_member(
        type, self->name, check, madi_obj_give_type(vm->current_scope, self->name, check, func), self->is_own, true);
    slot = madi_obj_get_slot(type, MADI_OBJ(self->name));
    func = madi_obj_get_value_from_slot(type, slot);

    if (MADI_OBJ_IS_FUNC(func))
        madi_obj_name_func(slot, func, self->comment, true);
}

// Adds the methods that had to wait for a type. If it's the last time, one that's still missing is an error
void madi_record_add_late(madi_obj_t *type, bool is_last) {
    struct madi_shape *shape = SHAPE(type);
    madi_scope_t *scope = shape->block->scope;
    int i = 0;

    // They stay in order, since a case needs the function that it's for
    while (i < shape->late_count && (is_last || !(is_missing(scope, shape->late[i].code) ||
                                                  is_type_missing(scope, shape->late[i].type, shape->late[i].code)))) {
        struct madi_late late = shape->late[i++];

        add_method(type, &late, scope, NULL);
    }

    shape->late_count -= i;

    if (shape->late_count > 0 && i > 0)
        memmove(shape->late, shape->late + i, sizeof(struct madi_late) * (size_t)shape->late_count);
}

static bool is_late(madi_obj_t *type, madi_str_t *name, bool is_own) {
    for (int i = 0; i < SHAPE(type)->late_count; i++) {
        if (SHAPE(type)->late[i].is_own == is_own && is_same_text(SHAPE(type)->late[i].name, name))
            return true;
    }

    return false;
}

// Same as what the type has itself for that name, if it's for the right side
static bool has_own(madi_obj_t *type, madi_str_t *name, bool is_own) {
    struct madi_slot *slot = madi_obj_get_slot(type, MADI_OBJ(name));

    return (slot != NULL && MADI_SLOT_IS_FOR(slot, is_own)) ||
           (MADI_OBJ_IS_DECLARED(type) && is_late(type, name, is_own));
}

// The type has room for its own ones, and extend can bring more
static void push_late(struct madi_shape *shape, struct madi_late *late) {
    if (shape->late_count == shape->late_capacity) {
        shape->late_capacity = shape->late_capacity * 2 + 4;
        shape->late = mem_resize(shape->late, sizeof(struct madi_late) * (size_t)shape->late_capacity);
    }

    shape->late[shape->late_count++] = *late;
}

static void add_member(madi_obj_t *type, struct madi_member *member, madi_scope_t *local, madi_scope_t *scope) {
    madi_vm_t *vm = MADI_VM_OF(type);
    madi_str_t *name = member->name;

    if (member->is_case && !member->is_method)
        raise_at(local->caller, member->value, fill_in(vm, "+= adds a case to %s, which has to be a block", name));

    if (!member->is_case && has_own(type, name, member->is_own))
        raise_at(local->caller,
                 member->value,
                 fill_in(vm, "The type has two things named %s", with_dot(vm, name, member->is_own)));

    struct madi_slot *slot = madi_obj_get_slot(type, MADI_OBJ(name));

    // What the basics add with a dot is for both
    if (slot != NULL ? MADI_SLOT_HAS_OPTION(slot, member->is_own ? MADI_SLOT_OPTION_MEMBER : MADI_SLOT_OPTION_OWN) != 0
                     : has_own(type, name, !member->is_own))
        raise_at(local->caller,
                 member->value,
                 fill_in(vm, "The type has both %s and .%s, and a name can only be one of them", name, name));

    if (!member->is_own && MADI_OBJ_IS_DECLARED(type) && get_field(type, MADI_OBJ(name)) != NULL)
        raise_at(local->caller, member->value, fill_in(vm, "%s is a field, so it can't be a method too", name));

    if (!member->is_method) {
        madi_obj_t *check =
            member->is_typed ? madi_check_run(scope, madi_instr_copy(member->type, member->value)) : vm->t_obj;

        set_member(type,
                   name,
                   madi_check_for_name(local, name, check),
                   member->other != NULL ? member->other : run_in(scope, member->value),
                   true,
                   false);

        if (member->is_typed && check == vm->t_obj)
            MADI_SLOT_SET_OPTION(madi_obj_get_slot(type, MADI_OBJ(name)), MADI_SLOT_OPTION_KEEPS);

        return;
    }

    struct madi_late late = {.name = name,
                             .comment = member->comment,
                             .type = member->is_typed ? member->type : NULL,
                             .code = member->value,
                             .is_own = member->is_own,
                             .is_case = member->is_case};

    if (vec_str_cmp_cstr(MADI_SEQ_DATA(member->name), "init!") == 0)
        madi_vm_raise_cstr(
            MADI_VM_OF(type),
            "There is no init!. Fields go in the type, as in name : String, and code that runs for a new "
            "one goes in .new := { name | SELF { name = name } }");

    // One that can't be made yet takes its cases along
    if (MADI_OBJ_IS_DECLARED(type) && member->func == NULL &&
        (is_late(type, name, member->is_own) || is_missing(scope, member->value) ||
         is_type_missing(scope, late.type, late.code)))
        push_late(SHAPE(type), &late);
    else
        add_method(type, &late, scope, member->func);
}

// Finds out whether something without a type is a method, which it is if its value is a function. In twice := logged {
// | .x * 2 } that's for logged to say, and a field that holds a function needs its type
// With a type, a function is only a method if it doesn't fit. total : Integer = { ... } is one, and
// click : Function = { ... } is a field that has one
static void settle_typed(madi_obj_t *type, struct madi_member *self, madi_scope_t *scope) {
    madi_vm_t *vm = MADI_VM_OF(type);
    madi_instr_t *value = self->value, *of, *missing;
    bool is_call = value->type == MADI_INSTR_TYPE_SCOPE_MSG && value->next != NULL &&
                   value->next->type == MADI_INSTR_TYPE_APPLY && value->next->next == NULL && find_block(value) != NULL,
         is_got = value->type == MADI_INSTR_TYPE_SCOPE_MSG && value->next == NULL &&
                  MADI_HAS_OPTION(value->opts, MADI_INSTR_IS_GET);

    if (!is_block(value) && !is_call && !is_got)
        return;

    // Loading something runs code, and nothing keeps the copy while that runs
    for (bool is_loaded = true; is_loaded;) {
        of = madi_instr_copy(self->type, value);
        missing = find_missing(scope, of, true);
        madi_str_t *name = missing != NULL ? MADI_STR(missing->v) : NULL;
        is_loaded = name != NULL && (madi_vm_load_late(vm, scope, name) || madi_vm_load_library(vm, scope, name));
    }

    of = madi_instr_copy(self->type, value);

    // One that comes later is a type of its own, and no function fits those
    if (find_missing(scope, of, false) != NULL) {
        self->is_method = is_block(value);
        return;
    }

    if (!is_block(value) && find_missing(scope, value, false) != NULL)
        return;

    madi_obj_t *check = madi_check_run(scope, of);

    if (!is_got && madi_check_fits(is_call ? find_block(value)->v : MADI_OBJ(value->v), check))
        return;

    if (is_block(value)) {
        self->is_method = true;
        return;
    }

    madi_scope_stack_push(vm->current_scope, check);
    madi_obj_t *v = run_value(type, value, scope);

    if (!MADI_OBJ_IS_CALLABLE(v) || madi_task_of(v) != NULL || madi_check_fits(v, check))
        return;

    madi_scope_stack_push(vm->current_scope, v);

    self->func = v;
    self->is_method = true;
}

static void settle_member(madi_obj_t *type, struct madi_member *self, madi_scope_t *scope) {
    madi_vm_t *vm = MADI_VM_OF(type);
    madi_instr_t *value = self->value, *missing;
    bool is_literal =
        value->next == NULL && (value->type == MADI_INSTR_TYPE_NUM || value->type == MADI_INSTR_TYPE_STR ||
                                value->type == MADI_INSTR_TYPE_CHAR);

    if (self->is_typed && !is_literal)
        settle_typed(type, self, scope);

    if (self->is_method || self->is_typed || is_literal)
        return;

    if (self->is_case) {
        self->is_method = true;
        return;
    }

    if (find_block(value) != NULL) {
        // It can be in another file of the module
        while ((missing = find_missing(scope, value, true)) != NULL &&
               madi_vm_load_late(vm, scope, MADI_STR(missing->v)))
            ;

        // The block needs a type that isn't there yet, such as this one
        if (missing == NULL && is_missing_in_call(scope, value)) {
            self->is_method = true;
            return;
        }
    }

    // What a field starts with can use something that comes later
    if (!self->is_own && find_missing(scope, value, false) != NULL)
        return;

    madi_obj_t *v = run_value(type, value, scope);

    if (MADI_OBJ_IS_CALLABLE(v) && madi_task_of(v) == NULL) {
        self->func = v;
        self->is_method = true;

    } else {
        self->other = v;
    }
}

// Only asked for the basics of the library. With a dot anywhere in extend, everything there is for the type and for
// what's made from it, and names without one are variables in the block
bool madi_record_is_members(madi_obj_t *self, madi_lfunc_t *block) {
    struct madi_member member;
    bool has_any = false;

    if (!MADI_OBJ_IS_ITSELF(self) || block->cf.sig_def != NULL)
        return false;

    for (madi_instr_t *i = block->first; i != NULL; i = member.end) {
        if (i->type == MADI_INSTR_TYPE_SCOPE_MSG && is_define(i) && !read_member(i, &member))
            return true;

        if (!read_member(i, &member) || member.is_own)
            return false;

        has_any = true;
    }

    return has_any;
}

// Whether the block itself makes what += adds a case to, which nobody uses yet
static bool is_made_before(madi_lfunc_t *block, madi_instr_t *end, struct madi_member *of) {
    struct madi_member member;

    for (madi_instr_t *i = block->first; i != end && read_member(i, &member); i = member.end) {
        if (!member.is_case && member.is_own == of->is_own && is_same_text(member.name, of->name))
            return true;
    }

    return false;
}

// Only adds what isn't there yet, so that nobody can change what + does for everyone else
void madi_record_extend(madi_obj_t *self, madi_lfunc_t *block, madi_scope_t *local) {
    madi_vm_t *vm = MADI_VM_OF(self);
    struct madi_member member;

    madi_coverage_add_fields(vm, block->first);

    for (madi_instr_t *i = block->first; i != NULL; i = member.end) {
        bool is_member = read_member(i, &member);

        if (is_member)
            settle_member(self, &member, block->scope);

        if (!is_member || (!member.is_method && !member.is_own))
            raise_at(local->caller,
                     i,
                     fill_in(vm,
                             "extend can only add methods, since every %s that's already there would lack a field",
                             get_name(self)));

        madi_obj_t *owner = NULL;
        struct madi_slot *slot = member.is_own ? madi_obj_find_slot(self, MADI_OBJ(member.name), false, &owner)
                                               : madi_obj_find_member(self, MADI_OBJ(member.name), &owner);

        // Every type of your own can have another to_string than the one from Object
        bool is_default = MADI_OBJ_IS_DECLARED(self) && (owner == vm->t_obj || owner == vm->t_record);

        if (slot != NULL && !vm->is_loading && !is_default) {
            madi_obj_t *old = madi_obj_get_value_from_slot(owner, slot);

            if (!member.is_case)
                raise_at(local->caller,
                         member.value,
                         fill_in(vm, "%s already has %s, and extend can't replace it", get_name(self), member.name));

            if (member.func == NULL)
                member.func = is_block(member.value) ? run_in(block->scope, member.value)
                                                     : run_value(self, member.value, block->scope);

            if (MADI_OBJ_IS_FUNC(old) && !is_made_before(block, i, &member) && MADI_OBJ_IS_CALLABLE(member.func) &&
                madi_func_overlaps(MADI_FUNC(old), MADI_FUNC(member.func)))
                raise_at(local->caller,
                         member.value,
                         fill_in(vm,
                                 "%s already has %s for these arguments, and extend can't replace it",
                                 get_name(self),
                                 member.name));
        }

        add_member(self, &member, local, block->scope);
    }
}

static void raise_is_method(madi_obj_t *type, madi_str_t *name) {
    madi_vm_t *vm = MADI_VM_OF(type);

    madi_vm_raise_cstr(
        vm,
        "%s is a method of %s, and can't change. A field with a block needs its type, as in %s : Function",
        name,
        get_name(type),
        name);
}

// For something like rex.bark = { | 'meow' }
void madi_record_check_method(madi_obj_t *self, madi_str_t *name) {
    madi_obj_t *type = madi_obj_parent(self);
    struct madi_slot *slot = madi_obj_find_member(type, MADI_OBJ(name), NULL);

    if (slot != NULL && MADI_SLOT_HAS_OPTION(slot, MADI_SLOT_OPTION_MEMBER))
        raise_is_method(type, name);
}

// The type that the field comes from
static madi_obj_t *get_home(madi_obj_t *type, struct madi_field *field) {
    while (field->origin != NULL && MADI_OBJ_IS_DECLARED(field->origin)) {
        type = field->origin;
        field = get_field(type, MADI_OBJ(field->name));
    }

    return type;
}

// The type that says what the name is, or NULL if it isn't from a type with fields
static madi_obj_t *find_home(madi_obj_t *self, madi_obj_t *name) {
    madi_obj_t *type = MADI_OBJ_IS_INSTANCE(self) ? madi_obj_parent(self) : self, *owner = NULL;

    if (!MADI_OBJ_IS_DECLARED(type))
        return NULL;

    struct madi_field *field = type != self ? get_field(type, name) : NULL;

    if (field != NULL)
        return get_home(type, field);

    struct madi_slot *slot =
        type != self ? madi_obj_find_member(type, name, &owner) : madi_obj_find_slot(self, name, false, &owner);

    // Without the option it's something that Madi knows about every type, such as _CLASS
    return slot != NULL && owner != MADI_VM->t_record && MADI_OBJ_IS_DECLARED(owner) &&
                   MADI_SLOT_HAS_OPTION(slot, MADI_SLOT_OPTION_MEMBER | MADI_SLOT_OPTION_OWN)
               ? owner
               : NULL;
}

// What to write instead of names that programs used before
static const char *get_instead(madi_str_t *name) {
    static const struct {
        const char *name, *instead;
    } names[] = {
        {"_CLASS", "type_name"},
        {"_id", "id"},
        {"_retrieve", "get(name)"},
        {"_slots", "names"},
    };

    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        if (vec_str_cmp_cstr(MADI_SEQ_DATA(name), names[i].name) == 0)
            return names[i].instead;
    }

    return NULL;
}

// Whether it's one of the names that Madi has for itself. Those that a program adds with extend aren't
static bool is_from_madi(madi_obj_t *self, madi_str_t *name) {
    madi_obj_t *owner = NULL;

    if (MADI_OBJ_IS_SCOPE(self) && madi_obj_get_slot(self, MADI_OBJ(name)) != NULL)
        return false;

    struct madi_slot *slot = madi_obj_find_slot(self, MADI_OBJ(name), false, &owner);

    // What a program writes as String? asks for _maybe
    if (slot == NULL || vec_str_cmp_cstr(MADI_SEQ_DATA(name), "_maybe") == 0)
        return false;

    madi_obj_t *v = madi_obj_get_value_from_slot(owner, slot);

    if (MADI_OBJ_IS_LFUNC(v))
        return MADI_LFUNC(v)->scope->origin != MADI_ORIGIN_PROGRAM;

    return MADI_OBJ_IS_CALLABLE(v) || get_instead(name) != NULL;
}

// Older recordings could use them too
static bool can_look_inside(madi_scope_t *scope) {
    madi_scope_t *world = scope->world;

    if (world != NULL && (world->has_loose_text || world->has_loose_marks || world->has_loose_methods))
        return true;

    // What's around the code can't say it for the program that it loads, such as a command
    scope = scope->scope;

    while (scope != NULL && !scope->is_code)
        scope = scope->parent;

    return scope != NULL && scope->looks_inside;
}

// Names that start with _ are only for what's written in the type, and in those that come from it. The library looks
// inside of everything, such as to show it
bool madi_record_is_private(madi_scope_t *scope, madi_obj_t *self, madi_str_t *name) {
    if (scope->origin != MADI_ORIGIN_PROGRAM || !is_private_name(name))
        return false;

    madi_obj_t *home = find_home(self, MADI_OBJ(name));

    if (home == NULL)
        return is_from_madi(self, name) && !can_look_inside(scope);

    return scope->self == NULL || !madi_obj_is_a(scope->self, home);
}

static noreturn void raise_private(madi_obj_t *self, madi_str_t *name) {
    madi_vm_t *vm = MADI_VM_OF(self);
    madi_obj_t *home = find_home(self, MADI_OBJ(name));

    if (home != NULL)
        madi_vm_raise_cstr(vm, "%s is private to %s", name, get_name(home));

    const char *instead = get_instead(name);

    if (instead == NULL)
        madi_vm_raise_cstr(vm, "%s is private to Madi", name);

    madi_vm_raise_cstr(
        vm, "%s is private to Madi. Write Mirror.of(value).%s", name, madi_str_new_from_cstr(vm, instead));
}

void madi_record_check_private(madi_scope_t *scope, madi_obj_t *self, madi_str_t *name) {
    if (madi_record_is_private(scope, self, name))
        raise_private(self, name);
}

// Raises if it's there, but only for the type, or only for what's made from it
void madi_record_check_side(madi_obj_t *self, madi_str_t *name) {
    madi_vm_t *vm = MADI_VM_OF(self);
    bool is_itself = MADI_OBJ_IS_ITSELF(self);
    madi_obj_t *owner = self;
    struct madi_lookup lookup;
    bool is_there = is_itself && MADI_OBJ_IS_DECLARED(self) && get_field(self, MADI_OBJ(name)) != NULL;

    if (MADI_OBJ_IS_SCOPE(self))
        return;

    madi_lookup_init(&lookup, self, false, false);

    for (madi_obj_t *at = self; at != NULL && !is_there; at = madi_lookup_next(&lookup)) {
        struct madi_slot *slot = madi_obj_get_slot(at, MADI_OBJ(name));

        owner = at;
        is_there = slot != NULL && !MADI_SLOT_IS_FOR(slot, is_itself);
    }

    if (!is_there)
        return;

    if (!is_itself)
        madi_vm_raise_cstr(vm, "%s is for %s itself, so write %s.%s", name, get_name(owner), get_name(owner), name);

    madi_str_t *kind = madi_str_new(vm);

    add_kind(MADI_SEQ_DATA(kind), self);
    madi_vm_raise_cstr(vm, "%s is for %s, not for %s itself", name, kind, get_name(self));
}

// Reads x : Number, x : Number? or x : Number = 0
static struct madi_field read_field(madi_scope_t *local, madi_instr_t *instr) {
    struct madi_member member;

    if (!is_define(instr))
        raise_not_fields(local, instr);

    struct madi_field field = {.name = MADI_STR(MADI_INSTR(instr->next->v)->v)};

    // Like count := 0
    if (read_member(instr, &member) && !member.is_typed) {
        check_field_name(local, instr, field.name);
        field.type = field.first = member.value;
        field.is_inferred = true;
        return field;
    }

    bool has_default = vec_str_cmp_cstr(MADI_SEQ_DATA(instr->v), ":=") == 0;

    field.type = MADI_INSTR(instr->next->v)->next;

    if (field.type == NULL || field.type->type != MADI_INSTR_TYPE_SCOPE_MSG)
        raise_not_fields(local, instr);

    madi_instr_t *rest = field.type->next;

    if (madi_instr_is_call(field.type)) {
        rest = madi_instr_get_call_end(field.type);
        madi_instr_t *last = field.type;

        while (last->next != rest)
            last = last->next;

        // The ? goes with the field, which can be left out then
        field.is_optional =
            last->type == MADI_INSTR_TYPE_APPLY_MSG && vec_str_cmp_cstr(MADI_SEQ_DATA(last->v), "_maybe") == 0;
        last = field.is_optional ? last : rest;

        if (last != field.type->next)
            field.call = madi_instr_copy(field.type, last);
    }

    if ((rest != NULL) != has_default ||
        (rest != NULL && (rest->type == MADI_INSTR_TYPE_APPLY_MSG || rest->type == MADI_INSTR_TYPE_APPLY)))
        raise_not_fields(local, instr);

    check_field_name(local, instr, field.name);
    field.first = rest;
    return field;
}

static bool is_rule(madi_instr_t *instr) {
    return instr->type == MADI_INSTR_TYPE_SCOPE_MSG && vec_str_cmp_cstr(MADI_SEQ_DATA(instr->v), "always") == 0;
}

// Reads always('ends after it starts') { end >= start }
static struct madi_rule read_rule(madi_scope_t *local, madi_obj_t *type, madi_instr_t *instr) {
    madi_vm_t *vm = MADI_VM_OF(type);
    madi_instr_t *apply = instr->next;
    madi_instr_t *text = apply != NULL && apply->type == MADI_INSTR_TYPE_APPLY ? MADI_INSTR(apply->v) : NULL;
    madi_instr_t *block = text != NULL ? text->next : NULL;

    if (block == NULL || text->type != MADI_INSTR_TYPE_STR || VEC_COUNT(MADI_SEQ_DATA(text->v)) == 0 ||
        block->type != MADI_INSTR_TYPE_FUNC || block->next != NULL || MADI_FUNC(block->v)->cf.sig_def != NULL ||
        MADI_FUNC(block->v)->cf.result_def != NULL)
        raise_at(local->caller,
                 instr,
                 madi_str_new_from_cstr(vm, "A rule has a text and a block, as in always('x is small') { x < 9 }"));

    madi_lfunc_t *func = madi_lfunc_new_from_code(MADI_LFUNC(block->v));

    func->scope = SHAPE(type)->block->scope;

    // A return ends the rule, and not what's around the type
    MADI_SET_OPTION(func->cf.opts, MADI_FUNC_IS_ASSIGNED);
    return (struct madi_rule){.text = MADI_STR(text->v), .func = MADI_FUNC(func)};
}

static bool is_word(madi_instr_t *instr, const char *word) {
    return instr->type == MADI_INSTR_TYPE_SCOPE_MSG && vec_str_cmp_cstr(MADI_SEQ_DATA(instr->v), word) == 0;
}

// Reads formerly('name') { first_name }
static struct madi_former read_former(madi_scope_t *local, madi_obj_t *type, madi_instr_t *instr) {
    madi_vm_t *vm = MADI_VM_OF(type);
    madi_instr_t *apply = instr->next;
    madi_instr_t *text = apply != NULL && apply->type == MADI_INSTR_TYPE_APPLY ? MADI_INSTR(apply->v) : NULL;
    madi_instr_t *block = text != NULL ? text->next : NULL, *now = NULL;

    if (block != NULL && text->type == MADI_INSTR_TYPE_STR && VEC_COUNT(MADI_SEQ_DATA(text->v)) > 0 &&
        block->type == MADI_INSTR_TYPE_FUNC && block->next == NULL && MADI_FUNC(block->v)->cf.sig_def == NULL)
        now = MADI_LFUNC(block->v)->first;

    if (now == NULL || now->type != MADI_INSTR_TYPE_SCOPE_MSG || now->next != NULL)
        raise_at(local->caller,
                 instr,
                 fill_in(vm, "In a type, formerly has the old name and the field, as in formerly('name') { title }"));

    return (struct madi_former){
        .key = MADI_STR(
            madi_obj_add_ref(type, MADI_OBJ(madi_str_share_name(MADI_STR(madi_obj_clone(MADI_OBJ(text->v))))))),
        .name = MADI_STR(now->v),
    };
}

// The fields can come after what they were formerly
static void check_formers(madi_scope_t *local, madi_obj_t *type) {
    madi_vm_t *vm = MADI_VM_OF(type);
    struct madi_shape *shape = SHAPE(type);

    for (int i = 0; i < shape->former_count; i++) {
        struct madi_former *former = &shape->formers[i];
        struct madi_field *field = get_field(type, MADI_OBJ(former->name));
        bool is_taken = get_field(type, MADI_OBJ(former->key)) != NULL;

        if (field == NULL)
            raise_at(local->caller,
                     shape->block->first,
                     fill_in(vm, "%s was formerly %s, but it isn't a field here", former->name, former->key));

        for (int j = 0; j < i; j++) {
            if (is_same_text(shape->formers[j].key, former->key))
                is_taken = true;
        }

        if (is_taken)
            raise_at(local->caller,
                     shape->block->first,
                     fill_in(vm,
                             "%s can't be what %s was formerly, since the type has that name for something else",
                             former->key,
                             former->name));
    }
}

// Parents
static void check_parent(madi_obj_t *parent) {
    madi_vm_t *vm = MADI_VM_OF(parent);

    if (!madi_check_is_type(parent) || MADI_OBJ_IS_LIMIT(parent))
        madi_vm_raise_cstr(vm,
                           "What's in the parentheses of type has to be other types, as in type(Animal) { }, not %s",
                           madi_check_describe(parent));

    if (!MADI_OBJ_IS_DECLARED(parent) && parent->o.view->size > sizeof(madi_obj_t))
        madi_vm_raise_cstr(vm, "A type can't come from %s, which is made in C", get_name(parent));
}

static madi_str_t *get_origin(madi_obj_t *type, struct madi_field *field) {
    return get_name(field->origin != NULL ? field->origin : type);
}

static noreturn void raise_other_type(
    madi_obj_t *type, struct madi_field *field, madi_obj_t *parent, struct madi_field *other, madi_scope_t *at) {
    raise_at(at,
             SHAPE(type)->block->first,
             fill_in(MADI_VM_OF(type),
                     "%s is %s in %s, and %s in %s",
                     field->name,
                     madi_check_describe_check(field->check),
                     field->origin != NULL ? get_origin(type, field)
                                           : madi_str_new_from_cstr(MADI_VM_OF(type), "the new type"),
                     madi_check_describe_check(other->check),
                     get_origin(parent, other)));
}

// The same field can come from more than one place, but then it has to be the same everywhere. What isn't known yet
// gets another turn when the type closes
static void check_same_fields(madi_obj_t *type, madi_scope_t *at) {
    if (SHAPE(type)->parents == NULL)
        return;

    for (int i = 0; i < VEC_COUNT(SHAPE(type)->parents); i++) {
        madi_obj_t *parent = VEC_AT_PTR(SHAPE(type)->parents, i);

        for (int j = 0; MADI_OBJ_IS_DECLARED(parent) && j < SHAPE(parent)->field_count; j++) {
            struct madi_field *other = &SHAPE(parent)->fields[j];
            struct madi_field *field = get_field(type, MADI_OBJ(other->name));

            if (field->check != NULL && other->check != NULL && !madi_check_is_same(field->check, other->check))
                raise_other_type(type, field, parent, other, at);
        }
    }
}

static bool is_same_default(madi_instr_t *a, madi_instr_t *b) {
    if (a == b)
        return true;

    return a->next == NULL && b->next == NULL && a->type == b->type &&
           ((a->type == MADI_INSTR_TYPE_LIST && a->v == NULL && b->v == NULL) ||
            ((a->type == MADI_INSTR_TYPE_STR || a->type == MADI_INSTR_TYPE_NUM || a->type == MADI_INSTR_TYPE_CHAR) &&
             madi_func_is_match(a->v, b->v)));
}

static bool has_member_named(madi_instr_t *first, madi_str_t *name) {
    for (madi_instr_t *i = first; i != NULL; i = get_rest(i)) {
        if (is_define(i) && is_same_text(MADI_STR(MADI_INSTR(i->next->v)->v), name))
            return true;
    }

    return false;
}

static void add_parent_fields(madi_obj_t *type, madi_obj_t *parent, madi_scope_t *local) {
    madi_vm_t *vm = MADI_VM_OF(type);
    struct madi_shape *shape = SHAPE(type), *from = SHAPE(parent);

    for (int i = 0; i < from->field_count; i++) {
        struct madi_field field = from->fields[i], *same = get_field(type, MADI_OBJ(field.name));

        field.hold = NULL;
        field.origin = field.origin != NULL ? field.origin : parent;
        madi_obj_add_ref(type, field.origin);

        if (same == NULL) {
            shape->fields[shape->field_count++] = field;
            continue;
        }

        if (same->origin == field.origin || field.first == NULL)
            continue;

        if (same->first != NULL && !is_same_default(same->first, field.first) &&
            !has_member_named(shape->block->first, field.name))
            raise_at(local->caller,
                     shape->block->first,
                     fill_in(vm,
                             "%s has another default in %s than in %s, so the new type needs its own",
                             field.name,
                             get_name(same->origin),
                             get_name(field.origin)));

        *same = field;
    }

    for (int i = 0; i < from->rule_count; i++) {
        bool is_there = false;

        for (int j = 0; j < shape->rule_count; j++)
            is_there = is_there || shape->rules[j].func == from->rules[i].func;

        if (!is_there)
            shape->rules[shape->rule_count++] = from->rules[i];
    }

    for (int i = 0; i < from->former_count; i++) {
        bool is_there = false;

        for (int j = 0; j < shape->former_count; j++)
            is_there = is_there || shape->formers[j].key == from->formers[i].key;

        if (!is_there)
            shape->formers[shape->former_count++] = from->formers[i];
    }
}

static madi_obj_t *maybe(madi_obj_t *check) {
    madi_obj_t *limit = madi_obj_alloc(MADI_VM_OF(check)->t_limit);

    LIMIT(limit)->base = madi_obj_add_ref(limit, check);
    return limit;
}

static void add_error_field(madi_obj_t *type, const char *name, madi_obj_t *check) {
    madi_vm_t *vm = MADI_VM_OF(type);
    madi_obj_t *text = MADI_OBJ(madi_str_share_name(madi_str_new_from_cstr(vm, name)));

    if (get_field(type, text) != NULL)
        return;

    SHAPE(type)->fields[SHAPE(type)->field_count++] =
        (struct madi_field){.name = MADI_STR(madi_obj_add_ref(type, text)),
                            .check = madi_obj_add_ref(type, check),
                            .origin = vm->t_err,
                            .is_optional = check != vm->t_str};
}

static void set_parents(madi_obj_t *type, madi_scope_t *local, int count) {
    madi_vm_t *vm = MADI_VM_OF(type);
    vec_t *parents = vec_ptr_alloc();
    bool has_record = false;

    SHAPE(type)->parents = vec_ptr_alloc();

    for (int i = 0; i < count; i++) {
        madi_obj_t *parent = madi_obj_add_ref(type, MADI_ARG(i));

        vec_ptr_push(SHAPE(type)->parents, parent);
        vec_ptr_push(parents, parent);
        has_record = has_record || MADI_OBJ_IS_DECLARED(parent);
    }

    if (!has_record)
        vec_ptr_push(parents, vm->t_record);

    madi_obj_set_parents(type, parents);

    for (int i = 0; i < count; i++) {
        madi_obj_t *parent = MADI_ARG(i);

        if (MADI_OBJ_IS_DECLARED(parent))
            add_parent_fields(type, parent, local);

        // Errors are made in C, without a declaration. Reading data says which field or line one is about
        else if (madi_obj_is_a(parent, vm->t_err)) {
            add_error_field(type, "message", vm->t_str);
            add_error_field(type, "field", maybe(vm->t_str));
            add_error_field(type, "line", maybe(vm->t_int));
        }
    }
}

// A field of its own can't be a method of a parent, and the other way around
static void check_new_field(madi_obj_t *type, struct madi_field *field, madi_scope_t *local, madi_instr_t *at) {
    madi_obj_t *owner = NULL;
    struct madi_slot *slot = madi_obj_find_member(type, MADI_OBJ(field->name), &owner);

    if (has_own(type, field->name, false))
        raise_at(
            local->caller, at, fill_in(MADI_VM_OF(type), "%s is a method, so it can't be a field too", field->name));

    if (slot != NULL && MADI_SLOT_HAS_OPTION(slot, MADI_SLOT_OPTION_MEMBER))
        raise_at(
            local->caller,
            at,
            fill_in(MADI_VM_OF(type), "%s is a method of %s, so it can't be a field", field->name, get_name(owner)));
}

// Whether something between both and the type already says which one it is
static bool
is_settled(madi_obj_t *type, vec_t *ancestors, madi_obj_t *a, madi_obj_t *b, madi_str_t *name, bool is_own) {
    VEC_EACH_PTR(ancestors, i, v, {
        madi_obj_t *at = v;

        if ((at == type || (at != a && at != b && madi_obj_is_a(at, a) && madi_obj_is_a(at, b))) &&
            has_own(at, name, is_own))
            return true;
    });

    return false;
}

static void check_pair(madi_obj_t *type, vec_t *ancestors, madi_obj_t *a, madi_obj_t *b, madi_scope_t *local) {
    madi_vm_t *vm = MADI_VM_OF(type);

    // Everything has what these do, until it has its own
    if (a == vm->t_record || a == vm->t_obj || b == vm->t_record || b == vm->t_obj)
        return;

    if (a->o.slots == NULL || b->o.slots == NULL || madi_obj_is_a(a, b) || madi_obj_is_a(b, a))
        return;

    MADI_SLOTS_EACH(a->o.slots, name, slot, {
        struct madi_slot *other = madi_obj_get_slot(b, name);

        if (other == NULL || madi_obj_key_cmp(name, vm->str_class) == 0 || madi_obj_key_cmp(name, vm->str_type) == 0)
            continue;

        madi_obj_t *v = madi_obj_get_value_from_slot(a, slot);
        madi_obj_t *w = madi_obj_get_value_from_slot(b, other);

        if (v == w || (MADI_OBJ_IS_FUNC(v) && MADI_OBJ_IS_FUNC(w) && !madi_func_overlaps(MADI_FUNC(v), MADI_FUNC(w))))
            continue;

        for (int is_own = 0; is_own < 2; is_own++) {
            if (MADI_SLOT_IS_FOR(slot, is_own) && MADI_SLOT_IS_FOR(other, is_own) &&
                !is_settled(type, ancestors, a, b, MADI_STR(name), is_own))
                raise_at(local->caller,
                         SHAPE(type)->block->first,
                         fill_in(vm,
                                 "%s is in both %s and %s, so the new type needs its own",
                                 with_dot(vm, MADI_STR(name), is_own),
                                 get_name(a),
                                 get_name(b)));
        }
    });
}

// The order of the parents doesn't matter, so the same method in two of them is an error
static void check_same_methods(madi_obj_t *type, madi_scope_t *local) {
    vec_t *ancestors = type->o.view->ancestors;

    VEC_EACH_PTR(ancestors, i, a, {
        for (int j = i + 1; i > 0 && j < VEC_COUNT(ancestors); j++)
            check_pair(type, ancestors, a, VEC_AT_PTR(ancestors, j), local);
    });

    for (int i = 0; i < SHAPE(type)->field_count; i++) {
        if (SHAPE(type)->fields[i].origin != NULL)
            check_new_field(type, &SHAPE(type)->fields[i], local, SHAPE(type)->block->first);
    }
}

// ext map - funcs
// Writes a type as in the code, such as List(Integer). Returns false if there's no short way to do that
static bool add_code(vec_t *text, madi_obj_t *v) {
    madi_vm_t *vm = MADI_VM_OF(v);

    if (!madi_check_is_type(v)) {
        if (!is_worth_showing(v))
            return false;

        add_value(text, v);
        return true;
    }

    if (!MADI_OBJ_IS_LIMIT(v) || has_methods(v) || LIMIT(v)->holder == NULL || LIMIT(v)->item == NULL) {
        struct madi_slot *slot = v->o.slots != NULL ? madi_obj_get_slot(v, MADI_OBJ(vm->str_class)) : NULL;

        if (slot != NULL) {
            add_str(text, MADI_STR(madi_obj_get_value_from_slot(v, slot)));
            return true;
        }

        if (!MADI_OBJ_IS_LIMIT(v) || LIMIT(v)->base == NULL || !add_code(text, LIMIT(v)->base))
            return false;

        add_cstr(text, "?");
        return true;
    }

    add_str(text, get_name(LIMIT(v)->holder));
    add_cstr(text, "(");

    if (LIMIT(v)->key != NULL) {
        if (!add_code(text, LIMIT(v)->key))
            return false;

        add_cstr(text, ", ");
    }

    if (!add_code(text, LIMIT(v)->item))
        return false;

    add_cstr(text, ")");
    return true;
}

// Until it gets a name from a variable, what Stack(Integer) gives is called like that
static void name_made(madi_obj_t *type) {
    madi_vm_t *vm = MADI_VM_OF(type);
    madi_scope_t *home = SHAPE(type)->made->home, *caller = home->return_to;

    // The block of Stack(Integer) { } waits in between
    if (caller != NULL && caller->type == MADI_SCOPE_TYPE_ITEM)
        caller = caller->return_to;

    madi_instr_t *call = caller != NULL ? caller->current : NULL;

    if (call != NULL && call->type == MADI_INSTR_TYPE_APPLY)
        call = call->prev;

    if (call == NULL || (call->type != MADI_INSTR_TYPE_SCOPE_MSG && call->type != MADI_INSTR_TYPE_APPLY_MSG) ||
        madi_obj_get_slot(type, MADI_OBJ(vm->str_class)) != NULL || madi_obj_has_old_marks(vm, home))
        return;

    uint32_t first = vec_str_get(MADI_SEQ_DATA(call->v), 0);

    if (first < 'A' || first > 'Z')
        return;

    madi_str_t *name = madi_str_new(vm);
    vec_t *text = MADI_SEQ_DATA(name);

    add_str(text, MADI_STR(call->v));

    for (int i = 0; i < home->argc; i++) {
        add_cstr(text, i == 0 ? "(" : ", ");

        if (!add_code(text, VEC_AT_PTR(&home->stack, i))) {
            vec_limit(text, VEC_COUNT(MADI_SEQ_DATA(call->v)));
            break;
        }

        if (i == home->argc - 1)
            add_cstr(text, ")");
    }

    madi_obj_freeze(MADI_OBJ(name));
    madi_obj_set_slot(type, MADI_OBJ(vm->str_class), MADI_OBJ(vm->t_str), MADI_OBJ(name));
}

static void make_type(madi_obj_t *self, madi_scope_t *local, int parent_count) {
    madi_lfunc_t *block = madi_func_check_madi_code(MADI_ARG(parent_count));
    struct madi_made *made = madi_made_read(local, block);

    if (made != NULL) {
        madi_obj_t *found = madi_made_find(made, local);

        if (found != NULL) {
            madi_made_free(made);
            MADI_RETURN(found);
        }
    }

    madi_obj_t *type = madi_obj_alloc_type(MADI_VM->t_record, sizeof(madi_record_t));
    int count = 0, rule_count = 0, former_count = 0;
    struct madi_member member;

    for (int i = 0; i < parent_count; i++) {
        madi_obj_t *parent = MADI_ARG(i);

        check_parent(parent);
        count += MADI_OBJ_IS_DECLARED(parent) ? SHAPE(parent)->field_count : 3;
        rule_count += MADI_OBJ_IS_DECLARED(parent) ? SHAPE(parent)->rule_count : 0;
        former_count += MADI_OBJ_IS_DECLARED(parent) ? SHAPE(parent)->former_count : 0;
    }

    madi_coverage_add_fields(MADI_VM, block->first);

    for (madi_instr_t *i = block->first; i != NULL; i = i->next) {
        count++;
        rule_count += is_rule(i);
        former_count += is_word(i, "formerly");
    }

    // Keeps it while the names are looked up
    madi_scope_stack_push(local, type);

    if (type->o.slots == NULL)
        type->o.slots = madi_slots_alloc(MADI_VM_OF(type));

    struct madi_shape *shape = SHAPE(type) = mem_alloc(sizeof(struct madi_shape));

    shape->pending = vec_ptr_alloc();
    shape->fields = count > 0 ? mem_alloc(sizeof(struct madi_field) * count) : NULL;
    shape->rules = rule_count > 0 ? mem_alloc(sizeof(struct madi_rule) * rule_count) : NULL;
    shape->formers = former_count > 0 ? mem_alloc(sizeof(struct madi_former) * former_count) : NULL;
    shape->block = MADI_LFUNC(madi_obj_add_ref(type, MADI_OBJ(block)));

    // From here on it's freed together with the type, also after an error
    if (made != NULL)
        madi_made_add(made, type);

    if (block->cf.sig_def != NULL)
        raise_not_fields(local, block->cf.sig_def);

    if (parent_count > 0)
        set_parents(type, local, parent_count);

    for (madi_instr_t *i = block->first; i != NULL; i = get_rest(i)) {
        if (is_rule(i)) {
            shape->rules[shape->rule_count] = read_rule(local, type, i);
            shape->rule_count++;
            continue;
        }

        if (is_word(i, "formerly")) {
            shape->formers[shape->former_count] = read_former(local, type, i);
            shape->former_count++;
            continue;
        }

        bool is_member = read_member(i, &member);

        if (is_member)
            settle_member(type, &member, block->scope);

        if (is_member && (member.is_method || member.is_own || member.is_case)) {
            add_member(type, &member, local, block->scope);
            continue;
        }

        struct madi_field field = read_field(local, i);

        field.value = is_member ? member.other : NULL;
        struct madi_field *same = get_field(type, MADI_OBJ(field.name));

        check_new_field(type, &field, local, i);

        // Can have another default than the one of the parent, but not another type
        if (same != NULL && same->origin != NULL) {
            *same = field;
            find_check(type, same, local->caller, false);
            continue;
        }

        if (same != NULL)
            madi_vm_raise_cstr(MADI_VM, "The type has two fields named %s", field.name);

        shape->fields[shape->field_count++] = field;
        find_check(type, &shape->fields[shape->field_count - 1], local->caller, false);
    }

    check_formers(local, type);
    check_same_fields(type, local->caller);

    if (parent_count > 0)
        check_same_methods(type, local);

    if (made != NULL) {
        made->is_ready = true;
        name_made(type);
    }

    MADI_RETURN(type);
}

// Takes the parents and then the block
static void type_f(madi_obj_t *self, madi_scope_t *local) {
    if (local->argc == 0 || !MADI_OBJ_IS_LFUNC(MADI_ARG(local->argc - 1)))
        madi_vm_raise_cstr(MADI_VM, "type needs a block, as in type { x : Number } or type(Animal) { }");

    make_type(self, local, local->argc - 1);
}

static void maybe_obj(madi_obj_t *self, madi_scope_t *local) {
    if (!madi_check_is_type(self))
        madi_vm_raise_cstr(MADI_VM, "Only a type can have a ? after it");

    madi_obj_t *limit = madi_obj_alloc(MADI_VM->t_limit);

    LIMIT(limit)->base = madi_obj_add_ref(limit, self);
    MADI_RETURN(limit);
}

// Strings can change, so nobody else can have the same one
static madi_obj_t *copy_value(madi_obj_t *v) {
    return MADI_OBJ_IS_TYPE(v, MADI_VM_OF(v)->t_str) && !MADI_OBJ_OWNS_VIEW(v) ? madi_obj_clone(v) : v;
}

// Takes the values, or a list of them. Later changes to the list don't change what's allowed
static void one_of(madi_obj_t *self, madi_scope_t *local) {
    madi_obj_t *limit = madi_obj_alloc(MADI_VM->t_limit);
    madi_list_t *values = madi_list_new(MADI_VM);
    bool is_list = local->argc == 1 && MADI_OBJ_IS_TYPE(MADI_ARG(0), MADI_VM->t_list);
    vec_t *from = is_list ? MADI_SEQ_DATA(MADI_ARG(0)) : &local->stack;

    LIMIT(limit)->values = MADI_LIST(madi_obj_add_ref(limit, MADI_OBJ(values)));

    if (VEC_COUNT(from) == 0)
        madi_vm_raise_cstr(MADI_VM, "one_of needs values to choose from");

    VEC_EACH_PTR(from, i, v, vec_ptr_push(MADI_SEQ_DATA(values), madi_obj_add_ref(MADI_OBJ(values), copy_value(v))));

    madi_obj_freeze(MADI_OBJ(values));
    MADI_RETURN(limit);
}

// Whether something that can be a key may fit
static bool can_be_key(madi_obj_t *check) {
    madi_vm_t *vm = MADI_VM_OF(check);

    if (check == vm->t_record || MADI_OBJ_IS_DECLARED(check))
        return true;

    if (!MADI_OBJ_IS_LIMIT(check))
        return check == vm->t_obj || check == vm->t_nil || MADI_OBJ_IS_TYPE(check, vm->t_str) ||
               MADI_OBJ_IS_TYPE(check, vm->t_num) || MADI_OBJ_IS_TYPE(check, vm->t_char) ||
               MADI_OBJ_IS_TYPE(check, vm->t_bool) || MADI_OBJ_IS_TYPE(check, vm->t_list);

    if (LIMIT(check)->values != NULL) {
        VEC_EACH_PTR(MADI_SEQ_DATA(LIMIT(check)->values), i, one, {
            if (madi_check_is_type(one) ? can_be_key(one) : madi_map_is_key(one))
                return true;
        });
        return false;
    }

    madi_obj_t *inside = LIMIT(check)->base != NULL ? LIMIT(check)->base : LIMIT(check)->holder;
    return inside == NULL || can_be_key(inside);
}

// List(Integer) and Map(String, Integer), for List or Map and what's between the parentheses
madi_obj_t *madi_check_make_items(madi_obj_t *holder, madi_scope_t *args) {
    madi_vm_t *vm = MADI_VM_OF(holder);
    bool is_map = holder == vm->t_map;
    int argc = VEC_IS_INIT(&args->stack) ? VEC_COUNT(&args->stack) : 0;

    if (argc != (is_map ? 2 : 1))
        madi_vm_raise_cstr(
            vm,
            is_map ? "Map needs a type for its keys and one for its values, as in Map(String, Integer)"
                   : "List needs one type for what's in it, as in List(Integer). A list itself is written as [1, 2]");

    for (int i = 0; i < argc; i++) {
        if (!madi_check_is_type(VEC_AT_PTR(&args->stack, i)))
            madi_vm_raise_cstr(vm,
                               is_map ? "Map needs types, as in Map(String, Integer), not %s"
                                      : "List needs a type, as in List(Integer), not %s",
                               madi_check_describe(VEC_AT_PTR(&args->stack, i)));
    }

    madi_obj_t *limit = madi_obj_alloc(vm->t_limit);

    LIMIT(limit)->holder = holder;
    LIMIT(limit)->item = madi_obj_add_ref(limit, VEC_AT_PTR(&args->stack, argc - 1));

    if (is_map) {
        madi_obj_t *key = VEC_AT_PTR(&args->stack, 0);

        if (!can_be_key(key))
            madi_vm_raise_cstr(
                vm,
                "A key has to be text, a number, True, False, or a list or record of those, so it can't be %s",
                madi_check_describe_check(key));

        LIMIT(limit)->key = madi_obj_add_ref(limit, key);
    }

    return limit;
}

// Older recordings have map_of(Integer), which says nothing about the keys
static void map_of_obj(madi_obj_t *self, madi_scope_t *local) {
    if (!madi_check_is_type(MADI_ARG(0)))
        madi_vm_raise_cstr(MADI_VM, "map_of needs a type, such as String, not %s", madi_check_describe(MADI_ARG(0)));

    madi_obj_t *limit = madi_obj_alloc(MADI_VM->t_limit);

    LIMIT(limit)->holder = MADI_VM->t_map;
    LIMIT(limit)->item = madi_obj_add_ref(limit, MADI_ARG(0));
    MADI_RETURN(limit);
}

// text_of('a-z', 3, 20) accepts text that's made of these characters
static void text_of(madi_obj_t *self, madi_scope_t *local) {
    if (VEC_COUNT(MADI_SEQ_DATA(MADI_ARG(0))) == 0)
        madi_vm_raise_cstr(MADI_VM, "text_of needs characters, as in text_of('a-z')");

    madi_limit_t *limit = LIMIT(madi_obj_alloc(MADI_VM->t_limit));

    limit->holder = MADI_VM->t_str;
    limit->characters = MADI_STR(madi_obj_add_ref(MADI_OBJ(limit), copy_value(MADI_ARG(0))));
    limit->set = MADI_CHARSET(madi_obj_add_ref(MADI_OBJ(limit), MADI_OBJ(madi_charset_new(MADI_VM))));
    madi_charset_init_str(MADI_OBJ(limit->set), limit->characters);
    madi_obj_freeze(MADI_OBJ(limit->characters));
    madi_obj_freeze(MADI_OBJ(limit->set));

    if (local->argc > 1) {
        limit->low = madi_obj_add_ref(MADI_OBJ(limit), MADI_ARG(1));
        limit->high = madi_obj_add_ref(MADI_OBJ(limit), MADI_ARG(local->argc - 1));

        if (num_cmp(MADI_NUM(limit->low)->data, num_from_int(1)) < 0)
            madi_vm_raise_cstr(MADI_VM, "text_of needs at least 1 character, not %s", madi_check_describe(limit->low));

        if (num_cmp(MADI_NUM(limit->low)->data, MADI_NUM(limit->high)->data) > 0)
            madi_vm_raise_cstr(
                MADI_VM, "Nothing is from %s to %s", madi_check_describe(limit->low), madi_check_describe(limit->high));
    }

    MADI_RETURN(limit);
}

// Integer.from(1, 9) only accepts some of the numbers
static madi_limit_t *limit_type(madi_obj_t *self, const char *name) {
    if (!madi_check_is_type(self))
        madi_vm_raise_cstr(MADI_VM_OF(self),
                           "%s goes on a type, such as Integer, not on %s",
                           madi_str_new_from_cstr(MADI_VM_OF(self), name),
                           madi_check_describe(self));

    madi_limit_t *limit = LIMIT(madi_obj_alloc(MADI_VM_OF(self)->t_limit));

    limit->holder = madi_obj_add_ref(MADI_OBJ(limit), self);
    return limit;
}

static void from_num_num(madi_obj_t *self, madi_scope_t *local) {
    madi_limit_t *limit = limit_type(self, "from");

    limit->low = madi_obj_add_ref(MADI_OBJ(limit), MADI_ARG(0));

    if (local->argc > 1) {
        limit->high = madi_obj_add_ref(MADI_OBJ(limit), MADI_ARG(1));

        if (num_cmp(MADI_NUM(limit->low)->data, MADI_NUM(limit->high)->data) > 0)
            madi_vm_raise_cstr(
                MADI_VM, "Nothing is from %s to %s", madi_check_describe(limit->low), madi_check_describe(limit->high));
    }

    MADI_RETURN(limit);
}

// String.where('3 to 20 letters') { s | s.size.between?(3, 20) } only accepts what the condition is true for
static void where_obj(madi_obj_t *self, madi_scope_t *local) {
    if (local->argc != 2 || !MADI_OBJ_IS_TYPE(MADI_ARG(0), MADI_VM->t_str) ||
        VEC_COUNT(MADI_SEQ_DATA(MADI_ARG(0))) == 0 || !MADI_OBJ_IS_FUNC(MADI_ARG(1)))
        madi_vm_raise_cstr(
            MADI_VM, "where needs a text and a condition, as in String.where('3 to 20 letters') { s | s.size > 2 }");

    madi_limit_t *limit = limit_type(self, "where");

    if (!madi_func_takes(MADI_FUNC(MADI_ARG(1)), 1))
        madi_vm_raise_cstr(MADI_VM, "The condition '%s' has to take the value, as in { v | v.size > 2 }", MADI_ARG(0));

    limit->phrase = MADI_STR(madi_obj_clone(MADI_ARG(0)));
    limit->condition = MADI_FUNC(madi_obj_clone(MADI_ARG(1)));

    // A return ends the condition, and not what's around it
    if (MADI_OBJ_IS_GFUNC(MADI_OBJ(limit->condition))) {
        VEC_EACH_PTR(MADI_GFUNC(limit->condition)->funcs, i, f, madi_func_check_madi_code(f));

    } else {
        madi_func_check_madi_code(MADI_OBJ(limit->condition));
    }

    madi_func_set_assigned(limit->condition);
    MADI_RETURN(limit);
}

// The same type with another name for errors
static void called_obj_str(madi_obj_t *self, madi_scope_t *local) {
    madi_limit_t *limit = limit_type(self, "_called");

    limit->phrase = MADI_STR(madi_obj_clone(MADI_ARG(0)));
    MADI_RETURN(limit);
}

// Making records
// The defaults of a parent are about what's around that one
static madi_lfunc_t *get_block(madi_obj_t *type, struct madi_field *field) {
    return SHAPE(field->origin != NULL ? field->origin : type)->block;
}

static madi_obj_t *get_value(madi_lfunc_t *block, madi_instr_t *first) {
    if (first->next == NULL && (first->type == MADI_INSTR_TYPE_NUM || first->type == MADI_INSTR_TYPE_STR ||
                                first->type == MADI_INSTR_TYPE_CHAR))
        return madi_obj_clone(first->v);

    // Runs around the record instead of inside of it, so that x = x takes the x from around it
    return run_in(block->scope, first);
}

// A field with a type needs the value, and also what's in it for one like List(Number)
static madi_task_t *find_started(struct madi_field *field, madi_obj_t *v) {
    madi_vm_t *vm = MADI_VM_OF(v);

    if (!vm->has_calls || field->check == vm->t_obj)
        return NULL;

    if (madi_task_of(v) != NULL)
        return madi_task_of(v);

    return madi_check_has_part(field->check) ? madi_task_find_inside(v) : NULL;
}

static madi_obj_t *wait_for(madi_vm_t *vm, madi_lfunc_t *block, madi_task_t *on, madi_obj_t *v) {
    madi_scope_t *frame = madi_scope_new(vm);

    frame->first = block->first;
    frame->next = NULL;
    frame->type = MADI_SCOPE_TYPE_APPLY;
    frame->scope = block->scope;
    frame->self = block->scope->self;
    frame->receiver = block->scope->receiver;
    frame->return_to = NULL;
    frame->parent = block->scope;
    frame->world = block->scope->world;
    madi_scope_stay_in(frame, block->scope);

    // Nothing else has it while other code runs
    madi_scope_stack_push(frame, v);
    vm->eval_wait = on;
    madi_vm_do_eval_func(vm);
    return madi_scope_stack_peek(frame);
}

static madi_obj_t *wait_for_all(madi_vm_t *vm, madi_lfunc_t *block, struct madi_field *field, madi_obj_t *v) {
    for (madi_task_t *on; (on = find_started(field, v)) != NULL;) {
        madi_obj_t *value = wait_for(vm, block, on, v);

        if (on == madi_task_of(v))
            v = value;
    }

    return v;
}

static void
check_value(madi_obj_t *type, struct madi_field *field, madi_obj_t *v, madi_scope_t *at, madi_instr_t *instr) {
    if (!madi_check_fits(v, field->check))
        raise_at(at, instr, madi_check_explain(MADI_VM_OF(type), field->name, " of ", get_name(type), field->check, v));
}

// Checks and sets the value of one field
static void fill_one(
    madi_obj_t *self, madi_obj_t *type, struct madi_field *field, madi_obj_t *v, madi_scope_t *at, madi_instr_t *i) {
    if (find_started(field, v) == NULL)
        check_value(type, field, v, at, i);

    set_field(self, field, v);
}

// Starts at the code for a field, which already has a value if there's one
static void fill(madi_obj_t *self,
                 madi_obj_t *type,
                 madi_lfunc_t *block,
                 madi_instr_t *start,
                 madi_obj_t *value,
                 madi_scope_t *local) {
    madi_scope_t *at = local->caller;

    if (block->cf.sig_def != NULL)
        madi_vm_raise_cstr(MADI_VM, "Fields are given by name, such as x = 1");

    madi_coverage_add_fields(MADI_VM, start);

    for (madi_instr_t *i = start; i != NULL; i = i->next->next) {
        if (i->type != MADI_INSTR_TYPE_SCOPE_MSG || vec_str_cmp_cstr(MADI_SEQ_DATA(i->v), "=") != 0 ||
            i->next == NULL || i->next->type != MADI_INSTR_TYPE_APPLY || MADI_INSTR(i->next->v)->next == NULL)
            raise_at(at, i, madi_str_new_from_cstr(MADI_VM, "Fields are given by name, such as x = 1"));

        madi_instr_t *name = MADI_INSTR(i->next->v);
        struct madi_field *field = get_field(type, name->v);

        if (field == NULL)
            raise_at(at, i, explain_no_field(type, MADI_STR(name->v)));

        madi_record_check_private(block->scope, self, MADI_STR(name->v));

        for (madi_instr_t *j = block->first; j != i; j = j->next->next) {
            if (VEC_EQ(MADI_SEQ_DATA(MADI_INSTR(j->next->v)->v), MADI_SEQ_DATA(name->v)))
                madi_vm_raise_cstr(MADI_VM, "%s is given twice", MADI_STR(name->v));
        }

        madi_obj_t *v = i == start && value != NULL ? value : get_value(block, name->next);

        fill_one(self, type, field, v, at, i);
    }

    // All of them have started by now
    for (madi_instr_t *i = block->first; MADI_VM->has_calls && i != NULL; i = i->next->next) {
        struct madi_field *field = get_field(type, MADI_INSTR(i->next->v)->v);
        madi_obj_t *v = madi_obj_get_value_from_slot(self, madi_obj_get_slot(self, MADI_OBJ(field->name)));

        if (find_started(field, v) != NULL) {
            v = wait_for_all(MADI_VM, block, field, v);
            check_value(type, field, v, at, i);
            set_field(self, field, v);
        }
    }
}

// Whether the code has the name anywhere
static bool has_name(madi_instr_t *instr, madi_str_t *name) {
    for (; instr != NULL; instr = instr->next) {
        if (instr->type == MADI_INSTR_TYPE_SCOPE_MSG && VEC_EQ(MADI_SEQ_DATA(instr->v), MADI_SEQ_DATA(name)))
            return true;

        if ((instr->type == MADI_INSTR_TYPE_APPLY || instr->type == MADI_INSTR_TYPE_LIST) &&
            has_name(MADI_INSTR(instr->v), name))
            return true;

        if (instr->type == MADI_INSTR_TYPE_FUNC && has_name(MADI_LFUNC(instr->v)->first, name))
            return true;
    }

    return false;
}

// Like "Booking breaks the rule 'ends after it starts' with start = 5, end = 3". The variables are the fields
static noreturn void
raise_broken(madi_obj_t *type, struct madi_rule *rule, madi_slots_t *variables, madi_str_t *place) {
    madi_str_t *message = madi_str_new(MADI_VM_OF(type));
    vec_t *text = MADI_SEQ_DATA(message);
    bool is_first = true;

    add_str(text, get_name(type));
    add_cstr(text, " breaks the rule '");
    add_str(text, rule->text);
    add_cstr(text, "'");

    for (int i = 0; i < SHAPE(type)->field_count; i++) {
        madi_str_t *name = SHAPE(type)->fields[i].name;
        madi_obj_t *v = madi_slots_get(variables, MADI_OBJ(name), madi_obj_hash_code(MADI_OBJ(name)))->value.obj;

        if (!has_name(MADI_LFUNC(rule->func)->first, name) || !is_worth_showing(v))
            continue;

        add_cstr(text, is_first ? " with " : ", ");
        add_str(text, name);
        add_cstr(text, " = ");
        add_value(text, v);
        is_first = false;
    }

    if (place != NULL) {
        add_cstr(text, " at ");
        add_str(text, place);
    }

    madi_vm_raise_cstr(MADI_VM_OF(type), "%s", message);
}

// Everything about always is from here on, in read_rule, and where this is called. A rule runs like a function that has
// every field as an argument. So it sees what a changed slot would have, before the record has it
bool madi_record_has_rules(madi_obj_t *self) {
    return MADI_OBJ_IS_INSTANCE(self) && SHAPE(madi_obj_parent(self))->rule_count > 0;
}

// What the data has by that name, or NULL. More is what's added to it, which can be NULL
static struct madi_slot *find_data(madi_obj_t *whole, madi_obj_t *more, madi_obj_t *name, madi_obj_t **v) {
    madi_obj_t *owner = whole;
    struct madi_slot *slot = NULL;

    if (!MADI_OBJ_IS_RECORD(whole))
        *v = madi_map_get(MADI_MAP(whole), name);

    else if ((slot = madi_obj_get_slot(whole, name)) != NULL)
        *v = madi_obj_get_value_from_slot(whole, slot);

    else
        *v = NULL;

    if (*v == NULL && more != NULL && (slot = madi_obj_get_slot(more, name)) != NULL) {
        owner = more;
        *v = madi_obj_get_value_from_slot(owner, slot);
    }

    return slot;
}

// Checks what a record, or a map that's seen as one, would be like with another value for the field with that name
static void check_rules(
    madi_obj_t *self, madi_obj_t *more, madi_obj_t *type, madi_str_t *changed, madi_obj_t *v, madi_str_t *place) {
    struct madi_shape *shape = SHAPE(type);

    for (int i = 0; i < shape->rule_count; i++) {
        struct madi_rule *rule = &shape->rules[i];
        madi_scope_t *args = start_condition(MADI_VM);

        if (args->o.slots == NULL)
            args->o.slots = madi_slots_alloc(MADI_VM);

        for (int j = 0; j < shape->field_count; j++) {
            madi_obj_t *name = MADI_OBJ(shape->fields[j].name);
            madi_obj_t *now = v;

            if (shape->fields[j].name != changed)
                find_data(self, more, get_key(self, more, type, &shape->fields[j]), &now);

            struct madi_slot *slot = madi_slots_set(args->o.slots, MADI_VM, name);

            slot->type_and_option = MADI_SLOT_TYPE_OBJ;
            slot->check = MADI_VM->t_obj;
            slot->value.obj = now != NULL ? now : MADI_NIL;
            MADI_SLOT_SET_OPTION(slot, MADI_SLOT_OPTION_READONLY);
        }

        args->func = MADI_OBJ(rule->func);

        if (!ask_condition(MADI_VM, args, rule->func, "rule", rule->text))
            raise_broken(type, rule, args->o.slots, place);
    }
}

void madi_record_check_rules(madi_obj_t *self, struct madi_slot *changed, madi_obj_t *v, madi_str_t *place) {
    madi_obj_t *type = madi_obj_parent(self);
    struct madi_field *field = changed != NULL ? get_field(type, get_slot_name(self, changed)) : NULL;

    check_rules(self, NULL, type, field != NULL ? field->name : NULL, v, place);
}

// Its lists and maps remember their types once it's sure that there's no error in the record
static void keep_fields(madi_obj_t *self, madi_obj_t *type) {
    for (int i = 0; i < SHAPE(type)->field_count; i++) {
        struct madi_field *field = &SHAPE(type)->fields[i];

        if (MADI_OBJ_IS_LIMIT(field->check) && madi_check_has_part(field->check))
            madi_record_keep(self,
                             field->check,
                             field->name,
                             madi_obj_get_value_from_slot(self, madi_obj_get_slot(self, MADI_OBJ(field->name))));
    }
}

// Reads a block such as { Web = pretend; File = Nil } as a map with lists that have the value
static void settings_link_f(madi_obj_t *self, madi_scope_t *local) {
    madi_lfunc_t *block = madi_func_check_madi_code(MADI_ARG(0));
    madi_map_t *result = madi_map_new(MADI_VM);

    (void)self;
    madi_scope_stack_push(local, MADI_OBJ(result));
    madi_coverage_add_fields(MADI_VM, block->first);

    for (madi_instr_t *i = block->first; i != NULL; i = i->next->next) {
        if (block->cf.sig_def != NULL || i->type != MADI_INSTR_TYPE_SCOPE_MSG ||
            vec_str_cmp_cstr(MADI_SEQ_DATA(i->v), "=") != 0 || i->next == NULL ||
            i->next->type != MADI_INSTR_TYPE_APPLY || MADI_INSTR(i->next->v)->next == NULL)
            raise_at(local->caller,
                     i,
                     madi_str_new_from_cstr(MADI_VM, "What's in here is given by name, such as { Web = pretend }"));

        madi_instr_t *name = MADI_INSTR(i->next->v);

        if (madi_map_get(result, name->v) != NULL)
            raise_at(local->caller, i, madi_str_new_from_cstr(MADI_VM, "This is given twice"));

        madi_list_t *item = madi_list_new(MADI_VM);

        madi_map_set(result, name->v, MADI_OBJ(item));
        vec_ptr_push(MADI_SEQ_DATA(item), madi_obj_add_ref(MADI_OBJ(item), get_value(block, name->next)));
    }

    MADI_RETURN(result);
}

// Uses the defaults for what's left. The place is added to the error if something is missing, or NULL
static void finish(madi_obj_t *self, madi_obj_t *type, madi_scope_t *local, madi_str_t *place) {
    struct madi_shape *shape = SHAPE(type);
    bool has_all = true;

    for (int i = 0; i < shape->field_count; i++) {
        struct madi_field *field = &shape->fields[i];

        if (madi_obj_get_slot(self, MADI_OBJ(field->name)) != NULL)
            continue;

        if (field->first != NULL) {
            madi_lfunc_t *block = get_block(type, field);
            madi_obj_t *v = get_value(block, field->first);

            if (find_started(field, v) != NULL)
                v = wait_for_all(MADI_VM, block, field, v);

            check_value(type, field, v, local->caller, field->first);
            set_field(self, field, v);

        } else if (field->is_optional) {
            set_field(self, field, MADI_NIL);

        } else
            has_all = false;
    }

    // Only now, since the defaults can run anything, and nothing would keep a text made before that
    if (!has_all) {
        madi_str_t *missing = madi_str_new(MADI_VM);

        for (int i = 0; i < shape->field_count; i++) {
            madi_str_t *name = shape->fields[i].name;

            if (madi_obj_get_slot(self, MADI_OBJ(name)) == NULL) {
                add_cstr(MADI_SEQ_DATA(missing), VEC_COUNT(MADI_SEQ_DATA(missing)) > 0 ? ", " : "");
                add_str(MADI_SEQ_DATA(missing), name);
            }
        }

        madi_str_t *message = madi_str_new(MADI_VM);

        add_str(MADI_SEQ_DATA(message), get_name(type));
        add_cstr(MADI_SEQ_DATA(message), " needs ");
        add_str(MADI_SEQ_DATA(message), missing);

        if (place != NULL) {
            add_cstr(MADI_SEQ_DATA(message), " at ");
            add_str(MADI_SEQ_DATA(message), place);
        }

        madi_vm_raise_cstr(MADI_VM, "%s", message);
    }

    madi_record_check_rules(self, NULL, NULL, place);
    keep_fields(self, type);
}

static madi_obj_t *new_record(madi_obj_t *type, madi_scope_t *local) {
    madi_record_close(type);
    madi_obj_t *result = madi_obj_alloc(type);

    // Keeps it while the values are worked out
    madi_scope_stack_push(local, result);
    return result;
}

static void raise_needs_fields(madi_obj_t *self) {
    if (MADI_OBJ_IS_INSTANCE(self))
        madi_vm_raise_cstr(MADI_VM, "Cannot call %s, which has no at", madi_check_describe(self));

    if (MADI_OBJ_IS_DECLARED(self))
        madi_vm_raise_cstr(MADI_VM, "%s is made with its fields by name, such as { x = 1 }", get_name(self));

    madi_vm_raise_cstr(MADI_VM, "Only a declared type can make a record");
}

static void at_record(madi_obj_t *self, madi_scope_t *local) {
    if (!MADI_OBJ_IS_DECLARED(self) || local->argc != 1 || !MADI_OBJ_IS_LFUNC(MADI_ARG(0)))
        raise_needs_fields(self);

    madi_lfunc_t *block = madi_func_check_madi_code(MADI_ARG(0));
    madi_obj_t *result = new_record(self, local);

    fill(result, self, block, block->first, NULL, local);
    finish(result, self, local, NULL);
    MADI_RETURN(result);
}

// Making them in steps, see OP_RECORD in exec.h
static bool is_literal(madi_instr_t *first) {
    return first->next == NULL &&
           (first->type == MADI_INSTR_TYPE_NUM || first->type == MADI_INSTR_TYPE_STR ||
            first->type == MADI_INSTR_TYPE_CHAR || (first->type == MADI_INSTR_TYPE_LIST && first->v == NULL));
}

// The value of code that is_literal
// True or False, or NULL if it's something else
static madi_obj_t *get_answer(madi_lfunc_t *block, madi_instr_t *first) {
    madi_vm_t *vm = MADI_VM_OF(first);
    madi_obj_t *owner;

    if (first->next != NULL || first->type != MADI_INSTR_TYPE_SCOPE_MSG || first->opts != 0)
        return NULL;

    struct madi_slot *slot = madi_obj_find_slot(MADI_OBJ(block->scope), first->v, true, &owner);
    madi_obj_t *value = slot != NULL ? madi_obj_get_value_from_slot(owner, slot) : NULL;

    return value == vm->t_true || value == vm->t_false ? value : NULL;
}

static madi_obj_t *make_literal(madi_instr_t *first) {
    return first->type == MADI_INSTR_TYPE_LIST ? MADI_OBJ(madi_list_new(MADI_VM_OF(first))) : madi_obj_clone(first->v);
}

// Names that ask for the call that they're in, which isn't there in steps
static bool asks_for_call(madi_instr_t *first) {
    static const char *names[] = {"return",
                                  "break",
                                  "continue",
                                  "_leave",
                                  "redo",
                                  "retry",
                                  "catch",
                                  "_old_rescue",
                                  "finally",
                                  "SCOPE",
                                  ":",
                                  ":=",
                                  "[]:=",
                                  "=",
                                  NULL};

    for (madi_instr_t *i = first; i != NULL; i = i->next) {
        if (i->type == MADI_INSTR_TYPE_MORE || i->opts & MADI_INSTR_IS_START)
            return true;

        if ((i->type == MADI_INSTR_TYPE_APPLY || i->type == MADI_INSTR_TYPE_LIST) && asks_for_call(MADI_INSTR(i->v)))
            return true;

        if (i->type != MADI_INSTR_TYPE_SCOPE_MSG)
            continue;

        for (int j = 0; names[j] != NULL; j++) {
            if (vec_str_cmp_cstr(MADI_SEQ_DATA(i->v), names[j]) == 0)
                return true;
        }
    }

    return false;
}

// Whether it only has something like x = 1; y = 2
bool madi_record_is_code(madi_lfunc_t *block) {
    if (block->cf.sig_def != NULL || block->cf.result_def != NULL || block->first == NULL)
        return false;

    for (madi_instr_t *i = block->first; i != NULL; i = i->next->next) {
        if (i->type != MADI_INSTR_TYPE_SCOPE_MSG || i->opts != MADI_INSTR_HAS_MSG_ARGS ||
            vec_str_cmp_cstr(MADI_SEQ_DATA(i->v), "=") != 0 || i->next == NULL ||
            i->next->type != MADI_INSTR_TYPE_APPLY || MADI_HAS_OPTION(i->next->opts, MADI_INSTR_HAS_WORDS) ||
            (i->next->next != NULL && !MADI_HAS_OPTION(i->next->opts, MADI_INSTR_IS_END)))
            return false;

        madi_instr_t *name = MADI_INSTR(i->next->v);

        if (name == NULL || name->type != MADI_INSTR_TYPE_STR || name->next == NULL || asks_for_call(name->next))
            return false;

        for (madi_instr_t *j = block->first; j != i; j = j->next->next) {
            if (VEC_EQ(MADI_SEQ_DATA(MADI_INSTR(j->next->v)->v), MADI_SEQ_DATA(name->v)))
                return false;
        }
    }

    return true;
}

// If finding out whether something fits runs no code in Madi
static bool is_plain_check(madi_obj_t *check) {
    if (check == NULL)
        return false;

    if (!MADI_OBJ_IS_LIMIT(check))
        return true;

    madi_limit_t *limit = LIMIT(check);

    if (limit->condition != NULL)
        return false;

    if (limit->values != NULL)
        VEC_EACH_PTR(MADI_SEQ_DATA(limit->values), i, v, if (!is_plain_check(v)) return false);

    return (limit->base == NULL || is_plain_check(limit->base)) &&
           (limit->holder == NULL || is_plain_check(limit->holder)) &&
           (limit->item == NULL || is_plain_check(limit->item)) && (limit->key == NULL || is_plain_check(limit->key));
}

void madi_maker_free(struct madi_maker *self) {
    if (self == NULL)
        return;

    if (self->slots != NULL)
        madi_slots_free(self->slots);

    free(self);
}

void madi_maker_mark(struct madi_maker *self, void (*mark)(madi_obj_t *)) {
    if (self != NULL)
        mark(self->type);
}

// Whether only the type itself can give this one, and the code is somewhere else
static bool is_hidden(madi_obj_t *type, struct madi_field *field, bool is_program, madi_obj_t *from) {
    return is_program && is_private_name(field->name) && (from == NULL || !madi_obj_is_a(from, get_home(type, field)));
}

// Returns false if making one could need anything but the values, such as a rule. The usual way does those
bool madi_maker_update(
    struct madi_maker *self, madi_obj_t *type, madi_lfunc_t *block, bool is_program, madi_obj_t *from) {
    madi_vm_t *vm = MADI_VM_OF(type);
    struct madi_shape *shape = MADI_OBJ_IS_DECLARED(type) ? SHAPE(type) : NULL;
    madi_obj_t *owner;

    // It couldn't be made for this one the last time either
    if (self->other == type && self->type == NULL && self->version == vm->lookup_version)
        return false;

    if (shape == NULL || !shape->is_closed || shape->rule_count > 0 || vm->has_loose_types ||
        !MADI_HAS_OPTION(MADI_FUNC(block)->cf.opts, MADI_FUNC_IS_CHECKED))
        return false;

    struct madi_slot *at = madi_obj_find_slot(type, MADI_OBJ(vm->str_at), false, &owner);
    madi_obj_t *func = at != NULL ? madi_obj_get_value_from_slot(owner, at) : NULL;

    if (func == NULL || !MADI_OBJ_IS_CFUNC(func) || MADI_CFUNC(func)->cfunc.madi != at_record)
        return false;

    if (self->slots != NULL)
        madi_slots_free(self->slots);

    self->type = NULL;
    self->other = type;
    self->version = vm->lookup_version;
    self->slots = madi_slots_alloc(vm);
    self->given = 0;
    self->has_parts = false;

    // Types that weren't looked up yet will be, so then it's worth trying again
    for (int i = 0; i < shape->field_count; i++) {
        if (shape->fields[i].check == NULL) {
            self->other = NULL;
            return false;
        }
    }

    for (madi_instr_t *i = block->first; i != NULL; i = i->next->next, self->given++) {
        struct madi_field *field = get_field(type, MADI_INSTR(i->next->v)->v);

        if (field == NULL || !is_plain_check(field->check) || is_hidden(type, field, is_program, from))
            return false;

        *madi_slots_set(self->slots, vm, MADI_OBJ(field->name)) =
            (struct madi_slot){.type_and_option = MADI_SLOT_TYPE_OBJ, .check = field->check};
        self->has_parts |= madi_check_has_part(field->check);
    }

    for (int i = 0; i < shape->field_count; i++) {
        struct madi_field *field = &shape->fields[i];

        if (madi_slots_get(self->slots, MADI_OBJ(field->name), madi_obj_hash_code(MADI_OBJ(field->name))) != NULL)
            continue;

        madi_obj_t *answer = field->first != NULL ? get_answer(get_block(type, field), field->first) : NULL,
                   *first = answer;

        if (field->first != NULL && first == NULL)
            first = is_literal(field->first) ? make_literal(field->first) : NULL;

        if (field->first != NULL
                ? first == NULL || !is_plain_check(field->check) || !madi_check_fits(first, field->check)
                : !field->is_optional)
            return false;

        *madi_slots_set(self->slots, vm, MADI_OBJ(field->name)) =
            (struct madi_slot){.type_and_option = MADI_SLOT_TYPE_OBJ,
                               .check = field->check,
                               // What to make it from, or a value that's never copied
                               .value.obj = answer != NULL         ? answer
                                            : field->first != NULL ? MADI_OBJ(field->first)
                                                                   : vm->t_nil};
    }

    if (self->slots->layout->is_own)
        return false;

    madi_obj_watch_all(type);
    self->type = type;
    self->version = vm->lookup_version;
    return true;
}

// The code still has to put in the values that it gives
madi_obj_t *madi_maker_make(struct madi_maker *self) {
    madi_obj_t *result = madi_obj_alloc_with(self->type, madi_slots_alloc_from(self->slots));
    madi_vm_t *vm = MADI_VM_OF(result);

    for (int i = self->given; i < self->slots->layout->count; i++) {
        struct madi_slot *slot = &result->o.slots->items[i];

        if (slot->value.obj != vm->t_nil && slot->value.obj != vm->t_true && slot->value.obj != vm->t_false)
            slot->value.obj = madi_obj_add_ref(result, make_literal(MADI_INSTR(slot->value.obj)));
    }

    return result;
}

void madi_maker_finish(struct madi_maker *self, madi_obj_t *record) {
    if (self->has_parts)
        keep_fields(record, self->type);
}

// Same as what at_record does, for steps that stop in the middle of a value. The function in local has the code
madi_scope_t *madi_record_start_value(madi_scope_t *local, madi_obj_t *record, madi_instr_t *first) {
    madi_vm_t *vm = MADI_VM_OF(local);
    madi_scope_t *scope = MADI_LFUNC(MADI_OBJ(VEC_AT_PTR(&local->stack, 0)))->scope, *frame;

    madi_scope_stack_push(local, record);
    vm->current_scope = local;
    frame = madi_scope_new(vm);
    frame->first = first;
    frame->next = NULL;
    frame->type = MADI_SCOPE_TYPE_FIELD;
    frame->scope = scope;
    frame->self = scope->self;
    frame->receiver = scope->receiver;
    frame->parent = scope;
    frame->world = scope->world;
    madi_scope_stay_in(frame, scope);
    return frame;
}

void madi_record_set(madi_obj_t *self, madi_obj_t *name, madi_obj_t *v) {
    set_field(self, get_field(madi_obj_parent(self), name), v);
}

// Goes on after the value, and returns the record
madi_obj_t *madi_record_end_value(madi_scope_t *local, madi_instr_t *first, madi_obj_t *v) {
    madi_lfunc_t *block = MADI_LFUNC(MADI_OBJ(VEC_AT_PTR(&local->stack, 0)));
    madi_obj_t *result = VEC_AT_PTR(&local->stack, 1), *type = madi_obj_parent(result);
    madi_instr_t *i = block->first;

    while (MADI_INSTR(i->next->v)->next != first)
        i = i->next->next;

    madi_scope_stack_push(local, v);
    madi_scope_stack_push(local, result);
    fill(result, type, block, i, v, local);
    finish(result, type, local, NULL);
    return result;
}

// Kinds of errors can still be made with new, as in TooLate.new('Took too long')
static void alloc_record_(madi_obj_t *self, madi_scope_t *local) {
    if (!MADI_OBJ_IS_DECLARED(self) || !madi_obj_is_a(self, MADI_VM->t_err))
        raise_needs_fields(self);

    madi_obj_t *result = new_record(self, local);

    set_field(
        result, get_field(self, MADI_OBJ(madi_str_new_from_cstr(MADI_VM, "message"))), MADI_OBJ(madi_str_new(MADI_VM)));
    finish(result, self, local, NULL);
    MADI_RETURN(result);
}

// Makes a record from a map with the names of the fields as keys, and leaves it on the stack
madi_obj_t *madi_record_new_from_map(madi_obj_t *type, madi_map_t *values, madi_scope_t *local, madi_str_t *place) {
    madi_obj_t *result = new_record(type, local);

    for (int i = 0; i < SHAPE(type)->field_count; i++) {
        struct madi_field *field = &SHAPE(type)->fields[i];
        madi_obj_t *v = madi_map_get(values, MADI_OBJ(field->name));

        if (v == NULL)
            continue;

        check_value(type, field, v, local->caller, NULL);
        set_field(result, field, v);
    }

    finish(result, type, local, place);
    return result;
}

static void fill_record_map(madi_obj_t *self, madi_scope_t *local) {
    if (!MADI_OBJ_IS_DECLARED(self))
        raise_needs_fields(self);

    MADI_RETURN(madi_record_new_from_map(self, MADI_MAP(MADI_ARG(0)), local, NULL));
}

static void check_instance(madi_obj_t *self) {
    if (!MADI_OBJ_IS_INSTANCE(self))
        madi_vm_raise_cstr(MADI_VM, "Only a record can do this, and %s is a type", get_name(self));
}

// The name of the type of a record, or Map
static madi_str_t *get_kind(madi_obj_t *data) {
    return MADI_OBJ_IS_RECORD(data) ? get_name(madi_obj_parent(data)) : madi_str_new_from_cstr(MADI_VM_OF(data), "Map");
}

static void check_not_lens(madi_obj_t *self) {
    if (MADI_OBJ_IS_LENS(self)) {
        madi_obj_t *type = madi_obj_parent(self);

        madi_vm_raise_cstr(MADI_VM,
                           "%s only shows a part of the %s, so it can't do this. Use the %s itself",
                           get_name(type),
                           get_kind(MADI_RECORD(self)->more),
                           get_kind(MADI_RECORD(self)->more));
    }
}

noreturn void madi_record_raise_is_type(madi_obj_t *self) {
    madi_vm_raise_cstr(
        MADI_VM_OF(self),
        "with makes a changed copy of a record, and %s is a type. To make a type from it, write type(%s) { ... }",
        get_name(self),
        get_name(self));
}

static void with_record_f(madi_obj_t *self, madi_scope_t *local) {
    if (MADI_OBJ_IS_DECLARED(self))
        madi_record_raise_is_type(self);

    check_instance(self);
    check_not_lens(self);
    madi_lfunc_t *block = madi_func_check_madi_code(MADI_ARG(0));
    madi_obj_t *result = madi_obj_clone(self);

    madi_scope_stack_push(local, result);
    fill(result, madi_obj_parent(self), block, block->first, NULL, local);

    // Only now, since changing one field after the other could break them halfway
    madi_record_check_rules(result, NULL, NULL, NULL);
    keep_fields(result, madi_obj_parent(self));
    MADI_RETURN(result);
}

static madi_obj_t *get_slot_name(madi_obj_t *self, struct madi_slot *slot) {
    return self->o.slots->layout->names[slot - self->o.slots->items].name;
}

static noreturn void raise_misfit(madi_obj_t *type, struct madi_field *field, madi_obj_t *v) {
    madi_vm_raise_cstr(MADI_VM_OF(type),
                       "%s",
                       madi_check_explain(MADI_VM_OF(type), field->name, " of ", get_name(type), field->check, v));
}

madi_obj_t *madi_record_get_link(madi_obj_t *self, struct madi_slot *slot) {
    madi_obj_t *name = get_slot_name(self, slot), *type = madi_obj_parent(self), *whole = MADI_RECORD(self)->more, *v;
    madi_obj_t *more = MADI_OBJ_IS_RECORD(whole) ? MADI_RECORD(whole)->more : NULL;
    struct madi_slot *linked = find_data(whole, more, get_key(whole, more, type, get_field(type, name)), &v);

    // Only a map can lose a name, or a record in a program that got other code
    if (v == NULL) {
        if (!madi_check_fits(MADI_NIL, slot->check))
            madi_vm_raise_cstr(MADI_VM, "The %s has no %s anymore", get_kind(whole), MADI_STR(name));

        v = MADI_NIL;
    }

    // Whoever changes the data only has to know their own type
    if ((linked == NULL || linked->check != slot->check) && !madi_check_fits(v, slot->check))
        raise_misfit(type, get_field(type, name), v);

    // Keeps a copy as long as whoever reads it needs it
    return slot->value.obj = madi_obj_add_ref(self, v);
}

// Sets a field through a lens, so the change is in the data and everyone sees it. The type of the lens has rules,
// and so does the one of the record if it has the field too
void madi_record_set_link(madi_obj_t *self, struct madi_slot *slot, madi_obj_t *v) {
    madi_obj_t *name = get_slot_name(self, slot), *type = madi_obj_parent(self), *whole = MADI_RECORD(self)->more, *was;
    madi_obj_t *more = MADI_OBJ_IS_RECORD(whole) ? MADI_RECORD(whole)->more : NULL;

    MADI_VM->has_changed = true;

    struct madi_field *field = get_field(type, name);
    madi_obj_t *key = get_key(whole, more, type, field);
    struct madi_slot *linked = find_data(whole, more, key, &was);

    if (madi_obj_is_frozen(whole))
        madi_vm_raise_cstr(MADI_VM, "Cannot change %s, which is frozen", MADI_STR(name));

    if (!madi_check_fits(v, field->check))
        raise_misfit(type, field, v);

    check_rules(whole, more, type, field->name, v, NULL);

    // The record checks its own fields
    if (linked != NULL && madi_obj_get_slot(whole, key) == linked) {
        madi_obj_set_value_on_slot(whole, linked, v);

    } else if (linked != NULL) {
        linked->value.obj = madi_obj_add_ref(more, v);
        linked->type_and_option = MADI_SLOT_TYPE_OBJ;

    } else if (!MADI_OBJ_IS_RECORD(whole)) {
        madi_map_set_checked(MADI_MAP(whole), madi_obj_clone(key), v);

    } else {
        madi_vm_raise_cstr(MADI_VM, "The %s has no %s anymore", get_kind(whole), MADI_STR(name));
    }

    keep_in(type, field, v);
}

// Uses the defaults for what another type has and the data doesn't. What's there has to fit
static void add_missing(madi_obj_t *whole, madi_obj_t *type, madi_scope_t *local) {
    madi_vm_t *vm = MADI_VM_OF(whole);
    struct madi_shape *shape = SHAPE(type);
    bool is_record = MADI_OBJ_IS_RECORD(whole), is_changed = false;

    if (is_record && madi_obj_parent(whole) == type)
        return;

    // If there's an error, the data stays as it was
    madi_obj_t *more = is_record ? MADI_RECORD(whole)->more : NULL, *result = more;

    for (int i = 0; i < shape->field_count; i++) {
        struct madi_field *field = &shape->fields[i];
        madi_obj_t *name, *v;
        madi_str_t *moved = NULL;
        int options = 0;

        name = get_key(whole, result, type, field);
        struct madi_slot *slot = find_data(whole, result, name, &v);

        if (slot != NULL && slot->check == field->check)
            continue;

        bool is_raw = slot != NULL && MADI_SLOT_HAS_OPTION(slot, MADI_SLOT_OPTION_RAW);

        // What the data has itself keeps the type that it has there
        if (v != NULL && !is_raw && (!is_record || madi_obj_get_slot(whole, name) != NULL)) {
            check_value(type, field, v, local->caller, NULL);
            continue;
        }

        // Also after a change to the code of a program that runs, which can have another type now
        if (v != NULL) {
            if (is_raw)
                v = madi_json_convert(local, field->name, field->check, v);
            else
                check_value(type, field, v, local->caller, NULL);

            options = slot->type_and_option & (int)MADI_SLOT_OPTION_DEFAULT;

            // Loaded data gets the new name, and is saved with that
            if (is_raw && name != MADI_OBJ(field->name)) {
                moved = MADI_STR(name);
                name = MADI_OBJ(field->name);
            }

        } else {
            uint64_t start = vm->moment;

            if (field->first == NULL && !madi_check_fits(vm->t_nil, field->check))
                madi_vm_raise_cstr(
                    vm, "The %s has no %s, so it can't be seen as %s", get_kind(whole), field->name, get_name(type));

            // There's no other place for it than the map, which is fine without it
            if (field->first == NULL && !is_record)
                continue;

            v = field->first != NULL ? get_value(get_block(type, field), field->first) : vm->t_nil;

            if (find_started(field, v) != NULL)
                v = wait_for_all(vm, shape->block, field, v);

            check_value(type, field, v, local->caller, field->first);
            options = MADI_SLOT_OPTION_DEFAULT;

            // It's as if it was always there, so a function whose name ends with ? can't change it
            if (v->o.made >= start && whole->o.made < v->o.made)
                v->o.made = whole->o.made;
        }

        if (!is_changed || moved != NULL) {
            if (result != NULL) {
                result = copy_more(result, moved);

            } else {
                result = madi_obj_alloc(vm->t_obj);
                result->o.slots = madi_slots_alloc(vm);
            }

            if (is_changed)
                madi_scope_stack_pop(local);

            madi_scope_stack_push(local, result);
            is_changed = true;
        }

        slot = madi_slots_set(result->o.slots, vm, name);
        slot->type_and_option = MADI_SLOT_TYPE_OBJ | options;
        slot->check = field->check;
        slot->value.obj = madi_obj_add_ref(result, v);
    }

    check_rules(whole, result, type, NULL, NULL, NULL);

    for (int i = 0; i < shape->field_count; i++) {
        struct madi_field *field = &shape->fields[i];
        madi_obj_t *v;

        find_data(whole, result, get_key(whole, result, type, field), &v);

        if (v != NULL)
            keep_in(type, field, v);
    }

    if (!is_changed)
        return;

    if (is_record)
        MADI_RECORD(whole)->more = madi_obj_add_ref(whole, result);

    else
        MADI_SLOTS_EACH(result->o.slots, name, slot, {
            madi_map_set_checked(MADI_MAP(whole), madi_obj_clone(name), madi_obj_get_value_from_slot(result, slot));
        });

    madi_scope_stack_pop(local);
}

// Sees a record, or a map with text as its keys, as another type. All of them have the same data
static void as_record_obj(madi_obj_t *self, madi_scope_t *local) {
    madi_obj_t *type = MADI_ARG(0), *whole = madi_record_get_whole(self);

    if (MADI_OBJ_IS_RECORD(whole))
        check_instance(whole);

    else if (whole == MADI_VM->t_map || !madi_obj_has_data_of(whole, MADI_VM->t_map))
        madi_vm_raise_cstr(MADI_VM, "Only a record or a map with values can be seen as something else");

    if (!MADI_OBJ_IS_DECLARED(type))
        madi_vm_raise_cstr(MADI_VM, "as needs a type with fields, which %s isn't", madi_check_describe(type));

    if (MADI_OBJ_IS_RECORD(whole) && madi_obj_parent(whole) == type)
        MADI_RETURN(whole);

    struct madi_shape *shape = SHAPE(type);

    madi_record_close(type);

    add_missing(whole, type, local);
    madi_obj_t *result = madi_obj_alloc(type);

    MADI_RECORD(result)->is_lens = true;
    MADI_RECORD(result)->more = madi_obj_add_ref(result, whole);

    // It's about something that was already there
    result->o.made = whole->o.made;

    for (int i = 0; i < shape->field_count; i++) {
        struct madi_field *field = &shape->fields[i];

        *madi_slots_set(result->o.slots, MADI_VM, MADI_OBJ(field->name)) = (struct madi_slot){
            .type_and_option = MADI_SLOT_TYPE_LINK,
            .check = field->check,
            .value.obj = MADI_NIL,
        };
    }

    MADI_RETURN(result);
}

// Returns the record that a lens shows, or anything else as it is
madi_obj_t *madi_record_get_whole(madi_obj_t *self) {
    return MADI_OBJ_IS_LENS(self) ? MADI_RECORD(self)->more : self;
}

// Has to wait for a type that knows its type
void madi_record_add_raw(madi_obj_t *self, madi_obj_t *name, madi_obj_t *v) {
    madi_vm_t *vm = MADI_VM;
    madi_obj_t **more = &MADI_RECORD(self)->more;

    if (*more == NULL) {
        *more = madi_obj_alloc(vm->t_obj);
        (*more)->o.slots = madi_slots_alloc(vm);
    }

    *madi_slots_set((*more)->o.slots, vm, MADI_OBJ(madi_str_share_name(MADI_STR(madi_obj_clone(name))))) =
        (struct madi_slot){
            .type_and_option = MADI_SLOT_TYPE_OBJ | (int)MADI_SLOT_OPTION_RAW,
            .value.obj = madi_obj_add_ref(*more, v),
        };
}

static int compare_names(const void *a, const void *b) {
    return vec_cmp(MADI_SEQ_DATA(*(madi_obj_t *const *)a), MADI_SEQ_DATA(*(madi_obj_t *const *)b));
}

// Returns the names of what other types added, in order. Looking at it as one shouldn't make a difference, so it leaves
// out defaults that nobody has set. A longer text or list could have changed since, so those are in it
vec_t *madi_record_get_added(madi_obj_t *self) {
    madi_vm_t *vm = MADI_VM;
    madi_obj_t *more = MADI_OBJ_IS_LENS(self) ? NULL : MADI_RECORD(self)->more;
    vec_t *names = vec_ptr_alloc();

    if (more == NULL)
        return names;

    MADI_SLOTS_EACH(more->o.slots, name, slot, {
        madi_obj_t *v = madi_obj_get_value_from_slot(more, slot);
        bool is_untouched = MADI_SLOT_HAS_OPTION(slot, MADI_SLOT_OPTION_DEFAULT) &&
                            (v == vm->t_nil || v == vm->t_true || v == vm->t_false || MADI_OBJ_IS_TYPE(v, vm->t_num) ||
                             MADI_OBJ_IS_TYPE(v, vm->t_char) ||
                             ((MADI_OBJ_IS_TYPE(v, vm->t_str) || MADI_OBJ_IS_TYPE(v, vm->t_list)) && v != vm->t_str &&
                              v != vm->t_list && VEC_COUNT(MADI_SEQ_DATA(v)) == 0) ||
                             (MADI_OBJ_IS_TYPE(v, vm->t_map) && v != vm->t_map &&
                              VEC_COUNT(MADI_SEQ_DATA(madi_map_keys(MADI_MAP(v)))) == 0));

        if (!is_untouched)
            vec_ptr_push(names, name);
    });

    if (VEC_COUNT(names) > 1)
        qsort(names->first, (size_t)VEC_COUNT(names), sizeof(madi_obj_t *), compare_names);

    return names;
}

// Same as a map with the values, only for the standard library
static void added_record(madi_obj_t *self, madi_scope_t *local) {
    check_instance(self);
    madi_map_t *result = madi_map_new(MADI_VM);
    vec_t *names = madi_record_get_added(self);

    VEC_EACH_PTR(names, i, name, {
        madi_obj_t *more = MADI_RECORD(self)->more;
        madi_map_set(result, madi_obj_clone(name), madi_obj_get_value_from_slot(more, madi_obj_get_slot(more, name)));
    });
    vec_free(names);
    MADI_RETURN(result);
}

// Adds these values. The ones that another record has too are as known as they are there, and the first type that has
// others checks them
static void take_added_record_obj_map(madi_obj_t *self, madi_scope_t *local) {
    madi_vm_t *vm = MADI_VM;

    check_instance(self);
    check_instance(MADI_ARG(0));
    check_not_lens(self);
    check_not_lens(MADI_ARG(0));

    madi_obj_t *from = MADI_RECORD(MADI_ARG(0))->more, *more = madi_obj_alloc(vm->t_obj);
    vec_t *names = MADI_SEQ_DATA(madi_map_keys(MADI_MAP(MADI_ARG(1))));

    more->o.slots = madi_slots_alloc(vm);

    VEC_EACH_PTR(names, i, one, {
        if (!MADI_OBJ_IS_TYPE(MADI_OBJ(one), vm->t_str))
            madi_vm_raise_cstr(vm, "The name of a field is a String, not %s", madi_check_describe(MADI_OBJ(one)));

        madi_obj_t *name = MADI_OBJ(madi_str_share_name(MADI_STR(madi_obj_clone(MADI_OBJ(one)))));
        struct madi_slot *known = from == NULL ? NULL : madi_obj_get_slot(from, name);
        struct madi_slot slot = {.type_and_option = MADI_SLOT_TYPE_OBJ};

        if (known != NULL)
            slot = *known;

        slot.value.obj = madi_obj_add_ref(more, madi_map_get(MADI_MAP(MADI_ARG(1)), name));
        *madi_slots_set(more->o.slots, vm, name) = slot;
    });

    if (VEC_COUNT(names) > 0)
        MADI_RECORD(self)->more = madi_obj_add_ref(self, more);

    MADI_RETURN(self);
}

// The record that a lens shows, or Nil for anything else
static void whole_record(madi_obj_t *self, madi_scope_t *local) {
    madi_obj_t *whole = madi_record_get_whole(self);

    MADI_RETURN(whole != self ? whole : MADI_NIL);
}

// Takes the type and the fields of another record, which gets the ones that this had. Whoever has this one
// still has it
static void become_record_obj(madi_obj_t *self, madi_scope_t *local) {
    madi_obj_t *other = MADI_ARG(0);
    madi_view_t *view = self->o.view;
    madi_slots_t *slots = self->o.slots;
    bool is_frozen = madi_obj_is_frozen(self);

    check_instance(self);
    check_instance(other);

    if (MADI_OBJ_IS_LENS(self) != MADI_OBJ_IS_LENS(other))
        madi_vm_raise_cstr(MADI_VM, "A record can't become one that shows another");

    madi_obj_check_reach(self, NULL);
    madi_obj_check_reach(other, NULL);
    MADI_VM->lookup_version++;
    self->o.view = other->o.view;
    self->o.slots = other->o.slots;
    other->o.view = view;
    other->o.slots = slots;

    if (self->o.slots != NULL)
        self->o.slots->is_frozen = is_frozen;

    MADI_RETURN(self);
}

// Puts a value in a field, also in a frozen record. For one that became another, whose old values belong in there
static void put_field_record_str_obj(madi_obj_t *self, madi_scope_t *local) {
    check_instance(self);
    struct madi_slot *slot = madi_obj_get_slot(self, MADI_ARG(0));

    if (slot == NULL)
        madi_vm_raise_cstr(MADI_VM, "Cannot find slot named %s", MADI_ARG(0));

    madi_obj_check_reach(self, NULL);
    madi_obj_set_value_on_slot(self, slot, MADI_ARG(1));
    MADI_RETURN(self);
}

// A type stays the same, so there's no need for another one
static void clone_record(madi_obj_t *self, madi_scope_t *local) {
    check_not_lens(self);
    MADI_RETURN(MADI_OBJ_IS_INSTANCE(self) ? madi_obj_clone(self) : self);
}

static madi_obj_t *get_declared(madi_obj_t *self) {
    madi_obj_t *type = MADI_OBJ_IS_INSTANCE(self) ? madi_obj_parent(self) : self;

    if (!MADI_OBJ_IS_DECLARED(type))
        raise_needs_fields(type);

    return type;
}

static void fields_record(madi_obj_t *self, madi_scope_t *local) {
    madi_obj_t *type = get_declared(self);
    madi_list_t *names = madi_list_new(MADI_VM);

    for (int i = 0; i < SHAPE(type)->field_count; i++)
        vec_ptr_push(MADI_SEQ_DATA(names), madi_obj_clone(MADI_OBJ(SHAPE(type)->fields[i].name)));

    MADI_RETURN(names);
}

// What the error says when there's no field with the name
static void no_field_record_str(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(explain_no_field(get_declared(self), MADI_STR(MADI_ARG(0))));
}

// The name that the data has for a field, and before it got that one
static void keys_record_str(madi_obj_t *self, madi_scope_t *local) {
    madi_obj_t *type = get_declared(self);
    struct madi_field *field = get_field(type, MADI_ARG(0));
    madi_list_t *result = madi_list_new(MADI_VM);

    if (field == NULL)
        madi_vm_raise_cstr(MADI_VM, "%s", explain_no_field(type, MADI_STR(MADI_ARG(0))));

    madi_str_t *key = field->name;

    for (int i = 0; key != NULL; key = madi_record_get_former(type, field->name, i++))
        vec_ptr_push(MADI_SEQ_DATA(result), madi_obj_add_ref(MADI_OBJ(result), madi_obj_clone(MADI_OBJ(key))));

    MADI_RETURN(result);
}

static void field_type_record_str(madi_obj_t *self, madi_scope_t *local) {
    madi_obj_t *type = get_declared(self);

    madi_record_close(type);
    struct madi_field *field = get_field(type, MADI_ARG(0));

    if (field == NULL)
        madi_vm_raise_cstr(MADI_VM, "%s", explain_no_field(type, MADI_STR(MADI_ARG(0))));

    MADI_RETURN(field->check);
}

// Whether the field can be left out because it has a default
static void has_default_record_str(madi_obj_t *self, madi_scope_t *local) {
    struct madi_field *field = get_field(get_declared(self), MADI_ARG(0));

    MADI_RETURN(field != NULL && field->first != NULL ? MADI_TRUE : MADI_FALSE);
}

// What the default gives in a list, which is empty without one
static void default_record_str(madi_obj_t *self, madi_scope_t *local) {
    madi_obj_t *type = get_declared(self);

    madi_record_close(type);
    struct madi_field *field = get_field(type, MADI_ARG(0));
    madi_list_t *result = madi_list_new(MADI_VM);

    madi_scope_stack_push(local, MADI_OBJ(result));

    if (field != NULL && field->first != NULL)
        vec_ptr_push(MADI_SEQ_DATA(result),
                     madi_obj_add_ref(MADI_OBJ(result), get_value(get_block(type, field), field->first)));

    MADI_RETURN(result);
}

static void is_type_record(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(MADI_OBJ_IS_INSTANCE(self) ? MADI_FALSE : MADI_TRUE);
}

static void is_same_record_obj(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(self == MADI_ARG(0) ? MADI_TRUE : MADI_FALSE);
}

// Finishes total += amount for whoever called the function that calls this. Only for the standard library,
// so that a program can't use it to change a variable of the host
static void replace_read_obj(madi_obj_t *self, madi_scope_t *local) {
    madi_scope_t *function = local->caller;

    if (function->world != NULL || function->caller == NULL ||
        !madi_scope_replace_last_read(function->caller, MADI_ARG(0)))
        madi_vm_raise_cstr(MADI_VM, "Cannot assign the result without a variable");

    MADI_RETURN(MADI_ARG(0));
}

static void base_limit(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(LIMIT(self)->base != NULL ? LIMIT(self)->base : MADI_NIL);
}

// The type that a range is made from
static void holder_limit(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(LIMIT(self)->holder != NULL && LIMIT(self)->item == NULL ? LIMIT(self)->holder : MADI_NIL);
}

// The ends of a range, or Nil
static void low_limit(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(LIMIT(self)->low != NULL ? LIMIT(self)->low : MADI_NIL);
}

static void high_limit(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(LIMIT(self)->high != NULL ? LIMIT(self)->high : MADI_NIL);
}

// What text can be made of, or Nil. It can't be changed
static void set_limit(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(LIMIT(self)->set != NULL ? MADI_OBJ(LIMIT(self)->set) : MADI_NIL);
}

// What's in the lists or maps of List(Integer) and Map(String, Integer)
static void item_limit(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(LIMIT(self)->item != NULL ? LIMIT(self)->item : MADI_NIL);
}

static void key_limit(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(LIMIT(self)->key != NULL ? LIMIT(self)->key : MADI_NIL);
}

static void values_limit(madi_obj_t *self, madi_scope_t *local) {
    madi_list_t *values = madi_list_new(MADI_VM);

    if (LIMIT(self)->values != NULL)
        VEC_EACH_PTR(MADI_SEQ_DATA(LIMIT(self)->values), i, v, vec_ptr_push(MADI_SEQ_DATA(values), copy_value(v)));

    MADI_RETURN(values);
}

// Older recordings are from when only the same one was equal
static void eq_limit_obj(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(self == MADI_ARG(0) ||
                        (!madi_hold_is_off(MADI_VM, local->world) && madi_check_is_same(self, MADI_ARG(0)))
                    ? MADI_TRUE
                    : MADI_FALSE);
}

// What a value has to be, in words
static void phrase_obj(madi_obj_t *self, madi_scope_t *local) {
    madi_str_t *result = madi_str_new(MADI_VM);

    add_check(MADI_SEQ_DATA(result), self);
    MADI_RETURN(result);
}

// What's wrong with a value for something with a name, or Nil
static void problem_obj_str_str_obj(madi_obj_t *self, madi_scope_t *local) {
    if (madi_check_fits(MADI_ARG(2), self))
        MADI_RETURN(MADI_NIL);

    MADI_RETURN(madi_check_explain(MADI_VM, MADI_STR(MADI_ARG(0)), " of ", MADI_STR(MADI_ARG(1)), self, MADI_ARG(2)));
}

// True and False have their own, so this is for everything else
static void choose_obj(madi_obj_t *self, madi_scope_t *local) {
    madi_str_t *result = madi_str_new(MADI_VM);

    add_cstr(MADI_SEQ_DATA(result), "What's before ? must be True or False, not ");
    add_value(MADI_SEQ_DATA(result), self);
    raise_at(local, local->caller->current, result);
}

void madi_record_lib_init(madi_vm_t *vm) {
    madi_obj_t *record = vm->t_record, *limit = vm->t_limit, *obj = vm->t_obj, *f = vm->t_func, *str = vm->t_str;
    madi_obj_t *core = MADI_OBJ(vm->core);

    madi_obj_set_cfunc_madi(core, "type", type_f, (madi_obj_t *)-1);
    madi_obj_set_cfunc_madi(core, "one_of", one_of, (madi_obj_t *)-1);
    madi_obj_set_cfunc_madi(core, "_map_of", map_of_obj, obj, NULL);
    madi_obj_set_cfunc_madi(core, "text_of", text_of, str, NULL);
    madi_obj_set_cfunc_madi(core, "text_of", text_of, str, vm->t_int, NULL);
    madi_obj_set_cfunc_madi(core, "text_of", text_of, str, vm->t_int, vm->t_int, NULL);
    madi_obj_set_cfunc_madi(obj, "_maybe", maybe_obj, NULL);
    madi_obj_set_cfunc_madi(obj, "_phrase", phrase_obj, NULL);
    madi_obj_set_cfunc_madi(obj, "_called", called_obj_str, str, NULL);
    madi_obj_set_cfunc_madi(obj, "where", where_obj, (madi_obj_t *)-1);
    madi_obj_set_cfunc_madi(obj, "_problem", problem_obj_str_str_obj, str, str, obj, NULL);
    madi_obj_set_cfunc_madi(vm->t_num, "from", from_num_num, vm->t_num, NULL);
    madi_obj_set_cfunc_madi(vm->t_num, "from", from_num_num, vm->t_num, vm->t_num, NULL);
    madi_obj_set_cfunc_madi(obj, "?", choose_obj, (madi_obj_t *)-1);

    madi_obj_set_cfunc_madi(vm->t_madi, "_settings", settings_link_f, f, NULL);
    madi_global_set("Record", record);
    madi_obj_set_cfunc_madi(record, "at", at_record, (madi_obj_t *)-1);
    madi_obj_set_cfunc_madi(record, "_alloc", alloc_record_, NULL);
    madi_obj_set_cfunc_madi(record, "clone", clone_record, NULL);
    madi_obj_set_cfunc_madi(record, "with", with_record_f, f, NULL);
    madi_obj_set_cfunc_madi(record, "_keys", keys_record_str, str, NULL);
    madi_obj_set_cfunc_madi(record, "as", as_record_obj, obj, NULL);
    madi_obj_set_cfunc_madi(vm->t_map, "as", as_record_obj, obj, NULL);
    madi_obj_set_cfunc_madi(record, "_added", added_record, NULL);
    madi_func_set_leaf(record, "_added");
    madi_obj_set_cfunc_madi(record, "_take_added", take_added_record_obj_map, record, vm->t_map, NULL);
    madi_obj_set_cfunc_madi(record, "_whole", whole_record, NULL);
    madi_obj_set_cfunc_madi(record, "_become", become_record_obj, obj, NULL);
    madi_obj_set_cfunc_madi(record, "_put_field", put_field_record_str_obj, vm->t_str, obj, NULL);
    madi_obj_set_cfunc_madi(record, "_fill", fill_record_map, vm->t_map, NULL);
    madi_obj_set_cfunc_madi(record, "_fields", fields_record, NULL);
    madi_func_set_leaf(record, "_fields");
    madi_obj_set_cfunc_madi(record, "_field_type", field_type_record_str, str, NULL);
    madi_obj_set_cfunc_madi(record, "_default", default_record_str, str, NULL);
    madi_obj_set_cfunc_madi(record, "_no_field", no_field_record_str, str, NULL);
    madi_obj_set_cfunc_madi(record, "_default?", has_default_record_str, str, NULL);
    madi_func_set_leaf(record, "_default?");
    madi_obj_set_cfunc_madi(record, "_type?", is_type_record, NULL);
    madi_func_set_leaf(record, "_type?");
    madi_obj_set_cfunc_madi(record, "_same?", is_same_record_obj, obj, NULL);
    madi_obj_set_cfunc_madi(record, "_replace_read", replace_read_obj, obj, NULL);
    madi_obj_set_cfunc_madi(vm->t_num, "_replace_read", replace_read_obj, obj, NULL);
    madi_obj_set_cfunc_madi(vm->t_str, "_replace_read", replace_read_obj, obj, NULL);

    madi_global_set("OneOf", limit);
    LIMIT(vm->t_answer)->holder = vm->t_bool;
    madi_obj_freeze(vm->t_answer);
    madi_global_set(".answer", vm->t_answer);
    madi_obj_set_cfunc_madi(limit, "==", eq_limit_obj, obj, NULL);
    madi_obj_set_cfunc_result(limit, vm->t_bool, "==", NULL);
    madi_obj_set_cfunc_madi(limit, "_base", base_limit, NULL);
    madi_func_set_leaf(limit, "_base");
    madi_obj_set_cfunc_madi(limit, "_holder", holder_limit, NULL);
    madi_func_set_leaf(limit, "_holder");
    madi_obj_set_cfunc_madi(limit, "_low", low_limit, NULL);
    madi_func_set_leaf(limit, "_low");
    madi_obj_set_cfunc_madi(limit, "_high", high_limit, NULL);
    madi_func_set_leaf(limit, "_high");
    madi_obj_set_cfunc_madi(limit, "_characters", set_limit, NULL);
    madi_func_set_leaf(limit, "_characters");
    madi_obj_set_cfunc_madi(limit, "_item", item_limit, NULL);
    madi_func_set_leaf(limit, "_item");
    madi_obj_set_cfunc_madi(limit, "_key", key_limit, NULL);
    madi_func_set_leaf(limit, "_key");
    madi_obj_set_cfunc_madi(limit, "values", values_limit, NULL);
    madi_func_set_leaf(limit, "values");
}
