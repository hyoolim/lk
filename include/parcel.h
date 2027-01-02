#ifndef MADI_PARCEL_H
#define MADI_PARCEL_H
#include "types.h"

// type
// A value as bytes, for a thread that has no access to the objects of this one. See parcel.c
struct madi_parcel {
    struct madi_common o;
    uint8_t *data; // From malloc, so that another thread can free it
    size_t length;
    size_t capacity;
};
#define MADI_PARCEL(v) ((struct madi_parcel *)(v))

// ext map
void madi_parcel_type_init(madi_vm_t *vm);
void madi_parcel_lib_init(madi_vm_t *vm);

// new
madi_obj_t *madi_parcel_new(madi_vm_t *vm, uint8_t *data, size_t length);

// info
madi_obj_t *madi_parcel_read_plain(madi_obj_t *self);
#endif
