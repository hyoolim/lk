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
typedef struct madi_rand madi_rand_t;
typedef struct madi_record madi_record_t;
typedef struct madi_scope madi_scope_t;
typedef struct madi_layout madi_layout_t;
typedef struct madi_slots madi_slots_t;
typedef struct madi_seq madi_seq_t;
typedef struct madi_seq madi_str_t;
typedef struct madi_vec madi_vec_t;
typedef struct madi_vm madi_vm_t;

// common data for all madi objs
typedef void madi_viewallocfunc_t(madi_obj_t *self, madi_obj_t *parent);
#define MADI_OBJ_DEFMARKFUNC(name) void name(madi_obj_t *self, void (*mark)(madi_obj_t * self))
typedef MADI_OBJ_DEFMARKFUNC(madi_viewmarkfunc_t);
typedef void madi_viewfreefunc_t(madi_obj_t *self);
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
        bool no_direct;  // One that had to give them objects once, and would have to look at all of its items again
        uint32_t id;     // Same, set once something asks for it
    } mark;
    uint64_t made; // What madi_vm.moment was then
};

// An object, a whole number with the lowest bit set, or a character with only the second one. The compact steps use
// these, and lists, variables and fields can have them inside. VEC and madi_obj_get_value_from_slot turn them into
// objects, so nothing else has to know
typedef uintptr_t val_t;
#define IS_INT(v) (((val_t)(v)) & 1)
#define IS_CHAR(v) (((val_t)(v) & 3) == 2)
#define IS_DIRECT(v) (((val_t)(v) & 3) != 0) // Not an object
#define TO_CHAR(v) ((uint32_t)((val_t)(v) >> 2))
#define FROM_CHAR(c) (((val_t)(c) << 2) | 2)
#define TO_INT(v) ((intptr_t)(v) >> 1)
#define FROM_INT(i) (((val_t)(i) << 1) | 1)
#define FITS_INT(i) ((i) >= INTPTR_MIN / 2 && (i) <= INTPTR_MAX / 2)
#define OBJ(v) ((madi_obj_t *)(v))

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
typedef void madi_cfuncfunc_t(madi_obj_t *self, madi_scope_t *local);

#define MADI_CHAR(obj) ((madi_char_t *)(obj))
#define MADI_CHARSET(obj) ((madi_charset_t *)(obj))
#define MADI_CODE(obj) ((madi_code_t *)(obj))
#define MADI_FUNC(obj) ((madi_func_t *)(obj))
#define MADI_FUNCOASSIGNED (1 << 1)
#define MADI_FUNCOCHECKED (1 << 2)
#define MADI_FUNCOREADY (1 << 3)      // Copies have the same arguments, so nothing has to be read again
#define MADI_FUNCOSTOPSEARLY (1 << 4) // The && of every object and the ones like it, see decide in vm.c
#define MADI_FUNCOASKING (1 << 5)     // Its name ends with ?, so it can only change what it made
#define MADI_CFUNC(obj) ((madi_cfunc_t *)(obj))
#define MADI_GFUNC(obj) ((madi_gfunc_t *)(obj))
#define MADI_LFUNC(obj) ((madi_lfunc_t *)(obj))
#define MADI_SIG(obj) ((madi_sig_t *)(obj))
#define MADI_GC(obj) ((madi_gc_t *)(obj))
#define MADI_HOLD(obj) ((madi_hold_t *)(obj))
#define MADI_INSTR(obj) ((madi_instr_t *)(obj))
#define MADI_INSTROHASMSGARGS (1 << 0)
#define MADI_INSTROEND (1 << 1)
#define MADI_INSTROHASWORDS (1 << 2)
#define MADI_INSTROISGET (1 << 3) // @hello instead of hello
#define MADI_INSTROSTART (1 << 4)
#define MADI_LIMIT(obj) ((madi_limit_t *)(obj))
#define MADI_LIST(obj) ((madi_list_t *)(obj))
#define MADI_VEC(obj) ((madi_list_t *)(obj))
#define MADI_MAP(obj) ((madi_map_t *)(obj))
#define MADI_MIRROR(obj) ((madi_mirror_t *)(obj))
#define MADI_NUMBER(obj) ((madi_num_t *)(obj))
#define MADI_OBJ(obj) ((madi_obj_t *)(obj))
#define MADI_PARSER(obj) ((madi_parser_t *)(obj))
#define MADI_PREC(obj) ((madi_prec_t *)(obj))
#define MADI_RANDOM(obj) ((madi_rand_t *)(obj))
#define MADI_RANDOM_N 624
#define MADI_RECORD(obj) ((madi_record_t *)(obj))
#define MADI_SCOPE(obj) ((madi_scope_t *)(obj))
#define MADI_SEQ(obj) ((madi_seq_t *)(obj))
#define MADI_STRING(obj) ((madi_str_t *)(obj))
#define MADI_VECTOR(obj) ((madi_vec_t *)(obj))
#define MADI_VM(obj) ((obj)->o.vm)
#endif
