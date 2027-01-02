#ifndef MADI_SEQ_H
#define MADI_SEQ_H
#include "types.h"

// type
struct madi_seq {
    struct madi_common o;
    vec_t data;
};

// How many items a list has, or characters a text
static inline int madi_seq_size(const vec_t *self) {
    return self->buf->item_size == sizeof(uint8_t) ? text_length(self) : self->length;
}

// Its items as objects
void madi_seq_make_objects(madi_obj_t *self);
static inline vec_t *madi_seq_get_data(madi_obj_t *self) {
    if (MADI_SEQ(self)->o.mark.has_direct)
        madi_seq_make_objects(self);

    return &MADI_SEQ(self)->data;
}

// ext map
void madi_seq_type_init(madi_vm_t *vm);
void madi_seq_lib_init(madi_vm_t *vm);

// Raises unless a range can be replaced, which includes what comes right after the end
void madi_seq_check_range(madi_obj_t *self, int from, int to);

// Only keeps a part. A negative start counts from the end, and a negative length is how many to leave out there
void madi_seq_cut(madi_obj_t *self, int start, int length);
madi_obj_t *madi_seq_concat(madi_obj_t *self, madi_obj_t *func, madi_obj_t *other);
int madi_seq_read_take(madi_num_t *number);
int madi_seq_read_drop(madi_num_t *number);
#endif
