#ifndef LK_TYPES_H
#define LK_TYPES_H
#include "rt/common.h"
#include "rt/ht.h"
#include "rt/num.h"
#include "rt/text.h"
#include "rt/vec.h"

// foward decl of all types
typedef struct lk_obj lk_bool_t;
typedef struct lk_char lk_char_t;
typedef struct lk_cptr lk_cptr_t;
typedef struct lk_charset lk_charset_t;
typedef struct lk_code lk_code_t;
typedef struct lk_env lk_env_t;
typedef struct lk_func lk_func_t;
typedef struct lk_cfunc lk_cfunc_t;
typedef struct lk_gfunc lk_gfunc_t;
typedef struct lk_lfunc lk_lfunc_t;
typedef struct lk_sig lk_sig_t;
typedef struct lk_gc lk_gc_t;
typedef struct lk_hold lk_hold_t;
typedef struct lk_instr lk_instr_t;
typedef struct lk_seq lk_list_t;
typedef struct lk_map lk_map_t;
typedef struct lk_mirror lk_mirror_t;
typedef struct lk_num lk_num_t;
typedef struct lk_obj lk_obj_t;
typedef struct lk_parser lk_parser_t;
typedef struct lk_prec lk_prec_t;
typedef struct lk_limit lk_limit_t;
typedef struct lk_rand lk_rand_t;
typedef struct lk_record lk_record_t;
typedef struct lk_scope lk_scope_t;
typedef struct lk_layout lk_layout_t;
typedef struct lk_slots lk_slots_t;
typedef struct lk_seq lk_seq_t;
typedef struct lk_seq lk_str_t;
typedef struct lk_vec lk_vec_t;
typedef struct lk_vm lk_vm_t;

// common data for all madi objs
typedef void lk_viewallocfunc_t(lk_obj_t *self, lk_obj_t *parent);
#define LK_OBJ_DEFMARKFUNC(name) void name(lk_obj_t *self, void (*mark)(lk_obj_t * self))
typedef LK_OBJ_DEFMARKFUNC(lk_viewmarkfunc_t);
typedef void lk_viewfreefunc_t(lk_obj_t *self);
typedef struct lk_view lk_view_t;
struct lk_common {
    lk_slots_t *slots;
    lk_vm_t *vm;
    lk_view_t *view;
    struct {
        bool is_marked;
        bool isref;      // A scope that something keeps, so the next call can't use it again
        bool is_frozen;  // Not about marking, but takes no extra space here
        bool is_watched; // Same, for what a lookup went through that code remembers, see lk_obj_find_cached
        bool has_direct; // A list that can have numbers and characters without an object, see val_t
        bool no_direct;  // One that had to give them objects once, and would have to look at all of its items again
        uint32_t id;     // Same, set once something asks for it
    } mark;
    uint64_t made; // What lk_vm.moment was then
};

// An object, a whole number with the lowest bit set, or a character with only the second one. The compact steps use
// these, and lists, variables and fields can have them inside. VEC and lk_obj_get_value_from_slot turn them into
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
#define OBJ(v) ((lk_obj_t *)(v))

// used by ext - can't be in lib.h due to bootstrapping issues
typedef void lk_cfunc_lk_t(lk_obj_t *self, lk_scope_t *local);
typedef lk_obj_t *lk_cfunc_r0_t(lk_obj_t *self);
typedef lk_obj_t *lk_cfunc_r1_t(lk_obj_t *self, lk_obj_t *a0type);
typedef lk_obj_t *lk_cfunc_r2_t(lk_obj_t *self, lk_obj_t *a0type, lk_obj_t *a1type);
typedef lk_obj_t *lk_cfunc_r3_t(lk_obj_t *self, lk_obj_t *a0type, lk_obj_t *a1type, lk_obj_t *a2type);
typedef lk_obj_t *lk_cfunc_r4_t(lk_obj_t *self, lk_obj_t *a0type, lk_obj_t *a1type, lk_obj_t *a2type, lk_obj_t *a3type);
typedef lk_obj_t *
lk_cfunc_r5_t(lk_obj_t *self, lk_obj_t *a0type, lk_obj_t *a1type, lk_obj_t *a2type, lk_obj_t *a3type, lk_obj_t *a4type);
typedef void lk_cfunc_v0_t(lk_obj_t *self);
typedef void lk_cfunc_v1_t(lk_obj_t *self, lk_obj_t *a0type);
typedef void lk_cfunc_v2_t(lk_obj_t *self, lk_obj_t *a0type, lk_obj_t *a1type);
typedef void lk_cfunc_v3_t(lk_obj_t *self, lk_obj_t *a0type, lk_obj_t *a1type, lk_obj_t *a2type);
typedef void lk_cfunc_v4_t(lk_obj_t *self, lk_obj_t *a0type, lk_obj_t *a1type, lk_obj_t *a2type, lk_obj_t *a3type);
typedef void
lk_cfunc_v5_t(lk_obj_t *self, lk_obj_t *a0type, lk_obj_t *a1type, lk_obj_t *a2type, lk_obj_t *a3type, lk_obj_t *a4type);
typedef void lk_cfuncfunc_t(lk_obj_t *self, lk_scope_t *local);

#define LK_CHAR(obj) ((lk_char_t *)(obj))
#define LK_CHARSET(obj) ((lk_charset_t *)(obj))
#define LK_CODE(obj) ((lk_code_t *)(obj))
#define LK_FUNC(obj) ((lk_func_t *)(obj))
#define LK_FUNCOASSIGNED (1 << 1)
#define LK_FUNCOCHECKED (1 << 2)
#define LK_FUNCOREADY (1 << 3)      // Copies have the same arguments, so nothing has to be read again
#define LK_FUNCOSTOPSEARLY (1 << 4) // The && of every object and the ones like it, see decide in vm.c
#define LK_FUNCOASKING (1 << 5)     // Its name ends with ?, so it can only change what it made
#define LK_CFUNC(obj) ((lk_cfunc_t *)(obj))
#define LK_GFUNC(obj) ((lk_gfunc_t *)(obj))
#define LK_LFUNC(obj) ((lk_lfunc_t *)(obj))
#define LK_SIG(obj) ((lk_sig_t *)(obj))
#define LK_GC(obj) ((lk_gc_t *)(obj))
#define LK_HOLD(obj) ((lk_hold_t *)(obj))
#define LK_INSTR(obj) ((lk_instr_t *)(obj))
#define LK_INSTROHASMSGARGS (1 << 0)
#define LK_INSTROEND (1 << 1)
#define LK_INSTROHASWORDS (1 << 2)
#define LK_INSTROISGET (1 << 3) // @hello instead of hello
#define LK_INSTROSTART (1 << 4)
#define LK_LIMIT(obj) ((lk_limit_t *)(obj))
#define LK_LIST(obj) ((lk_list_t *)(obj))
#define LK_VEC(obj) ((lk_list_t *)(obj))
#define LK_MAP(obj) ((lk_map_t *)(obj))
#define LK_MIRROR(obj) ((lk_mirror_t *)(obj))
#define LK_NUMBER(obj) ((lk_num_t *)(obj))
#define LK_OBJ(obj) ((lk_obj_t *)(obj))
#define LK_PARSER(obj) ((lk_parser_t *)(obj))
#define LK_PREC(obj) ((lk_prec_t *)(obj))
#define LK_RANDOM(obj) ((lk_rand_t *)(obj))
#define LK_RANDOM_N 624
#define LK_RECORD(obj) ((lk_record_t *)(obj))
#define LK_SCOPE(obj) ((lk_scope_t *)(obj))
#define LK_SEQ(obj) ((lk_seq_t *)(obj))
#define LK_STRING(obj) ((lk_str_t *)(obj))
#define LK_VECTOR(obj) ((lk_vec_t *)(obj))
#define LK_VM(obj) ((obj)->o.vm)
#endif
