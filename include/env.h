#ifndef MADI_ENV_H
#define MADI_ENV_H
#include "types.h"

// type
struct madi_env {
    struct madi_common o;
};

// init
void madi_env_ext_init(madi_vm_t *vm);
#endif
