#ifndef MADI_EXTEX_H
#define MADI_EXTEX_H
#include "lib.h"

// type
typedef struct {
    struct madi_common o;
    madi_num_t *x;
    madi_num_t *y;
} madi_extex_t;

#define MADI_EXTEX(v) ((madi_extex_t *)(v))

// ext map - called when the library is loaded
void madi_extex_libinit(madi_vm_t *vm);
#endif
