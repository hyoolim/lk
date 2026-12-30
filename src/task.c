#include "task.h"
#include "lib.h"
#include <errno.h>
#include <math.h>
#include <time.h>
#define TASK (LK_TASK(self))
#define TASKS (&vm->tasks)
#define READY (&vm->ready)

static LK_OBJ_DEFMARKFUNC(mark_task) {
    mark(LK_OBJ(TASK->scope));
    mark(LK_OBJ(TASK->args));
    mark(LK_OBJ(TASK->owner));
    mark(LK_OBJ(TASK->errscope));
    mark(LK_OBJ(TASK->waits_for));
    mark(TASK->value);
    mark(TASK->check);
    mark(LK_OBJ(TASK->name));
    mark(TASK->group);

    // Those that wait for it can still go on
    if (TASK->is_awaited) {
        lk_vm_t *vm = VM;
        VEC_EACH_PTR(TASKS, i, v, if (LK_TASK(v)->waits_for == TASK) mark(LK_OBJ(v)));
    }
}

void lk_task_type_init(lk_vm_t *vm) {
    vm->t_task = lk_obj_alloc_type(vm->t_obj, sizeof(lk_task_t));
    lk_obj_set_mark_func(vm->t_task, mark_task);
    vec_ptr_init(TASKS);
    vec_ptr_init(READY);
}

// Not the ones that wait for something that nobody has anymore, like a session that was left in the middle
void lk_task_mark_all(lk_vm_t *vm, void (*mark)(lk_obj_t *)) {
    VEC_EACH_PTR(TASKS, i, v, {
        lk_task_t *t = LK_TASK(v);

        if (t->is_timer || t->is_main || (t->state == LK_TASK_FAILED && t->owner == NULL))
            mark(LK_OBJ(t));
    });
    VEC_EACH_PTR(READY, i, v, mark(v));
    mark(vm->t_task);
    mark(LK_OBJ(vm->task));
    mark(LK_OBJ(vm->wait_on));

    for (struct lk_rescue *r = vm->rescue; r != NULL; r = r->prev)
        mark(LK_OBJ(r->task));
}

void lk_task_mark_started(lk_scope_t *owner, void (*mark)(lk_obj_t *)) {
    lk_vm_t *vm = LK_VM(owner);
    VEC_EACH_PTR(TASKS, i, v, if (LK_TASK(v)->owner == owner) mark(LK_OBJ(v)));
}

void lk_task_forget_unmarked(lk_vm_t *vm) {
    int count = 0;

    VEC_EACH_PTR(TASKS, i, v, if (LK_OBJ(v)->o.mark.is_marked) vec_ptr_set(TASKS, count++, v));

    if (VEC_COUNT(TASKS) > count)
        vec_limit(TASKS, count);
}

static double now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

static lk_task_t *new_task(lk_vm_t *vm) {
    lk_task_t *t = LK_TASK(lk_obj_alloc(vm->t_task));
    t->state = LK_TASK_PENDING;
    return t;
}

lk_task_t *lk_task_new_done(lk_vm_t *vm, lk_obj_t *value) {
    lk_task_t *t = new_task(vm);
    t->state = LK_TASK_DONE;
    t->value = lk_obj_add_ref(LK_OBJ(t), value);
    return t;
}

lk_task_t *lk_task_new_timer(lk_vm_t *vm, double seconds) {
    lk_task_t *t = new_task(vm);
    t->is_timer = true;
    t->due = now() + seconds;
    vec_ptr_push(TASKS, t);
    return t;
}

static void drop(vec_t *list, lk_task_t *t) {
    for (int i = 0; i < VEC_COUNT(list); i++) {
        if (vec_ptr_get(list, i) == (void *)t) {
            vec_remove(list, i);
            return;
        }
    }
}

// Whoever waits for it goes on, in the order in which they were started
static void settle(lk_vm_t *vm, lk_task_t *t, int state, lk_obj_t *value) {
    t->state = state;
    t->value = value != NULL ? lk_obj_add_ref(LK_OBJ(t), value) : NULL;

    // An error stays until someone sees it
    if (state != LK_TASK_FAILED || t->is_timer)
        drop(TASKS, t);

    VEC_EACH_PTR(
        TASKS, i, v, if (LK_TASK(v)->waits_for == t && LK_TASK(v)->state == LK_TASK_PENDING) vec_ptr_push(READY, v););
}

static bool can_run(lk_vm_t *vm, lk_task_t *t) {
    return t->loop == NULL || t->loop == vm->rescue;
}

static lk_task_t *current(lk_vm_t *vm) {
    if (vm->task == NULL) {
        vm->task = new_task(vm);
        vm->task->is_main = true;
        vm->task->loop = vm->rescue;
        vec_ptr_push(TASKS, vm->task);
    }

    return vm->task;
}

// Gives what the task waited for to it, and returns the scope that goes on
static lk_scope_t *go_on(lk_vm_t *vm, lk_task_t *t) {
    lk_task_t *on = t->waits_for;
    lk_scope_t *scope = t->scope, *args = t->args;
    lk_obj_t *check = t->check;

    vm->switches++;
    vm->task = t;
    vm->currscope = scope;
    vm->currinstr = scope->current;
    t->waits_for = NULL;
    t->args = NULL;
    t->check = NULL;

    if (args != NULL)
        return lk_vm_send_again(vm, scope, args);

    if (t->is_ending) {
        t->is_ending = false;
        return scope;
    }

    if (on == NULL)
        return scope;

    if (on->state == LK_TASK_CANCELLED)
        lk_vm_raise_cstr(vm, "Cannot wait for a call that was cancelled");

    if (on->state == LK_TASK_FAILED) {
        drop(TASKS, on);
        lk_vm_raise_from(vm, on->value, on->errscope);
    }

    if (check != NULL && on->value != vm->t_nil && !lk_check_fits(on->value, check))
        lk_vm_raise_cstr(vm, "%s", lk_check_explain(vm, t->name, "", NULL, check, on->value));

    // The variable that it was read from, see lk_task_pause_read
    if (check != NULL && LK_OBJ_ISLIMIT(check)) {
        struct lk_slot *slot = lk_obj_getslot(scope->last_read.owner, scope->last_read.key);

        if (slot != NULL)
            lk_obj_keep_type(scope->last_read.owner, slot, on->value);
    }

    lk_scope_stack_push(scope, on->value);
    return scope;
}

static lk_scope_t *next(lk_vm_t *vm) {
    for (;;) {
        for (int i = 0; i < VEC_COUNT(READY); i++) {
            lk_task_t *t = LK_TASK(vec_ptr_get(READY, i));

            if (can_run(vm, t)) {
                vec_remove(READY, i);
                return go_on(vm, t);
            }
        }

        lk_task_t *timer = NULL;

        VEC_EACH_PTR(TASKS,
                     i,
                     v,
                     if (LK_TASK(v)->is_timer && (timer == NULL || LK_TASK(v)->due < timer->due)) timer = LK_TASK(v););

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

        settle(vm, timer, LK_TASK_DONE, vm->t_nil);
    }

    // Nothing is left that could wake anyone up
    VEC_EACH_PTR(TASKS, i, v, {
        lk_task_t *t = LK_TASK(v);

        if (t->is_main && t->loop == vm->rescue && t->state == LK_TASK_PENDING) {
            vm->task = t;
            vm->currscope = t->scope;
            vm->currinstr = t->scope->current;
            t->waits_for = NULL;
            t->args = NULL;
            t->is_ending = false;

            // Something else could still happen, but C has to finish first
            if (vm->rescue->prev != NULL)
                lk_vm_raise_cstr(vm,
                                 "Cannot wait for this in the value of a field, or in other code that C calls. "
                                 "Put it in a variable first");

            lk_vm_raise_cstr(vm, "This waits for something that can never happen");
        }
    });
    BUG("Nothing to go on with");
}

void lk_task_see(lk_vm_t *vm, lk_task_t *t) {
    drop(TASKS, t);
}

// A function that waits for the call, and gives what that gave
lk_obj_t *lk_task_to_func(lk_vm_t *vm, lk_task_t *t) {
    lk_obj_t *wait = lk_obj_get_value_by_cstr(vm->t_task, "wait");
    return LK_OBJ(lk_func_bind(LK_FUNC(wait), LK_OBJ(t)));
}

lk_task_t *lk_task_of(lk_obj_t *v) {
    if (!LK_OBJ_ISCFUNC(v) || LK_FUNC(v)->cf.bound == NULL || !LK_OBJ_ISTASK(LK_FUNC(v)->cf.bound))
        return NULL;

    return LK_TASK(LK_FUNC(v)->cf.bound);
}

// The value if it's a call that's done, or the same again
lk_obj_t *lk_task_get_value(lk_obj_t *v) {
    lk_task_t *t = v != NULL ? lk_task_of(v) : NULL;
    return t != NULL && t->state == LK_TASK_DONE ? t->value : v;
}

// Finds a call that isn't done in lists, maps and records. It gives up after very many, since
// they can be in themselves
static lk_task_t *find_inside(lk_obj_t *v, int depth, int *left) {
    lk_vm_t *vm;
    lk_task_t *found;

    if (v == NULL || depth > 100 || *left <= 0)
        return NULL;

    if ((found = lk_task_of(v)) != NULL)
        return found->state == LK_TASK_DONE ? find_inside(found->value, depth + 1, left) : found;

    vm = LK_VM(v);
    *left -= LK_OBJ_ISTYPE(v, vm->t_list) || LK_OBJ_ISTYPE(v, vm->t_map) || LK_OBJ_ISINSTANCE(v);

    if (LK_OBJ_ISTYPE(v, vm->t_list) && VEC_ISINIT(VEC(v))) {
        VEC_EACH_PTR(VEC(v), i, one, if ((found = find_inside(LK_OBJ(one), depth + 1, left)) != NULL) return found;);

    } else if (LK_OBJ_ISTYPE(v, vm->t_map)) {
        HT_EACH(QPHASH(v), i, {
            if ((found = find_inside(HT_ITEM_VALUE(lk_obj_t *, i), depth + 1, left)) != NULL)
                return found;
        });

    } else if (LK_OBJ_ISINSTANCE(v)) {
        struct lk_shape *shape = LK_RECORD(lk_obj_parent(v))->shape;

        for (int i = 0; i < shape->field_count; i++) {
            struct lk_slot *slot = lk_obj_getslot(v, LK_OBJ(shape->fields[i].name));

            if (slot != NULL && (found = find_inside(lk_obj_get_value_from_slot(v, slot), depth + 1, left)) != NULL)
                return found;
        }
    }

    return NULL;
}

lk_task_t *lk_task_find_inside(lk_obj_t *v) {
    int left = 1000000;
    return find_inside(v, 0, &left);
}

lk_scope_t *lk_task_next(lk_vm_t *vm) {
    return next(vm);
}

lk_scope_t *lk_task_pause(lk_vm_t *vm, lk_scope_t *self, lk_scope_t *args, lk_task_t *on) {
    lk_task_t *t = current(vm);

    if (on == t)
        lk_vm_raise_cstr(vm, "A call cannot wait for itself");

    t->scope = self;
    t->args = args;
    t->waits_for = on;

    if (on != NULL)
        on->is_awaited = true;

    // Already there, so it only lets the others go first
    if (on == NULL || on->state != LK_TASK_PENDING)
        vec_ptr_push(READY, t);

    return next(vm);
}

// For reading a variable that has the call. It gets the value of that one, even if there's another by then
lk_scope_t *lk_task_pause_read(lk_vm_t *vm, lk_scope_t *self, lk_obj_t *check, lk_str_t *name, lk_task_t *on) {
    lk_task_t *t = current(vm);

    t->check = check;
    t->name = name;
    return lk_task_pause(vm, self, NULL, on);
}

// A call belongs to the function around it, the one that return would leave
static lk_scope_t *find_owner(lk_scope_t *self) {
    lk_scope_t *f = self->scope;

    while (f != NULL && f->func != NULL && !CHKOPT(LK_FUNC(f->func)->cf.opts, LK_FUNCOASSIGNED))
        f = f->parent;

    return f == NULL || f->is_finished ? NULL : f;
}

// The caller goes on once the new one waits or is done
static lk_task_t *start(lk_vm_t *vm, lk_scope_t *self, lk_scope_t *args, lk_obj_t *group) {
    lk_task_t *caller = current(vm), *t = new_task(vm);

    // What the call returns to, which has nothing to run
    lk_scope_t *base = LK_SCOPE(lk_obj_alloc(vm->t_scope));

    base->type = LK_SCOPETYPE_RETURN;
    base->scope = base;
    base->receiver = LK_OBJ(base);
    base->caller = self;
    lk_scope_stay_in(base, self);
    base->current = self->current;
    base->world = self->world;
    args->caller = args->returnto = base;

    // The next call would use it again otherwise
    for (lk_scope_t *s = self; s != NULL; s = s->returnto) {
        if (s->child == args)
            s->child = NULL;
    }

    lk_obj_add_ref(LK_OBJ(base), LK_OBJ(args));
    lk_obj_add_ref(LK_OBJ(base), LK_OBJ(self));
    t->group = group != NULL ? group : caller->group;
    t->scope = base;
    vec_ptr_push(TASKS, t);
    lk_scope_stack_push(self, lk_task_to_func(vm, t));
    caller->scope = self;
    caller->waits_for = NULL;
    caller->args = NULL;
    vec_ptr_insert(READY, 0, caller);
    return t;
}

// Runs right away until it has to wait. Returns the scope that the call returns to
lk_scope_t *lk_task_start(lk_vm_t *vm, lk_scope_t *self, lk_scope_t *args) {
    lk_task_t *t = start(vm, self, args, NULL);

    vm->has_calls = true;
    vm->task = t;
    vm->switches++;
    t->owner = find_owner(self);

    if (t->owner != NULL) {
        t->owner->has_started = true;
        lk_obj_add_ref(LK_OBJ(t), LK_OBJ(t->owner));
    }

    return t->scope;
}

lk_scope_t *lk_task_end(lk_vm_t *vm, lk_scope_t *ended) {
    lk_task_t *t = vm->task;

    t->scope = NULL;
    settle(vm, t, LK_TASK_DONE, lk_scope_stack_peek(ended));
    return next(vm);
}

lk_scope_t *lk_task_fail(lk_vm_t *vm) {
    vm->task->scope = NULL;
    vm->task->errscope = vm->errscope;
    settle(vm, vm->task, LK_TASK_FAILED, vm->lasterr);
    return next(vm);
}

void lk_task_leave(lk_vm_t *vm) {
    if (vm->task != NULL && vm->task->is_main) {
        vm->task->state = LK_TASK_DONE;
        vm->task->scope = NULL;
        drop(TASKS, vm->task);
    }

    vm->task = vm->rescue->task;
}

static void cancel(lk_vm_t *vm, lk_task_t *t) {
    lk_scope_t *scope = t->scope;

    if (t->state != LK_TASK_PENDING)
        return;

    if (t->waits_for != NULL && t->waits_for->is_timer)
        drop(TASKS, t->waits_for);

    drop(READY, t);
    t->scope = NULL;
    settle(vm, t, LK_TASK_CANCELLED, NULL);

    for (; scope != NULL; scope = scope->returnto)
        lk_task_cancel_started(vm, scope);
}

void lk_task_cancel_started(lk_vm_t *vm, lk_scope_t *scope) {
    if (scope->is_rescue)
        lk_task_cancel_started(vm, LK_SCOPE(scope->receiver));

    if (!scope->has_started)
        return;

    scope->has_started = false;

    for (int i = 0; i < VEC_COUNT(TASKS); i++) {
        lk_task_t *t = LK_TASK(vec_ptr_get(TASKS, i));

        if (t->owner == scope && !t->is_main) {
            if (t->state == LK_TASK_PENDING)
                cancel(vm, t);
            else
                drop(TASKS, t);

            i = -1;
        }
    }
}

// Before a function ends. Returns NULL if nothing that it started is left
lk_scope_t *lk_task_wait_for_started(lk_vm_t *vm, lk_scope_t *ended) {
    lk_scope_t *owner = ended->is_rescue ? LK_SCOPE(ended->receiver) : ended;
    lk_task_t *left = NULL;

    if (!owner->has_started)
        return NULL;

    for (int i = 0; i < VEC_COUNT(TASKS); i++) {
        lk_task_t *t = LK_TASK(vec_ptr_get(TASKS, i));

        if (t->owner != owner || t->is_main || t->is_timer)
            continue;

        if (t->state == LK_TASK_FAILED) {
            drop(TASKS, t);
            vm->currscope = ended;
            lk_vm_raise_from(vm, t->value, t->errscope);
        }

        if (t->state == LK_TASK_PENDING && left == NULL)
            left = t;
    }

    if (left == NULL) {
        owner->has_started = false;
        return NULL;
    }

    lk_task_t *t = current(vm);

    t->scope = ended;
    t->is_ending = true;
    left->is_awaited = true;
    t->waits_for = left;
    return next(vm);
}

// ext map - funcs
static void wait_task(lk_obj_t *self, lk_scope_t *local) {
    if (TASK->state == LK_TASK_DONE)
        RETURN(TASK->value);

    VM->wait_on = TASK;
}

static lk_obj_t *check_started(lk_obj_t *self) {
    lk_task_t *t = lk_task_of(self);

    if (t == NULL)
        lk_vm_raise_cstr(VM, "Only a call that was started with ~ has that");

    return LK_OBJ(t);
}

static void cancel_f(lk_obj_t *self, lk_scope_t *local) {
    lk_task_t *t = LK_TASK(check_started(self));

    if (t == VM->task || t->is_main)
        lk_vm_raise_cstr(VM, "Cannot cancel the call that's running");

    cancel(VM, t);
    RETURN(self);
}

static void doneP_f(lk_obj_t *self, lk_scope_t *local) {
    RETURN(LK_TASK(check_started(self))->state != LK_TASK_PENDING ? VM->t_true : VM->t_false);
}

static void finish_task_obj(lk_obj_t *self, lk_scope_t *local) {
    if (TASK->state == LK_TASK_PENDING)
        settle(VM, TASK, LK_TASK_DONE, ARG(0));

    RETURN(self);
}

// Goes on with one call of the group, and gives True. Without one that can go on, gives False
static void run_vm_obj(lk_obj_t *self, lk_scope_t *local) {
    lk_vm_t *vm = VM;

    for (int i = 0; i < VEC_COUNT(READY); i++) {
        lk_task_t *t = LK_TASK(vec_ptr_get(READY, i));

        if (t->group != ARG(0) || !can_run(vm, t))
            continue;

        // Right behind it, so that nothing else gets in between
        vec_remove(READY, i);
        lk_task_t *me = current(vm);
        me->scope = local->caller;
        me->args = NULL;
        me->waits_for = lk_task_new_done(vm, vm->t_true);
        vec_ptr_insert(READY, 0, me);
        vec_ptr_insert(READY, 0, t);
        vm->is_switching = true;
        return;
    }

    for (int i = 0; i < VEC_COUNT(TASKS); i++) {
        lk_task_t *t = LK_TASK(vec_ptr_get(TASKS, i));

        if (t->state == LK_TASK_FAILED && t->owner == NULL && t->group == ARG(0)) {
            drop(TASKS, t);
            lk_vm_raise_from(vm, t->value, t->errscope);
        }
    }

    RETURN(vm->t_false);
}

// Starts a function that nobody waits for, in the group
static void start_in_vm_obj_f(lk_obj_t *self, lk_scope_t *local) {
    lk_vm_t *vm = VM;
    lk_lfunc_t *code = lk_func_check_link(ARG(1));
    lk_scope_t *caller = local->caller, *args = lk_scope_new(vm);

    args->type = LK_SCOPETYPE_RETURN;
    args->scope = args;
    args->func = LK_OBJ(code);
    args->receiver = LK_OBJ(args);
    args->parent = code->scope;
    args->world = code->scope->world;
    args->self = code->scope->self;
    args->first = args->next = code->first;
    args->result = code->cf.result;
    lk_scope_enter(args, code->scope, LK_FUNC(code));

    lk_task_t *t = start(vm, caller, args, ARG(0));

    t->scope = args;
    vec_ptr_insert(READY, 0, t);
    vm->is_switching = true;
}

static void new_later_vm(lk_obj_t *self, lk_scope_t *local) {
    RETURN(new_task(VM));
}

// Like the one before, but it's there by itself after a while
static void new_timer_vm_num(lk_obj_t *self, lk_scope_t *local) {
    RETURN(lk_task_new_timer(VM, fmin(fmax(CNUMBER(ARG(0)), 0), INT32_MAX)));
}

// The call belongs to the function that asks, as if that had started it
static void take_over_vm_obj_str(lk_obj_t *self, lk_scope_t *local) {
    lk_task_t *t = lk_task_of(ARG(0));

    if (t == NULL)
        lk_vm_raise_cstr(VM, "%s needs a call that was started with ~, as in ~load()", ARG(1));

    t->owner = find_owner(local->caller);

    if (t->owner != NULL) {
        t->owner->has_started = true;
        lk_obj_add_ref(LK_OBJ(t), LK_OBJ(t->owner));
    }

    RETURN(ARG(0));
}

void lk_task_lib_init(lk_vm_t *vm) {
    lk_obj_t *task = vm->t_task, *func = vm->t_func;

    // A call that was started is a function
    lk_obj_set_cfunc_lk(func, "done?", doneP_f, NULL);
    lk_obj_set_cfunc_lk(func, "cancel", cancel_f, NULL);

    lk_obj_set_cfunc_lk(task, "wait", wait_task, NULL);
    lk_obj_set_cfunc_lk(task, "finish!", finish_task_obj, vm->t_obj, NULL);
    lk_obj_set_cfunc_lk(vm->t_vm, "new later", new_later_vm, NULL);
    lk_obj_set_cfunc_lk(vm->t_vm, "new timer", new_timer_vm_num, vm->t_num, NULL);
    lk_obj_set_cfunc_lk(vm->t_vm, "take over", take_over_vm_obj_str, vm->t_obj, vm->t_str, NULL);
    lk_obj_set_cfunc_lk(vm->t_vm, "start in", start_in_vm_obj_f, vm->t_obj, vm->t_func, NULL);
    lk_obj_set_cfunc_lk(vm->t_vm, "run one of", run_vm_obj, vm->t_obj, NULL);
}
