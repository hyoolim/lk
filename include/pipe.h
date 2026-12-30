#ifndef MADI_PIPE_H
#define MADI_PIPE_H
#include "types.h"

// init
void madi_pipe_type_init(madi_vm_t *vm);
void madi_pipe_lib_init(madi_vm_t *vm);

// update
void madi_pipe_close(madi_obj_t *self);
void madi_pipe_flush(madi_obj_t *self);
void madi_pipe_init(madi_obj_t *self, madi_str_t *cmd);
void madi_pipe_open(madi_obj_t *self, madi_str_t *mode);
void madi_pipe_write_str(madi_obj_t *self, madi_str_t *text);

// info
madi_str_t *madi_pipe_read_num(madi_obj_t *self, madi_num_t *length);
madi_str_t *madi_pipe_read_all(madi_obj_t *self);
madi_str_t *madi_pipe_read_until_char(madi_obj_t *self, madi_char_t *until);
madi_str_t *madi_pipe_read_until_charset(madi_obj_t *self, madi_charset_t *until);
#endif
