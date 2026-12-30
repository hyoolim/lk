#include "task.h"
#include "lib.h"
#include <errno.h>
#include <math.h>
#include <time.h>
#define TASK (MADI_TASK(self))
#define TASKS (&vm->tasks)
#define READY (&vm->ready)

static MADI_OBJ_DEFMARKFUNC(mark_task) {
    mark(MADI_OBJ(TASK->scope));
    mark(MADI_OBJ(TASK->args));
    mark(MADI_OBJ(TASK->owner));
    mark(MADI_OBJ(TASK->errscope));
    mark(MADI_OBJ(TASK->waits_for));
    mark(TASK->value);
    mark(TASK->check);
    mark(MADI_OBJ(TASK->name));
    mark(TASK->group);

    // Those that wait for it can still go on
    if (TASK->is_awaited) {
        madi_vm_t *vm = VM;
        VEC_EACH_PTR(TASKS, i, v, if (MADI_TASK(v)->waits_for == TASK) mark(MADI_OBJ(v)));
    }
}

void madi_task_type_init(madi_vm_t *vm) {
    vm->t_task = madi_obj_alloc_type(vm->t_obj, sizeof(madi_task_t));
    madi_obj_set_mark_func(vm->t_task, mark_task);
    vec_ptr_init(TASKS);
    vec_ptr_init(READY);
}

// Not the ones that wait for something that nobody has anymore, like a session that was left in the middle
void madi_task_mark_all(madi_vm_t *vm, void (*mark)(madi_obj_t *)) {
    VEC_EACH_PTR(TASKS, i, v, {
        madi_task_t *t = MADI_TASK(v);

        if (t->is_timer || t->is_main || (t->state == MADI_TASK_FAILED && t->owner == NULL))
            mark(MADI_OBJ(t));
    });
    VEC_EACH_PTR(READY, i, v, mark(v));
    mark(vm->t_task);
    mark(MADI_OBJ(vm->task));
    mark(MADI_OBJ(vm->wait_on));

    for (struct madi_rescue *r = vm->rescue; r != NULL; r = r->prev)
        mark(MADI_OBJ(r->task));
}

void madi_task_mark_started(madi_scope_t *owner, void (*mark)(madi_obj_t *)) {
    madi_vm_t *vm = MADI_VM(owner);
    VEC_EACH_PTR(TASKS, i, v, if (MADI_TASK(v)->owner == owner) mark(MADI_OBJ(v)));
}

void madi_task_forget_unmarked(madi_vm_t *vm) {
    int count = 0;

    VEC_EACH_PTR(TASKS, i, v, if (MADI_OBJ(v)->o.mark.is_marked) vec_ptr_set(TASKS, count++, v));

    if (VEC_COUNT(TASKS) > count)
        vec_limit(TASKS, count);
}

static double now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

static madi_task_t *new_task(madi_vm_t *vm) {
    madi_task_t *t = MADI_TASK(madi_obj_alloc(vm->t_task));
    t->state = MADI_TASK_PENDING;
    return t;
}

madi_task_t *madi_task_new_done(madi_vm_t *vm, madi_obj_t *value) {
    madi_task_t *t = new_task(vm);
    t->state = MADI_TASK_DONE;
    t->value = madi_obj_add_ref(MADI_OBJ(t), value);
    return t;
}

madi_task_t *madi_task_new_timer(madi_vm_t *vm, double seconds) {
    madi_task_t *t = new_task(vm);
    t->is_timer = true;
    t->due = now() + seconds;
    vec_ptr_push(TASKS, t);
    return t;
}

static void drop(vec_t *list, madi_task_t *t) {
    for (int i = 0; i < VEC_COUNT(list); i++) {
        if (vec_ptr_get(list, i) == (void *)t) {
            vec_remove(list, i);
            return;
        }
    }
}

// Whoever waits for it goes on, in the order in which they were started
static void settle(madi_vm_t *vm, madi_task_t *t, int state, madi_obj_t *value) {
    t->state = state;
    t->value = value != NULL ? madi_obj_add_ref(MADI_OBJ(t), value) : NULL;

    // An error stays until someone sees it
    if (state != MADI_TASK_FAILED || t->is_timer)
        drop(TASKS, t);

    VEC_EACH_PTR(TASKS,
                 i,
                 v,
                 if (MADI_TASK(v)->waits_for == t && MADI_TASK(v)->state == MADI_TASK_PENDING) vec_ptr_push(READY, v););
}

static bool can_run(madi_vm_t *vm, madi_task_t *t) {
    return t->loop == NULL || t->loop == vm->rescue;
}

static madi_task_t *current(madi_vm_t *vm) {
    if (vm->task == NULL) {
        vm->task = new_task(vm);
        vm->task->is_main = true;
        vm->task->loop = vm->rescue;
        vec_ptr_push(TASKS, vm->task);
    }

    return vm->task;
}

// Gives what the task waited for to it, and returns the scope that goes on
static madi_scope_t *go_on(madi_vm_t *vm, madi_task_t *t) {
    madi_task_t *on = t->waits_for;
    madi_scope_t *scope = t->scope, *args = t->args;
    madi_obj_t *check = t->check;

    vm->switches++;
    vm->task = t;
    vm->currscope = scope;
    vm->currinstr = scope->current;
    t->waits_for = NULL;
    t->args = NULL;
    t->check = NULL;

    if (args != NULL)
        return madi_vm_send_again(vm, scope, args);

    if (t->is_ending) {
        t->is_ending = false;
        return scope;
    }

    if (on == NULL)
        return scope;

    if (on->state == MADI_TASK_CANCELLED)
        madi_vm_raise_cstr(vm, "Cannot wait for a call that was cancelled");

    if (on->state == MADI_TASK_FAILED) {
        drop(TASKS, on);
        madi_vm_raise_from(vm, on->value, on->errscope);
    }

    if (check != NULL && on->value != vm->t_nil && !madi_check_fits(on->value, check))
        madi_vm_raise_cstr(vm, "%s", madi_check_explain(vm, t->name, "", NULL, check, on->value));

    // The variable that it was read from, see madi_task_pause_read
    if (check != NULL && MADI_OBJ_ISLIMIT(check)) {
        struct madi_slot *slot = madi_obj_getslot(scope->last_read.owner, scope->last_read.key);

        if (slot != NULL)
            madi_obj_keep_type(scope->last_read.owner, slot, on->value);
    }

    madi_scope_stack_push(scope, on->value);
    return scope;
}

static madi_scope_t *next(madi_vm_t *vm) {
    for (;;) {
        for (int i = 0; i < VEC_COUNT(READY); i++) {
            madi_task_t *t = MADI_TASK(vec_ptr_get(READY, i));

            if (can_run(vm, t)) {
                vec_remove(READY, i);
                return go_on(vm, t);
            }
        }

        madi_task_t *timer = NULL;

        VEC_EACH_PTR(TASKS,
                     i,
                     v,
                     if (MADI_TASK(v)->is_timer && (timer == NULL || MADI_TASK(v)->due < timer->due)) timer =
                         MADI_TASK(v););

        if (timer == NULL)
            break;

        double left = timer->due - now();

        if (left > 0) {
            struct timespec t = {.tv_sec = (time_t)left};
            t.tv_nsec = (long)((left - (double)t.tv_sec) * 1e9);
            fflush(stdout);
            while (nanosleep(&t, &t) == -1 && errno == EINTR) {
            }
        }

        settle(vm, timer, MADI_TASK_DONE, vm->t_nil);
    }

    // Nothing is left that could wake anyone up
    VEC_EACH_PTR(TASKS, i, v, {
        madi_task_t *t = MADI_TASK(v);

        if (t->is_main && t->loop == vm->rescue && t->state == MADI_TASK_PENDING) {
            vm->task = t;
            vm->currscope = t->scope;
            vm->currinstr = t->scope->current;
            t->waits_for = NULL;
            t->args = NULL;
            t->is_ending = false;

            // Something else could still happen, but C has to finish first
            if (vm->rescue->prev != NULL)
                madi_vm_raise_cstr(vm,
                                   "Cannot wait for this in the value of a field, or in other code that C calls. "
                                   "Put it in a variable first");

            madi_vm_raise_cstr(vm, "This waits for something that can never happen");
        }
    });
    BUG("Nothing to go on with");
}

void madi_task_see(madi_vm_t *vm, madi_task_t *t) {
    drop(TASKS, t);
}

// A function that waits for the call, and gives what that gave
madi_obj_t *madi_task_to_func(madi_vm_t *vm, madi_task_t *t) {
    madi_obj_t *wait = madi_obj_get_value_by_cstr(vm->t_task, "wait");
    return MADI_OBJ(madi_func_bind(MADI_FUNC(wait), MADI_OBJ(t)));
}

madi_task_t *madi_task_of(madi_obj_t *v) {
    if (!MADI_OBJ_ISCFUNC(v) || MADI_FUNC(v)->cf.bound == NULL || !MADI_OBJ_ISTASK(MADI_FUNC(v)->cf.bound))
        return NULL;

    return MADI_TASK(MADI_FUNC(v)->cf.bound);
}

// The value if it's a call that's done, or the same again
madi_obj_t *madi_task_get_value(madi_obj_t *v) {
    madi_task_t *t = v != NULL ? madi_task_of(v) : NULL;
    return t != NULL && t->state == MADI_TASK_DONE ? t->value : v;
}

// Finds a call that isn't done in lists, maps and records. It gives up after very many, since
// they can be in themselves
static madi_task_t *find_inside(madi_obj_t *v, int depth, int *left) {
    madi_vm_t *vm;
    madi_task_t *found;

    if (v == NULL || depth > 100 || *left <= 0)
        return NULL;

    if ((found = madi_task_of(v)) != NULL)
        return found->state == MADI_TASK_DONE ? find_inside(found->value, depth + 1, left) : found;

    vm = MADI_VM(v);
    *left -= MADI_OBJ_ISTYPE(v, vm->t_list) || MADI_OBJ_ISTYPE(v, vm->t_map) || MADI_OBJ_ISINSTANCE(v);

    if (MADI_OBJ_ISTYPE(v, vm->t_list) && VEC_ISINIT(VEC(v))) {
        VEC_EACH_PTR(VEC(v), i, one, if ((found = find_inside(MADI_OBJ(one), depth + 1, left)) != NULL) return found;);

    } else if (MADI_OBJ_ISTYPE(v, vm->t_map)) {
        HT_EACH(QPHASH(v), i, {
            if ((found = find_inside(HT_ITEM_VALUE(madi_obj_t *, i), depth + 1, left)) != NULL)
                return found;
        });

    } else if (MADI_OBJ_ISINSTANCE(v)) {
        struct madi_shape *shape = MADI_RECORD(madi_obj_parent(v))->shape;

        for (int i = 0; i < shape->field_count; i++) {
            struct madi_slot *slot = madi_obj_getslot(v, MADI_OBJ(shape->fields[i].name));

            if (slot != NULL && (found = find_inside(madi_obj_get_value_from_slot(v, slot), depth + 1, left)) != NULL)
                return found;
        }
    }

    return NULL;
}

madi_task_t *madi_task_find_inside(madi_obj_t *v) {
    int left = 1000000;
    return find_inside(v, 0, &left);
}

madi_scope_t *madi_task_next(madi_vm_t *vm) {
    return next(vm);
}

madi_scope_t *madi_task_pause(madi_vm_t *vm, madi_scope_t *self, madi_scope_t *args, madi_task_t *on) {
    madi_task_t *t = current(vm);

    if (on == t)
        madi_vm_raise_cstr(vm, "A call cannot wait for itself");

    t->scope = self;
    t->args = args;
    t->waits_for = on;

    if (on != NULL)
        on->is_awaited = true;

    // Already there, so it only lets the others go first
    if (on == NULL || on->state != MADI_TASK_PENDING)
        vec_ptr_push(READY, t);

    return next(vm);
}

// For reading a variable that has the call. It gets the value of that one, even if there's another by then
madi_scope_t *
madi_task_pause_read(madi_vm_t *vm, madi_scope_t *self, madi_obj_t *check, madi_str_t *name, madi_task_t *on) {
    madi_task_t *t = current(vm);

    t->check = check;
    t->name = name;
    return madi_task_pause(vm, self, NULL, on);
}

// A call belongs to the function around it, the one that return would leave
static madi_scope_t *find_owner(madi_scope_t *self) {
    madi_scope_t *f = self->scope;

    while (f != NULL && f->func != NULL && !CHKOPT(MADI_FUNC(f->func)->cf.opts, MADI_FUNCOASSIGNED))
        f = f->parent;

    return f == NULL || f->is_finished ? NULL : f;
}

// The caller goes on once the new one waits or is done
static madi_task_t *start(madi_vm_t *vm, madi_scope_t *self, madi_scope_t *args, madi_obj_t *group) {
    madi_task_t *caller = current(vm), *t = new_task(vm);

    // What the call returns to, which has nothing to run
    madi_scope_t *base = MADI_SCOPE(madi_obj_alloc(vm->t_scope));

    base->type = MADI_SCOPETYPE_RETURN;
    base->scope = base;
    base->receiver = MADI_OBJ(base);
    base->caller = self;
    madi_scope_stay_in(base, self);
    base->current = self->current;
    base->world = self->world;
    args->caller = args->returnto = base;

    // The next call would use it again otherwise
    for (madi_scope_t *s = self; s != NULL; s = s->returnto) {
        if (s->child == args)
            s->child = NULL;
    }

    madi_obj_add_ref(MADI_OBJ(base), MADI_OBJ(args));
    madi_obj_add_ref(MADI_OBJ(base), MADI_OBJ(self));
    t->group = group != NULL ? group : caller->group;
    t->scope = base;
    vec_ptr_push(TASKS, t);
    madi_scope_stack_push(self, madi_task_to_func(vm, t));
    caller->scope = self;
    caller->waits_for = NULL;
    caller->args = NULL;
    vec_ptr_insert(READY, 0, caller);
    return t;
}

// Runs right away until it has to wait. Returns the scope that the call returns to
madi_scope_t *madi_task_start(madi_vm_t *vm, madi_scope_t *self, madi_scope_t *args) {
    madi_task_t *t = start(vm, self, args, NULL);

    vm->has_calls = true;
    vm->task = t;
    vm->switches++;
    t->owner = find_owner(self);

    if (t->owner != NULL) {
        t->owner->has_started = true;
        madi_obj_add_ref(MADI_OBJ(t), MADI_OBJ(t->owner));
    }

    return t->scope;
}

madi_scope_t *madi_task_end(madi_vm_t *vm, madi_scope_t *ended) {
    madi_task_t *t = vm->task;

    t->scope = NULL;
    settle(vm, t, MADI_TASK_DONE, madi_scope_stack_peek(ended));
    return next(vm);
}

madi_scope_t *madi_task_fail(madi_vm_t *vm) {
    vm->task->scope = NULL;
    vm->task->errscope = vm->errscope;
    settle(vm, vm->task, MADI_TASK_FAILED, vm->lasterr);
    return next(vm);
}

void madi_task_leave(madi_vm_t *vm) {
    if (vm->task != NULL && vm->task->is_main) {
        vm->task->state = MADI_TASK_DONE;
        vm->task->scope = NULL;
        drop(TASKS, vm->task);
    }

    vm->task = vm->rescue->task;
}

static void cancel(madi_vm_t *vm, madi_task_t *t) {
    madi_scope_t *scope = t->scope;

    if (t->state != MADI_TASK_PENDING)
        return;

    if (t->waits_for != NULL && t->waits_for->is_timer)
        drop(TASKS, t->waits_for);

    drop(READY, t);
    t->scope = NULL;
    settle(vm, t, MADI_TASK_CANCELLED, NULL);

    for (; scope != NULL; scope = scope->returnto)
        madi_task_cancel_started(vm, scope);
}

void madi_task_cancel_started(madi_vm_t *vm, madi_scope_t *scope) {
    if (scope->is_rescue)
        madi_task_cancel_started(vm, MADI_SCOPE(scope->receiver));

    if (!scope->has_started)
        return;

    scope->has_started = false;

    for (int i = 0; i < VEC_COUNT(TASKS); i++) {
        madi_task_t *t = MADI_TASK(vec_ptr_get(TASKS, i));

        if (t->owner == scope && !t->is_main) {
            if (t->state == MADI_TASK_PENDING)
                cancel(vm, t);
            else
                drop(TASKS, t);

            i = -1;
        }
    }
}

// Before a function ends. Returns NULL if nothing that it started is left
madi_scope_t *madi_task_wait_for_started(madi_vm_t *vm, madi_scope_t *ended) {
    madi_scope_t *owner = ended->is_rescue ? MADI_SCOPE(ended->receiver) : ended;
    madi_task_t *left = NULL;

    if (!owner->has_started)
        return NULL;

    for (int i = 0; i < VEC_COUNT(TASKS); i++) {
        madi_task_t *t = MADI_TASK(vec_ptr_get(TASKS, i));

        if (t->owner != owner || t->is_main || t->is_timer)
            continue;

        if (t->state == MADI_TASK_FAILED) {
            drop(TASKS, t);
            vm->currscope = ended;
            madi_vm_raise_from(vm, t->value, t->errscope);
        }

        if (t->state == MADI_TASK_PENDING && left == NULL)
            left = t;
    }

    if (left == NULL) {
        owner->has_started = false;
        return NULL;
    }

    madi_task_t *t = current(vm);

    t->scope = ended;
    t->is_ending = true;
    left->is_awaited = true;
    t->waits_for = left;
    return next(vm);
}

// ext map - funcs
static void wait_task(madi_obj_t *self, madi_scope_t *local) {
    if (TASK->state == MADI_TASK_DONE)
        RETURN(TASK->value);

    VM->wait_on = TASK;
}

static madi_obj_t *check_started(madi_obj_t *self) {
    madi_task_t *t = madi_task_of(self);

    if (t == NULL)
        madi_vm_raise_cstr(VM, "Only a call that was started with ~ has that");

    return MADI_OBJ(t);
}

static void cancel_f(madi_obj_t *self, madi_scope_t *local) {
    madi_task_t *t = MADI_TASK(check_started(self));

    if (t == VM->task || t->is_main)
        madi_vm_raise_cstr(VM, "Cannot cancel the call that's running");

    cancel(VM, t);
    RETURN(self);
}

static void doneP_f(madi_obj_t *self, madi_scope_t *local) {
    RETURN(MADI_TASK(check_started(self))->state != MADI_TASK_PENDING ? VM->t_true : VM->t_false);
}

static void finish_task_obj(madi_obj_t *self, madi_scope_t *local) {
    if (TASK->state == MADI_TASK_PENDING)
        settle(VM, TASK, MADI_TASK_DONE, ARG(0));

    RETURN(self);
}

// Goes on with one call of the group, and gives True. Without one that can go on, gives False
static void run_vm_obj(madi_obj_t *self, madi_scope_t *local) {
    madi_vm_t *vm = VM;

    for (int i = 0; i < VEC_COUNT(READY); i++) {
        madi_task_t *t = MADI_TASK(vec_ptr_get(READY, i));

        if (t->group != ARG(0) || !can_run(vm, t))
            continue;

        // Right behind it, so that nothing else gets in between
        vec_remove(READY, i);
        madi_task_t *me = current(vm);
        me->scope = local->caller;
        me->args = NULL;
        me->waits_for = madi_task_new_done(vm, vm->t_true);
        vec_ptr_insert(READY, 0, me);
        vec_ptr_insert(READY, 0, t);
        vm->is_switching = true;
        return;
    }

    for (int i = 0; i < VEC_COUNT(TASKS); i++) {
        madi_task_t *t = MADI_TASK(vec_ptr_get(TASKS, i));

        if (t->state == MADI_TASK_FAILED && t->owner == NULL && t->group == ARG(0)) {
            drop(TASKS, t);
            madi_vm_raise_from(vm, t->value, t->errscope);
        }
    }

    RETURN(vm->t_false);
}

// Starts a function that nobody waits for, in the group
static void start_in_vm_obj_f(madi_obj_t *self, madi_scope_t *local) {
    madi_vm_t *vm = VM;
    madi_lfunc_t *code = madi_func_check_link(ARG(1));
    madi_scope_t *caller = local->caller, *args = madi_scope_new(vm);

    args->type = MADI_SCOPETYPE_RETURN;
    args->scope = args;
    args->func = MADI_OBJ(code);
    args->receiver = MADI_OBJ(args);
    args->parent = code->scope;
    args->world = code->scope->world;
    args->self = code->scope->self;
    args->first = args->next = code->first;
    args->result = code->cf.result;
    madi_scope_enter(args, code->scope, MADI_FUNC(code));

    madi_task_t *t = start(vm, caller, args, ARG(0));

    t->scope = args;
    vec_ptr_insert(READY, 0, t);
    vm->is_switching = true;
}

static void new_later_vm(madi_obj_t *self, madi_scope_t *local) {
    RETURN(new_task(VM));
}

// Like the one before, but it's there by itself after a while
static void new_timer_vm_num(madi_obj_t *self, madi_scope_t *local) {
    RETURN(madi_task_new_timer(VM, fmin(fmax(CNUMBER(ARG(0)), 0), INT32_MAX)));
}

// The call belongs to the function that asks, as if that had started it
static void take_over_vm_obj_str(madi_obj_t *self, madi_scope_t *local) {
    madi_task_t *t = madi_task_of(ARG(0));

    if (t == NULL)
        madi_vm_raise_cstr(VM, "%s needs a call that was started with ~, as in ~load()", ARG(1));

    t->owner = find_owner(local->caller);

    if (t->owner != NULL) {
        t->owner->has_started = true;
        madi_obj_add_ref(MADI_OBJ(t), MADI_OBJ(t->owner));
    }

    RETURN(ARG(0));
}

void madi_task_lib_init(madi_vm_t *vm) {
    madi_obj_t *task = vm->t_task, *func = vm->t_func;

    // A call that was started is a function
    madi_obj_set_cfunc_madi(func, "done?", doneP_f, NULL);
    madi_obj_set_cfunc_madi(func, "cancel", cancel_f, NULL);

    madi_obj_set_cfunc_madi(task, "wait", wait_task, NULL);
    madi_obj_set_cfunc_madi(task, "finish!", finish_task_obj, vm->t_obj, NULL);
    madi_obj_set_cfunc_madi(vm->t_vm, "new later", new_later_vm, NULL);
    madi_obj_set_cfunc_madi(vm->t_vm, "new timer", new_timer_vm_num, vm->t_num, NULL);
    madi_obj_set_cfunc_madi(vm->t_vm, "take over", take_over_vm_obj_str, vm->t_obj, vm->t_str, NULL);
    madi_obj_set_cfunc_madi(vm->t_vm, "start in", start_in_vm_obj_f, vm->t_obj, vm->t_func, NULL);
    madi_obj_set_cfunc_madi(vm->t_vm, "run one of", run_vm_obj, vm->t_obj, NULL);
}
