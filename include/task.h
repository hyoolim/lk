#ifndef MADI_TASK_H
#define MADI_TASK_H
#include "vm.h"

// A call that was started with ~, or something else to wait for, such as a timer
typedef struct madi_task madi_task_t;
struct madi_task {
    struct madi_common o;
    enum { MADI_TASK_PENDING, MADI_TASK_DONE, MADI_TASK_FAILED, MADI_TASK_CANCELLED } state;
    madi_scope_t *scope;     // Where it goes on, or NULL if it isn't a call
    madi_scope_t *args;      // For a message that waits for what it's sent to, or to be sent again
    madi_scope_t *err_scope; // Where the error came from
    madi_scope_t *owner;     // The function that started it, which doesn't end before this does
    madi_task_t *waits_for;
    madi_obj_t *value;        // Or the error
    madi_obj_t *check;        // What a variable can have, for a call that waits for its value, or NULL
    madi_str_t *name;         // Of that variable
    struct madi_rescue *loop; // With C code in the middle of it, only this loop can go on with it
    madi_obj_t *group;        // The session that runs it step by step, or NULL
    double due;
    int fd;          // For a timer that also ends when this is ready, or -1
    short events;    // What poll has to say about it
    uint64_t call;   // Waits for what an isolate gives for the call with this number, or 0. See isolate.c
    uint64_t serves; // In an isolate, the number of the call that it's for, or 0
    int watched;     // Its number while overlaps are looked at, or 0. See overlap.c
    bool is_timer;
    bool is_ready;    // The file is, and not only the time over
    bool is_main;     // The code that a loop is for, not started with ~
    bool is_ending;   // Waits for the calls that it started
    bool is_awaited;  // Others may wait for it
    bool is_cleaning; // Was cancelled, and only does what finally is for. The value is an error of that, or NULL
    bool has_to_stop; // Hasn't started with that yet
};
#define MADI_TASK(v) ((madi_task_t *)(v))
#define MADI_OBJ_IS_TASK(v) (MADI_OBJ(v)->o.view->type == MADI_VM_OF(MADI_OBJ(v))->t_task)

void madi_task_type_init(madi_vm_t *vm);
void madi_task_lib_init(madi_vm_t *vm);
void madi_task_mark_all(madi_vm_t *vm, void (*mark)(madi_obj_t *));
void madi_task_mark_started(madi_scope_t *owner, void (*mark)(madi_obj_t *));
void madi_task_forget_unmarked(madi_vm_t *vm);
madi_task_t *madi_task_new_timer(madi_vm_t *vm, double seconds);
madi_task_t *madi_task_new_watch(madi_vm_t *vm, int fd, short events, double seconds);
madi_task_t *madi_task_new_done(madi_vm_t *vm, madi_obj_t *value);
madi_scope_t *madi_task_start(madi_vm_t *vm, madi_scope_t *self, madi_scope_t *args);
madi_obj_t *madi_task_to_func(madi_vm_t *vm, madi_task_t *t);
madi_task_t *madi_task_of(madi_obj_t *v);
void madi_task_see(madi_vm_t *vm, madi_task_t *t);
madi_obj_t *madi_task_get_value(madi_obj_t *v);
madi_task_t *madi_task_find_inside(madi_obj_t *v);
madi_scope_t *madi_task_next(madi_vm_t *vm);
madi_scope_t *madi_task_pause(madi_vm_t *vm, madi_scope_t *self, madi_scope_t *args, madi_task_t *on);
madi_scope_t *
madi_task_pause_read(madi_vm_t *vm, madi_scope_t *self, madi_obj_t *check, madi_str_t *name, madi_task_t *on);
madi_scope_t *madi_task_end(madi_vm_t *vm, madi_scope_t *ended);
madi_scope_t *madi_task_fail(madi_vm_t *vm);
madi_scope_t *madi_task_wait_for_started(madi_vm_t *vm, madi_scope_t *ended);
// The loop ends, and what was running before it goes on
void madi_task_leave(madi_vm_t *vm);
void madi_task_cancel_started(madi_vm_t *vm, madi_scope_t *scope);
bool madi_task_has_started(madi_scope_t *scope);
void madi_task_note_error(madi_vm_t *vm);
void madi_task_settle(madi_vm_t *vm, madi_task_t *t, int state, madi_obj_t *value);
madi_task_t *madi_task_new(madi_vm_t *vm);
madi_scope_t *madi_vm_send_again(madi_vm_t *vm, madi_scope_t *self, madi_scope_t *args);
#endif
