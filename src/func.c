#include "lib.h"

// ext map - types
//
static void alloc_f(lk_obj_t *self, lk_obj_t *parent) {
    LK_FUNC(self)->cf.sigdef = LK_FUNC(parent)->cf.sigdef;
    LK_FUNC(self)->cf.minargc = LK_FUNC(parent)->cf.minargc;
    LK_FUNC(self)->cf.maxargc = LK_FUNC(parent)->cf.maxargc;

    if (LK_FUNC(parent)->cf.sigs != NULL)
        LK_FUNC(self)->cf.sigs = vec_clone(LK_FUNC(parent)->cf.sigs);
    LK_FUNC(self)->cf.rest = LK_FUNC(parent)->cf.rest;
    LK_FUNC(self)->cf.opts = LK_FUNC(parent)->cf.opts;
}

static LK_OBJ_DEFMARKFUNC(mark_f) {
    mark(LK_OBJ(LK_FUNC(self)->cf.sigdef));

    if (LK_FUNC(self)->cf.sigs != NULL)
        VEC_EACH_PTR(LK_FUNC(self)->cf.sigs, i, v, mark(v));
    mark(LK_OBJ(LK_FUNC(self)->cf.rest));
    mark(LK_OBJ(LK_FUNC(self)->cf.doc));
}

static void free_f(lk_obj_t *self) {
    if (LK_FUNC(self)->cf.sigs != NULL)
        vec_free(LK_FUNC(self)->cf.sigs);
}

//
static void alloc_cf(lk_obj_t *self, lk_obj_t *parent) {
    alloc_f(self, parent);
    LK_CFUNC(self)->cc = LK_CFUNC(parent)->cc;
    LK_CFUNC(self)->native = LK_CFUNC(parent)->native;
    LK_CFUNC(self)->cfunc = LK_CFUNC(parent)->cfunc;
}

//
static void alloc_gf(lk_obj_t *self, lk_obj_t *parent) {
    alloc_f(self, parent);
    LK_GFUNC(self)->funcs = vec_clone(LK_GFUNC(parent)->funcs);
}

static LK_OBJ_DEFMARKFUNC(mark_gf) {
    mark_f(self, mark);
    VEC_EACH_PTR(LK_GFUNC(self)->funcs, i, v, mark(v));
}

static void free_gf(lk_obj_t *self) {
    free_f(self);
    vec_free(LK_GFUNC(self)->funcs);
}

//
static void alloc_lf(lk_obj_t *self, lk_obj_t *parent) {
    alloc_f(self, parent);
    LK_LFUNC(self)->scope = LK_LFUNC(parent)->scope;
    LK_LFUNC(self)->first = LK_LFUNC(parent)->first;
}

static LK_OBJ_DEFMARKFUNC(mark_lf) {
    mark_f(self, mark);
    mark(LK_OBJ(LK_LFUNC(self)->scope));
    mark(LK_OBJ(LK_LFUNC(self)->first));
}

//
static void alloc_sig(lk_obj_t *self, lk_obj_t *parent) {
    LK_SIG(self)->name = LK_SIG(parent)->name;
    LK_SIG(self)->check = LK_SIG(parent)->check;
    LK_SIG(self)->isself = LK_SIG(parent)->isself;
}

static LK_OBJ_DEFMARKFUNC(mark_sig) {
    mark(LK_OBJ(LK_SIG(self)->name));
    mark(LK_OBJ(LK_SIG(self)->check));
}

void lk_func_type_init(lk_vm_t *vm) {
    //
    vm->t_func = lk_obj_alloc_type(vm->t_obj, sizeof(lk_func_t));
    lk_obj_set_alloc_func(vm->t_func, alloc_f);
    lk_obj_set_mark_func(vm->t_func, mark_f);
    lk_obj_set_free_func(vm->t_func, free_f);

    //
    vm->t_cfunc = lk_obj_alloc_type(vm->t_func, sizeof(lk_cfunc_t));
    lk_obj_set_alloc_func(vm->t_cfunc, alloc_cf);

    //
    vm->t_gfunc = lk_obj_alloc_type(vm->t_func, sizeof(lk_gfunc_t));
    LK_GFUNC(vm->t_gfunc)->funcs = vec_alloc(sizeof(lk_func_t *), 4);
    lk_obj_set_alloc_func(vm->t_gfunc, alloc_gf);
    lk_obj_set_mark_func(vm->t_gfunc, mark_gf);
    lk_obj_set_free_func(vm->t_gfunc, free_gf);

    //
    vm->t_lfunc = lk_obj_alloc_type(vm->t_func, sizeof(lk_lfunc_t));
    lk_obj_set_alloc_func(vm->t_lfunc, alloc_lf);
    lk_obj_set_mark_func(vm->t_lfunc, mark_lf);

    //
    vm->t_sig = lk_obj_alloc_type(vm->t_obj, sizeof(lk_sig_t));
    lk_obj_set_alloc_func(vm->t_sig, alloc_sig);
    lk_obj_set_mark_func(vm->t_sig, mark_sig);
}

// ext map - funcs
static void add_f_f(lk_obj_t *self, lk_scope_t *local) {
    RETURN(lk_func_combine(LK_FUNC(self), LK_FUNC(ARG(0))));
}

static void addB_f_f(lk_obj_t *self, lk_scope_t *local) {
    lk_gfunc_t *new = lk_func_combine(LK_FUNC(self), LK_FUNC(ARG(0)));

    if (!lk_scope_replace_last_read(local->caller, self, LK_OBJ(new)))
        lk_vm_raise_cstr(VM, "Cannot add to the function without a slot");

    RETURN(new);
}

static void minimum_argument_size_f(lk_obj_t *self, lk_scope_t *local) {
    RETURN(lk_num_new_from_int(VM, LK_FUNC(self)->cf.minargc));
}

static void maximum_argument_size_f(lk_obj_t *self, lk_scope_t *local) {
    RETURN(lk_num_new_from_int(VM, LK_FUNC(self)->cf.maxargc));
}

static void signature_f(lk_obj_t *self, lk_scope_t *local) {
    vec_t *sigs = LK_FUNC(self)->cf.sigs;
    RETURN(sigs != NULL ? lk_list_new_from_darray(VM, sigs) : lk_list_new(VM));
}

static void last_argument_f(lk_obj_t *self, lk_scope_t *local) {
    lk_sig_t *last = LK_FUNC(self)->cf.rest;
    RETURN(last != NULL ? LK_OBJ(last) : NIL);
}

static void functions_gf(lk_obj_t *self, lk_scope_t *local) {
    RETURN(lk_list_new_from_darray(VM, LK_GFUNC(self)->funcs));
}

static void name_sig(lk_obj_t *self, lk_scope_t *local) {
    lk_str_t *name = LK_SIG(self)->name;

    // The function still needs its own
    RETURN(name != NULL ? LK_STRING(lk_obj_clone(LK_OBJ(name))) : lk_str_new_from_cstr(VM, "_"));
}

static void check_sig(lk_obj_t *self, lk_scope_t *local) {
    lk_obj_t *type = LK_SIG(self)->check;

    // Plain strings can change, and the function still needs its own
    if (type != NULL && !LK_OBJ_OWNSVIEW(type) && LK_OBJ_ISTYPE(type, VM->t_str))
        type = lk_obj_clone(type);

    RETURN(type != NULL ? type : VM->t_obj);
}

void lk_func_lib_init(lk_vm_t *vm) {
    lk_obj_t *f = vm->t_func, *sig = vm->t_sig;

    //
    lk_global_set("Function", vm->t_func);
    lk_obj_set_cfunc_lk(f, "+", add_f_f, f, NULL);
    lk_obj_set_cfunc_lk(f, "+=", addB_f_f, f, NULL);
    lk_obj_set_cfield(f, "doc", f, offsetof(lk_func_t, cf.doc));
    lk_obj_set_cfunc_lk(f, "minimum_argument_size", minimum_argument_size_f, NULL);
    lk_obj_set_cfunc_lk(f, "maximum_argument_size", maximum_argument_size_f, NULL);
    lk_obj_set_cfunc_lk(f, "signature", signature_f, NULL);
    lk_obj_set_cfunc_lk(f, "last_argument", last_argument_f, NULL);

    //
    lk_global_set("CFunction", vm->t_cfunc);

    //
    lk_global_set("GenericFunction", vm->t_gfunc);
    lk_obj_set_cfunc_lk(vm->t_gfunc, "functions", functions_gf, NULL);

    //
    lk_global_set("LinkFunction", vm->t_lfunc);

    //
    lk_global_set("Signature", vm->t_sig);
    lk_obj_set_cfunc_lk(sig, "name", name_sig, NULL);
    lk_obj_set_cfunc_lk(sig, "check", check_sig, NULL);
}

// new
lk_cfunc_t *lk_cfunc_new(lk_vm_t *vm, lk_cfunc_lk_t *cfunc, int minargc, int maxargc) {
    lk_cfunc_t *self = LK_CFUNC(lk_obj_alloc(vm->t_cfunc));
    self->cfunc.lk = cfunc;
    self->cf.minargc = minargc;
    self->cf.maxargc = maxargc;

    self->cf.sigs = vec_ptr_alloc_with_capacity(minargc);
    return self;
}

lk_lfunc_t *lk_lfunc_new(lk_vm_t *vm, lk_scope_t *scope, lk_instr_t *first) {
    lk_lfunc_t *self = LK_LFUNC(lk_obj_alloc(vm->t_lfunc));
    self->scope = scope;
    self->first = first;
    self->cf.maxargc = INT_MAX;
    return self;
}

lk_gfunc_t *lk_gfunc_new(lk_vm_t *vm) {
    lk_gfunc_t *self = LK_GFUNC(lk_obj_alloc(vm->t_gfunc));
    return self;
}

lk_sig_t *lk_sig_new(lk_vm_t *vm, lk_str_t *name, lk_obj_t *type) {
    lk_sig_t *self = LK_SIG(lk_obj_alloc(vm->t_sig));
    self->name = name;
    self->check = type;
    return self;
}

// update
// Covers everything that the function shows about itself
void lk_func_freeze(lk_func_t *self) {
    lk_obj_freeze(LK_OBJ(self));

    if (self->cf.doc != NULL)
        lk_obj_freeze(LK_OBJ(self->cf.doc));

    if (self->cf.sigs != NULL)
        VEC_EACH_PTR(self->cf.sigs, i, sig, lk_obj_freeze(sig));

    if (self->cf.rest != NULL)
        lk_obj_freeze(LK_OBJ(self->cf.rest));

    if (LK_OBJ_ISGFUNC(LK_OBJ(self)))
        VEC_EACH_PTR(LK_GFUNC(self)->funcs, i, f, lk_func_freeze(f));
}

// For what runs the code itself instead of calling the function
lk_lfunc_t *lk_func_check_link(lk_obj_t *self) {
    if (!LK_OBJ_ISLFUNC(self) || LK_LFUNC(self)->scope == NULL)
        lk_vm_raise_cstr(VM, "Only a function written in Link can run here");

    return LK_LFUNC(self);
}

// The types themselves can be copied into functions that have no code
static bool has_code(lk_func_t *self) {
    if (LK_OBJ_ISCFUNC(LK_OBJ(self)))
        return LK_CFUNC(self)->cfunc.lk != NULL;

    return LK_OBJ_ISLFUNC(LK_OBJ(self)) && LK_LFUNC(self)->scope != NULL;
}

lk_gfunc_t *lk_func_combine(lk_func_t *self, lk_func_t *other) {
    lk_vm_t *vm = LK_VM(self);
    int other_dist = 0;

    // Combine into a new function so other names for the old one keep their cases
    lk_gfunc_t *result = lk_gfunc_new(vm);
    vec_t *funcs = result->funcs;

    if (LK_OBJ_ISGFUNC(LK_OBJ(self)))
        vec_concat(funcs, LK_GFUNC(self)->funcs);

    else
        vec_ptr_push(funcs, self);

    if (CHKOPT(self->cf.opts, LK_FUNCOASSIGNED))
        SETOPT(result->cf.opts, LK_FUNCOASSIGNED);

    if (other->cf.sigs != NULL) {
        for (int arg_i = 0; arg_i < VEC_COUNT(other->cf.sigs); arg_i++) {
            lk_sig_t *arg = VEC_ATPTR(other->cf.sigs, arg_i);
            other_dist += lk_check_distance(arg->check);
        }
    }

    int func_c = VEC_COUNT(funcs);
    int func_i;

    for (func_i = 0; func_i < func_c; func_i++) {
        lk_lfunc_t *func = VEC_ATPTR(funcs, func_i);
        int dist = 0;

        if (func->cf.sigs != NULL) {
            for (int arg_i = 0; arg_i < VEC_COUNT(func->cf.sigs); arg_i++) {
                lk_sig_t *arg = VEC_ATPTR(func->cf.sigs, arg_i);
                dist += lk_check_distance(arg->check);
            }
        }
        if (other_dist >= dist)
            break;
    }

    if (func_i < func_c)
        vec_ptr_insert(funcs, func_i, other);
    else
        vec_ptr_push(funcs, other);

    return result;
}

// Returns the built-in type of a plain value such as 0, or NULL if check is something to inherit from
static lk_obj_t *get_value_type(lk_obj_t *check) {
    lk_vm_t *vm = LK_VM(check);
    lk_obj_t *type = check->o.view->type;

    // 0 matches 0.0 too
    if (!LK_OBJ_OWNSVIEW(check) && (type == vm->t_int || type == vm->t_float))
        type = vm->t_num;

    if (LK_OBJ_OWNSVIEW(check) || (type != vm->t_num && type != vm->t_char && type != vm->t_str))
        return NULL;

    // Made with 'new', so it's a type like Meters := Number.new
    return lk_obj_getslot(check, LK_OBJ(vm->str_lktype)) == NULL ? type : NULL;
}

bool lk_func_is_match(lk_obj_t *arg, lk_obj_t *check) {
    if (lk_check_fits(arg, check))
        return true;

    lk_vm_t *vm = LK_VM(check);
    lk_obj_t *type = get_value_type(check);

    if (type == NULL || !LK_OBJ_ISTYPE(arg, type))
        return false;
    if (type == vm->t_num)
        return num_cmp(LK_NUMBER(arg)->data, LK_NUMBER(check)->data) == 0;
    if (type == vm->t_char)
        return CHAR(arg) == CHAR(check);

    return VEC_EQ(VEC(arg), VEC(check));
}

static void bind_arg(lk_obj_t *to, lk_sig_t *sig, lk_obj_t *arg) {
    // A value only decides which function to call, so n in { n : 0 | ... } can still change to any number
    lk_obj_t *type = sig->check != NULL ? get_value_type(sig->check) : NULL;

    lk_obj_setslot(to, LK_OBJ(sig->name), type != NULL ? type : sig->check, arg);
}

lk_func_t *lk_func_match(lk_func_t *self, lk_scope_t *args, lk_obj_t *recv) {
    lk_vm_t *vm = LK_VM(self);
    vec_t *funcs, *stack = &args->stack, *sigs;
    int funci, funcc, argi, argc = VEC_COUNT(stack);
    lk_func_t *curr;
    lk_sig_t *sig;
    lk_obj_t *arg;

    if (LK_OBJ_ISGFUNC(LK_OBJ(self))) {
        funcs = LK_GFUNC(self)->funcs;
        funci = 0;
        funcc = VEC_COUNT(funcs);

        if (funcc < 1)
            return NULL;

        curr = VEC_ATPTR(funcs, funci);

    } else {
        funcs = NULL;
        funci = 0;
        funcc = 1;
        curr = self;
    }
findfunc:
    if (has_code(curr) && curr->cf.minargc <= argc && argc <= curr->cf.maxargc) {
        int sigc = curr->cf.sigs != NULL ? VEC_COUNT(curr->cf.sigs) : 0;
        sigs = curr->cf.sigs;

        // Check every argument before binding any, so that a failed match leaves nothing behind
        for (argi = 0; argi < sigc; argi++) {
            sig = VEC_ATPTR(sigs, argi);
            arg = VEC_ATPTR(stack, argi);

            if (sig != NULL && sig->check != NULL && !lk_func_is_match(arg, sig->check))
                goto nextfunc;
        }

        for (argi = 0; argi < sigc; argi++) {
            sig = VEC_ATPTR(sigs, argi);
            arg = VEC_ATPTR(stack, argi);

            if (sig != NULL && sig->name != NULL)
                bind_arg(sig->isself ? recv : LK_OBJ(args), sig, arg);
        }

        if (curr->cf.rest != NULL) {
            sig = curr->cf.rest;

            if (sig != NULL && sig->name != NULL) {
                arg = LK_OBJ(VEC_ISINIT(stack) ? lk_list_new_from_darray(vm, stack) : lk_list_new(vm));
                vec_offset(VEC(arg), argi);
                lk_obj_setslot(sig->isself ? recv : LK_OBJ(args), LK_OBJ(sig->name), sig->check, arg);
            }
        }
        return curr;
    }
nextfunc:
    if (++funci >= funcc)
        return NULL;
    curr = VEC_ATPTR(funcs, funci);
    goto findfunc;
}

// Names the argument if there's only one case, since then it's clear what was meant
void lk_func_raise_mismatch(lk_func_t *self, lk_scope_t *args, lk_str_t *name) {
    vec_t *stack = &args->stack, *sigs = self->cf.sigs;

    if (LK_OBJ_ISLFUNC(LK_OBJ(self)) && has_code(self) && sigs != NULL && self->cf.minargc <= VEC_COUNT(stack) &&
        VEC_COUNT(stack) <= self->cf.maxargc) {
        VEC_EACH_PTR(sigs, i, v, {
            lk_sig_t *sig = v;
            lk_obj_t *arg = VEC_ATPTR(stack, i);

            if (sig->name != NULL && sig->check != NULL && !lk_func_is_match(arg, sig->check))
                lk_vm_raise_cstr(VM, "%s", lk_check_explain(VM, sig->name, " in ", name, sig->check, arg));
        });
    }

    lk_vm_raise_cstr(VM, "No case of %s takes these arguments", name);
}

// Reads what follows ':' in a signature, either the name of a type or a plain value
static lk_obj_t *get_check(lk_obj_t *self, lk_instr_t *instr, lk_str_t *name) {
    lk_instr_t *next = instr->next;

    if (next == NULL) {
        if (instr->type == LK_INSTRTYPE_NUMBER || instr->type == LK_INSTRTYPE_CHAR ||
            instr->type == LK_INSTRTYPE_STRING)
            return instr->v;

        if (instr->type == LK_INSTRTYPE_SCOPEMSG) {
            struct lk_slot *slot = lk_obj_get_slot_from_any(self, instr->v);

            if (slot == NULL)
                lk_vm_raise_cstr(VM, "Cannot find %s to check argument %s", instr->v, name);

            return lk_obj_get_value_from_slot(self, slot);
        }

        // Date? also takes Nil
    } else if (instr->type == LK_INSTRTYPE_SCOPEMSG && next->next == NULL && next->type == LK_INSTRTYPE_APPLYMSG &&
               vec_str_cmp_cstr(VEC(next->v), "_maybe") == 0) {
        struct lk_slot *slot = lk_obj_get_slot_from_any(self, instr->v);

        if (slot == NULL)
            lk_vm_raise_cstr(VM, "Cannot find %s to check argument %s", instr->v, name);

        lk_obj_t *limit = lk_obj_alloc(VM->t_limit);

        LK_LIMIT(limit)->base = lk_obj_add_ref(limit, lk_obj_get_value_from_slot(self, slot));
        return limit;

        // -1 is read as 1 followed by -
    } else if (instr->type == LK_INSTRTYPE_NUMBER && next->next == NULL && next->type == LK_INSTRTYPE_APPLYMSG &&
               vec_str_cmp_cstr(VEC(next->v), "-") == 0) {
        num_t num;

        num_multiply(LK_NUMBER(instr->v)->data, num_from_int(-1), &num);
        return LK_OBJ(lk_num_new(VM, num));
    }

    lk_vm_raise_cstr(VM, "Argument %s can only be checked with the name of a type or a plain value", name);
}

// Only the last one would get its value
static void check_unique(lk_lfunc_t *self, lk_sig_t *sig) {
    VEC_EACH_PTR(self->cf.sigs, i, v, {
        lk_sig_t *other = v;

        if (other != sig && other->isself == sig->isself && VEC_EQ(VEC(other->name), VEC(sig->name)))
            lk_vm_raise_cstr(VM, "Cannot have two arguments named %s", sig->name);
    });
}

void lk_lfunc_update_sig(lk_lfunc_t *self) {
    lk_instr_t *argdef = self->cf.sigdef;
    vec_t *sigs = self->cf.sigs;

    if (argdef != NULL && argdef->type == LK_INSTRTYPE_STRING) {
        self->cf.doc = LK_STRING(argdef->v);
        argdef = argdef->next;
    }
    for (; argdef != NULL; argdef = argdef->next) {
        bool isself = argdef->type == LK_INSTRTYPE_SELFMSG;

        if (isself || argdef->type == LK_INSTRTYPE_SCOPEMSG) {
            lk_str_t *name = LK_STRING(argdef->v);
            lk_obj_t *type;

            if (vec_str_cmp_cstr(VEC(name), ":") == 0) {
                argdef = argdef->next;

                if (argdef != NULL && argdef->type == LK_INSTRTYPE_APPLY) {
                    lk_instr_t *typeinstr = LK_INSTR(argdef->v);
                    name = LK_STRING(typeinstr->v);
                    type = get_check(LK_OBJ(VM->currscope), typeinstr->next, name);

                } else {
                    lk_vm_raise_cstr(VM, "An argument needs a type or a value after :");
                }

            } else {
                type = VM->t_obj;
            }
            if (self->cf.rest != NULL)
                lk_vm_raise_cstr(VM, "Cannot have the argument %s after one that takes the rest", name);

            lk_sig_t *sig = lk_sig_new(VM, name, type);
            sig->isself = isself;

            if (sigs == NULL)
                sigs = self->cf.sigs = vec_ptr_alloc();

            if (VEC_COUNT(VEC(name)) > 3 && vec_str_get(VEC(name), -1) == '.' && vec_str_get(VEC(name), -2) == '.' &&
                vec_str_get(VEC(name), -3) == '.') {
                sig->name = name = LK_STRING(lk_obj_clone(LK_OBJ(name)));
                vec_limit(VEC(name), -3);
                self->cf.minargc = VEC_COUNT(sigs);
                self->cf.maxargc = INT_MAX;
                self->cf.rest = sig;

            } else {
                vec_ptr_push(sigs, sig);
            }

            check_unique(self, sig);

        } else {
            lk_vm_raise_cstr(VM, "An argument needs a name");
        }
    }

    if (self->cf.rest == NULL)
        self->cf.minargc = self->cf.maxargc = sigs != NULL ? VEC_COUNT(sigs) : 0;
}
