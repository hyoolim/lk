#include "lib.h"
#include <math.h>

// ext map - types
static void alloc_num(lk_obj_t *self, lk_obj_t *parent) {
    LK_NUMBER(self)->data = LK_NUMBER(parent)->data;
}

void lk_num_type_init(lk_vm_t *vm) {
    vm->t_num = lk_obj_alloc_type(vm->t_obj, sizeof(lk_num_t));
    LK_NUMBER(vm->t_num)->data = num_from_int(0);
    lk_obj_set_alloc_func(vm->t_num, alloc_num);
    vm->t_int = lk_obj_alloc_type(vm->t_num, sizeof(lk_num_t));
    vm->t_float = lk_obj_alloc_type(vm->t_num, sizeof(lk_num_t));
    LK_NUMBER(vm->t_float)->data = num_from_double(0.0);
}

// new
lk_num_t *lk_num_new(lk_vm_t *vm, num_t num) {
    lk_num_t *self = LK_NUMBER(lk_obj_alloc(num.type == NUM_TYPE_INT ? vm->t_int : vm->t_float));
    self->data = num;
    return self;
}

lk_num_t *lk_num_new_from_int(lk_vm_t *vm, int64_t i) {
    return lk_num_new(vm, num_from_int(i));
}

lk_num_t *lk_num_new_from_double(lk_vm_t *vm, double d) {
    return lk_num_new(vm, num_from_double(d));
}

// NULL if it's not a number
lk_num_t *lk_num_new_from_str(lk_str_t *str) {
    lk_vm_t *vm = LK_VM(str);
    num_t num;

    switch (num_new(VEC(str), &num)) {
    case NUM_TYPE_INVALID:
        return NULL;
    case NUM_TYPE_TOO_BIG:
        lk_vm_raise_cstr(vm, "%s is too big for a number", str);
    default:
        return lk_num_new(vm, num);
    }
}

// info
static lk_str_t *to_str(lk_num_t *self) {
    char cstr[NUM_CSTR_SIZE];

    num_to_cstr(self->data, cstr);
    return lk_str_new_from_cstr(LK_VM(self), cstr);
}

// For positions, sizes and counts
int lk_num_to_index(lk_num_t *self) {
    if (self->data.type != NUM_TYPE_INT)
        lk_vm_raise_cstr(
            LK_VM(self), "Expected an Integer but got %s, use // to divide into whole numbers", to_str(self));

    if (self->data.i < INT_MIN || self->data.i > INT_MAX)
        lk_vm_raise_cstr(LK_VM(self), "%s is too big for a position or a count", to_str(self));

    return (int)self->data.i;
}

// ext map - funcs
#define NUM(v) (LK_NUMBER(v)->data)

static num_t calc(bool (*math)(num_t, num_t, num_t *), lk_obj_t *self, lk_obj_t *other) {
    num_t res;

    if (!math(NUM(self), NUM(other), &res))
        lk_vm_raise_cstr(VM, "Result is too big for an Integer");

    return res;
}

static num_t calc_divide(bool (*math)(num_t, num_t, num_t *), lk_obj_t *self, lk_obj_t *other) {
    if (num_to_double(NUM(other)) == 0)
        lk_vm_raise_cstr(VM, "Cannot divide by zero");

    return calc(math, self, other);
}

// Numbers can be shared by many slots, so make a new one instead of changing it for all of them
static lk_obj_t *replace_num(lk_obj_t *self, lk_scope_t *local, num_t num) {
    lk_obj_t *type = self->o.view->type, *new;

    if (type == VM->t_int || type == VM->t_float)
        new = LK_OBJ(lk_num_new(VM, num));

    else {
        // Something like Meters := Number.new stays what it is
        new = lk_obj_clone(self);
        NUM(new) = num;
    }

    lk_scope_replace_last_read(local->caller, self, new);
    return new;
}

#define DEFINE_MATH(name, calc, math) \
    static void name##_num_num(lk_obj_t *self, lk_scope_t *local) { \
        RETURN(lk_num_new(VM, calc(math, self, ARG(0)))); \
    } \
\
    static void name##B_num_num(lk_obj_t *self, lk_scope_t *local) { \
        RETURN(replace_num(self, local, calc(math, self, ARG(0)))); \
    }

DEFINE_MATH(add, calc, num_add)
DEFINE_MATH(subtract, calc, num_subtract)
DEFINE_MATH(multiply, calc, num_multiply)
DEFINE_MATH(divide, calc_divide, num_divide)
DEFINE_MATH(floorDivide, calc_divide, num_floor_divide)
DEFINE_MATH(mod, calc_divide, num_mod)

static void negate_num(lk_obj_t *self, lk_scope_t *local) {
    num_t num = NUM(self);

    if (num.type == NUM_TYPE_DOUBLE)
        num.d = -num.d;

    else if (!num_subtract(num_from_int(0), num, &num))
        lk_vm_raise_cstr(VM, "Result is too big for an Integer");

    RETURN(lk_num_new(VM, num));
}

static void abs_num(lk_obj_t *self, lk_scope_t *local) {
    num_t num = NUM(self);

    if (num.type == NUM_TYPE_DOUBLE)
        RETURN(lk_num_new_from_double(VM, fabs(num.d)));

    if (num.i < 0)
        negate_num(self, local);
    else
        RETURN(lk_num_new(VM, num));
}

static num_t to_int(double (*to_whole)(double), lk_obj_t *self) {
    num_t num = NUM(self);

    if (num.type == NUM_TYPE_DOUBLE && !num_to_int(to_whole(num.d), &num))
        lk_vm_raise_cstr(VM, "%s is too big for an Integer", to_str(LK_NUMBER(self)));

    return num;
}

static void ceil_num(lk_obj_t *self, lk_scope_t *local) {
    RETURN(lk_num_new(VM, to_int(ceil, self)));
}

static void floor_num(lk_obj_t *self, lk_scope_t *local) {
    RETURN(lk_num_new(VM, to_int(floor, self)));
}

static void round_num(lk_obj_t *self, lk_scope_t *local) {
    RETURN(lk_num_new(VM, to_int(round, self)));
}

// Nil if either is not a number
static void cmp_num_num(lk_obj_t *self, lk_scope_t *local) {
    int cmp = num_cmp(NUM(self), NUM(ARG(0)));
    RETURN(cmp != NUM_UNORDERED ? LK_OBJ(lk_num_new_from_int(VM, cmp)) : NIL);
}

static void eq_num_num(lk_obj_t *self, lk_scope_t *local) {
    RETURN(num_cmp(NUM(self), NUM(ARG(0))) == 0 ? TRUE : FALSE);
}

static void gt_num_num(lk_obj_t *self, lk_scope_t *local) {
    RETURN(num_cmp(NUM(self), NUM(ARG(0))) == 1 ? TRUE : FALSE);
}

static void lt_num_num(lk_obj_t *self, lk_scope_t *local) {
    RETURN(num_cmp(NUM(self), NUM(ARG(0))) == -1 ? TRUE : FALSE);
}

static void finiteQuestion_num(lk_obj_t *self, lk_scope_t *local) {
    RETURN(isfinite(CNUMBER(self)) ? TRUE : FALSE);
}

static void infQuestion_num(lk_obj_t *self, lk_scope_t *local) {
    RETURN(isinf(CNUMBER(self)) ? TRUE : FALSE);
}

static void integerQuestion_num(lk_obj_t *self, lk_scope_t *local) {
    double i;
    RETURN(modf(CNUMBER(self), &i) == 0.0 ? TRUE : FALSE);
}

static void to_str_num(lk_obj_t *self, lk_scope_t *local) {
    RETURN(to_str(LK_NUMBER(self)));
}

static void to_str_num_num_num(lk_obj_t *self, lk_scope_t *local) {
    int i = CSIZE(ARG(0)), f = CSIZE(ARG(1));
    char cstr[200];
    snprintf(cstr, 200, "%*.*f", i, f, CNUMBER(self));
    RETURN(lk_str_new_from_cstr(VM, cstr));
}

void lk_num_lib_init(lk_vm_t *vm) {
    lk_obj_t *num = vm->t_num;
    lk_global_set("Number", num);
    lk_global_set("Integer", vm->t_int);
    lk_global_set("Float", vm->t_float);
    lk_obj_set_slot_by_cstr(vm->t_float, "infinity", NULL, LK_OBJ(lk_num_new_from_double(vm, INFINITY)));
    lk_obj_set_cfunc_lk(num, "abs", abs_num, NULL);
    lk_obj_set_cfunc_lk(num, "+", add_num_num, num, NULL);
    lk_obj_set_cfunc_lk(num, "+=", addB_num_num, num, NULL);
    lk_obj_set_cfunc_lk(num, "ceil", ceil_num, NULL);
    lk_obj_set_cfunc_lk(num, "<=>", cmp_num_num, num, NULL);
    lk_obj_set_cfunc_lk(num, "/", divide_num_num, num, NULL);
    lk_obj_set_cfunc_lk(num, "/=", divideB_num_num, num, NULL);
    lk_obj_set_cfunc_lk(num, "==", eq_num_num, num, NULL);
    lk_obj_set_cfunc_lk(num, "finite?", finiteQuestion_num, NULL);
    lk_obj_set_cfunc_lk(num, "floor", floor_num, NULL);
    lk_obj_set_cfunc_lk(num, "//", floorDivide_num_num, num, NULL);
    lk_obj_set_cfunc_lk(num, "//=", floorDivideB_num_num, num, NULL);
    lk_obj_set_cfunc_lk(num, ">", gt_num_num, num, NULL);
    lk_obj_set_cfunc_lk(num, "inf?", infQuestion_num, NULL);
    lk_obj_set_cfunc_lk(num, "integer?", integerQuestion_num, NULL);
    lk_obj_set_cfunc_lk(num, "<", lt_num_num, num, NULL);
    lk_obj_set_cfunc_lk(num, "%", mod_num_num, num, NULL);
    lk_obj_set_cfunc_lk(num, "%=", modB_num_num, num, NULL);
    lk_obj_set_cfunc_lk(num, "*", multiply_num_num, num, NULL);
    lk_obj_set_cfunc_lk(num, "*=", multiplyB_num_num, num, NULL);
    lk_obj_set_cfunc_lk(num, "negate", negate_num, NULL);
    lk_obj_set_cfunc_lk(num, "round", round_num, NULL);
    lk_obj_set_cfunc_lk(num, "-", subtract_num_num, num, NULL);
    lk_obj_set_cfunc_lk(num, "-=", subtractB_num_num, num, NULL);
    lk_obj_set_cfunc_lk(num, "toString", to_str_num, NULL);
    lk_obj_set_cfunc_lk(num, "toString", to_str_num_num_num, num, num, NULL);
}
