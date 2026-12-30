#include "lib.h"

// ext map - types
//
static void alloc_f(lk_obj_t *self, lk_obj_t *parent) {
    LK_FUNC(self)->cf.sigdef = LK_FUNC(parent)->cf.sigdef;
    LK_FUNC(self)->cf.resultdef = LK_FUNC(parent)->cf.resultdef;
    LK_FUNC(self)->cf.result = LK_FUNC(parent)->cf.result;
    LK_FUNC(self)->cf.bound = LK_FUNC(parent)->cf.bound;
    LK_FUNC(self)->cf.origin = LK_FUNC(parent)->cf.origin;
    LK_FUNC(self)->cf.minargc = LK_FUNC(parent)->cf.minargc;
    LK_FUNC(self)->cf.maxargc = LK_FUNC(parent)->cf.maxargc;

    if (LK_FUNC(parent)->cf.sigs != NULL)
        LK_FUNC(self)->cf.sigs = vec_clone(LK_FUNC(parent)->cf.sigs);
    LK_FUNC(self)->cf.rest = LK_FUNC(parent)->cf.rest;
    LK_FUNC(self)->cf.opts = LK_FUNC(parent)->cf.opts;
}

static LK_OBJ_DEFMARKFUNC(mark_f) {
    mark(LK_OBJ(LK_FUNC(self)->cf.sigdef));
    mark(LK_OBJ(LK_FUNC(self)->cf.resultdef));
    mark(LK_FUNC(self)->cf.result);
    mark(LK_FUNC(self)->cf.bound);
    mark(LK_OBJ(LK_FUNC(self)->cf.origin));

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
    LK_CFUNC(self)->basic = LK_CFUNC(parent)->basic;
    LK_CFUNC(self)->is_update = LK_CFUNC(parent)->is_update;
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
    LK_LFUNC(self)->relay = LK_LFUNC(parent)->relay;
    LK_LFUNC(self)->is_retrying = LK_LFUNC(parent)->is_retrying;
    LK_LFUNC(self)->is_relay_known = LK_LFUNC(parent)->is_relay_known;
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
    LK_SIG(self)->parts = LK_SIG(parent)->parts;
    LK_SIG(self)->rest = LK_SIG(parent)->rest;
    LK_SIG(self)->isself = LK_SIG(parent)->isself;
}

static LK_OBJ_DEFMARKFUNC(mark_sig) {
    mark(LK_OBJ(LK_SIG(self)->name));
    mark(LK_OBJ(LK_SIG(self)->check));
    mark(LK_OBJ(LK_SIG(self)->parts));
    mark(LK_OBJ(LK_SIG(self)->rest));
}

void lk_func_type_init(lk_vm_t *vm) {
    //
    vm->t_func = lk_obj_alloc_type(vm->t_obj, sizeof(lk_func_t));
    vm->t_func->o.view->kinds |= LK_VIEWKIND_FUNC;
    lk_obj_set_alloc_func(vm->t_func, alloc_f);
    lk_obj_set_mark_func(vm->t_func, mark_f);
    lk_obj_set_free_func(vm->t_func, free_f);

    //
    vm->t_cfunc = lk_obj_alloc_type(vm->t_func, sizeof(lk_cfunc_t));
    vm->t_cfunc->o.view->kinds |= LK_VIEWKIND_CFUNC;
    lk_obj_set_alloc_func(vm->t_cfunc, alloc_cf);

    //
    vm->t_gfunc = lk_obj_alloc_type(vm->t_func, sizeof(lk_gfunc_t));
    vm->t_gfunc->o.view->kinds |= LK_VIEWKIND_GFUNC;
    LK_GFUNC(vm->t_gfunc)->funcs = vec_alloc(sizeof(lk_func_t *), 4);
    lk_obj_set_alloc_func(vm->t_gfunc, alloc_gf);
    lk_obj_set_mark_func(vm->t_gfunc, mark_gf);
    lk_obj_set_free_func(vm->t_gfunc, free_gf);

    //
    vm->t_lfunc = lk_obj_alloc_type(vm->t_func, sizeof(lk_lfunc_t));
    vm->t_lfunc->o.view->kinds |= LK_VIEWKIND_LFUNC;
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

    if (!lk_scope_replace_last_read(local->caller, LK_OBJ(new)))
        lk_vm_raise_cstr(VM, "Cannot add to the function without a slot");

    RETURN(new);
}

// rex@bark is a new one every time, but it's still the same as another rex@bark
static bool is_same(lk_func_t *self, lk_func_t *other) {
    if (self == other)
        return true;

    if (LK_OBJ_ISGFUNC(LK_OBJ(self)) && LK_OBJ_ISGFUNC(LK_OBJ(other))) {
        vec_t *mine = LK_GFUNC(self)->funcs, *others = LK_GFUNC(other)->funcs;

        if (VEC_COUNT(mine) != VEC_COUNT(others))
            return false;

        VEC_EACH_PTR(mine, i, f, if (!is_same(f, VEC_ATPTR(others, i))) return false);
        return true;
    }

    return self->cf.bound != NULL && self->cf.bound == other->cf.bound && self->cf.origin == other->cf.origin;
}

static void eq_f_f(lk_obj_t *self, lk_scope_t *local) {
    RETURN(is_same(LK_FUNC(self), LK_FUNC(ARG(0))) ? TRUE : FALSE);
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

// Object if it can be anything, like the check of an argument
static void result_f(lk_obj_t *self, lk_scope_t *local) {
    lk_obj_t *result = LK_FUNC(self)->cf.result;

    if (result != NULL && !LK_OBJ_OWNSVIEW(result) && LK_OBJ_ISTYPE(result, VM->t_str))
        result = lk_obj_clone(result);

    RETURN(result != NULL ? result : VM->t_obj);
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
    lk_obj_set_cfunc_lk(f, "==", eq_f_f, f, NULL);
    lk_obj_set_cfunc_lk(f, "+=", addB_f_f, f, NULL);
    lk_obj_set_cfield(f, "doc", f, offsetof(lk_func_t, cf.doc));
    lk_obj_set_cfunc_lk(f, "minimum_argument_size", minimum_argument_size_f, NULL);
    lk_obj_set_cfunc_lk(f, "maximum_argument_size", maximum_argument_size_f, NULL);
    lk_obj_set_cfunc_lk(f, "result", result_f, NULL);
    lk_obj_set_cfunc_lk(f, "signature", signature_f, NULL);
    lk_obj_set_cfunc_lk(f, "last_argument", last_argument_f, NULL);

    //
    lk_global_set("CFunction", vm->t_cfunc);

    //
    lk_global_set("GenericFunction", vm->t_gfunc);
    lk_obj_set_cfunc_lk(vm->t_gfunc, "functions", functions_gf, NULL);

    //
    lk_global_set("LinkFunction", vm->t_lfunc); // Its old name
    lk_global_set("MadiFunction", vm->t_lfunc);

    //
    lk_global_set("Signature", vm->t_sig);
    lk_obj_set_cfunc_lk(sig, "name", name_sig, NULL);
    lk_obj_set_cfunc_lk(sig, "check", check_sig, NULL);

    // What they give
    lk_obj_set_cfunc_result(f, vm->t_bool, "==", NULL);
    lk_obj_set_cfunc_result(f, vm->t_int, "minimum_argument_size", "maximum_argument_size", NULL);
    lk_obj_set_cfunc_result(f, vm->t_list, "signature", NULL);
    lk_obj_set_cfunc_result(vm->t_gfunc, vm->t_list, "functions", NULL);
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

// A copy that always runs for this object, wherever it's called from
lk_func_t *lk_func_bind(lk_func_t *self, lk_obj_t *recv) {
    lk_func_t *result = LK_FUNC(lk_obj_clone(LK_OBJ(self)));

    result->cf.doc = self->cf.doc;

    if (LK_OBJ_ISGFUNC(LK_OBJ(self))) {
        vec_t *funcs = LK_GFUNC(result)->funcs;

        VEC_EACH_PTR(funcs, i, f, vec_ptr_set(funcs, i, lk_func_bind(f, recv)));
        return result;
    }

    // Once it has one it keeps it, also as the method of something else
    if (result->cf.bound == NULL) {
        result->cf.bound = lk_obj_add_ref(LK_OBJ(result), recv);
        result->cf.origin = self;
    }

    return result;
}

// How specific an argument is. One like [name, sum] is more so than any list, and less if it takes more items
static int get_distance(lk_sig_t *sig) {
    int distance = lk_check_distance(sig->check);

    if (sig->parts != NULL) {
        distance += sig->rest == NULL ? 2 : 1;
        VEC_EACH_PTR(VEC(sig->parts), i, part, distance += get_distance(part));
    }

    return distance;
}

static int get_total_distance(lk_func_t *self) {
    int distance = 0;

    if (self->cf.sigs != NULL)
        VEC_EACH_PTR(self->cf.sigs, i, sig, distance += get_distance(sig));

    return distance;
}

// For what runs the code itself instead of calling the function
lk_lfunc_t *lk_func_check_link(lk_obj_t *self) {
    if (!LK_OBJ_ISLFUNC(self) || LK_LFUNC(self)->scope == NULL)
        lk_vm_raise_cstr(VM, "Only a function written in Madi can run here");

    return LK_LFUNC(self);
}

// The types themselves can be copied into functions that have no code
static bool has_code(lk_func_t *self) {
    if (LK_OBJ_ISCFUNC(LK_OBJ(self)))
        return LK_CFUNC(self)->cfunc.lk != NULL;

    return LK_OBJ_ISLFUNC(LK_OBJ(self)) && LK_LFUNC(self)->scope != NULL;
}

// If any of it is written in Madi
bool lk_func_is_link(lk_func_t *self) {
    if (LK_OBJ_ISGFUNC(LK_OBJ(self))) {
        VEC_EACH_PTR(LK_GFUNC(self)->funcs, i, f, if (lk_func_is_link(f)) return true);
        return false;
    }

    return LK_OBJ_ISLFUNC(LK_OBJ(self));
}

// Returns the same function, but one that has to give True or False, and can only change what it made. Other names for
// the old one still have that
lk_func_t *lk_func_make_answer(lk_func_t *self) {
    lk_vm_t *vm = LK_VM(self);
    lk_obj_t *result = self->cf.result;

    bool is_answer = result != NULL && (result == vm->t_bool || result == vm->t_true || result == vm->t_false);

    // One in C doesn't change anything if it says that
    if (is_answer && (LK_OBJ_ISCFUNC(LK_OBJ(self)) || CHKOPT(self->cf.opts, LK_FUNCOASKING)))
        return self;

    if (result != NULL && !is_answer)
        lk_vm_raise_cstr(vm,
                         "A name that ends with ? needs a function that gives a Boolean, not %s",
                         lk_check_describe_check(result));

    if (LK_OBJ_ISCFUNC(LK_OBJ(self)))
        lk_vm_raise_cstr(vm,
                         "A name that ends with ? needs a function that gives a Boolean, which this one doesn't say");

    lk_func_t *answer = LK_FUNC(lk_obj_clone(LK_OBJ(self)));

    answer->cf.doc = self->cf.doc;

    if (LK_OBJ_ISGFUNC(LK_OBJ(self))) {
        VEC_EACH_PTR(LK_GFUNC(answer)->funcs, i, f, {
            lk_func_t *one = lk_func_make_answer(f);

            vec_ptr_set(LK_GFUNC(answer)->funcs, i, lk_obj_add_ref(LK_OBJ(answer), LK_OBJ(one)));
        });

        return answer;
    }

    if (!is_answer)
        answer->cf.result = vm->t_bool;

    SETOPT(answer->cf.opts, LK_FUNCOASKING);

    // It may only have been fast because it could give anything
    if (LK_OBJ_ISLFUNC(LK_OBJ(answer)))
        LK_LFUNC(answer)->is_relay_known = false;

    return answer;
}

lk_gfunc_t *lk_func_combine(lk_func_t *self, lk_func_t *other) {
    lk_vm_t *vm = LK_VM(self);
    int other_dist = get_total_distance(other);

    // Combine into a new function so other names for the old one keep their cases
    lk_gfunc_t *result = lk_gfunc_new(vm);
    vec_t *funcs = result->funcs;

    if (LK_OBJ_ISGFUNC(LK_OBJ(self)))
        vec_concat(funcs, LK_GFUNC(self)->funcs);

    else
        vec_ptr_push(funcs, self);

    if (CHKOPT(self->cf.opts, LK_FUNCOASSIGNED))
        SETOPT(result->cf.opts, LK_FUNCOASSIGNED);

    int func_c = VEC_COUNT(funcs);
    int func_i;

    for (func_i = 0; func_i < func_c; func_i++) {
        if (other_dist >= get_total_distance(VEC_ATPTR(funcs, func_i)))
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

// The items of a list for an argument like [name, sum], or NULL if it's something else
static vec_t *get_items(lk_obj_t *arg) {
    lk_vm_t *vm = LK_VM(arg);
    return LK_OBJ_ISTYPE(arg, vm->t_list) && lk_obj_has_data_of(arg, vm->t_list) ? VEC(arg) : NULL;
}

static bool has_right_size(lk_sig_t *self, vec_t *items) {
    int size = VEC_COUNT(VEC(self->parts));
    return self->rest != NULL ? VEC_COUNT(items) >= size : VEC_COUNT(items) == size;
}

bool lk_sig_is_match(lk_sig_t *self, lk_obj_t *arg) {
    lk_obj_t *check = self->check;

    // True and False, which is what most functions with cases for values look for
    if (check != NULL && arg->o.view == VM->t_bool->o.view && check->o.view == arg->o.view && check != VM->t_bool &&
        arg != VM->t_bool)
        return arg == check && self->parts == NULL;

    // Either it's of that type, or what isn't has to be equal to a value
    if (check != NULL && check != VM->t_obj) {
        bool is_known = !LK_OBJ_ISLIMIT(check) && arg != check;

        if (!(is_known && lk_obj_isa_cached(arg, check, &self->cache)) &&
            ((is_known && get_value_type(check) == NULL) || !lk_func_is_match(arg, check)))
            return false;
    }

    if (self->parts == NULL)
        return true;

    vec_t *items = get_items(arg);

    if (items == NULL || !has_right_size(self, items))
        return false;

    VEC_EACH_PTR(VEC(self->parts), i, part, if (!lk_sig_is_match(part, VEC_ATPTR(items, i))) return false);
    return true;
}

lk_obj_t *lk_sig_get_check(lk_sig_t *sig) {
    lk_obj_t *type = sig->check != NULL ? get_value_type(sig->check) : NULL;
    return type != NULL ? type : sig->check;
}

// Most of the time, the argument gets a new variable in a new scope, and the last call had the same ones
static bool bind_quickly(lk_scope_t *args, lk_sig_t *sig, lk_obj_t *arg) {
    lk_slots_t *slots = args->o.slots;
    lk_layout_t *more = slots != NULL ? slots->layout->last_more : NULL;

    if (more == NULL || !more->is_last_plain || slots->is_frozen || slots->is_watched)
        return false;

    int at = slots->layout->count;
    vec_t *name = VEC(more->names[at].name), *other = VEC(sig->name);

    // The arguments fit already, but a plain value isn't what the variable is checked for
    if (name->first != other->first || VEC_COUNT(name) != VEC_COUNT(other) || at == slots->capacity ||
        (sig->check != NULL && (!sig->is_type || sig->check == LK_VM(args)->t_answer)))
        return false;

    slots->items[at] = (struct lk_slot){.check = sig->check, .value.lkobj = lk_obj_add_ref(LK_OBJ(args), arg)};
    slots->layout = more;
    return true;
}

static void bind_arg(lk_obj_t *recv, lk_scope_t *args, lk_sig_t *sig, lk_obj_t *arg) {
    if (sig->parts != NULL) {
        lk_vm_t *vm = LK_VM(args);
        vec_t *items = get_items(arg);

        VEC_EACH_PTR(VEC(sig->parts), i, part, bind_arg(recv, args, part, VEC_ATPTR(items, i)));

        if (sig->rest != NULL) {
            lk_list_t *rest = VEC_ISINIT(items) ? lk_list_new_from_darray(vm, items) : lk_list_new(vm);

            vec_offset(VEC(rest), VEC_COUNT(VEC(sig->parts)));
            bind_arg(recv, args, sig->rest, LK_OBJ(rest));
        }
    }

    if (sig->name == NULL)
        return;

    if (!sig->isself && bind_quickly(args, sig, arg))
        return;

    // A value only decides which function to call, so n in { n : 0 | ... } can still change to any number
    lk_obj_t *type = sig->check != NULL ? get_value_type(sig->check) : NULL;

    sig->is_type = type == NULL;

    if (type == NULL)
        type = sig->check;

    if (sig->isself)
        lk_obj_setslot(recv, LK_OBJ(sig->name), type, arg);
    else
        lk_obj_set_argument(LK_OBJ(args), LK_OBJ(sig->name), type, arg);
}

// If a case has room for that many arguments, whatever they are
bool lk_func_takes(lk_func_t *self, int count) {
    if (LK_OBJ_ISGFUNC(LK_OBJ(self))) {
        VEC_EACH_PTR(LK_GFUNC(self)->funcs, i, f, if (lk_func_takes(f, count)) return true);
        return false;
    }

    return self->cf.minargc <= count && count <= self->cf.maxargc;
}

// The last of the arguments with a word in front, or NULL if there are none
static lk_instr_t *get_last_word(lk_scope_t *args) {
    lk_instr_t *instr = args->has_words ? args->first : NULL;

    while (instr != NULL && instr->next != NULL)
        instr = instr->next;

    return instr;
}

// Whether each word is the name of the argument that gets its block. They always come last
static bool has_words(lk_func_t *self, lk_scope_t *args) {
    int argi = VEC_COUNT(&args->stack) - 1, sigc = self->cf.sigs != NULL ? VEC_COUNT(self->cf.sigs) : 0;

    for (lk_instr_t *i = get_last_word(args); i != NULL && i->word != NULL; i = i->prev, argi--) {
        lk_sig_t *sig = argi < sigc ? VEC_ATPTR(self->cf.sigs, argi) : NULL;

        if (sig == NULL || sig->name == NULL || !VEC_EQ(VEC(sig->name), VEC(i->word)))
            return false;
    }

    return true;
}

static bool is_case(lk_func_t *self, lk_scope_t *args) {
    int argc = VEC_COUNT(&args->stack), sigc = self->cf.sigs != NULL ? VEC_COUNT(self->cf.sigs) : 0;

    if (argc < self->cf.minargc || argc > self->cf.maxargc || !has_code(self))
        return false;

    lk_vm_t *vm = VM;

    for (int i = 0; i < sigc; i++) {
        lk_sig_t *sig = VEC_ATPTR(self->cf.sigs, i);

        // Most take anything
        if (sig == NULL || (sig->parts == NULL && (sig->check == NULL || sig->check == vm->t_obj)))
            continue;

        if (!lk_sig_is_match(sig, VEC_ATPTR(&args->stack, i)))
            return false;
    }

    return !args->has_words || has_words(self, args);
}

// Returns the case that takes the arguments, or NULL. This doesn't change anything yet
lk_func_t *lk_func_find_case(lk_func_t *self, lk_scope_t *args) {
    if (!LK_OBJ_ISGFUNC(LK_OBJ(self)))
        return is_case(self, args) ? self : NULL;

    VEC_EACH_PTR(LK_GFUNC(self)->funcs, i, f, if (is_case(f, args)) return f);
    return NULL;
}

// Puts the arguments where the code of the case looks for them
void lk_func_bind_args(lk_func_t *self, lk_scope_t *args, lk_obj_t *recv) {
    vec_t *stack = &args->stack;
    lk_obj_t *owner = self->cf.bound != NULL ? self->cf.bound : recv;
    int sigc = self->cf.sigs != NULL ? VEC_COUNT(self->cf.sigs) : 0;
    lk_sig_t *rest = self->cf.rest;

    // Functions in C find them on the stack
    if (LK_OBJ_ISCFUNC(LK_OBJ(self)))
        return;

    for (int i = 0; i < sigc; i++) {
        lk_sig_t *sig = VEC_ATPTR(self->cf.sigs, i);

        if (sig != NULL)
            bind_arg(owner, args, sig, VEC_ATPTR(stack, i));
    }

    if (rest != NULL && rest->name != NULL) {
        lk_obj_t *items = LK_OBJ(VEC_ISINIT(stack) ? lk_list_new_from_darray(VM, stack) : lk_list_new(VM));

        vec_offset(VEC(items), sigc);
        lk_obj_setslot(rest->isself ? owner : LK_OBJ(args), LK_OBJ(rest->name), rest->check, items);
    }
}

// Every argument is checked before binding any, so that a failed match leaves nothing behind
lk_func_t *lk_func_match(lk_func_t *self, lk_scope_t *args, lk_obj_t *recv) {
    lk_func_t *found = lk_func_find_case(self, args);

    if (found != NULL)
        lk_func_bind_args(found, args, recv);

    return found;
}

// Whether binding the arguments does nothing else, like changing self
bool lk_func_only_names_args(lk_func_t *self) {
    if (self->cf.rest != NULL)
        return false;

    if (self->cf.sigs != NULL) {
        VEC_EACH_PTR(self->cf.sigs, i, v, {
            lk_sig_t *sig = v;

            if (sig == NULL || sig->name == NULL || sig->isself || sig->parts != NULL)
                return false;
        });
    }

    return true;
}

// Finds out whether the code is only something like block() or block(); retry, or nothing at all
void lk_lfunc_read_relay(lk_lfunc_t *self) {
    lk_instr_t *msg = self->first, *apply = msg != NULL ? msg->next : NULL, *rest = apply != NULL ? apply->next : NULL;

    self->is_relay_known = true;
    self->is_retrying = false;
    self->relay = LK_RELAY_NONE;

    if (self->cf.sigs == NULL || self->cf.rest != NULL || self->cf.result != NULL || VEC_COUNT(self->cf.sigs) > 8)
        return;

    if (!lk_func_only_names_args(LK_FUNC(self)))
        return;

    if (msg == NULL) {
        self->relay = LK_RELAY_EMPTY;
        return;
    }

    if (apply == NULL || msg->type != LK_INSTRTYPE_SCOPEMSG || msg->opts != LK_INSTROHASMSGARGS ||
        apply->type != LK_INSTRTYPE_APPLY || apply->v != NULL || CHKOPT(apply->opts, LK_INSTROHASWORDS))
        return;

    if (rest != NULL && (rest->type != LK_INSTRTYPE_SCOPEMSG || rest->opts & (LK_INSTROHASMSGARGS | LK_INSTROISGET) ||
                         rest->next != NULL || vec_str_cmp_cstr(VEC(rest->v), "retry") != 0))
        return;

    int found = LK_RELAY_NONE;

    VEC_EACH_PTR(self->cf.sigs, i, v, {
        lk_sig_t *sig = v;

        if (rest != NULL && VEC_EQ(VEC(sig->name), VEC(rest->v)))
            return;

        if (VEC_EQ(VEC(sig->name), VEC(msg->v)))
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
static void add_sig(vec_t *text, lk_sig_t *sig) {
    if (sig->parts == NULL) {
        vec_concat(text, VEC(sig->name));
        return;
    }

    add_cstr(text, "[");

    VEC_EACH_PTR(VEC(sig->parts), i, part, {
        if (i > 0)
            add_cstr(text, ", ");

        add_sig(text, part);
    });

    if (sig->rest != NULL) {
        if (VEC_COUNT(VEC(sig->parts)) > 0)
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
static lk_sig_t *find_misfit(lk_sig_t *sig, lk_obj_t **arg) {
    while (sig->parts != NULL) {
        vec_t *items = get_items(*arg);
        lk_sig_t *wrong = NULL;

        if (items == NULL || !has_right_size(sig, items))
            break;

        VEC_EACH_PTR(VEC(sig->parts), i, part, {
            if (!lk_sig_is_match(part, VEC_ATPTR(items, i))) {
                wrong = part;
                *arg = VEC_ATPTR(items, i);
                break;
            }
        });

        if (wrong == NULL)
            break;

        sig = wrong;
    }

    return sig;
}

// Says what's wrong with an argument. The name is of the function
static noreturn void raise_misfit(lk_vm_t *vm, lk_sig_t *sig, lk_obj_t *arg, lk_str_t *name) {
    sig = find_misfit(sig, &arg);

    lk_str_t *title = lk_str_new(vm);

    add_sig(VEC(title), sig);

    if (sig->parts == NULL || get_items(arg) == NULL)
        lk_vm_raise_cstr(vm, "%s", lk_check_explain(vm, title, " in ", name, sig->check, arg));

    lk_str_t *counts = lk_str_new(vm);

    if (sig->rest != NULL)
        add_cstr(VEC(counts), "at least ");

    add_count(VEC(counts), VEC_COUNT(VEC(sig->parts)));
    add_cstr(VEC(counts), ", not ");
    add_count(VEC(counts), VEC_COUNT(get_items(arg)));
    lk_vm_raise_cstr(vm, "%s in %s must be a List with %s", title, name, counts);
}

// Adds the name that a case has for an argument, unless it's there already
static void add_name(lk_list_t *names, lk_func_t *func, int argi) {
    lk_sig_t *sig = func->cf.sigs != NULL && argi < VEC_COUNT(func->cf.sigs) ? VEC_ATPTR(func->cf.sigs, argi) : NULL;

    if (sig == NULL || sig->name == NULL)
        return;

    VEC_EACH_PTR(VEC(names), i, name, if (VEC_EQ(VEC(LK_STRING(name)), VEC(sig->name))) return);
    vec_ptr_push(VEC(names), sig->name);
}

// Says so if there's a word that none of the cases has there
static void check_words(lk_func_t *self, lk_scope_t *args, lk_str_t *name) {
    int argi = VEC_COUNT(&args->stack) - 1;

    for (lk_instr_t *i = get_last_word(args); i != NULL && i->word != NULL; i = i->prev, argi--) {
        lk_list_t *names = lk_list_new(VM);
        bool is_there = false;

        if (LK_OBJ_ISGFUNC(LK_OBJ(self))) {
            VEC_EACH_PTR(LK_GFUNC(self)->funcs, at, func, add_name(names, func, argi));

        } else {
            add_name(names, self, argi);
        }

        VEC_EACH_PTR(VEC(names), at, other, is_there = is_there || VEC_EQ(VEC(LK_STRING(other)), VEC(i->word)));

        if (is_there)
            continue;

        if (VEC_COUNT(VEC(names)) == 0)
            lk_vm_raise_cstr(VM, "%s has no %s", name, i->word);

        lk_str_t *choices = lk_str_new(VM);

        VEC_EACH_PTR(VEC(names), at, other, {
            if (at > 0)
                add_cstr(VEC(choices), " or ");

            vec_concat(VEC(choices), VEC(LK_STRING(other)));
        });
        lk_vm_raise_cstr(VM, "%s has no %s there, only %s", name, i->word, choices);
    }
}

// Names the argument if there's only one case, since then it's clear what was meant
void lk_func_raise_mismatch(lk_func_t *self, lk_scope_t *args, lk_str_t *name) {
    vec_t *stack = &args->stack, *sigs = self->cf.sigs;

    check_words(self, args, name);

    if (LK_OBJ_ISLFUNC(LK_OBJ(self)) && has_code(self) && sigs != NULL && self->cf.minargc <= VEC_COUNT(stack) &&
        VEC_COUNT(stack) <= self->cf.maxargc) {
        VEC_EACH_PTR(sigs, i, v, {
            lk_sig_t *sig = v;
            lk_obj_t *arg = VEC_ATPTR(stack, i);

            if (!lk_sig_is_match(sig, arg))
                raise_misfit(VM, sig, arg, name);
        });
    }

    lk_vm_raise_cstr(VM, "No case of %s takes these arguments", name);
}

// Says that a function gave something else than what's after its ->. The caller is where it was called
void lk_func_raise_result(lk_obj_t *check, lk_scope_t *caller, lk_obj_t *result) {
    lk_vm_t *vm = LK_VM(check);
    lk_instr_t *at = caller != NULL ? caller->current : NULL;

    if (at != NULL && at->type == LK_INSTRTYPE_APPLY)
        at = at->prev;

    bool has_name = at != NULL && (at->type == LK_INSTRTYPE_APPLYMSG || at->type == LK_INSTRTYPE_SCOPEMSG ||
                                   at->type == LK_INSTRTYPE_SELFMSG);
    lk_str_t *name = has_name ? LK_STRING(at->v) : lk_str_new_from_cstr(vm, "The function");

    lk_vm_raise_cstr(vm, "%s", lk_check_explain_result(vm, name, check, result));
}

// Marks the only case so far of a method
void lk_func_set_basic(lk_obj_t *type, const char *name, enum lk_basic basic, bool is_update) {
    lk_cfunc_t *func = LK_CFUNC(lk_obj_get_value_by_cstr(type, name));

    assert(LK_OBJ_ISCFUNC(LK_OBJ(func)));
    func->basic = basic;
    func->is_update = is_update;
}

static lk_obj_t *find_check(lk_obj_t *self, lk_instr_t *instr, lk_str_t *name) {
    struct lk_slot *slot = lk_obj_get_slot_from_any(self, instr->v);

    if (slot != NULL)
        return lk_obj_get_value_from_slot(self, slot);

    if (name == NULL)
        lk_vm_raise_cstr(VM, "Cannot find %s, which the function should give", instr->v);

    lk_vm_raise_cstr(VM, "Cannot find %s to check argument %s", instr->v, name);
}

// Something like Date?
static bool is_maybe_name(lk_instr_t *type) {
    lk_instr_t *next = type->next;

    return type->type == LK_INSTRTYPE_SCOPEMSG && next != NULL && next->next == NULL &&
           next->type == LK_INSTRTYPE_APPLYMSG && vec_str_cmp_cstr(VEC(next->v), "_maybe") == 0;
}

// Reads what follows ':' in a signature, either the name of a type or a plain value. The same goes for what follows
// '->', where the name is NULL
static lk_obj_t *get_check(lk_obj_t *self, lk_instr_t *instr, lk_str_t *name) {
    lk_instr_t *next = instr->next;

    if (next == NULL) {
        if (instr->type == LK_INSTRTYPE_NUMBER || instr->type == LK_INSTRTYPE_CHAR ||
            instr->type == LK_INSTRTYPE_STRING)
            return instr->v;

        if (instr->type == LK_INSTRTYPE_SCOPEMSG && !CHKOPT(instr->opts, LK_INSTROISGET))
            return find_check(self, instr, name);

        // Date? also takes Nil
    } else if (is_maybe_name(instr)) {
        lk_obj_t *check = find_check(self, instr, name), *limit = lk_obj_alloc(VM->t_limit);

        LK_LIMIT(limit)->base = lk_obj_add_ref(limit, check);
        return limit;

    } else if (lk_instr_is_call(instr)) {
        return vec_ptr_shift(VEC(VM->type_calls));

        // -1 is read as 1 followed by -
    } else if (instr->type == LK_INSTRTYPE_NUMBER && next->next == NULL && next->type == LK_INSTRTYPE_APPLYMSG &&
               vec_str_cmp_cstr(VEC(next->v), "-") == 0) {
        num_t num;

        num_multiply(LK_NUMBER(instr->v)->data, num_from_int(-1), &num);
        return LK_OBJ(lk_num_new(VM, num));
    }

    if (name == NULL)
        lk_vm_raise_cstr(
            VM, "What a function gives can only be a type, such as Integer or list_of(Integer), or a plain value");

    lk_vm_raise_cstr(
        VM, "Argument %s can only be checked with a type, such as Integer or list_of(Integer), or a plain value", name);
}

static lk_sig_t *read_sigs(lk_obj_t *self, lk_instr_t *argdef, vec_t *sigs);

// Reads one argument, and returns where it ends
static lk_instr_t *read_sig(lk_obj_t *self, lk_instr_t *argdef, lk_sig_t **sig) {
    // [name, sum] takes a list with two items
    if (argdef->type == LK_INSTRTYPE_LIST) {
        lk_list_t *parts = lk_list_new(VM);

        *sig = lk_sig_new(VM, NULL, VM->t_list);
        (*sig)->parts = parts;
        (*sig)->rest = read_sigs(self, LK_INSTR(argdef->v), VEC(parts));
        return argdef;
    }

    bool isself = argdef->type == LK_INSTRTYPE_SELFMSG;

    if (!isself && (argdef->type != LK_INSTRTYPE_SCOPEMSG || CHKOPT(argdef->opts, LK_INSTROISGET)))
        lk_vm_raise_cstr(VM, "An argument needs a name");

    lk_str_t *name = LK_STRING(argdef->v);
    lk_obj_t *type = VM->t_obj;

    if (vec_str_cmp_cstr(VEC(name), ":") == 0) {
        argdef = argdef->next;

        if (argdef == NULL || argdef->type != LK_INSTRTYPE_APPLY)
            lk_vm_raise_cstr(VM, "An argument needs a type or a value after :");

        lk_instr_t *typeinstr = LK_INSTR(argdef->v);

        name = LK_STRING(typeinstr->v);
        type = get_check(self, typeinstr->next, name);
    }

    *sig = lk_sig_new(VM, name, lk_check_for_name(VM->currscope, name, type));
    (*sig)->isself = isself;
    return argdef;
}

// Adds all of them to the list, except for one like others..., which it returns
static lk_sig_t *read_sigs(lk_obj_t *self, lk_instr_t *argdef, vec_t *sigs) {
    lk_sig_t *rest = NULL;

    lk_vm_check_stack(VM);

    for (; argdef != NULL; argdef = argdef->next) {
        lk_sig_t *sig;

        argdef = read_sig(self, argdef, &sig);

        if (rest != NULL) {
            lk_str_t *title = lk_str_new(VM);

            add_sig(VEC(title), sig);
            lk_vm_raise_cstr(VM, "Cannot have the argument %s after one that takes the rest", title);
        }

        lk_str_t *name = sig->name;

        if (name != NULL && VEC_COUNT(VEC(name)) > 3 && vec_str_get(VEC(name), -1) == '.' &&
            vec_str_get(VEC(name), -2) == '.' && vec_str_get(VEC(name), -3) == '.') {
            sig->name = name = LK_STRING(lk_obj_clone(LK_OBJ(name)));
            vec_limit(VEC(name), -3);
            lk_check_for_name(VM->currscope, name, VM->t_list);
            rest = sig;

        } else {
            vec_ptr_push(sigs, sig);
        }
    }

    return rest;
}

// Whether another argument in here has the same name
static bool has_name(lk_sig_t *self, lk_sig_t *sig) {
    if (self == NULL || self == sig)
        return false;

    if (self->parts != NULL) {
        VEC_EACH_PTR(VEC(self->parts), i, part, if (has_name(part, sig)) return true);
        return has_name(self->rest, sig);
    }

    return self->isself == sig->isself && VEC_EQ(VEC(self->name), VEC(sig->name));
}

// Only the last one would get its value. That's fine for _, which says that nobody needs it
static void check_unique(lk_lfunc_t *self, lk_sig_t *sig) {
    if (sig == NULL)
        return;

    if (sig->parts != NULL) {
        VEC_EACH_PTR(VEC(sig->parts), i, part, check_unique(self, part));
        check_unique(self, sig->rest);
        return;
    }

    if (vec_str_cmp_cstr(VEC(sig->name), "_") == 0)
        return;

    bool is_there = has_name(self->cf.rest, sig);

    VEC_EACH_PTR(self->cf.sigs, i, other, is_there = is_there || has_name(other, sig));

    if (is_there)
        lk_vm_raise_cstr(VM, "Cannot have two arguments named %s", sig->name);
}

// Whether the arguments are the same wherever the code runs, which they aren't with the name of a type
static bool has_type_names(lk_instr_t *argdef) {
    for (; argdef != NULL; argdef = argdef->next) {
        if (argdef->type != LK_INSTRTYPE_SCOPEMSG && argdef->type != LK_INSTRTYPE_SELFMSG)
            return true;

        if (vec_str_cmp_cstr(VEC(argdef->v), ":") == 0)
            return true;
    }

    return false;
}

// Adds what a type such as list_of(Integer) gives to the list
static void run_type_call(lk_scope_t *scope, lk_instr_t *type, lk_list_t **calls) {
    if (type == NULL || !lk_instr_is_call(type) || is_maybe_name(type))
        return;

    // The stack keeps the list, and with it the types, while others run
    if (*calls == NULL)
        lk_scope_stack_push(scope, LK_OBJ(*calls = lk_list_new(LK_VM(scope))));

    lk_obj_t *check = lk_check_run(scope->scope, type);

    vec_ptr_push(VEC(*calls), lk_obj_add_ref(LK_OBJ(*calls), check));
}

// Same for all arguments, in the order in which read_sigs gets to them
static void run_type_calls(lk_scope_t *scope, lk_instr_t *argdef, lk_list_t **calls) {
    lk_vm_check_stack(LK_VM(scope));

    for (; argdef != NULL; argdef = argdef->next) {
        if (argdef->type == LK_INSTRTYPE_LIST)
            run_type_calls(scope, LK_INSTR(argdef->v), calls);

        else if (argdef->type == LK_INSTRTYPE_APPLY && argdef->v != NULL)
            run_type_call(scope, LK_INSTR(argdef->v)->next, calls);
    }
}

// Gets a function for the code, which all start as copies of the one in the instruction
lk_lfunc_t *lk_lfunc_new_from_code(lk_lfunc_t *code) {
    if (CHKOPT(code->cf.opts, LK_FUNCOREADY))
        return LK_LFUNC(lk_obj_clone(LK_OBJ(code)));

    lk_vm_t *vm = LK_VM(code);
    lk_scope_t *scope = vm->currscope;
    lk_list_t *calls = NULL;

    // Before there's a function that someone would have to keep
    if (code->cf.sigdef != NULL)
        run_type_calls(scope, code->cf.sigdef, &calls);

    if (code->cf.resultdef != NULL)
        run_type_call(scope, code->cf.resultdef, &calls);

    vm->type_calls = calls;

    lk_lfunc_t *self = LK_LFUNC(lk_obj_clone(LK_OBJ(code)));

    lk_lfunc_update_sig(self);

    if (calls != NULL)
        lk_scope_stack_pop(scope);

    if (self->cf.resultdef != NULL || has_type_names(self->cf.sigdef))
        return self;

    if (self->cf.sigs != NULL)
        code->cf.sigs = vec_clone(self->cf.sigs);

    code->cf.rest = self->cf.rest;
    code->cf.minargc = self->cf.minargc;
    code->cf.maxargc = self->cf.maxargc;
    SETOPT(code->cf.opts, LK_FUNCOREADY);
    lk_lfunc_read_relay(code);
    return self;
}

void lk_lfunc_update_sig(lk_lfunc_t *self) {
    lk_instr_t *argdef = self->cf.sigdef;

    if (argdef != NULL && argdef->type == LK_INSTRTYPE_STRING) {
        self->cf.doc = LK_STRING(argdef->v);
        argdef = argdef->next;
    }

    if (argdef != NULL) {
        if (self->cf.sigs == NULL)
            self->cf.sigs = vec_ptr_alloc();

        self->cf.rest = read_sigs(LK_OBJ(VM->currscope), argdef, self->cf.sigs);
        VEC_EACH_PTR(self->cf.sigs, i, sig, check_unique(self, sig));
    }

    if (self->cf.resultdef != NULL)
        self->cf.result = get_check(LK_OBJ(VM->currscope), self->cf.resultdef, NULL);

    self->cf.minargc = self->cf.sigs != NULL ? VEC_COUNT(self->cf.sigs) : 0;
    self->cf.maxargc = self->cf.rest != NULL ? INT_MAX : self->cf.minargc;
}
