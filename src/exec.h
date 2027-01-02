// Runs code as compact steps, which is what makes programs fast. Part of vm.c, since it uses most of what's in there.
//
// The loop in run goes through the instructions one by one, and makes a scope for every call and every list of
// arguments. That can do everything, such as stopping anywhere, but it's slow. Once a statement or function ran a few
// times, make_unit turns it into steps (struct op), and exec runs those. Its values are on one stack, and variables
// that nothing else can see are there too instead of in a scope.
//
// Steps only do what's common and simple. For anything else, leave_exec makes the scopes that there would be by now,
// and run goes on from there. That also happens when C code called by a step raises an error or runs other code. So
// steps never have to be complete, but whatever they do has to be the same as what run does, and they have to find out
// whether they can do something before they change anything.
//
// MADI_RUNS says how often a statement runs before it's turned into steps. The tests of the asan build use 0
//
// - steps.h turns code into steps
// - quick.h has what single steps do
// - signs.h has the steps for signs between whole numbers
// - leave.h hands over to run
// - This one has the loop that goes through the steps
#include "steps.h"

#include "leave.h"

#include "quick.h"

// Same as madi_scope_enter, for one without a scope
static inline void
enter_frame(madi_vm_t *vm, struct frame *from, struct frame *to, madi_scope_t *home, madi_func_t *func) {
    to->made = vm->moment;
    to->origin = home->origin;

    if (!MADI_HAS_OPTION(func->cf.opts, MADI_FUNC_IS_ASSIGNED | MADI_FUNC_KEEPS_PROMISE)) {
        to->limit = home->limit;
        to->promise = home->promise;
        to->reason = home->reason;
        return;
    }

    to->limit = to->origin == MADI_ORIGIN_LIBRARY ? 0 : from->limit;
    to->promise = from->promise;
    to->reason = from->reason;

    if (MADI_HAS_OPTION(func->cf.opts, MADI_FUNC_IS_READ_ONLY)) {
        to->promise = to->made = ++vm->moment;
        to->reason = MADI_FUNC_GET_REASON(func);

        if (to->origin != MADI_ORIGIN_LIBRARY)
            to->limit = to->promise;
    }

    if (to->origin != MADI_ORIGIN_PROGRAM)
        return;

    if (MADI_HAS_OPTION(func->cf.opts, MADI_FUNC_IS_ASKING) &&
        !MADI_HAS_OPTION(func->cf.opts, MADI_FUNC_IS_READ_ONLY)) {
        to->promise = to->made = ++vm->moment;
        to->reason = MADI_REASON_NAME;
    }

    to->limit = to->promise;

    // Also when whoever loaded the file calls it
    if (to->limit == 0 && home->world != NULL && home->world->is_file) {
        to->limit = 1;
    }
}

// What every call from this step needs
static inline void
start_frame(struct frame *from, struct op *o, madi_lfunc_t *code, madi_obj_t *recv, int argc, val_t *args) {
    struct frame *to = from + 1;

    to->unit = code->first->unit;
    to->ret = args - (o->msg->type == MADI_INSTR_TYPE_APPLY_MSG);
    to->base = args;
    to->code = code;
    to->msg = o->msg;
    to->recv = recv;
    to->argc = argc;
    to->near = from->near;
}

// For a block that a method of a type was made with, see madi_scope_find_self
static inline bool has_open_self(madi_vm_t *vm, madi_obj_t *func) {
    return MADI_OBJ_IS_LFUNC(func) && MADI_LFUNC(func)->scope != NULL &&
           madi_self_is_open(vm, MADI_LFUNC(func)->scope->self);
}

// Same as madi_scope_find_self, but only looks at who calls it. Returns false if that isn't enough
static inline bool find_self(madi_vm_t *vm, struct frame *from, madi_obj_t *self, madi_obj_t **result) {
    *result = self;

    if (self == NULL)
        return !madi_self_is_open(vm, from->self);

    if (!madi_self_is_open(vm, self))
        return true;

    *result = from->self;
    return from->self != NULL && MADI_OBJ_IS_TYPE(from->self, MADI_OPEN(self)->type);
}

// Counts towards what "object limit" says. Returns false once that's over, and then run raises the error
static bool spend(madi_vm_t *vm, size_t amount) {
    if (vm->object_limit > amount && !(vm->inbox != NULL && madi_isolate_has_to_stop(vm))) {
        vm->object_limit -= amount;
        return true;
    }

    if (vm->object_limit <= amount)
        vm->object_limit = 1;

    if (vm->gc->new_values <= vm->gc->max_new_values)
        vm->gc->new_values = vm->gc->max_new_values + 1;

    return false;
}

// Every loop and call has one of these, where run can go on, since some never end and don't make any objects either.
// Returns whether that was too many. It goes on from the last time, since some loops leave and come back
static inline bool count_turn(madi_vm_t *vm) {
    return (++vm->exec_home->turns & (TURNS - 1)) == 0 && vm->object_limit != 0 && !spend(vm, TURNS * TURN_COST);
}

static void reset_turns(madi_vm_t *vm) {
    vm->exec_home->turns = 0;
}

// So that a test before if, while or ? can go right to the block the next time
static inline void remember_jump(
    madi_vm_t *vm, struct op *o, struct ctx *block, bool is_true, int at, madi_lfunc_t *relay, madi_obj_t *slotv) {
    // A scope can have its own if, and other functions are looked up every time
    if (block->has_scope || (o->code == OP_RELAY && !(o->bit & ~vm->shadows)))
        return;

    if (o->jump_version != vm->lookup_version)
        o->jumps[!is_true].to = 0;

    o->jump_version = vm->lookup_version;
    o->jump_slotv = slotv;
    o->jumps[is_true] = (struct jump){.to = o->target[at],
                                      .first_reg = block->first_reg,
                                      .last_reg = block->last_reg,
                                      .is_retrying = relay->is_retrying,
                                      .func = MADI_OBJ(relay)};
}

static madi_scope_t *exec(madi_vm_t *vm, madi_scope_t *entry, struct madi_unit *unit, int start) {
    struct madi_exec_home *home = vm->exec_home;

    if (home->stack == NULL) {
        home->stack = resize(NULL, sizeof(val_t) * EXEC_STACK);
        home->frames = resize(NULL, sizeof(struct frame) * EXEC_FRAMES);
    }

    struct madi_exec x = {.vm = vm, .frames = home->frames, .stack = home->stack, .entry = entry};
    struct frame *f = x.frames, *frames_end = f + EXEC_FRAMES - 2;
    val_t *sp = x.stack + unit->reg_count, *stack_end = x.stack + EXEC_STACK;
    struct op *o = unit->ops + start;
    madi_gc_t *gc = vm->gc;
    madi_scope_t *args_scope = home->args;
    madi_obj_t *recv, *slotv, *owner;
    madi_func_t *func;
    struct madi_slot *slot;
    val_t v, *regs;
    madi_lfunc_t *relay;
    bool is_true;
    int argc, at;

    *f = (struct frame){.unit = unit,
                        .base = x.stack,
                        .ret = x.stack,
                        .scope = entry,
                        .cur = entry,
                        .near = entry,
                        .self = entry->self,
                        .pc = o,
                        .limit = entry->limit,
                        .promise = entry->promise,
                        .made = entry->o.made,
                        .origin = entry->origin,
                        .reason = entry->reason};
    vm->exec_limit = f->limit;
    x.f = f;
    x.sp = sp;
    regs = f->base;
    vm->exec = &x;

    // Those of blocks. Something can look at them before the block starts
    for (int i = 0; i < unit->reg_count; i++)
        regs[i] = 0;

#define LEAVE(st) return leave_with(&x, f, o, sp, (st))
#define NEXT \
    { \
        o++; \
        continue; \
    }
// If what the name stands for is what it was the last time
#define KNOWN(o) ((o)->version == vm->lookup_version && (o)->bit & ~vm->shadows)
#define SYNC(st) (f->pc = o, x.f = f, x.sp = sp, x.state = (st))
#define COLLECT \
    if (gc->new_values > gc->max_new_values) { \
        SYNC(STATE_BEFORE); \
        vm->current_scope = f->near; \
        if (gc->is_running) \
            madi_gc_collect(gc); \
        size_t made = madi_gc_take_made(gc); \
        vm->objects_made += (int64_t)made; \
        if (vm->object_limit != 0 && !spend(vm, made)) \
            home->turns = UINT_MAX; \
        gc->new_values = 0; \
    }

    for (;;) {
        int step = o->code;

    again:
        switch (step) {
#include "signs.h"

        // What a sign does may have changed
        lengthen:
            o->code = o->plain;

        // Its own step can't do it this time
        plain:
            step = o->plain;
            goto again;

        case OP_LEAVE:
            LEAVE(STATE_BEFORE);

        case OP_SEE:
            madi_watch_see(vm, o->msg);
            o++;
            continue;

        case OP_SEND_SLOW:
            LEAVE(STATE_SENDING);

        case OP_NEXT:
            if (next_item(vm, f, o, 1, &sp[-1])) {
                sp += o->b - 1;
                o--;
                continue;
            }

            // Falls through
        case OP_POP:
            sp--;
            NEXT;

        case OP_COPY:
            regs[o->a] = regs[o->b];
            NEXT;

        case OP_INT:
            *sp++ = o->k;
            NEXT;

        case OP_CHAR:
            if (o[1].plain == OP_BIN && !MADI_IS_INT(sp[-1]) && do_order(vm, &o[1], sp[-1], o->k, &v)) {
                sp[-1] = v;
                o += 2;
                continue;
            }

            *sp++ = o->k;
            NEXT;

        case OP_CLONE:
            // Math doesn't need its own copy of the number
            if (o[1].plain == OP_BIN && o[1].version == vm->lookup_version && o[1].has_doubles &&
                is_double(vm, (val_t)o->msg->v) && do_doubles(vm, o[1].kind, sp[-1], (val_t)o->msg->v, &v)) {
                sp[-1] = v;
                o += 2;
                COLLECT;
                continue;
            }

            // Nothing can see the copy of what's only compared
            if (o[1].plain == OP_BIN && !MADI_IS_DIRECT(sp[-1]) && do_order(vm, &o[1], sp[-1], (val_t)o->msg->v, &v)) {
                sp[-1] = v;
                o += 2;
                continue;
            }

            *sp++ = (val_t)madi_str_get_literal(vm, o->msg->v);
            NEXT;

        case OP_FUNC: {
            madi_lfunc_t *code;

            // Its types can be calls such as List(Integer), and with defaults there's more than one
            if (MADI_LFUNC(o->msg->v)->cases != NULL)
                LEAVE(STATE_BEFORE);

            if (!MADI_HAS_OPTION(MADI_FUNC(o->msg->v)->cf.opts, MADI_FUNC_IS_READY) &&
                (MADI_FUNC(o->msg->v)->cf.sig_def != NULL || MADI_FUNC(o->msg->v)->cf.result_def != NULL))
                LEAVE(STATE_BEFORE);

            SYNC(STATE_BEFORE);
            vm->current_scope = f->cur;
            code = madi_lfunc_new_from_code(MADI_LFUNC(o->msg->v));

            if (x.left != NULL) {
                home->args = args_scope;
                return x.left;
            }

            code->scope = MADI_SCOPE(madi_obj_add_ref(MADI_OBJ(code), MADI_OBJ(f->cur)));

            // That one can be of a block, which needs those around it for as long
            for (madi_scope_t *s = f->cur; s->func == NULL && s != f->scope && s->parent != NULL; s = s->parent)
                madi_obj_add_ref(MADI_OBJ(s), MADI_OBJ(s->parent));

            if (!MADI_HAS_OPTION(MADI_FUNC(o->msg->v)->cf.opts, MADI_FUNC_IS_CHECKED)) {
                madi_record_check_func(code);
                MADI_SET_OPTION(MADI_FUNC(o->msg->v)->cf.opts, MADI_FUNC_IS_CHECKED);

                if (x.left != NULL) {
                    home->args = args_scope;
                    return x.left;
                }
            }

            *sp++ = (val_t)code;
            NEXT;
        }

        case OP_REG_INT_BIN:
            v = regs[o->a];

            if (MADI_IS_INT(v) && o[2].version == vm->lookup_version && do_ints(vm, o[2].kind, v, o[2].k, sp)) {
                shorten(vm, o, REG_INT, 2);
                sp++;
                o += 3;
                continue;
            }

            goto reg;

        case OP_INT_BIN:
            v = sp[-1];

            if (MADI_IS_INT(v) && o[1].version == vm->lookup_version && do_ints(vm, o[1].kind, v, o[1].k, &sp[-1])) {
                shorten(vm, o, TOP_INT, 1);
                o += 2;
                continue;
            }

            *sp++ = o->k;
            NEXT;

        case OP_REG_FIELD:
            v = regs[o->a];

            if (v != 0 && !MADI_IS_DIRECT(v) && read_field(vm, &o[1], MADI_OBJ(v), sp)) {
                sp++;
                o += 2;
                continue;
            }

            goto reg;

        case OP_REG_INT_UPD:
            v = regs[o->a];

            if (MADI_IS_INT(v) && o[2].version == vm->lookup_version && o[2].kind & KIND_UPDATE &&
                do_ints(vm, o[2].kind & ~KIND_UPDATE, v, o[1].k, &v)) {
                regs[o->a] = v;

                if (o[3].code == OP_POP) {
                    o += 4;
                    continue;
                }

                *sp++ = v;
                o += 3;
                continue;
            }

            goto reg;

        case OP_REG_BIN:
            v = regs[o->a];

            if (MADI_IS_INT(v) && MADI_IS_INT(sp[-1]) && o[1].version == vm->lookup_version &&
                do_ints(vm, o[1].kind, sp[-1], v, &sp[-1])) {
                // Most of the time the other one was read right before
                if (o > f->unit->ops && o[-1].code == OP_REG && !o[-1].is_open)
                    shorten(vm, o - 1, REG_REG, 2);

                shorten(vm, o, TOP_REG, 1);
                o += 2;
                continue;
            }

            // Falls through
        case OP_REG:
        reg:
            v = regs[o->a];

            for (int r = o->a; v == 0;) {
                r = find_reg(f->unit, o->ctx, o->msg->v, r);

                if (r < 0)
                    break;

                v = regs[r];
            }

            if (v != 0) {
                // Its name alone has to say what it's for, see MADI_SLOT_OPTION_ARGUMENT
                if (o->is_argument && !MADI_IS_DIRECT(v) && MADI_OBJ_IS_FUNC(MADI_OBJ(v)))
                    LEAVE(STATE_BEFORE);

                if (o->is_recv && MADI_IS_DIRECT(v) && regs[o->a] == v)
                    v = (val_t)box(vm, &regs[o->a]);

                *sp++ = v;
                NEXT;
            }

            goto name;

        case OP_NAMES_BIN: {
            struct madi_slot *left = find_near(o, o->look, f->cur), *right = find_near(&o[1], o[1].look, f->cur);

            if (left == NULL || right == NULL || o[2].version != vm->lookup_version)
                goto name;

            val_t a = (val_t)left->value.obj, b = (val_t)right->value.obj;

            if (MADI_IS_INT(a)) {
                if (!MADI_IS_INT(b) || !do_ints(vm, o[2].kind, a, b, sp))
                    goto name;

                shorten(vm, o, NAME_NAME, 2);
                sp++;
                o += 3;
                continue;
            }

            if (!MADI_IS_INT(b) || MADI_IS_CHAR(a))
                goto name;

            struct op *next = get_char(vm, &o[2], MADI_OBJ(a), b, sp);

            if (next == NULL) {
                if (!get_item(vm, &o[2], MADI_OBJ(a), b, sp))
                    goto name;

                next = o + 3;
            }

            sp++;
            o = next;
            continue;
        }

        case OP_NAME_INT_BIN:
            slot = find_near(o, o->look, f->cur);

            if (slot != NULL && MADI_IS_INT(slot->value.obj) && o[2].version == vm->lookup_version &&
                do_ints(vm, o[2].kind, (val_t)slot->value.obj, o[1].k, sp)) {
                shorten(vm, o, NAME_INT, 2);
                sp++;
                o += 3;
                continue;
            }

            goto name;

        case OP_NAME_INT_UPD:
            slot = find_near(o, o->look, f->cur);

            if (slot != NULL && MADI_IS_INT(slot->value.obj) && o[2].version == vm->lookup_version &&
                o[2].kind & KIND_UPDATE && do_ints(vm, o[2].kind & ~KIND_UPDATE, (val_t)slot->value.obj, o[1].k, &v) &&
                (slot = find_near(&o[2], o[2].name, f->cur)) != NULL && store(vm, MADI_OBJ(f->cur), slot, &v)) {
                if (o[3].code == OP_POP) {
                    o += 4;
                    continue;
                }

                *sp++ = v;
                o += 3;
                continue;
            }

            goto name;

        case OP_NAME_BIN:
            slot = find_near(o, o->look, f->cur);

            if (slot != NULL && MADI_IS_DIRECT(slot->value.obj) && o[1].version == vm->lookup_version) {
                v = (val_t)slot->value.obj;

                if (MADI_IS_INT(v) ? MADI_IS_INT(sp[-1]) && do_ints(vm, o[1].kind, sp[-1], v, &sp[-1])
                                   : MADI_IS_CHAR(sp[-1]) && do_order(vm, &o[1], sp[-1], v, &sp[-1])) {
                    if (MADI_IS_INT(v))
                        shorten(vm, o, TOP_NAME, 1);

                    o += 2;
                    continue;
                }
            }

            // Falls through
        case OP_NAME:
        name:
            slot = find_near(o, o->look, f->cur);
            owner = MADI_OBJ(f->cur);

            if (slot != NULL) {
                if (MADI_IS_DIRECT(slot->value.obj) && !o->is_recv) {
                    *sp++ = (val_t)slot->value.obj;
                    NEXT;
                }

                goto found;
            }

            if (o->is_self && KNOWN(o)) {
                *sp++ = (val_t)madi_self_show(vm, f->self);
                NEXT;
            }

            slot = find_far(o, o->look, f->cur, &owner);

            if (slot == NULL)
                LEAVE(STATE_BEFORE);

        found:
            if (MADI_SLOT_GET_TYPE(slot) == MADI_SLOT_TYPE_EMPTY)
                LEAVE(STATE_BEFORE);

            v = read_slot(vm, owner, slot, o->is_recv);

            if (MADI_HAS_OPTION(o->msg->opts, MADI_INSTR_IS_GET) && !MADI_IS_DIRECT(v) &&
                has_open_self(vm, MADI_OBJ(v)))
                LEAVE(STATE_BEFORE);

            if (MADI_IS_DIRECT(v) || !MADI_OBJ_IS_CALLABLE(MADI_OBJ(v)) ||
                MADI_HAS_OPTION(o->msg->opts, MADI_INSTR_IS_GET) ||
                !MADI_SLOT_HAS_OPTION(slot, MADI_SLOT_OPTION_AUTOSEND | MADI_SLOT_OPTION_ARGUMENT)) {
                *sp++ = v;
                NEXT;
            }

            if (MADI_SLOT_HAS_OPTION(slot, MADI_SLOT_OPTION_ARGUMENT))
                LEAVE(STATE_BEFORE);

            slotv = MADI_OBJ(v);

            if (o->is_open)
                LEAVE(STATE_BEFORE);

            if (madi_scope_is_self(slotv)) {
                o->is_self = true;
                o->version = vm->lookup_version;
                *sp++ = (val_t)madi_self_show(vm, f->self);
                NEXT;
            }

            recv = NULL;
            argc = 0;
            goto call;

        case OP_FIELD:
            recv = f->self != NULL ? f->self : vm->t_nil;

            if (read_field(vm, o, recv, sp)) {
                sp++;
                NEXT;
            }

            if (o->is_size && o->view == recv->o.view && o->found_version == vm->lookup_version &&
                recv->o.slots == NULL) {

                *sp++ = MADI_FROM_INT(madi_seq_size(MADI_SEQ_RAW_DATA(recv)));
                NEXT;
            }

            slot = find_slot(vm, o, recv, &owner);

            if (slot == NULL || (o->is_open && owner != recv))
                LEAVE(STATE_BEFORE);

            if (MADI_SLOT_GET_TYPE(slot) == MADI_SLOT_TYPE_EMPTY)
                LEAVE(STATE_BEFORE);

            v = read_slot(vm, recv, slot, o->is_recv);

            if (MADI_IS_DIRECT(v) || !MADI_OBJ_IS_CALLABLE(MADI_OBJ(v)) ||
                !MADI_SLOT_HAS_OPTION(slot, MADI_SLOT_OPTION_AUTOSEND)) {
                *sp++ = v;
                NEXT;
            }

            slotv = MADI_OBJ(v);

            if (o->is_open)
                LEAVE(STATE_BEFORE);

            if (is_size(vm, recv, slot)) {
                o->is_size = recv->o.slots == NULL;
                *sp++ = MADI_FROM_INT(madi_seq_size(MADI_SEQ_RAW_DATA(recv)));
                NEXT;
            }

            argc = 0;
            goto call;

        case OP_SEND0:
            if (MADI_IS_INT(sp[-1]) && is_int_to_text(vm, o)) {
                sp[-1] = (val_t)madi_str_new_from_num(vm, num_from_int(MADI_TO_INT(sp[-1])));
                COLLECT;
                NEXT;
            }

            recv = box(vm, &sp[-1]);

            if (read_field(vm, o, recv, &sp[-1]))
                NEXT;

            if (o->is_size && o->view == recv->o.view && o->found_version == vm->lookup_version &&
                recv->o.slots == NULL) {
                sp[-1] = MADI_FROM_INT(madi_seq_size(MADI_SEQ_RAW_DATA(recv)));
                NEXT;
            }

            slot = find_slot(vm, o, recv, &owner);

            if (slot == NULL)
                LEAVE(STATE_BEFORE);

            if (MADI_SLOT_GET_TYPE(slot) == MADI_SLOT_TYPE_EMPTY)
                LEAVE(STATE_BEFORE);

            v = read_slot(vm, recv, slot, o->is_recv);

            if (MADI_IS_DIRECT(v) || !MADI_OBJ_IS_CALLABLE(MADI_OBJ(v)) ||
                !MADI_SLOT_HAS_OPTION(slot, MADI_SLOT_OPTION_AUTOSEND)) {
                sp[-1] = v;
                NEXT;
            }

            slotv = MADI_OBJ(v);

            if (is_size(vm, recv, slot)) {
                o->is_size = recv->o.slots == NULL;
                sp[-1] = MADI_FROM_INT(madi_seq_size(MADI_SEQ_RAW_DATA(recv)));
                NEXT;
            }

            argc = 0;
            goto call;

        case OP_SPLAT:
            recv = box(vm, &sp[-1]);
            slot = find_slot(vm, o, recv, &owner);
            slotv = slot != NULL ? madi_obj_get_value_from_slot(recv, slot) : NULL;

            if (slotv == NULL || !MADI_OBJ_IS_CFUNC(slotv) ||
                MADI_CFUNC(slotv)->cfunc.madi != (madi_cfunc_madi_t *)madi_list_flatten ||
                MADI_FUNC(slotv)->cf.bound != NULL || !madi_obj_has_data_of(recv, vm->t_list) ||
                VEC_COUNT(MADI_SEQ_RAW_DATA(recv)) > 1000)
                LEAVE(STATE_BEFORE);

            sp--;

            if (VEC_IS_INIT(MADI_SEQ_RAW_DATA(recv)))
                VEC_EACH_PTR(MADI_SEQ_RAW_DATA(recv), i, item, *sp++ = (val_t)item);

            NEXT;

        case OP_LIST: {
            val_t *from = f->base + f->unit->reg_count + o->a;
            madi_list_t *list = madi_list_new(vm);

            for (val_t *i = from; i < sp; i++)
                vec_ptr_push(MADI_SEQ_RAW_DATA(list), to_item(MADI_OBJ(list), *i));

            sp = from;
            *sp++ = (val_t)list;
            NEXT;
        }

        case OP_PUSH:
            if (o->push != NULL && !MADI_IS_DIRECT(sp[-2]) && o->view == MADI_OBJ(sp[-2])->o.view &&
                o->found_version == vm->lookup_version && o->slot->value.obj == MADI_OBJ(o->push) &&
                push_at_once(vm, o->push, o->push->first->unit, MADI_OBJ(sp[-2]), &sp[-1])) {
                sp--;
                COLLECT;
                NEXT;
            }

            // Falls through
        case OP_BIN:
            if (o->version != vm->lookup_version)
                read_kind(vm, o);

            if (MADI_IS_INT(sp[-1]) && MADI_IS_INT(sp[-2]) && do_ints(vm, o->kind, sp[-2], sp[-1], &sp[-2])) {
                if (o->plain == OP_BIN)
                    shorten(vm, o, TOP_TOP, 0);

                sp--;
                NEXT;
            }

            // Such as what a map has
            if (MADI_IS_INT(sp[-1]) && !MADI_IS_DIRECT(sp[-2]) && is_int(vm, MADI_OBJ(sp[-2])) &&
                do_ints(vm, o->kind, unbox(vm, sp[-2]), sp[-1], &v)) {
                sp--;
                sp[-1] = v;
                NEXT;
            }

            // Everything about a record is a call
            if (!MADI_IS_DIRECT(sp[-2]) && MADI_OBJ_IS_RECORD(MADI_OBJ(sp[-2])))
                goto send;

            if (o->has_doubles && do_doubles(vm, o->kind, sp[-2], sp[-1], &v)) {
                sp--;
                sp[-1] = v;
                NEXT;
            }

            if (!MADI_IS_DIRECT(sp[-2]) && MADI_OBJ(sp[-2])->o.view == vm->t_list->o.view &&
                get_item(vm, o, MADI_OBJ(sp[-2]), sp[-1], &v)) {
                sp--;
                sp[-1] = v;
                NEXT;
            }

            if (!MADI_IS_INT(sp[-2])) {
                struct op *next = NULL;

                if (!MADI_IS_INT(sp[-1]))
                    next = do_order(vm, o, sp[-2], sp[-1], &v) ? o + 1 : NULL;
                else if (!MADI_IS_CHAR(sp[-2]))
                    next = get_char(vm, o, MADI_OBJ(sp[-2]), sp[-1], &v);

                if (next != NULL) {
                    sp--;
                    sp[-1] = v;
                    o = next;
                    COLLECT;
                    continue;
                }
            }

            // Such as push!, if it was one the last time
            if (o->is_method && !MADI_IS_DIRECT(sp[-2]) && o->view == MADI_OBJ(sp[-2])->o.view &&
                MADI_OBJ(sp[-2])->o.slots == NULL && o->found_version == vm->lookup_version) {
                // What follows calls it

            } else if ((o->kind != MADI_BASIC_NONE && do_unboxed(vm, o, o->kind, sp[-2], sp[-1], &v)) ||
                       do_plain(vm, o, &sp[-2], &sp[-1], false, &v)) {
                sp--;
                sp[-1] = v;
                NEXT;
            }

            // Falls through
        case OP_CALL:
        send:
            argc = o->is_open ? (int)(sp - (f->base + f->unit->reg_count + f->unit->ctxs[o->args].height)) : o->a;
            recv = box(vm, &sp[-argc - 1]);
            slot = find_slot(vm, o, recv, &owner);
            goto call_slot;

        case OP_MAP: {
            val_t *args = sp - o->picked.argc;

            if (!can_use_map(vm, o, args))
                goto lengthen;

            if (count_turn(vm))
                LEAVE(o->args >= 0 ? STATE_SENDING : STATE_BEFORE);

            args[-1] = use_map(vm, o, args);
            sp = args;
            COLLECT;
            NEXT;
        }

        case OP_CALL_SELF:
            argc = o->is_open ? (int)(sp - (f->base + f->unit->reg_count + f->unit->ctxs[o->args].height)) : o->a;
            recv = f->self != NULL ? f->self : vm->t_nil;

            if (argc == 1 && MADI_IS_INT(sp[-1]) && get_item(vm, o, recv, sp[-1], &sp[-1]))
                NEXT;

            if (argc == 1 && MADI_IS_INT(sp[-1])) {
                struct op *next = get_char(vm, o, recv, sp[-1], &v);

                if (next != NULL) {
                    sp[-1] = v;
                    o = next;
                    continue;
                }
            }

            slot = find_slot(vm, o, recv, &owner);
            goto call_slot;

        case OP_RECORD:
            slot = find_near(o, o->look, f->cur);
            owner = MADI_OBJ(f->cur);

            if (slot == NULL)
                slot = find_far(o, o->look, f->cur, &owner);

            if (slot == NULL || vm->has_calls)
                LEAVE(STATE_BEFORE);

            slotv = madi_obj_get_value_from_slot(owner, slot);

            if (madi_scope_is_self(slotv))
                slotv = f->self != NULL ? f->self : vm->t_nil;

            if ((o->maker->type != slotv || o->maker->version != vm->lookup_version) &&
                !madi_maker_update(o->maker,
                                   slotv,
                                   MADI_LFUNC(MADI_INSTR(o->msg->next->v)->v),
                                   f->origin == MADI_ORIGIN_PROGRAM,
                                   f->self))
                LEAVE(STATE_BEFORE);

            *sp++ = (val_t)slotv;
            NEXT;

        case OP_GIVE: {
            struct madi_maker *maker = f->unit->ops[o->b].maker;

            // Something in the value can have changed it
            if (maker->type != MADI_OBJ(sp[-o->a - 2]) || maker->version != vm->lookup_version || vm->has_calls)
                LEAVE(STATE_SENDING);

            madi_obj_t *check = maker->slots->items[o->a].check;

            if (check != vm->t_obj && !is_quick_match(vm, sp[-1], check) && !madi_check_fits(box(vm, &sp[-1]), check))
                LEAVE(STATE_SENDING);

            NEXT;
        }

        case OP_MAKE: {
            struct madi_maker *maker = f->unit->ops[o->b].maker;
            madi_obj_t *record = madi_maker_make(maker);

            sp -= o->a;

            for (int i = 0; i < o->a; i++)
                record->o.slots->items[i].value.obj = to_slot(record, sp[i]);

            madi_maker_finish(maker, record);
            sp[-1] = (val_t)record;
            COLLECT;
            NEXT;
        }

        case OP_CALL_NAME:
            argc = o->is_open ? (int)(sp - (f->base + f->unit->reg_count + f->unit->ctxs[o->args].height)) : o->a;
            recv = NULL;

            if (o->b >= 0) {
                int r = o->b;

                while (r >= 0 && regs[r] == 0)
                    r = find_reg(f->unit, o->ctx, o->msg->v, r);

                if (r >= 0) {
                    slotv = box(vm, &regs[r]);

                    if (!MADI_OBJ_IS_CALLABLE(slotv))
                        LEAVE(STATE_SENDING);

                    goto call;
                }
            }

            slot = find_near(o, o->look, f->cur);
            owner = MADI_OBJ(f->cur);

            if (slot == NULL)
                slot = find_far(o, o->look, f->cur, &owner);

            goto call_slot;

        call_slot:
            if (slot == NULL)
                LEAVE(STATE_SENDING);

            slotv = madi_obj_get_value_from_slot(recv != NULL ? recv : owner, slot);

            if (!MADI_OBJ_IS_CALLABLE(slotv))
                LEAVE(STATE_SENDING);

        // The arguments are on the stack, and before them what it's for. That's NULL for a name alone
        call: {
            enum state slow = o->args >= 0 ? STATE_SENDING : STATE_BEFORE;
            val_t *args = sp - argc;

            if (count_turn(vm))
                LEAVE(slow);

            // Most calls are to one that did nothing unusual the last time
            if (is_simple_call(vm, slotv, recv, args, argc) &&
                (recv != NULL || MADI_LFUNC(slotv)->scope->self != NULL || !madi_self_is_open(vm, f->self))) {
                madi_lfunc_t *code = MADI_LFUNC(slotv);
                struct madi_unit *u = code->first->unit;

                if (f == frames_end || args + u->reg_count + u->max + argc + 1100 > stack_end)
                    LEAVE(slow);

                f->pc = o;

                struct frame *g = f + 1;

                start_frame(f, o, code, recv, argc, args);
                g->func = slotv;
                g->self = recv != NULL ? recv : code->scope->self;
                g->scope = NULL;
                g->cur = code->scope;
                enter_frame(vm, f, g, code->scope, MADI_FUNC(code));

                for (int i = argc; i < u->reg_count; i++)
                    args[i] = 0;

                sp = args + u->reg_count;
                f = g;
                vm->exec_limit = f->limit;
                regs = f->base;
                o = u->ops;
                COLLECT;
                continue;
            }

            func = MADI_FUNC(slotv);

            if (argc == 0 && MADI_OBJ_IS_CFUNC(slotv) && func->cf.min_argc == 0 && func->cf.bound == NULL) {
                // There's nothing to check

            } else if (!MADI_OBJ_IS_LFUNC(slotv) || argc < func->cf.min_argc || argc > func->cf.max_argc ||
                       !(MADI_LFUNC(slotv)->any == 1 ||
                         (MADI_LFUNC(slotv)->any == 0 && takes_anything(vm, MADI_LFUNC(slotv))) ||
                         takes_quickly(vm, MADI_LFUNC(slotv), args, argc))) {
                if (was_picked(vm, o, slotv, args, argc)) {
                    func = o->picked.func;

                } else {
                    func = pick(vm, func, args, argc);

                    bool is_further = func == NULL && recv != NULL;

                    if (is_further)
                        func = pick_further(vm, o, recv, &slotv, args, argc);

                    if (func == NULL || func->cf.bound != NULL || !is_limit_free(func->cf.sigs, argc, true))
                        LEAVE(slow);

                    if (!is_further && recv != NULL &&
                        (recv->o.slots == NULL || (owner != recv && !MADI_OBJ_IS_SCOPE(recv))) &&
                        !MADI_OBJ_OWNS_VIEW(recv))
                        remember_pick(vm, o, slotv, func, args, argc);
                }
            }

            if (MADI_OBJ_IS_CFUNC(MADI_OBJ(func))) {
                madi_cfunc_t *cf = MADI_CFUNC(func);
                madi_obj_t *result = NULL;

                if (cf->basic == MADI_BASIC_ASSIGN && recv != NULL && argc == 2 && MADI_OBJ_IS_SCOPE(recv) &&
                    store_in_scope(vm, recv, args[0], &args[1])) {
                    v = args[1];
                    sp = args - (o->msg->type == MADI_INSTR_TYPE_APPLY_MSG);
                    *sp++ = v;
                    COLLECT;
                    NEXT;
                }

                if (recv == NULL || MADI_HAS_OPTION(func->cf.opts, MADI_FUNC_IS_READ_ONLY) ||
                    (cf->native != NULL && !madi_obj_has_data_of(recv, cf->native)) ||
                    (cf->cc == MADI_CFUNC_CC_MADI && !cf->is_leaf &&
                     !(cf->basic == MADI_BASIC_DEFINE && !MADI_OBJ_IS_SCOPE(recv))) ||
                    argc > 5)
                    LEAVE(slow);

                // Without making a number for where it is
                if (argc == 2 && cf->cfunc.v2 == (madi_cfunc_v2_t *)madi_list_set && MADI_IS_INT(args[0]) &&
                    MADI_TO_INT(args[0]) >= 0 && MADI_TO_INT(args[0]) <= VEC_COUNT(MADI_SEQ_RAW_DATA(recv)) &&
                    is_changeable(vm, recv) && madi_list_get_hold(recv) == NULL) {
                    madi_obj_t *item = to_item(recv, args[1]);

                    MADI_OBJ_NOTE_CHANGE(vm, recv);

                    if (MADI_TO_INT(args[0]) == VEC_COUNT(MADI_SEQ_RAW_DATA(recv)))
                        vec_ptr_push(MADI_SEQ_RAW_DATA(recv), item);
                    else
                        vec_ptr_set(MADI_SEQ_RAW_DATA(recv), (int)MADI_TO_INT(args[0]), item);

                    sp = args - (o->msg->type == MADI_INSTR_TYPE_APPLY_MSG);
                    *sp++ = (val_t)recv;
                    COLLECT;
                    NEXT;
                }

                if (recv->o.view == vm->t_map->o.view && is_plain_map(vm, recv)) {
                    uint8_t use = get_map_use(cf, argc);

                    if (use != MAP_NONE)
                        remember_map_use(vm, o, use, slotv, func, args, argc);
                }

                for (int i = 0; i < argc; i++)
                    box(vm, &args[i]);

                vm->current_scope = f->near;
                x.recv = recv;
                x.func = slotv;
                x.argc = argc;
                SYNC(STATE_CALLED);
#define A(i) MADI_OBJ(args[i])
#define CALL_WITH(p) \
    (argc == 0   ? cf->cfunc.p##0(recv) \
     : argc == 1 ? cf->cfunc.p##1(recv, A(0)) \
     : argc == 2 ? cf->cfunc.p##2(recv, A(0), A(1)) \
     : argc == 3 ? cf->cfunc.p##3(recv, A(0), A(1), A(2)) \
     : argc == 4 ? cf->cfunc.p##4(recv, A(0), A(1), A(2), A(3)) \
                 : cf->cfunc.p##5(recv, A(0), A(1), A(2), A(3), A(4)))

                if (cf->cc == MADI_CFUNC_CC_CRETURN) {
                    result = CALL_WITH(r);

                } else if (cf->cc == MADI_CFUNC_CC_CVOID) {
                    CALL_WITH(v);
                    result = recv;

                } else {
                    madi_scope_t *local = args_scope, *sink = local->caller;

                    vec_clear(&local->stack);

                    if (VEC_IS_INIT(&sink->stack))
                        vec_clear(&sink->stack);

                    for (int i = 0; i < argc; i++)
                        madi_scope_stack_push(local, A(i));

                    // Definitions know where they are in the code, for their comments
                    sink->current = o->args >= 0 ? o->msg->next : o->msg;
                    local->receiver = recv;
                    local->argc = argc;
                    local->is_bare = false;
                    cf->cfunc.madi(recv, local);
                    result = madi_scope_stack_peek(sink);

                    // Nothing should stay because of these
                    vec_clear(&local->stack);
                    local->receiver = NULL;
                    sink->current = NULL;

                    if (VEC_IS_INIT(&sink->stack))
                        vec_clear(&sink->stack);
                }

                if (x.left != NULL) {
                    home->args = args_scope;
                    madi_scope_t *to = x.left->return_to;

                    madi_scope_stack_push(to, result);
                    return vm->current_scope = to;
                }

                sp = args - (o->msg->type == MADI_INSTR_TYPE_APPLY_MSG);
                *sp++ = result == NULL ? (val_t)vm->t_nil : (val_t)result;
                COLLECT;
                NEXT;
            }

            // Such as Function.new, which does nothing
            if (!MADI_OBJ_IS_LFUNC(MADI_OBJ(func)))
                LEAVE(slow);

            madi_lfunc_t *code = MADI_LFUNC(func);

            if (code->first == NULL) {
                if (recv == NULL || code->cf.rest != NULL || code->cf.result != NULL ||
                    MADI_HAS_OPTION(func->cf.opts, MADI_FUNC_KEEPS_PROMISE) ||
                    (code->cf.sigs != NULL && f->promise != 0) || !set_fields(vm, code, recv, args))
                    LEAVE(slow);

                sp = args - (o->msg->type == MADI_INSTR_TYPE_APPLY_MSG);
                *sp++ = (val_t)vm->t_nil;
                NEXT;
            }

            struct madi_unit *u = code->first->unit;

            if (u == NULL) {
                u = code->first->unit = make_unit(vm, code->scope, code->first, code, false, false);
                MADI_GC_NOTE_CODE(code->first);
            }

            bool is_free = !MADI_HAS_OPTION(func->cf.opts, MADI_FUNC_KEEPS_PROMISE);

            if (is_free && u->is_push && argc == 1 && push_at_once(vm, code, u, recv, args)) {
                if (o->code == OP_PUSH)
                    o->push =
                        slotv == MADI_OBJ(code) && code->any == 1 && o->slot != NULL && o->slot->value.obj == slotv
                            ? code
                            : NULL;

                sp = args - (o->msg->type == MADI_INSTR_TYPE_APPLY_MSG);
                *sp++ = (val_t)recv;
                COLLECT;
                NEXT;
            }

            val_t key = argc > 0 ? args[0] : 0;

            if (u->is_at_default && argc == 2 && find_at_once(vm, code, u, recv, args)) {
                val_t found = args[0];

                args[0] = key;

                if (is_plain_map(vm, recv))
                    remember_map_use(vm, o, MAP_AT_DEFAULT, slotv, func, args, argc);

                sp = args - (o->msg->type == MADI_INSTR_TYPE_APPLY_MSG);
                *sp++ = found;
                COLLECT;
                NEXT;
            }

            if (f == frames_end || args + u->reg_count + u->max + argc + 1100 > stack_end)
                LEAVE(slow);

            madi_obj_t *self = recv;

            if ((recv == NULL || MADI_OBJ_IS_SCOPE(recv)) && !find_self(vm, f, code->scope->self, &self))
                LEAVE(slow);

            if (u->has_is_self && !u->has_scope &&
                (recv == NULL || !is_free || f->promise != 0 || !set_fields(vm, code, recv, args)))
                LEAVE(slow);

            f->pc = o;

            struct frame *g = f + 1;

            start_frame(f, o, code, recv, argc, args);
            g->func = slotv;
            g->self = self;

            if (u->has_scope) {
                madi_scope_t *s;

                vm->current_scope = f->near;
                s = madi_scope_new(vm);

                for (int i = 0; i < argc; i++)
                    madi_scope_stack_push(s, box(vm, &args[i]));

                s->argc = argc;
                s->func = slotv;
                s->receiver = recv != NULL ? recv : MADI_OBJ(f->near);
                s->is_bare = recv == NULL;
                x.recv = recv;
                x.func = slotv;
                x.argc = argc;
                SYNC(STATE_CALLED);
                madi_func_bind_args(func, s, s->receiver);

                if (x.left != NULL)
                    BUG("left while binding");

                s->limit = f->limit;
                s->promise = f->promise;
                s->origin = f->origin;
                s->reason = f->reason;
                madi_scope_enter(s, code->scope, func);
                s->parent = code->scope;
                s->world = code->scope->world;
                s->self = g->self;
                s->first = code->first;
                s->result = code->cf.result;
                g->scope = g->cur = g->near = s;
                g->limit = s->limit;
                g->promise = s->promise;
                g->origin = s->origin;
                g->reason = s->reason;
                g->made = s->o.made;

                // Only blocks have them here
                for (int i = 0; i < u->reg_count; i++)
                    args[i] = 0;

                sp = args + u->reg_count;

            } else {
                enter_frame(vm, f, g, code->scope, func);
                g->scope = NULL;
                g->cur = code->scope;

                int sigc = u->param_count;

                if (code->cf.rest != NULL) {
                    madi_list_t *rest = madi_list_new(vm);

                    sigc--;

                    for (int i = sigc; i < argc; i++)
                        vec_ptr_push(MADI_SEQ_RAW_DATA(rest), to_item(MADI_OBJ(rest), args[i]));

                    args[sigc++] = (val_t)rest;
                }

                for (int i = sigc; i < u->reg_count; i++)
                    args[i] = 0;

                sp = args + u->reg_count;

                if (slotv == MADI_OBJ(code) && argc == u->param_count && has_plain_sigs(code, argc) && !u->is_push &&
                    !u->is_at_default && !u->has_is_self && !madi_self_is_open(vm, code->scope->self))
                    code->is_simple = true;
            }

            f = g;
            vm->exec_limit = f->limit;
            regs = f->base;
            o = u->ops;
            COLLECT;
            continue;
        }

        case OP_RETURN:
            slot = find_variable(f->cur, o->look, &owner);

            if (slot == NULL || !madi_scope_is_return(madi_obj_get_value_from_slot(owner, slot)) || f->func == NULL ||
                is_in_field(f, o))
                LEAVE(STATE_SENDING);

            if (!MADI_HAS_OPTION(MADI_FUNC(f->func)->cf.opts, MADI_FUNC_IS_ASSIGNED)) {
                v = o->a == 0 ? (val_t)vm->t_nil : sp[-1];

                struct frame *home = find_home_frame(vm, x.frames, f, &v);

                if (home == NULL)
                    LEAVE(STATE_SENDING);

                // Nothing goes on in the calls in between
                f = home;

                if (f == x.frames) {
                    sp = f->base + f->unit->reg_count;
                    *sp++ = v;
                    goto end_entry;
                }

                goto end_frame;
            }

            if (o->a == 0)
                *sp++ = (val_t)vm->t_nil;

            // Falls through
        case OP_END:
            v = sp[-1];

            if (f == x.frames) {
            end_entry:
                box(vm, &sp[-1]);
                madi_scope_stack_push(entry, MADI_OBJ(sp[-1]));
                entry->next = NULL;

                // Where the mistake is if that doesn't fit
                if (entry->result != NULL && entry->first != NULL)
                    entry->current = get_last(entry->first);

                vm->exec = NULL;
                vm->exec_home->is_before = false;
                return vm->current_scope = entry;
            }

            // A number only needs an object if its type has to be asked
            if (f->code->cf.result != NULL && !is_quick_match(vm, v, f->code->cf.result)) {
                madi_obj_t *check = f->code->cf.result;

                if (MADI_OBJ_IS_LIMIT(check) || !madi_func_is_match(box(vm, &sp[-1]), check)) {
                    if (o->code == OP_RETURN) {
                        if (o->a == 0)
                            sp--;

                        LEAVE(STATE_SENDING);
                    }

                    LEAVE(STATE_BEFORE);
                }

                v = sp[-1];
            }

        end_frame:
            if (f->scope != NULL) {
                madi_scope_finish(f->scope);

            } else if (is_block_next(vm, f)) {
                // The block of each starts again right here
                for (int i = f->argc; i < f->unit->reg_count; i++)
                    f->base[i] = 0;

                enter_frame(vm, f - 1, f, f->code->scope, MADI_FUNC(f->code));
                vm->exec_limit = f->limit;
                regs = f->base;
                sp = regs + f->unit->reg_count;
                o = f->unit->ops;
                COLLECT;
                continue;
            }

            sp = f->ret;
            *sp++ = v;
            f--;
            vm->exec_limit = f->limit;
            regs = f->base;
            o = f->pc;
            NEXT;

        case OP_DEF_REG:
            v = sp[-1];

            if (regs[o->a] != 0 || (!MADI_IS_DIRECT(v) && MADI_OBJ_IS_FUNC(MADI_OBJ(v))))
                LEAVE(STATE_SENDING);

            if (vec_str_get(MADI_SEQ_DATA(o->name->v), -1) == '?' && v != (val_t)vm->t_true && v != (val_t)vm->t_false)
                LEAVE(STATE_SENDING);

            regs[o->a] = v;
            NEXT;

        case OP_SET_VAR:
            v = sp[-1];

            if (regs[o->a] != 0 && (MADI_IS_DIRECT(v) || !MADI_OBJ_IS_FUNC(MADI_OBJ(v)))) {
                regs[o->a] = v;

                if (o[1].code == OP_POP) {
                    sp--;
                    o += 2;
                    continue;
                }

                NEXT;
            }

            // Falls through
        case OP_SET_REG:
        case OP_UPD_REG: {
            int r = o->a;

            while (r >= 0 && regs[r] == 0)
                r = find_reg(f->unit, o->ctx, o->name->v, r);

            if (o->code == OP_UPD_REG) {
                if (o->version != vm->lookup_version)
                    read_kind(vm, o);

                if (!(o->kind & KIND_UPDATE && do_unboxed(vm, o, o->kind & ~KIND_UPDATE, sp[-2], sp[-1], &v)) &&
                    !update_plain(vm, o, &sp[-2], &sp[-1], &v))
                    LEAVE(STATE_SENDING);

                // A list is still the same one
                if (!MADI_IS_DIRECT(v) && v == sp[-2]) {
                    sp--;
                    NEXT;
                }

            } else {
                v = sp[-1];
            }

            if (r < 0) {
                if (o->code == OP_UPD_REG)
                    goto update_name;

                goto set_name;
            }

            madi_obj_t *check = vm->t_obj;
            int param = f->unit->regs[r].param;

            if (vec_str_get(MADI_SEQ_DATA(o->name->v), -1) == '?')
                check = vm->t_answer;

            else if (param >= 0)
                check = f->code->cf.sigs != NULL && param < VEC_COUNT(f->code->cf.sigs)
                            ? madi_sig_get_check(VEC_AT_PTR(f->code->cf.sigs, param))
                            : f->code->cf.rest->check;

            if (!MADI_IS_DIRECT(v) && MADI_OBJ_IS_FUNC(MADI_OBJ(v)))
                LEAVE(STATE_SENDING);

            if (check != NULL && check != vm->t_obj && !is_direct_match(vm, v, check) &&
                !(check == vm->t_answer && is_answer(vm, v)) &&
                (MADI_OBJ_IS_LIMIT(check) || !madi_check_fits(box(vm, &v), check)))
                LEAVE(STATE_SENDING);

            regs[r] = v;

            if (o->code == OP_UPD_REG)
                sp--;

            sp[-1] = v;
            NEXT;
        }

        case OP_SET_NAME:
            // The version is only there if the name is one that gets a value this way
            if (KNOWN(o) && !vm->has_hooks && (slot = find_near(o, o->name, f->cur)) != NULL &&
                store_direct(vm, MADI_OBJ(f->cur), slot, sp[-1])) {
                if (o[1].code == OP_POP) {
                    sp--;
                    o += 2;
                    continue;
                }

                NEXT;
            }

        set_name:
            if (o->name != NULL && o->look->name_kind == MADI_NAME_KIND_ASSIGN && sp[-1] != (val_t)vm->t_nil) {
                if (!KNOWN(o)) {
                    if (!is_setting_variable(f->cur, o->look))
                        LEAVE(STATE_SENDING);

                    o->version = vm->lookup_version;
                }

                slot = find_far(o, o->name, f->cur, &owner);

                if (slot == NULL || (vm->has_hooks && has_hook(vm, f->cur, o->look, o->name)) ||
                    !store(vm, owner, slot, &sp[-1]))
                    LEAVE(STATE_SENDING);

                NEXT;
            }

            box(vm, &sp[-1]);

            if (has_hook(vm, f->cur, o->look, o->name) ||
                !set_variable(vm, f->cur, o->look, o->name, MADI_OBJ(sp[-1]), o->msg->comment))
                LEAVE(STATE_SENDING);

            NEXT;

        case OP_UPD_NAME:
        case OP_UPD_FIELD:
            if (o->version != vm->lookup_version)
                read_kind(vm, o);

            if (!(o->kind & KIND_UPDATE && do_unboxed(vm, o, o->kind & ~KIND_UPDATE, sp[-2], sp[-1], &v)) &&
                !update_plain(vm, o, &sp[-2], &sp[-1], &v))
                LEAVE(STATE_SENDING);

            if (!MADI_IS_DIRECT(v) && v == sp[-2]) {
                sp--;
                NEXT;
            }

        update_name: {
            if (o->code == OP_UPD_FIELD) {
                owner = f->self != NULL ? f->self : vm->t_nil;
                slot = madi_obj_get_slot(owner, o->name->v);
            } else {
                slot = find_near(o, o->name, f->cur);
                owner = MADI_OBJ(f->cur);

                if (slot == NULL)
                    slot = find_far(o, o->name, f->cur, &owner);
            }

            if (slot == NULL || !store(vm, owner, slot, &v))
                LEAVE(STATE_SENDING);

            sp--;
            sp[-1] = v;
            NEXT;
        }

        case OP_LOGIC: {
            struct madi_slot *question;
            madi_obj_t *left = MADI_IS_DIRECT(sp[-1]) ? box(vm, &sp[-1]) : MADI_OBJ(sp[-1]);
            enum madi_decision decision;

            if (left == vm->t_true || left == vm->t_false) {
                bool is_true = left == vm->t_true;

                if (o->version != vm->lookup_version || o->decisions[is_true] == 0) {
                    if (o->version != vm->lookup_version)
                        o->decisions[!is_true] = 0;

                    o->decisions[is_true] = (uint8_t)(decide(vm, f->near, o->look, left, &question) + 1);
                    o->version = vm->lookup_version;
                }

                decision = (enum madi_decision)(o->decisions[is_true] - 1);

            } else {
                decision = decide(vm, f->near, o->look, left, &question);
            }

            if (decision == MADI_DECISION_LEFT) {
                sp[-1] = (val_t)get_left(vm, o->look, left);
                o = f->unit->ops + o->target[0];
                continue;
            }

            if (decision != MADI_DECISION_RIGHT)
                LEAVE(STATE_BEFORE);

            sp--;
            NEXT;
        }

        case OP_RIGHT_END:
            // The loop says what's wrong
            if (sp[-1] != (val_t)vm->t_true && sp[-1] != (val_t)vm->t_false && !is_logic_loose(vm, f->near))
                LEAVE(STATE_BEFORE);

            NEXT;

        case OP_RELAY: {
            madi_instr_t *apply = o->msg->next;

            if (count_turn(vm))
                LEAVE(STATE_BLOCKS);

            is_true = sp[-1] == (val_t)vm->t_true;

            if (KNOWN(o)) {
                slotv = apply->relay.slotv;

            } else {
                slot = find_variable(f->cur, o->look, &owner);
                slotv = slot != NULL ? madi_obj_get_value_from_slot(owner, slot) : NULL;
            }

            if (slotv == NULL || !(is_true || sp[-1] == (val_t)vm->t_false))
                LEAVE(STATE_BLOCKS);

            if (apply->relay.version != vm->lookup_version || apply->relay.slotv != slotv ||
                apply->relay.funcs[is_true] == NULL) {
                madi_scope_t *args = args_scope;

                vec_clear(&args->stack);
                madi_scope_stack_push(args, MADI_OBJ(sp[-1]));

                for (madi_instr_t *i = MADI_INSTR(apply->v); i != NULL; i = i->next) {
                    if (i->type == MADI_INSTR_TYPE_FUNC)
                        madi_scope_stack_push(args, i->v);
                }

                apply->has_blocks = true;
                args->first = MADI_INSTR(apply->v);
                args->has_words = MADI_HAS_OPTION(apply->opts, MADI_INSTR_HAS_WORDS);
                func = find_relay(vm, args, apply, slotv);
                args->has_words = false;

                if (func == NULL || apply->relay.funcs[is_true] != func)
                    LEAVE(STATE_BLOCKS);

                // Watching can have made what was found outdated
                apply->relay.version = vm->lookup_version;
            }

            o->version = vm->lookup_version;

            relay = MADI_LFUNC(apply->relay.funcs[is_true]);

            if (relay->relay == MADI_RELAY_EMPTY) {
                sp[-1] = (val_t)vm->t_nil;
                o = f->unit->ops + o->b;
                continue;
            }

            at = relay->relay - 1;

        // One of the blocks runs. The value before it is on the stack
        start_block:
            if (o->target[at] < 0)
                LEAVE(STATE_BLOCKS);

            struct ctx *block = &f->unit->ctxs[o->block[at]];

            remember_jump(vm, o, block, is_true, at, relay, slotv);

            o->is_retrying = relay->is_retrying;
            o = f->unit->ops + o->target[at];

            *sp++ = (val_t)relay;
            *sp++ = (val_t)slotv;

            if (block->has_scope) {
                vm->current_scope = f->cur;
                f->cur = f->near = madi_scope_new(vm);
                f->cur->func = NULL;
            }

            for (int i = block->first_reg; i < block->last_reg; i++)
                regs[i] = 0;

            continue;
        }

        case OP_CHOOSE: {
            is_true = sp[-1] == (val_t)vm->t_true;

            if (!is_true && sp[-1] != (val_t)vm->t_false)
                LEAVE(STATE_BLOCKS);

            if (o->version != vm->lookup_version || o->choice[is_true].func == NULL) {
                if (!find_choice(vm, o, MADI_OBJ(sp[-1]), is_true))
                    LEAVE(STATE_BLOCKS);
            }

            relay = o->choice[is_true].func;
            slotv = o->choice[is_true].slotv;

            if (relay->relay == MADI_RELAY_EMPTY) {
                sp[-1] = (val_t)vm->t_nil;
                o = f->unit->ops + o->b;
                continue;
            }

            at = relay->relay;
            goto start_block;
        }

        case OP_BLOCK_END: {
            struct op *relay = f->unit->ops + o->a;

            if (f->unit->ctxs[o->ctx].has_scope) {
                madi_scope_t *b = f->cur;

                f->cur = f->near = b->parent;
                madi_scope_finish(b);
            }

            if (relay->is_retrying) {
                sp = f->base + f->unit->reg_count + o->k;
                o = f->unit->ops + o->b;
                COLLECT;
                continue;
            }

            sp[-4] = sp[-1];
            sp -= 3;
            o = f->unit->ops + o->target[0];
            continue;
        }

        // A test is done, and the steps up to this one with it
        jump: {
            struct jump *jump = &o->jumps[is_true];

            sp[0] = (val_t)(is_true ? vm->t_true : vm->t_false);

            if (o->jump_version != vm->lookup_version || (o->bit & vm->shadows) != 0 || jump->to == 0) {
                sp++;
                continue;
            }

            if (o->code == OP_RELAY && count_turn(vm)) {
                sp++;
                LEAVE(STATE_BLOCKS);
            }

            sp[1] = (val_t)jump->func;
            sp[2] = (val_t)o->jump_slotv;
            sp += 3;
            o->is_retrying = jump->is_retrying;

            for (int i = jump->first_reg; i < jump->last_reg; i++)
                regs[i] = 0;

            o = f->unit->ops + jump->to;
            continue;
        }

        default:
            BUG("Invalid step");
        }
    }
}

// Starts at a statement if it ran before. Returns the scope that goes on, or NULL
static inline madi_scope_t *enter_exec(madi_vm_t *vm, madi_scope_t *self, madi_instr_t *instr) {
    if ((instr->prev != NULL && !MADI_HAS_OPTION(instr->prev->opts, MADI_INSTR_IS_END)) || vm->has_calls ||
        vm->gc->holds != 0 || vm->call_limit != 0 || vm->watch.is_on || vm->overlap.is_on || vm->coverage != NULL ||
        instr->type == MADI_INSTR_TYPE_MORE)
        return NULL;

    if (instr->runs < vm->exec_home->needed) {
        instr->runs++;
        return NULL;
    }

    if (self->scope != self || self->asked != NULL || self->type != MADI_SCOPE_TYPE_RETURN || self->is_rescue ||
        self->has_started || self->ending != NULL || self->first == NULL)
        return NULL;

    bool is_single = self->func == NULL;
    madi_instr_t *first = is_single ? instr : self->first;
    struct madi_unit *u = first->unit_real;

    if (u == NULL) {
        u = first->unit_real = make_unit(vm, self, first, NULL, true, is_single);
        MADI_GC_NOTE_CODE(first);
    }

    for (int i = 0; i < u->start_count; i++) {
        if (u->starts[i].instr != instr)
            continue;

        if (u->ops[u->starts[i].op].code == OP_LEAVE)
            return NULL;

        // For a loop that starts here every time
        if (count_turn(vm))
            return NULL;

        madi_scope_bind(self);
        return exec(vm, self, u, u->starts[i].op);
    }

    return NULL;
}

// What a virtual machine keeps for this

static void make_home(madi_vm_t *vm) {
    struct madi_exec_home *home = vm->exec_home = mem_alloc(sizeof(struct madi_exec_home));
    const char *needed = getenv("MADI_RUNS");

    home->turns = 0;
    home->needed = needed != NULL ? atoi(needed) : 2;
    home->args = new_args(vm);
    home->one = madi_num_new_from_int(vm, 1);
    home->half = madi_num_new_from_double(vm, 0.5);
}

static void free_home(struct madi_exec_home *home) {
    free(home->stack);
    free(home->frames);
    mem_free(home);
}

void madi_vm_mark_exec(madi_vm_t *vm, void (*mark)(madi_obj_t *)) {
    struct madi_exec *x = vm->exec;

    mark(MADI_OBJ(vm->exec_home->args));
    mark(MADI_OBJ(vm->exec_home->one));
    mark(MADI_OBJ(vm->exec_home->half));

    if (x == NULL)
        return;

    for (val_t *v = x->stack; v < x->sp; v++) {
        if (*v != 0 && !MADI_IS_DIRECT(*v))
            mark(MADI_OBJ(*v));
    }

    mark(MADI_OBJ(x->entry));

    for (struct frame *f = x->frames; f <= x->f; f++) {
        mark(MADI_OBJ(f->scope));
        mark(MADI_OBJ(f->cur));
        mark(MADI_OBJ(f->near));
        mark(f->self);
        mark(f->recv);
        mark(f->func);
        mark(MADI_OBJ(f->code));
    }
}
