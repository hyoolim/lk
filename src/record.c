#include "lib.h"
#include "task.h"
#include <string.h>
#define SHAPE(v) (LK_RECORD(v)->shape)
#define LIMIT(v) (LK_LIMIT(v))

static struct lk_field *get_field(lk_obj_t *type, lk_obj_t *name);

// Lists and maps in a field remember what its type says about what's in them
void lk_record_keep(lk_obj_t *self, lk_obj_t *check, lk_str_t *name, lk_obj_t *v) {
    lk_obj_t *type = lk_obj_parent(self);
    struct lk_field *field = get_field(type, LK_OBJ(name));

    if (field != NULL && !lk_hold_is_off(LK_VM(self), SHAPE(type)->block->scope->world))
        lk_hold_keep(v, check, field->name, type, &field->hold);
}

// ext map - types
static void set_field(lk_obj_t *self, struct lk_field *field, lk_obj_t *v) {
    struct lk_slot *slot = lk_slots_set(self->o.slots, LK_VM(self), LK_OBJ(field->name));

    slot->typeandoption = LK_SLOTTYPE_LKOBJ;
    slot->check = field->check;
    slot->value.lkobj = lk_obj_add_ref(self, v);
}

static void alloc_record(lk_obj_t *self, lk_obj_t *source) {
    self->o.slots = lk_slots_alloc(LK_VM(self));

    // Types share this function, but only what's copied from a record has anything to copy
    if (LK_OBJ_ISINSTANCE(source))
        lk_obj_copy_slots(self, source);
}

static LK_OBJ_DEFMARKFUNC(mark_record) {
    struct lk_shape *shape = SHAPE(self);

    if (shape == NULL)
        return;

    for (int i = 0; i < shape->field_count; i++) {
        mark(LK_OBJ(shape->fields[i].name));
        mark(shape->fields[i].check);
        mark(LK_OBJ(shape->fields[i].type));
        mark(LK_OBJ(shape->fields[i].call));
        mark(LK_OBJ(shape->fields[i].first));
        mark(LK_OBJ(shape->fields[i].hold));
    }

    for (int i = 0; i < shape->rule_count; i++) {
        mark(LK_OBJ(shape->rules[i].text));
        mark(LK_OBJ(shape->rules[i].func));
    }

    mark(LK_OBJ(shape->block));

    if (shape->made != NULL)
        lk_made_mark(shape->made, mark);

    VEC_EACH_PTR(shape->pending, i, v, mark(v));
}

static void free_record(lk_obj_t *self) {
    struct lk_shape *shape = SHAPE(self);

    if (shape == NULL)
        return;

    if (shape->fields != NULL)
        mem_free(shape->fields);

    if (shape->rules != NULL)
        mem_free(shape->rules);

    if (shape->made != NULL)
        lk_made_free(shape->made);

    vec_free(shape->pending);
    mem_free(shape);
}

static void alloc_limit(lk_obj_t *self, lk_obj_t *parent) {
    LIMIT(self)->base = LIMIT(parent)->base;
    LIMIT(self)->values = LIMIT(parent)->values;
    LIMIT(self)->holder = LIMIT(parent)->holder;
    LIMIT(self)->item = LIMIT(parent)->item;
    LIMIT(self)->low = LIMIT(parent)->low;
    LIMIT(self)->high = LIMIT(parent)->high;
    LIMIT(self)->phrase = LIMIT(parent)->phrase;
    LIMIT(self)->condition = LIMIT(parent)->condition;
}

static LK_OBJ_DEFMARKFUNC(mark_limit) {
    mark(LIMIT(self)->base);
    mark(LK_OBJ(LIMIT(self)->values));
    mark(LIMIT(self)->holder);
    mark(LIMIT(self)->item);
    mark(LIMIT(self)->low);
    mark(LIMIT(self)->high);
    mark(LK_OBJ(LIMIT(self)->phrase));
    mark(LK_OBJ(LIMIT(self)->condition));
}

void lk_record_type_init(lk_vm_t *vm) {
    vm->t_record = lk_obj_alloc_type(vm->t_obj, sizeof(lk_record_t));
    vm->t_record->o.view->kinds |= LK_VIEWKIND_RECORD;
    lk_obj_set_alloc_func(vm->t_record, alloc_record);
    lk_obj_set_mark_func(vm->t_record, mark_record);
    lk_obj_set_free_func(vm->t_record, free_record);

    vm->t_limit = lk_obj_alloc_type(vm->t_obj, sizeof(lk_limit_t));
    vm->t_limit->o.view->kinds |= LK_VIEWKIND_LIMIT;
    lk_obj_set_alloc_func(vm->t_limit, alloc_limit);
    lk_obj_set_mark_func(vm->t_limit, mark_limit);

    // What a name with a ? can have, which is True, False or a function that gives one of them
    vm->t_answer = lk_obj_alloc(vm->t_limit);
}

// Text for errors
static void add_cstr(vec_t *text, const char *s) {
    for (; *s != '\0'; s++)
        vec_str_push(text, (unsigned char)*s);
}

static void add_str(vec_t *text, lk_str_t *s) {
    for (int i = 0; i < VEC_COUNT(VEC(s)); i++)
        vec_str_push(text, vec_str_get(VEC(s), i));
}

static lk_str_t *get_name(lk_obj_t *type) {
    struct lk_slot *slot = lk_obj_find_slot(type, LK_OBJ(LK_VM(type)->str_type), false, NULL);
    return LK_STRING(slot != NULL ? lk_obj_get_value_from_slot(type, slot) : LK_OBJ(LK_VM(type)->str_type));
}

static void add_kind(vec_t *text, lk_obj_t *type) {
    lk_str_t *name = get_name(type);

    add_cstr(text, strchr("AEIO", (int)(vec_str_get(VEC(name), 0) & 0x7f)) != NULL ? "an " : "a ");
    add_str(text, name);
}

static void add_value(vec_t *text, lk_obj_t *v) {
    lk_vm_t *vm = LK_VM(v);

    if (v == vm->t_nil || v == vm->t_true || v == vm->t_false) {
        add_str(text, get_name(v));

    } else if (lk_task_of(v) != NULL) {
        add_cstr(text, "a call that was started with ~");

    } else if (LK_OBJ_OWNSVIEW(v) && !LK_OBJ_ISINSTANCE(v)) {
        add_cstr(text, "the type ");
        add_str(text, get_name(v));

    } else if (LK_OBJ_ISTYPE(v, vm->t_str)) {
        vec_t *data = VEC(v);

        add_cstr(text, "'");

        vec_t start;

        vec_copy(&start, data);
        text_limit(&start, 40);
        vec_concat(text, &start);
        add_cstr(text, VEC_COUNT(&start) < VEC_COUNT(data) ? "...'" : "'");
        vec_fin(&start);

    } else if (LK_OBJ_ISTYPE(v, vm->t_num)) {
        char cstr[NUM_CSTR_SIZE];

        num_to_cstr(LK_NUMBER(v)->data, cstr);
        add_cstr(text, cstr);

    } else {
        add_kind(text, v);
    }
}

lk_str_t *lk_check_describe(lk_obj_t *v) {
    lk_str_t *result = lk_str_new(LK_VM(v));

    add_value(VEC(result), v);
    return result;
}

static void add_check(vec_t *text, lk_obj_t *check) {
    if (LK_OBJ_ISLIMIT(check) && LIMIT(check)->base != NULL) {
        add_check(text, LIMIT(check)->base);
        add_cstr(text, " or Nil");

    } else if (LK_OBJ_ISLIMIT(check) && LIMIT(check)->values != NULL) {
        add_cstr(text, "one of ");
        VEC_EACH_PTR(VEC(LIMIT(check)->values), i, v, if (i > 0) add_cstr(text, ", "); add_value(text, v););

    } else if (LK_OBJ_ISLIMIT(check) && LIMIT(check)->item != NULL) {
        add_kind(text, LIMIT(check)->holder);
        add_cstr(text, LIMIT(check)->holder == LK_VM(check)->t_map ? " where each value is " : " where each is ");
        add_check(text, LIMIT(check)->item);

    } else if (LK_OBJ_ISLIMIT(check) && LIMIT(check)->condition != NULL) {
        lk_obj_t *holder = LIMIT(check)->holder;

        add_check(text, holder);
        add_cstr(text,
                 !LK_OBJ_ISLIMIT(holder)                                        ? " with "
                 : LIMIT(holder)->condition != NULL                             ? " and "
                 : LIMIT(holder)->values != NULL || LIMIT(holder)->item != NULL ? ", with "
                                                                                : " with ");
        add_str(text, LIMIT(check)->phrase);

    } else if (LK_OBJ_ISLIMIT(check) && LIMIT(check)->phrase != NULL) {
        add_str(text, LIMIT(check)->phrase);

    } else if (LK_OBJ_ISLIMIT(check) && LIMIT(check)->holder != NULL) {
        add_kind(text, LIMIT(check)->holder);

        if (LIMIT(check)->low != NULL) {
            add_cstr(text, " from ");
            add_value(text, LIMIT(check)->low);
        }

        if (LIMIT(check)->high != NULL) {
            add_cstr(text, " to ");
            add_value(text, LIMIT(check)->high);
        }

    } else if (lk_check_is_type(check)) {
        add_kind(text, check);

    } else {
        add_value(text, check);
    }
}

lk_str_t *lk_check_describe_check(lk_obj_t *check) {
    lk_str_t *result = lk_str_new(LK_VM(check));

    add_check(VEC(result), check);
    return result;
}

// Returns the first value in a list or map that isn't what the others have to be, or NULL
static lk_obj_t *find_misfit(lk_obj_t *v, lk_obj_t *item) {
    if (LK_OBJ_ISTYPE(v, LK_VM(v)->t_list)) {
        VEC_EACH_PTR(VEC(v), i, one, {
            lk_obj_t *value = lk_task_get_value(LK_OBJ(one));

            if (!lk_check_fits(value, item))
                return value;
        });
        return NULL;
    }

    HT_EACH(QPHASH(v), i, {
        lk_obj_t *value = lk_task_get_value(HT_ITEM_VALUE(lk_obj_t *, i));

        if (!lk_check_fits(value, item))
            return value;
    });

    return NULL;
}

// Whether an error says more than what type it has
static bool is_worth_showing(lk_obj_t *v) {
    lk_vm_t *vm = LK_VM(v);
    return v == vm->t_nil || v == vm->t_true || v == vm->t_false ||
           (!LK_OBJ_OWNSVIEW(v) && (LK_OBJ_ISTYPE(v, vm->t_num) || LK_OBJ_ISTYPE(v, vm->t_str)));
}

static lk_str_t *
explain(lk_vm_t *vm, lk_str_t *name, const char *of, lk_str_t *owner, const char *must, lk_obj_t *check, lk_obj_t *v) {
    lk_str_t *result = lk_str_new(vm);
    vec_t *text = VEC(result);

    add_str(text, name);

    if (owner != NULL) {
        add_cstr(text, of);
        add_str(text, owner);
    }

    add_cstr(text, must);
    add_check(text, check);

    lk_obj_t *inside = check;

    while (LK_OBJ_ISLIMIT(inside) && LIMIT(inside)->base != NULL)
        inside = LIMIT(inside)->base;

    // Like "must be a Date with a year after 2020", where "not a Date" would only confuse
    if (LK_OBJ_ISLIMIT(inside) && LIMIT(inside)->condition != NULL && !is_worth_showing(v) &&
        (LK_OBJ_ISINSTANCE(v) || !LK_OBJ_OWNSVIEW(v)) && lk_check_fits(v, LIMIT(inside)->holder)) {
        add_cstr(text, ", and this one isn't");
        return result;
    }

    add_cstr(text, ", not ");
    add_value(text, v);

    while (LK_OBJ_ISLIMIT(check) && (LIMIT(check)->base != NULL || LIMIT(check)->condition != NULL))
        check = LIMIT(check)->base != NULL ? LIMIT(check)->base : LIMIT(check)->holder;

    if (LK_OBJ_ISLIMIT(check) && LIMIT(check)->item != NULL && v != LIMIT(check)->holder &&
        LK_OBJ_ISTYPE(v, LIMIT(check)->holder)) {
        lk_obj_t *misfit = find_misfit(v, LIMIT(check)->item);

        // With a condition the items can be fine
        if (misfit != NULL) {
            add_cstr(text, " with ");
            add_value(text, misfit);
        }
    }

    return result;
}

// Like "x of Player must be a Number, not 'high'"
lk_str_t *lk_check_explain(lk_vm_t *vm, lk_str_t *name, const char *of, lk_str_t *owner, lk_obj_t *check, lk_obj_t *v) {
    return explain(vm, name, of, owner, " must be ", check, v);
}

// Like "total must give a Number, not 'high'"
lk_str_t *lk_check_explain_result(lk_vm_t *vm, lk_str_t *name, lk_obj_t *check, lk_obj_t *v) {
    return explain(vm, name, NULL, NULL, " must give ", check, v);
}

// Like "scores of Team can only hold an Integer, not 'high'"
lk_str_t *lk_check_explain_hold(lk_hold_t *hold, lk_obj_t *v) {
    lk_vm_t *vm = LK_VM(hold);
    lk_str_t *name = lk_str_new(vm);

    if (hold->is_inside)
        add_cstr(VEC(name), "What's in ");

    add_str(VEC(name), hold->name);
    return explain(
        vm, name, " of ", hold->owner != NULL ? get_name(hold->owner) : NULL, " can only hold ", hold->item, v);
}

// Shows the error at the line of the code that's wrong instead of the one that's running
static noreturn void raise_at(lk_scope_t *scope, lk_instr_t *instr, lk_str_t *message) {
    lk_vm_t *vm = LK_VM(scope);

    // The scope that runs isn't made until then
    if (vm->exec != NULL) {
        bool is_running = scope == vm->currscope;

        lk_vm_leave_exec(vm);

        if (is_running)
            scope = vm->currscope;
    }

    if (instr != NULL)
        scope->current = vm->currinstr = instr;

    lk_vm_raise_cstr(vm, "%s", message);
}

// Conditions
// Makes a call to a condition whose arguments can be added. Whoever is checking can be in the middle of one of its own,
// so this doesn't use the scope that it would use next
static lk_scope_t *start_condition(lk_vm_t *vm) {
    lk_scope_t *outer = vm->currscope, *root = LK_SCOPE(lk_obj_alloc(vm->t_scope));

    root->type = LK_SCOPETYPE_RETURN;
    root->scope = root;
    root->receiver = LK_OBJ(root);
    root->caller = outer;
    vm->currscope = root;

    // Has no code itself, and only gets the result, also if that comes from a return in a block
    lk_scope_t *args = lk_scope_new(vm);

    // An error goes on to whoever is checking
    args->caller = outer;
    return args;
}

// The kind is what errors call it. This changes nothing about what's running, and C code that checks something can't
// tell the garbage collector what it still needs, so that waits
static bool ask_condition(lk_vm_t *vm, lk_scope_t *args, lk_func_t *func, const char *kind, lk_str_t *text) {
    lk_scope_t *root = args->returnto, *outer = args->caller;
    lk_instr_t *instr = vm->currinstr;
    lk_lfunc_t *code = lk_func_check_link(LK_OBJ(func));

    if (func->cf.bound != NULL)
        args->receiver = func->cf.bound;

    args->argc = VEC_ISINIT(&args->stack) ? VEC_COUNT(&args->stack) : 0;
    args->parent = code->scope;
    args->world = code->scope->world;
    args->self = LK_OBJ_ISSCOPE(args->receiver) ? code->scope->self : args->receiver;
    args->first = args->next = code->first;

    // It answers yes or no, so it has to keep the same promise as a function whose name ends with ?
    lk_scope_stay_in(args, code->scope);

    if (args->origin == LK_ORIGIN_PROGRAM) {
        lk_scope_ask(args);
        args->is_condition = true;
    }

    vm->gc->holds++;
    lk_vm_do_eval_func(vm);
    vm->gc->holds--;
    vm->currscope = outer;

    lk_obj_t *result = lk_scope_stack_peek(root);

    if (result != vm->t_true && result != vm->t_false)
        lk_vm_raise_cstr(vm,
                         "The %s '%s' must give a Boolean, not %s",
                         lk_str_new_from_cstr(vm, kind),
                         text,
                         lk_check_describe(result));

    vm->currinstr = instr;
    return result == vm->t_true;
}

// Runs the code as a condition in another scope, for programs that look at other programs. It can make only so many
// calls
bool lk_check_try(lk_lfunc_t *code, lk_scope_t *scope, vec_t *values, int calls) {
    lk_vm_t *vm = LK_VM(code);
    lk_scope_t *args = start_condition(vm), *outer = args->caller;
    lk_lfunc_t *func = lk_lfunc_new_from_code(code);
    lk_str_t *text = lk_str_new_from_cstr(vm, "it");

    func->scope = scope;
    SETOPT(func->cf.opts, LK_FUNCOASSIGNED);
    VEC_EACH_PTR(values, i, v, lk_scope_stack_push(args, v));

    if (lk_func_match(LK_FUNC(func), args, LK_OBJ(args)) == NULL) {
        vm->currscope = outer;
        lk_vm_raise_cstr(vm, "The condition takes something else");
    }

    long limit = vm->call_limit;

    args->func = LK_OBJ(func);
    vm->call_limit = vm->stat.totalscopes + calls;

    bool result = ask_condition(vm, args, LK_FUNC(func), "condition", text);

    vm->call_limit = limit;
    return result;
}

static bool holds_for(lk_limit_t *limit, lk_obj_t *v) {
    lk_vm_t *vm = LK_VM(limit);
    lk_scope_t *args = start_condition(vm), *outer = args->caller;

    lk_scope_stack_push(args, v);
    lk_func_t *func = lk_func_match(limit->condition, args, LK_OBJ(args));

    if (func == NULL) {
        vm->currscope = outer;
        lk_vm_raise_cstr(vm, "The condition '%s' doesn't take %s", limit->phrase, lk_check_describe(v));
    }

    args->func = LK_OBJ(limit->condition);
    return ask_condition(vm, args, func, "condition", limit->phrase);
}

// Such as Integer?, which can be checked without asking the program
bool lk_limit_is_simple(lk_obj_t *check) {
    lk_limit_t *limit = LIMIT(check);

    if (limit->condition != NULL || limit->item != NULL)
        return false;

    if (limit->values != NULL)
        VEC_EACH_PTR(
            VEC(limit->values), i, v, if (LK_OBJ_ISLIMIT((lk_obj_t *)v) && !lk_limit_is_simple(v)) return false);

    return (limit->base == NULL || !LK_OBJ_ISLIMIT(limit->base) || lk_limit_is_simple(limit->base)) &&
           (limit->holder == NULL || !LK_OBJ_ISLIMIT(limit->holder) || lk_limit_is_simple(limit->holder));
}

// Checks
bool lk_check_fits(lk_obj_t *v, lk_obj_t *check) {
    lk_vm_t *vm = LK_VM(v);

    if (check == vm->t_answer)
        return v == vm->t_true || v == vm->t_false || LK_OBJ_ISFUNC(v);

    if (LK_OBJ_ISLIMIT(check)) {
        if (LIMIT(check)->base != NULL)
            return v == vm->t_nil || lk_check_fits(v, LIMIT(check)->base);

        if (LIMIT(check)->values != NULL)
            VEC_EACH_PTR(VEC(LIMIT(check)->values), i, value, if (lk_func_is_match(v, value)) return true);

        // The type itself has nothing in it, and isn't a list or map to use
        if (LIMIT(check)->item != NULL)
            return v != LIMIT(check)->holder && LK_OBJ_ISTYPE(v, LIMIT(check)->holder) &&
                   (lk_hold_has_only(lk_hold_of(v), LIMIT(check)->item) || find_misfit(v, LIMIT(check)->item) == NULL);

        if (LIMIT(check)->holder == NULL || !lk_check_fits(v, LIMIT(check)->holder))
            return false;

        if (LIMIT(check)->condition != NULL)
            return holds_for(LIMIT(check), v);

        return (LIMIT(check)->low == NULL || num_cmp(LK_NUMBER(v)->data, LK_NUMBER(LIMIT(check)->low)->data) >= 0) &&
               (LIMIT(check)->high == NULL || num_cmp(LK_NUMBER(v)->data, LK_NUMBER(LIMIT(check)->high)->data) <= 0);
    }

    // A record is needed where its type is named, and not the type itself
    return LK_OBJ_ISTYPE(v, check) && !(v == check && LK_OBJ_ISDECLARED(v));
}

// Whether some of it is about what's in a list or map
bool lk_check_has_part(lk_obj_t *check) {
    if (check == NULL || !LK_OBJ_ISLIMIT(check))
        return false;

    if (LIMIT(check)->item != NULL)
        return true;

    if (LIMIT(check)->values != NULL) {
        VEC_EACH_PTR(VEC(LIMIT(check)->values), i, one, if (lk_check_has_part(one)) return true);
        return false;
    }

    return lk_check_has_part(LIMIT(check)->base) || lk_check_has_part(LIMIT(check)->holder);
}

// More than the name that it gets from a variable with a big first letter
static bool has_methods(lk_obj_t *self) {
    if (self->o.slots != NULL)
        LK_SLOTS_EACH(self->o.slots, name, slot, {
            if (!VEC_EQ(VEC(name), VEC(VM->str_type)) && !VEC_EQ(VEC(name), VEC(VM->str_lktype)))
                return true;
        });

    return false;
}

static bool is_same_or_none(lk_obj_t *a, lk_obj_t *b) {
    return a == b || (a != NULL && b != NULL && lk_check_is_same(a, b));
}

// Whether both are the same, or types that were made from the same things, such as list_of(Integer) and
// list_of(Integer). Those with methods of their own are only the same as themselves
bool lk_check_is_same(lk_obj_t *a, lk_obj_t *b) {
    lk_vm_t *vm = LK_VM(a);

    if (a == b)
        return true;

    if (!LK_OBJ_ISLIMIT(a) || !LK_OBJ_ISLIMIT(b)) {
        if (LK_OBJ_OWNSVIEW(a) || LK_OBJ_OWNSVIEW(b) || a->o.view != b->o.view || a->o.slots != NULL ||
            b->o.slots != NULL)
            return false;

        if (a->o.view == vm->t_int->o.view || a->o.view == vm->t_float->o.view)
            return num_cmp(LK_NUMBER(a)->data, LK_NUMBER(b)->data) == 0;

        if (a->o.view == vm->t_char->o.view)
            return CHAR(a) == CHAR(b);

        return a->o.view == vm->t_str->o.view && VEC_EQ(VEC(a), VEC(b));
    }

    lk_limit_t *x = LIMIT(a), *y = LIMIT(b);

    if (a == vm->t_answer || b == vm->t_answer || a == vm->t_limit || b == vm->t_limit || has_methods(a) ||
        has_methods(b))
        return false;

    if ((x->condition == NULL) != (y->condition == NULL) ||
        (x->condition != NULL && !lk_made_is_same_code(LK_OBJ(x->condition), LK_OBJ(y->condition))))
        return false;

    if ((x->values == NULL) != (y->values == NULL) || (x->phrase == NULL) != (y->phrase == NULL) ||
        (x->phrase != NULL && !VEC_EQ(VEC(x->phrase), VEC(y->phrase))))
        return false;

    if (x->values != NULL) {
        if (VEC_COUNT(VEC(x->values)) != VEC_COUNT(VEC(y->values)))
            return false;

        VEC_EACH_PTR(VEC(x->values), i, one, {
            if (!lk_check_is_same(one, VEC_ATPTR(VEC(y->values), i)))
                return false;
        });
    }

    return is_same_or_none(x->base, y->base) && is_same_or_none(x->holder, y->holder) &&
           is_same_or_none(x->item, y->item) && is_same_or_none(x->low, y->low) && is_same_or_none(x->high, y->high);
}

// Whether what fits a always fits b as well, which is only true if that's certain
bool lk_check_is_within(lk_obj_t *a, lk_obj_t *b) {
    lk_vm_t *vm = LK_VM(a);

    if (b == vm->t_obj || lk_check_is_same(a, b))
        return true;

    if (a == vm->t_answer || b == vm->t_answer)
        return false;

    if (LK_OBJ_ISLIMIT(a) && LIMIT(a)->base != NULL)
        return LK_OBJ_ISLIMIT(b) && LIMIT(b)->base != NULL && lk_check_is_within(LIMIT(a)->base, b);

    if (LK_OBJ_ISLIMIT(a) && LIMIT(a)->values != NULL) {
        VEC_EACH_PTR(VEC(LIMIT(a)->values), i, one, {
            if (lk_check_is_type(one) ? !lk_check_is_within(one, b) : !lk_check_fits(one, b))
                return false;
        });
        return true;
    }

    if (LK_OBJ_ISLIMIT(a) && LIMIT(a)->condition != NULL && lk_check_is_within(LIMIT(a)->holder, b))
        return true;

    if (LK_OBJ_ISLIMIT(b)) {
        lk_limit_t *limit = LIMIT(b);

        if (limit->base != NULL)
            return lk_check_is_within(a, limit->base);

        // Nothing else is known to fit a condition than what has the same one
        if (limit->condition != NULL)
            return false;

        if (limit->values != NULL) {
            VEC_EACH_PTR(VEC(limit->values), i, one, if (lk_check_is_within(a, one)) return true);
            return false;
        }

        if (!LK_OBJ_ISLIMIT(a) || limit->holder == NULL || LIMIT(a)->holder == NULL)
            return false;

        if (limit->item != NULL)
            return LIMIT(a)->item != NULL && LIMIT(a)->holder == limit->holder &&
                   lk_check_is_within(LIMIT(a)->item, limit->item);

        return LIMIT(a)->item == NULL && lk_check_is_within(LIMIT(a)->holder, limit->holder) &&
               (limit->low == NULL ||
                (LIMIT(a)->low != NULL && num_cmp(LK_NUMBER(LIMIT(a)->low)->data, LK_NUMBER(limit->low)->data) >= 0)) &&
               (limit->high == NULL || (LIMIT(a)->high != NULL &&
                                        num_cmp(LK_NUMBER(LIMIT(a)->high)->data, LK_NUMBER(limit->high)->data) <= 0));
    }

    // List itself isn't a list to use
    if (LK_OBJ_ISLIMIT(a))
        return LIMIT(a)->holder != NULL && lk_check_is_within(LIMIT(a)->holder, b);

    return lk_check_is_type(a) && lk_check_is_type(b) && LK_OBJ_ISTYPE(a, b);
}

// Whether a value that fits always will. Text can change in place, so that it isn't one of the choices anymore
bool lk_check_is_lasting(lk_obj_t *check) {
    if (!LK_OBJ_ISLIMIT(check))
        return true;

    if (LIMIT(check)->values != NULL || LIMIT(check)->condition != NULL || check == LK_VM(check)->t_answer)
        return false;

    if (LIMIT(check)->base != NULL)
        return lk_check_is_lasting(LIMIT(check)->base);

    if (LIMIT(check)->item != NULL)
        return lk_check_is_lasting(LIMIT(check)->item);

    return LIMIT(check)->holder != NULL && lk_check_is_lasting(LIMIT(check)->holder);
}

static bool is_question(lk_str_t *name) {
    uint32_t first = vec_str_get(VEC(name), 0);
    bool is_word = first == '_' || ('a' <= first && first <= 'z') || ('A' <= first && first <= 'Z');

    return is_word && vec_str_get(VEC(name), -1) == '?';
}

// A name that ends with ? says that it's True or False, so that's what it has to be. Returns the check for one, and
// what it already was for others
lk_obj_t *lk_check_for_name(lk_scope_t *local, lk_str_t *name, lk_obj_t *check) {
    lk_vm_t *vm = LK_VM(local);

    if (!is_question(name) || (local->world != NULL && local->world->is_loose))
        return check;

    if (check == vm->t_obj)
        return vm->t_answer;

    if (check != vm->t_bool && check != vm->t_true && check != vm->t_false)
        lk_vm_raise_cstr(
            vm, "%s has to be a Boolean and not %s, since its name ends with ?", name, lk_check_describe_check(check));

    return check;
}

// How specific a check is, which decides the case of a function that's tried first
int lk_check_distance(lk_obj_t *check) {
    if (LK_OBJ_ISLIMIT(check)) {
        if (LIMIT(check)->base != NULL) {
            int distance = lk_check_distance(LIMIT(check)->base);
            return distance > 1 ? distance - 1 : 1;
        }

        if (LIMIT(check)->values != NULL)
            return lk_obj_isa(VEC_ATPTR(VEC(LIMIT(check)->values), 0), LK_VM(check)->t_obj);

        if (LIMIT(check)->item != NULL)
            return lk_obj_isa(LIMIT(check)->holder, LK_VM(check)->t_obj) + lk_check_distance(LIMIT(check)->item);

        if (LIMIT(check)->holder != NULL)
            return lk_check_distance(LIMIT(check)->holder) + 1;
    }

    return lk_obj_isa(check, LK_VM(check)->t_obj);
}

// Something that values can be made from, unlike 5 or a function
bool lk_check_is_type(lk_obj_t *v) {
    lk_vm_t *vm = LK_VM(v);

    if (v == vm->t_nil || LK_OBJ_ISINSTANCE(v))
        return false;

    return LK_OBJ_ISLIMIT(v) || LK_OBJ_OWNSVIEW(v) || lk_obj_getslot(v, LK_OBJ(vm->str_lktype)) != NULL;
}

// Fields
static struct lk_field *get_field(lk_obj_t *type, lk_obj_t *name) {
    for (int i = 0; i < SHAPE(type)->field_count; i++) {
        struct lk_field *field = &SHAPE(type)->fields[i];

        if (VEC_EQ(VEC(field->name), VEC(name)))
            return field;
    }

    return NULL;
}

// Counts the letters to add, remove, replace or swap
static int get_typos(lk_str_t *a, lk_str_t *b) {
    enum { MAX = 32 };
    int rows[MAX + 1][MAX + 1], a_length = VEC_COUNT(VEC(a)), b_length = VEC_COUNT(VEC(b));

    if (a_length > MAX || b_length > MAX)
        return INT_MAX;

    for (int i = 0; i <= a_length; i++) {
        for (int j = 0; j <= b_length; j++) {
            if (i == 0 || j == 0) {
                rows[i][j] = i + j;
                continue;
            }

            uint32_t ac = vec_str_get(VEC(a), i - 1), bc = vec_str_get(VEC(b), j - 1);
            int best = rows[i - 1][j - 1] + (ac != bc);

            if (rows[i - 1][j] + 1 < best)
                best = rows[i - 1][j] + 1;

            if (rows[i][j - 1] + 1 < best)
                best = rows[i][j - 1] + 1;

            if (i > 1 && j > 1 && ac == vec_str_get(VEC(b), j - 2) && vec_str_get(VEC(a), i - 2) == bc &&
                rows[i - 2][j - 2] + 1 < best)
                best = rows[i - 2][j - 2] + 1;

            rows[i][j] = best;
        }
    }

    return rows[a_length][b_length];
}

static lk_str_t *explain_no_field(lk_obj_t *type, lk_str_t *name) {
    struct lk_shape *shape = SHAPE(type);
    lk_str_t *result = lk_str_new(LK_VM(type)), *nearest = NULL;
    vec_t *text = VEC(result);
    int fewest = VEC_COUNT(VEC(name)) > 4 ? 3 : 2;

    for (int i = 0; i < shape->field_count; i++) {
        int typos = get_typos(name, shape->fields[i].name);

        // Every one letter name is a single typo from the others
        if (typos < fewest && typos < VEC_COUNT(VEC(name))) {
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

void lk_record_raise_no_field(lk_obj_t *self, lk_str_t *name) {
    lk_vm_raise_cstr(VM, "%s", explain_no_field(lk_obj_parent(self), name));
}

// Finding mistakes before the code runs
// In p.x = 1 the field is the first argument
static bool is_assign(lk_instr_t *member) {
    return vec_str_cmp_cstr(VEC(member->v), "=") == 0 && member->next != NULL && member->next->v != NULL &&
           LK_INSTR(member->next->v)->type == LK_INSTRTYPE_STRING;
}

static bool has_member(lk_obj_t *type, lk_instr_t *member) {
    if (is_assign(member))
        return get_field(type, LK_INSTR(member->next->v)->v) != NULL;

    return get_field(type, member->v) != NULL || lk_obj_find_slot(type, member->v, false, NULL) != NULL;
}

static lk_str_t *get_member_name(lk_instr_t *member) {
    return LK_STRING(is_assign(member) ? LK_INSTR(member->next->v)->v : member->v);
}

static bool is_define(lk_instr_t *instr) {
    return instr->type == LK_INSTRTYPE_SCOPEMSG && instr->next != NULL && instr->next->type == LK_INSTRTYPE_APPLY &&
           instr->next->v != NULL && LK_INSTR(instr->next->v)->type == LK_INSTRTYPE_STRING &&
           (vec_str_cmp_cstr(VEC(instr->v), ":") == 0 || vec_str_cmp_cstr(VEC(instr->v), ":=") == 0);
}

static bool is_argument(lk_instr_t *sigdef, lk_str_t *name) {
    for (lk_instr_t *i = sigdef; i != NULL; i = i->next) {
        if (i->type == LK_INSTRTYPE_SCOPEMSG && VEC_EQ(VEC(i->v), VEC(name)))
            return true;

        if (is_define(i) && VEC_EQ(VEC(LK_INSTR(i->next->v)->v), VEC(name)))
            return true;

        // Like in { [name, sum] | ... }
        if (i->type == LK_INSTRTYPE_LIST && is_argument(LK_INSTR(i->v), name))
            return true;
    }

    return false;
}

// Whether the name means something else inside of the function
static bool is_covered(lk_lfunc_t *func, lk_str_t *name) {
    if (is_argument(func->cf.sigdef, name))
        return true;

    for (lk_instr_t *i = func->first; i != NULL; i = i->next) {
        if (is_define(i) && VEC_EQ(VEC(LK_INSTR(i->next->v)->v), VEC(name)))
            return true;
    }

    return false;
}

static void check_code(lk_instr_t *instr, lk_str_t *name, lk_obj_t *type, bool is_optional) {
    lk_vm_t *vm = LK_VM(type);

    for (; instr != NULL; instr = instr->next) {
        if ((instr->type == LK_INSTRTYPE_APPLY || instr->type == LK_INSTRTYPE_LIST) && instr->v != NULL)
            check_code(LK_INSTR(instr->v), name, type, is_optional);

        else if (instr->type == LK_INSTRTYPE_FUNC && !is_covered(LK_LFUNC(instr->v), name))
            check_code(LK_LFUNC(instr->v)->first, name, type, is_optional);

        if (instr->type != LK_INSTRTYPE_SCOPEMSG || !VEC_EQ(VEC(instr->v), VEC(name)))
            continue;

        lk_instr_t *member = instr->next;

        if (member == NULL || member->type != LK_INSTRTYPE_APPLYMSG || has_member(type, member) ||
            (is_optional && lk_obj_find_slot(vm->t_nil, member->v, false, NULL) != NULL))
            continue;

        if (SHAPE(type)->is_closed)
            raise_at(vm->currscope, member, explain_no_field(type, get_member_name(member)));

        // It can still get the method
        vec_ptr_push(SHAPE(type)->pending, lk_obj_add_ref(type, LK_OBJ(member)));
    }
}

static void check_sigs(lk_lfunc_t *func, vec_t *sigs) {
    VEC_EACH_PTR(sigs, i, v, {
        lk_sig_t *sig = v;
        lk_obj_t *type = sig->check;
        bool is_optional = false;

        while (type != NULL && LK_OBJ_ISLIMIT(type)) {
            is_optional = is_optional || LIMIT(type)->base != NULL;
            type = LIMIT(type)->base != NULL        ? LIMIT(type)->base
                   : LIMIT(type)->condition != NULL ? LIMIT(type)->holder
                                                    : NULL;
        }

        if (type != NULL && !sig->isself && LK_OBJ_ISDECLARED(type))
            check_code(func->first, sig->name, type, is_optional);

        if (sig->parts != NULL)
            check_sigs(func, VEC(sig->parts));
    });
}

// Checks what the code does with arguments that have a declared type
void lk_record_check_func(lk_lfunc_t *func) {
    if (func->cf.sigs != NULL)
        check_sigs(func, func->cf.sigs);
}

// Runs code as if it was in the scope, and returns its value
static lk_obj_t *run_in(lk_scope_t *scope, lk_instr_t *first) {
    lk_vm_t *vm = LK_VM(scope);
    lk_scope_t *frame = lk_scope_new(vm);

    frame->first = frame->next = first;
    frame->type = LK_SCOPETYPE_APPLY;
    frame->scope = scope;
    frame->self = scope->self;
    frame->receiver = scope->receiver;
    frame->returnto = NULL;
    frame->parent = scope;
    frame->world = scope->world;
    lk_scope_stay_in(frame, scope);
    lk_vm_do_eval_func(vm);
    return lk_scope_stack_peek(frame);
}

// Declaring
// Returns the first name that nothing has yet, or NULL
static lk_instr_t *find_missing(lk_scope_t *scope, lk_instr_t *instr) {
    for (; instr != NULL; instr = instr->next) {
        if (instr->type == LK_INSTRTYPE_SCOPEMSG && lk_obj_find_slot(LK_OBJ(scope), instr->v, true, NULL) == NULL)
            return instr;

        if ((instr->type == LK_INSTRTYPE_APPLY || instr->type == LK_INSTRTYPE_LIST) && instr->v != NULL) {
            lk_instr_t *found = find_missing(scope, LK_INSTR(instr->v));

            if (found != NULL)
                return found;
        }
    }

    return NULL;
}

static lk_str_t *explain_not_type(lk_obj_t *type, struct lk_field *field, bool is_missing) {
    lk_str_t *result = lk_str_new(LK_VM(type));
    vec_t *text = VEC(result);

    add_str(text, field->name);
    add_cstr(text, " needs a type, ");
    add_cstr(text, is_missing ? "and there's no " : "which isn't what ");
    lk_instr_t *missing =
        is_missing && field->call != NULL ? find_missing(SHAPE(type)->block->scope, field->call) : field->type;

    add_str(text, LK_STRING(missing->v));
    add_cstr(text, is_missing ? "" : " is");
    return result;
}

// Runs the code of a type such as list_of(Integer)
lk_obj_t *lk_check_run(lk_scope_t *scope, lk_instr_t *first) {
    lk_obj_t *check = run_in(scope, first);

    if (!lk_check_is_type(check))
        lk_vm_raise_cstr(LK_VM(scope),
                         "After : and -> there has to be a type, and %s gives %s",
                         LK_STRING(first->v),
                         lk_check_describe(check));

    return check;
}

// Returns false if there's nothing with the name yet, as for a type that's in its own field
static bool find_check(lk_obj_t *type, struct lk_field *field, lk_scope_t *at) {
    lk_vm_t *vm = LK_VM(type);
    lk_scope_t *scope = SHAPE(type)->block->scope;

    if (field->check != NULL)
        return true;

    lk_obj_t *owner = NULL, *check;

    if (field->call != NULL) {
        if (find_missing(scope, field->call) != NULL)
            return false;

        check = lk_check_run(scope, field->call);

    } else {
        struct lk_slot *slot = lk_obj_find_slot(LK_OBJ(scope), field->type->v, true, &owner);

        if (slot == NULL)
            return false;

        check = lk_obj_get_value_from_slot(owner, slot);
    }

    if (!lk_check_is_type(check))
        raise_at(at, field->type, explain_not_type(type, field, false));

    if (field->is_optional) {
        lk_limit_t *limit = LIMIT(lk_obj_alloc(vm->t_limit));

        limit->base = check;
        check = LK_OBJ(limit);
    }

    field->check = lk_check_for_name(scope, field->name, check);
    return true;
}

// From here on the type stays as it is, so that code can be checked against it
void lk_record_close(lk_obj_t *type) {
    lk_vm_t *vm = LK_VM(type);
    struct lk_shape *shape = SHAPE(type);
    lk_scope_t *at = vm->currscope->caller;

    if (shape->is_closed)
        return;

    for (int i = 0; i < shape->field_count; i++) {
        if (!find_check(type, &shape->fields[i], at))
            raise_at(at, shape->fields[i].type, explain_not_type(type, &shape->fields[i], true));
    }

    VEC_EACH_PTR(shape->pending, i, v, {
        if (!has_member(type, LK_INSTR(v)))
            raise_at(at, LK_INSTR(v), explain_no_field(type, get_member_name(LK_INSTR(v))));
    });

    vec_clear(shape->pending);
    shape->is_closed = true;
    lk_obj_freeze(type);

    LK_SLOTS_EACH(type->o.slots, name, slot, {
        lk_obj_t *v = lk_obj_get_value_from_slot(type, slot);

        lk_obj_freeze(name);

        if (LK_OBJ_ISFUNC(v))
            lk_func_freeze(LK_FUNC(v));

        else if (LK_OBJ_ISTYPE(v, vm->t_str))
            lk_obj_freeze(v);
    });
}

static noreturn void raise_not_fields(lk_scope_t *local, lk_instr_t *at) {
    raise_at(local->caller,
             at,
             lk_str_new_from_cstr(LK_VM(local), "A type can only have fields such as x : Number or x : Number = 0"));
}

// Reads x : Number, x : Number? or x : Number = 0
static struct lk_field read_field(lk_scope_t *local, lk_instr_t *instr) {
    if (!is_define(instr))
        raise_not_fields(local, instr);

    struct lk_field field = {.name = LK_STRING(LK_INSTR(instr->next->v)->v)};
    bool has_default = vec_str_cmp_cstr(VEC(instr->v), ":=") == 0;
    uint32_t c = vec_str_get(VEC(field.name), 0);

    field.type = LK_INSTR(instr->next->v)->next;

    if (field.type == NULL || field.type->type != LK_INSTRTYPE_SCOPEMSG)
        raise_not_fields(local, instr);

    lk_instr_t *rest = field.type->next;

    if (lk_instr_is_call(field.type)) {
        rest = lk_instr_get_call_end(field.type);
        lk_instr_t *last = field.type;

        while (last->next != rest)
            last = last->next;

        // The ? goes with the field, which can be left out then
        field.is_optional = last->type == LK_INSTRTYPE_APPLYMSG && vec_str_cmp_cstr(VEC(last->v), "_maybe") == 0;
        last = field.is_optional ? last : rest;

        if (last != field.type->next)
            field.call = lk_instr_copy(field.type, last);
    }

    if ((rest != NULL) != has_default ||
        (rest != NULL && (rest->type == LK_INSTRTYPE_APPLYMSG || rest->type == LK_INSTRTYPE_APPLY)))
        raise_not_fields(local, instr);

    if (c < 'a' || c > 'z')
        raise_at(
            local->caller, instr, lk_str_new_from_cstr(LK_VM(local), "The name of a field starts with a small letter"));

    field.first = rest;
    return field;
}

static bool is_rule(lk_instr_t *instr) {
    return instr->type == LK_INSTRTYPE_SCOPEMSG && vec_str_cmp_cstr(VEC(instr->v), "always") == 0;
}

// Reads always('ends after it starts') { end >= start }
static struct lk_rule read_rule(lk_scope_t *local, lk_obj_t *type, lk_instr_t *instr) {
    lk_vm_t *vm = LK_VM(type);
    lk_instr_t *apply = instr->next;
    lk_instr_t *text = apply != NULL && apply->type == LK_INSTRTYPE_APPLY ? LK_INSTR(apply->v) : NULL;
    lk_instr_t *block = text != NULL ? text->next : NULL;

    if (block == NULL || text->type != LK_INSTRTYPE_STRING || VEC_COUNT(VEC(text->v)) == 0 ||
        block->type != LK_INSTRTYPE_FUNC || block->next != NULL || LK_FUNC(block->v)->cf.sigdef != NULL ||
        LK_FUNC(block->v)->cf.resultdef != NULL)
        raise_at(local->caller,
                 instr,
                 lk_str_new_from_cstr(vm, "A rule has a text and a block, as in always('x is small') { x < 9 }"));

    lk_lfunc_t *func = lk_lfunc_new_from_code(LK_LFUNC(block->v));

    func->scope = SHAPE(type)->block->scope;

    // A return ends the rule, and not what's around the type
    SETOPT(func->cf.opts, LK_FUNCOASSIGNED);
    return (struct lk_rule){.text = LK_STRING(text->v), .func = LK_FUNC(func)};
}

// ext map - funcs
static void type_f(lk_obj_t *self, lk_scope_t *local) {
    lk_lfunc_t *block = lk_func_check_link(ARG(0));
    struct lk_made *made = lk_made_read(local, block);

    if (made != NULL) {
        lk_obj_t *found = lk_made_find(made);

        if (found != NULL) {
            lk_made_free(made);
            RETURN(found);
        }
    }

    lk_obj_t *type = lk_obj_alloc_type(VM->t_record, sizeof(lk_record_t));
    int count = 0, rule_count = 0;

    for (lk_instr_t *i = block->first; i != NULL; i = i->next) {
        count++;
        rule_count += is_rule(i);
    }

    // Keeps it while the names are looked up
    lk_scope_stack_push(local, type);

    if (type->o.slots == NULL)
        type->o.slots = lk_slots_alloc(LK_VM(type));

    struct lk_shape *shape = SHAPE(type) = mem_alloc(sizeof(struct lk_shape));

    shape->pending = vec_ptr_alloc();
    shape->fields = count > 0 ? mem_alloc(sizeof(struct lk_field) * count) : NULL;
    shape->rules = rule_count > 0 ? mem_alloc(sizeof(struct lk_rule) * rule_count) : NULL;
    shape->block = LK_LFUNC(lk_obj_add_ref(type, LK_OBJ(block)));

    // From here on it's freed together with the type, also after an error
    if (made != NULL)
        lk_made_add(made, type);

    if (block->cf.sigdef != NULL)
        raise_not_fields(local, block->cf.sigdef);

    for (lk_instr_t *i = block->first; i != NULL; i = i->next->next) {
        if (is_rule(i)) {
            shape->rules[shape->rule_count] = read_rule(local, type, i);
            shape->rule_count++;
            continue;
        }

        struct lk_field field = read_field(local, i);

        if (get_field(type, LK_OBJ(field.name)) != NULL)
            lk_vm_raise_cstr(VM, "The type has two fields named %s", field.name);

        shape->fields[shape->field_count++] = field;
        find_check(type, &shape->fields[shape->field_count - 1], local->caller);
    }

    if (made != NULL)
        made->is_ready = true;

    RETURN(type);
}

static void maybe_obj(lk_obj_t *self, lk_scope_t *local) {
    if (!lk_check_is_type(self))
        lk_vm_raise_cstr(VM, "Only a type can have a ? after it");

    lk_obj_t *limit = lk_obj_alloc(VM->t_limit);

    LIMIT(limit)->base = lk_obj_add_ref(limit, self);
    RETURN(limit);
}

// Strings can change, so nobody else can have the same one
static lk_obj_t *copy_value(lk_obj_t *v) {
    return LK_OBJ_ISTYPE(v, LK_VM(v)->t_str) && !LK_OBJ_OWNSVIEW(v) ? lk_obj_clone(v) : v;
}

// Takes the values, or a list of them. Later changes to the list don't change what's allowed
static void one_of(lk_obj_t *self, lk_scope_t *local) {
    lk_obj_t *limit = lk_obj_alloc(VM->t_limit);
    lk_list_t *values = lk_list_new(VM);
    bool is_list = local->argc == 1 && LK_OBJ_ISTYPE(ARG(0), VM->t_list);
    vec_t *from = is_list ? VEC(ARG(0)) : &local->stack;

    LIMIT(limit)->values = LK_LIST(lk_obj_add_ref(limit, LK_OBJ(values)));

    if (VEC_COUNT(from) == 0)
        lk_vm_raise_cstr(VM, "one_of needs values to choose from");

    VEC_EACH_PTR(from, i, v, vec_ptr_push(VEC(values), lk_obj_add_ref(LK_OBJ(values), copy_value(v))));

    lk_obj_freeze(LK_OBJ(values));
    RETURN(limit);
}

static void limit_items(lk_obj_t *self, lk_scope_t *local, lk_obj_t *holder, const char *name) {
    if (!lk_check_is_type(ARG(0)))
        lk_vm_raise_cstr(
            VM, "%s needs a type, such as String, not %s", lk_str_new_from_cstr(VM, name), lk_check_describe(ARG(0)));

    lk_obj_t *limit = lk_obj_alloc(VM->t_limit);

    LIMIT(limit)->holder = holder;
    LIMIT(limit)->item = lk_obj_add_ref(limit, ARG(0));
    RETURN(limit);
}

static void list_of_obj(lk_obj_t *self, lk_scope_t *local) {
    limit_items(self, local, VM->t_list, "list_of");
}

static void map_of_obj(lk_obj_t *self, lk_scope_t *local) {
    limit_items(self, local, VM->t_map, "map_of");
}

// Integer.from(1, 9) only accepts some of the numbers
static lk_limit_t *limit_type(lk_obj_t *self, const char *name) {
    if (!lk_check_is_type(self))
        lk_vm_raise_cstr(LK_VM(self),
                         "%s goes on a type, such as Integer, not on %s",
                         lk_str_new_from_cstr(LK_VM(self), name),
                         lk_check_describe(self));

    lk_limit_t *limit = LIMIT(lk_obj_alloc(LK_VM(self)->t_limit));

    limit->holder = lk_obj_add_ref(LK_OBJ(limit), self);
    return limit;
}

static void from_num_num(lk_obj_t *self, lk_scope_t *local) {
    lk_limit_t *limit = limit_type(self, "from");

    limit->low = lk_obj_add_ref(LK_OBJ(limit), ARG(0));

    if (local->argc > 1) {
        limit->high = lk_obj_add_ref(LK_OBJ(limit), ARG(1));

        if (num_cmp(LK_NUMBER(limit->low)->data, LK_NUMBER(limit->high)->data) > 0)
            lk_vm_raise_cstr(
                VM, "Nothing is from %s to %s", lk_check_describe(limit->low), lk_check_describe(limit->high));
    }

    RETURN(limit);
}

// String.where('3 to 20 letters') { s | s.size.between?(3, 20) } only accepts what the condition is true for
static void where_obj(lk_obj_t *self, lk_scope_t *local) {
    if (local->argc != 2 || !LK_OBJ_ISTYPE(ARG(0), VM->t_str) || VEC_COUNT(VEC(ARG(0))) == 0 || !LK_OBJ_ISFUNC(ARG(1)))
        lk_vm_raise_cstr(
            VM, "where needs a text and a condition, as in String.where('3 to 20 letters') { s | s.size > 2 }");

    lk_limit_t *limit = limit_type(self, "where");

    if (!lk_func_takes(LK_FUNC(ARG(1)), 1))
        lk_vm_raise_cstr(VM, "The condition '%s' has to take the value, as in { v | v.size > 2 }", ARG(0));

    limit->phrase = LK_STRING(lk_obj_clone(ARG(0)));
    limit->condition = LK_FUNC(lk_obj_clone(ARG(1)));

    // A return ends the condition, and not what's around it
    if (LK_OBJ_ISGFUNC(LK_OBJ(limit->condition))) {
        VEC_EACH_PTR(LK_GFUNC(limit->condition)->funcs, i, f, lk_func_check_link(f));

    } else {
        lk_func_check_link(LK_OBJ(limit->condition));
    }

    SETOPT(limit->condition->cf.opts, LK_FUNCOASSIGNED);
    RETURN(limit);
}

// The same type with another name for errors
static void called_obj_str(lk_obj_t *self, lk_scope_t *local) {
    lk_limit_t *limit = limit_type(self, "_called");

    limit->phrase = LK_STRING(lk_obj_clone(ARG(0)));
    RETURN(limit);
}

// Making records
static lk_obj_t *get_value(lk_lfunc_t *block, lk_instr_t *first) {
    if (first->next == NULL &&
        (first->type == LK_INSTRTYPE_NUMBER || first->type == LK_INSTRTYPE_STRING || first->type == LK_INSTRTYPE_CHAR))
        return lk_obj_clone(first->v);

    // Runs around the record instead of inside of it, so that x = x takes the x from around it
    return run_in(block->scope, first);
}

// A field with a type needs the value, and also what's in it for one like list_of(Number)
static lk_task_t *find_started(struct lk_field *field, lk_obj_t *v) {
    lk_vm_t *vm = LK_VM(v);

    if (!vm->has_calls || field->check == vm->t_obj)
        return NULL;

    if (lk_task_of(v) != NULL)
        return lk_task_of(v);

    return lk_check_has_part(field->check) ? lk_task_find_inside(v) : NULL;
}

static lk_obj_t *wait_for(lk_vm_t *vm, lk_lfunc_t *block, lk_task_t *on) {
    lk_scope_t *frame = lk_scope_new(vm);

    frame->first = block->first;
    frame->next = NULL;
    frame->type = LK_SCOPETYPE_APPLY;
    frame->scope = block->scope;
    frame->self = block->scope->self;
    frame->receiver = block->scope->receiver;
    frame->returnto = NULL;
    frame->parent = block->scope;
    frame->world = block->scope->world;
    lk_scope_stay_in(frame, block->scope);
    vm->eval_wait = on;
    lk_vm_do_eval_func(vm);
    return lk_scope_stack_peek(frame);
}

static lk_obj_t *wait_for_all(lk_vm_t *vm, lk_lfunc_t *block, struct lk_field *field, lk_obj_t *v) {
    for (lk_task_t *on; (on = find_started(field, v)) != NULL;) {
        lk_obj_t *value = wait_for(vm, block, on);

        if (on == lk_task_of(v))
            v = value;
    }

    return v;
}

static void check_value(lk_obj_t *type, struct lk_field *field, lk_obj_t *v, lk_scope_t *at, lk_instr_t *instr) {
    if (!lk_check_fits(v, field->check))
        raise_at(at, instr, lk_check_explain(LK_VM(type), field->name, " of ", get_name(type), field->check, v));
}

// Checks and sets the value of one field
static void
fill_one(lk_obj_t *self, lk_obj_t *type, struct lk_field *field, lk_obj_t *v, lk_scope_t *at, lk_instr_t *i) {
    if (find_started(field, v) == NULL)
        check_value(type, field, v, at, i);

    set_field(self, field, v);
}

// Starts at the code for a field, which already has a value if there's one
static void
fill(lk_obj_t *self, lk_obj_t *type, lk_lfunc_t *block, lk_instr_t *start, lk_obj_t *value, lk_scope_t *local) {
    lk_scope_t *at = local->caller;

    if (block->cf.sigdef != NULL)
        lk_vm_raise_cstr(VM, "Fields are given by name, such as x = 1");

    for (lk_instr_t *i = start; i != NULL; i = i->next->next) {
        if (i->type != LK_INSTRTYPE_SCOPEMSG || vec_str_cmp_cstr(VEC(i->v), "=") != 0 || i->next == NULL ||
            i->next->type != LK_INSTRTYPE_APPLY || LK_INSTR(i->next->v)->next == NULL)
            raise_at(at, i, lk_str_new_from_cstr(VM, "Fields are given by name, such as x = 1"));

        lk_instr_t *name = LK_INSTR(i->next->v);
        struct lk_field *field = get_field(type, name->v);

        if (field == NULL)
            raise_at(at, i, explain_no_field(type, LK_STRING(name->v)));

        for (lk_instr_t *j = block->first; j != i; j = j->next->next) {
            if (VEC_EQ(VEC(LK_INSTR(j->next->v)->v), VEC(name->v)))
                lk_vm_raise_cstr(VM, "%s is given twice", LK_STRING(name->v));
        }

        lk_obj_t *v = i == start && value != NULL ? value : get_value(block, name->next);

        fill_one(self, type, field, v, at, i);
    }

    // All of them have started by now
    for (lk_instr_t *i = block->first; VM->has_calls && i != NULL; i = i->next->next) {
        struct lk_field *field = get_field(type, LK_INSTR(i->next->v)->v);
        lk_obj_t *v = lk_obj_get_value_from_slot(self, lk_obj_getslot(self, LK_OBJ(field->name)));

        if (find_started(field, v) != NULL) {
            v = wait_for_all(VM, block, field, v);
            check_value(type, field, v, at, i);
            set_field(self, field, v);
        }
    }
}

// Whether the code has the name anywhere
static bool has_name(lk_instr_t *instr, lk_str_t *name) {
    for (; instr != NULL; instr = instr->next) {
        if (instr->type == LK_INSTRTYPE_SCOPEMSG && VEC_EQ(VEC(instr->v), VEC(name)))
            return true;

        if ((instr->type == LK_INSTRTYPE_APPLY || instr->type == LK_INSTRTYPE_LIST) &&
            has_name(LK_INSTR(instr->v), name))
            return true;

        if (instr->type == LK_INSTRTYPE_FUNC && has_name(LK_LFUNC(instr->v)->first, name))
            return true;
    }

    return false;
}

// Like "Booking breaks the rule 'ends after it starts' with start = 5, end = 3". The variables are the fields
static noreturn void raise_broken(lk_obj_t *type, struct lk_rule *rule, lk_slots_t *variables, lk_str_t *place) {
    lk_str_t *message = lk_str_new(LK_VM(type));
    vec_t *text = VEC(message);
    bool is_first = true;

    add_str(text, get_name(type));
    add_cstr(text, " breaks the rule '");
    add_str(text, rule->text);
    add_cstr(text, "'");

    for (int i = 0; i < SHAPE(type)->field_count; i++) {
        lk_str_t *name = SHAPE(type)->fields[i].name;
        lk_obj_t *v = lk_slots_get(variables, LK_OBJ(name), lk_obj_hash_code(LK_OBJ(name)))->value.lkobj;

        if (!has_name(LK_LFUNC(rule->func)->first, name) || !is_worth_showing(v))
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

    lk_vm_raise_cstr(LK_VM(type), "%s", message);
}

// Everything about always is from here on, in read_rule, and where this is called. A rule runs like a function that has
// every field as an argument. So it sees what a changed slot would have, before the record has it
bool lk_record_has_rules(lk_obj_t *self) {
    return LK_OBJ_ISINSTANCE(self) && SHAPE(lk_obj_parent(self))->rule_count > 0;
}

void lk_record_check_rules(lk_obj_t *self, struct lk_slot *changed, lk_obj_t *v, lk_str_t *place) {
    lk_obj_t *type = lk_obj_parent(self);
    struct lk_shape *shape = SHAPE(type);

    for (int i = 0; i < shape->rule_count; i++) {
        struct lk_rule *rule = &shape->rules[i];
        lk_scope_t *args = start_condition(VM);

        if (args->o.slots == NULL)
            args->o.slots = lk_slots_alloc(VM);

        for (int j = 0; j < shape->field_count; j++) {
            lk_obj_t *name = LK_OBJ(shape->fields[j].name);
            struct lk_slot *field = lk_obj_getslot(self, name), *slot = lk_slots_set(args->o.slots, VM, name);

            slot->typeandoption = LK_SLOTTYPE_LKOBJ;
            slot->check = VM->t_obj;
            slot->value.lkobj = field == changed ? v : lk_obj_get_value_from_slot(self, field);
            LK_SLOT_SETOPTION(slot, LK_SLOTOPTION_READONLY);
        }

        args->func = LK_OBJ(rule->func);

        if (!ask_condition(VM, args, rule->func, "rule", rule->text))
            raise_broken(type, rule, args->o.slots, place);
    }
}

// Its lists and maps remember their types once it's sure that there's no error in the record
static void keep_fields(lk_obj_t *self, lk_obj_t *type) {
    for (int i = 0; i < SHAPE(type)->field_count; i++) {
        struct lk_field *field = &SHAPE(type)->fields[i];

        if (LK_OBJ_ISLIMIT(field->check) && lk_check_has_part(field->check))
            lk_record_keep(self,
                           field->check,
                           field->name,
                           lk_obj_get_value_from_slot(self, lk_obj_getslot(self, LK_OBJ(field->name))));
    }
}

// Reads a block such as { Web = pretend; File = Nil } as a map with lists that have the value
static void settings_link_f(lk_obj_t *self, lk_scope_t *local) {
    lk_lfunc_t *block = lk_func_check_link(ARG(0));
    lk_map_t *result = lk_map_new(VM);

    (void)self;
    lk_scope_stack_push(local, LK_OBJ(result));

    for (lk_instr_t *i = block->first; i != NULL; i = i->next->next) {
        if (block->cf.sigdef != NULL || i->type != LK_INSTRTYPE_SCOPEMSG || vec_str_cmp_cstr(VEC(i->v), "=") != 0 ||
            i->next == NULL || i->next->type != LK_INSTRTYPE_APPLY || LK_INSTR(i->next->v)->next == NULL)
            raise_at(local->caller,
                     i,
                     lk_str_new_from_cstr(VM, "What a file gets instead is given by name, such as { Web = pretend }"));

        lk_instr_t *name = LK_INSTR(i->next->v);

        if (lk_map_get(result, name->v) != NULL)
            raise_at(local->caller, i, lk_str_new_from_cstr(VM, "This is given twice"));

        lk_list_t *item = lk_list_new(VM);

        lk_map_set(result, name->v, LK_OBJ(item));
        vec_ptr_push(VEC(item), lk_obj_add_ref(LK_OBJ(item), get_value(block, name->next)));
    }

    RETURN(result);
}

// Uses the defaults for what's left. The place is added to the error if something is missing, or NULL
static void finish(lk_obj_t *self, lk_obj_t *type, lk_scope_t *local, lk_str_t *place) {
    struct lk_shape *shape = SHAPE(type);
    lk_str_t *missing = NULL;

    for (int i = 0; i < shape->field_count; i++) {
        struct lk_field *field = &shape->fields[i];

        if (lk_obj_getslot(self, LK_OBJ(field->name)) != NULL)
            continue;

        if (field->first != NULL) {
            lk_obj_t *v = get_value(shape->block, field->first);

            if (find_started(field, v) != NULL)
                v = wait_for_all(VM, shape->block, field, v);

            check_value(type, field, v, local->caller, field->first);
            set_field(self, field, v);

        } else if (field->is_optional) {
            set_field(self, field, NIL);

        } else {
            if (missing == NULL)
                missing = lk_str_new(VM);

            else
                add_cstr(VEC(missing), ", ");

            add_str(VEC(missing), field->name);
        }
    }

    if (missing != NULL) {
        lk_str_t *message = lk_str_new(VM);

        add_str(VEC(message), get_name(type));
        add_cstr(VEC(message), " needs ");
        add_str(VEC(message), missing);

        if (place != NULL) {
            add_cstr(VEC(message), " at ");
            add_str(VEC(message), place);
        }

        lk_vm_raise_cstr(VM, "%s", message);
    }

    lk_record_check_rules(self, NULL, NULL, place);
    keep_fields(self, type);
}

static lk_obj_t *new_record(lk_obj_t *type, lk_scope_t *local) {
    lk_record_close(type);
    lk_obj_t *result = lk_obj_alloc(type);

    // Keeps it while the values are worked out
    lk_scope_stack_push(local, result);
    return result;
}

static void raise_needs_fields(lk_obj_t *self) {
    if (LK_OBJ_ISDECLARED(self))
        lk_vm_raise_cstr(VM, "%s is made with its fields by name, such as { x = 1 }", get_name(self));

    lk_vm_raise_cstr(VM, "Only a declared type can make a record");
}

static void at_record(lk_obj_t *self, lk_scope_t *local) {
    if (!LK_OBJ_ISDECLARED(self) || local->argc != 1 || !LK_OBJ_ISLFUNC(ARG(0)))
        raise_needs_fields(self);

    lk_lfunc_t *block = lk_func_check_link(ARG(0));
    lk_obj_t *result = new_record(self, local);

    fill(result, self, block, block->first, NULL, local);
    finish(result, self, local, NULL);
    RETURN(result);
}

// Making them in steps, see OP_RECORD in exec.h
static bool is_literal(lk_instr_t *first) {
    return first->next == NULL &&
           (first->type == LK_INSTRTYPE_NUMBER || first->type == LK_INSTRTYPE_STRING ||
            first->type == LK_INSTRTYPE_CHAR || (first->type == LK_INSTRTYPE_LIST && first->v == NULL));
}

// The value of code that is_literal
// True or False, or NULL if it's something else
static lk_obj_t *get_answer(lk_lfunc_t *block, lk_instr_t *first) {
    lk_vm_t *vm = LK_VM(first);
    lk_obj_t *owner;

    if (first->next != NULL || first->type != LK_INSTRTYPE_SCOPEMSG || first->opts != 0)
        return NULL;

    struct lk_slot *slot = lk_obj_find_slot(LK_OBJ(block->scope), first->v, true, &owner);
    lk_obj_t *value = slot != NULL ? lk_obj_get_value_from_slot(owner, slot) : NULL;

    return value == vm->t_true || value == vm->t_false ? value : NULL;
}

static lk_obj_t *make_literal(lk_instr_t *first) {
    return first->type == LK_INSTRTYPE_LIST ? LK_OBJ(lk_list_new(LK_VM(first))) : lk_obj_clone(first->v);
}

// Names that ask for the call that they're in, which isn't there in steps
static bool asks_for_call(lk_instr_t *first) {
    static const char *names[] = {
        "return", "leave", "redo", "retry", "rescue", "include", "SCOPE", ":", ":=", "=", NULL};

    for (lk_instr_t *i = first; i != NULL; i = i->next) {
        if (i->type == LK_INSTRTYPE_MORE || i->opts & LK_INSTROSTART)
            return true;

        if ((i->type == LK_INSTRTYPE_APPLY || i->type == LK_INSTRTYPE_LIST) && asks_for_call(LK_INSTR(i->v)))
            return true;

        if (i->type != LK_INSTRTYPE_SCOPEMSG)
            continue;

        for (int j = 0; names[j] != NULL; j++) {
            if (vec_str_cmp_cstr(VEC(i->v), names[j]) == 0)
                return true;
        }
    }

    return false;
}

// Whether it only has something like x = 1; y = 2
bool lk_record_is_code(lk_lfunc_t *block) {
    if (block->cf.sigdef != NULL || block->cf.resultdef != NULL || block->first == NULL)
        return false;

    for (lk_instr_t *i = block->first; i != NULL; i = i->next->next) {
        if (i->type != LK_INSTRTYPE_SCOPEMSG || i->opts != LK_INSTROHASMSGARGS ||
            vec_str_cmp_cstr(VEC(i->v), "=") != 0 || i->next == NULL || i->next->type != LK_INSTRTYPE_APPLY ||
            CHKOPT(i->next->opts, LK_INSTROHASWORDS) || (i->next->next != NULL && !CHKOPT(i->next->opts, LK_INSTROEND)))
            return false;

        lk_instr_t *name = LK_INSTR(i->next->v);

        if (name == NULL || name->type != LK_INSTRTYPE_STRING || name->next == NULL || asks_for_call(name->next))
            return false;

        for (lk_instr_t *j = block->first; j != i; j = j->next->next) {
            if (VEC_EQ(VEC(LK_INSTR(j->next->v)->v), VEC(name->v)))
                return false;
        }
    }

    return true;
}

// If finding out whether something fits runs no code in Madi
static bool is_plain_check(lk_obj_t *check) {
    if (check == NULL)
        return false;

    if (!LK_OBJ_ISLIMIT(check))
        return true;

    lk_limit_t *limit = LIMIT(check);

    if (limit->condition != NULL)
        return false;

    if (limit->values != NULL)
        VEC_EACH_PTR(VEC(limit->values), i, v, if (!is_plain_check(v)) return false);

    return (limit->base == NULL || is_plain_check(limit->base)) &&
           (limit->holder == NULL || is_plain_check(limit->holder)) &&
           (limit->item == NULL || is_plain_check(limit->item));
}

void lk_maker_free(struct lk_maker *self) {
    if (self == NULL)
        return;

    if (self->slots != NULL)
        lk_slots_free(self->slots);

    free(self);
}

void lk_maker_mark(struct lk_maker *self, void (*mark)(lk_obj_t *)) {
    if (self != NULL)
        mark(self->type);
}

// Returns false if making one could need anything but the values, such as a rule. The usual way does those
bool lk_maker_update(struct lk_maker *self, lk_obj_t *type, lk_lfunc_t *block) {
    lk_vm_t *vm = LK_VM(type);
    struct lk_shape *shape = LK_OBJ_ISDECLARED(type) ? SHAPE(type) : NULL;
    lk_obj_t *owner;

    // It couldn't be made for this one the last time either
    if (self->other == type && self->type == NULL && self->version == vm->lookup_version)
        return false;

    if (shape == NULL || !shape->is_closed || shape->rule_count > 0 || vm->has_loose_types ||
        !CHKOPT(LK_FUNC(block)->cf.opts, LK_FUNCOCHECKED))
        return false;

    struct lk_slot *at = lk_obj_find_slot(type, LK_OBJ(vm->str_at), false, &owner);
    lk_obj_t *func = at != NULL ? lk_obj_get_value_from_slot(owner, at) : NULL;

    if (func == NULL || !LK_OBJ_ISCFUNC(func) || LK_CFUNC(func)->cfunc.lk != at_record)
        return false;

    if (self->slots != NULL)
        lk_slots_free(self->slots);

    self->type = NULL;
    self->other = type;
    self->version = vm->lookup_version;
    self->slots = lk_slots_alloc(vm);
    self->given = 0;
    self->has_parts = false;

    // Types that weren't looked up yet will be, so then it's worth trying again
    for (int i = 0; i < shape->field_count; i++) {
        if (shape->fields[i].check == NULL) {
            self->other = NULL;
            return false;
        }
    }

    for (lk_instr_t *i = block->first; i != NULL; i = i->next->next, self->given++) {
        struct lk_field *field = get_field(type, LK_INSTR(i->next->v)->v);

        if (field == NULL || !is_plain_check(field->check))
            return false;

        *lk_slots_set(self->slots, vm, LK_OBJ(field->name)) =
            (struct lk_slot){.typeandoption = LK_SLOTTYPE_LKOBJ, .check = field->check};
        self->has_parts |= lk_check_has_part(field->check);
    }

    for (int i = 0; i < shape->field_count; i++) {
        struct lk_field *field = &shape->fields[i];

        if (lk_slots_get(self->slots, LK_OBJ(field->name), lk_obj_hash_code(LK_OBJ(field->name))) != NULL)
            continue;

        lk_obj_t *answer = field->first != NULL ? get_answer(shape->block, field->first) : NULL, *first = answer;

        if (field->first != NULL && first == NULL)
            first = is_literal(field->first) ? make_literal(field->first) : NULL;

        if (field->first != NULL ? first == NULL || !is_plain_check(field->check) || !lk_check_fits(first, field->check)
                                 : !field->is_optional)
            return false;

        *lk_slots_set(self->slots, vm, LK_OBJ(field->name)) =
            (struct lk_slot){.typeandoption = LK_SLOTTYPE_LKOBJ,
                             .check = field->check,
                             // What to make it from, or a value that's never copied
                             .value.lkobj = answer != NULL         ? answer
                                            : field->first != NULL ? LK_OBJ(field->first)
                                                                   : vm->t_nil};
    }

    if (self->slots->layout->is_own)
        return false;

    lk_obj_watch_all(type);
    self->type = type;
    self->version = vm->lookup_version;
    return true;
}

// The code still has to put in the values that it gives
lk_obj_t *lk_maker_make(struct lk_maker *self) {
    lk_obj_t *result = lk_obj_alloc_with(self->type, lk_slots_alloc_from(self->slots));
    lk_vm_t *vm = LK_VM(result);

    for (int i = self->given; i < self->slots->layout->count; i++) {
        struct lk_slot *slot = &result->o.slots->items[i];

        if (slot->value.lkobj != vm->t_nil && slot->value.lkobj != vm->t_true && slot->value.lkobj != vm->t_false)
            slot->value.lkobj = lk_obj_add_ref(result, make_literal(LK_INSTR(slot->value.lkobj)));
    }

    return result;
}

void lk_maker_finish(struct lk_maker *self, lk_obj_t *record) {
    if (self->has_parts)
        keep_fields(record, self->type);
}

// Same as what at_record does, for steps that stop in the middle of a value. The function in local has the code
lk_scope_t *lk_record_start_value(lk_scope_t *local, lk_obj_t *record, lk_instr_t *first) {
    lk_vm_t *vm = LK_VM(local);
    lk_scope_t *scope = LK_LFUNC(LK_OBJ(VEC_ATPTR(&local->stack, 0)))->scope, *frame;

    lk_scope_stack_push(local, record);
    vm->currscope = local;
    frame = lk_scope_new(vm);
    frame->first = first;
    frame->next = NULL;
    frame->type = LK_SCOPETYPE_FIELD;
    frame->scope = scope;
    frame->self = scope->self;
    frame->receiver = scope->receiver;
    frame->parent = scope;
    frame->world = scope->world;
    lk_scope_stay_in(frame, scope);
    return frame;
}

void lk_record_set(lk_obj_t *self, lk_obj_t *name, lk_obj_t *v) {
    set_field(self, get_field(lk_obj_parent(self), name), v);
}

// Goes on after the value, and returns the record
lk_obj_t *lk_record_end_value(lk_scope_t *local, lk_instr_t *first, lk_obj_t *v) {
    lk_lfunc_t *block = LK_LFUNC(LK_OBJ(VEC_ATPTR(&local->stack, 0)));
    lk_obj_t *result = VEC_ATPTR(&local->stack, 1), *type = lk_obj_parent(result);
    lk_instr_t *i = block->first;

    while (LK_INSTR(i->next->v)->next != first)
        i = i->next->next;

    lk_scope_stack_push(local, v);
    lk_scope_stack_push(local, result);
    fill(result, type, block, i, v, local);
    finish(result, type, local, NULL);
    return result;
}

static void alloc_record_(lk_obj_t *self, lk_scope_t *local) {
    (void)local;
    raise_needs_fields(self);
}

// Makes a record from a map with the names of the fields as keys, and leaves it on the stack
lk_obj_t *lk_record_new_from_map(lk_obj_t *type, lk_map_t *values, lk_scope_t *local, lk_str_t *place) {
    lk_obj_t *result = new_record(type, local);

    for (int i = 0; i < SHAPE(type)->field_count; i++) {
        struct lk_field *field = &SHAPE(type)->fields[i];
        lk_obj_t *v = lk_map_get(values, LK_OBJ(field->name));

        if (v == NULL)
            continue;

        check_value(type, field, v, local->caller, NULL);
        set_field(result, field, v);
    }

    finish(result, type, local, place);
    return result;
}

static void fill_record_map(lk_obj_t *self, lk_scope_t *local) {
    if (!LK_OBJ_ISDECLARED(self))
        raise_needs_fields(self);

    RETURN(lk_record_new_from_map(self, LK_MAP(ARG(0)), local, NULL));
}

static void check_instance(lk_obj_t *self) {
    if (!LK_OBJ_ISINSTANCE(self))
        lk_vm_raise_cstr(VM, "Only a record can do this, and %s is a type", get_name(self));
}

static void with_record_f(lk_obj_t *self, lk_scope_t *local) {
    check_instance(self);
    lk_lfunc_t *block = lk_func_check_link(ARG(0));
    lk_obj_t *result = lk_obj_clone(self);

    lk_scope_stack_push(local, result);
    fill(result, lk_obj_parent(self), block, block->first, NULL, local);

    // Only now, since changing one field after the other could break them halfway
    lk_record_check_rules(result, NULL, NULL, NULL);
    keep_fields(result, lk_obj_parent(self));
    RETURN(result);
}

// Takes the type and the fields of another record, which gets the ones that this had. Whoever has this one
// still has it
static void become_record_obj(lk_obj_t *self, lk_scope_t *local) {
    lk_obj_t *other = ARG(0);
    lk_view_t *view = self->o.view;
    lk_slots_t *slots = self->o.slots;
    bool is_frozen = lk_obj_is_frozen(self);

    check_instance(self);
    check_instance(other);
    lk_obj_check_reach(self, NULL);
    lk_obj_check_reach(other, NULL);
    VM->lookup_version++;
    self->o.view = other->o.view;
    self->o.slots = other->o.slots;
    other->o.view = view;
    other->o.slots = slots;

    if (self->o.slots != NULL)
        self->o.slots->is_frozen = is_frozen;

    RETURN(self);
}

// A type stays the same, so there's no need for another one
static void clone_record(lk_obj_t *self, lk_scope_t *local) {
    RETURN(LK_OBJ_ISINSTANCE(self) ? lk_obj_clone(self) : self);
}

static lk_obj_t *get_declared(lk_obj_t *self) {
    lk_obj_t *type = LK_OBJ_ISINSTANCE(self) ? lk_obj_parent(self) : self;

    if (!LK_OBJ_ISDECLARED(type))
        raise_needs_fields(type);

    return type;
}

static void fields_record(lk_obj_t *self, lk_scope_t *local) {
    lk_obj_t *type = get_declared(self);
    lk_list_t *names = lk_list_new(VM);

    for (int i = 0; i < SHAPE(type)->field_count; i++)
        vec_ptr_push(VEC(names), lk_obj_clone(LK_OBJ(SHAPE(type)->fields[i].name)));

    RETURN(names);
}

static void field_type_record_str(lk_obj_t *self, lk_scope_t *local) {
    lk_obj_t *type = get_declared(self);

    lk_record_close(type);
    struct lk_field *field = get_field(type, ARG(0));

    if (field == NULL)
        lk_vm_raise_cstr(VM, "%s", explain_no_field(type, LK_STRING(ARG(0))));

    RETURN(field->check);
}

// Whether the field can be left out because it has a default
static void has_default_record_str(lk_obj_t *self, lk_scope_t *local) {
    struct lk_field *field = get_field(get_declared(self), ARG(0));

    RETURN(field != NULL && field->first != NULL ? TRUE : FALSE);
}

static void is_type_record(lk_obj_t *self, lk_scope_t *local) {
    RETURN(LK_OBJ_ISINSTANCE(self) ? FALSE : TRUE);
}

static void is_same_record_obj(lk_obj_t *self, lk_scope_t *local) {
    RETURN(self == ARG(0) ? TRUE : FALSE);
}

// Finishes total += amount for whoever called the function that calls this. Only for the standard library,
// so that a program can't use it to change a variable of the host
static void replace_read_record_obj(lk_obj_t *self, lk_scope_t *local) {
    lk_scope_t *function = local->caller;

    if (function->world != NULL || function->caller == NULL || !lk_scope_replace_last_read(function->caller, ARG(0)))
        lk_vm_raise_cstr(VM, "Cannot assign the result without a variable");

    RETURN(ARG(0));
}

static void base_limit(lk_obj_t *self, lk_scope_t *local) {
    RETURN(LIMIT(self)->base != NULL ? LIMIT(self)->base : NIL);
}

// The type that a range is made from
static void holder_limit(lk_obj_t *self, lk_scope_t *local) {
    RETURN(LIMIT(self)->holder != NULL && LIMIT(self)->item == NULL ? LIMIT(self)->holder : NIL);
}

// The ends of a range, or Nil
static void low_limit(lk_obj_t *self, lk_scope_t *local) {
    RETURN(LIMIT(self)->low != NULL ? LIMIT(self)->low : NIL);
}

static void high_limit(lk_obj_t *self, lk_scope_t *local) {
    RETURN(LIMIT(self)->high != NULL ? LIMIT(self)->high : NIL);
}

// What's in the lists or maps of list_of and map_of
static void item_limit(lk_obj_t *self, lk_scope_t *local) {
    RETURN(LIMIT(self)->item != NULL ? LIMIT(self)->item : NIL);
}

static void values_limit(lk_obj_t *self, lk_scope_t *local) {
    lk_list_t *values = lk_list_new(VM);

    if (LIMIT(self)->values != NULL)
        VEC_EACH_PTR(VEC(LIMIT(self)->values), i, v, vec_ptr_push(VEC(values), copy_value(v)));

    RETURN(values);
}

// Older recordings are from when only the same one was equal
static void eq_limit_obj(lk_obj_t *self, lk_scope_t *local) {
    RETURN(self == ARG(0) || (!lk_hold_is_off(VM, local->world) && lk_check_is_same(self, ARG(0))) ? TRUE : FALSE);
}

// What a value has to be, in words
static void phrase_obj(lk_obj_t *self, lk_scope_t *local) {
    lk_str_t *result = lk_str_new(VM);

    add_check(VEC(result), self);
    RETURN(result);
}

// What's wrong with a value for something with a name, or Nil
static void problem_obj_str_str_obj(lk_obj_t *self, lk_scope_t *local) {
    if (lk_check_fits(ARG(2), self))
        RETURN(NIL);

    RETURN(lk_check_explain(VM, LK_STRING(ARG(0)), " of ", LK_STRING(ARG(1)), self, ARG(2)));
}

// True and False have their own, so this is for everything else
static void choose_obj(lk_obj_t *self, lk_scope_t *local) {
    lk_str_t *result = lk_str_new(VM);

    add_cstr(VEC(result), "What's before ? must be True or False, not ");
    add_value(VEC(result), self);
    raise_at(local, local->caller->current, result);
}

void lk_record_lib_init(lk_vm_t *vm) {
    lk_obj_t *record = vm->t_record, *limit = vm->t_limit, *obj = vm->t_obj, *f = vm->t_func, *str = vm->t_str;
    lk_obj_t *core = LK_OBJ(vm->core);

    lk_obj_set_cfunc_lk(core, "type", type_f, f, NULL);
    lk_obj_set_cfunc_lk(core, "one_of", one_of, (lk_obj_t *)-1);
    lk_obj_set_cfunc_lk(core, "list_of", list_of_obj, obj, NULL);
    lk_obj_set_cfunc_lk(core, "map_of", map_of_obj, obj, NULL);
    lk_obj_set_cfunc_lk(obj, "_maybe", maybe_obj, NULL);
    lk_obj_set_cfunc_lk(obj, "_phrase", phrase_obj, NULL);
    lk_obj_set_cfunc_lk(obj, "_called", called_obj_str, str, NULL);
    lk_obj_set_cfunc_lk(obj, "where", where_obj, (lk_obj_t *)-1);
    lk_obj_set_cfunc_lk(obj, "_problem", problem_obj_str_str_obj, str, str, obj, NULL);
    lk_obj_set_cfunc_lk(vm->t_num, "from", from_num_num, vm->t_num, NULL);
    lk_obj_set_cfunc_lk(vm->t_num, "from", from_num_num, vm->t_num, vm->t_num, NULL);
    lk_obj_set_cfunc_lk(obj, "?", choose_obj, (lk_obj_t *)-1);

    lk_obj_set_cfunc_lk(vm->t_link, "_settings", settings_link_f, f, NULL);
    lk_global_set("Record", record);
    lk_obj_set_cfunc_lk(record, "at", at_record, (lk_obj_t *)-1);
    lk_obj_set_cfunc_lk(record, "alloc", alloc_record_, NULL);
    lk_obj_set_cfunc_lk(record, "clone", clone_record, NULL);
    lk_obj_set_cfunc_lk(record, "with", with_record_f, f, NULL);
    lk_obj_set_cfunc_lk(record, "_become", become_record_obj, obj, NULL);
    lk_obj_set_cfunc_lk(record, "_fill", fill_record_map, vm->t_map, NULL);
    lk_obj_set_cfunc_lk(record, "_fields", fields_record, NULL);
    lk_obj_set_cfunc_lk(record, "_field_type", field_type_record_str, str, NULL);
    lk_obj_set_cfunc_lk(record, "_default?", has_default_record_str, str, NULL);
    lk_obj_set_cfunc_lk(record, "_type?", is_type_record, NULL);
    lk_obj_set_cfunc_lk(record, "_same?", is_same_record_obj, obj, NULL);
    lk_obj_set_cfunc_lk(record, "_replace_read", replace_read_record_obj, obj, NULL);

    lk_global_set("OneOf", limit);
    LIMIT(vm->t_answer)->holder = vm->t_bool;
    lk_obj_freeze(vm->t_answer);
    lk_global_set(".answer", vm->t_answer);
    lk_obj_set_cfunc_lk(limit, "==", eq_limit_obj, obj, NULL);
    lk_obj_set_cfunc_result(limit, vm->t_bool, "==", NULL);
    lk_obj_set_cfunc_lk(limit, "_base", base_limit, NULL);
    lk_obj_set_cfunc_lk(limit, "_holder", holder_limit, NULL);
    lk_obj_set_cfunc_lk(limit, "_low", low_limit, NULL);
    lk_obj_set_cfunc_lk(limit, "_high", high_limit, NULL);
    lk_obj_set_cfunc_lk(limit, "_item", item_limit, NULL);
    lk_obj_set_cfunc_lk(limit, "values", values_limit, NULL);
}
