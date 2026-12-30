#ifndef LK_SEQ_H
#define LK_SEQ_H
#include "types.h"

// type
struct lk_seq {
    struct lk_common o;
    vec_t data;
};

// How many items a list has, or characters a text
static inline int lk_seq_size(const vec_t *self) {
    return self->buf->item_size == sizeof(uint8_t) ? text_length(self) : self->length;
}

// Its items as objects
void lk_seq_make_objects(lk_obj_t *self);
static inline vec_t *lk_seq_get_data(lk_obj_t *self) {
    if (LK_SEQ(self)->o.mark.has_direct)
        lk_seq_make_objects(self);

    return &LK_SEQ(self)->data;
}

// ext map
void lk_seq_type_init(lk_vm_t *vm);
void lk_seq_lib_init(lk_vm_t *vm);

// Raises unless a range can be replaced, which includes what comes right after the end
void lk_seq_check_range(lk_obj_t *self, int from, int to);
bool lk_seq_concat(lk_obj_t *self, lk_obj_t *func, lk_obj_t *other);
#endif
