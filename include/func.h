#ifndef LK_FUNC_H
#define LK_FUNC_H
#include "obj.h"
#include "types.h"

// type
struct lk_func {
    struct lk_common o;
    struct lk_commonfunc {
        lk_instr_t *sigdef;
        lk_instr_t *resultdef; // The code of what's after ->
        int minargc;
        int maxargc;
        vec_t *sigs;
        lk_sig_t *rest;
        lk_obj_t *result;  // What it has to give, or NULL for anything
        lk_obj_t *bound;   // The object that rex@bark remembers, or NULL. It's in every case of a function
        lk_func_t *origin; // What it was before that
        lk_str_t *doc;
        uint8_t opts;
    } cf;
};
// What do_basic in vm.c can do without calling the function
enum lk_basic {
    LK_BASIC_NONE,
    LK_BASIC_ADD,
    LK_BASIC_SUBTRACT,
    LK_BASIC_MULTIPLY,
    LK_BASIC_DIVIDE,
    LK_BASIC_FLOOR_DIVIDE,
    LK_BASIC_MOD,
    LK_BASIC_EQ,
    LK_BASIC_LT,
    LK_BASIC_GT,
    LK_BASIC_CMP,
    LK_BASIC_AT,
    LK_BASIC_SIZE,
    LK_BASIC_DEFINE, // Two of these, but only for variables
    LK_BASIC_ASSIGN
};
struct lk_cfunc {
    struct lk_common o;
    struct lk_commonfunc cf;
    enum lk_basic basic;
    bool is_update;   // For += instead of +
    bool is_leaf;     // Only uses its arguments, see is_leaf in obj.c
    lk_obj_t *native; // The type whose data it reads, or NULL if it runs on anything
    enum { LK_CFUNC_CC_LK, LK_CFUNC_CC_CRETURN, LK_CFUNC_CC_CVOID } cc;
    union {
        lk_cfunc_lk_t *lk;
        lk_cfunc_r0_t *r0;
        lk_cfunc_r1_t *r1;
        lk_cfunc_r2_t *r2;
        lk_cfunc_r3_t *r3;
        lk_cfunc_r4_t *r4;
        lk_cfunc_r5_t *r5;
        lk_cfunc_v0_t *v0;
        lk_cfunc_v1_t *v1;
        lk_cfunc_v2_t *v2;
        lk_cfunc_v3_t *v3;
        lk_cfunc_v4_t *v4;
        lk_cfunc_v5_t *v5;
    } cfunc;
};
struct lk_gfunc {
    struct lk_common o;
    struct lk_commonfunc cf;
    vec_t *funcs;
};
#define LK_RELAY_NONE (-1)
#define LK_RELAY_EMPTY (-2) // Does nothing

struct lk_lfunc {
    struct lk_common o;
    struct lk_commonfunc cf;
    lk_scope_t *scope;
    lk_instr_t *first;
    lk_instr_t *steps; // See get_steps in vm.c
    bool is_steps_known;
    bool is_relay_known;
    bool is_retrying;           // A relay that also ends with retry
    lk_layout_t *fields_before; // Names that an object had before arguments like .x, see add_fields in exec.h
    lk_layout_t *fields_after;  // Same with the names of those
    uint8_t any;                // 1 if its arguments can be anything, 2 if not
    int8_t relay;               // Which argument it calls if that's all it does, like if and while do, or LK_RELAY_*
};
struct lk_sig {
    struct lk_common o;
    lk_str_t *name;
    lk_obj_t *check;
    lk_list_t *parts; // For an argument like [name, sum], what each item is. NULL for others
    lk_sig_t *rest;   // Gets the items after those
    bool isself;
    bool is_type;              // Known to be no plain value
    struct lk_typecache cache; // For the check
};

// ext map
void lk_func_type_init(lk_vm_t *vm);
void lk_func_lib_init(lk_vm_t *vm);

// new
lk_cfunc_t *lk_cfunc_new(lk_vm_t *vm, lk_cfuncfunc_t *func, int minargc, int maxargc);
lk_lfunc_t *lk_lfunc_new(lk_vm_t *vm, lk_scope_t *scope, lk_instr_t *first);
lk_gfunc_t *lk_gfunc_new(lk_vm_t *vm);
lk_sig_t *lk_sig_new(lk_vm_t *vm, lk_str_t *name, lk_obj_t *type);

// update
void lk_func_freeze(lk_func_t *self);
lk_lfunc_t *lk_func_check_link(lk_obj_t *self);
lk_gfunc_t *lk_func_combine(lk_func_t *self, lk_func_t *other);
lk_func_t *lk_func_bind(lk_func_t *self, lk_obj_t *recv);
bool lk_func_is_link(lk_func_t *self);
lk_func_t *lk_func_make_answer(lk_func_t *self);
noreturn void lk_func_raise_result(lk_obj_t *check, lk_scope_t *caller, lk_obj_t *result);
bool lk_func_takes(lk_func_t *self, int count);
void lk_lfunc_read_relay(lk_lfunc_t *self);
lk_func_t *lk_func_find_case(lk_func_t *self, lk_scope_t *args);
bool lk_func_only_names_args(lk_func_t *self);
void lk_func_bind_args(lk_func_t *self, lk_scope_t *args, lk_obj_t *recv);
lk_func_t *lk_func_match(lk_func_t *self, lk_scope_t *args, lk_obj_t *recv);
void lk_lfunc_update_sig(lk_lfunc_t *self);
lk_lfunc_t *lk_lfunc_new_from_code(lk_lfunc_t *code);
lk_obj_t *lk_sig_get_check(lk_sig_t *self);
bool lk_sig_is_match(lk_sig_t *self, lk_obj_t *arg);
bool lk_func_is_match(lk_obj_t *arg, lk_obj_t *check);
void lk_func_set_basic(lk_obj_t *type, const char *name, enum lk_basic basic, bool is_update);
noreturn void lk_func_raise_mismatch(lk_func_t *self, lk_scope_t *args, lk_str_t *name);
#endif
