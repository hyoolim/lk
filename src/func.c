#include "lib.h"

// ext map - types
//
static void alloc_f(madi_obj_t *self, madi_obj_t *parent) {
    MADI_FUNC(self)->cf.sig_def = MADI_FUNC(parent)->cf.sig_def;
    MADI_FUNC(self)->cf.result_def = MADI_FUNC(parent)->cf.result_def;
    MADI_FUNC(self)->cf.result = MADI_FUNC(parent)->cf.result;
    MADI_FUNC(self)->cf.bound = MADI_FUNC(parent)->cf.bound;
    MADI_FUNC(self)->cf.origin = MADI_FUNC(parent)->cf.origin;
    MADI_FUNC(self)->cf.min_argc = MADI_FUNC(parent)->cf.min_argc;
    MADI_FUNC(self)->cf.max_argc = MADI_FUNC(parent)->cf.max_argc;

    if (MADI_FUNC(parent)->cf.sigs != NULL)
        MADI_FUNC(self)->cf.sigs = vec_clone(MADI_FUNC(parent)->cf.sigs);
    MADI_FUNC(self)->cf.rest = MADI_FUNC(parent)->cf.rest;
    MADI_FUNC(self)->cf.opts = MADI_FUNC(parent)->cf.opts;
}

static MADI_OBJ_DEF_MARK_FUNC(mark_f) {
    mark(MADI_OBJ(MADI_FUNC(self)->cf.sig_def));
    mark(MADI_OBJ(MADI_FUNC(self)->cf.result_def));
    mark(MADI_FUNC(self)->cf.result);
    mark(MADI_FUNC(self)->cf.bound);
    mark(MADI_OBJ(MADI_FUNC(self)->cf.origin));

    if (MADI_FUNC(self)->cf.sigs != NULL)
        VEC_EACH_PTR(MADI_FUNC(self)->cf.sigs, i, v, mark(v));
    mark(MADI_OBJ(MADI_FUNC(self)->cf.rest));
    mark(MADI_OBJ(MADI_FUNC(self)->cf.doc));
}

static void free_f(madi_obj_t *self) {
    if (MADI_FUNC(self)->cf.sigs != NULL)
        vec_free(MADI_FUNC(self)->cf.sigs);
}

//
static void alloc_cf(madi_obj_t *self, madi_obj_t *parent) {
    alloc_f(self, parent);
    MADI_CFUNC(self)->cc = MADI_CFUNC(parent)->cc;
    MADI_CFUNC(self)->native = MADI_CFUNC(parent)->native;
    MADI_CFUNC(self)->basic = MADI_CFUNC(parent)->basic;
    MADI_CFUNC(self)->is_update = MADI_CFUNC(parent)->is_update;
    MADI_CFUNC(self)->cfunc = MADI_CFUNC(parent)->cfunc;
}

//
static void alloc_gf(madi_obj_t *self, madi_obj_t *parent) {
    alloc_f(self, parent);
    MADI_GFUNC(self)->funcs = vec_clone(MADI_GFUNC(parent)->funcs);
}

static MADI_OBJ_DEF_MARK_FUNC(mark_gf) {
    mark_f(self, mark);
    VEC_EACH_PTR(MADI_GFUNC(self)->funcs, i, v, mark(v));
}

static void free_gf(madi_obj_t *self) {
    free_f(self);
    vec_free(MADI_GFUNC(self)->funcs);
}

//
static void alloc_lf(madi_obj_t *self, madi_obj_t *parent) {
    alloc_f(self, parent);
    MADI_LFUNC(self)->scope = MADI_LFUNC(parent)->scope;
    MADI_LFUNC(self)->first = MADI_LFUNC(parent)->first;
    MADI_LFUNC(self)->relay = MADI_LFUNC(parent)->relay;
    MADI_LFUNC(self)->is_retrying = MADI_LFUNC(parent)->is_retrying;
    MADI_LFUNC(self)->is_relay_known = MADI_LFUNC(parent)->is_relay_known;
    MADI_LFUNC(self)->whole = MADI_LFUNC(parent)->whole;
}

static MADI_OBJ_DEF_MARK_FUNC(mark_lf) {
    mark_f(self, mark);
    mark(MADI_OBJ(MADI_LFUNC(self)->scope));
    mark(MADI_OBJ(MADI_LFUNC(self)->first));
    mark(MADI_OBJ(MADI_LFUNC(self)->cases));
    mark(MADI_OBJ(MADI_LFUNC(self)->whole));
}

//
static void alloc_sig(madi_obj_t *self, madi_obj_t *parent) {
    MADI_SIG(self)->name = MADI_SIG(parent)->name;
    MADI_SIG(self)->check = MADI_SIG(parent)->check;
    MADI_SIG(self)->parts = MADI_SIG(parent)->parts;
    MADI_SIG(self)->rest = MADI_SIG(parent)->rest;
    MADI_SIG(self)->is_self = MADI_SIG(parent)->is_self;
    MADI_SIG(self)->is_typed = MADI_SIG(parent)->is_typed;
}

static MADI_OBJ_DEF_MARK_FUNC(mark_sig) {
    mark(MADI_OBJ(MADI_SIG(self)->name));
    mark(MADI_OBJ(MADI_SIG(self)->check));
    mark(MADI_OBJ(MADI_SIG(self)->parts));
    mark(MADI_OBJ(MADI_SIG(self)->rest));
}

void madi_func_type_init(madi_vm_t *vm) {
    //
    vm->t_func = madi_obj_alloc_type(vm->t_obj, sizeof(madi_func_t));
    vm->t_func->o.view->kinds |= MADI_VIEW_KIND_FUNC;
    madi_obj_set_alloc_func(vm->t_func, alloc_f);
    madi_obj_set_mark_func(vm->t_func, mark_f);
    madi_obj_set_free_func(vm->t_func, free_f);

    //
    vm->t_cfunc = madi_obj_alloc_type(vm->t_func, sizeof(madi_cfunc_t));
    vm->t_cfunc->o.view->kinds |= MADI_VIEW_KIND_CFUNC;
    madi_obj_set_alloc_func(vm->t_cfunc, alloc_cf);

    //
    vm->t_gfunc = madi_obj_alloc_type(vm->t_func, sizeof(madi_gfunc_t));
    vm->t_gfunc->o.view->kinds |= MADI_VIEW_KIND_GFUNC;
    MADI_GFUNC(vm->t_gfunc)->funcs = vec_alloc(sizeof(madi_func_t *), 4);
    madi_obj_set_alloc_func(vm->t_gfunc, alloc_gf);
    madi_obj_set_mark_func(vm->t_gfunc, mark_gf);
    madi_obj_set_free_func(vm->t_gfunc, free_gf);

    //
    vm->t_lfunc = madi_obj_alloc_type(vm->t_func, sizeof(madi_lfunc_t));
    vm->t_lfunc->o.view->kinds |= MADI_VIEW_KIND_LFUNC;
    madi_obj_set_alloc_func(vm->t_lfunc, alloc_lf);
    madi_obj_set_mark_func(vm->t_lfunc, mark_lf);

    //
    vm->t_sig = madi_obj_alloc_type(vm->t_obj, sizeof(madi_sig_t));
    madi_obj_set_alloc_func(vm->t_sig, alloc_sig);
    madi_obj_set_mark_func(vm->t_sig, mark_sig);
}

// ext map - funcs
static void add_f_f(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(madi_func_combine(MADI_FUNC(self), MADI_FUNC(MADI_ARG(0))));
}

static void addB_f_f(madi_obj_t *self, madi_scope_t *local) {
    madi_func_check_new_case(MADI_FUNC(self), MADI_FUNC(MADI_ARG(0)));

    madi_gfunc_t *new = madi_func_combine(MADI_FUNC(self), MADI_FUNC(MADI_ARG(0)));

    if (!madi_scope_replace_last_read(local->caller, MADI_OBJ(new)))
        madi_vm_raise_cstr(MADI_VM, "Cannot add to the function without a slot");

    MADI_RETURN(new);
}

// rex@bark is a new one every time, but it's still the same as another rex@bark
static bool is_same(madi_func_t *self, madi_func_t *other) {
    if (self == other)
        return true;

    if (MADI_OBJ_IS_GFUNC(MADI_OBJ(self)) && MADI_OBJ_IS_GFUNC(MADI_OBJ(other))) {
        vec_t *mine = MADI_GFUNC(self)->funcs, *others = MADI_GFUNC(other)->funcs;

        if (VEC_COUNT(mine) != VEC_COUNT(others))
            return false;

        VEC_EACH_PTR(mine, i, f, if (!is_same(f, VEC_AT_PTR(others, i))) return false);
        return true;
    }

    return self->cf.bound != NULL && self->cf.bound == other->cf.bound && self->cf.origin == other->cf.origin;
}

static void eq_f_f(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(is_same(MADI_FUNC(self), MADI_FUNC(MADI_ARG(0))) ? MADI_TRUE : MADI_FALSE);
}

// The case with all arguments, if the cases are only there because some have a default. NULL for other functions
static madi_func_t *get_longest(madi_func_t *self) {
    if (!MADI_OBJ_IS_GFUNC(MADI_OBJ(self)))
        return NULL;

    madi_lfunc_t *whole = NULL;
    madi_func_t *longest = NULL;

    VEC_EACH_PTR(MADI_GFUNC(self)->funcs, i, f, {
        if (!MADI_OBJ_IS_LFUNC(MADI_OBJ(f)) || MADI_LFUNC(f)->whole == NULL ||
            (whole != NULL && MADI_LFUNC(f)->whole != whole))
            return NULL;

        whole = MADI_LFUNC(f)->whole;

        if (longest == NULL || MADI_FUNC(f)->cf.min_argc > longest->cf.min_argc)
            longest = MADI_FUNC(f);
    });
    return longest;
}

static madi_func_t *get_longest_or_self(madi_func_t *self) {
    madi_func_t *longest = get_longest(self);
    return longest != NULL ? longest : self;
}

static void minimum_argument_size_f(madi_obj_t *self, madi_scope_t *local) {
    int min = get_longest_or_self(MADI_FUNC(self))->cf.min_argc;

    if (get_longest(MADI_FUNC(self)) != NULL)
        VEC_EACH_PTR(
            MADI_GFUNC(self)->funcs, i, f, if (MADI_FUNC(f)->cf.min_argc < min) min = MADI_FUNC(f)->cf.min_argc);

    MADI_RETURN(madi_num_new_from_int(MADI_VM, min));
}

static void maximum_argument_size_f(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(madi_num_new_from_int(MADI_VM, get_longest_or_self(MADI_FUNC(self))->cf.max_argc));
}

static void signature_f(madi_obj_t *self, madi_scope_t *local) {
    vec_t *sigs = get_longest_or_self(MADI_FUNC(self))->cf.sigs;
    MADI_RETURN(sigs != NULL ? madi_list_new_from_darray(MADI_VM, sigs) : madi_list_new(MADI_VM));
}

static void last_argument_f(madi_obj_t *self, madi_scope_t *local) {
    madi_sig_t *last = get_longest_or_self(MADI_FUNC(self))->cf.rest;
    MADI_RETURN(last != NULL ? MADI_OBJ(last) : MADI_NIL);
}

// Object if it can be anything, like the check of an argument
static void result_f(madi_obj_t *self, madi_scope_t *local) {
    madi_obj_t *result = get_longest_or_self(MADI_FUNC(self))->cf.result;

    if (result != NULL && !MADI_OBJ_OWNS_VIEW(result) && MADI_OBJ_IS_TYPE(result, MADI_VM->t_str))
        result = madi_obj_clone(result);

    MADI_RETURN(result != NULL ? result : MADI_VM->t_obj);
}

static void functions_gf(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(madi_list_new_from_darray(MADI_VM, MADI_GFUNC(self)->funcs));
}

static void name_sig(madi_obj_t *self, madi_scope_t *local) {
    madi_str_t *name = MADI_SIG(self)->name;

    // The function still needs its own
    MADI_RETURN(name != NULL ? MADI_STR(madi_obj_clone(MADI_OBJ(name))) : madi_str_new_from_cstr(MADI_VM, "_"));
}

static void check_sig(madi_obj_t *self, madi_scope_t *local) {
    madi_obj_t *type = MADI_SIG(self)->check;

    // Plain strings can change, and the function still needs its own
    if (type != NULL && !MADI_OBJ_OWNS_VIEW(type) && MADI_OBJ_IS_TYPE(type, MADI_VM->t_str))
        type = madi_obj_clone(type);

    MADI_RETURN(type != NULL ? type : MADI_VM->t_obj);
}

void madi_func_lib_init(madi_vm_t *vm) {
    madi_obj_t *f = vm->t_func, *sig = vm->t_sig;

    //
    madi_global_set("Function", vm->t_func);
    madi_obj_set_cfunc_madi(f, "+", add_f_f, f, NULL);
    madi_obj_set_cfunc_madi(f, "==", eq_f_f, f, NULL);
    madi_obj_set_cfunc_madi(f, "+=", addB_f_f, f, NULL);
    madi_obj_set_cfield(f, "doc", f, offsetof(madi_func_t, cf.doc));
    madi_obj_set_cfunc_madi(f, "minimum_argument_size", minimum_argument_size_f, NULL);
    madi_obj_set_cfunc_madi(f, "maximum_argument_size", maximum_argument_size_f, NULL);
    madi_obj_set_cfunc_madi(f, "result", result_f, NULL);
    madi_obj_set_cfunc_madi(f, "signature", signature_f, NULL);
    madi_obj_set_cfunc_madi(f, "last_argument", last_argument_f, NULL);

    //
    madi_global_set("CFunction", vm->t_cfunc);

    //
    madi_global_set("GenericFunction", vm->t_gfunc);
    madi_obj_set_cfunc_madi(vm->t_gfunc, "functions", functions_gf, NULL);

    //
    madi_global_set("LinkFunction", vm->t_lfunc); // Its old name
    madi_global_set("MadiFunction", vm->t_lfunc);

    //
    madi_global_set("Signature", vm->t_sig);
    madi_obj_set_cfunc_madi(sig, "name", name_sig, NULL);
    madi_obj_set_cfunc_madi(sig, "check", check_sig, NULL);

    // What they give
    madi_obj_set_cfunc_result(f, vm->t_bool, "==", NULL);
    madi_obj_set_cfunc_result(f, vm->t_int, "minimum_argument_size", "maximum_argument_size", NULL);
    madi_obj_set_cfunc_result(f, vm->t_list, "signature", NULL);
    madi_obj_set_cfunc_result(vm->t_gfunc, vm->t_list, "functions", NULL);
}

// new
madi_cfunc_t *madi_cfunc_new(madi_vm_t *vm, madi_cfunc_madi_t *cfunc, int min_argc, int max_argc) {
    madi_cfunc_t *self = MADI_CFUNC(madi_obj_alloc(vm->t_cfunc));
    self->cfunc.madi = cfunc;
    self->cf.min_argc = min_argc;
    self->cf.max_argc = max_argc;

    self->cf.sigs = vec_ptr_alloc_with_capacity(min_argc);
    return self;
}

madi_lfunc_t *madi_lfunc_new(madi_vm_t *vm, madi_scope_t *scope, madi_instr_t *first) {
    madi_lfunc_t *self = MADI_LFUNC(madi_obj_alloc(vm->t_lfunc));
    self->scope = scope;
    self->first = first;
    self->cf.max_argc = INT_MAX;
    return self;
}

madi_gfunc_t *madi_gfunc_new(madi_vm_t *vm) {
    madi_gfunc_t *self = MADI_GFUNC(madi_obj_alloc(vm->t_gfunc));
    return self;
}

madi_sig_t *madi_sig_new(madi_vm_t *vm, madi_str_t *name, madi_obj_t *type) {
    madi_sig_t *self = MADI_SIG(madi_obj_alloc(vm->t_sig));
    self->name = name;
    self->check = type;
    return self;
}

// update
// Covers everything that the function shows about itself
void madi_func_freeze(madi_func_t *self) {
    madi_obj_freeze(MADI_OBJ(self));

    if (self->cf.doc != NULL)
        madi_obj_freeze(MADI_OBJ(self->cf.doc));

    if (self->cf.sigs != NULL)
        VEC_EACH_PTR(self->cf.sigs, i, sig, madi_obj_freeze(sig));

    if (self->cf.rest != NULL)
        madi_obj_freeze(MADI_OBJ(self->cf.rest));

    if (MADI_OBJ_IS_GFUNC(MADI_OBJ(self)))
        VEC_EACH_PTR(MADI_GFUNC(self)->funcs, i, f, madi_func_freeze(f));
}

// A copy that always runs for this object, wherever it's called from
madi_func_t *madi_func_bind(madi_func_t *self, madi_obj_t *recv) {
    madi_func_t *result = MADI_FUNC(madi_obj_clone(MADI_OBJ(self)));

    result->cf.doc = self->cf.doc;

    if (MADI_OBJ_IS_GFUNC(MADI_OBJ(self))) {
        vec_t *funcs = MADI_GFUNC(result)->funcs;

        VEC_EACH_PTR(funcs, i, f, vec_ptr_set(funcs, i, madi_func_bind(f, recv)));
        return result;
    }

    // Once it has one it keeps it, also as the method of something else
    if (result->cf.bound == NULL) {
        result->cf.bound = madi_obj_add_ref(MADI_OBJ(result), recv);
        result->cf.origin = self;
    }

    return result;
}

// How specific an argument is. One like [name, sum] is more so than any list, and less if it takes more items
static int get_distance(madi_sig_t *sig) {
    int distance = madi_check_distance(sig->check);

    if (sig->parts != NULL) {
        distance += sig->rest == NULL ? 2 : 1;
        VEC_EACH_PTR(MADI_SEQ_DATA(sig->parts), i, part, distance += get_distance(part));
    }

    return distance;
}

static int get_total_distance(madi_func_t *self) {
    int distance = 0;

    if (self->cf.sigs != NULL)
        VEC_EACH_PTR(self->cf.sigs, i, sig, distance += get_distance(sig));

    return distance;
}

// For what runs the code itself instead of calling the function
madi_lfunc_t *madi_func_check_madi_code(madi_obj_t *self) {
    if (!MADI_OBJ_IS_LFUNC(self) || MADI_LFUNC(self)->scope == NULL)
        madi_vm_raise_cstr(MADI_VM, "Only a function written in Madi can run here");

    return MADI_LFUNC(self);
}

// The types themselves can be copied into functions that have no code
static bool has_code(madi_func_t *self) {
    if (MADI_OBJ_IS_CFUNC(MADI_OBJ(self)))
        return MADI_CFUNC(self)->cfunc.madi != NULL;

    return MADI_OBJ_IS_LFUNC(MADI_OBJ(self)) && MADI_LFUNC(self)->scope != NULL;
}

// If any of it is written in Madi
bool madi_func_has_madi_code(madi_func_t *self) {
    if (MADI_OBJ_IS_GFUNC(MADI_OBJ(self))) {
        VEC_EACH_PTR(MADI_GFUNC(self)->funcs, i, f, if (madi_func_has_madi_code(f)) return true);
        return false;
    }

    return MADI_OBJ_IS_LFUNC(MADI_OBJ(self));
}

// For price : Integer = { 5 }, where the name gives what the function does. Each case has to give something that fits
madi_func_t *madi_func_make_giving(madi_func_t *self, madi_obj_t *check, madi_str_t *name) {
    madi_vm_t *vm = MADI_VM_OF(self);
    madi_obj_t *result = self->cf.result;

    if (result != NULL && madi_check_is_within(result, check))
        return self;

    if (MADI_OBJ_IS_CFUNC(MADI_OBJ(self)))
        madi_vm_raise_cstr(vm,
                           "%s has to give %s, which this function doesn't say. Put it in a block, as in { f() }",
                           name,
                           madi_check_describe_check(check));

    madi_func_t *giving = MADI_FUNC(madi_obj_clone(MADI_OBJ(self)));

    giving->cf.doc = self->cf.doc;

    if (MADI_OBJ_IS_GFUNC(MADI_OBJ(self))) {
        VEC_EACH_PTR(MADI_GFUNC(giving)->funcs, i, f, {
            madi_func_t *one = madi_func_make_giving(f, check, name);

            vec_ptr_set(MADI_GFUNC(giving)->funcs, i, madi_obj_add_ref(MADI_OBJ(giving), MADI_OBJ(one)));
        });

        return giving;
    }

    giving->cf.result = madi_obj_add_ref(MADI_OBJ(giving), check);

    // It may only have been fast because it could give anything
    if (MADI_OBJ_IS_LFUNC(MADI_OBJ(giving)))
        MADI_LFUNC(giving)->is_relay_known = false;

    return giving;
}

// Returns the same function, but one that has to give True or False, and can only change what it made. Other names for
// the old one still have that
madi_func_t *madi_func_make_answer(madi_func_t *self) {
    madi_vm_t *vm = MADI_VM_OF(self);
    madi_obj_t *result = self->cf.result;

    bool is_answer = result != NULL && (result == vm->t_bool || result == vm->t_true || result == vm->t_false);

    // One in C doesn't change anything if it says that
    if (is_answer && (MADI_OBJ_IS_CFUNC(MADI_OBJ(self)) || MADI_HAS_OPTION(self->cf.opts, MADI_FUNC_IS_ASKING)))
        return self;

    if (result != NULL && !is_answer)
        madi_vm_raise_cstr(vm,
                           "A name that ends with ? needs a function that gives a Boolean, not %s",
                           madi_check_describe_check(result));

    if (MADI_OBJ_IS_CFUNC(MADI_OBJ(self)))
        madi_vm_raise_cstr(vm,
                           "A name that ends with ? needs a function that gives a Boolean, which this one doesn't say");

    madi_func_t *answer = MADI_FUNC(madi_obj_clone(MADI_OBJ(self)));

    answer->cf.doc = self->cf.doc;

    if (MADI_OBJ_IS_GFUNC(MADI_OBJ(self))) {
        VEC_EACH_PTR(MADI_GFUNC(answer)->funcs, i, f, {
            madi_func_t *one = madi_func_make_answer(f);

            vec_ptr_set(MADI_GFUNC(answer)->funcs, i, madi_obj_add_ref(MADI_OBJ(answer), MADI_OBJ(one)));
        });

        return answer;
    }

    if (!is_answer)
        answer->cf.result = vm->t_bool;

    MADI_SET_OPTION(answer->cf.opts, MADI_FUNC_IS_ASKING);

    // It may only have been fast because it could give anything
    if (MADI_OBJ_IS_LFUNC(MADI_OBJ(answer)))
        MADI_LFUNC(answer)->is_relay_known = false;

    return answer;
}

static madi_func_t *copy_with(madi_func_t *self, uint8_t options) {
    madi_func_t *copy = MADI_FUNC(madi_obj_clone(MADI_OBJ(self)));

    copy->cf.doc = self->cf.doc;
    MADI_SET_OPTION(copy->cf.opts, options);

    if (MADI_OBJ_IS_GFUNC(MADI_OBJ(self)))
        VEC_EACH_PTR(MADI_GFUNC(copy)->funcs, i, f, {
            vec_ptr_set(MADI_GFUNC(copy)->funcs, i, madi_obj_add_ref(MADI_OBJ(copy), MADI_OBJ(copy_with(f, options))));
        });

    // What the interpreter does by itself doesn't look at the options
    if (MADI_OBJ_IS_CFUNC(MADI_OBJ(copy))) {
        MADI_CFUNC(copy)->basic = MADI_BASIC_NONE;
        MADI_CFUNC(copy)->is_update = MADI_CFUNC(copy)->is_leaf = false;
    }

    if (MADI_OBJ_IS_LFUNC(MADI_OBJ(copy)))
        MADI_LFUNC(copy)->is_relay_known = false;

    return copy;
}

// Returns the same function, but as one with a name of its own and not as a block of the code around it
madi_func_t *madi_func_make_method(madi_func_t *self) {
    return copy_with(self, MADI_FUNC_IS_ASSIGNED);
}

// Returns the same function, but one that can only change what it made, like one whose name ends with ?
madi_func_t *madi_func_make_read_only(madi_func_t *self) {
    return copy_with(self, MADI_FUNC_IS_ASSIGNED | MADI_FUNC_IS_READ_ONLY);
}

// The same for one that says what's on the screen
madi_func_t *madi_func_make_drawing(madi_func_t *self) {
    return copy_with(self, MADI_FUNC_IS_ASSIGNED | MADI_FUNC_IS_READ_ONLY | MADI_FUNC_IS_DRAWING);
}

// Whether it only takes something that's never a plain value, such as Decimal
static bool takes_record(madi_func_t *self) {
    madi_obj_t *check = self->cf.sigs != NULL && VEC_COUNT(self->cf.sigs) == 1
                            ? MADI_OBJ(MADI_SIG(VEC_AT_PTR(self->cf.sigs, 0))->check)
                            : NULL;

    return check != NULL && MADI_OBJ_IS_TYPE(check, MADI_VM_OF(self)->t_record);
}

madi_gfunc_t *madi_func_combine(madi_func_t *self, madi_func_t *other) {
    madi_vm_t *vm = MADI_VM_OF(self);

    // One that has defaults
    if (MADI_OBJ_IS_GFUNC(MADI_OBJ(other)) && VEC_COUNT(MADI_GFUNC(other)->funcs) > 0) {
        VEC_EACH_PTR(MADI_GFUNC(other)->funcs, i, f, self = MADI_FUNC(madi_func_combine(self, f)));
        return MADI_GFUNC(self);
    }

    int other_dist = get_total_distance(other);

    // Combine into a new function so other names for the old one keep their cases
    madi_gfunc_t *result = madi_gfunc_new(vm);
    vec_t *funcs = result->funcs;

    if (MADI_OBJ_IS_GFUNC(MADI_OBJ(self)))
        vec_concat(funcs, MADI_GFUNC(self)->funcs);

    else
        vec_ptr_push(funcs, self);

    if (MADI_HAS_OPTION(self->cf.opts, MADI_FUNC_IS_ASSIGNED))
        MADI_SET_OPTION(result->cf.opts, MADI_FUNC_IS_ASSIGNED);

    int func_c = VEC_COUNT(funcs);
    int func_i;

    for (func_i = 0; func_i < func_c; func_i++) {
        madi_obj_t *func = VEC_AT_PTR(funcs, func_i);

        // What the interpreter can do by itself has to stay the first, see get_basic in vm.c. Nothing fits both
        if (func_i == 0 && MADI_OBJ_IS_CFUNC(func) && MADI_CFUNC(func)->basic != MADI_BASIC_NONE && takes_record(other))
            continue;

        if (other_dist >= get_total_distance(MADI_FUNC(func)))
            break;
    }

    if (func_i < func_c)
        vec_ptr_insert(funcs, func_i, other);
    else
        vec_ptr_push(funcs, other);

    return result;
}

// An argument can take a word between blocks, which is its name, so that can tell two cases apart too
static bool is_same_sig(madi_sig_t *a, madi_sig_t *b, bool has_word) {
    if (a->check != b->check && (a->check == NULL || b->check == NULL || !madi_check_is_same(a->check, b->check)))
        return false;

    if (has_word && a->name != NULL && b->name != NULL && !VEC_EQ(MADI_SEQ_DATA(a->name), MADI_SEQ_DATA(b->name)))
        return false;

    if ((a->parts == NULL) != (b->parts == NULL) || (a->rest == NULL) != (b->rest == NULL))
        return false;

    if (a->parts == NULL)
        return true;

    vec_t *parts = MADI_SEQ_DATA(a->parts), *others = MADI_SEQ_DATA(b->parts);

    if (VEC_COUNT(parts) != VEC_COUNT(others))
        return false;

    VEC_EACH_PTR(parts, i, part, if (!is_same_sig(part, VEC_AT_PTR(others, i), false)) return false);

    return a->rest == NULL || is_same_sig(a->rest, b->rest, false);
}

static bool is_same_case(madi_func_t *self, madi_func_t *other, bool has_word) {
    if (self->cf.min_argc != other->cf.min_argc || self->cf.max_argc != other->cf.max_argc ||
        (self->cf.rest == NULL) != (other->cf.rest == NULL))
        return false;

    int count = self->cf.sigs != NULL ? VEC_COUNT(self->cf.sigs) : 0;

    if (count != (other->cf.sigs != NULL ? VEC_COUNT(other->cf.sigs) : 0))
        return false;

    for (int i = 0; i < count; i++) {
        if (!is_same_sig(VEC_AT_PTR(self->cf.sigs, i), VEC_AT_PTR(other->cf.sigs, i), has_word && i > 0))
            return false;
    }

    return true;
}

// Programs can replace a case of a method that comes with Madi, such as Number.to_string
static bool is_from_library(madi_func_t *self) {
    madi_vm_t *vm = MADI_VM_OF(self);

    if (!MADI_OBJ_IS_LFUNC(MADI_OBJ(self)))
        return true;

    madi_instr_t *first = MADI_LFUNC(self)->first;

    return first != NULL && madi_vm_is_library(vm, first->rsrc);
}

static bool has_default_case(madi_func_t *self) {
    return MADI_OBJ_IS_LFUNC(MADI_OBJ(self)) && MADI_LFUNC(self)->whole != NULL;
}

// A default is the same as a case with fewer arguments, so there can't be another one like it
static noreturn void raise_same_as_default(madi_func_t *self) {
    char count[NUM_CSTR_SIZE];
    madi_vm_t *vm = MADI_VM_OF(self);

    num_to_cstr(num_from_int(self->cf.min_argc), count);
    madi_vm_raise_cstr(vm,
                       "There's a case like this one already, since an argument with a default can be left out. Both "
                       "take %s argument%s. Leave out the default or the other case",
                       madi_str_new_from_cstr(vm, self->cf.min_argc == 0 ? "no" : count),
                       madi_str_new_from_cstr(vm, self->cf.min_argc == 1 ? "" : "s"));
}

// The old one would never run again, as if it had been replaced
void madi_func_check_new_case(madi_func_t *self, madi_func_t *other) {
    if (MADI_OBJ_IS_GFUNC(MADI_OBJ(other))) {
        VEC_EACH_PTR(MADI_GFUNC(other)->funcs, i, one, madi_func_check_new_case(self, one));
        return;
    }

    if (MADI_OBJ_IS_GFUNC(MADI_OBJ(self))) {
        VEC_EACH_PTR(MADI_GFUNC(self)->funcs, i, one, madi_func_check_new_case(one, other));
        return;
    }

    bool has_default = has_default_case(self) || has_default_case(other);

    // Recordings up to a gibo 17 can have those
    if (!is_same_case(self, other, !has_default) || is_from_library(self) || madi_vm_has_old_methods(MADI_VM_OF(self)))
        return;

    if (has_default)
        raise_same_as_default(self);

    madi_vm_raise_cstr(MADI_VM_OF(self),
                       "There is a case for the same arguments already, which would never run again. To replace a "
                       "function, write = and not +=");
}

// Returns the built-in type of a plain value such as 0, or NULL if check is something to inherit from
static madi_obj_t *get_value_type(madi_obj_t *check) {
    madi_vm_t *vm = MADI_VM_OF(check);
    madi_obj_t *type = check->o.view->type;

    // 0 matches 0.0 too
    if (!MADI_OBJ_OWNS_VIEW(check) && (type == vm->t_int || type == vm->t_float))
        type = vm->t_num;

    if (MADI_OBJ_OWNS_VIEW(check) || (type != vm->t_num && type != vm->t_char && type != vm->t_str))
        return NULL;

    // Made with 'new', so it's a type like Meters := Number.new
    return madi_obj_get_slot(check, MADI_OBJ(vm->str_type)) == NULL ? type : NULL;
}

bool madi_func_is_match(madi_obj_t *arg, madi_obj_t *check) {
    if (madi_check_fits(arg, check))
        return true;

    madi_vm_t *vm = MADI_VM_OF(check);
    madi_obj_t *type = get_value_type(check);

    if (type == NULL || !MADI_OBJ_IS_TYPE(arg, type))
        return false;
    if (type == vm->t_num)
        return num_cmp(MADI_NUM(arg)->data, MADI_NUM(check)->data) == 0;
    if (type == vm->t_char)
        return MADI_CHAR_DATA(arg) == MADI_CHAR_DATA(check);

    return VEC_EQ(MADI_SEQ_DATA(arg), MADI_SEQ_DATA(check));
}

// Whether something could fit both. Only says no if that's sure
static bool is_either(madi_obj_t *a, madi_obj_t *b) {
    madi_obj_t *type = get_value_type(a), *other = get_value_type(b);

    if (type != NULL && other != NULL)
        return madi_func_is_match(a, b);

    a = type != NULL ? type : a;
    b = other != NULL ? other : b;

    if (MADI_OBJ_IS_LIMIT(a) || MADI_OBJ_IS_LIMIT(b))
        return true;

    return MADI_OBJ_IS_TYPE(a, b) || MADI_OBJ_IS_TYPE(b, a);
}

static bool is_overlapping(madi_func_t *self, madi_func_t *other) {
    if (self->cf.max_argc < other->cf.min_argc || other->cf.max_argc < self->cf.min_argc)
        return false;

    for (int i = 0; i < self->cf.min_argc && i < other->cf.min_argc; i++) {
        madi_sig_t *a = VEC_AT_PTR(self->cf.sigs, i), *b = VEC_AT_PTR(other->cf.sigs, i);

        if (!is_either(a->check, b->check))
            return false;
    }

    return true;
}

// Whether there's a call that both would take
bool madi_func_overlaps(madi_func_t *self, madi_func_t *other) {
    if (MADI_OBJ_IS_GFUNC(MADI_OBJ(self))) {
        VEC_EACH_PTR(MADI_GFUNC(self)->funcs, i, one, if (madi_func_overlaps(one, other)) return true);
        return false;
    }

    return MADI_OBJ_IS_GFUNC(MADI_OBJ(other)) ? madi_func_overlaps(other, self) : is_overlapping(self, other);
}

// The items of a list for an argument like [name, sum], or NULL if it's something else
static vec_t *get_items(madi_obj_t *arg) {
    madi_vm_t *vm = MADI_VM_OF(arg);
    return MADI_OBJ_IS_TYPE(arg, vm->t_list) && madi_obj_has_data_of(arg, vm->t_list) ? MADI_SEQ_DATA(arg) : NULL;
}

static bool has_right_size(madi_sig_t *self, vec_t *items) {
    int size = VEC_COUNT(MADI_SEQ_DATA(self->parts));
    return self->rest != NULL ? VEC_COUNT(items) >= size : VEC_COUNT(items) == size;
}

bool madi_sig_is_match(madi_sig_t *self, madi_obj_t *arg) {
    madi_obj_t *check = self->check;

    // True and False, which is what most functions with cases for values look for
    if (check != NULL && arg->o.view == MADI_VM->t_bool->o.view && check->o.view == arg->o.view &&
        check != MADI_VM->t_bool && arg != MADI_VM->t_bool)
        return arg == check && self->parts == NULL;

    // Either it's of that type, or what isn't has to be equal to a value
    if (check != NULL && check != MADI_VM->t_obj) {
        bool is_known = !MADI_OBJ_IS_LIMIT(check) && arg != check;

        if (!(is_known && madi_obj_is_a_cached(arg, check, &self->cache)) &&
            ((is_known && get_value_type(check) == NULL) || !madi_func_is_match(arg, check)))
            return false;
    }

    if (self->parts == NULL)
        return true;

    vec_t *items = get_items(arg);

    if (items == NULL || !has_right_size(self, items))
        return false;

    VEC_EACH_PTR(MADI_SEQ_DATA(self->parts), i, part, if (!madi_sig_is_match(part, VEC_AT_PTR(items, i))) return false);
    return true;
}

madi_obj_t *madi_sig_get_check(madi_sig_t *sig) {
    madi_obj_t *type = sig->check != NULL ? get_value_type(sig->check) : NULL;
    return type != NULL ? type : sig->check;
}

// What its variable has, see MADI_SLOT_OPTION_ARGUMENT
int madi_sig_get_options(madi_sig_t *self) {
    return !self->is_typed ? MADI_SLOT_OPTION_ARGUMENT : self->check == MADI_VM->t_obj ? MADI_SLOT_OPTION_KEEPS : 0;
}

// Most of the time, the argument gets a new variable in a new scope, and the last call had the same ones
static bool bind_quickly(madi_scope_t *args, madi_sig_t *sig, madi_obj_t *arg) {
    madi_slots_t *slots = args->o.slots;
    madi_layout_t *more = slots != NULL ? slots->layout->last_more : NULL;

    if (more == NULL || !more->is_last_plain || slots->is_frozen || slots->is_watched)
        return false;

    int at = slots->layout->count;
    vec_t *name = MADI_SEQ_DATA(more->names[at].name), *other = MADI_SEQ_DATA(sig->name);

    // The arguments fit already, but a plain value isn't what the variable is checked for
    if (name->first != other->first || VEC_COUNT(name) != VEC_COUNT(other) || at == slots->capacity ||
        (sig->check != NULL && (!sig->is_type || sig->check == MADI_VM_OF(args)->t_answer)))
        return false;

    slots->items[at] = (struct madi_slot){.type_and_option = madi_sig_get_options(sig),
                                          .check = sig->check,
                                          .value.obj = madi_obj_add_ref(MADI_OBJ(args), arg)};
    slots->layout = more;
    return true;
}

static void bind_arg(madi_obj_t *recv, madi_scope_t *args, madi_sig_t *sig, madi_obj_t *arg) {
    if (sig->parts != NULL) {
        madi_vm_t *vm = MADI_VM_OF(args);
        vec_t *items = get_items(arg);

        VEC_EACH_PTR(MADI_SEQ_DATA(sig->parts), i, part, bind_arg(recv, args, part, VEC_AT_PTR(items, i)));

        if (sig->rest != NULL) {
            madi_list_t *rest = VEC_IS_INIT(items) ? madi_list_new_from_darray(vm, items) : madi_list_new(vm);

            vec_offset(MADI_SEQ_DATA(rest), VEC_COUNT(MADI_SEQ_DATA(sig->parts)));
            bind_arg(recv, args, sig->rest, MADI_OBJ(rest));
        }
    }

    if (sig->name == NULL)
        return;

    if (!sig->is_self && bind_quickly(args, sig, arg))
        return;

    // A value only decides which function to call, so n in { n : 0 | ... } can still change to any number
    madi_obj_t *type = sig->check != NULL ? get_value_type(sig->check) : NULL;

    sig->is_type = type == NULL;

    if (type == NULL)
        type = sig->check;

    if (sig->is_self)
        madi_obj_set_slot(recv, MADI_OBJ(sig->name), type, arg);
    else
        madi_obj_set_argument(MADI_OBJ(args), MADI_OBJ(sig->name), type, arg, madi_sig_get_options(sig));
}

// If a case has room for that many arguments, whatever they are
bool madi_func_takes(madi_func_t *self, int count) {
    if (MADI_OBJ_IS_GFUNC(MADI_OBJ(self))) {
        VEC_EACH_PTR(MADI_GFUNC(self)->funcs, i, f, if (madi_func_takes(f, count)) return true);
        return false;
    }

    return self->cf.min_argc <= count && count <= self->cf.max_argc;
}

// The last of the arguments with a word in front, or NULL if there are none
static madi_instr_t *get_last_word(madi_scope_t *args) {
    madi_instr_t *instr = args->has_words ? args->first : NULL;

    while (instr != NULL && instr->next != NULL)
        instr = instr->next;

    return instr;
}

// Blocks that come after the same word, as in try { ... } catch { e : Lost | ... } catch { e | ... }, are cases of one
// argument
void madi_func_combine_words(madi_scope_t *args) {
    int argi = VEC_COUNT(&args->stack) - 1;

    for (madi_instr_t *i = get_last_word(args); i != NULL && i->word != NULL; i = i->prev, argi--) {
        if (!madi_instr_is_same_word(i->prev, i))
            continue;

        madi_func_t *one = VEC_AT_PTR(&args->stack, argi - 1), *other = VEC_AT_PTR(&args->stack, argi);

        if (madi_func_takes(one, 0) && madi_func_takes(other, 0))
            madi_vm_raise_cstr(MADI_VM_OF(args), "%s comes twice here", i->word);

        // This way around, since only the first can have cases already
        madi_obj_t *both = MADI_OBJ(madi_func_combine(other, one));

        both->o.mark.isref = true;
        vec_ptr_set(&args->stack, argi - 1, both);
        vec_remove(&args->stack, argi);
    }
}

// Whether each word is the name of the argument that gets its block. They always come last
static bool has_words(madi_func_t *self, madi_scope_t *args) {
    int argi = VEC_COUNT(&args->stack) - 1, sigc = self->cf.sigs != NULL ? VEC_COUNT(self->cf.sigs) : 0;

    for (madi_instr_t *i = get_last_word(args); i != NULL && i->word != NULL; i = i->prev, argi--) {
        while (madi_instr_is_same_word(i->prev, i))
            i = i->prev;

        madi_sig_t *sig = argi < sigc ? VEC_AT_PTR(self->cf.sigs, argi) : NULL;

        if (sig == NULL || sig->name == NULL || !VEC_EQ(MADI_SEQ_DATA(sig->name), MADI_SEQ_DATA(i->word)))
            return false;
    }

    return true;
}

static bool is_case(madi_func_t *self, madi_scope_t *args) {
    int argc = VEC_COUNT(&args->stack), sigc = self->cf.sigs != NULL ? VEC_COUNT(self->cf.sigs) : 0;

    if (argc < self->cf.min_argc || argc > self->cf.max_argc || !has_code(self))
        return false;

    madi_vm_t *vm = MADI_VM;

    for (int i = 0; i < sigc; i++) {
        madi_sig_t *sig = VEC_AT_PTR(self->cf.sigs, i);

        // Most take anything
        if (sig == NULL || (sig->parts == NULL && (sig->check == NULL || sig->check == vm->t_obj)))
            continue;

        if (!madi_sig_is_match(sig, VEC_AT_PTR(&args->stack, i)))
            return false;
    }

    return !args->has_words || has_words(self, args);
}

// Returns the case that takes the arguments, or NULL. This doesn't change anything yet
madi_func_t *madi_func_find_case(madi_func_t *self, madi_scope_t *args) {
    if (!MADI_OBJ_IS_GFUNC(MADI_OBJ(self)))
        return is_case(self, args) ? self : NULL;

    VEC_EACH_PTR(MADI_GFUNC(self)->funcs, i, f, if (is_case(f, args)) return f);
    return NULL;
}

// Puts the arguments where the code of the case looks for them
// The name of the first argument like .x, which is a field of the object that the function is called on
static madi_str_t *find_own(vec_t *sigs) {
    VEC_EACH_PTR(sigs, i, v, {
        madi_sig_t *sig = v;
        madi_str_t *name = sig == NULL          ? NULL
                           : sig->is_self       ? sig->name
                           : sig->parts != NULL ? find_own(MADI_SEQ_DATA(sig->parts))
                                                : NULL;

        if (name != NULL)
            return name;
    });
    return NULL;
}

// Arguments like .x change the object before the code of the function starts, so its promise has to be there already.
// Comes to the same limit as madi_scope_enter
static void check_own(madi_func_t *self, madi_scope_t *args, madi_obj_t *owner) {
    madi_scope_t *home = MADI_LFUNC(self)->scope;
    uint64_t limit = args->limit;
    enum madi_reason reason = args->reason;
    madi_str_t *name = self->cf.sigs != NULL ? find_own(self->cf.sigs) : NULL;

    if (name == NULL && self->cf.rest != NULL && self->cf.rest->is_self)
        name = self->cf.rest->name;

    if (name == NULL || home == NULL)
        return;

    if (MADI_HAS_OPTION(self->cf.opts, MADI_FUNC_IS_READ_ONLY)) {
        limit = UINT64_MAX;
        reason = MADI_FUNC_GET_REASON(self);

    } else if (!MADI_HAS_OPTION(self->cf.opts, MADI_FUNC_IS_ASSIGNED | MADI_FUNC_IS_ASKING)) {
        limit = home->limit;
        reason = home->reason;

    } else if (home->origin == MADI_ORIGIN_LIBRARY) {
        return;

    } else if (home->origin == MADI_ORIGIN_PROGRAM) {
        limit = MADI_HAS_OPTION(self->cf.opts, MADI_FUNC_IS_ASKING) ? UINT64_MAX : args->promise;
        reason = MADI_HAS_OPTION(self->cf.opts, MADI_FUNC_IS_ASKING) ? MADI_REASON_NAME : reason;
    }

    if (owner->o.made >= limit)
        return;

    madi_vm_leave_exec(MADI_VM);
    madi_obj_raise_reach(owner, name, limit, reason);
}

void madi_func_bind_args(madi_func_t *self, madi_scope_t *args, madi_obj_t *recv) {
    vec_t *stack = &args->stack;
    madi_obj_t *owner = self->cf.bound != NULL ? self->cf.bound : recv;
    int sigc = self->cf.sigs != NULL ? VEC_COUNT(self->cf.sigs) : 0;
    madi_sig_t *rest = self->cf.rest;

    // Functions in C find them on the stack
    if (MADI_OBJ_IS_CFUNC(MADI_OBJ(self)))
        return;

    if (MADI_HAS_OPTION(self->cf.opts, MADI_FUNC_KEEPS_PROMISE) || args->limit != 0 || args->promise != 0)
        check_own(self, args, owner);

    for (int i = 0; i < sigc; i++) {
        madi_sig_t *sig = VEC_AT_PTR(self->cf.sigs, i);

        if (sig != NULL)
            bind_arg(owner, args, sig, VEC_AT_PTR(stack, i));
    }

    if (rest != NULL && rest->name != NULL) {
        madi_obj_t *items =
            MADI_OBJ(VEC_IS_INIT(stack) ? madi_list_new_from_darray(MADI_VM, stack) : madi_list_new(MADI_VM));

        vec_offset(MADI_SEQ_DATA(items), sigc);
        madi_obj_set_slot(rest->is_self ? owner : MADI_OBJ(args), MADI_OBJ(rest->name), rest->check, items);
    }
}

// Every argument is checked before binding any, so that a failed match leaves nothing behind
madi_func_t *madi_func_match(madi_func_t *self, madi_scope_t *args, madi_obj_t *recv) {
    madi_func_t *found = madi_func_find_case(self, args);

    if (found != NULL)
        madi_func_bind_args(found, args, recv);

    return found;
}

// Whether binding the arguments does nothing else, like changing self
bool madi_func_only_names_args(madi_func_t *self) {
    if (self->cf.rest != NULL)
        return false;

    if (self->cf.sigs != NULL) {
        VEC_EACH_PTR(self->cf.sigs, i, v, {
            madi_sig_t *sig = v;

            if (sig == NULL || sig->name == NULL || sig->is_self || sig->parts != NULL)
                return false;
        });
    }

    return true;
}

// Finds out whether the code is only something like block() or block(); retry, or nothing at all
void madi_lfunc_read_relay(madi_lfunc_t *self) {
    madi_instr_t *msg = self->first, *apply = msg != NULL ? msg->next : NULL,
                 *rest = apply != NULL ? apply->next : NULL;

    self->is_relay_known = true;
    self->is_retrying = false;
    self->relay = MADI_RELAY_NONE;

    if (self->cf.sigs == NULL || self->cf.rest != NULL || self->cf.result != NULL || VEC_COUNT(self->cf.sigs) > 8 ||
        MADI_HAS_OPTION(self->cf.opts, MADI_FUNC_IS_READ_ONLY))
        return;

    if (!madi_func_only_names_args(MADI_FUNC(self)))
        return;

    if (msg == NULL) {
        self->relay = MADI_RELAY_EMPTY;
        return;
    }

    if (apply == NULL || msg->type != MADI_INSTR_TYPE_SCOPE_MSG || msg->opts != MADI_INSTR_HAS_MSG_ARGS ||
        apply->type != MADI_INSTR_TYPE_APPLY || apply->v != NULL || MADI_HAS_OPTION(apply->opts, MADI_INSTR_HAS_WORDS))
        return;

    if (rest != NULL &&
        (rest->type != MADI_INSTR_TYPE_SCOPE_MSG || rest->opts & (MADI_INSTR_HAS_MSG_ARGS | MADI_INSTR_IS_GET) ||
         rest->next != NULL || vec_str_cmp_cstr(MADI_SEQ_DATA(rest->v), "retry") != 0))
        return;

    int found = MADI_RELAY_NONE;

    VEC_EACH_PTR(self->cf.sigs, i, v, {
        madi_sig_t *sig = v;

        if (rest != NULL && VEC_EQ(MADI_SEQ_DATA(sig->name), MADI_SEQ_DATA(rest->v)))
            return;

        if (VEC_EQ(MADI_SEQ_DATA(sig->name), MADI_SEQ_DATA(msg->v)))
            found = i;
    });

    self->relay = (int8_t)found;
    self->is_retrying = rest != NULL;
}

static void add_cstr(vec_t *text, const char *more) {
    while (*more != '\0')
        vec_str_push(text, *more++);
}

// An argument the way it's written, without the types
static void add_sig(vec_t *text, madi_sig_t *sig) {
    if (sig->parts == NULL) {
        vec_concat(text, MADI_SEQ_DATA(sig->name));
        return;
    }

    add_cstr(text, "[");

    VEC_EACH_PTR(MADI_SEQ_DATA(sig->parts), i, part, {
        if (i > 0)
            add_cstr(text, ", ");

        add_sig(text, part);
    });

    if (sig->rest != NULL) {
        if (VEC_COUNT(MADI_SEQ_DATA(sig->parts)) > 0)
            add_cstr(text, ", ");

        add_sig(text, sig->rest);
        add_cstr(text, "...");
    }

    add_cstr(text, "]");
}

static void add_count(vec_t *text, int count) {
    char number[NUM_CSTR_SIZE];

    num_to_cstr(num_from_int(count), number);
    add_cstr(text, number);
    add_cstr(text, count == 1 ? " item" : " items");
}

// Finds the item that's wrong in an argument like [name, sum], also if it's further in
static madi_sig_t *find_misfit(madi_sig_t *sig, madi_obj_t **arg) {
    while (sig->parts != NULL) {
        vec_t *items = get_items(*arg);
        madi_sig_t *wrong = NULL;

        if (items == NULL || !has_right_size(sig, items))
            break;

        VEC_EACH_PTR(MADI_SEQ_DATA(sig->parts), i, part, {
            if (!madi_sig_is_match(part, VEC_AT_PTR(items, i))) {
                wrong = part;
                *arg = VEC_AT_PTR(items, i);
                break;
            }
        });

        if (wrong == NULL)
            break;

        sig = wrong;
    }

    return sig;
}

// Says what's wrong with an argument. The name is of the function, or NULL for [a, b] := list
static noreturn void raise_misfit(madi_vm_t *vm, madi_sig_t *sig, madi_obj_t *arg, madi_str_t *name) {
    sig = find_misfit(sig, &arg);

    madi_str_t *title = madi_str_new(vm);

    add_sig(MADI_SEQ_DATA(title), sig);

    if (sig->parts == NULL || get_items(arg) == NULL)
        madi_vm_raise_cstr(vm, "%s", madi_check_explain(vm, title, " in ", name, sig->check, arg));

    madi_str_t *counts = madi_str_new(vm);

    if (sig->rest != NULL)
        add_cstr(MADI_SEQ_DATA(counts), "at least ");

    add_count(MADI_SEQ_DATA(counts), VEC_COUNT(MADI_SEQ_DATA(sig->parts)));
    add_cstr(MADI_SEQ_DATA(counts), ", not ");
    add_count(MADI_SEQ_DATA(counts), VEC_COUNT(get_items(arg)));

    if (name == NULL)
        madi_vm_raise_cstr(vm, "%s must be a List with %s", title, counts);

    madi_vm_raise_cstr(vm, "%s in %s must be a List with %s", title, name, counts);
}

// Adds the name that a case has for an argument, unless it's there already
static void add_name(madi_list_t *names, madi_func_t *func, int argi) {
    madi_sig_t *sig = func->cf.sigs != NULL && argi < VEC_COUNT(func->cf.sigs) ? VEC_AT_PTR(func->cf.sigs, argi) : NULL;

    if (sig == NULL || sig->name == NULL)
        return;

    VEC_EACH_PTR(
        MADI_SEQ_DATA(names), i, name, if (VEC_EQ(MADI_SEQ_DATA(MADI_STR(name)), MADI_SEQ_DATA(sig->name))) return);
    vec_ptr_push(MADI_SEQ_DATA(names), sig->name);
}

// Says so if there's a word that none of the cases has there
static void check_words(madi_func_t *self, madi_scope_t *args, madi_str_t *name) {
    int argi = VEC_COUNT(&args->stack) - 1;

    for (madi_instr_t *i = get_last_word(args); i != NULL && i->word != NULL; i = i->prev, argi--) {
        while (madi_instr_is_same_word(i->prev, i))
            i = i->prev;

        madi_list_t *names = madi_list_new(MADI_VM);
        bool is_there = false;

        if (MADI_OBJ_IS_GFUNC(MADI_OBJ(self))) {
            VEC_EACH_PTR(MADI_GFUNC(self)->funcs, at, func, add_name(names, func, argi));

        } else {
            add_name(names, self, argi);
        }

        VEC_EACH_PTR(MADI_SEQ_DATA(names),
                     at,
                     other,
                     is_there = is_there || VEC_EQ(MADI_SEQ_DATA(MADI_STR(other)), MADI_SEQ_DATA(i->word)));

        if (is_there)
            continue;

        bool is_try = vec_str_cmp_cstr(MADI_SEQ_DATA(i->word), "catch") == 0 ||
                      vec_str_cmp_cstr(MADI_SEQ_DATA(i->word), "finally") == 0;

        // Anyone can have arguments with these names, but that's rare
        if (is_try && vec_str_cmp_cstr(MADI_SEQ_DATA(name), "try") != 0)
            madi_vm_raise_cstr(MADI_VM, "%s needs a try before it, as in try { ... } %s { ... }", i->word, i->word);

        if (VEC_COUNT(MADI_SEQ_DATA(names)) == 0)
            madi_vm_raise_cstr(MADI_VM, "%s has no %s", name, i->word);

        madi_str_t *choices = madi_str_new(MADI_VM);

        VEC_EACH_PTR(MADI_SEQ_DATA(names), at, other, {
            if (at > 0)
                add_cstr(MADI_SEQ_DATA(choices), " or ");

            vec_concat(MADI_SEQ_DATA(choices), MADI_SEQ_DATA(MADI_STR(other)));
        });
        madi_vm_raise_cstr(MADI_VM, "%s has no %s there, only %s", name, i->word, choices);
    }
}

// Names the argument if there's only one case, since then it's clear what was meant
void madi_func_raise_mismatch(madi_func_t *self, madi_scope_t *args, madi_str_t *name) {
    check_words(self, args, name);

    // With defaults there's only one that has as many arguments
    if (get_longest(self) != NULL)
        VEC_EACH_PTR(MADI_GFUNC(self)->funcs, i, f, {
            if (madi_func_takes(f, VEC_IS_INIT(&args->stack) ? VEC_COUNT(&args->stack) : 0)) {
                self = f;
                break;
            }
        });

    vec_t *stack = &args->stack, *sigs = self->cf.sigs;

    if (MADI_OBJ_IS_LFUNC(MADI_OBJ(self)) && has_code(self) && sigs != NULL && self->cf.min_argc <= VEC_COUNT(stack) &&
        VEC_COUNT(stack) <= self->cf.max_argc) {
        VEC_EACH_PTR(sigs, i, v, {
            madi_sig_t *sig = v;
            madi_obj_t *arg = VEC_AT_PTR(stack, i);

            if (!madi_sig_is_match(sig, arg))
                raise_misfit(MADI_VM, sig, arg, name);
        });
    }

    madi_vm_raise_cstr(MADI_VM, "No case of %s takes these arguments", name);
}

// Says that a function gave something else than what's after its ->. The caller is where it was called
void madi_func_raise_result(madi_obj_t *check, madi_scope_t *caller, madi_obj_t *result) {
    madi_vm_t *vm = MADI_VM_OF(check);
    madi_instr_t *at = caller != NULL ? caller->current : NULL;

    if (at != NULL && at->type == MADI_INSTR_TYPE_APPLY)
        at = at->prev;

    bool has_name = at != NULL && (at->type == MADI_INSTR_TYPE_APPLY_MSG || at->type == MADI_INSTR_TYPE_SCOPE_MSG ||
                                   at->type == MADI_INSTR_TYPE_SELF_MSG);
    madi_str_t *name = has_name ? MADI_STR(at->v) : madi_str_new_from_cstr(vm, "The function");

    madi_vm_raise_cstr(vm, "%s", madi_check_explain_result(vm, name, check, result));
}

// For a function in C that only looks at its arguments, and never runs other code or asks who called it. See is_leaf in
// obj.c, which knows those of plain values
void madi_func_set_leaf(madi_obj_t *type, const char *name) {
    madi_cfunc_t *func = MADI_CFUNC(madi_obj_get_value_by_cstr(type, name));

    assert(MADI_OBJ_IS_CFUNC(MADI_OBJ(func)));
    func->is_leaf = true;
}

// Marks the only case so far of a method
void madi_func_set_basic(madi_obj_t *type, const char *name, enum madi_basic basic, bool is_update) {
    madi_cfunc_t *func = MADI_CFUNC(madi_obj_get_value_by_cstr(type, name));

    assert(MADI_OBJ_IS_CFUNC(MADI_OBJ(func)));
    func->basic = basic;
    func->is_update = is_update;
}

static madi_obj_t *find_check(madi_obj_t *self, madi_instr_t *instr, madi_str_t *name) {
    struct madi_slot *slot = madi_obj_get_slot_from_any(self, instr->v);

    if (slot != NULL)
        return madi_obj_get_value_from_slot(self, slot);

    if (name == NULL)
        madi_vm_raise_cstr(MADI_VM, "Cannot find %s, which the function should give", instr->v);

    if (vec_str_cmp_cstr(MADI_SEQ_DATA(instr->v), "Character") == 0)
        madi_vm_raise_unknown(MADI_VM, NULL, MADI_STR(instr->v));

    madi_vm_raise_cstr(MADI_VM, "Cannot find %s to check argument %s", instr->v, name);
}

// Something like Date?
static bool is_maybe_name(madi_instr_t *type) {
    madi_instr_t *next = type->next;

    return type->type == MADI_INSTR_TYPE_SCOPE_MSG && next != NULL && next->next == NULL &&
           next->type == MADI_INSTR_TYPE_APPLY_MSG && vec_str_cmp_cstr(MADI_SEQ_DATA(next->v), "_maybe") == 0;
}

// Reads what follows ':' in a signature, either the name of a type or a plain value. The same goes for what follows
// '->', where the name is NULL
static madi_obj_t *get_check(madi_obj_t *self, madi_instr_t *instr, madi_str_t *name) {
    madi_instr_t *next = instr->next;

    if (next == NULL) {
        if (instr->type == MADI_INSTR_TYPE_NUM || instr->type == MADI_INSTR_TYPE_CHAR ||
            instr->type == MADI_INSTR_TYPE_STR)
            return instr->v;

        if (instr->type == MADI_INSTR_TYPE_SCOPE_MSG && !MADI_HAS_OPTION(instr->opts, MADI_INSTR_IS_GET))
            return find_check(self, instr, name);

        // Date? also takes Nil
    } else if (is_maybe_name(instr)) {
        madi_obj_t *check = find_check(self, instr, name), *limit = madi_obj_alloc(MADI_VM->t_limit);

        MADI_LIMIT(limit)->base = madi_obj_add_ref(limit, check);
        return limit;

    } else if (madi_instr_is_call(instr)) {
        return vec_ptr_shift(MADI_SEQ_DATA(MADI_VM->type_calls));

        // -1 is read as 1 followed by -
    } else if (instr->type == MADI_INSTR_TYPE_NUM && next->next == NULL && next->type == MADI_INSTR_TYPE_APPLY_MSG &&
               vec_str_cmp_cstr(MADI_SEQ_DATA(next->v), "-") == 0) {
        num_t num;

        num_multiply(MADI_NUM(instr->v)->data, num_from_int(-1), &num);
        return MADI_OBJ(madi_num_new(MADI_VM, num));
    }

    if (name == NULL)
        madi_vm_raise_cstr(
            MADI_VM, "What a function gives can only be a type, such as Integer or List(Integer), or a plain value");

    madi_vm_raise_cstr(
        MADI_VM,
        "Argument %s can only be checked with a type, such as Integer or List(Integer), or a plain value",
        name);
}

static madi_sig_t *read_sigs(madi_obj_t *self, madi_instr_t *argdef, vec_t *sigs);

// Reads one argument, and returns where it ends
static madi_instr_t *read_sig(madi_obj_t *self, madi_instr_t *argdef, madi_sig_t **sig) {
    // [name, sum] takes a list with two items
    if (argdef->type == MADI_INSTR_TYPE_LIST) {
        madi_list_t *parts = madi_list_new(MADI_VM);

        *sig = madi_sig_new(MADI_VM, NULL, MADI_VM->t_list);
        (*sig)->parts = parts;
        (*sig)->rest = read_sigs(self, MADI_INSTR(argdef->v), MADI_SEQ_DATA(parts));
        return argdef;
    }

    bool is_self = argdef->type == MADI_INSTR_TYPE_SELF_MSG;

    if (!is_self && (argdef->type != MADI_INSTR_TYPE_SCOPE_MSG || MADI_HAS_OPTION(argdef->opts, MADI_INSTR_IS_GET)))
        madi_vm_raise_cstr(MADI_VM, "An argument needs a name. A case for one value looks like { x : 1 | ... }");

    madi_str_t *name = MADI_STR(argdef->v);
    madi_obj_t *type = MADI_VM->t_obj;
    bool is_typed = vec_str_cmp_cstr(MADI_SEQ_DATA(name), ":") == 0;

    if (is_typed) {
        argdef = argdef->next;

        if (argdef == NULL || argdef->type != MADI_INSTR_TYPE_APPLY)
            madi_vm_raise_cstr(MADI_VM, "An argument needs a type or a value after :");

        madi_instr_t *typeinstr = MADI_INSTR(argdef->v);

        name = MADI_STR(typeinstr->v);
        type = get_check(self, typeinstr->next, name);
    }

    *sig = madi_sig_new(MADI_VM, name, madi_check_for_name(MADI_VM->current_scope, name, type));
    (*sig)->is_self = is_self;
    (*sig)->is_typed = is_typed;
    return argdef;
}

// Adds all of them to the list, except for one like others..., which it returns
static madi_sig_t *read_sigs(madi_obj_t *self, madi_instr_t *argdef, vec_t *sigs) {
    madi_sig_t *rest = NULL;

    madi_vm_check_stack(MADI_VM);

    for (; argdef != NULL; argdef = argdef->next) {
        madi_sig_t *sig;

        argdef = read_sig(self, argdef, &sig);

        if (rest != NULL) {
            madi_str_t *title = madi_str_new(MADI_VM);

            add_sig(MADI_SEQ_DATA(title), sig);
            madi_vm_raise_cstr(MADI_VM, "Cannot have the argument %s after one that takes the rest", title);
        }

        madi_str_t *name = sig->name;

        if (name != NULL && VEC_COUNT(MADI_SEQ_DATA(name)) > 3 && vec_str_get(MADI_SEQ_DATA(name), -1) == '.' &&
            vec_str_get(MADI_SEQ_DATA(name), -2) == '.' && vec_str_get(MADI_SEQ_DATA(name), -3) == '.') {
            sig->name = name = MADI_STR(madi_obj_clone(MADI_OBJ(name)));
            vec_limit(MADI_SEQ_DATA(name), -3);
            madi_check_for_name(MADI_VM->current_scope, name, MADI_VM->t_list);
            rest = sig;

        } else {
            vec_ptr_push(sigs, sig);
        }
    }

    return rest;
}

// Whether another argument in here has the same name
static bool has_name(madi_sig_t *self, madi_sig_t *sig) {
    if (self == NULL || self == sig)
        return false;

    if (self->parts != NULL) {
        VEC_EACH_PTR(MADI_SEQ_DATA(self->parts), i, part, if (has_name(part, sig)) return true);
        return has_name(self->rest, sig);
    }

    return self->is_self == sig->is_self && VEC_EQ(MADI_SEQ_DATA(self->name), MADI_SEQ_DATA(sig->name));
}

// Only the last one would get its value. That's fine for _, which says that nobody needs it
static void check_unique(madi_lfunc_t *self, madi_sig_t *sig) {
    if (sig == NULL)
        return;

    if (sig->parts != NULL) {
        VEC_EACH_PTR(MADI_SEQ_DATA(sig->parts), i, part, check_unique(self, part));
        check_unique(self, sig->rest);
        return;
    }

    if (vec_str_cmp_cstr(MADI_SEQ_DATA(sig->name), "_") == 0)
        return;

    bool is_there = has_name(self->cf.rest, sig);

    VEC_EACH_PTR(self->cf.sigs, i, other, is_there = is_there || has_name(other, sig));

    if (is_there)
        madi_vm_raise_cstr(MADI_VM, "Cannot have two arguments named %s", sig->name);
}

// Whether the arguments are the same wherever the code runs, which they aren't with the name of a type
static bool has_type_names(madi_instr_t *argdef) {
    for (; argdef != NULL; argdef = argdef->next) {
        if (argdef->type != MADI_INSTR_TYPE_SCOPE_MSG && argdef->type != MADI_INSTR_TYPE_SELF_MSG)
            return true;

        if (vec_str_cmp_cstr(MADI_SEQ_DATA(argdef->v), ":") == 0)
            return true;
    }

    return false;
}

// Adds what a type such as List(Integer) gives to the list
static void run_type_call(madi_scope_t *scope, madi_instr_t *type, madi_list_t **calls) {
    if (type == NULL)
        return;

    if (!madi_instr_is_call(type) || is_maybe_name(type)) {
        // The type can be in a file of the module that didn't run yet
        if (type->type == MADI_INSTR_TYPE_SCOPE_MSG && madi_obj_get_slot_from_any(MADI_OBJ(scope), type->v) == NULL)
            madi_vm_load_late(MADI_VM_OF(scope), scope, MADI_STR(type->v));

        return;
    }

    // The stack keeps the list, and with it the types, while others run
    if (*calls == NULL)
        madi_scope_stack_push(scope, MADI_OBJ(*calls = madi_list_new(MADI_VM_OF(scope))));

    madi_obj_t *check = madi_check_run(scope->scope, type);

    vec_ptr_push(MADI_SEQ_DATA(*calls), madi_obj_add_ref(MADI_OBJ(*calls), check));
}

// Same for all arguments, in the order in which read_sigs gets to them
static void run_type_calls(madi_scope_t *scope, madi_instr_t *argdef, madi_list_t **calls) {
    madi_vm_check_stack(MADI_VM_OF(scope));

    for (; argdef != NULL; argdef = argdef->next) {
        if (argdef->type == MADI_INSTR_TYPE_LIST)
            run_type_calls(scope, MADI_INSTR(argdef->v), calls);

        else if (argdef->type == MADI_INSTR_TYPE_APPLY && argdef->v != NULL)
            run_type_call(scope, MADI_INSTR(argdef->v)->next, calls);
    }
}

// Gets a function for the code, which all start as copies of the one in the instruction
madi_lfunc_t *madi_lfunc_new_from_code(madi_lfunc_t *code) {
    // The one with all arguments
    if (code->cases != NULL)
        code = vec_ptr_get(MADI_SEQ_DATA(code->cases), 0);

    if (MADI_HAS_OPTION(code->cf.opts, MADI_FUNC_IS_READY))
        return MADI_LFUNC(madi_obj_clone(MADI_OBJ(code)));

    madi_vm_t *vm = MADI_VM_OF(code);
    madi_scope_t *scope = vm->current_scope;
    madi_list_t *calls = NULL;

    // Before there's a function that someone would have to keep
    if (code->cf.sig_def != NULL)
        run_type_calls(scope, code->cf.sig_def, &calls);

    if (code->cf.result_def != NULL)
        run_type_call(scope, code->cf.result_def, &calls);

    vm->type_calls = calls;

    madi_lfunc_t *self = MADI_LFUNC(madi_obj_clone(MADI_OBJ(code)));

    madi_lfunc_update_sig(self);

    if (calls != NULL)
        madi_scope_stack_pop(scope);

    if (self->cf.result_def != NULL || has_type_names(self->cf.sig_def))
        return self;

    MADI_GC_NOTE_CODE(code);

    if (self->cf.sigs != NULL)
        code->cf.sigs = vec_clone(self->cf.sigs);

    code->cf.rest = self->cf.rest;
    code->cf.min_argc = self->cf.min_argc;
    code->cf.max_argc = self->cf.max_argc;
    MADI_SET_OPTION(code->cf.opts, MADI_FUNC_IS_READY);
    madi_lfunc_read_relay(code);
    return self;
}

// The same with all cases, if some of the arguments have a default
madi_func_t *madi_func_new_from_code(madi_lfunc_t *code, madi_scope_t *scope) {
    if (code->cases == NULL) {
        madi_lfunc_t *self = madi_lfunc_new_from_code(code);

        self->scope = MADI_SCOPE(madi_obj_add_ref(MADI_OBJ(self), MADI_OBJ(scope)));
        return MADI_FUNC(self);
    }

    madi_vm_t *vm = MADI_VM_OF(code);
    madi_func_t *result = NULL;

    VEC_EACH_PTR(MADI_SEQ_DATA(code->cases), i, one, {
        madi_lfunc_t *func = madi_lfunc_new_from_code(one);

        func->scope = MADI_SCOPE(madi_obj_add_ref(MADI_OBJ(func), MADI_OBJ(scope)));
        result = i == 0 ? MADI_FUNC(func) : MADI_FUNC(madi_func_combine(result, MADI_FUNC(func)));

        // The types of the next one can run code. Only what's on the stack stays
        if (i > 0)
            madi_scope_stack_pop(vm->current_scope);

        madi_scope_stack_push(vm->current_scope, MADI_OBJ(result));
    });
    madi_scope_stack_pop(vm->current_scope);

    if (MADI_HAS_OPTION(code->cf.opts, MADI_FUNC_IS_ASSIGNED))
        madi_func_set_assigned(result);

    return result;
}

// Says that it has a name, and isn't a block of the code around it
void madi_func_set_assigned(madi_func_t *self) {
    MADI_SET_OPTION(self->cf.opts, MADI_FUNC_IS_ASSIGNED);

    if (get_longest(self) != NULL)
        VEC_EACH_PTR(MADI_GFUNC(self)->funcs, i, f, MADI_SET_OPTION(MADI_FUNC(f)->cf.opts, MADI_FUNC_IS_ASSIGNED));
}

// Whether the code of a function, or of one of its cases, starts there
bool madi_lfunc_has_code(madi_lfunc_t *code, madi_instr_t *first) {
    if (code->cases != NULL)
        VEC_EACH_PTR(MADI_SEQ_DATA(code->cases), i, one, if (MADI_LFUNC(one)->first == first) return true);

    return code->first == first;
}

static void give_parts(madi_sig_t *sig, madi_obj_t *v, madi_part_func_t *give, void *data) {
    if (sig->parts == NULL) {
        give(data, sig->name, madi_sig_get_check(sig), v, sig->is_typed);
        return;
    }

    vec_t *items = get_items(v);

    VEC_EACH_PTR(MADI_SEQ_DATA(sig->parts), i, part, give_parts(part, VEC_AT_PTR(items, i), give, data));

    if (sig->rest != NULL) {
        madi_vm_t *vm = MADI_VM_OF(sig);
        madi_list_t *rest = VEC_IS_INIT(items) ? madi_list_new_from_darray(vm, items) : madi_list_new(vm);

        vec_offset(MADI_SEQ_DATA(rest), VEC_COUNT(MADI_SEQ_DATA(sig->parts)));
        give_parts(sig->rest, MADI_OBJ(rest), give, data);
    }
}

// For [name, sum] := list, where the pattern is a function with only that argument. Nothing gets a value if one of them
// doesn't fit
void madi_func_take_apart(madi_func_t *pattern, madi_obj_t *v, madi_part_func_t *give, void *data) {
    madi_sig_t *sig = VEC_AT_PTR(pattern->cf.sigs, 0);

    if (!madi_sig_is_match(sig, v))
        raise_misfit(MADI_VM_OF(pattern), sig, v, NULL);

    // Something that it runs could change the list
    if (sig->parts != NULL && VEC_IS_INIT(get_items(v)))
        v = MADI_OBJ(madi_list_new_from_darray(MADI_VM_OF(pattern), get_items(v)));

    give_parts(sig, v, give, data);
}

void madi_lfunc_update_sig(madi_lfunc_t *self) {
    madi_instr_t *argdef = self->cf.sig_def;

    if (argdef != NULL && argdef->type == MADI_INSTR_TYPE_STR) {
        self->cf.doc = MADI_STR(argdef->v);
        argdef = argdef->next;
    }

    if (argdef != NULL) {
        if (self->cf.sigs == NULL)
            self->cf.sigs = vec_ptr_alloc();

        self->cf.rest = read_sigs(MADI_OBJ(MADI_VM->current_scope), argdef, self->cf.sigs);
        VEC_EACH_PTR(self->cf.sigs, i, sig, check_unique(self, sig));
    }

    if (self->cf.result_def != NULL)
        self->cf.result = get_check(MADI_OBJ(MADI_VM->current_scope), self->cf.result_def, NULL);

    self->cf.min_argc = self->cf.sigs != NULL ? VEC_COUNT(self->cf.sigs) : 0;
    self->cf.max_argc = self->cf.rest != NULL ? INT_MAX : self->cf.min_argc;
}
