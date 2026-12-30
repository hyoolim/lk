#include "lib.h"
#include "task.h"
#include <string.h>
#define SHAPE(v) (MADI_RECORD(v)->shape)
#define LIMIT(v) (MADI_LIMIT(v))

static struct madi_field *get_field(madi_obj_t *type, madi_obj_t *name);

// Lists and maps in a field remember what its type says about what's in them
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

static void alloc_record(madi_obj_t *self, madi_obj_t *source) {
    self->o.slots = madi_slots_alloc(MADI_VM_OF(self));

    // Types share this function, but only what's copied from a record has anything to copy
    if (MADI_OBJ_IS_INSTANCE(source))
        madi_obj_copy_slots(self, source);
}

static MADI_OBJ_DEF_MARK_FUNC(mark_record) {
    struct madi_shape *shape = SHAPE(self);

    if (shape == NULL)
        return;

    for (int i = 0; i < shape->field_count; i++) {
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

    if (shape->made != NULL)
        madi_made_free(shape->made);

    vec_free(shape->pending);
    mem_free(shape);
}

static void alloc_limit(madi_obj_t *self, madi_obj_t *parent) {
    LIMIT(self)->base = LIMIT(parent)->base;
    LIMIT(self)->values = LIMIT(parent)->values;
    LIMIT(self)->holder = LIMIT(parent)->holder;
    LIMIT(self)->item = LIMIT(parent)->item;
    LIMIT(self)->low = LIMIT(parent)->low;
    LIMIT(self)->high = LIMIT(parent)->high;
    LIMIT(self)->phrase = LIMIT(parent)->phrase;
    LIMIT(self)->condition = LIMIT(parent)->condition;
}

static MADI_OBJ_DEF_MARK_FUNC(mark_limit) {
    mark(LIMIT(self)->base);
    mark(MADI_OBJ(LIMIT(self)->values));
    mark(LIMIT(self)->holder);
    mark(LIMIT(self)->item);
    mark(LIMIT(self)->low);
    mark(LIMIT(self)->high);
    mark(MADI_OBJ(LIMIT(self)->phrase));
    mark(MADI_OBJ(LIMIT(self)->condition));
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

static void add_kind(vec_t *text, madi_obj_t *type) {
    madi_str_t *name = get_name(type);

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

static void add_check(vec_t *text, madi_obj_t *check) {
    if (MADI_OBJ_IS_LIMIT(check) && LIMIT(check)->base != NULL) {
        add_check(text, LIMIT(check)->base);
        add_cstr(text, " or Nil");

    } else if (MADI_OBJ_IS_LIMIT(check) && LIMIT(check)->values != NULL) {
        add_cstr(text, "one of ");
        VEC_EACH_PTR(MADI_SEQ_DATA(LIMIT(check)->values), i, v, if (i > 0) add_cstr(text, ", "); add_value(text, v););

    } else if (MADI_OBJ_IS_LIMIT(check) && LIMIT(check)->item != NULL) {
        add_kind(text, LIMIT(check)->holder);
        add_cstr(text, LIMIT(check)->holder == MADI_VM_OF(check)->t_map ? " where each value is " : " where each is ");
        add_check(text, LIMIT(check)->item);

    } else if (MADI_OBJ_IS_LIMIT(check) && LIMIT(check)->condition != NULL) {
        madi_obj_t *holder = LIMIT(check)->holder;

        add_check(text, holder);
        add_cstr(text,
                 !MADI_OBJ_IS_LIMIT(holder)                                     ? " with "
                 : LIMIT(holder)->condition != NULL                             ? " and "
                 : LIMIT(holder)->values != NULL || LIMIT(holder)->item != NULL ? ", with "
                                                                                : " with ");
        add_str(text, LIMIT(check)->phrase);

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

// Returns the first value in a list or map that isn't what the others have to be, or NULL
static madi_obj_t *find_misfit(madi_obj_t *v, madi_obj_t *item) {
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
        madi_obj_t *misfit = find_misfit(v, LIMIT(check)->item);

        // With a condition the items can be fine
        if (misfit != NULL) {
            add_cstr(text, " with ");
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

// Like "scores of Team can only hold an Integer, not 'high'"
madi_str_t *madi_check_explain_hold(madi_hold_t *hold, madi_obj_t *v) {
    madi_vm_t *vm = MADI_VM_OF(hold);
    madi_str_t *name = madi_str_new(vm);

    if (hold->is_inside)
        add_cstr(MADI_SEQ_DATA(name), "What's in ");

    add_str(MADI_SEQ_DATA(name), hold->name);
    return explain(
        vm, name, " of ", hold->owner != NULL ? get_name(hold->owner) : NULL, " can only hold ", hold->item, v);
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
        madi_scope_ask(args);
        args->is_condition = true;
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
        if (LIMIT(check)->item != NULL)
            return v != LIMIT(check)->holder && MADI_OBJ_IS_TYPE(v, LIMIT(check)->holder) &&
                   (madi_hold_has_only(madi_hold_of(v), LIMIT(check)->item) ||
                    find_misfit(v, LIMIT(check)->item) == NULL);

        if (LIMIT(check)->holder == NULL || !madi_check_fits(v, LIMIT(check)->holder))
            return false;

        if (LIMIT(check)->condition != NULL)
            return holds_for(LIMIT(check), v);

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

// Whether both are the same, or types that were made from the same things, such as list_of(Integer) and
// list_of(Integer). Those with methods of their own are only the same as themselves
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

    if (x->values != NULL) {
        if (VEC_COUNT(MADI_SEQ_DATA(x->values)) != VEC_COUNT(MADI_SEQ_DATA(y->values)))
            return false;

        VEC_EACH_PTR(MADI_SEQ_DATA(x->values), i, one, {
            if (!madi_check_is_same(one, VEC_AT_PTR(MADI_SEQ_DATA(y->values), i)))
                return false;
        });
    }

    return is_same_or_none(x->base, y->base) && is_same_or_none(x->holder, y->holder) &&
           is_same_or_none(x->item, y->item) && is_same_or_none(x->low, y->low) && is_same_or_none(x->high, y->high);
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

        if (!MADI_OBJ_IS_LIMIT(a) || limit->holder == NULL || LIMIT(a)->holder == NULL)
            return false;

        if (limit->item != NULL)
            return LIMIT(a)->item != NULL && LIMIT(a)->holder == limit->holder &&
                   madi_check_is_within(LIMIT(a)->item, limit->item);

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

    if (LIMIT(check)->values != NULL || LIMIT(check)->condition != NULL || check == MADI_VM_OF(check)->t_answer)
        return false;

    if (LIMIT(check)->base != NULL)
        return madi_check_is_lasting(LIMIT(check)->base);

    if (LIMIT(check)->item != NULL)
        return madi_check_is_lasting(LIMIT(check)->item);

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
                   madi_check_distance(LIMIT(check)->item);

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

static madi_str_t *explain_no_field(madi_obj_t *type, madi_str_t *name) {
    struct madi_shape *shape = SHAPE(type);
    madi_str_t *result = madi_str_new(MADI_VM_OF(type)), *nearest = NULL;
    vec_t *text = MADI_SEQ_DATA(result);
    int fewest = VEC_COUNT(MADI_SEQ_DATA(name)) > 4 ? 3 : 2;

    for (int i = 0; i < shape->field_count; i++) {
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

    } else if (shape->field_count > 0) {
        add_cstr(text, ". It has ");

        for (int i = 0; i < shape->field_count; i++) {
            if (i > 0)
                add_cstr(text, ", ");

            add_str(text, shape->fields[i].name);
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

    return get_field(type, member->v) != NULL || madi_obj_find_slot(type, member->v, false, NULL) != NULL;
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

// Runs code as if it was in the scope, and returns its value
static madi_obj_t *run_in(madi_scope_t *scope, madi_instr_t *first) {
    madi_vm_t *vm = MADI_VM_OF(scope);
    madi_scope_t *frame = madi_scope_new(vm);

    frame->first = frame->next = first;
    frame->type = MADI_SCOPE_TYPE_APPLY;
    frame->scope = scope;
    frame->self = scope->self;
    frame->receiver = scope->receiver;
    frame->return_to = NULL;
    frame->parent = scope;
    frame->world = scope->world;
    madi_scope_stay_in(frame, scope);
    madi_vm_do_eval_func(vm);
    return madi_scope_stack_peek(frame);
}

// Declaring
// Returns the first name that nothing has yet, or NULL
static madi_instr_t *find_missing(madi_scope_t *scope, madi_instr_t *instr) {
    for (; instr != NULL; instr = instr->next) {
        if (instr->type == MADI_INSTR_TYPE_SCOPE_MSG &&
            madi_obj_find_slot(MADI_OBJ(scope), instr->v, true, NULL) == NULL)
            return instr;

        if ((instr->type == MADI_INSTR_TYPE_APPLY || instr->type == MADI_INSTR_TYPE_LIST) && instr->v != NULL) {
            madi_instr_t *found = find_missing(scope, MADI_INSTR(instr->v));

            if (found != NULL)
                return found;
        }
    }

    return NULL;
}

static madi_str_t *explain_not_type(madi_obj_t *type, struct madi_field *field, bool is_missing) {
    madi_str_t *result = madi_str_new(MADI_VM_OF(type));
    vec_t *text = MADI_SEQ_DATA(result);

    add_str(text, field->name);
    add_cstr(text, " needs a type, ");
    add_cstr(text, is_missing ? "and there's no " : "which isn't what ");
    madi_instr_t *missing =
        is_missing && field->call != NULL ? find_missing(SHAPE(type)->block->scope, field->call) : field->type;

    add_str(text, MADI_STR(missing->v));
    add_cstr(text, is_missing ? "" : " is");
    return result;
}

// Runs the code of a type such as list_of(Integer)
madi_obj_t *madi_check_run(madi_scope_t *scope, madi_instr_t *first) {
    madi_obj_t *check = run_in(scope, first);

    if (!madi_check_is_type(check))
        madi_vm_raise_cstr(MADI_VM_OF(scope),
                           "After : and -> there has to be a type, and %s gives %s",
                           MADI_STR(first->v),
                           madi_check_describe(check));

    return check;
}

// Returns false if there's nothing with the name yet, as for a type that's in its own field
static bool find_check(madi_obj_t *type, struct madi_field *field, madi_scope_t *at) {
    madi_vm_t *vm = MADI_VM_OF(type);
    madi_scope_t *scope = SHAPE(type)->block->scope;

    if (field->check != NULL)
        return true;

    madi_obj_t *owner = NULL, *check;

    if (field->call != NULL) {
        if (find_missing(scope, field->call) != NULL)
            return false;

        check = madi_check_run(scope, field->call);

    } else {
        struct madi_slot *slot = madi_obj_find_slot(MADI_OBJ(scope), field->type->v, true, &owner);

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
    return true;
}

// From here on the type stays as it is, so that code can be checked against it
void madi_record_close(madi_obj_t *type) {
    madi_vm_t *vm = MADI_VM_OF(type);
    struct madi_shape *shape = SHAPE(type);
    madi_scope_t *at = vm->current_scope->caller;

    if (shape->is_closed)
        return;

    for (int i = 0; i < shape->field_count; i++) {
        if (!find_check(type, &shape->fields[i], at))
            raise_at(at, shape->fields[i].type, explain_not_type(type, &shape->fields[i], true));
    }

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
    raise_at(
        local->caller,
        at,
        madi_str_new_from_cstr(MADI_VM_OF(local), "A type can only have fields such as x : Number or x : Number = 0"));
}

// Reads x : Number, x : Number? or x : Number = 0
static struct madi_field read_field(madi_scope_t *local, madi_instr_t *instr) {
    if (!is_define(instr))
        raise_not_fields(local, instr);

    struct madi_field field = {.name = MADI_STR(MADI_INSTR(instr->next->v)->v)};
    bool has_default = vec_str_cmp_cstr(MADI_SEQ_DATA(instr->v), ":=") == 0;
    uint32_t c = vec_str_get(MADI_SEQ_DATA(field.name), 0);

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

    if (c < 'a' || c > 'z')
        raise_at(local->caller,
                 instr,
                 madi_str_new_from_cstr(MADI_VM_OF(local), "The name of a field starts with a small letter"));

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

// ext map - funcs
static void type_f(madi_obj_t *self, madi_scope_t *local) {
    madi_lfunc_t *block = madi_func_check_madi_code(MADI_ARG(0));
    struct madi_made *made = madi_made_read(local, block);

    if (made != NULL) {
        madi_obj_t *found = madi_made_find(made);

        if (found != NULL) {
            madi_made_free(made);
            MADI_RETURN(found);
        }
    }

    madi_obj_t *type = madi_obj_alloc_type(MADI_VM->t_record, sizeof(madi_record_t));
    int count = 0, rule_count = 0;

    for (madi_instr_t *i = block->first; i != NULL; i = i->next) {
        count++;
        rule_count += is_rule(i);
    }

    // Keeps it while the names are looked up
    madi_scope_stack_push(local, type);

    if (type->o.slots == NULL)
        type->o.slots = madi_slots_alloc(MADI_VM_OF(type));

    struct madi_shape *shape = SHAPE(type) = mem_alloc(sizeof(struct madi_shape));

    shape->pending = vec_ptr_alloc();
    shape->fields = count > 0 ? mem_alloc(sizeof(struct madi_field) * count) : NULL;
    shape->rules = rule_count > 0 ? mem_alloc(sizeof(struct madi_rule) * rule_count) : NULL;
    shape->block = MADI_LFUNC(madi_obj_add_ref(type, MADI_OBJ(block)));

    // From here on it's freed together with the type, also after an error
    if (made != NULL)
        madi_made_add(made, type);

    if (block->cf.sig_def != NULL)
        raise_not_fields(local, block->cf.sig_def);

    for (madi_instr_t *i = block->first; i != NULL; i = i->next->next) {
        if (is_rule(i)) {
            shape->rules[shape->rule_count] = read_rule(local, type, i);
            shape->rule_count++;
            continue;
        }

        struct madi_field field = read_field(local, i);

        if (get_field(type, MADI_OBJ(field.name)) != NULL)
            madi_vm_raise_cstr(MADI_VM, "The type has two fields named %s", field.name);

        shape->fields[shape->field_count++] = field;
        find_check(type, &shape->fields[shape->field_count - 1], local->caller);
    }

    if (made != NULL)
        made->is_ready = true;

    MADI_RETURN(type);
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

static void limit_items(madi_obj_t *self, madi_scope_t *local, madi_obj_t *holder, const char *name) {
    if (!madi_check_is_type(MADI_ARG(0)))
        madi_vm_raise_cstr(MADI_VM,
                           "%s needs a type, such as String, not %s",
                           madi_str_new_from_cstr(MADI_VM, name),
                           madi_check_describe(MADI_ARG(0)));

    madi_obj_t *limit = madi_obj_alloc(MADI_VM->t_limit);

    LIMIT(limit)->holder = holder;
    LIMIT(limit)->item = madi_obj_add_ref(limit, MADI_ARG(0));
    MADI_RETURN(limit);
}

static void list_of_obj(madi_obj_t *self, madi_scope_t *local) {
    limit_items(self, local, MADI_VM->t_list, "list_of");
}

static void map_of_obj(madi_obj_t *self, madi_scope_t *local) {
    limit_items(self, local, MADI_VM->t_map, "map_of");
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

    MADI_SET_OPTION(limit->condition->cf.opts, MADI_FUNC_IS_ASSIGNED);
    MADI_RETURN(limit);
}

// The same type with another name for errors
static void called_obj_str(madi_obj_t *self, madi_scope_t *local) {
    madi_limit_t *limit = limit_type(self, "_called");

    limit->phrase = MADI_STR(madi_obj_clone(MADI_ARG(0)));
    MADI_RETURN(limit);
}

// Making records
static madi_obj_t *get_value(madi_lfunc_t *block, madi_instr_t *first) {
    if (first->next == NULL && (first->type == MADI_INSTR_TYPE_NUM || first->type == MADI_INSTR_TYPE_STR ||
                                first->type == MADI_INSTR_TYPE_CHAR))
        return madi_obj_clone(first->v);

    // Runs around the record instead of inside of it, so that x = x takes the x from around it
    return run_in(block->scope, first);
}

// A field with a type needs the value, and also what's in it for one like list_of(Number)
static madi_task_t *find_started(struct madi_field *field, madi_obj_t *v) {
    madi_vm_t *vm = MADI_VM_OF(v);

    if (!vm->has_calls || field->check == vm->t_obj)
        return NULL;

    if (madi_task_of(v) != NULL)
        return madi_task_of(v);

    return madi_check_has_part(field->check) ? madi_task_find_inside(v) : NULL;
}

static madi_obj_t *wait_for(madi_vm_t *vm, madi_lfunc_t *block, madi_task_t *on) {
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
    vm->eval_wait = on;
    madi_vm_do_eval_func(vm);
    return madi_scope_stack_peek(frame);
}

static madi_obj_t *wait_for_all(madi_vm_t *vm, madi_lfunc_t *block, struct madi_field *field, madi_obj_t *v) {
    for (madi_task_t *on; (on = find_started(field, v)) != NULL;) {
        madi_obj_t *value = wait_for(vm, block, on);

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

    for (madi_instr_t *i = start; i != NULL; i = i->next->next) {
        if (i->type != MADI_INSTR_TYPE_SCOPE_MSG || vec_str_cmp_cstr(MADI_SEQ_DATA(i->v), "=") != 0 ||
            i->next == NULL || i->next->type != MADI_INSTR_TYPE_APPLY || MADI_INSTR(i->next->v)->next == NULL)
            raise_at(at, i, madi_str_new_from_cstr(MADI_VM, "Fields are given by name, such as x = 1"));

        madi_instr_t *name = MADI_INSTR(i->next->v);
        struct madi_field *field = get_field(type, name->v);

        if (field == NULL)
            raise_at(at, i, explain_no_field(type, MADI_STR(name->v)));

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

void madi_record_check_rules(madi_obj_t *self, struct madi_slot *changed, madi_obj_t *v, madi_str_t *place) {
    madi_obj_t *type = madi_obj_parent(self);
    struct madi_shape *shape = SHAPE(type);

    for (int i = 0; i < shape->rule_count; i++) {
        struct madi_rule *rule = &shape->rules[i];
        madi_scope_t *args = start_condition(MADI_VM);

        if (args->o.slots == NULL)
            args->o.slots = madi_slots_alloc(MADI_VM);

        for (int j = 0; j < shape->field_count; j++) {
            madi_obj_t *name = MADI_OBJ(shape->fields[j].name);
            struct madi_slot *field = madi_obj_get_slot(self, name),
                             *slot = madi_slots_set(args->o.slots, MADI_VM, name);

            slot->type_and_option = MADI_SLOT_TYPE_OBJ;
            slot->check = MADI_VM->t_obj;
            slot->value.obj = field == changed ? v : madi_obj_get_value_from_slot(self, field);
            MADI_SLOT_SET_OPTION(slot, MADI_SLOT_OPTION_READONLY);
        }

        args->func = MADI_OBJ(rule->func);

        if (!ask_condition(MADI_VM, args, rule->func, "rule", rule->text))
            raise_broken(type, rule, args->o.slots, place);
    }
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

    for (madi_instr_t *i = block->first; i != NULL; i = i->next->next) {
        if (block->cf.sig_def != NULL || i->type != MADI_INSTR_TYPE_SCOPE_MSG ||
            vec_str_cmp_cstr(MADI_SEQ_DATA(i->v), "=") != 0 || i->next == NULL ||
            i->next->type != MADI_INSTR_TYPE_APPLY || MADI_INSTR(i->next->v)->next == NULL)
            raise_at(local->caller,
                     i,
                     madi_str_new_from_cstr(MADI_VM,
                                            "What a file gets instead is given by name, such as { Web = pretend }"));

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
    madi_str_t *missing = NULL;

    for (int i = 0; i < shape->field_count; i++) {
        struct madi_field *field = &shape->fields[i];

        if (madi_obj_get_slot(self, MADI_OBJ(field->name)) != NULL)
            continue;

        if (field->first != NULL) {
            madi_obj_t *v = get_value(shape->block, field->first);

            if (find_started(field, v) != NULL)
                v = wait_for_all(MADI_VM, shape->block, field, v);

            check_value(type, field, v, local->caller, field->first);
            set_field(self, field, v);

        } else if (field->is_optional) {
            set_field(self, field, MADI_NIL);

        } else {
            if (missing == NULL)
                missing = madi_str_new(MADI_VM);

            else
                add_cstr(MADI_SEQ_DATA(missing), ", ");

            add_str(MADI_SEQ_DATA(missing), field->name);
        }
    }

    if (missing != NULL) {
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
    static const char *names[] = {
        "return", "leave", "redo", "retry", "rescue", "include", "SCOPE", ":", ":=", "=", NULL};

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
           (limit->item == NULL || is_plain_check(limit->item));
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

// Returns false if making one could need anything but the values, such as a rule. The usual way does those
bool madi_maker_update(struct madi_maker *self, madi_obj_t *type, madi_lfunc_t *block) {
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

        if (field == NULL || !is_plain_check(field->check))
            return false;

        *madi_slots_set(self->slots, vm, MADI_OBJ(field->name)) =
            (struct madi_slot){.type_and_option = MADI_SLOT_TYPE_OBJ, .check = field->check};
        self->has_parts |= madi_check_has_part(field->check);
    }

    for (int i = 0; i < shape->field_count; i++) {
        struct madi_field *field = &shape->fields[i];

        if (madi_slots_get(self->slots, MADI_OBJ(field->name), madi_obj_hash_code(MADI_OBJ(field->name))) != NULL)
            continue;

        madi_obj_t *answer = field->first != NULL ? get_answer(shape->block, field->first) : NULL, *first = answer;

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

static void alloc_record_(madi_obj_t *self, madi_scope_t *local) {
    (void)local;
    raise_needs_fields(self);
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

static void with_record_f(madi_obj_t *self, madi_scope_t *local) {
    check_instance(self);
    madi_lfunc_t *block = madi_func_check_madi_code(MADI_ARG(0));
    madi_obj_t *result = madi_obj_clone(self);

    madi_scope_stack_push(local, result);
    fill(result, madi_obj_parent(self), block, block->first, NULL, local);

    // Only now, since changing one field after the other could break them halfway
    madi_record_check_rules(result, NULL, NULL, NULL);
    keep_fields(result, madi_obj_parent(self));
    MADI_RETURN(result);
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

// A type stays the same, so there's no need for another one
static void clone_record(madi_obj_t *self, madi_scope_t *local) {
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

static void is_type_record(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(MADI_OBJ_IS_INSTANCE(self) ? MADI_FALSE : MADI_TRUE);
}

static void is_same_record_obj(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(self == MADI_ARG(0) ? MADI_TRUE : MADI_FALSE);
}

// Finishes total += amount for whoever called the function that calls this. Only for the standard library,
// so that a program can't use it to change a variable of the host
static void replace_read_record_obj(madi_obj_t *self, madi_scope_t *local) {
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

// What's in the lists or maps of list_of and map_of
static void item_limit(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(LIMIT(self)->item != NULL ? LIMIT(self)->item : MADI_NIL);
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

    madi_obj_set_cfunc_madi(core, "type", type_f, f, NULL);
    madi_obj_set_cfunc_madi(core, "one_of", one_of, (madi_obj_t *)-1);
    madi_obj_set_cfunc_madi(core, "list_of", list_of_obj, obj, NULL);
    madi_obj_set_cfunc_madi(core, "map_of", map_of_obj, obj, NULL);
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
    madi_obj_set_cfunc_madi(record, "alloc", alloc_record_, NULL);
    madi_obj_set_cfunc_madi(record, "clone", clone_record, NULL);
    madi_obj_set_cfunc_madi(record, "with", with_record_f, f, NULL);
    madi_obj_set_cfunc_madi(record, "_become", become_record_obj, obj, NULL);
    madi_obj_set_cfunc_madi(record, "_fill", fill_record_map, vm->t_map, NULL);
    madi_obj_set_cfunc_madi(record, "_fields", fields_record, NULL);
    madi_obj_set_cfunc_madi(record, "_field_type", field_type_record_str, str, NULL);
    madi_obj_set_cfunc_madi(record, "_default?", has_default_record_str, str, NULL);
    madi_obj_set_cfunc_madi(record, "_type?", is_type_record, NULL);
    madi_obj_set_cfunc_madi(record, "_same?", is_same_record_obj, obj, NULL);
    madi_obj_set_cfunc_madi(record, "_replace_read", replace_read_record_obj, obj, NULL);

    madi_global_set("OneOf", limit);
    LIMIT(vm->t_answer)->holder = vm->t_bool;
    madi_obj_freeze(vm->t_answer);
    madi_global_set(".answer", vm->t_answer);
    madi_obj_set_cfunc_madi(limit, "==", eq_limit_obj, obj, NULL);
    madi_obj_set_cfunc_result(limit, vm->t_bool, "==", NULL);
    madi_obj_set_cfunc_madi(limit, "_base", base_limit, NULL);
    madi_obj_set_cfunc_madi(limit, "_holder", holder_limit, NULL);
    madi_obj_set_cfunc_madi(limit, "_low", low_limit, NULL);
    madi_obj_set_cfunc_madi(limit, "_high", high_limit, NULL);
    madi_obj_set_cfunc_madi(limit, "_item", item_limit, NULL);
    madi_obj_set_cfunc_madi(limit, "values", values_limit, NULL);
}
