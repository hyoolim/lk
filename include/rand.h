#ifndef MADI_RAND_H
#define MADI_RAND_H
#include "types.h"

// type
struct madi_rand {
    struct madi_common o;
    madi_num_t *seed;
    int mti;
    unsigned long mt[MADI_RAND_N];
};

// ext map
void madi_rand_ext_init(madi_vm_t *vm);
#endif
