#ifndef MADI_FILE_H
#define MADI_FILE_H
#include "types.h"

// init
void madi_file_type_init(madi_vm_t *vm);
void madi_file_lib_init(madi_vm_t *vm);

madi_str_t *madi_file_to_absolute(madi_vm_t *vm, madi_str_t *path);

// Shared with folders
noreturn void madi_file_raise(madi_vm_t *vm, const char *what, madi_str_t *path);

// Shared with pipes
FILE *madi_file_get_stream(madi_obj_t *self);
FILE *madi_file_check_stream(madi_obj_t *self);
int madi_file_check_length(madi_num_t *length);
madi_str_t *madi_file_check_read(madi_obj_t *self, vec_t *read);

// update
void madi_file_close(madi_obj_t *self);
void madi_file_delete(madi_obj_t *self);
void madi_file_flush(madi_obj_t *self);
void madi_file_move(madi_obj_t *self, madi_str_t *dest);
void madi_file_open(madi_obj_t *self, madi_str_t *mode);
void madi_file_write(madi_obj_t *self, madi_str_t *text);

// info
madi_bool_t *madi_file_is_directory(madi_obj_t *self);
madi_bool_t *madi_file_is_executable(madi_obj_t *self);
madi_bool_t *madi_file_exists(madi_obj_t *self);
madi_str_t *madi_file_read(madi_obj_t *self, madi_num_t *length);
madi_str_t *madi_file_read_all(madi_obj_t *self);
madi_str_t *madi_file_read_until(madi_obj_t *self, madi_str_t *until);
madi_str_t *madi_file_read_until_char(madi_obj_t *self, madi_char_t *until);
madi_str_t *madi_file_read_until_charset(madi_obj_t *self, madi_charset_t *until);
madi_bool_t *madi_file_is_readable(madi_obj_t *self);
madi_num_t *madi_file_size(madi_obj_t *self);
madi_bool_t *madi_file_is_writable(madi_obj_t *self);
#endif
