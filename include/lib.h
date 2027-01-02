#ifndef MADI_LIB_H
#define MADI_LIB_H
#include "bool.h"
#include "char.h"
#include "charset.h"
#include "code.h"
#include "command.h"
#include "coverage.h"
#include "cptr.h"
#include "csv.h"
#include "dir.h"
#include "dl.h"
#include "bytes.h"
#include "rows.h"
#include "encode.h"
#include "env.h"
#include "err.h"
#include "file.h"
#include "func.h"
#include "gc.h"
#include "hold.h"
#include "instr.h"
#include "json.h"
#include "lib.h"
#include "list.h"
#include "made.h"
#include "map.h"
#include "mirror.h"
#include "num.h"
#include "obj.h"
#include "pack.h"
#include "parcel.h"
#include "password.h"
#include "parser.h"
#include "pipe.h"
#include "rand.h"
#include "record.h"
#include "scope.h"
#include "seq.h"
#include "show.h"
#include "machine.h"
#include "snapshot.h"
#include "socket.h"
#include "state.h"
#include "str.h"
#include "toml.h"
#include "types.h"
#include "vec.h"
#include "view.h"
#include "vm.h"
#include "isolate.h"

// ext shortcuts
#define MADI_ARG(i) (assert(local != NULL && 0 <= (i) && (i) < local->argc), MADI_OBJ(VEC_AT_PTR(&local->stack, (i))))
#define MADI_DONE return
#define MADI_RETURN(v) \
    do { \
        madi_obj_t *_r = MADI_OBJ(v); \
        assert(_r != NULL); \
        madi_scope_stack_push(local->caller, _r); \
        MADI_DONE; \
    } while (0)
#define MADI_GOTO(name) (name(self, local))

#define MADI_CHAR_DATA(v) (MADI_CHAR(v)->data)
#define MADI_CHARSET_DATA(v) (&MADI_CHARSET(v)->data)
#define MADI_NUM_TO_DOUBLE(v) num_to_double(MADI_NUM(v)->data)
#define MADI_NUM_TO_INDEX(v) madi_num_to_index(MADI_NUM(v))
#define MADI_STR_TO_CSTR(v) (vec_str_to_cstr(MADI_SEQ_DATA(v)))
#define MADI_SEQ_DATA(v) (madi_seq_get_data(MADI_OBJ(v)))
#define MADI_SEQ_RAW_DATA(v) (&MADI_SEQ(v)->data) // Its items can be whole numbers without an object
#define MADI_FALSE (MADI_VM->t_false)
#define MADI_NIL (MADI_VM->t_nil)
#define MADI_MAP_DATA(v) (&MADI_MAP(v)->data)
#define MADI_TRUE (MADI_VM->t_true)
#define MADI_VM (MADI_VM_OF(self))

#define MADI_HAS_OPTION(v, o) ((v) & (o))
#define MADI_SET_OPTION(v, o) ((v) |= (o))
#define MADI_CLEAR_OPTION(v, o) ((v) &= ~(o))
#endif
