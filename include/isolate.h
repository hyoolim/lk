#ifndef MADI_ISOLATE_H
#define MADI_ISOLATE_H
#include "task.h"
#include "types.h"

// ext map
void madi_isolate_type_init(madi_vm_t *vm);
void madi_isolate_lib_init(madi_vm_t *vm);

// For waiting, see task.c
int madi_isolate_get_file(madi_vm_t *vm);
bool madi_isolate_read_messages(madi_vm_t *vm);
bool madi_isolate_wait(madi_vm_t *vm);
void madi_isolate_cancel(madi_vm_t *vm, madi_task_t *t);
void madi_isolate_mark_calls(madi_vm_t *vm, void (*mark)(madi_obj_t *));

// For a call that was cancelled while it works, see vm.c
bool madi_isolate_has_to_stop(madi_vm_t *vm);
void madi_isolate_check_stop(madi_vm_t *vm, madi_scope_t *self);

// Raises in an isolate, for what's about the whole program
void madi_isolate_refuse(madi_vm_t *vm, const char *what);

void madi_isolate_end_all(madi_vm_t *vm);
#endif
