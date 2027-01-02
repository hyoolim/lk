// Hands over from compact steps to the loop in run. Part of vm.c, see exec.h for the whole idea.
//
// Steps keep their values on one stack, and only have scopes for what others can see. leave_exec makes all of the
// scopes that run would have had by now, so that it can go on in the middle of anything.

static madi_obj_t *box(madi_vm_t *vm, val_t *v) {
    if (MADI_IS_INT(*v))
        *v = (val_t)madi_num_new_from_int(vm, MADI_TO_INT(*v));
    else if (MADI_IS_CHAR(*v))
        *v = (val_t)madi_str_new_from_char(vm, MADI_TO_CHAR(*v));

    return MADI_OBJ(*v);
}

static void push_vals(madi_vm_t *vm, madi_scope_t *to, val_t *from, val_t *end) {
    for (; from < end; from++)
        madi_scope_stack_push(to, box(vm, from));
}

static void define_regs(madi_vm_t *vm, struct frame *f, madi_scope_t *to, int ctx) {
    struct madi_unit *u = f->unit;

    for (int i = 0; i < u->reg_count; i++) {
        struct reg *r = &u->regs[i];

        if (r->ctx != ctx || r->name == MADI_OBJ(vm->str_file_separator) || (r->param >= 0 && f->base[i] == 0))
            continue;

        vec_t *sigs = f->code != NULL ? f->code->cf.sigs : NULL;

        if (r->param >= 0 && sigs != NULL && r->param < VEC_COUNT(sigs)) {
            madi_sig_t *sig = VEC_AT_PTR(sigs, r->param);

            madi_obj_set_argument(
                MADI_OBJ(to), r->name, madi_sig_get_check(sig), box(vm, &f->base[i]), madi_sig_get_options(sig));

        } else if (r->param >= 0) {
            madi_obj_set_slot(MADI_OBJ(to), r->name, f->code->cf.rest->check, box(vm, &f->base[i]));

        } else if (f->base[i] != 0) {
            madi_obj_set_slot(
                MADI_OBJ(to), r->name, madi_check_for_name(to, MADI_STR(r->name), vm->t_obj), box(vm, &f->base[i]));
        }
    }
}

static madi_scope_t *new_from(madi_vm_t *vm, madi_scope_t *from) {
    from->child = NULL;
    vm->current_scope = from;
    return madi_scope_new(vm);
}

static madi_scope_t *
make_ctx(madi_vm_t *vm, struct frame *f, madi_scope_t *root, int at, val_t *end, madi_scope_t **cur) {
    struct ctx *x = &f->unit->ctxs[at];
    val_t *ops = f->base + f->unit->reg_count, *start = ops + x->height;

    if (x->type == CTX_BODY) {
        push_vals(vm, root, start, end);
        return root;
    }

    madi_scope_t *mine = NULL;

    if (x->has_scope) {
        mine = *cur;
        *cur = mine->parent;
    }

    madi_scope_t *p = make_ctx(vm,
                               f,
                               root,
                               x->parent,
                               x->type == CTX_BLOCK   ? start - 2
                               : x->type == CTX_FIELD ? start - x->block - 1
                                                      : start,
                               cur);

    if (x->type == CTX_BLOCK) {
        madi_scope_t *q = p->return_to;
        madi_obj_t *slotv = MADI_OBJ(start[-1]);
        madi_func_t *func = MADI_FUNC(start[-2]);

        madi_scope_stack_pop(q); // The message

        bool is_bare = x->msg->type == MADI_INSTR_TYPE_SCOPE_MSG;
        madi_obj_t *recv = madi_scope_stack_pop(q);

        for (madi_instr_t *i = MADI_INSTR(x->apply->v); i != NULL; i = i->next) {
            vm->current_scope = p;

            if (i->type == MADI_INSTR_TYPE_FUNC)
                madi_scope_stack_push(p, make_func(p, i));
        }

        p->next = NULL;
        p->child = NULL;
        vm->current_scope = p;

        madi_scope_t *b = start_relay(vm, q, p, recv, slotv, MADI_LFUNC(func), MADI_STR(x->msg->v), is_bare);

        assert(b != NULL);

        if (mine != NULL) {
            struct madi_common o = mine->o;
            vec_t stack = mine->stack;

            *mine = *b;
            mine->o = o;
            mine->stack = stack;
            mine->scope = mine;
            mine->child = NULL;
            b->return_to->child = NULL;
            b = mine;

        } else {
            define_regs(vm, f, b, at);
        }

        push_vals(vm, b, start, end);
        return b;
    }

    p->current = x->apply;
    p->next = x->apply->next;

    if (x->type == CTX_ARGS) {
        if (x->read != NULL) {
            madi_obj_t *owner = NULL;
            madi_obj_t *from = x->read->type == MADI_INSTR_TYPE_SCOPE_MSG ? MADI_OBJ(p->scope)
                               : p->self != NULL                          ? p->self
                                                                          : vm->t_nil;

            madi_obj_find_slot(from, x->read->v, x->read->type == MADI_INSTR_TYPE_SCOPE_MSG, &owner);
            p->next = x->msg;
            madi_scope_set_last_read(p, owner, x->read->v, madi_scope_stack_peek(p), false);
            p->next = x->apply->next;
        }

        if (x->msg->type == MADI_INSTR_TYPE_SCOPE_MSG)
            madi_scope_stack_push(p, MADI_OBJ(p->scope));

        else if (x->msg->type == MADI_INSTR_TYPE_SELF_MSG)
            madi_scope_stack_push(p, p->self != NULL ? p->self : vm->t_nil);

        madi_scope_stack_push(p, MADI_OBJ(x->msg));
    }

    p->child = NULL;
    vm->current_scope = p;

    // The fields before it are in the record already
    if (x->type == CTX_FIELD) {
        madi_obj_t *type = MADI_OBJ(start[-x->block - 1]), *record = madi_obj_alloc(type), *owner;
        madi_scope_t *call = madi_scope_new(vm);
        struct madi_slot *at = madi_obj_find_slot(type, MADI_OBJ(vm->str_at), false, &owner);

        madi_scope_stack_push(call, make_func(p, MADI_INSTR(x->apply->v)));
        call->current = x->apply;
        call->receiver = type;
        call->func = madi_obj_get_value_from_slot(owner, at);
        call->argc = 1;
        call->is_bare = false;

        madi_scope_t *value = madi_record_start_value(call, record, MADI_INSTR(x->read->next->v)->next);
        madi_instr_t *i = MADI_LFUNC(MADI_INSTR(x->apply->v)->v)->first;

        for (int j = 0; j < x->block; j++, i = i->next->next)
            madi_record_set(record, MADI_INSTR(i->next->v)->v, box(vm, &start[j - x->block]));

        push_vals(vm, value, start, end);
        return value;
    }

    madi_scope_t *a = start_args(vm, p, x->apply);

    if (x->type == CTX_RIGHT)
        a->type = MADI_SCOPE_TYPE_RIGHT;

    if (x->has_name)
        madi_scope_stack_push(a, madi_str_get_literal(vm, MADI_INSTR(x->apply->v)->v));

    push_vals(vm, a, start, end);
    return a;
}

// Makes the scope of a call that only had registers, or links the one that it has
static madi_scope_t *make_root(madi_vm_t *vm, struct frame *f, madi_scope_t *prev) {
    if (f->func == NULL)
        return f->scope;

    madi_scope_t *s = f->scope;
    bool is_bare = f->recv == NULL;
    madi_obj_t *recv = is_bare ? MADI_OBJ(prev->scope) : f->recv;

    if (s == NULL) {
        s = new_from(vm, prev);

        for (int i = 0; i < f->argc; i++) {
            if (f->code->cf.rest != NULL && i >= f->unit->param_count - 1) {
                vec_t *rest = MADI_SEQ_DATA(MADI_OBJ(f->base[f->unit->param_count - 1]));
                madi_scope_stack_push(s, VEC_AT_PTR(rest, i - (f->unit->param_count - 1)));

            } else {
                madi_scope_stack_push(s, box(vm, &f->base[i]));
            }
        }

        define_regs(vm, f, s, 0);

    } else {
        prev->child = NULL;
    }

    s->caller = s->return_to = prev;

    struct madi_instr *next = prev->next;

    vm->current_scope = s;
    start_call(vm, prev, s, recv, f->func, MADI_FUNC(f->code), MADI_STR(f->msg->v), is_bare);
    prev->next = next;
    s->limit = f->limit;
    s->promise = f->promise;
    s->origin = f->origin;
    s->reason = f->reason;
    s->o.made = f->made;

    if (f->scope == NULL)
        f->cur = NULL;

    return s;
}

static madi_instr_t *get_last(madi_instr_t *i) {
    while (i != NULL && i->next != NULL)
        i = i->next;

    return i;
}

void madi_unit_free(struct madi_unit *u) {
    if (u == NULL)
        return;

    for (int i = 0; i < u->op_count; i++) {
        free(u->ops[i].look);
        free(u->ops[i].name);
        madi_maker_free(u->ops[i].maker);
    }

    free(u->ops);
    free(u->ctxs);
    free(u->regs);
    free(u->starts);
    free(u);
}

void madi_unit_mark(struct madi_unit *u, void (*mark)(madi_obj_t *)) {
    for (int i = 0; u != NULL && i < u->reg_count; i++)
        mark(u->regs[i].name);

    for (struct madi_maker *i = u != NULL ? u->makers : NULL; i != NULL; i = i->next)
        madi_maker_mark(i, mark);
}

// Each of them can get another type at any time
bool madi_unit_has_makers(struct madi_unit *u) {
    return u != NULL && u->makers != NULL;
}

// Makes the scopes that everything would have had by now, and returns the one that goes on
static madi_scope_t *leave_exec(struct madi_exec *x) {
    madi_vm_t *vm = x->vm;
    madi_scope_t *s = x->entry;

    vm->exec = NULL;
    vm->exec_home->is_before = x->state == STATE_BEFORE;

    for (struct frame *f = x->frames; f <= x->f; f++) {
        struct op *o = f->pc;
        bool is_last = f == x->f;
        madi_scope_t *root = make_root(vm, f, s), *cur = f->cur;
        val_t *end = is_last ? x->sp : f[1].ret;

        if (is_last && x->state != STATE_CALLED) {
            bool is_sending = x->state != STATE_BEFORE;
            s = make_ctx(vm, f, root, is_sending ? o->args : o->ctx, end, &cur);
            s->next = is_sending ? NULL : o->msg;

            if (x->state == STATE_SENDING)
                s->current = get_last(MADI_INSTR(o->msg->next->v));

            if (x->state == STATE_BLOCKS) {
                for (s->next = MADI_INSTR(o->msg->next->v); s->next->type != MADI_INSTR_TYPE_FUNC;)
                    s->next = s->next->next;
            }

            if (is_sending)
                vm->current_instr = o->msg;
            else if (o->msg != NULL)
                s->current = vm->current_instr = o->msg;

            // All of it is done, but what it gives doesn't fit
            else if (s->first != NULL)
                s->current = vm->current_instr = get_last(s->first);

            break;
        }

        if (is_last)
            end -= x->argc + (o->msg->type == MADI_INSTR_TYPE_APPLY_MSG);

        s = make_ctx(vm, f, root, o->ctx, end, &cur);
        vm->current_instr = s->current = o->args >= 0 ? o->msg->next : o->msg;
        s->next = s->current->next;

        if (!is_last)
            continue;

        madi_scope_t *a = new_from(vm, s);

        push_vals(vm, a, x->sp - x->argc, x->sp);
        a->func = x->func;
        a->receiver = x->recv;
        a->argc = x->argc;
        a->is_bare = o->msg->type == MADI_INSTR_TYPE_SCOPE_MSG;
        a->current = o->args >= 0 ? get_last(MADI_INSTR(o->msg->next->v)) : NULL;
        s = a;
    }

    x->left = s;
    return vm->current_scope = s;
}

static madi_scope_t *new_args(madi_vm_t *vm) {
    madi_scope_t *args = MADI_SCOPE(madi_obj_alloc(vm->t_scope));

    args->scope = args;
    args->return_to = args->caller = MADI_SCOPE(madi_obj_alloc(vm->t_scope));
    return args;
}

static madi_scope_t *leave_with(struct madi_exec *x, struct frame *f, struct op *pc, val_t *sp, enum state state) {
    f->pc = pc;
    x->f = f;
    x->sp = sp;
    x->state = state;
    return leave_exec(x);
}

// For when C code that a step called runs other code, starting with the scope
static void leave_for_other(struct madi_exec *x, madi_scope_t *scope) {
    struct madi_exec_home *home = x->vm->exec_home;
    madi_scope_t *near = x->f->near, *left = leave_exec(x), *args = new_args(x->vm);

    // C made these from the scope that was the last one by then
    for (madi_scope_t *i = scope; i != NULL; i = i->caller) {
        if (i->return_to == near)
            i->return_to = left;

        if (i->caller == near) {
            i->caller = left;
            break;
        }
    }

    // It still uses this one, and gives it back once it's done
    args->parent = home->args;
    home->args = args;
    x->vm->current_scope = scope;
}

void madi_vm_leave_exec(madi_vm_t *vm) {
    if (vm->exec != NULL)
        leave_exec(vm->exec);
}

madi_scope_t *madi_vm_find_world(madi_vm_t *vm) {
    struct madi_exec *x = vm->exec;
    madi_scope_t *s = vm->current_scope;

    if (x != NULL) {
        for (struct frame *f = x->f; f != NULL && f >= x->frames; f--) {
            if (f->origin != MADI_ORIGIN_BASICS)
                return f->code != NULL ? f->code->scope->world : f->cur->world;
        }

        s = x->entry;
    }

    while (s != NULL && s->origin == MADI_ORIGIN_BASICS)
        s = s->caller;

    return s != NULL ? s->world : NULL;
}
