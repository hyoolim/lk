#ifndef MADI_FUNC_H
#define MADI_FUNC_H
#include "obj.h"
#include "types.h"

// type
struct madi_func {
    struct madi_common o;
    struct madi_common_func {
        madi_instr_t *sig_def;
        madi_instr_t *result_def; // The code of what's after ->
        int min_argc;
        int max_argc;
        vec_t *sigs;
        madi_sig_t *rest;
        madi_obj_t *result;  // What it has to give, or NULL for anything
        madi_obj_t *bound;   // The object that rex@bark remembers, or NULL. It's in every case of a function
        madi_func_t *origin; // What it was before that
        madi_str_t *doc;
        uint8_t opts;
    } cf;
};
// What do_basic in vm.c can do without calling the function
enum madi_basic {
    MADI_BASIC_NONE,
    MADI_BASIC_ADD,
    MADI_BASIC_SUBTRACT,
    MADI_BASIC_MULTIPLY,
    MADI_BASIC_DIVIDE,
    MADI_BASIC_FLOOR_DIVIDE,
    MADI_BASIC_MOD,
    MADI_BASIC_EQ,
    MADI_BASIC_LT,
    MADI_BASIC_GT,
    MADI_BASIC_CMP,
    MADI_BASIC_AT,
    MADI_BASIC_SIZE,
    MADI_BASIC_DEFINE, // Two of these, but only for variables
    MADI_BASIC_ASSIGN
};
struct madi_cfunc {
    struct madi_common o;
    struct madi_common_func cf;
    enum madi_basic basic;
    bool is_update;     // For += instead of +
    bool is_leaf;       // Only uses its arguments, see is_leaf in obj.c
    madi_obj_t *native; // The type whose data it reads, or NULL if it runs on anything
    enum { MADI_CFUNC_CC_MADI, MADI_CFUNC_CC_CRETURN, MADI_CFUNC_CC_CVOID } cc;
    union {
        madi_cfunc_madi_t *madi;
        madi_cfunc_r0_t *r0;
        madi_cfunc_r1_t *r1;
        madi_cfunc_r2_t *r2;
        madi_cfunc_r3_t *r3;
        madi_cfunc_r4_t *r4;
        madi_cfunc_r5_t *r5;
        madi_cfunc_v0_t *v0;
        madi_cfunc_v1_t *v1;
        madi_cfunc_v2_t *v2;
        madi_cfunc_v3_t *v3;
        madi_cfunc_v4_t *v4;
        madi_cfunc_v5_t *v5;
    } cfunc;
};
struct madi_gfunc {
    struct madi_common o;
    struct madi_common_func cf;
    vec_t *funcs;
};
#define MADI_RELAY_NONE (-1)
#define MADI_RELAY_EMPTY (-2) // Does nothing

struct madi_lfunc {
    struct madi_common o;
    struct madi_common_func cf;
    madi_scope_t *scope;
    madi_instr_t *first;
    madi_instr_t *steps; // See get_steps in vm.c
    bool is_steps_known;
    bool is_relay_known;
    bool is_retrying;             // A relay that also ends with retry
    madi_layout_t *fields_before; // Names that an object had before arguments like .x, see add_fields in quick.h
    madi_layout_t *fields_after;  // Same with the names of those
    uint8_t any;                  // 1 if its arguments can be anything, 2 if not
    bool is_simple;      // Calling it only takes its arguments and a few registers, see is_simple_call in quick.h
    madi_list_t *cases;  // The code of each number of arguments that it takes, if some have a default. NULL for others
    madi_lfunc_t *whole; // The code with those cases, in each of them
    int8_t relay;        // Which argument it calls if that's all it does, like if and while do, or MADI_RELAY_*
};
struct madi_sig {
    struct madi_common o;
    madi_str_t *name;
    madi_obj_t *check;
    madi_list_t *parts; // For an argument like [name, sum], what each item is. NULL for others
    madi_sig_t *rest;   // Gets the items after those
    bool is_self;
    bool is_typed;                // With a : after its name
    bool is_type;                 // Known to be no plain value
    struct madi_type_cache cache; // For the check
};

// ext map
void madi_func_type_init(madi_vm_t *vm);
void madi_func_lib_init(madi_vm_t *vm);

// new
madi_cfunc_t *madi_cfunc_new(madi_vm_t *vm, madi_cfunc_madi_t *func, int min_argc, int max_argc);
madi_lfunc_t *madi_lfunc_new(madi_vm_t *vm, madi_scope_t *scope, madi_instr_t *first);
madi_gfunc_t *madi_gfunc_new(madi_vm_t *vm);
madi_sig_t *madi_sig_new(madi_vm_t *vm, madi_str_t *name, madi_obj_t *type);

// update
void madi_func_freeze(madi_func_t *self);
madi_lfunc_t *madi_func_check_madi_code(madi_obj_t *self);
bool madi_func_overlaps(madi_func_t *self, madi_func_t *other);
void madi_func_check_new_case(madi_func_t *self, madi_func_t *other);
madi_gfunc_t *madi_func_combine(madi_func_t *self, madi_func_t *other);
void madi_func_combine_words(madi_scope_t *args);
madi_func_t *madi_func_bind(madi_func_t *self, madi_obj_t *recv);
bool madi_func_has_madi_code(madi_func_t *self);
madi_func_t *madi_func_make_answer(madi_func_t *self);
madi_func_t *madi_func_make_giving(madi_func_t *self, madi_obj_t *check, madi_str_t *name);
madi_func_t *madi_func_make_method(madi_func_t *self);
madi_func_t *madi_func_make_read_only(madi_func_t *self);
madi_func_t *madi_func_make_drawing(madi_func_t *self);
noreturn void madi_func_raise_result(madi_obj_t *check, madi_scope_t *caller, madi_obj_t *result);
bool madi_func_takes(madi_func_t *self, int count);
void madi_lfunc_read_relay(madi_lfunc_t *self);
madi_func_t *madi_func_find_case(madi_func_t *self, madi_scope_t *args);
bool madi_func_only_names_args(madi_func_t *self);
void madi_func_bind_args(madi_func_t *self, madi_scope_t *args, madi_obj_t *recv);
madi_func_t *madi_func_match(madi_func_t *self, madi_scope_t *args, madi_obj_t *recv);
void madi_lfunc_update_sig(madi_lfunc_t *self);
madi_lfunc_t *madi_lfunc_new_from_code(madi_lfunc_t *code);
madi_func_t *madi_func_new_from_code(madi_lfunc_t *code, madi_scope_t *scope);
void madi_func_set_assigned(madi_func_t *self);
bool madi_lfunc_has_code(madi_lfunc_t *code, madi_instr_t *first);
madi_obj_t *madi_sig_get_check(madi_sig_t *self);
int madi_sig_get_options(madi_sig_t *self);
bool madi_sig_is_match(madi_sig_t *self, madi_obj_t *arg);
bool madi_func_is_match(madi_obj_t *arg, madi_obj_t *check);
void madi_func_set_leaf(madi_obj_t *type, const char *name);
void madi_func_set_basic(madi_obj_t *type, const char *name, enum madi_basic basic, bool is_update);
typedef void madi_part_func_t(void *data, madi_str_t *name, madi_obj_t *check, madi_obj_t *v, bool is_typed);
void madi_func_take_apart(madi_func_t *pattern, madi_obj_t *v, madi_part_func_t *give, void *data);
noreturn void madi_func_raise_mismatch(madi_func_t *self, madi_scope_t *args, madi_str_t *name);
#endif
