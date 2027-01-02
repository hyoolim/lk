#ifndef MADI_TYPES_H
#define MADI_TYPES_H
#include "rt/common.h"
#include "rt/ht.h"
#include "rt/num.h"
#include "rt/text.h"
#include "rt/vec.h"

// foward decl of all types
typedef struct madi_obj madi_bool_t;
typedef struct madi_char madi_char_t;
typedef struct madi_cptr madi_cptr_t;
typedef struct madi_charset madi_charset_t;
typedef struct madi_code madi_code_t;
typedef struct madi_env madi_env_t;
typedef struct madi_func madi_func_t;
typedef struct madi_cfunc madi_cfunc_t;
typedef struct madi_gfunc madi_gfunc_t;
typedef struct madi_lfunc madi_lfunc_t;
typedef struct madi_sig madi_sig_t;
typedef struct madi_gc madi_gc_t;
typedef struct madi_hold madi_hold_t;
typedef struct madi_instr madi_instr_t;
typedef struct madi_seq madi_list_t;
typedef struct madi_map madi_map_t;
typedef struct madi_mirror madi_mirror_t;
typedef struct madi_num madi_num_t;
typedef struct madi_obj madi_obj_t;
typedef struct madi_parser madi_parser_t;
typedef struct madi_prec madi_prec_t;
typedef struct madi_limit madi_limit_t;
typedef struct madi_open madi_open_t;
typedef struct madi_rand madi_rand_t;
typedef struct madi_record madi_record_t;
typedef struct madi_scope madi_scope_t;
typedef struct madi_layout madi_layout_t;
typedef struct madi_slots madi_slots_t;
typedef struct madi_seq madi_seq_t;
typedef struct madi_seq madi_str_t;
typedef struct madi_vm madi_vm_t;

// common data for all madi objs
typedef void madi_view_alloc_func_t(madi_obj_t *self, madi_obj_t *parent);
#define MADI_OBJ_DEF_MARK_FUNC(name) void name(madi_obj_t *self, void (*mark)(madi_obj_t * self))
typedef MADI_OBJ_DEF_MARK_FUNC(madi_view_mark_func_t);
typedef void madi_view_free_func_t(madi_obj_t *self);
typedef struct madi_view madi_view_t;
struct madi_common {
    madi_slots_t *slots;
    madi_vm_t *vm;
    madi_view_t *view;
    struct {
        bool is_marked;
        bool isref;      // A scope that something keeps, so the next call can't use it again
        bool is_frozen;  // Not about marking, but takes no extra space here
        bool is_watched; // Same, for what a lookup went through that code remembers, see madi_obj_find_cached
        bool has_direct; // A list that can have numbers and characters without an object, see val_t
        bool is_copy;    // Was passed to an isolate, see parcel.c
        bool no_direct;  // One that had to give them objects once, and would have to look at all of its items again
        uint8_t settled; // Code that most collections leave out, see gc.c. 2 if it leads to something that they don't
        uint32_t id;     // Same, set once something asks for it
    } mark;
    uint64_t made; // What madi_vm.moment was then
};

// An object, a whole number with the lowest bit set, or a character with only the second one. The compact steps use
// these, and lists, variables and fields can have them inside. MADI_SEQ_DATA and madi_obj_get_value_from_slot turn them
// into objects, so nothing else has to know
typedef uintptr_t val_t;
#define MADI_IS_INT(v) (((val_t)(v)) & 1)
#define MADI_IS_CHAR(v) (((val_t)(v) & 3) == 2)
#define MADI_IS_DIRECT(v) (((val_t)(v) & 3) != 0) // Not an object
#define MADI_TO_CHAR(v) ((uint32_t)((val_t)(v) >> 2))
#define MADI_FROM_CHAR(c) (((val_t)(c) << 2) | 2)
#define MADI_TO_INT(v) ((intptr_t)(v) >> 1)
#define MADI_FROM_INT(i) (((val_t)(i) << 1) | 1)
#define MADI_FITS_INT(i) ((i) >= INTPTR_MIN / 2 && (i) <= INTPTR_MAX / 2)

// used by ext - can't be in lib.h due to bootstrapping issues
typedef void madi_cfunc_madi_t(madi_obj_t *self, madi_scope_t *local);
typedef madi_obj_t *madi_cfunc_r0_t(madi_obj_t *self);
typedef madi_obj_t *madi_cfunc_r1_t(madi_obj_t *self, madi_obj_t *a0type);
typedef madi_obj_t *madi_cfunc_r2_t(madi_obj_t *self, madi_obj_t *a0type, madi_obj_t *a1type);
typedef madi_obj_t *madi_cfunc_r3_t(madi_obj_t *self, madi_obj_t *a0type, madi_obj_t *a1type, madi_obj_t *a2type);
typedef madi_obj_t *
madi_cfunc_r4_t(madi_obj_t *self, madi_obj_t *a0type, madi_obj_t *a1type, madi_obj_t *a2type, madi_obj_t *a3type);
typedef madi_obj_t *madi_cfunc_r5_t(madi_obj_t *self,
                                    madi_obj_t *a0type,
                                    madi_obj_t *a1type,
                                    madi_obj_t *a2type,
                                    madi_obj_t *a3type,
                                    madi_obj_t *a4type);
typedef void madi_cfunc_v0_t(madi_obj_t *self);
typedef void madi_cfunc_v1_t(madi_obj_t *self, madi_obj_t *a0type);
typedef void madi_cfunc_v2_t(madi_obj_t *self, madi_obj_t *a0type, madi_obj_t *a1type);
typedef void madi_cfunc_v3_t(madi_obj_t *self, madi_obj_t *a0type, madi_obj_t *a1type, madi_obj_t *a2type);
typedef void
madi_cfunc_v4_t(madi_obj_t *self, madi_obj_t *a0type, madi_obj_t *a1type, madi_obj_t *a2type, madi_obj_t *a3type);
typedef void madi_cfunc_v5_t(madi_obj_t *self,
                             madi_obj_t *a0type,
                             madi_obj_t *a1type,
                             madi_obj_t *a2type,
                             madi_obj_t *a3type,
                             madi_obj_t *a4type);

#define MADI_CHAR(obj) ((madi_char_t *)(obj))
#define MADI_CHARSET(obj) ((madi_charset_t *)(obj))
#define MADI_CODE(obj) ((madi_code_t *)(obj))
#define MADI_FUNC(obj) ((madi_func_t *)(obj))
#define MADI_FUNC_IS_ASSIGNED (1 << 1)
#define MADI_FUNC_IS_CHECKED (1 << 2)
#define MADI_FUNC_IS_READY (1 << 3)     // Copies have the same arguments, so nothing has to be read again
#define MADI_FUNC_STOPS_EARLY (1 << 4)  // The && of every object and the ones like it, see decide in vm.c
#define MADI_FUNC_IS_ASKING (1 << 5)    // Its name ends with ?, so it can only change what it made
#define MADI_FUNC_IS_READ_ONLY (1 << 6) // From read_only, which is the same for any function
#define MADI_FUNC_IS_DRAWING (1 << 7)   // A read_only one that says what's on the screen, which its errors are about
#define MADI_FUNC_KEEPS_PROMISE (MADI_FUNC_IS_ASKING | MADI_FUNC_IS_READ_ONLY)
#define MADI_FUNC_GET_REASON(func) \
    (MADI_HAS_OPTION((func)->cf.opts, MADI_FUNC_IS_DRAWING) ? MADI_REASON_DRAWING : MADI_REASON_READ_ONLY)
#define MADI_CFUNC(obj) ((madi_cfunc_t *)(obj))
#define MADI_GFUNC(obj) ((madi_gfunc_t *)(obj))
#define MADI_LFUNC(obj) ((madi_lfunc_t *)(obj))
#define MADI_SIG(obj) ((madi_sig_t *)(obj))
#define MADI_GC(obj) ((madi_gc_t *)(obj))
#define MADI_HOLD(obj) ((madi_hold_t *)(obj))
#define MADI_INSTR(obj) ((madi_instr_t *)(obj))
#define MADI_INSTR_HAS_MSG_ARGS (1 << 0)
#define MADI_INSTR_IS_END (1 << 1)
#define MADI_INSTR_HAS_WORDS (1 << 2)
#define MADI_INSTR_IS_GET (1 << 3) // @hello instead of hello
#define MADI_INSTR_IS_START (1 << 4)
#define MADI_INSTR_MAY_HIDE (1 << 5) // x :=* 1 in old code, see old_code.madi
#define MADI_LIMIT(obj) ((madi_limit_t *)(obj))
#define MADI_OPEN(obj) ((madi_open_t *)(obj))
#define MADI_LIST(obj) ((madi_list_t *)(obj))
#define MADI_MAP(obj) ((madi_map_t *)(obj))
#define MADI_MIRROR(obj) ((madi_mirror_t *)(obj))
#define MADI_NUM(obj) ((madi_num_t *)(obj))
#define MADI_OBJ(obj) ((madi_obj_t *)(obj))
#define MADI_PARSER(obj) ((madi_parser_t *)(obj))
#define MADI_PREC(obj) ((madi_prec_t *)(obj))
#define MADI_RAND(obj) ((madi_rand_t *)(obj))
#define MADI_RAND_N 624
#define MADI_RECORD(obj) ((madi_record_t *)(obj))
#define MADI_SCOPE(obj) ((madi_scope_t *)(obj))
#define MADI_SEQ(obj) ((madi_seq_t *)(obj))
#define MADI_STR(obj) ((madi_str_t *)(obj))
#define MADI_VM_OF(obj) ((obj)->o.vm)
#endif
