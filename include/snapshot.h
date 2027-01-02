#ifndef MADI_SNAPSHOT_H
#define MADI_SNAPSHOT_H
#include "types.h"

// ext map
void madi_snapshot_type_init(madi_vm_t *vm);
void madi_snapshot_lib_init(madi_vm_t *vm);

// Have to come right before a slot with a value or a map changes, if that's older than what's noted
void madi_note_slot(madi_vm_t *vm, madi_obj_t *self, struct madi_slot *slot);
void madi_note_map(madi_vm_t *vm, madi_map_t *map);
void madi_mark_notes(madi_vm_t *vm, void (*mark)(madi_obj_t *));
void madi_free_notes(madi_vm_t *vm);
#endif
