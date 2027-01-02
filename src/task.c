#include "task.h"
#include "lib.h"
#include <errno.h>
#include <math.h>
#include <poll.h>
#include <time.h>
#define TASK (MADI_TASK(self))
#define TASKS (&vm->tasks)
#define READY (&vm->ready)

static MADI_OBJ_DEF_MARK_FUNC(mark_task) {
    mark(MADI_OBJ(TASK->scope));
    mark(MADI_OBJ(TASK->args));
    mark(MADI_OBJ(TASK->owner));
    mark(MADI_OBJ(TASK->err_scope));
    mark(MADI_OBJ(TASK->waits_for));
    mark(TASK->value);
    mark(TASK->check);
    mark(MADI_OBJ(TASK->name));
    mark(TASK->group);

    // Those that wait for it can still go on
    if (TASK->is_awaited) {
        madi_vm_t *vm = MADI_VM;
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
    madi_isolate_mark_calls(vm, mark);

    for (struct madi_rescue *r = vm->rescue; r != NULL; r = r->prev)
        mark(MADI_OBJ(r->task));
}

void madi_task_mark_started(madi_scope_t *owner, void (*mark)(madi_obj_t *)) {
    madi_vm_t *vm = MADI_VM_OF(owner);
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

madi_task_t *madi_task_new(madi_vm_t *vm) {
    madi_task_t *t = MADI_TASK(madi_obj_alloc(vm->t_task));
    t->state = MADI_TASK_PENDING;
    t->fd = -1;
    return t;
}

madi_task_t *madi_task_new_done(madi_vm_t *vm, madi_obj_t *value) {
    madi_task_t *t = madi_task_new(vm);
    t->state = MADI_TASK_DONE;
    t->value = madi_obj_add_ref(MADI_OBJ(t), value);
    return t;
}

madi_task_t *madi_task_new_timer(madi_vm_t *vm, double seconds) {
    madi_task_t *t = madi_task_new(vm);
    t->is_timer = true;
    t->due = now() + seconds;
    vec_ptr_push(TASKS, t);
    return t;
}

// Done once something can be read from the file, or written to it. Gives True then, or False after so many seconds. The
// end of the file counts too
madi_task_t *madi_task_new_watch(madi_vm_t *vm, int fd, short events, double seconds) {
    madi_task_t *t = madi_task_new_timer(vm, fmin(fmax(seconds, 0), INT32_MAX));
    t->fd = fd;
    t->events = events;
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
void madi_task_settle(madi_vm_t *vm, madi_task_t *t, int state, madi_obj_t *value) {
    MADI_OBJ_NOTE_CHANGE(vm, MADI_OBJ(t));
    t->state = state;

    if (t->watched != 0)
        madi_overlap_end_call(vm, t);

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
        vm->task = madi_task_new(vm);
        vm->task->is_main = true;
        vm->task->loop = vm->rescue;
        vec_ptr_push(TASKS, vm->task);
    }

    return vm->task;
}

// Gives what the task waited for to it, and returns the scope that goes on
static madi_scope_t *go_on(madi_vm_t *vm, madi_task_t *t) {
    if (t->has_to_stop) {
        t->has_to_stop = false;
        vm->switches++;
        vm->task = t;
        vm->current_scope = t->scope;
        vm->current_instr = t->scope->current;
        vm->is_stopping = true;
        madi_vm_raise_cstr(vm, "Cancelled");
    }

    madi_task_t *on = t->waits_for;
    madi_scope_t *scope = t->scope, *args = t->args;
    madi_obj_t *check = t->check;

    vm->switches++;
    vm->task = t;
    vm->current_scope = scope;
    vm->current_instr = scope->current;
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
        madi_vm_raise_from(vm, on->value, on->err_scope);
    }

    if (check != NULL && on->value != vm->t_nil && !madi_check_fits(on->value, check))
        madi_vm_raise_cstr(vm, "%s", madi_check_explain(vm, t->name, "", NULL, check, on->value));

    // The variable that it was read from, see madi_task_pause_read
    if (check != NULL && MADI_OBJ_IS_LIMIT(check)) {
        struct madi_slot *slot = madi_obj_get_slot(scope->last_read.owner, scope->last_read.key);

        if (slot != NULL)
            madi_obj_keep_type(scope->last_read.owner, slot, on->value);
    }

    madi_scope_stack_push(scope, on->value);
    return scope;
}

// Waits for the next timer, for one of the files, or for messages from another thread. Returns false if nothing can
// happen anymore. Gives the timer that's done, or NULL for a message
static bool wait_for_timer(madi_vm_t *vm, madi_task_t **done) {
    int inbox = madi_isolate_get_file(vm);

    *done = NULL;

    for (;;) {
        madi_task_t *timer = NULL;
        nfds_t count = inbox >= 0;

        VEC_EACH_PTR(TASKS, i, v, {
            if (MADI_TASK(v)->is_timer) {
                if (timer == NULL || MADI_TASK(v)->due < timer->due)
                    timer = MADI_TASK(v);

                count += MADI_TASK(v)->fd >= 0;
            }
        });

        if (timer == NULL && inbox < 0)
            return false;

        double left = timer != NULL ? fmax(timer->due - now(), 0) : INT32_MAX;

        if (left > 0)
            fflush(stdout);

        if (count == 0) {
            struct timespec t = {.tv_sec = (time_t)left};
            t.tv_nsec = (long)((left - (double)t.tv_sec) * 1e9);

            while (nanosleep(&t, &t) == -1 && errno == EINTR) {
            }

            *done = timer;
            return true;
        }

        struct pollfd *files = mem_alloc(sizeof(struct pollfd) * count);
        madi_task_t *ready = NULL;
        nfds_t at = 0;

        VEC_EACH_PTR(TASKS, i, v, {
            madi_task_t *t = MADI_TASK(v);

            if (t->is_timer && t->fd >= 0) {
                files[at].fd = t->fd;
                files[at].events = t->events;
                files[at++].revents = 0;
            }
        });

        if (inbox >= 0)
            files[at] = (struct pollfd){.fd = inbox, .events = POLLIN};

        // Up to a day at once, since it takes thousandths of a second in an int. Rounds up, so as not to be too early
        int found = poll(files, count, (int)ceil(fmin(left, 86400) * 1000));

        at = 0;
        VEC_EACH_PTR(TASKS, i, v, {
            madi_task_t *t = MADI_TASK(v);

            if (t->is_timer && t->fd >= 0 && files[at++].revents != 0 && found > 0 && ready == NULL)
                ready = t;
        });

        bool has_messages = inbox >= 0 && found > 0 && files[at].revents != 0;

        mem_free(files);

        if (ready != NULL) {
            ready->is_ready = true;
            *done = ready;
            return true;
        }

        if (has_messages)
            return true;

        if (timer != NULL && timer->due <= now()) {
            *done = timer;
            return true;
        }
    }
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

        if (madi_isolate_read_messages(vm))
            continue;

        madi_task_t *timer;

        if (!wait_for_timer(vm, &timer))
            break;

        if (timer != NULL)
            madi_task_settle(vm,
                             timer,
                             MADI_TASK_DONE,
                             timer->fd < 0     ? vm->t_nil
                             : timer->is_ready ? vm->t_true
                                               : vm->t_false);
    }

    // Nothing is left that could wake anyone up
    VEC_EACH_PTR(TASKS, i, v, {
        madi_task_t *t = MADI_TASK(v);

        if (t->is_main && t->loop == vm->rescue && t->state == MADI_TASK_PENDING) {
            vm->task = t;
            vm->current_scope = t->scope;
            vm->current_instr = t->scope->current;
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
    if (!MADI_OBJ_IS_CFUNC(v) || MADI_FUNC(v)->cf.bound == NULL || !MADI_OBJ_IS_TASK(MADI_FUNC(v)->cf.bound))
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

    vm = MADI_VM_OF(v);
    *left -= MADI_OBJ_IS_TYPE(v, vm->t_list) || MADI_OBJ_IS_TYPE(v, vm->t_map) || MADI_OBJ_IS_INSTANCE(v);

    if (MADI_OBJ_IS_TYPE(v, vm->t_list) && VEC_IS_INIT(MADI_SEQ_DATA(v))) {
        VEC_EACH_PTR(
            MADI_SEQ_DATA(v), i, one, if ((found = find_inside(MADI_OBJ(one), depth + 1, left)) != NULL) return found;);

    } else if (MADI_OBJ_IS_TYPE(v, vm->t_map)) {
        HT_EACH(MADI_MAP_DATA(v), i, {
            if ((found = find_inside(HT_ITEM_VALUE(madi_obj_t *, i), depth + 1, left)) != NULL)
                return found;
        });

    } else if (MADI_OBJ_IS_LENS(v)) {
        return find_inside(madi_record_get_whole(v), depth + 1, left);

    } else if (MADI_OBJ_IS_INSTANCE(v)) {
        struct madi_shape *shape = MADI_RECORD(madi_obj_parent(v))->shape;

        for (int i = 0; i < shape->field_count; i++) {
            struct madi_slot *slot = madi_obj_get_slot(v, MADI_OBJ(shape->fields[i].name));

            if (slot != NULL && (found = find_inside(madi_obj_get_value_from_slot(v, slot), depth + 1, left)) != NULL)
                return found;
        }

        madi_obj_t *more = MADI_RECORD(v)->more;

        if (more != NULL)
            MADI_SLOTS_EACH(more->o.slots, name, slot, {
                if ((found = find_inside(madi_obj_get_value_from_slot(more, slot), depth + 1, left)) != NULL)
                    return found;
            });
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

    if (t->watched != 0)
        madi_overlap_wait(vm, t);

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

    while (f != NULL && f->func != NULL && !MADI_HAS_OPTION(MADI_FUNC(f->func)->cf.opts, MADI_FUNC_IS_ASSIGNED))
        f = f->parent;

    return f == NULL || f->is_finished ? NULL : f;
}

// The caller goes on once the new one waits or is done
static madi_task_t *start(madi_vm_t *vm, madi_scope_t *self, madi_scope_t *args, madi_obj_t *group) {
    madi_task_t *caller = current(vm), *t = madi_task_new(vm);

    madi_overlap_start_call(vm, t, caller);

    // What the call returns to, which has nothing to run
    madi_scope_t *base = MADI_SCOPE(madi_obj_alloc(vm->t_scope));

    base->type = MADI_SCOPE_TYPE_RETURN;
    base->scope = base;
    base->receiver = MADI_OBJ(base);
    base->caller = self;
    madi_scope_stay_in(base, self);
    base->current = self->current;
    base->world = self->world;
    args->caller = args->return_to = base;

    // The next call would use it again otherwise
    for (madi_scope_t *s = self; s != NULL; s = s->return_to) {
        if (s->child == args)
            s->child = NULL;
    }

    madi_obj_add_ref(MADI_OBJ(base), MADI_OBJ(args));
    madi_obj_add_ref(MADI_OBJ(base), MADI_OBJ(self));
    t->group = group != NULL ? group : caller->group;
    t->serves = caller->serves;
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
    madi_task_settle(vm, t, MADI_TASK_DONE, madi_scope_stack_peek(ended));
    return next(vm);
}

madi_scope_t *madi_task_fail(madi_vm_t *vm) {
    vm->task->scope = NULL;

    if (vm->is_stopping) {
        bool has_error = vm->task->is_cleaning && vm->task->value != NULL && vm->task->serves == 0;

        vm->is_stopping = false;
        madi_task_settle(vm, vm->task, has_error ? MADI_TASK_FAILED : MADI_TASK_CANCELLED, vm->task->value);
        return next(vm);
    }

    vm->task->err_scope = vm->err_scope;
    madi_task_settle(vm, vm->task, MADI_TASK_FAILED, vm->last_err);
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

// For an error in a finally of a call that was cancelled. Whoever started that gets the first one
void madi_task_note_error(madi_vm_t *vm) {
    if (vm->task == NULL || !vm->task->is_cleaning || vm->task->value != NULL)
        return;

    vm->task->value = madi_obj_add_ref(MADI_OBJ(vm->task), vm->last_err);
    vm->task->err_scope = vm->err_scope;
}

// Whether the call, or one that it started, has a finally that still has to run
static bool has_finally(madi_vm_t *vm, madi_scope_t *scope) {
    for (; scope != NULL; scope = scope->return_to) {
        if (scope->ending != NULL)
            return true;

        madi_scope_t *owner = scope->is_rescue ? MADI_SCOPE(scope->receiver) : scope;

        if (owner->has_started)
            VEC_EACH_PTR(TASKS,
                         i,
                         v,
                         if (MADI_TASK(v)->owner == owner && !MADI_TASK(v)->is_main &&
                             has_finally(vm, MADI_TASK(v)->scope)) return true);
    }

    return false;
}

// Code in C is in the middle of it, so it can't go anywhere else
static bool is_in_c(madi_vm_t *vm, madi_task_t *t) {
    for (struct madi_rescue *r = vm->rescue; r != NULL; r = r->prev) {
        if (r->task == t)
            return true;
    }

    return vm->task == t;
}

// For everyone else it's over, but another one goes on with what's left
static void start_cleaning(madi_vm_t *vm, madi_task_t *t) {
    madi_task_t *left = madi_task_new(vm);
    madi_scope_t *scope = t->scope;

    left->scope = scope;
    left->owner = t->owner;
    left->group = t->group;
    left->serves = t->serves;
    left->loop = t->loop;
    left->is_cleaning = true;

    if (t->owner != NULL)
        madi_obj_add_ref(MADI_OBJ(left), MADI_OBJ(t->owner));

    while (scope != NULL && (scope->ending == NULL || !scope->ending->is_running))
        scope = scope->return_to;

    vec_ptr_push(TASKS, left);

    // It was in one already, which can go on until the end
    if (scope != NULL) {
        scope->ending->kind = MADI_ENDING_STOP;
        scope->ending->value = MADI_OBJ(madi_err_new(vm, vm->t_err, NULL));
        madi_obj_add_ref(MADI_OBJ(scope), scope->ending->value);
        scope->ending->target = NULL;
        left->args = t->args;
        left->waits_for = t->waits_for;
        left->check = t->check;
        left->name = t->name;
        left->is_ending = t->is_ending;
        VEC_EACH_PTR(READY, i, v, if (MADI_TASK(v) == t) vec_ptr_set(READY, i, left));
        t->waits_for = NULL;

    } else {
        left->has_to_stop = true;
        vec_ptr_insert(READY, 0, left);
    }
}

// Returns whether something of it is left to run
static bool cancel(madi_vm_t *vm, madi_task_t *t) {
    madi_scope_t *scope = t->scope;
    bool is_left = false;

    // One that's cleaning up is cancelled already
    if (t->state != MADI_TASK_PENDING || t->is_cleaning)
        return false;

    if (scope != NULL && has_finally(vm, scope) && !is_in_c(vm, t)) {
        start_cleaning(vm, t);
        scope = NULL;
        is_left = true;
    }

    if (t->waits_for != NULL && t->waits_for->is_timer)
        drop(TASKS, t->waits_for);

    if (t->waits_for != NULL && t->waits_for->call != 0)
        madi_isolate_cancel(vm, t->waits_for);

    drop(READY, t);
    t->scope = NULL;
    madi_task_settle(vm, t, MADI_TASK_CANCELLED, NULL);

    for (; scope != NULL; scope = scope->return_to)
        madi_task_cancel_started(vm, scope);

    return is_left;
}

bool madi_task_has_started(madi_scope_t *scope) {
    return (scope->is_rescue ? MADI_SCOPE(scope->receiver) : scope)->has_started;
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
            if (t->state == MADI_TASK_PENDING && t->is_cleaning) {
                scope->has_started = true;
                continue;
            }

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
            vm->current_scope = ended;
            madi_vm_raise_from(vm, t->value, t->err_scope);
        }

        if (t->state == MADI_TASK_PENDING && left == NULL)
            left = t;
    }

    if (left == NULL) {
        owner->has_started = false;
        return NULL;
    }

    madi_task_t *t = current(vm);

    if (t->watched != 0)
        madi_overlap_wait(vm, t);

    t->scope = ended;
    t->is_ending = true;
    left->is_awaited = true;
    t->waits_for = left;
    return next(vm);
}

// ext map - funcs
static void wait_task(madi_obj_t *self, madi_scope_t *local) {
    if (TASK->state == MADI_TASK_DONE)
        MADI_RETURN(TASK->value);

    MADI_VM->wait_on = TASK;
}

static madi_obj_t *check_started(madi_obj_t *self) {
    madi_task_t *t = madi_task_of(self);

    if (t == NULL)
        madi_vm_raise_cstr(MADI_VM, "Only a call that was started with ~ has that");

    return MADI_OBJ(t);
}

static void cancel_f(madi_obj_t *self, madi_scope_t *local) {
    madi_task_t *t = MADI_TASK(check_started(self));

    if (t == MADI_VM->task || t->is_main)
        madi_vm_raise_cstr(MADI_VM, "Cannot cancel the call that's running");

    bool is_left = cancel(MADI_VM, t);

    // That goes on right away, until it has to wait for something
    if (is_left && VEC_COUNT(&MADI_VM->ready) > 0) {
        madi_task_t *me = current(MADI_VM);

        me->scope = local->caller;
        me->args = NULL;
        me->waits_for = NULL;
        vec_ptr_insert(&MADI_VM->ready, 1, me);
        MADI_VM->is_switching = true;
    }

    MADI_RETURN(self);
}

static void doneP_f(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(MADI_TASK(check_started(self))->state != MADI_TASK_PENDING ? MADI_VM->t_true : MADI_VM->t_false);
}

static void finish_task_obj(madi_obj_t *self, madi_scope_t *local) {
    if (TASK->state == MADI_TASK_PENDING)
        madi_task_settle(MADI_VM, TASK, MADI_TASK_DONE, MADI_ARG(0));

    MADI_RETURN(self);
}

// Takes the next call of the group that can go on
static madi_task_t *take_ready(madi_vm_t *vm, madi_obj_t *group) {
    for (int i = 0; i < VEC_COUNT(READY); i++) {
        madi_task_t *t = MADI_TASK(vec_ptr_get(READY, i));

        if (t->group == group && can_run(vm, t)) {
            vec_remove(READY, i);
            return t;
        }
    }

    return NULL;
}

// Goes on with one call of the group, and gives True. Without one that can go on, gives False
static void run_vm_obj(madi_obj_t *self, madi_scope_t *local) {
    madi_vm_t *vm = MADI_VM;
    madi_task_t *t = take_ready(vm, MADI_ARG(0));

    // A step isn't over before its isolates are done
    while (t == NULL && madi_isolate_wait(vm))
        t = take_ready(vm, MADI_ARG(0));

    if (t != NULL) {
        // Right behind it, so that nothing else gets in between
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

        if (t->state == MADI_TASK_FAILED && t->owner == NULL && t->group == MADI_ARG(0)) {
            drop(TASKS, t);
            madi_vm_raise_from(vm, t->value, t->err_scope);
        }
    }

    MADI_RETURN(vm->t_false);
}

// Starts a function that nobody waits for, in the group
static void start_in_vm_obj_f(madi_obj_t *self, madi_scope_t *local) {
    madi_vm_t *vm = MADI_VM;
    madi_lfunc_t *code = madi_func_check_madi_code(MADI_ARG(1));
    madi_scope_t *caller = local->caller, *args = madi_scope_new(vm);

    args->type = MADI_SCOPE_TYPE_RETURN;
    args->scope = args;
    args->func = MADI_OBJ(code);
    args->receiver = MADI_OBJ(args);
    args->parent = code->scope;
    args->world = code->scope->world;
    args->self = code->scope->self;
    args->first = args->next = code->first;
    args->result = code->cf.result;
    madi_scope_enter(args, code->scope, MADI_FUNC(code));

    madi_task_t *t = start(vm, caller, args, MADI_ARG(0));

    t->scope = args;
    vec_ptr_insert(READY, 0, t);
    vm->is_switching = true;
}

static void new_later_vm(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(madi_task_new(MADI_VM));
}

// Like the one before, but it's there by itself after a while
static void new_timer_vm_num(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(madi_task_new_timer(MADI_VM, fmin(fmax(MADI_NUM_TO_DOUBLE(MADI_ARG(0)), 0), INT32_MAX)));
}

// The call belongs to the function that asks, as if that had started it
static void take_over_vm_obj_str(madi_obj_t *self, madi_scope_t *local) {
    madi_task_t *t = madi_task_of(MADI_ARG(0));

    if (t == NULL)
        madi_vm_raise_cstr(MADI_VM, "%s needs a call that was started with ~, as in ~load()", MADI_ARG(1));

    t->owner = find_owner(local->caller);

    if (t->owner != NULL) {
        t->owner->has_started = true;
        madi_obj_add_ref(MADI_OBJ(t), MADI_OBJ(t->owner));
    }

    MADI_RETURN(MADI_ARG(0));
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
