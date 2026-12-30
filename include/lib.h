#ifndef MADI_LIB_H
#define MADI_LIB_H
#include "bool.h"
#include "char.h"
#include "charset.h"
#include "code.h"
#include "cptr.h"
#include "dir.h"
#include "dl.h"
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
#include "parser.h"
#include "pipe.h"
#include "rand.h"
#include "record.h"
#include "scope.h"
#include "seq.h"
#include "show.h"
#include "socket.h"
#include "str.h"
#include "types.h"
#include "vec.h"
#include "view.h"
#include "vm.h"

// ext shortcuts
#define ARG(i) (assert(local != NULL && 0 <= (i) && (i) < local->argc), MADI_OBJ(VEC_ATPTR(&local->stack, (i))))
#define DONE return
#define RETURN(v) \
    do { \
        madi_obj_t *_r = MADI_OBJ(v); \
        assert(_r != NULL); \
        madi_scope_stack_push(local->caller, _r); \
        DONE; \
    } while (0)
#define GOTO(name) (name(self, local))

#define CHAR(v) (MADI_CHAR(v)->data)
#define CHARSET(v) (&MADI_CHARSET(v)->data)
#define CNUMBER(v) num_to_double(MADI_NUMBER(v)->data)
#define CSIZE(v) madi_num_to_index(MADI_NUMBER(v))
#define CSTRING(v) (vec_str_tocstr(VEC(v)))
#define VEC(v) (madi_seq_get_data(MADI_OBJ(v)))
#define RAW_VEC(v) (&MADI_SEQ(v)->data) // Its items can be whole numbers without an object
#define FALSE (VM->t_false)
#define NIL (VM->t_nil)
#define QPHASH(v) (&MADI_MAP(v)->data)
#define TRUE (VM->t_true)
#define VM (MADI_VM(self))

#define CHKOPT(v, o) ((v) & (o))
#define SETOPT(v, o) ((v) |= (o))
#define CLROPT(v, o) ((v) &= ~(o))
#endif
