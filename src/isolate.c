// Runs files on other cores. Each has a thread and an interpreter of its own, and shares nothing with the others, so
// there are no locks around the values of Madi. All that they have in common are their inboxes, where they put
// messages for each other.
//
// A message is a call or what it gave, with values as bytes, see parcel.c. _isolate.madi makes and reads them. This
// only brings them to the other side, and wakes up whoever waits for one
#include "isolate.h"
#include "lib.h"
#include "parcel.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <setjmp.h>
#include <unistd.h>

#ifndef __EMSCRIPTEN__
#include <pthread.h>
#include <stdatomic.h>
#include <time.h>

// type
struct message {
    struct message *next;
    enum { MESSAGE_CALL, MESSAGE_VALUE, MESSAGE_ERROR, MESSAGE_CANCEL, MESSAGE_END } kind;
    uint64_t call;           // Its number, which only whoever asked knows
    struct madi_inbox *from; // Only for the end
    int64_t made;            // How many objects it took to get there, since that's how madi try measures work
    struct bytes {
        uint8_t *data;
        size_t length;
    } types, value;
};

struct queue {
    struct message *first, *last;
};

// Someone who waits for what a call gives
struct call {
    uint64_t number;
    madi_task_t *task;
    madi_obj_t *isolate;
    bool is_ordered;        // What it gives is only there after that of the ones before it
    struct message *answer; // Waits for those
};

struct madi_inbox {
    // For every thread, with the lock
    pthread_mutex_t lock;
    pthread_cond_t ended;
    struct queue messages;
    int refs;
    int threads; // How many it has started that still run

    // For every thread, without the lock
    int files[2]; // Something can be read from the first one if there are messages
    atomic_bool is_closed;
    atomic_bool has_cancels;
    atomic_bool is_ended;

    // Only for the thread whose inbox it is
    struct call *calls;
    int call_count, call_capacity;
    uint64_t last_call;
    struct queue unread; // Calls for this one, and which to cancel
    madi_task_t *reader;
    struct madi_inbox *owner; // Where answers go
    int64_t made;             // How many objects there were at the last answer
    pid_t process;            // After a fork, nobody else is there anymore
};

struct isolate {
    struct madi_common o;
    struct madi_inbox *inbox;
};
#define ISOLATE(v) ((struct isolate *)(v))

// Messages
#pragma region messages
static void *check(void *block) {
    if (block == NULL)
        ERR("Unable to allocate mem!");

    return block;
}

static void push(struct queue *self, struct message *message) {
    message->next = NULL;

    if (self->last != NULL)
        self->last->next = message;
    else
        self->first = message;

    self->last = message;
}

static struct message *shift(struct queue *self) {
    struct message *first = self->first;

    if (first != NULL) {
        self->first = first->next;
        self->last = self->first != NULL ? self->last : NULL;
    }

    return first;
}

static void free_inbox(struct madi_inbox *self);

static struct madi_inbox *retain(struct madi_inbox *self) {
    pthread_mutex_lock(&self->lock);
    self->refs++;
    pthread_mutex_unlock(&self->lock);
    return self;
}

static void release(struct madi_inbox *self) {
    if (self == NULL)
        return;

    pthread_mutex_lock(&self->lock);

    bool is_last = --self->refs == 0;

    pthread_mutex_unlock(&self->lock);

    if (is_last)
        free_inbox(self);
}

static void free_message(struct message *self) {
    release(self->from);
    free(self->types.data);
    free(self->value.data);
    free(self);
}

static void clear_queue(struct queue *self) {
    for (struct message *i; (i = shift(self)) != NULL;)
        free_message(i);
}

static struct madi_inbox *new_inbox(void) {
    struct madi_inbox *self = check(calloc(1, sizeof(struct madi_inbox)));

    self->refs = 1;
    self->process = getpid();
    pthread_mutex_init(&self->lock, NULL);
    pthread_cond_init(&self->ended, NULL);

    if (pipe(self->files) != 0) {
        free(self);
        return NULL;
    }

    for (int i = 0; i < 2; i++) {
        fcntl(self->files[i], F_SETFL, O_NONBLOCK);
        fcntl(self->files[i], F_SETFD, FD_CLOEXEC);
    }

    return self;
}

static void free_inbox(struct madi_inbox *self) {
    clear_queue(&self->messages);
    clear_queue(&self->unread);
    close(self->files[0]);
    close(self->files[1]);
    pthread_mutex_destroy(&self->lock);
    pthread_cond_destroy(&self->ended);

    for (int i = 0; i < self->call_count; i++) {
        if (self->calls[i].answer != NULL)
            free_message(self->calls[i].answer);
    }

    free(self->calls);
    free(self);
}

static void wake(struct madi_inbox *self) {
    // If it's full, there's enough to wake it up
    while (write(self->files[1], "", 1) < 0 && errno == EINTR) {
    }
}

static void post(struct madi_inbox *self, struct message *message) {
    pthread_mutex_lock(&self->lock);

    bool was_empty = self->messages.first == NULL;

    push(&self->messages, message);

    if (message->kind == MESSAGE_CANCEL)
        self->has_cancels = true;

    pthread_mutex_unlock(&self->lock);

    if (was_empty)
        wake(self);
}

static void close_inbox(struct madi_inbox *self) {
    self->is_closed = true;
    wake(self);
}

// The one of this thread, which it gets when it first starts another one
static struct madi_inbox *get_inbox(madi_vm_t *vm) {
    if (vm->inbox == NULL && (vm->inbox = new_inbox()) == NULL)
        madi_vm_raise_errno(vm);

    if (vm->inbox->process != getpid())
        madi_vm_raise_cstr(vm, "A process that was made with fork cannot use an isolate");

    return vm->inbox;
}

static struct bytes take_bytes(madi_obj_t *parcel) {
    struct bytes result = {0};

    if (parcel != MADI_VM_OF(parcel)->t_nil) {
        result = (struct bytes){.data = MADI_PARCEL(parcel)->data, .length = MADI_PARCEL(parcel)->length};
        MADI_PARCEL(parcel)->data = NULL;
        MADI_PARCEL(parcel)->length = MADI_PARCEL(parcel)->capacity = 0;
    }

    return result;
}

static madi_obj_t *to_parcel(madi_vm_t *vm, struct bytes *bytes) {
    if (bytes->data == NULL)
        return vm->t_nil;

    madi_obj_t *result = madi_parcel_new(vm, bytes->data, bytes->length);

    *bytes = (struct bytes){0};
    return result;
}

static struct message *new_message(int kind, uint64_t call, struct madi_inbox *from) {
    struct message *self = check(calloc(1, sizeof(struct message)));

    self->kind = kind;
    self->call = call;
    self->from = from != NULL ? retain(from) : NULL;
    return self;
}
#pragma endregion

// Waiting
#pragma region waiting
static struct call *find_call(struct madi_inbox *self, uint64_t number) {
    for (int i = 0; i < self->call_count; i++) {
        if (self->calls[i].number == number)
            return &self->calls[i];
    }

    return NULL;
}

static void drop_call(struct madi_inbox *self, struct call *call) {
    if (call->answer != NULL)
        free_message(call->answer);

    *call = self->calls[--self->call_count];
}

// Returns -1 if nothing here waits for a message
int madi_isolate_get_file(madi_vm_t *vm) {
    return vm->inbox != NULL && (vm->inbox->call_count > 0 || vm->inbox->reader != NULL) ? vm->inbox->files[0] : -1;
}

// A call that nobody has started yet doesn't have to, and everything else is up to _isolate.madi
static void add_cancel(struct queue *self, struct message *cancel) {
    for (struct message *i = self->first, *before = NULL; i != NULL; before = i, i = i->next) {
        if (i->kind != MESSAGE_CALL || i->call != cancel->call)
            continue;

        if (before != NULL)
            before->next = i->next;
        else
            self->first = i->next;

        if (self->last == i)
            self->last = before;

        free_message(i);
        free_message(cancel);
        return;
    }

    push(self, cancel);
}

// What a call gave, as [whether it worked, types, value]
static void finish_call(madi_vm_t *vm, struct call *call, struct message *message) {
    madi_list_t *result = madi_list_new(vm);
    madi_task_t *t = call->task;

    vec_ptr_push(MADI_SEQ_DATA(result), message->kind == MESSAGE_VALUE ? vm->t_true : vm->t_false);
    vec_ptr_push(MADI_SEQ_DATA(result), to_parcel(vm, &message->types));
    vec_ptr_push(MADI_SEQ_DATA(result), to_parcel(vm, &message->value));
    drop_call(vm->inbox, call);
    madi_task_settle(vm, t, MADI_TASK_DONE, MADI_OBJ(result));
}

// A program with steps has to do the same in every replay, so which isolate was faster can't matter to it
static struct call *find_first_ordered(struct madi_inbox *self) {
    struct call *first = NULL;

    for (int i = 0; i < self->call_count; i++) {
        struct call *call = &self->calls[i];

        if (call->is_ordered && (first == NULL || call->number < first->number))
            first = call;
    }

    return first;
}

// As if it had happened here
static void count_work(madi_vm_t *vm, int64_t made) {
    vm->objects_made += made;

    if (vm->object_limit != 0)
        vm->object_limit = vm->object_limit > (size_t)made ? vm->object_limit - (size_t)made : 1;
}

static bool finish_ordered(madi_vm_t *vm) {
    bool has_news = false;

    for (struct call *i; (i = find_first_ordered(vm->inbox)) != NULL && i->answer != NULL; has_news = true) {
        struct message *answer = i->answer;

        i->answer = NULL;
        count_work(vm, answer->made);
        finish_call(vm, i, answer);
        free_message(answer);
    }

    return has_news;
}

static madi_obj_t *take_unread(madi_vm_t *vm) {
    struct message *message = shift(&vm->inbox->unread);

    if (message == NULL)
        return vm->t_nil;

    madi_list_t *result = madi_list_new(vm);
    madi_obj_t *number = MADI_OBJ(madi_num_new_from_int(vm, (int64_t)message->call));

    vec_ptr_push(MADI_SEQ_DATA(result), message->kind == MESSAGE_CALL ? vm->t_true : vm->t_false);
    vec_ptr_push(MADI_SEQ_DATA(result), number);
    vec_ptr_push(MADI_SEQ_DATA(result), to_parcel(vm, &message->types));
    vec_ptr_push(MADI_SEQ_DATA(result), to_parcel(vm, &message->value));
    free_message(message);
    return MADI_OBJ(result);
}

static bool read_messages(madi_vm_t *vm) {
    struct madi_inbox *inbox = vm->inbox;
    char bytes[64];

    while (read(inbox->files[0], bytes, sizeof(bytes)) > 0) {
    }

    pthread_mutex_lock(&inbox->lock);

    struct queue messages = inbox->messages;

    inbox->messages = (struct queue){0};
    inbox->has_cancels = false;
    pthread_mutex_unlock(&inbox->lock);

    bool has_news = false;

    for (struct message *i; (i = shift(&messages)) != NULL;) {
        if (i->kind == MESSAGE_CALL) {
            push(&inbox->unread, i);
            continue;
        }

        if (i->kind == MESSAGE_CANCEL) {
            add_cancel(&inbox->unread, i);
            continue;
        }

        if (i->kind == MESSAGE_END) {
            // Nothing that it still had to do gets an answer
            for (int at = inbox->call_count - 1; at >= 0; at--) {
                if (ISOLATE(inbox->calls[at].isolate)->inbox == i->from) {
                    finish_call(vm, &inbox->calls[at], i);
                    has_news = true;
                }
            }
        } else {
            struct call *call = find_call(inbox, i->call);

            if (call != NULL && call->is_ordered) {
                call->answer = i;
                continue;
            }

            // Otherwise it was cancelled in the meantime
            if (call != NULL) {
                finish_call(vm, call, i);
                has_news = true;
            }
        }

        free_message(i);
    }

    has_news = finish_ordered(vm) || has_news;

    if (inbox->reader != NULL && (inbox->is_closed || inbox->unread.first != NULL)) {
        madi_task_t *reader = inbox->reader;

        inbox->reader = NULL;
        madi_task_settle(vm, reader, MADI_TASK_DONE, inbox->is_closed ? vm->t_nil : take_unread(vm));
        has_news = true;
    }

    return has_news;
}

// Returns whether that lets anything go on
bool madi_isolate_read_messages(madi_vm_t *vm) {
    return madi_isolate_get_file(vm) >= 0 && read_messages(vm);
}

// Waits until one of the ordered calls gave something. Returns false if there are none
bool madi_isolate_wait(madi_vm_t *vm) {
    while (vm->inbox != NULL && find_first_ordered(vm->inbox) != NULL) {
        if (madi_isolate_read_messages(vm))
            return true;

        struct pollfd file = {.fd = vm->inbox->files[0], .events = POLLIN};

        fflush(stdout);
        poll(&file, 1, -1);
    }

    return false;
}

void madi_isolate_cancel(madi_vm_t *vm, madi_task_t *t) {
    struct call *call = vm->inbox != NULL ? find_call(vm->inbox, t->call) : NULL;

    if (call == NULL)
        return;

    post(ISOLATE(call->isolate)->inbox, new_message(MESSAGE_CANCEL, t->call, NULL));
    drop_call(vm->inbox, call);
}

void madi_isolate_mark_calls(madi_vm_t *vm, void (*mark)(madi_obj_t *)) {
    if (vm->inbox == NULL)
        return;

    for (int i = 0; i < vm->inbox->call_count; i++) {
        mark(MADI_OBJ(vm->inbox->calls[i].task));
        mark(vm->inbox->calls[i].isolate);
    }

    mark(MADI_OBJ(vm->inbox->reader));
}

// Whether the call that runs was cancelled, or all of them were
bool madi_isolate_has_to_stop(madi_vm_t *vm) {
    struct madi_inbox *inbox = vm->inbox;
    uint64_t number = vm->task != NULL ? vm->task->serves : 0;
    bool result = false;

    if (atomic_load_explicit(&inbox->is_closed, memory_order_relaxed))
        return true;

    if (number == 0 || !atomic_load_explicit(&inbox->has_cancels, memory_order_relaxed))
        return false;

    pthread_mutex_lock(&inbox->lock);

    for (struct message *i = inbox->messages.first; i != NULL && !result; i = i->next)
        result = i->kind == MESSAGE_CANCEL && i->call == number;

    pthread_mutex_unlock(&inbox->lock);
    return result;
}

void madi_isolate_refuse(madi_vm_t *vm, const char *what) {
    if (vm->inbox != NULL && vm->inbox->owner != NULL)
        madi_vm_raise_cstr(
            vm, "An isolate cannot %s. Give back what it should know instead", madi_str_new_from_cstr(vm, what));
}

// Ends the call as if it had an error, but without anything that could rescue it
void madi_isolate_check_stop(madi_vm_t *vm, madi_scope_t *self) {
    // What finally is for still runs
    if (vm->is_stopping || (vm->task != NULL && vm->task->is_cleaning) || !madi_isolate_has_to_stop(vm))
        return;

    vm->is_stopping = true;
    vm->current_scope = self;
    madi_vm_raise_cstr(vm, "Cancelled");
}
#pragma endregion

// Threads
#pragma region threads
struct start {
    struct madi_inbox *inbox, *owner;
    struct bytes settings;
};

// The settings are [folders of libraries, program, folder of extensions, arguments]
static void run_library(madi_vm_t *vm, struct bytes settings) {
    madi_obj_t *parcel = madi_parcel_new(vm, settings.data, settings.length);
    madi_obj_t *values = madi_parcel_read_plain(parcel);

    if (!MADI_OBJ_IS_TYPE(values, vm->t_list) || VEC_COUNT(MADI_SEQ_DATA(values)) != 4 ||
        !MADI_OBJ_IS_TYPE(MADI_OBJ(VEC_AT_PTR(MADI_SEQ_DATA(values), 0)), vm->t_list))
        return;

    vec_t *all = MADI_SEQ_DATA(values);
    madi_obj_t *paths = VEC_AT_PTR(all, 0), *home = VEC_AT_PTR(all, 2), *args = VEC_AT_PTR(all, 3);

    madi_obj_set_by_cstr(MADI_OBJ(vm->t_dl), "paths", paths);
    madi_obj_set_by_cstr(MADI_OBJ(vm->t_dl), "program", VEC_AT_PTR(all, 1));

    if (home != vm->t_nil)
        madi_obj_set_by_cstr(MADI_OBJ(vm->t_dl), "home", home);

    madi_global_set("arguments", args);
    madi_global_set("args", args);
    madi_vm_load_basics(vm, MADI_LIST(paths));
    vm->current_instr = NULL;
    madi_gc_resume(vm->gc);

    // So that loops that make nothing look for messages too, see spend in exec.h
    vm->object_limit = SIZE_MAX / 2;
    madi_vm_eval_str(vm, "Mirror.look_inside\nMadi._run_isolate");
}

static void *run_thread(void *arg) {
    struct start start = *(struct start *)arg;
    struct madi_rescue rescue = {0};

    free(arg);

    madi_vm_t *vm = madi_vm_new();

    vm->inbox = start.inbox;
    vm->inbox->owner = start.owner;
    vm->inbox->process = getpid();
    vm->rescue = &rescue;

    // Errors only get here when it has to end, or if the library doesn't work at all
    if (setjmp(rescue.buf) == 0)
        run_library(vm, start.settings);

    start.inbox->is_ended = true;
    post(start.owner, new_message(MESSAGE_END, 0, start.inbox));
    madi_vm_free(vm);
    mem_free_recycled();

    pthread_mutex_lock(&start.owner->lock);
    start.owner->threads--;
    pthread_cond_signal(&start.owner->ended);
    pthread_mutex_unlock(&start.owner->lock);
    release(start.owner);
    return NULL;
}

// Before the program ends. One that's busy with something in C can't be stopped, so this only waits for a moment
void madi_isolate_end_all(madi_vm_t *vm) {
    struct madi_inbox *inbox = vm->inbox;
    struct timespec until;

    vm->inbox = NULL;

    if (inbox == NULL || inbox->process != getpid())
        return;

    clock_gettime(CLOCK_REALTIME, &until);
    until.tv_sec += 1;
    pthread_mutex_lock(&inbox->lock);

    while (inbox->threads > 0 && pthread_cond_timedwait(&inbox->ended, &inbox->lock, &until) == 0) {
    }

    pthread_mutex_unlock(&inbox->lock);
    release(inbox);
}

static void free_isolate(madi_obj_t *self) {
    struct madi_inbox *inbox = ISOLATE(self)->inbox;

    if (inbox == NULL || inbox->process != getpid())
        return;

    close_inbox(inbox);
    release(inbox);
}

void madi_isolate_type_init(madi_vm_t *vm) {
    vm->t_isolate = madi_obj_alloc_type(vm->t_obj, sizeof(struct isolate));
    madi_obj_set_free_func(vm->t_isolate, free_isolate);
}

// ext map - funcs
static void start_isolate_parcel(madi_obj_t *self, madi_scope_t *local) {
    enum { STACK_SIZE = 8 * 1024 * 1024 };
    madi_vm_t *vm = MADI_VM;
    struct madi_inbox *owner = get_inbox(vm);
    madi_obj_t *result = madi_obj_alloc(self);
    struct madi_inbox *inbox = ISOLATE(result)->inbox = new_inbox();
    pthread_attr_t options;
    pthread_t thread;

    if (inbox == NULL)
        madi_vm_raise_errno(vm);

    struct start *start = check(malloc(sizeof(struct start)));

    *start = (struct start){.inbox = retain(inbox), .owner = retain(owner), .settings = take_bytes(MADI_ARG(0))};

    pthread_mutex_lock(&owner->lock);
    owner->threads++;
    pthread_mutex_unlock(&owner->lock);

    pthread_attr_init(&options);
    pthread_attr_setstacksize(&options, STACK_SIZE);
    pthread_attr_setdetachstate(&options, PTHREAD_CREATE_DETACHED);

    int problem = pthread_create(&thread, &options, run_thread, start);

    pthread_attr_destroy(&options);

    if (problem != 0) {
        pthread_mutex_lock(&owner->lock);
        owner->threads--;
        pthread_mutex_unlock(&owner->lock);
        release(owner);
        release(inbox);
        free(start->settings.data);
        free(start);
        errno = problem;
        madi_vm_raise_errno(vm);
    }

    MADI_RETURN(result);
}

// call(types, value, whether it's ordered). Gives something to wait for, which then gives [whether it worked, types,
// value]
static void call_isolate_obj_parcel_bool(madi_obj_t *self, madi_scope_t *local) {
    madi_vm_t *vm = MADI_VM;

    if (ISOLATE(self)->inbox == NULL)
        madi_vm_raise_cstr(vm, "There's nothing to call");

    if (ISOLATE(self)->inbox->is_ended)
        madi_vm_raise_cstr(vm, "The isolate has ended");

    struct madi_inbox *inbox = get_inbox(vm);
    madi_task_t *t = madi_task_new(vm);
    struct message *message = new_message(MESSAGE_CALL, t->call = ++inbox->last_call, NULL);

    message->types = take_bytes(MADI_ARG(0));
    message->value = take_bytes(MADI_ARG(1));

    if (inbox->call_count == inbox->call_capacity) {
        inbox->call_capacity = inbox->call_capacity > 0 ? inbox->call_capacity * 2 : 16;
        inbox->calls = check(realloc(inbox->calls, sizeof(struct call) * (size_t)inbox->call_capacity));
    }

    inbox->calls[inbox->call_count++] =
        (struct call){.number = t->call, .task = t, .isolate = self, .is_ordered = MADI_ARG(2) == MADI_TRUE};
    post(ISOLATE(self)->inbox, message);
    MADI_RETURN(t);
}

// How many objects the program can still make, for one that may never end, or 0. See "object limit"
static void limit_isolate(madi_obj_t *self, madi_scope_t *local) {
    (void)local;
    MADI_RETURN(madi_num_new_from_int(MADI_VM, (int64_t)MADI_VM->object_limit));
}

// What this one does has that limit too. 0 is none, but then it still has to look for messages
static void set_limit_isolate_num(madi_obj_t *self, madi_scope_t *local) {
    int64_t limit = MADI_NUM(MADI_ARG(0))->data.i;

    MADI_VM->object_limit = limit > 0 ? (size_t)limit : SIZE_MAX / 2;
    MADI_RETURN(self);
}

// It took that long over there. Does what the interpreter does when it takes too long here, which leaves enough for
// whoever handles the error
static void use_up_isolate(madi_obj_t *self, madi_scope_t *local) {
    (void)local;

    if (MADI_VM->object_limit != 0) {
        MADI_VM->object_limit = MADI_LIMIT_AFTER;
        MADI_VM->was_limit_reached = true;
    }

    MADI_RETURN(self);
}

// How many calls it still has to answer
static void open_isolate(madi_obj_t *self, madi_scope_t *local) {
    struct madi_inbox *inbox = MADI_VM->inbox;
    int count = 0;

    for (int i = 0; inbox != NULL && i < inbox->call_count; i++)
        count += inbox->calls[i].isolate == self;

    MADI_RETURN(madi_num_new_from_int(MADI_VM, count));
}

// Waits for the next message of whoever started this one. Gives [whether it's a call and not one to cancel, its number,
// types, value], or Nil at the end
static void next_message_isolate(madi_obj_t *self, madi_scope_t *local) {
    madi_vm_t *vm = MADI_VM;

    if (vm->inbox == NULL || vm->inbox->owner == NULL || vm->inbox->reader != NULL)
        madi_vm_raise_cstr(vm, "Nobody sends messages here");

    // What was cancelled in the meantime doesn't have to start
    if (vm->inbox->has_cancels)
        read_messages(vm);

    if (!vm->inbox->is_closed && vm->inbox->unread.first != NULL)
        MADI_RETURN(take_unread(vm));

    vm->wait_on = vm->inbox->reader = madi_task_new(vm);
}

// serve(number, whether there are several copies). The call that runs here is for the one with this number, so it ends
// when that's cancelled. With several copies, it can only change what it made itself
static void serve_isolate_num_bool(madi_obj_t *self, madi_scope_t *local) {
    madi_task_t *t = MADI_VM->task;

    if (t == NULL)
        madi_vm_raise_cstr(MADI_VM, "Only a call that was started can serve another one");

    t->serves = (uint64_t)MADI_NUM_TO_INDEX(MADI_ARG(0));

    if (MADI_ARG(1) == MADI_TRUE)
        madi_scope_ask(local->caller, MADI_REASON_COPIES);

    MADI_RETURN(self);
}

// answer(number, whether it worked, types, value)
static void answer_isolate(madi_obj_t *self, madi_scope_t *local) {
    madi_vm_t *vm = MADI_VM;

    if (vm->inbox == NULL || vm->inbox->owner == NULL)
        madi_vm_raise_cstr(vm, "Nobody waits for an answer here");

    struct message *message = new_message(
        MADI_ARG(1) == MADI_TRUE ? MESSAGE_VALUE : MESSAGE_ERROR, (uint64_t)MADI_NUM_TO_INDEX(MADI_ARG(0)), NULL);

    int64_t made = vm->objects_made + (int64_t)vm->gc->new_values;

    message->made = made - vm->inbox->made;
    vm->inbox->made = made;
    message->types = take_bytes(MADI_ARG(2));
    message->value = take_bytes(MADI_ARG(3));
    post(vm->inbox->owner, message);
    MADI_RETURN(self);
}

void madi_isolate_lib_init(madi_vm_t *vm) {
    madi_obj_t *isolate = vm->t_isolate, *parcel = vm->t_parcel, *obj = vm->t_obj, *num = vm->t_num;

    madi_obj_set_slot_by_cstr(vm->t_vm, "isolate", NULL, isolate);
    madi_obj_set_cfunc_madi(isolate, "start", start_isolate_parcel, parcel, NULL);
    madi_obj_set_cfunc_madi(isolate, "call", call_isolate_obj_parcel_bool, obj, parcel, vm->t_bool, NULL);
    madi_obj_set_cfunc_madi(isolate, "open", open_isolate, NULL);
    madi_obj_set_cfunc_madi(isolate, "limit", limit_isolate, NULL);
    madi_obj_set_cfunc_madi(isolate, "set_limit", set_limit_isolate_num, num, NULL);
    madi_obj_set_cfunc_madi(isolate, "use_up", use_up_isolate, NULL);
    madi_obj_set_cfunc_madi(isolate, "next_message", next_message_isolate, NULL);
    madi_obj_set_cfunc_madi(isolate, "serve", serve_isolate_num_bool, num, vm->t_bool, NULL);
    madi_obj_set_cfunc_madi(isolate, "answer", answer_isolate, num, vm->t_bool, obj, obj, NULL);
}
#pragma endregion
#else

// There are no threads in the build for browsers, where a file would have to run in a worker of its own
int madi_isolate_get_file(madi_vm_t *vm) {
    (void)vm;
    return -1;
}

bool madi_isolate_read_messages(madi_vm_t *vm) {
    (void)vm;
    return false;
}

bool madi_isolate_wait(madi_vm_t *vm) {
    (void)vm;
    return false;
}

void madi_isolate_cancel(madi_vm_t *vm, madi_task_t *t) {
    (void)vm;
    (void)t;
}

void madi_isolate_mark_calls(madi_vm_t *vm, void (*mark)(madi_obj_t *)) {
    (void)vm;
    (void)mark;
}

bool madi_isolate_has_to_stop(madi_vm_t *vm) {
    (void)vm;
    return false;
}

void madi_isolate_check_stop(madi_vm_t *vm, madi_scope_t *self) {
    (void)vm;
    (void)self;
}

void madi_isolate_refuse(madi_vm_t *vm, const char *what) {
    (void)vm;
    (void)what;
}

void madi_isolate_end_all(madi_vm_t *vm) {
    (void)vm;
}

void madi_isolate_type_init(madi_vm_t *vm) {
    vm->t_isolate = madi_obj_alloc_type(vm->t_obj, sizeof(madi_obj_t));
}

static void start_isolate_parcel(madi_obj_t *self, madi_scope_t *local) {
    (void)local;
    madi_vm_raise_cstr(MADI_VM, "isolate doesn't work in a browser yet, which has no other core for a program");
}

void madi_isolate_lib_init(madi_vm_t *vm) {
    madi_obj_set_slot_by_cstr(vm->t_vm, "isolate", NULL, vm->t_isolate);
    madi_obj_set_cfunc_madi(vm->t_isolate, "start", start_isolate_parcel, vm->t_parcel, NULL);
}
#endif
