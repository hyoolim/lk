#ifndef LK_TASK_H
#define LK_TASK_H
#include "vm.h"

// A call that was started with ~, or something else to wait for, such as a timer
typedef struct lk_task lk_task_t;
struct lk_task {
    struct lk_common o;
    enum { LK_TASK_PENDING, LK_TASK_DONE, LK_TASK_FAILED, LK_TASK_CANCELLED } state;
    lk_scope_t *scope;    // Where it goes on, or NULL if it isn't a call
    lk_scope_t *args;     // For a message that waits for what it's sent to, or to be sent again
    lk_scope_t *errscope; // Where the error came from
    lk_scope_t *owner;    // The function that started it, which doesn't end before this does
    lk_task_t *waits_for;
    lk_obj_t *value;        // Or the error
    lk_obj_t *check;        // What a variable can have, for a call that waits for its value, or NULL
    lk_str_t *name;         // Of that variable
    struct lk_rescue *loop; // With C code in the middle of it, only this loop can go on with it
    lk_obj_t *group;        // The session that runs it step by step, or NULL
    double due;
    bool is_timer;
    bool is_main;    // The code that a loop is for, not started with ~
    bool is_ending;  // Waits for the calls that it started
    bool is_awaited; // Others may wait for it
};
#define LK_TASK(v) ((lk_task_t *)(v))
#define LK_OBJ_ISTASK(v) (LK_OBJ(v)->o.view->type == LK_VM(LK_OBJ(v))->t_task)

void lk_task_type_init(lk_vm_t *vm);
void lk_task_lib_init(lk_vm_t *vm);
void lk_task_mark_all(lk_vm_t *vm, void (*mark)(lk_obj_t *));
void lk_task_mark_started(lk_scope_t *owner, void (*mark)(lk_obj_t *));
void lk_task_forget_unmarked(lk_vm_t *vm);
lk_task_t *lk_task_new_timer(lk_vm_t *vm, double seconds);
lk_task_t *lk_task_new_done(lk_vm_t *vm, lk_obj_t *value);
lk_scope_t *lk_task_start(lk_vm_t *vm, lk_scope_t *self, lk_scope_t *args);
lk_obj_t *lk_task_to_func(lk_vm_t *vm, lk_task_t *t);
lk_task_t *lk_task_of(lk_obj_t *v);
void lk_task_see(lk_vm_t *vm, lk_task_t *t);
lk_obj_t *lk_task_get_value(lk_obj_t *v);
lk_task_t *lk_task_find_inside(lk_obj_t *v);
lk_scope_t *lk_task_next(lk_vm_t *vm);
lk_scope_t *lk_task_pause(lk_vm_t *vm, lk_scope_t *self, lk_scope_t *args, lk_task_t *on);
lk_scope_t *lk_task_pause_read(lk_vm_t *vm, lk_scope_t *self, lk_obj_t *check, lk_str_t *name, lk_task_t *on);
lk_scope_t *lk_task_end(lk_vm_t *vm, lk_scope_t *ended);
lk_scope_t *lk_task_fail(lk_vm_t *vm);
lk_scope_t *lk_task_wait_for_started(lk_vm_t *vm, lk_scope_t *ended);
// The loop ends, and what was running before it goes on
void lk_task_leave(lk_vm_t *vm);
void lk_task_cancel_started(lk_vm_t *vm, lk_scope_t *scope);
lk_scope_t *lk_vm_send_again(lk_vm_t *vm, lk_scope_t *self, lk_scope_t *args);
#endif
