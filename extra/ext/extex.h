#ifndef LK_EXTEX_H
#define LK_EXTEX_H
#include "lib.h"

// type
typedef struct {
    struct lk_common o;
    lk_num_t *x;
    lk_num_t *y;
} lk_extex_t;

#define LK_EXTEX(v) ((lk_extex_t *)(v))

// ext map - called when the library is loaded
void lk_extex_libinit(lk_vm_t *vm);
#endif
