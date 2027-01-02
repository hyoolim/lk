// Keeps what each variable was on every line that ran. VirtualMachine's watch turns it on, and WhatRan in
// stdlib/what_ran.madi turns the events into something to read.
//
// While it's on, the loop in run (vm.c) does everything itself, without compact steps and without doing calls at once.
// It says when a statement starts and when a scope ends. That can't change what the program does, so this only reads
// variables and never calls anything.
//
// An event is a list, with one for each call of a function and one for each statement:
//
//   0 is_call  1 line  2 where  3 inside  4 before  5 after  6 result  7 is_done  8 is_named
//
// where tells statements on the same line apart. inside is the number of the call that a statement is in, or of the
// statement that a call came from, or -1. before has the variables in the statement as it started, or the arguments of
// a call: a name, its line and its value as text, and then the next one. after only has the ones that changed. is_named
// is for calls of a function with a name, and not of a block.
#include "watch.h"
#include "lib.h"
#include "task.h"

enum {
    MAX_NAMES = 20,
    MAX_TEXT = 160, // Of a value. The middle of longer ones is left out
    MAX_TIMES = 200 // How often the same statement is kept
};

enum { IS_CALL, LINE, WHERE, INSIDE, BEFORE, AFTER, RESULT, IS_DONE, IS_NAMED };

#define EVENT_AT(event, at) (VEC_AT_PTR(MADI_SEQ_DATA(event), at))

static inline madi_obj_t *new_int(madi_vm_t *vm, long n) {
    return MADI_OBJ(madi_num_new_from_int(vm, n));
}

// info
bool madi_watch_has_code(madi_vm_t *vm, madi_instr_t *instr) {
    return instr != NULL && instr->rsrc != NULL &&
           (instr->rsrc == vm->watch.rsrc || VEC_EQ(MADI_SEQ_DATA(instr->rsrc), MADI_SEQ_DATA(vm->watch.rsrc)));
}

// An event of now, or NULL. The first number is for what isn't kept, since the same ran often enough
static madi_list_t *get_event(madi_vm_t *vm, long number) {
    return number > vm->watch.first ? MADI_LIST(EVENT_AT(vm->watch.events, number - vm->watch.first - 1)) : NULL;
}

// Text that's not too long, with the start and the end of it
static madi_obj_t *shorten(madi_obj_t *text) {
    int length = text_length(MADI_SEQ_DATA(text));

    if (length <= MAX_TEXT)
        return text;

    madi_vm_t *vm = MADI_VM_OF(text);
    madi_str_t *end = madi_str_new_from_darray(vm, MADI_SEQ_DATA(text)),
               *result = madi_str_new_from_darray(vm, MADI_SEQ_DATA(text));

    text_slice(MADI_SEQ_DATA(end), length - MAX_TEXT / 4, MAX_TEXT / 4);
    text_slice(MADI_SEQ_DATA(result), 0, MAX_TEXT - MAX_TEXT / 4 - 5);
    vec_concat(MADI_SEQ_DATA(result), MADI_SEQ_DATA(madi_str_new_from_cstr(vm, " ... ")));
    vec_concat(MADI_SEQ_DATA(result), MADI_SEQ_DATA(end));
    return MADI_OBJ(result);
}

// A variable as text, or NULL if there's none, or if it's a function, a type or from the library
static madi_obj_t *read_variable(madi_scope_t *scope, madi_obj_t *name, bool is_self) {
    madi_vm_t *vm = MADI_VM_OF(scope);
    madi_obj_t *owner = is_self ? scope->self : NULL;
    struct madi_slot *slot = is_self ? (owner != NULL ? madi_obj_get_slot(owner, name) : NULL)
                                     : madi_obj_find_slot(MADI_OBJ(scope), name, true, &owner);

    if (slot == NULL || (!is_self && (!MADI_OBJ_IS_SCOPE(owner) || owner == MADI_OBJ(vm->global) ||
                                      owner == MADI_OBJ(vm->core) || MADI_SCOPE(owner)->origin != MADI_ORIGIN_PROGRAM)))
        return NULL;

    madi_obj_t *v = madi_task_get_value(madi_obj_get_value_from_slot(owner, slot));

    if (madi_task_of(v) != NULL)
        return MADI_OBJ(madi_str_new_from_cstr(vm, "not there yet"));

    if (MADI_OBJ_IS_FUNC(v) || MADI_OBJ_IS_DECLARED(v) || MADI_OBJ_IS_LIMIT(v) || madi_scope_is_module(v) ||
        (v->o.slots != NULL && !MADI_OBJ_IS_INSTANCE(v) && madi_obj_get_slot(v, MADI_OBJ(vm->str_class)) != NULL))
        return NULL;

    return MADI_OBJ(madi_show_readable(v));
}

// update
static void add_name(madi_scope_t *scope, madi_list_t *to, madi_instr_t *at, madi_obj_t *name, bool is_self) {
    madi_vm_t *vm = MADI_VM_OF(scope);
    vec_t *all = MADI_SEQ_DATA(to);

    if (VEC_COUNT(all) >= MAX_NAMES * 3)
        return;

    if (is_self) {
        madi_str_t *with_dot = madi_str_new_from_cstr(vm, ".");

        vec_concat(MADI_SEQ_DATA(with_dot), MADI_SEQ_DATA(name));
        name = MADI_OBJ(with_dot);
    }

    for (int i = 0; i < VEC_COUNT(all); i += 3) {
        if (VEC_EQ(MADI_SEQ_DATA(VEC_AT_PTR(all, i)), MADI_SEQ_DATA(name)))
            return;
    }

    // The rest in [a, others...] := list
    if (!is_self && vec_str_get(MADI_SEQ_DATA(name), -1) == '.') {
        name = madi_obj_clone(name);
        vec_limit(MADI_SEQ_DATA(name), -3);
    }

    // Nil is for one that isn't there yet
    vec_ptr_push(all, name);
    vec_ptr_push(all, new_int(vm, at->line));
    vec_ptr_push(all, vm->t_nil);
}

// Finds the names in a statement, without those in its blocks, which have statements of their own
static void add_names(madi_scope_t *scope, madi_list_t *to, madi_instr_t *first, madi_instr_t *end) {
    for (madi_instr_t *i = first; i != end && i != NULL; i = i->next) {
        bool is_self = i->type == MADI_INSTR_TYPE_SELF_MSG;

        if (i->type == MADI_INSTR_TYPE_APPLY || i->type == MADI_INSTR_TYPE_LIST)
            add_names(scope, to, MADI_INSTR(i->v), NULL);

        if (!is_self && i->type != MADI_INSTR_TYPE_SCOPE_MSG)
            continue;

        enum madi_name_kind kind = madi_instr_get_name_kind(i);
        madi_instr_t *arg =
            MADI_HAS_OPTION(i->opts, MADI_INSTR_HAS_MSG_ARGS) && i->next != NULL ? MADI_INSTR(i->next->v) : NULL;

        // [a, b] := list
        if (arg != NULL && arg->type == MADI_INSTR_TYPE_FUNC && vec_str_cmp_cstr(MADI_SEQ_DATA(i->v), "[]:=") == 0)
            add_names(scope, to, MADI_LFUNC(arg->v)->cf.sig_def, NULL);

        else if (kind != MADI_NAME_KIND_ASSIGN && kind != MADI_NAME_KIND_DEFINE)
            add_name(scope, to, i, i->v, is_self);

        else if (arg != NULL && arg->type == MADI_INSTR_TYPE_STR)
            add_name(scope, to, arg, arg->v, is_self);
    }
}

// Puts in what the variables are by now. Those that aren't any are left out, except for new ones
static void read_all(madi_scope_t *scope, madi_list_t *names) {
    vec_t *all = MADI_SEQ_DATA(names);

    for (int i = 0; i < VEC_COUNT(all); i += 3) {
        madi_obj_t *name = VEC_AT_PTR(all, i);
        bool is_self = vec_str_get(MADI_SEQ_DATA(name), 0) == '.';

        if (is_self) {
            name = MADI_OBJ(madi_str_new_from_darray(MADI_VM_OF(scope), MADI_SEQ_DATA(name)));
            vec_offset(MADI_SEQ_DATA(name), 1);
        }

        madi_obj_t *text = read_variable(scope, name, is_self);

        if (text != NULL)
            vec_ptr_set(all, i + 2, text);
    }
}

static madi_list_t *copy_names(madi_list_t *names) {
    madi_vm_t *vm = MADI_VM_OF(names);
    madi_list_t *copy = madi_list_new(vm);

    VEC_EACH_PTR(MADI_SEQ_DATA(names), i, v, vec_ptr_push(MADI_SEQ_DATA(copy), i % 3 == 2 ? vm->t_nil : MADI_OBJ(v)));
    return copy;
}

// The code of a function with defaults is there once for each number of arguments, and all of them are the same to who
// wrote it
static madi_instr_t *get_original(madi_instr_t *instr) {
    return instr->original != NULL ? instr->original : instr;
}

static madi_list_t *add_event(madi_vm_t *vm, bool is_call, madi_instr_t *at, long inside) {
    madi_list_t *event = madi_list_new(vm);
    vec_t *all = MADI_SEQ_DATA(event);

    vec_ptr_push(all, is_call ? vm->t_true : vm->t_false);
    vec_ptr_push(all, new_int(vm, at->line));
    vec_ptr_push(all, MADI_OBJ(madi_num_new_from_double(vm, (double)(uintptr_t)get_original(at))));
    vec_ptr_push(all, new_int(vm, inside > vm->watch.first ? inside - vm->watch.first - 1 : -1));
    vec_ptr_push(all, MADI_OBJ(madi_list_new(vm)));
    vec_ptr_push(all, MADI_OBJ(madi_list_new(vm)));
    vec_ptr_push(all, vm->t_nil);
    vec_ptr_push(all, vm->t_false);
    vec_ptr_push(all, vm->t_false);
    vec_ptr_push(MADI_SEQ_DATA(vm->watch.events), MADI_OBJ(event));

    if (VEC_COUNT(MADI_SEQ_DATA(vm->watch.events)) >= vm->watch.limit)
        vm->watch.is_on = false;

    return event;
}

static long get_last_number(madi_vm_t *vm) {
    return vm->watch.first + VEC_COUNT(MADI_SEQ_DATA(vm->watch.events));
}

// Compares the variables with how they were when the statement started
static void end_event(madi_scope_t *scope, long number, madi_obj_t *result) {
    madi_vm_t *vm = MADI_VM_OF(scope);
    madi_list_t *event = get_event(vm, number);

    if (event == NULL || EVENT_AT(event, IS_DONE) == vm->t_true)
        return;

    vec_ptr_set(MADI_SEQ_DATA(event), IS_DONE, vm->t_true);

    vec_t *before = MADI_SEQ_DATA(EVENT_AT(event, BEFORE));

    if (EVENT_AT(event, IS_CALL) == vm->t_false) {
        madi_list_t *now = copy_names(MADI_LIST(EVENT_AT(event, BEFORE)));
        vec_t *after = MADI_SEQ_DATA(EVENT_AT(event, AFTER)), *all = MADI_SEQ_DATA(now);

        read_all(scope, now);

        for (int i = 0; i < VEC_COUNT(all); i += 3) {
            madi_obj_t *was = VEC_AT_PTR(before, i + 2), *is = VEC_AT_PTR(all, i + 2);

            if (is == vm->t_nil || (was != vm->t_nil && VEC_EQ(MADI_SEQ_DATA(was), MADI_SEQ_DATA(is))))
                continue;

            vec_ptr_push(after, VEC_AT_PTR(all, i));
            vec_ptr_push(after, VEC_AT_PTR(all, i + 1));
            vec_ptr_push(after, shorten(is));
        }
    }

    for (int i = 2; i < VEC_COUNT(before); i += 3) {
        if (VEC_AT_PTR(before, i) != vm->t_nil)
            vec_ptr_set(before, i, shorten(VEC_AT_PTR(before, i)));
    }

    // What isn't data says nothing without its code
    if (result != NULL && madi_task_of(result) == NULL && madi_show_is_data(result))
        vec_ptr_set(MADI_SEQ_DATA(event), RESULT, shorten(MADI_OBJ(madi_show_readable(result))));
}

static madi_obj_t *get_top(madi_scope_t *scope) {
    return VEC_IS_INIT(&scope->stack) && VEC_COUNT(&scope->stack) > 0 ? madi_scope_stack_peek(scope) : NULL;
}

// The statement that the call of this scope is in: its number, the first one if that isn't kept, or 0
static long find_outer(madi_scope_t *scope) {
    madi_vm_t *vm = MADI_VM_OF(scope);

    for (madi_scope_t *s = scope->caller; s != NULL; s = s->caller) {
        // Arguments belong to the function that they're in
        madi_scope_t *home = s->scope != NULL ? s->scope : s;

        if (home != scope && home->watched >= vm->watch.first)
            return home->watched;
    }

    return 0;
}

// Whether the same code ran often enough. Counts it as well
static bool is_enough(madi_vm_t *vm, madi_instr_t *instr, bool is_call) {
    instr = get_original(instr);

    if (instr->watched_since != vm->watch.first) {
        instr->watched_since = vm->watch.first;
        instr->times_watched = instr->times_called = 0;
    }

    int *count = is_call ? &instr->times_called : &instr->times_watched;

    if (++*count == MAX_TIMES + 1)
        vec_ptr_push(MADI_SEQ_DATA(vm->watch.often), MADI_OBJ(instr));

    return *count > MAX_TIMES;
}

static void start_call(madi_scope_t *scope, madi_instr_t *instr) {
    madi_vm_t *vm = MADI_VM_OF(scope);
    long outer = find_outer(scope), first = vm->watch.first;

    scope->watched = scope->watched_call = first;

    if (outer == first || is_enough(vm, instr, true))
        return;

    madi_scope_bind(scope);

    // Its arguments are the only variables by now
    madi_func_t *func = MADI_OBJ_IS_FUNC(scope->func) ? MADI_FUNC(scope->func) : NULL;

    if (func != NULL && MADI_OBJ_IS_GFUNC(MADI_OBJ(func))) {
        madi_func_t *all = func;

        func = NULL;
        VEC_EACH_PTR(MADI_GFUNC(all)->funcs, i, f, {
            if (MADI_OBJ_IS_LFUNC(MADI_OBJ(f)) && MADI_LFUNC(f)->first == scope->first)
                func = MADI_FUNC(f);
        });
    }

    madi_instr_t *at = func != NULL && func->cf.sig_def != NULL ? func->cf.sig_def : instr;
    madi_list_t *event = add_event(vm, true, at, outer);
    madi_list_t *names = MADI_LIST(EVENT_AT(event, BEFORE));

    scope->watched_call = get_last_number(vm);

    // The library also gives names to the blocks that it gets
    if (func != NULL && MADI_HAS_OPTION(func->cf.opts, MADI_FUNC_IS_ASSIGNED) && scope->caller != NULL &&
        madi_watch_has_code(vm, scope->caller->current))
        vec_ptr_set(MADI_SEQ_DATA(event), IS_NAMED, vm->t_true);

    if (scope->o.slots != NULL)
        MADI_SLOTS_EACH(scope->o.slots, name, slot, add_name(scope, names, at, name, false));

    read_all(scope, names);
}

// An awaited statement runs
void madi_watch_see(madi_vm_t *vm, madi_instr_t *instr) {
    if (!vm->watch.is_only_lines || instr->watched_since == vm->watch.first)
        return;

    instr->watched_since = vm->watch.first;
    vec_ptr_push(MADI_SEQ_DATA(vm->watch.often), MADI_OBJ(instr));
}

// Runs before each statement, which also ends the one before it in the same scope
void madi_watch_start_statement(madi_scope_t *scope, madi_instr_t *instr) {
    madi_vm_t *vm = MADI_VM_OF(scope);

    if (vm->watch.is_only_lines) {
        if (instr->is_awaited)
            madi_watch_see(vm, instr);

        return;
    }

    bool is_new = scope->watched < vm->watch.first;

    if (!is_new)
        end_event(scope, scope->watched, get_top(scope));

    if (instr->type == MADI_INSTR_TYPE_MORE || !vm->watch.is_on || !madi_watch_has_code(vm, instr))
        return;

    if (is_new) {
        scope->watched_call = 0;

        // The code of a file isn't in a function
        if (scope->func != NULL)
            start_call(scope, instr);
    }

    if (scope->watched_call == vm->watch.first || !vm->watch.is_on)
        return;

    scope->watched = vm->watch.first;

    if (is_enough(vm, instr, false))
        return;

    madi_list_t *event = add_event(vm, false, instr, scope->watched_call);
    madi_list_t *names = MADI_LIST(EVENT_AT(event, BEFORE));

    scope->watched = get_last_number(vm);
    add_names(scope, names, instr, madi_instr_get_step_end(instr));
    read_all(scope, names);
}

// Runs when a scope is done, also if a return in one of its blocks ends the others around it
void madi_watch_end_scope(madi_scope_t *scope) {
    madi_vm_t *vm = MADI_VM_OF(scope);

    if (vm->watch.is_only_lines)
        return;

    madi_obj_t *result = scope->type == MADI_SCOPE_TYPE_RETURN ? get_top(scope) : NULL;

    if (scope->type == MADI_SCOPE_TYPE_RETRY) {
        if (scope->watched >= vm->watch.first) {
            end_event(scope, scope->watched, NULL);
            end_event(scope, scope->watched_call, NULL);
        }

        return;
    }

    // Without anywhere to go back to, what's around it is still running
    for (madi_scope_t *s = scope; s != NULL && s != scope->return_to; s = scope->return_to != NULL ? s->caller : NULL) {
        bool is_last = s->return_to == scope->return_to;

        if (s->scope == s && s->watched >= vm->watch.first) {
            end_event(s, s->watched, s == scope ? result : NULL);
            end_event(s, s->watched_call, is_last ? result : NULL);
        }

        if (is_last && s != scope)
            break;
    }
}

// ext map - funcs
static void watch_vm_str_num(madi_obj_t *self, madi_scope_t *local) {
    madi_vm_t *vm = MADI_VM;
    struct madi_watch *watch = &vm->watch;

    // Numbers from before are smaller, so nothing has to be cleaned up
    watch->first = (watch->events != NULL ? get_last_number(vm) : watch->first) + 1;
    watch->rsrc = MADI_STR(madi_obj_clone(MADI_ARG(0)));
    watch->events = madi_list_new(vm);
    watch->often = madi_list_new(vm);
    watch->limit = MADI_NUM_TO_INDEX(MADI_ARG(1));
    watch->is_only_lines = false;
    watch->is_on = true;

    // Compact steps say nothing about what they do
    madi_vm_leave_exec(vm);
    MADI_RETURN(MADI_NIL);
}

// The same, but only for which awaited lines run, see watched_lines_vm. Everything else stays as fast as it is
static void watch_lines_vm(madi_obj_t *self, madi_scope_t *local) {
    madi_vm_t *vm = MADI_VM;
    struct madi_watch *watch = &vm->watch;

    // Numbers from before mustn't look like those of now, see watch_vm_str_num
    watch->first = (watch->events != NULL ? get_last_number(vm) : watch->first) + 1;
    watch->events = madi_list_new(vm);
    watch->often = madi_list_new(vm);
    watch->is_only_lines = true;
    MADI_RETURN(MADI_NIL);
}

// Whether a function has the fields of a record or a type, as in Point { x = 1 } and type { x : Number }. Those run as
// a part of the statement
static bool has_fields(madi_instr_t *first, madi_instr_t *msg) {
    if (first == NULL || first->type != MADI_INSTR_TYPE_FUNC || first->next != NULL || msg == NULL ||
        msg->type != MADI_INSTR_TYPE_SCOPE_MSG || !MADI_OBJ_IS_TYPE(msg->v, MADI_VM_OF(msg)->t_str) ||
        VEC_COUNT(MADI_SEQ_DATA(msg->v)) == 0)
        return false;

    vec_t *name = MADI_SEQ_DATA(msg->v);
    uint8_t c = *(uint8_t *)VEC_AT(name, 0);

    return (c >= 'A' && c <= 'Z') || vec_str_cmp_cstr(name, "type") == 0 || vec_str_cmp_cstr(name, "action") == 0;
}

static bool await_lines(madi_instr_t *first, vec_t *lines) {
    bool is_any = false;

    for (madi_instr_t *i = first, *start = first; i != NULL; i = i->next) {
        if (i->type == MADI_INSTR_TYPE_MORE)
            continue;

        bool is_found = false;

        VEC_EACH_PTR(lines, at, line, is_found |= MADI_NUM_TO_INDEX(line) == i->line);

        if (i->type == MADI_INSTR_TYPE_APPLY && has_fields(MADI_INSTR(i->v), i->prev))
            is_found |= await_lines(MADI_LFUNC(MADI_INSTR(i->v)->v)->first, lines);

        else if (i->type == MADI_INSTR_TYPE_APPLY || i->type == MADI_INSTR_TYPE_LIST ||
                 i->type == MADI_INSTR_TYPE_GROUP)
            is_found |= await_lines(MADI_INSTR(i->v), lines);

        // What's in a function runs later. The function around it still can't be done at once, which nobody would see
        else if (i->type == MADI_INSTR_TYPE_FUNC && MADI_OBJ_IS_LFUNC(i->v)) {
            is_any |= await_lines(MADI_LFUNC(i->v)->first, lines);

            // What runs if some of its arguments have a default
            if (MADI_LFUNC(i->v)->cases != NULL)
                VEC_EACH_PTR(MADI_SEQ_DATA(MADI_LFUNC(i->v)->cases),
                             at,
                             one,
                             is_any |= await_lines(MADI_LFUNC(one)->first, lines));
        }

        if (is_found) {
            is_any = start->is_awaited = true;
            i->simplicity = MADI_SIMPLICITY_OTHER;
        }

        if (MADI_HAS_OPTION(i->opts, MADI_INSTR_IS_END))
            start = i->next;
    }

    if (is_any && first != NULL) {
        first->block.simplicity = MADI_SIMPLICITY_OTHER;

        for (madi_instr_t *i = first; i != NULL; i = i->next)
            i->simplicity = MADI_SIMPLICITY_OTHER;
    }

    return is_any;
}

// Statements on these lines of a function count as awaited. Only before the function runs for the first time, since
// compact steps say what runs only if it was awaited when they were made
static void await_lines_vm_func_list(madi_obj_t *self, madi_scope_t *local) {
    await_lines(MADI_LFUNC(MADI_ARG(0))->first, MADI_SEQ_DATA(MADI_ARG(1)));
    MADI_RETURN(MADI_NIL);
}

// The lines of some code, also with those in its functions if is_whole is set
static void add_lines(madi_vm_t *vm, vec_t *to, madi_instr_t *first, madi_instr_t *end, bool is_whole) {
    int last = -1;

    for (madi_instr_t *i = first; i != end && i != NULL; i = i->next) {
        if (i->line != last)
            vec_ptr_push(to, new_int(vm, i->line));

        last = i->line;

        if (i->type == MADI_INSTR_TYPE_APPLY && has_fields(MADI_INSTR(i->v), i->prev))
            add_lines(vm, to, MADI_LFUNC(MADI_INSTR(i->v)->v)->first, NULL, is_whole);

        else if (i->type == MADI_INSTR_TYPE_APPLY || i->type == MADI_INSTR_TYPE_LIST ||
                 i->type == MADI_INSTR_TYPE_GROUP)
            add_lines(vm, to, MADI_INSTR(i->v), NULL, is_whole);

        else if (is_whole && i->type == MADI_INSTR_TYPE_FUNC && MADI_OBJ_IS_LFUNC(i->v)) {
            add_lines(vm, to, MADI_LFUNC(i->v)->first, NULL, true);

            // Also those of the defaults
            if (MADI_LFUNC(i->v)->cases != NULL)
                add_lines(vm, to, MADI_LFUNC(vec_ptr_peek(MADI_SEQ_DATA(MADI_LFUNC(i->v)->cases)))->first, NULL, true);
        }
    }
}

// The lines of the awaited statements that ran since watch lines, and stops that
static void watched_lines_vm(madi_obj_t *self, madi_scope_t *local) {
    madi_vm_t *vm = MADI_VM;
    struct madi_watch *watch = &vm->watch;
    madi_list_t *result = madi_list_new(vm);

    if (watch->often != NULL)
        VEC_EACH_PTR(
            MADI_SEQ_DATA(watch->often),
            i,
            instr,
            add_lines(vm, MADI_SEQ_DATA(result), MADI_INSTR(instr), madi_instr_get_step_end(MADI_INSTR(instr)), false));

    watch->first = watch->events != NULL ? get_last_number(vm) : watch->first;
    watch->events = watch->often = NULL;
    watch->is_on = watch->is_only_lines = false;
    MADI_RETURN(result);
}

// Every line of a function that something can run on, unlike comments and brackets
static void code_lines_vm_func(madi_obj_t *self, madi_scope_t *local) {
    madi_list_t *result = madi_list_new(MADI_VM);

    add_lines(MADI_VM, MADI_SEQ_DATA(result), MADI_LFUNC(MADI_ARG(0))->first, NULL, true);
    MADI_RETURN(result);
}

// Stops, and gives the events, the statements that ran more often than what's in there as [line, where], and
// whether that's all
static void watched_vm(madi_obj_t *self, madi_scope_t *local) {
    madi_vm_t *vm = MADI_VM;
    struct madi_watch *watch = &vm->watch;
    madi_list_t *result = madi_list_new(vm), *often = madi_list_new(vm);

    // Someone else stopped it in the meantime
    if (watch->events == NULL)
        watch->events = watch->often = madi_list_new(vm);

    VEC_EACH_PTR(MADI_SEQ_DATA(watch->often), i, v, {
        madi_instr_t *instr = MADI_INSTR(v);
        madi_list_t *one = madi_list_new(vm);

        vec_ptr_push(MADI_SEQ_DATA(one), new_int(vm, instr->line));
        vec_ptr_push(MADI_SEQ_DATA(one), MADI_OBJ(madi_num_new_from_double(vm, (double)(uintptr_t)instr)));
        vec_ptr_push(MADI_SEQ_DATA(often), MADI_OBJ(one));
    });

    // Statements that never ended still have all of their text
    VEC_EACH_PTR(MADI_SEQ_DATA(watch->events), i, event, {
        vec_t *before = MADI_SEQ_DATA(EVENT_AT(event, BEFORE));

        for (int j = 2; j < VEC_COUNT(before); j += 3) {
            if (VEC_AT_PTR(before, j) != vm->t_nil)
                vec_ptr_set(before, j, shorten(VEC_AT_PTR(before, j)));
        }
    });

    vec_ptr_push(MADI_SEQ_DATA(result), MADI_OBJ(watch->events));
    vec_ptr_push(MADI_SEQ_DATA(result), MADI_OBJ(often));
    vec_ptr_push(MADI_SEQ_DATA(result), watch->is_on ? vm->t_true : vm->t_false);
    watch->first = get_last_number(vm);
    watch->events = watch->often = NULL;
    watch->is_on = false;
    MADI_RETURN(result);
}

// Turns it on or off for a while, and gives how it was. For code that runs the program another time to find out
// something about it
static void watching_vm_obj(madi_obj_t *self, madi_scope_t *local) {
    struct madi_watch *watch = &MADI_VM->watch;
    bool was_on = watch->is_on;

    watch->is_on = watch->events != NULL && MADI_ARG(0) == MADI_VM->t_true;

    if (watch->is_on)
        madi_vm_leave_exec(MADI_VM);

    MADI_RETURN(was_on ? MADI_TRUE : MADI_FALSE);
}

// bind all c funcs to madi equiv
void madi_watch_lib_init(madi_vm_t *vm) {
    madi_obj_t *tvm = vm->t_vm;

    madi_obj_set_cfunc_madi(tvm, "watch", watch_vm_str_num, vm->t_str, vm->t_num, NULL);
    madi_obj_set_cfunc_madi(tvm, "watched", watched_vm, NULL);
    madi_obj_set_cfunc_madi(tvm, "watch lines", watch_lines_vm, NULL);
    madi_obj_set_cfunc_madi(tvm, "await lines", await_lines_vm_func_list, vm->t_func, vm->t_list, NULL);
    madi_obj_set_cfunc_madi(tvm, "watched lines", watched_lines_vm, NULL);
    madi_obj_set_cfunc_madi(tvm, "code lines", code_lines_vm_func, vm->t_func, NULL);
    madi_obj_set_cfunc_madi(tvm, "watching", watching_vm_obj, vm->t_obj, NULL);
}
