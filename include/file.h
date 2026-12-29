#ifndef LK_FILE_H
#define LK_FILE_H
#include "types.h"

// init
void lk_file_type_init(lk_vm_t *vm);
void lk_file_lib_init(lk_vm_t *vm);

// new
lk_obj_t *lk_file_new_with_path(lk_vm_t *vm, lk_str_t *path);

// Shared with pipes
FILE *lk_file_get_stream(lk_obj_t *self);
FILE *lk_file_check_stream(lk_obj_t *self);
int lk_file_check_length(lk_num_t *length);
lk_str_t *lk_file_check_read(lk_obj_t *self, vec_t *read);

// update
void lk_file_close(lk_obj_t *self);
void lk_file_delete(lk_obj_t *self);
void lk_file_flush(lk_obj_t *self);
void lk_file_init(lk_obj_t *self, lk_str_t *path);
void lk_file_move_str(lk_obj_t *self, lk_str_t *dest);
void lk_file_open(lk_obj_t *self, lk_str_t *mode);
void lk_file_write_str(lk_obj_t *self, lk_str_t *text);

// info
lk_bool_t *lk_file_is_directory(lk_obj_t *self);
lk_bool_t *lk_file_is_executable(lk_obj_t *self);
lk_bool_t *lk_file_is_exists(lk_obj_t *self);
lk_str_t *lk_file_read_num(lk_obj_t *self, lk_num_t *length);
lk_str_t *lk_file_read_all(lk_obj_t *self);
lk_str_t *lk_file_read_until_char(lk_obj_t *self, lk_char_t *until);
lk_str_t *lk_file_read_until_charset(lk_obj_t *self, lk_charset_t *until);
lk_bool_t *lk_file_is_readable(lk_obj_t *self);
lk_num_t *lk_file_size(lk_obj_t *self);
lk_bool_t *lk_file_is_writable(lk_obj_t *self);
#endif
