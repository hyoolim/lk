// Things that steps often do, without a call or a scope for them. Part of vm.c, see exec.h for the whole idea.
//
// That's math, reading and changing variables and fields, finding out which case takes the arguments, and what at,
// push! and ++= do. Each one gives up if there's anything unusual, before it has changed anything. Then the usual way
// does it.

enum { KIND_NOT = 32, KIND_UPDATE = 64 };

// What the sign does with two whole numbers
static uint8_t read_kind(madi_vm_t *vm, struct op *o) {
    madi_obj_t *func = get_basic(MADI_OBJ(vm->exec_home->one), o->look), *owner, *half = MADI_OBJ(vm->exec_home->half);

    // Most of the time a sign is the same for all numbers, but a program can change that for one kind of them
    bool has_doubles = get_basic(half, o->look) == func;

    o->kind = MADI_BASIC_NONE;

    if (func != NULL && MADI_OBJ_IS_CFUNC(func)) {
        o->kind = MADI_CFUNC(func)->basic | (MADI_CFUNC(func)->is_update ? KIND_UPDATE : 0);

    } else if (func != NULL && MADI_OBJ_IS_LFUNC(func)) {
        madi_instr_t *first = get_steps(MADI_LFUNC(func)), *second = first != NULL ? first->next->next : NULL;
        madi_sig_t *sig = first != NULL ? VEC_AT_PTR(MADI_FUNC(func)->cf.sigs, 0) : NULL;

        if (first != NULL && !MADI_HAS_OPTION(second->opts, MADI_INSTR_HAS_MSG_ARGS) &&
            madi_sig_is_match(sig, MADI_OBJ(vm->exec_home->one))) {
            madi_obj_t *inner = get_basic(MADI_OBJ(vm->exec_home->one), first);
            struct madi_slot *slot = madi_obj_find_cached(vm->t_true, second, &owner);

            if (inner != NULL && MADI_OBJ_IS_CFUNC(inner) && !MADI_CFUNC(inner)->is_update && slot != NULL &&
                madi_obj_get_value_from_slot(owner, slot) == vm->t_false)
                o->kind = MADI_CFUNC(inner)->basic | KIND_NOT;

            has_doubles = has_doubles && madi_sig_is_match(sig, half) && get_basic(half, first) == inner;
        }
    }

    o->has_doubles = o->kind != MADI_BASIC_NONE && has_doubles;
    o->version = vm->lookup_version;
    return o->kind;
}

// The result often goes where one of the two is. So without one nothing changes there, since both are still needed
static inline __attribute__((always_inline)) bool
do_ints_at_once(madi_vm_t *vm, uint8_t kind, val_t a, val_t b, val_t *res) {
    intptr_t r, x = (intptr_t)a, y = (intptr_t)b;

#define ANSWER(v) (*res = (val_t)((v) ? vm->t_true : vm->t_false), true)
    switch (kind) {
    case MADI_BASIC_ADD:
        if (__builtin_add_overflow(x, y - 1, &r))
            return false;

        *res = (val_t)r;
        return true;
    case MADI_BASIC_SUBTRACT:
        if (__builtin_sub_overflow(x, y - 1, &r))
            return false;

        *res = (val_t)r;
        return true;
    case MADI_BASIC_MULTIPLY:
        if (__builtin_mul_overflow(x - 1, y >> 1, &r))
            return false;

        *res = (val_t)r | 1;
        return true;
    case MADI_BASIC_MOD:
        if (y <= 1 || x < 0)
            return false;

        *res = MADI_FROM_INT(MADI_TO_INT(a) % MADI_TO_INT(b));
        return true;
    case MADI_BASIC_FLOOR_DIVIDE:
        if (y <= 1 || x < 0)
            return false;

        *res = MADI_FROM_INT(MADI_TO_INT(a) / MADI_TO_INT(b));
        return true;
    case MADI_BASIC_EQ:
        return ANSWER(x == y);
    case MADI_BASIC_LT:
        return ANSWER(x < y);
    case MADI_BASIC_GT:
        return ANSWER(x > y);
    case MADI_BASIC_EQ | KIND_NOT:
        return ANSWER(x != y);
    case MADI_BASIC_LT | KIND_NOT:
        return ANSWER(x >= y);
    case MADI_BASIC_GT | KIND_NOT:
        return ANSWER(x <= y);
    case MADI_BASIC_CMP:
        *res = MADI_FROM_INT((x > y) - (x < y));
        return true;
    default:
        return false;
    }
#undef ANSWER
}

static bool do_ints(madi_vm_t *vm, uint8_t kind, val_t a, val_t b, val_t *res) {
    return do_ints_at_once(vm, kind, a, b, res);
}

// Gives a sign a step of its own, after it had whole numbers. at is how many steps after the first one it is
static void shorten(madi_vm_t *vm, struct op *o, enum sides sides, int at) {
    static const uint8_t kinds[SIGN_COUNT] = {
        [DO_ADD] = MADI_BASIC_ADD,
        [DO_SUBTRACT] = MADI_BASIC_SUBTRACT,
        [DO_MULTIPLY] = MADI_BASIC_MULTIPLY,
        [DO_MOD] = MADI_BASIC_MOD,
        [DO_LT] = MADI_BASIC_LT,
        [DO_GT] = MADI_BASIC_GT,
        [DO_EQ] = MADI_BASIC_EQ,
        [DO_GE] = MADI_BASIC_LT | KIND_NOT,
        [DO_LE] = MADI_BASIC_GT | KIND_NOT,
        [DO_NE] = MADI_BASIC_EQ | KIND_NOT,
    };

    for (int i = 0; i < SIGN_COUNT; i++) {
        if (kinds[i] != o[at].kind)
            continue;

        bool is_test = i >= DO_LT && (o[at + 1].code == OP_RELAY || o[at + 1].code == OP_CHOOSE);

        o->code = (uint8_t)(is_test ? OP_TEST(sides, i) : OP_SIGN(sides, i));
        o->sign_version = vm->lookup_version;
        return;
    }
}

static inline bool is_int(madi_vm_t *vm, madi_obj_t *v) {
    return v->o.view == vm->t_int->o.view && v->o.slots == NULL && v->o.mark.id == 0 &&
           MADI_FITS_INT(MADI_NUM(v)->data.i);
}

// The number itself, if there's no need for the object
static inline val_t get_direct(madi_vm_t *vm, madi_obj_t *v) {
    return is_int(vm, v) ? MADI_FROM_INT(MADI_NUM(v)->data.i) : (val_t)v;
}

// Whether a type takes it, without asking the type
static inline bool is_direct_match(madi_vm_t *vm, val_t v, madi_obj_t *type) {
    return MADI_IS_INT(v) ? type == vm->t_num || type == vm->t_int : MADI_IS_CHAR(v) && type == vm->t_str;
}

static inline bool is_plain_match(madi_vm_t *vm, val_t v, madi_obj_t *type) {
    return type == vm->t_obj || is_direct_match(vm, v, type) ||
           (!MADI_IS_DIRECT(v) && MADI_OBJ(v)->o.view->type == type && MADI_OBJ(v) != type);
}

// Same for what most functions take and give. Says no if the type has to be asked, as for one that's made from another
static inline bool is_quick_match(madi_vm_t *vm, val_t v, madi_obj_t *type) {
    if (is_plain_match(vm, v, type))
        return true;

    // As in Integer?
    return MADI_OBJ_IS_LIMIT(type) && ((madi_limit_t *)type)->base != NULL &&
           (v == (val_t)vm->t_nil || is_plain_match(vm, v, ((madi_limit_t *)type)->base));
}

// The number itself, which is the same for math
static inline val_t unbox(madi_vm_t *vm, val_t v) {
    return !MADI_IS_DIRECT(v) && is_int(vm, MADI_OBJ(v)) ? MADI_FROM_INT(MADI_NUM(MADI_OBJ(v))->data.i) : v;
}

static inline bool is_double(madi_vm_t *vm, val_t v) {
    return !MADI_IS_DIRECT(v) && MADI_OBJ(v)->o.view == vm->t_float->o.view && MADI_OBJ(v)->o.slots == NULL;
}

// Same with a decimal on at least one side
static bool do_doubles(madi_vm_t *vm, uint8_t kind, val_t a, val_t b, val_t *res) {
    if (is_double(vm, a) ? !MADI_IS_INT(b) && !is_double(vm, b) : !MADI_IS_INT(a) || !is_double(vm, b))
        return false;

    num_t x = MADI_IS_INT(a) ? num_from_int(MADI_TO_INT(a)) : MADI_NUM(MADI_OBJ(a))->data;
    num_t y = MADI_IS_INT(b) ? num_from_int(MADI_TO_INT(b)) : MADI_NUM(MADI_OBJ(b))->data;
    double left = num_to_double(x), right = num_to_double(y), result;

#define ANSWER(v) (*res = (val_t)((v) ? vm->t_true : vm->t_false), true)
    switch (kind) {
    case MADI_BASIC_ADD:
        result = left + right;
        break;
    case MADI_BASIC_SUBTRACT:
        result = left - right;
        break;
    case MADI_BASIC_MULTIPLY:
        result = left * right;
        break;
    case MADI_BASIC_DIVIDE:
        if (right == 0)
            return false;

        result = left / right;
        break;
    case MADI_BASIC_EQ:
        return ANSWER(num_cmp(x, y) == 0);
    case MADI_BASIC_LT:
        return ANSWER(num_cmp(x, y) == -1);
    case MADI_BASIC_GT:
        return ANSWER(num_cmp(x, y) == 1);
    case MADI_BASIC_EQ | KIND_NOT:
        return ANSWER(num_cmp(x, y) != 0);
    case MADI_BASIC_LT | KIND_NOT:
        return ANSWER(num_cmp(x, y) != -1);
    case MADI_BASIC_GT | KIND_NOT:
        return ANSWER(num_cmp(x, y) != 1);
    default:
        return false;
    }
#undef ANSWER

    *res = (val_t)madi_num_new_from_double(vm, result);
    return true;
}

static bool do_unboxed(madi_vm_t *vm, struct op *o, uint8_t kind, val_t a, val_t b, val_t *res) {
    a = unbox(vm, a);
    b = unbox(vm, b);
    return MADI_IS_INT(a) && MADI_IS_INT(b) ? do_ints(vm, kind, a, b, res)
                                            : o->has_doubles && do_doubles(vm, kind, a, b, res);
}

static inline val_t from_num(madi_vm_t *vm, num_t n) {
    return n.type == NUM_TYPE_INT && MADI_FITS_INT(n.i) ? MADI_FROM_INT(n.i) : (val_t)madi_num_new(vm, n);
}

// Same as do_basic, for anything plain
static bool do_plain(madi_vm_t *vm, struct op *o, val_t *a, val_t *b, bool is_update, val_t *res) {
    madi_obj_t *left = box(vm, a), *right = box(vm, b), *result = NULL;

    if (!is_plain(vm, left) || !is_plain(vm, right))
        return false;

    madi_obj_t *func = get_basic(left, o->look);
    num_t num;

    if (func == NULL)
        return false;

    if (MADI_OBJ_IS_LFUNC(func)) {
        *res = is_update ? 0 : (val_t)do_steps(vm, MADI_LFUNC(func), left, right, 0);
        return *res != 0;
    }

    if (!MADI_OBJ_IS_CFUNC(func) || MADI_CFUNC(func)->is_update != is_update ||
        !calc(vm, MADI_CFUNC(func)->basic, left, right, &num, &result))
        return false;

    *res = result != NULL ? (val_t)result : from_num(vm, num);
    return true;
}

// Whether something with this view can still fit other types than most others with it. That's so for the types
// themselves, and for what has a type in its slots
static inline bool is_special(madi_obj_t *v) {
    return MADI_OBJ_OWNS_VIEW(v) || (v->o.slots != NULL && v->o.slots->layout->type_at >= 0);
}

enum { ORDER_KNOWN = 8, ORDER_IS_BOOLEAN = 16 };

// Most signs for texts are written in Madi, and only say which of the two comes first. This finds out what they say
// when the left one is less, the same and more, which are the lowest three bits. Returns 0 if it's something else
static int get_order(madi_vm_t *vm, struct op *o) {
    if (o->order_version != vm->lookup_version || o->order == 0) {
        // Two that come after each other
        madi_obj_t *samples[2] = {madi_str_new_from_char(vm, 'a'), madi_str_new_from_char(vm, 'b')};
        int order = ORDER_KNOWN | ORDER_IS_BOOLEAN;

        for (int i = 0; i < 3; i++) {
            val_t a = (val_t)samples[i == 2], b = (val_t)samples[i == 0], res;

            if (!do_plain(vm, o, &a, &b, false, &res) || (res != (val_t)vm->t_true && res != (val_t)vm->t_false)) {
                order = ORDER_KNOWN;
                break;
            }

            order |= (res == (val_t)vm->t_true) << i;
        }

        o->order = (uint8_t)order;
        o->order_version = vm->lookup_version;
    }

    return o->order & ORDER_IS_BOOLEAN ? o->order : 0;
}

static inline val_t get_answer(madi_vm_t *vm, int order, int cmp) {
    return (val_t)(order >> ((cmp > 0) - (cmp < 0) + 1) & 1 ? vm->t_true : vm->t_false);
}

static inline bool is_text(madi_vm_t *vm, val_t v) {
    return MADI_IS_CHAR(v) || (!MADI_IS_INT(v) && MADI_OBJ(v)->o.view == vm->t_str->o.view);
}

// Compares two texts
static inline bool do_order(madi_vm_t *vm, struct op *o, val_t a, val_t b, val_t *res) {
    int order, cmp;

    // Only the left one gets asked, so what else the right one has doesn't matter, such as the name of a constant
    if (!is_text(vm, a) || !is_text(vm, b) || (!MADI_IS_CHAR(a) && MADI_OBJ(a)->o.slots != NULL) ||
        (!MADI_IS_CHAR(b) && is_special(MADI_OBJ(b))) || (order = get_order(vm, o)) == 0)
        return false;

    if (MADI_IS_CHAR(a))
        cmp = MADI_IS_CHAR(b) ? text_cmp_chars(MADI_TO_CHAR(a), MADI_TO_CHAR(b))
                              : text_cmp_char(MADI_TO_CHAR(a), MADI_SEQ_DATA(MADI_OBJ(b)));
    else
        cmp = MADI_IS_CHAR(b) ? -text_cmp_char(MADI_TO_CHAR(b), MADI_SEQ_DATA(MADI_OBJ(a)))
                              : vec_cmp(MADI_SEQ_DATA(MADI_OBJ(a)), MADI_SEQ_DATA(MADI_OBJ(b)));

    *res = get_answer(vm, order, cmp);
    return true;
}

// Reads a variable or field that isn't a function. Numbers and characters are copied unless something gets sent to it
static inline val_t read_slot(madi_vm_t *vm, madi_obj_t *owner, struct madi_slot *slot, bool is_recv) {
    if (MADI_SLOT_GET_TYPE(slot) == MADI_SLOT_TYPE_OBJ && !is_recv) {
        if (MADI_IS_DIRECT(slot->value.obj))
            return (val_t)slot->value.obj;

        return get_direct(vm, slot->value.obj);
    }

    return (val_t)madi_obj_get_value_from_slot(owner, slot);
}

// Where the variable is, if it's in the scope itself and was there the last time
static inline struct madi_slot *find_near(struct op *o, madi_instr_t *look, madi_scope_t *scope) {
    madi_slots_t *slots = scope->o.slots;

    if (slots == NULL || slots->layout != o->near ||
        (o->near->is_own && !madi_layout_is_name_at(o->near, o->near_at, look->v)))
        return NULL;

    struct madi_slot *slot = &slots->items[o->near_at];

    return MADI_SLOT_GET_TYPE(slot) == MADI_SLOT_TYPE_OBJ ? slot : NULL;
}

static __attribute__((noinline)) struct madi_slot *
find_far(struct op *o, madi_instr_t *look, madi_scope_t *scope, madi_obj_t **owner) {
    struct madi_slot *slot = find_variable(scope, look, owner);

    if (look->place.depth == 1 && !look->place.is_outside) {
        o->near = look->place.at[0];
        o->near_at = look->place.index;
    }

    return slot;
}

static inline madi_obj_t *to_slot(madi_obj_t *owner, val_t v) {
    return MADI_IS_DIRECT(v) ? MADI_OBJ(v) : madi_obj_add_ref(owner, MADI_OBJ(v));
}

static inline madi_obj_t *to_item(madi_obj_t *list, val_t v) {
    if (!MADI_IS_DIRECT(v))
        return madi_obj_add_ref(list, MADI_OBJ(v));

    if (list->o.mark.no_direct)
        return madi_obj_new_from_direct(list, MADI_OBJ(v));

    list->o.mark.has_direct = true;
    return MADI_OBJ(v);
}

// If it's not frozen or out of reach
static inline bool is_changeable(madi_vm_t *vm, madi_obj_t *o) {
    return !o->o.mark.is_frozen && (o->o.slots == NULL || !o->o.slots->is_frozen) && o->o.made >= vm->exec_limit;
}

static inline bool is_answer(madi_vm_t *vm, val_t v) {
    return v == (val_t)vm->t_true || v == (val_t)vm->t_false;
}

static inline bool is_open_slot(madi_vm_t *vm, madi_obj_t *owner, struct madi_slot *slot) {
    return !MADI_SLOT_HAS_OPTION(slot, MADI_SLOT_OPTION_READONLY) && MADI_SLOT_GET_TYPE(slot) != MADI_SLOT_TYPE_LINK &&
           is_changeable(vm, owner) && !(MADI_OBJ_IS_RECORD(owner) && madi_record_has_rules(owner));
}

// Same as store for numbers and characters in variables, which is most of what loops change
static inline bool store_direct(madi_vm_t *vm, madi_obj_t *owner, struct madi_slot *slot, val_t v) {
    if (!MADI_IS_DIRECT(v) || MADI_SLOT_GET_TYPE(slot) != MADI_SLOT_TYPE_OBJ || !is_open_slot(vm, owner, slot) ||
        !(slot->check == vm->t_obj || (slot->check != NULL && is_quick_match(vm, v, slot->check))))
        return false;

    MADI_OBJ_NOTE_VALUE(vm, owner, slot, MADI_OBJ(v));
    slot->value.obj = MADI_OBJ(v);
    return true;
}

// Changes a variable or field. Returns false if there's more to it
static bool store(madi_vm_t *vm, madi_obj_t *owner, struct madi_slot *slot, val_t *v) {
    if (!is_open_slot(vm, owner, slot))
        return false;

    if (MADI_IS_DIRECT(*v) && MADI_SLOT_GET_TYPE(slot) == MADI_SLOT_TYPE_OBJ &&
        (slot->check == vm->t_obj || (slot->check != NULL && is_quick_match(vm, *v, slot->check)))) {
        MADI_OBJ_NOTE_VALUE(vm, owner, slot, MADI_OBJ(*v));
        slot->value.obj = MADI_OBJ(*v);
        return true;
    }

    box(vm, v);

    if (slot->check == vm->t_answer && is_answer(vm, *v) && MADI_SLOT_GET_TYPE(slot) == MADI_SLOT_TYPE_OBJ &&
        !owner->o.slots->is_watched) {
        MADI_OBJ_NOTE_VALUE(vm, owner, slot, MADI_OBJ(*v));
        slot->value.obj = MADI_OBJ(*v);
        return true;
    }

    if (MADI_OBJ_IS_FUNC(MADI_OBJ(*v)))
        return false;

    if (slot->check != NULL && MADI_OBJ_IS_LIMIT(slot->check)
            ? !is_quick_match(vm, *v, slot->check)
            : slot->check != vm->t_obj && !madi_check_fits(MADI_OBJ(*v), slot->check))
        return false;

    // Same as setting it, if nothing has to know about it
    if (slot->check == vm->t_obj && MADI_SLOT_GET_TYPE(slot) == MADI_SLOT_TYPE_OBJ && !owner->o.slots->is_watched) {
        MADI_OBJ_NOTE_VALUE(vm, owner, slot, MADI_OBJ(*v));
        slot->value.obj = madi_obj_add_ref(owner, MADI_OBJ(*v));

    } else {
        madi_obj_set_value_on_slot(owner, slot, MADI_OBJ(*v));
    }

    return true;
}

// Same as = for a variable of a scope that isn't around the code, as in account.balance = 5. Returns false if there's
// more to it, such as a mistake
static bool store_in_scope(madi_vm_t *vm, madi_obj_t *scope, val_t name, val_t *v) {
    box(vm, &name);

    if (vec_str_get(MADI_SEQ_DATA(MADI_OBJ(name)), 0) == '_')
        return false;

    struct madi_slot *slot = madi_obj_get_slot(scope, MADI_OBJ(name));

    return slot != NULL && (*v != (val_t)vm->t_nil || madi_check_fits(vm->t_nil, slot->check)) &&
           store(vm, scope, slot, v);
}

// Whether do_plain could do it
static bool is_maybe_basic(madi_obj_t *func) {
    if (MADI_OBJ_IS_LFUNC(func))
        return get_steps(MADI_LFUNC(func)) != NULL;

    return !MADI_OBJ_IS_CFUNC(func) || MADI_CFUNC(func)->basic != MADI_BASIC_NONE;
}

static inline struct madi_slot *find_slot(madi_vm_t *vm, struct op *o, madi_obj_t *recv, madi_obj_t **owner) {
    if (recv->o.slots != NULL) {
        madi_instr_t *look = o->look;

        // Most of the time it's a field that was in the same place before
        if (look->own == recv->o.slots->layout && look->own_index >= 0) {
            *owner = recv;
            return &recv->o.slots->items[look->own_index];
        }

        // Or something that its type has. Anything the layout says is the same for all objects that have it
        madi_layout_t *layout = recv->o.slots->layout;

        if (look->own == layout && layout->type_at >= 0) {
            struct madi_cache *cache = &look->cache;
            struct madi_slot *type = &recv->o.slots->items[layout->type_at];

            if (cache->version == vm->lookup_version && cache->view == recv->o.view && cache->type != NULL &&
                cache->type == type->value.obj && MADI_SLOT_GET_TYPE(type) == MADI_SLOT_TYPE_OBJ &&
                !MADI_OBJ_OWNS_VIEW(recv)) {
                *owner = cache->owner;
                return cache->slot;
            }
        }

        return madi_obj_find_cached(recv, look, owner);
    }

    if (o->view == recv->o.view && o->found_version == vm->lookup_version) {
        *owner = NULL;
        return o->slot;
    }

    struct madi_slot *slot = madi_obj_find_cached(recv, o->look, owner);

    o->view = recv->o.view;
    o->slot = slot;
    o->found_version = vm->lookup_version;
    o->is_size = o->is_at = false;
    o->is_method = slot == NULL || !is_maybe_basic(madi_obj_get_value_from_slot(*owner, slot));
    o->picked.slotv = NULL;
    o->push = NULL;
    return slot;
}

// Reads a field that was in the same place before. Returns false if it isn't, or if it has a function
static inline bool read_field(madi_vm_t *vm, struct op *o, madi_obj_t *recv, val_t *res) {
    madi_slots_t *slots = recv->o.slots;

    if (slots == NULL || o->look->own != slots->layout || o->look->own_index < 0)
        return false;

    struct madi_slot *slot = &slots->items[o->look->own_index];
    madi_obj_t *v = slot->value.obj;

    if (MADI_SLOT_GET_TYPE(slot) != MADI_SLOT_TYPE_OBJ)
        return false;

    // Nothing changes without one, since it can be written over what it's read from
    if (MADI_IS_DIRECT(v) ? o->is_recv : MADI_OBJ_IS_CALLABLE(v))
        return false;

    *res = MADI_IS_DIRECT(v) || o->is_recv ? (val_t)v : get_direct(vm, v);
    return true;
}

static bool takes_anything(madi_vm_t *vm, madi_lfunc_t *func) {
    vec_t *sigs = func->cf.sigs;

    func->any = 2;

    if (func->cf.bound != NULL || func->scope == NULL)
        return false;

    for (int i = 0; sigs != NULL && i < VEC_COUNT(sigs); i++) {
        madi_sig_t *sig = VEC_AT_PTR(sigs, i);

        if (sig == NULL || sig->parts != NULL || (sig->check != NULL && sig->check != vm->t_obj))
            return false;
    }

    func->any = 1;
    return true;
}

// Whether a function without other cases takes the arguments, as far as is_quick_match can say. There are as many as it
// needs
static inline bool takes_quickly(madi_vm_t *vm, madi_lfunc_t *func, val_t *args, int argc) {
    vec_t *sigs = func->cf.sigs;

    if (func->cf.bound != NULL || func->scope == NULL)
        return false;

    for (int i = 0; sigs != NULL && i < VEC_COUNT(sigs) && i < argc; i++) {
        madi_sig_t *sig = VEC_AT_PTR(sigs, i);

        if (sig != NULL && (sig->parts != NULL || (sig->check != NULL && !is_quick_match(vm, args[i], sig->check))))
            return false;
    }

    return true;
}

// Same for one that is_simple_call says yes to, so that it has all of its arguments and none of them has parts
static inline bool takes_simply(madi_vm_t *vm, madi_lfunc_t *func, val_t *args, int argc) {
    for (int i = 0; i < argc; i++) {
        madi_sig_t *sig = ((madi_sig_t **)(void *)func->cf.sigs->first)[i];

        if (sig->check != NULL && !is_quick_match(vm, args[i], sig->check))
            return false;
    }

    return true;
}

static bool has_plain_sigs(madi_lfunc_t *func, int argc) {
    vec_t *sigs = func->cf.sigs;

    if (func->cf.bound != NULL || func->cf.rest != NULL || (argc > 0 && (sigs == NULL || VEC_COUNT(sigs) < argc)))
        return false;

    for (int i = 0; i < argc; i++) {
        madi_sig_t *sig = VEC_AT_PTR(sigs, i);

        if (sig == NULL || sig->parts != NULL)
            return false;
    }

    return true;
}

// Whether all that a call needs is a frame, if that was so before. Then its code has steps, without a scope, and it has
// as many registers as arguments or more. What can change later is checked every time
static inline bool is_simple_call(madi_vm_t *vm, madi_obj_t *func, madi_obj_t *recv, val_t *args, int argc) {
    if (!MADI_OBJ_IS_LFUNC(func) || !MADI_LFUNC(func)->is_simple)
        return false;

    madi_lfunc_t *code = MADI_LFUNC(func);

    return argc == code->first->unit->param_count && !MADI_HAS_OPTION(code->cf.opts, MADI_FUNC_KEEPS_PROMISE) &&
           (code->any == 1 || takes_simply(vm, code, args, argc)) && (recv == NULL || !MADI_OBJ_IS_SCOPE(recv));
}

// Whether matching it can't run code. A function for a name with ? gets wrapped, so that it's checked too
static bool is_simple_sig(madi_vm_t *vm, madi_sig_t *sig) {
    if (sig->check != NULL && MADI_OBJ_IS_LIMIT(sig->check) && !madi_limit_is_simple(sig->check))
        return false;

    if (sig->parts != NULL)
        VEC_EACH_PTR(MADI_SEQ_DATA(sig->parts), i, part, {
            if (MADI_SIG(part)->check == vm->t_answer || !is_simple_sig(vm, part))
                return false;
        });

    return true;
}

static bool is_limit_free(vec_t *sigs, int argc, bool can_be_simple) {
    for (int i = 0; sigs != NULL && i < VEC_COUNT(sigs) && i < argc; i++) {
        madi_sig_t *sig = VEC_AT_PTR(sigs, i);

        if (sig != NULL && sig->check != NULL && MADI_OBJ_IS_LIMIT(sig->check) &&
            !(can_be_simple && madi_limit_is_simple(sig->check)))
            return false;
    }

    return true;
}

static madi_func_t *pick_any(madi_vm_t *vm, madi_func_t *func, val_t *args, int argc) {
    if (MADI_OBJ_IS_GFUNC(MADI_OBJ(func))) {
        VEC_EACH_PTR(MADI_GFUNC(func)->funcs, i, f, {
            madi_func_t *found = pick_any(vm, MADI_FUNC(f), args, argc);

            if (found != NULL || vm->exec_home->is_unsure)
                return found;
        });
        return NULL;
    }

    if (argc < func->cf.min_argc || argc > func->cf.max_argc ||
        (MADI_OBJ_IS_LFUNC(MADI_OBJ(func)) && MADI_LFUNC(func)->scope == NULL))
        return NULL;

    vec_t *sigs = func->cf.sigs;

    for (int i = 0; sigs != NULL && i < VEC_COUNT(sigs); i++) {
        madi_sig_t *sig = VEC_AT_PTR(sigs, i);

        if (sig == NULL || (sig->parts == NULL && (sig->check == NULL || sig->check == vm->t_obj)))
            continue;

        if (sig->parts == NULL && is_direct_match(vm, args[i], sig->check))
            continue;

        if ((sig->check == vm->t_answer && !is_answer(vm, args[i])) || !is_simple_sig(vm, sig)) {
            vm->exec_home->is_unsure = true;
            return NULL;
        }

        if (!madi_sig_is_match(sig, box(vm, &args[i])))
            return NULL;
    }

    return func;
}

// Returns the case that takes the arguments, or NULL if there's none or if it can't be said without running code
static madi_func_t *pick(madi_vm_t *vm, madi_func_t *func, val_t *args, int argc) {
    vm->exec_home->is_unsure = false;
    return pick_any(vm, func, args, argc);
}

static bool is_free_of_limits(madi_obj_t *func) {
    if (MADI_OBJ_IS_GFUNC(func)) {
        VEC_EACH_PTR(MADI_GFUNC(func)->funcs, i, f, if (!is_free_of_limits(f)) return false);
        return true;
    }

    return is_limit_free(MADI_FUNC(func)->cf.sigs, INT32_MAX, false);
}

// Such as text ++= 'more', which gives a new text, and list ++= [1], which gives the same list. Returns NULL if there's
// more to it
static madi_obj_t *add_to_text(madi_vm_t *vm, struct op *o, val_t to, val_t more) {
    if (MADI_IS_INT(to) || MADI_IS_INT(more))
        return NULL;

    box(vm, &to);

    if (MADI_OBJ(to)->o.slots != NULL ||
        (MADI_OBJ(to)->o.view != vm->t_str->o.view && MADI_OBJ(to)->o.view != vm->t_list->o.view))
        return NULL;

    madi_obj_t *other = box(vm, &more);

    if (!madi_obj_is_only_named(other) || other->o.view != MADI_OBJ(to)->o.view)
        return NULL;

    if (o->concat == NULL || o->found_version != vm->lookup_version || o->view != MADI_OBJ(to)->o.view ||
        o->more != other->o.view || other->o.slots != NULL) {
        struct madi_lookup lookup;
        madi_obj_t *found = NULL, *name = o->look->v;

        madi_lookup_init(&lookup, MADI_OBJ(to), true, false);

        for (madi_obj_t *at = MADI_OBJ(to); at != NULL && found == NULL; at = madi_lookup_next(&lookup)) {
            struct madi_slot *slot = madi_obj_get_slot(at, name);
            bool is_there = slot != NULL && MADI_SLOT_IS_FOR(slot, false);
            madi_obj_t *func = is_there ? madi_obj_get_value_from_slot(MADI_OBJ(to), slot) : NULL;

            if (func == NULL)
                continue;

            if (!MADI_OBJ_IS_CALLABLE(func))
                return NULL;

            // Whether one takes it could depend on what's in the text
            if (!is_free_of_limits(func))
                return NULL;

            found = MADI_OBJ(pick(vm, MADI_FUNC(func), &more, 1));
        }

        // So that a new case or method makes the version go up
        if (get_basic(MADI_OBJ(to), o->look) == NULL || found == NULL)
            return NULL;

        o->concat = found;
        o->view = MADI_OBJ(to)->o.view;
        o->more = other->o.slots == NULL ? other->o.view : NULL;
        o->found_version = vm->lookup_version;
    }

    return madi_seq_concat(MADI_OBJ(to), o->concat, other);
}

// For a sign that gives the variable another value, such as += and ++=
static bool update_plain(madi_vm_t *vm, struct op *o, val_t *a, val_t *b, val_t *res) {
    // It added to a text or a list the last time
    if (o->concat != NULL && (*res = (val_t)add_to_text(vm, o, *a, *b)) != 0)
        return true;

    return do_plain(vm, o, a, b, true, res) || (*res = (val_t)add_to_text(vm, o, *a, *b)) != 0;
}

// Remembers which case of ? is for the value, if that only calls one of the blocks or nothing
static bool find_choice(madi_vm_t *vm, struct op *o, madi_obj_t *v, bool is_true) {
    madi_obj_t *owner, *slotv = get_basic(v, o->look);
    val_t blocks[2];
    int count = 0;

    if (slotv == NULL)
        return false;

    for (madi_instr_t *i = MADI_INSTR(o->msg->next->v); i != NULL; i = i->next)
        blocks[count++] = (val_t)i->v;

    // The one with all cases
    slotv = madi_obj_get_value_from_slot(v, madi_obj_find_cached(v, o->look, &owner));

    madi_func_t *func = pick(vm, MADI_FUNC(slotv), blocks, count);

    if (func == NULL || !MADI_OBJ_IS_LFUNC(MADI_OBJ(func)) || func->cf.bound != NULL)
        return false;

    if (!MADI_LFUNC(func)->is_relay_known)
        madi_lfunc_read_relay(MADI_LFUNC(func));

    if (MADI_LFUNC(func)->relay == MADI_RELAY_NONE || MADI_LFUNC(func)->is_retrying)
        return false;

    if (o->version != vm->lookup_version)
        o->choice[!is_true].func = NULL;

    o->version = vm->lookup_version;
    o->choice[is_true].slotv = slotv;
    o->choice[is_true].func = MADI_LFUNC(func);
    return true;
}

// Whether only the types of the arguments decide which case takes them, and not what they are
static bool is_by_type(madi_vm_t *vm, madi_func_t *func) {
    if (MADI_OBJ_IS_GFUNC(MADI_OBJ(func))) {
        VEC_EACH_PTR(MADI_GFUNC(func)->funcs, i, f, if (!is_by_type(vm, MADI_FUNC(f))) return false);
        return true;
    }

    vec_t *sigs = func->cf.sigs;

    for (int i = 0; sigs != NULL && i < VEC_COUNT(sigs); i++) {
        madi_sig_t *sig = VEC_AT_PTR(sigs, i);

        if (sig == NULL || sig->check == NULL)
            continue;

        if (sig->parts != NULL || MADI_OBJ_IS_LIMIT(sig->check) || sig->check == vm->t_true ||
            sig->check == vm->t_false || madi_sig_get_check(sig) != sig->check)
            return false;
    }

    return func->cf.bound == NULL;
}

static inline madi_view_t *get_type(madi_vm_t *vm, val_t v) {
    return MADI_IS_INT(v) ? vm->t_int->o.view : MADI_IS_CHAR(v) ? vm->t_str->o.view : MADI_OBJ(v)->o.view;
}

static inline bool was_picked(madi_vm_t *vm, struct op *o, madi_obj_t *slotv, val_t *args, int argc) {
    if (o->picked.slotv != slotv || o->picked.argc != argc || o->picked.version != vm->lookup_version)
        return false;

    for (int i = 0; i < argc; i++) {
        if (o->picked.types[i] != get_type(vm, args[i]) || (!MADI_IS_DIRECT(args[i]) && is_special(MADI_OBJ(args[i]))))
            return false;
    }

    return true;
}

// Whether a step makes a text from a whole number, if it did so the last time. Then the number needs no object
static inline bool is_int_to_text(madi_vm_t *vm, struct op *o) {
    return o->view == vm->t_int->o.view && o->found_version == vm->lookup_version && o->picked.slotv != NULL &&
           o->picked.version == vm->lookup_version && o->picked.argc == 0 && MADI_OBJ_IS_CFUNC(o->picked.func) &&
           MADI_CFUNC(o->picked.func)->cfunc.r0 == (madi_cfunc_r0_t *)madi_num_to_str;
}

// What a call can do with a map at once, without looking for the function
enum { MAP_NONE, MAP_AT, MAP_AT_DEFAULT, MAP_HAS, MAP_SET };

// Only for methods of a type, since lookup_version doesn't go up when a variable gets another function
static void remember_pick(madi_vm_t *vm, struct op *o, madi_obj_t *slotv, madi_func_t *func, val_t *args, int argc) {
    if (argc > 3 || !is_by_type(vm, MADI_FUNC(slotv)))
        return;

    for (int i = 0; i < argc; i++) {
        if (!MADI_IS_DIRECT(args[i]) && is_special(MADI_OBJ(args[i])))
            return;
    }

    for (int i = 0; i < argc; i++)
        o->picked.types[i] = get_type(vm, args[i]);

    o->picked.slotv = slotv;
    o->picked.func = func;
    o->picked.argc = argc;
    o->picked.version = vm->lookup_version;
}

// Adds to a list without a call, if the steps of push! did nothing else the last time
static inline bool push_at_once(madi_vm_t *vm, madi_lfunc_t *code, struct madi_unit *u, madi_obj_t *recv, val_t *arg) {
    struct op *size = u->ops, *set = u->ops + 2, *self = u->ops + 4;

    if (recv == NULL || recv->o.view != vm->t_list->o.view || recv->o.slots != NULL || !is_changeable(vm, recv) ||
        madi_list_get_hold(recv) != NULL || code->scope->origin != MADI_ORIGIN_BASICS)
        return false;

    if (!size->is_size || size->view != recv->o.view || size->found_version != vm->lookup_version || !self->is_self ||
        self->version != vm->lookup_version || (self->bit & vm->shadows) != 0)
        return false;

    if (set->picked.slotv == NULL || set->picked.version != vm->lookup_version || set->view != recv->o.view ||
        set->found_version != vm->lookup_version || set->picked.argc != 2 || !MADI_OBJ_IS_CFUNC(set->picked.func) ||
        MADI_CFUNC(set->picked.func)->cfunc.v2 != (madi_cfunc_v2_t *)madi_list_set ||
        set->picked.types[1] != get_type(vm, *arg) || (!MADI_IS_DIRECT(*arg) && MADI_OBJ(*arg)->o.slots != NULL))
        return false;

    MADI_OBJ_NOTE_CHANGE(vm, recv);
    vec_ptr_push(MADI_SEQ_RAW_DATA(recv), to_item(recv, *arg));
    return true;
}

// Whether a step would call this function in C with the key, and did so the last time
static inline bool would_call(madi_vm_t *vm, struct op *o, madi_obj_t *recv, val_t *key, madi_cfunc_r1_t *cfunc) {
    if (o->picked.slotv == NULL || !MADI_OBJ_IS_CFUNC(o->picked.func) || MADI_CFUNC(o->picked.func)->cfunc.r1 != cfunc)
        return false;

    madi_obj_t *owner;
    struct madi_slot *slot = find_slot(vm, o, recv, &owner);

    return slot != NULL && was_picked(vm, o, madi_obj_get_value_from_slot(recv, slot), key, 1);
}

// Gives what at does for a map and a default without calling has? and at, which would look for the key twice. Only if
// the steps of at would do nothing else, since types can have their own has? and at, and programs can add cases
static inline bool find_at_once(madi_vm_t *vm, madi_lfunc_t *code, struct madi_unit *u, madi_obj_t *recv, val_t *args) {
    struct op *has = u->ops + 1, *choose = u->ops + 2, *at = u->ops + 4;

    if (recv == NULL || vm->has_calls || code->scope->origin != MADI_ORIGIN_BASICS ||
        choose->version != vm->lookup_version || !madi_obj_has_data_of(recv, vm->t_map) ||
        !would_call(vm, has, recv, &args[0], (madi_cfunc_r1_t *)madi_map_has))
        return false;

    madi_obj_t *key = box(vm, &args[0]);

    // has? says what's wrong with it
    if (!madi_map_is_key(key))
        return false;

    madi_obj_t *found = madi_map_get(MADI_MAP(recv), key);
    madi_lfunc_t *choice = choose->choice[found != NULL].func;

    if (choice == NULL || choice->relay != (found != NULL ? 0 : 1) ||
        (found != NULL && !would_call(vm, at, recv, &args[0], (madi_cfunc_r1_t *)madi_map_at)))
        return false;

    args[0] = found != NULL ? (val_t)found : args[1];
    return true;
}

// A map that has nothing of its own, except for the type that Map.new gives it. So all of them have the same methods
static inline bool is_plain_map(madi_vm_t *vm, madi_obj_t *o) {
    if (o->o.view != vm->t_map->o.view || o == vm->t_map)
        return false;

    madi_slots_t *slots = o->o.slots;

    return slots == NULL ||
           (slots->layout->count == 1 && slots->layout->type_at == 0 && slots->items[0].value.obj == vm->t_map &&
            MADI_SLOT_GET_TYPE(&slots->items[0]) == MADI_SLOT_TYPE_OBJ);
}

// Gives a call a step of its own after it did something with a map. That goes back to being a call for anything else
static void remember_map_use(
    madi_vm_t *vm, struct op *o, uint8_t use, madi_obj_t *slotv, madi_func_t *func, val_t *args, int argc) {
    if (o->is_open || (o->plain != OP_CALL && o->plain != OP_BIN) || o->msg->type != MADI_INSTR_TYPE_APPLY_MSG)
        return;

    if (!was_picked(vm, o, slotv, args, argc))
        remember_pick(vm, o, slotv, func, args, argc);

    if (was_picked(vm, o, slotv, args, argc)) {
        o->map_use = use;
        o->code = OP_MAP;
    }
}

static inline uint8_t get_map_use(madi_cfunc_t *cf, int argc) {
    if (argc == 2 && cf->cfunc.v2 == (madi_cfunc_v2_t *)madi_map_set_checked)
        return MAP_SET;

    if (argc != 1)
        return MAP_NONE;

    return cf->cfunc.r1 == (madi_cfunc_r1_t *)madi_map_at    ? MAP_AT
           : cf->cfunc.r1 == (madi_cfunc_r1_t *)madi_map_has ? MAP_HAS
                                                             : MAP_NONE;
}

// Whether a call does the same as the last time, for another plain map and a key that can't be wrong
static inline bool can_use_map(madi_vm_t *vm, struct op *o, val_t *args) {
    if (o->picked.version != vm->lookup_version || o->picked.slotv == NULL || vm->has_calls ||
        MADI_IS_DIRECT(args[-1]) || !is_plain_map(vm, MADI_OBJ(args[-1])))
        return false;

    // Characters aren't texts in older recordings
    if (MADI_IS_CHAR(args[0]) ? vm->has_loose_chars
                              : !MADI_IS_INT(args[0]) && (MADI_OBJ(args[0])->o.view != vm->t_str->o.view ||
                                                          MADI_OBJ(args[0])->o.slots != NULL))
        return false;

    if (!was_picked(vm, o, o->picked.slotv, args, o->picked.argc))
        return false;

    madi_obj_t *map = MADI_OBJ(args[-1]);

    return o->map_use != MAP_SET || (is_changeable(vm, map) && !map->o.mark.is_copy && MADI_MAP(map)->hold == NULL);
}

static inline val_t use_map(madi_vm_t *vm, struct op *o, val_t *args) {
    madi_map_t *map = MADI_MAP(MADI_OBJ(args[-1]));
    struct madi_map_entry *entry = MADI_IS_INT(args[0]) ? madi_map_find_int(map, MADI_TO_INT(args[0]))
                                                        : madi_map_find_text(map, box(vm, &args[0]));

    switch (o->map_use) {
    case MAP_AT:
        return entry != NULL ? (val_t)entry->value : (val_t)vm->t_nil;

    case MAP_AT_DEFAULT:
        return entry != NULL ? (val_t)entry->value : args[1];

    case MAP_HAS:
        return entry != NULL ? (val_t)vm->t_true : (val_t)vm->t_false;
    }

    // It's no change for the rules if everything is as it was in the end
    if (!vm->has_changed && MADI_OBJ(map)->o.made < vm->noted_since)
        madi_note_map(vm, map);

    if (entry != NULL)
        entry->value = madi_obj_add_ref(MADI_OBJ(map), box(vm, &args[1]));
    else
        madi_map_set(map, box(vm, &args[0]), box(vm, &args[1]));

    return (val_t)map;
}

// Looks further up when the first function with the name doesn't take the arguments, such as the - of numbers when
// there are none, which only Object has
static madi_func_t *
pick_further(madi_vm_t *vm, struct op *o, madi_obj_t *recv, madi_obj_t **slotv, val_t *args, int argc) {
    struct madi_lookup lookup;
    uint32_t hash = madi_obj_hash_code(o->look->v);
    madi_func_t *found = NULL;

    // Those of a type can say more about what's missing
    if (vm->exec_home->is_unsure || MADI_OBJ_IS_SCOPE(recv) || is_name(o->look->v, "_init!") ||
        (MADI_OBJ_IS_DECLARED(recv) && is_name(o->look->v, "new")))
        return NULL;

    madi_lookup_init(&lookup, recv, true, false);

    for (madi_obj_t *at = recv; at != NULL && found == NULL; at = madi_lookup_next(&lookup)) {
        struct madi_slot *slot = at->o.slots != NULL ? madi_slots_get(at->o.slots, o->look->v, hash) : NULL;

        if (slot == NULL || !MADI_SLOT_IS_FOR(slot, MADI_OBJ_IS_ITSELF(recv)))
            continue;

        madi_obj_t *func = madi_obj_get_value_from_slot(recv, slot);

        if (!MADI_OBJ_IS_CALLABLE(func))
            return NULL;

        found = pick(vm, MADI_FUNC(func), args, argc);

        if (vm->exec_home->is_unsure)
            return NULL;

        *slotv = func;
    }

    return found;
}

// Same for a character of a text. Goes on after the sign if the next steps only compare it to one that's in the code
static inline struct op *get_char(madi_vm_t *vm, struct op *o, madi_obj_t *recv, val_t at, val_t *res) {
    madi_obj_t *owner;

    if (recv->o.view != vm->t_str->o.view || recv->o.slots != NULL || vm->has_loose_chars)
        return NULL;

    if (o->view != recv->o.view || o->found_version != vm->lookup_version) {
        find_slot(vm, o, recv, &owner);

        madi_obj_t *func = get_basic(recv, o->look);

        o->is_at = func != NULL && MADI_OBJ_IS_CFUNC(func) && MADI_CFUNC(func)->basic == MADI_BASIC_AT;
    }

    vec_t *text = MADI_SEQ_RAW_DATA(recv);
    intptr_t i = MADI_TO_INT(at);

    if (!o->is_at || i < 0 || i >= text->length)
        return NULL;

    uint32_t c = *(uint8_t *)VEC_AT(text, i);

    // A byte is only a character if none of the others need more than one
    if (c >= 0x80 || text_length(text) != text->length) {
        if (!text_get(text, (int)i, &c))
            return NULL;
    }

    if (o[1].plain == OP_CHAR && o[2].plain == OP_BIN) {
        int order = get_order(vm, &o[2]);

        if (order != 0) {
            uint32_t other = MADI_TO_CHAR(o[1].k);

            *res = get_answer(vm, order, text_cmp_chars(c, other));
            return o + 3;
        }
    }

    *res = MADI_FROM_CHAR(c);
    return o + 1;
}

// Finds the call that return ends from inside of a block that was given to others, such as each. Returns NULL if it's
// not one of these, or if the result doesn't fit
// A return can't leave the value of a field
static bool is_in_field(struct frame *f, struct op *o) {
    if (f->unit->makers != NULL) {
        for (int i = o->ctx; i >= 0; i = f->unit->ctxs[i].parent) {
            if (f->unit->ctxs[i].type == CTX_FIELD)
                return true;
        }
    }

    return false;
}

static struct frame *find_home_frame(madi_vm_t *vm, struct frame *frames, struct frame *f, val_t *v) {
    madi_scope_t *at = f->scope != NULL ? f->scope : f->code->scope;

    // Blocks with a scope of their own have no function here
    while (at != NULL && (at->func == NULL || !MADI_HAS_OPTION(MADI_FUNC(at->func)->cf.opts, MADI_FUNC_IS_ASSIGNED)))
        at = at->parent;

    if (at == NULL || at->is_finished || at->has_started || at->unbound != NULL)
        return NULL;

    for (struct frame *i = f - 1; i >= frames; i--) {
        // Where the call is that this one waits for
        if (is_in_field(i, i->pc))
            return NULL;

        if (i->scope != at)
            continue;

        if (at->result != NULL && (MADI_OBJ_IS_LIMIT(at->result) || !madi_func_is_match(box(vm, v), at->result)))
            return NULL;

        return i;
    }

    return NULL;
}

// If it's what at gives for a list, which goes without a call
static inline bool get_item(madi_vm_t *vm, struct op *o, madi_obj_t *recv, val_t at, val_t *res) {
    madi_obj_t *owner;

    if (!MADI_IS_INT(at) || recv->o.view != vm->t_list->o.view || recv->o.slots != NULL)
        return false;

    if (o->view != recv->o.view || o->found_version != vm->lookup_version) {
        find_slot(vm, o, recv, &owner);

        madi_obj_t *func = get_basic(recv, o->look);

        o->is_at = func != NULL && MADI_OBJ_IS_CFUNC(func) && MADI_CFUNC(func)->basic == MADI_BASIC_AT;
    }

    intptr_t i = MADI_TO_INT(at);

    if (!o->is_at || i < 0 || i > INT32_MAX)
        return false;

    madi_obj_t *v = i < VEC_COUNT(MADI_SEQ_RAW_DATA(recv)) ? VEC_AT_PTR(MADI_SEQ_RAW_DATA(recv), i) : vm->t_nil;

    if (MADI_IS_DIRECT(v)) {
        // Something gets sent to it, which could also ask which object it is
        if (o->is_recv)
            vec_ptr_set(MADI_SEQ_RAW_DATA(recv), (int)i, v = madi_obj_new_from_direct(recv, v));

        *res = (val_t)v;
        return true;
    }

    *res = !o->is_recv ? get_direct(vm, v) : (val_t)v;
    return true;
}

// Goes on to the next item in the loop of each, and writes down what the block gets. Returns false if it's over, or if
// anything isn't what it is for a plain list. Then nothing changed, and the steps of the loop do it. turns is how many
// of those that count are left out, see count_turn
static inline bool next_item(madi_vm_t *vm, struct frame *f, struct op *o, unsigned int turns, val_t *args) {
    struct op *loop = f->unit->ops + o->a, *test = loop + 3, *at = o - 2;
    madi_obj_t *list = f->self;

    if (list == NULL || list->o.view != vm->t_list->o.view || list->o.slots != NULL || (test->bit & vm->shadows) != 0)
        return false;

    if (o->version != vm->lookup_version) {
        struct op *size = loop + 1, *less = loop + 2, *add = o + 3;
        madi_instr_t *apply = test->msg->next;

        // The steps themselves found these out when the first item had its turn
        if (!size->is_size || size->view != list->o.view || size->found_version != vm->lookup_version ||
            less->version != vm->lookup_version || less->kind != MADI_BASIC_LT || !at->is_at ||
            at->view != list->o.view || at->found_version != vm->lookup_version || add->version != vm->lookup_version ||
            add->kind != (MADI_BASIC_ADD | KIND_UPDATE) || test->version != vm->lookup_version ||
            apply->relay.version != vm->lookup_version || apply->relay.funcs[1] == NULL || !test->is_retrying)
            return false;

        o->version = vm->lookup_version;
    }

    struct madi_slot *slot = NULL;
    madi_obj_t *owner;

    if (loop->a < 0) {
        slot = find_variable(f->cur, loop->look, &owner);

        if (slot == NULL || MADI_SLOT_GET_TYPE(slot) != MADI_SLOT_TYPE_OBJ)
            return false;
    }

    val_t i = slot != NULL ? (val_t)slot->value.obj : f->base[loop->a];
    vec_t *items = MADI_SEQ_RAW_DATA(list);

    if (!MADI_IS_INT(i) || MADI_TO_INT(i) < 0 || MADI_TO_INT(i) + 1 >= VEC_COUNT(items) ||
        (vm->exec_home->turns & (TURNS - 1)) + turns >= TURNS)
        return false;

    madi_obj_t *v = VEC_AT_PTR(items, MADI_TO_INT(i) + 1);
    val_t next = MADI_FROM_INT(MADI_TO_INT(i) + 1);

    if (slot == NULL)
        f->base[loop->a] = next;
    else if (!store(vm, owner, slot, &next))
        return false;

    vm->exec_home->turns += turns;

    if (o->b == 2)
        *args++ = next;

    *args = MADI_IS_DIRECT(v) ? (val_t)v : get_direct(vm, v);
    return true;
}

// Same when the block is at its end, and starts again if it can
static inline bool is_block_next(madi_vm_t *vm, struct frame *f) {
    struct frame *loop = f - 1;
    struct op *call = loop->pc;
    madi_obj_t *owner;

    if (call[1].code != OP_NEXT || f->func != MADI_OBJ(f->code) || f->code->any != 1 || f->code->cf.rest != NULL)
        return false;

    // Variables in a scope can be changed from elsewhere
    if (call->b < 0) {
        struct madi_slot *slot = find_variable(loop->cur, call->look, &owner);

        if (slot == NULL || slot->value.obj != f->func)
            return false;
    }

    return next_item(vm, loop, call + 1, 2, f->base);
}

static bool can_set(madi_obj_t *o, madi_obj_t *name, madi_obj_t *v) {
    if (madi_obj_is_frozen(o) || madi_obj_is_out_of_reach(o) || MADI_OBJ_IS_DECLARED(o))
        return false;

    struct madi_slot *slot = madi_obj_get_slot(o, name);

    if (slot == NULL)
        return !MADI_OBJ_IS_INSTANCE(o);

    return !MADI_OBJ_IS_LIMIT(slot->check) && madi_check_fits(v, slot->check);
}

// Gives a new object all of its fields at once, if the last one that the function ran for had the same names before
static inline bool add_fields(madi_vm_t *vm, madi_lfunc_t *code, madi_obj_t *recv, val_t *args) {
    madi_slots_t *slots = recv->o.slots;

    if (slots == NULL || code->fields_before != slots->layout || slots->capacity < code->fields_after->count ||
        slots->is_frozen || slots->is_watched || slots->refc > 1 || recv->o.mark.is_frozen || recv->o.mark.is_watched ||
        madi_obj_is_out_of_reach(recv) || MADI_OBJ_IS_RECORD(recv) || MADI_OBJ_IS_SCOPE(recv))
        return false;

    MADI_OBJ_NOTE_CHANGE(vm, recv);

    vec_t *sigs = code->cf.sigs;
    struct madi_slot *slot = slots->items + slots->layout->count;

    for (int i = 0; i < VEC_COUNT(sigs); i++) {
        if (!((madi_sig_t *)VEC_AT_PTR(sigs, i))->is_self)
            continue;

        *slot++ = (struct madi_slot){.check = vm->t_obj, .value.obj = to_slot(recv, args[i])};
    }

    slots->layout = code->fields_after;
    return true;
}

// For arguments like .x. Returns false without having changed anything if there's more to them
static bool set_fields(madi_vm_t *vm, madi_lfunc_t *code, madi_obj_t *recv, val_t *args) {
    vec_t *sigs = code->cf.sigs;

    if (sigs == NULL)
        return true;

    if (add_fields(vm, code, recv, args))
        return true;

    madi_layout_t *before = recv->o.slots != NULL ? recv->o.slots->layout : NULL;
    bool is_simple = true;
    int added = 0;

    for (int i = 0; i < VEC_COUNT(sigs); i++) {
        madi_sig_t *sig = VEC_AT_PTR(sigs, i);

        if (sig == NULL || sig->parts != NULL ||
            (sig->is_self && !can_set(recv, MADI_OBJ(sig->name), box(vm, &args[i]))))
            return false;
    }

    for (int i = 0; i < VEC_COUNT(sigs); i++) {
        madi_sig_t *sig = VEC_AT_PTR(sigs, i);

        if (sig->is_self)
            madi_obj_set_slot(recv, MADI_OBJ(sig->name), madi_sig_get_check(sig), MADI_OBJ(args[i]));

        if (sig->is_self) {
            uint32_t first = vec_str_get(MADI_SEQ_DATA(sig->name), 0);

            added++;
            is_simple =
                is_simple && first != '_' && (first < 'A' || first > 'Z') && madi_sig_get_check(sig) == vm->t_obj;
        }
    }

    // If all of them were new, the next object can get them at once
    if (is_simple && added > 0 && before != NULL && !before->is_own && !recv->o.slots->layout->is_own &&
        recv->o.slots->layout->count == before->count + added && !MADI_OBJ_IS_SCOPE(recv) &&
        !MADI_OBJ_IS_RECORD(recv)) {
        code->fields_before = before;
        code->fields_after = recv->o.slots->layout;
    }

    return true;
}
