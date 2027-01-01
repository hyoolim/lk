#include "lib.h"
#include <math.h>

// ext map - types
static void alloc_num(madi_obj_t *self, madi_obj_t *parent) {
    MADI_NUM(self)->data = MADI_NUM(parent)->data;
}

void madi_num_type_init(madi_vm_t *vm) {
    vm->t_num = madi_obj_alloc_type(vm->t_obj, sizeof(madi_num_t));
    MADI_NUM(vm->t_num)->data = num_from_int(0);
    madi_obj_set_alloc_func(vm->t_num, alloc_num);
    vm->t_int = madi_obj_alloc_type(vm->t_num, sizeof(madi_num_t));
    vm->t_float = madi_obj_alloc_type(vm->t_num, sizeof(madi_num_t));
    MADI_NUM(vm->t_float)->data = num_from_double(0.0);
}

// new
madi_num_t *madi_num_new(madi_vm_t *vm, num_t num) {
    // Same as madi_obj_alloc, but these are made all the time
    madi_num_t *self = mem_alloc(sizeof(madi_num_t));

    self->o.vm = vm;
    self->o.view = (num.type == NUM_TYPE_INT ? vm->t_int : vm->t_float)->o.view;
    self->data = num;
    madi_gc_add(vm->gc, MADI_OBJ(self));
    return self;
}

madi_num_t *madi_num_new_from_int(madi_vm_t *vm, int64_t i) {
    madi_num_t *self = mem_alloc(sizeof(madi_num_t));

    self->o.vm = vm;
    self->o.view = vm->t_int->o.view;
    self->data.type = NUM_TYPE_INT;
    self->data.i = i;
    madi_gc_add(vm->gc, MADI_OBJ(self));
    return self;
}

// For a slot or an item that has only the number or character
madi_obj_t *madi_obj_new_from_direct(madi_obj_t *owner, madi_obj_t *v) {
    madi_vm_t *vm = MADI_VM_OF(owner);
    madi_obj_t *result = MADI_IS_INT(v) ? MADI_OBJ(madi_num_new_from_int(vm, MADI_TO_INT(v)))
                                        : MADI_OBJ(madi_char_new(vm, MADI_TO_CHAR(v)));

    result->o.mark.isref = true;
    return result;
}

madi_num_t *madi_num_new_from_double(madi_vm_t *vm, double d) {
    return madi_num_new(vm, num_from_double(d));
}

// NULL if it's not a number
madi_num_t *madi_num_new_from_str(madi_str_t *str) {
    madi_vm_t *vm = MADI_VM_OF(str);
    num_t num;

    switch (num_new(MADI_SEQ_DATA(str), &num)) {
    case NUM_TYPE_INVALID:
        return NULL;
    case NUM_TYPE_TOO_BIG:
        madi_vm_raise_cstr(vm, "%s is too big for a number", str);
    default:
        return madi_num_new(vm, num);
    }
}

// info
madi_str_t *madi_num_to_str(madi_num_t *self) {
    return madi_str_new_from_num(MADI_VM_OF(self), self->data);
}

// For positions, sizes and counts
int madi_num_to_index(madi_num_t *self) {
    if (self->data.type != NUM_TYPE_INT)
        madi_vm_raise_cstr(MADI_VM_OF(self),
                           "Expected an Integer but got %s, use // to divide into whole numbers",
                           madi_num_to_str(self));

    if (self->data.i < INT_MIN || self->data.i > INT_MAX)
        madi_vm_raise_cstr(MADI_VM_OF(self), "%s is too big for a position or a count", madi_num_to_str(self));

    return (int)self->data.i;
}

// ext map - funcs
#define NUM(v) (MADI_NUM(v)->data)

static num_t calc(bool (*math)(num_t, num_t, num_t *), madi_obj_t *self, madi_obj_t *other) {
    num_t res;

    if (!math(NUM(self), NUM(other), &res))
        madi_vm_raise_cstr(MADI_VM, "Result is too big for an Integer");

    return res;
}

static num_t calc_divide(bool (*math)(num_t, num_t, num_t *), madi_obj_t *self, madi_obj_t *other) {
    if (num_to_double(NUM(other)) == 0)
        madi_vm_raise_cstr(MADI_VM, "Cannot divide by zero");

    return calc(math, self, other);
}

// Numbers can be shared by many slots, so make a new one instead of changing it for all of them
static madi_obj_t *replace_num(madi_obj_t *self, madi_scope_t *local, num_t num) {
    madi_obj_t *type = self->o.view->type, *new;

    if (type == MADI_VM->t_int || type == MADI_VM->t_float)
        new = MADI_OBJ(madi_num_new(MADI_VM, num));

    // Number itself has no value, and a copy of it has no place for one
    else if (self == MADI_VM->t_num)
        madi_vm_raise_cstr(MADI_VM, "Cannot assign to readonly slot Number");

    else {
        // Something like Meters := Number.new stays what it is
        new = madi_obj_clone(self);
        NUM(new) = num;
    }

    if (!madi_scope_replace_last_read(local->caller, new))
        madi_vm_raise_cstr(MADI_VM, "Cannot change a value that isn't in a variable, a field, a list or a map");

    return new;
}

#define DEFINE_MATH(name, calc, math) \
    static void name##_num_num(madi_obj_t *self, madi_scope_t *local) { \
        MADI_RETURN(madi_num_new(MADI_VM, calc(math, self, MADI_ARG(0)))); \
    } \
\
    static void name##B_num_num(madi_obj_t *self, madi_scope_t *local) { \
        MADI_RETURN(replace_num(self, local, calc(math, self, MADI_ARG(0)))); \
    }

DEFINE_MATH(add, calc, num_add)
DEFINE_MATH(subtract, calc, num_subtract)
DEFINE_MATH(multiply, calc, num_multiply)
DEFINE_MATH(divide, calc_divide, num_divide)
DEFINE_MATH(floorDivide, calc_divide, num_floor_divide)
DEFINE_MATH(mod, calc_divide, num_mod)

// Not a number for something like the square root of -1, and infinite for the logarithm of 0
static madi_num_t *check_result(madi_obj_t *self, const char *name, double res) {
    if (isnan(res) || (isinf(res) && isfinite(MADI_NUM_TO_DOUBLE(self))))
        madi_vm_raise_cstr(
            MADI_VM, "There is no %s of %s", madi_str_new_from_cstr(MADI_VM, name), madi_num_to_str(MADI_NUM(self)));

    return madi_num_new_from_double(MADI_VM, res);
}

#define DEFINE_FUNC(name, func, text) \
    static void name##_num(madi_obj_t *self, madi_scope_t *local) { \
        MADI_RETURN(check_result(self, text, func(MADI_NUM_TO_DOUBLE(self)))); \
    }

DEFINE_FUNC(sqrt, sqrt, "square root")
DEFINE_FUNC(exp, exp, "exponential")
DEFINE_FUNC(log, log, "logarithm")
DEFINE_FUNC(sin, sin, "sine")
DEFINE_FUNC(cos, cos, "cosine")
DEFINE_FUNC(tan, tan, "tangent")
DEFINE_FUNC(asin, asin, "arcsine")
DEFINE_FUNC(acos, acos, "arccosine")
DEFINE_FUNC(atan, atan, "arctangent")

static void atan2_num_num(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(madi_num_new_from_double(MADI_VM, atan2(MADI_NUM_TO_DOUBLE(self), MADI_NUM_TO_DOUBLE(MADI_ARG(0)))));
}

// Exact for whole numbers, unless the exponent is negative
static void power_num_num(madi_obj_t *self, madi_scope_t *local) {
    num_t base = NUM(self), exponent = NUM(MADI_ARG(0)), res = num_from_int(1);

    if (num_to_double(base) == 0 && num_to_double(exponent) < 0)
        madi_vm_raise_cstr(MADI_VM, "Cannot divide by zero");

    if (base.type != NUM_TYPE_INT || exponent.type != NUM_TYPE_INT || exponent.i < 0) {
        double power = pow(num_to_double(base), num_to_double(exponent));

        if (isnan(power))
            madi_vm_raise_cstr(MADI_VM,
                               "There is no %s ** %s",
                               madi_num_to_str(MADI_NUM(self)),
                               madi_num_to_str(MADI_NUM(MADI_ARG(0))));

        MADI_RETURN(madi_num_new_from_double(MADI_VM, power));
    }

    for (int64_t left = exponent.i; left > 0; left /= 2) {
        if ((left % 2 == 1 && !num_multiply(res, base, &res)) || (left > 1 && !num_multiply(base, base, &base)))
            madi_vm_raise_cstr(MADI_VM, "Result is too big for an Integer");
    }

    MADI_RETURN(madi_num_new(MADI_VM, res));
}

// Whole numbers are as if they had 64 bits, with those below 0 in two's complement
static int64_t get_bits(madi_obj_t *self) {
    if (NUM(self).type != NUM_TYPE_INT)
        madi_vm_raise_cstr(MADI_VM, "Only an Integer has bits, not %s", madi_num_to_str(MADI_NUM(self)));

    return NUM(self).i;
}

static void bit_and_num_num(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(madi_num_new(MADI_VM, num_from_int(get_bits(self) & get_bits(MADI_ARG(0)))));
}

static void bit_or_num_num(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(madi_num_new(MADI_VM, num_from_int(get_bits(self) | get_bits(MADI_ARG(0)))));
}

static void bit_xor_num_num(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(madi_num_new(MADI_VM, num_from_int(get_bits(self) ^ get_bits(MADI_ARG(0)))));
}

static void to_base_num_num(madi_obj_t *self, madi_scope_t *local) {
    int64_t num = get_bits(self), base = get_bits(MADI_ARG(0));

    if (base < 2 || base > 36)
        madi_vm_raise_cstr(MADI_VM, "A base has to be from 2 to 36");

    char cstr[66], *at = cstr + sizeof(cstr) - 1;
    uint64_t left = num < 0 ? 0 - (uint64_t)num : (uint64_t)num;

    *at = 0;

    do {
        *--at = "0123456789abcdefghijklmnopqrstuvwxyz"[left % (uint64_t)base];
        left /= (uint64_t)base;
    } while (left > 0);

    if (num < 0)
        *--at = '-';

    MADI_RETURN(madi_str_new_from_cstr(MADI_VM, at));
}

static void negate_num(madi_obj_t *self, madi_scope_t *local) {
    num_t num = NUM(self);

    if (num.type == NUM_TYPE_DOUBLE)
        num.d = -num.d;

    else if (!num_subtract(num_from_int(0), num, &num))
        madi_vm_raise_cstr(MADI_VM, "Result is too big for an Integer");

    MADI_RETURN(madi_num_new(MADI_VM, num));
}

static void abs_num(madi_obj_t *self, madi_scope_t *local) {
    num_t num = NUM(self);

    if (num.type == NUM_TYPE_DOUBLE)
        MADI_RETURN(madi_num_new_from_double(MADI_VM, fabs(num.d)));

    if (num.i < 0)
        negate_num(self, local);
    else
        MADI_RETURN(madi_num_new(MADI_VM, num));
}

static num_t to_int(double (*to_whole)(double), madi_obj_t *self) {
    num_t num = NUM(self);

    if (num.type == NUM_TYPE_DOUBLE && !num_to_int(to_whole(num.d), &num))
        madi_vm_raise_cstr(MADI_VM, "%s is too big for an Integer", madi_num_to_str(MADI_NUM(self)));

    return num;
}

static void ceil_num(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(madi_num_new(MADI_VM, to_int(ceil, self)));
}

static void floor_num(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(madi_num_new(MADI_VM, to_int(floor, self)));
}

static void round_num(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(madi_num_new(MADI_VM, to_int(round, self)));
}

// Nil if either is not a number
static void cmp_num_num(madi_obj_t *self, madi_scope_t *local) {
    int cmp = num_cmp(NUM(self), NUM(MADI_ARG(0)));
    MADI_RETURN(cmp != NUM_UNORDERED ? MADI_OBJ(madi_num_new_from_int(MADI_VM, cmp)) : MADI_NIL);
}

static void eq_num_num(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(num_cmp(NUM(self), NUM(MADI_ARG(0))) == 0 ? MADI_TRUE : MADI_FALSE);
}

static void gt_num_num(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(num_cmp(NUM(self), NUM(MADI_ARG(0))) == 1 ? MADI_TRUE : MADI_FALSE);
}

static void lt_num_num(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(num_cmp(NUM(self), NUM(MADI_ARG(0))) == -1 ? MADI_TRUE : MADI_FALSE);
}

static void finiteQuestion_num(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(isfinite(MADI_NUM_TO_DOUBLE(self)) ? MADI_TRUE : MADI_FALSE);
}

static void infQuestion_num(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(isinf(MADI_NUM_TO_DOUBLE(self)) ? MADI_TRUE : MADI_FALSE);
}

static void integerQuestion_num(madi_obj_t *self, madi_scope_t *local) {
    double i;
    MADI_RETURN(modf(MADI_NUM_TO_DOUBLE(self), &i) == 0.0 ? MADI_TRUE : MADI_FALSE);
}

static void to_str_num_num_num(madi_obj_t *self, madi_scope_t *local) {
    enum { MOST = 10000 };
    int width = MADI_NUM_TO_INDEX(MADI_ARG(0)), decimals = MADI_NUM_TO_INDEX(MADI_ARG(1));

    if (decimals < 0)
        madi_vm_raise_cstr(MADI_VM, "Cannot write less than no decimals");

    if (width < -MOST || width > MOST || decimals > MOST)
        madi_vm_raise_cstr(MADI_VM, "Cannot write a number that wide");

    // printf takes the even one of two that are equally near, but round goes away from 0
    double number = MADI_NUM_TO_DOUBLE(self), shift = pow(10, decimals), shifted = number * shift;

    if (fabs(shifted) < 1LL << 53)
        number = round(shifted) / shift;

    // The largest number has 309 digits, and then there's the sign, the dot and the end
    char cstr[2 * MOST + 312];
    int length = snprintf(cstr, sizeof(cstr), "%*.*f", width, decimals, number);
    MADI_RETURN(madi_str_new_from_data(MADI_VM, cstr, length));
}

void madi_num_lib_init(madi_vm_t *vm) {
    madi_obj_t *num = vm->t_num;
    madi_global_set("Number", num);
    madi_global_set("Integer", vm->t_int);
    madi_global_set("Float", vm->t_float);
    madi_obj_set_slot_by_cstr(vm->t_float, "infinity", NULL, MADI_OBJ(madi_num_new_from_double(vm, INFINITY)));
    madi_obj_set_slot_by_cstr(num, "pi", NULL, MADI_OBJ(madi_num_new_from_double(vm, 3.14159265358979323846)));
    madi_obj_set_cfunc_madi(num, "abs", abs_num, NULL);
    madi_obj_set_cfunc_madi(num, "acos", acos_num, NULL);
    madi_obj_set_cfunc_madi(num, "asin", asin_num, NULL);
    madi_obj_set_cfunc_madi(num, "atan", atan_num, NULL);
    madi_obj_set_cfunc_madi(num, "atan2", atan2_num_num, num, NULL);
    madi_obj_set_cfunc_madi(num, "cos", cos_num, NULL);
    madi_obj_set_cfunc_madi(num, "exp", exp_num, NULL);
    madi_obj_set_cfunc_madi(num, "log", log_num, NULL);
    madi_obj_set_cfunc_madi(num, "sin", sin_num, NULL);
    madi_obj_set_cfunc_madi(num, "sqrt", sqrt_num, NULL);
    madi_obj_set_cfunc_madi(num, "tan", tan_num, NULL);
    madi_obj_set_cfunc_madi(num, "**", power_num_num, num, NULL);
    madi_obj_set_cfunc_madi(num, "+", add_num_num, num, NULL);
    madi_obj_set_cfunc_madi(num, "+=", addB_num_num, num, NULL);
    madi_obj_set_cfunc_madi(num, "bit_and", bit_and_num_num, num, NULL);
    madi_obj_set_cfunc_madi(num, "bit_or", bit_or_num_num, num, NULL);
    madi_obj_set_cfunc_madi(num, "bit_xor", bit_xor_num_num, num, NULL);
    madi_obj_set_cfunc_madi(num, "ceil", ceil_num, NULL);
    madi_obj_set_cfunc_madi(num, "<=>", cmp_num_num, num, NULL);
    madi_obj_set_cfunc_madi(num, "/", divide_num_num, num, NULL);
    madi_obj_set_cfunc_madi(num, "/=", divideB_num_num, num, NULL);
    madi_obj_set_cfunc_madi(num, "==", eq_num_num, num, NULL);
    madi_obj_set_cfunc_madi(num, "finite?", finiteQuestion_num, NULL);
    madi_obj_set_cfunc_madi(num, "floor", floor_num, NULL);
    madi_obj_set_cfunc_madi(num, "//", floorDivide_num_num, num, NULL);
    madi_obj_set_cfunc_madi(num, "//=", floorDivideB_num_num, num, NULL);
    madi_obj_set_cfunc_madi(num, ">", gt_num_num, num, NULL);
    madi_obj_set_cfunc_madi(num, "inf?", infQuestion_num, NULL);
    madi_obj_set_cfunc_madi(num, "integer?", integerQuestion_num, NULL);
    madi_obj_set_cfunc_madi(num, "<", lt_num_num, num, NULL);
    madi_obj_set_cfunc_madi(num, "%", mod_num_num, num, NULL);
    madi_obj_set_cfunc_madi(num, "%=", modB_num_num, num, NULL);
    madi_obj_set_cfunc_madi(num, "*", multiply_num_num, num, NULL);
    madi_obj_set_cfunc_madi(num, "*=", multiplyB_num_num, num, NULL);
    madi_obj_set_cfunc_madi(num, "negate", negate_num, NULL);
    madi_obj_set_cfunc_madi(num, "round", round_num, NULL);
    madi_obj_set_cfunc_madi(num, "-", subtract_num_num, num, NULL);
    madi_obj_set_cfunc_madi(num, "-=", subtractB_num_num, num, NULL);
    madi_obj_set_cfunc_madi(num, "to_base", to_base_num_num, num, NULL);
    madi_obj_set_cfunc_creturn(num, "toString", madi_num_to_str, NULL);
    madi_obj_set_cfunc_madi(num, "toString", to_str_num_num_num, num, num, NULL);

    // What the interpreter can do by itself
    madi_func_set_basic(num, "+", MADI_BASIC_ADD, false);
    madi_func_set_basic(num, "+=", MADI_BASIC_ADD, true);
    madi_func_set_basic(num, "-", MADI_BASIC_SUBTRACT, false);
    madi_func_set_basic(num, "-=", MADI_BASIC_SUBTRACT, true);
    madi_func_set_basic(num, "*", MADI_BASIC_MULTIPLY, false);
    madi_func_set_basic(num, "*=", MADI_BASIC_MULTIPLY, true);
    madi_func_set_basic(num, "/", MADI_BASIC_DIVIDE, false);
    madi_func_set_basic(num, "/=", MADI_BASIC_DIVIDE, true);
    madi_func_set_basic(num, "//", MADI_BASIC_FLOOR_DIVIDE, false);
    madi_func_set_basic(num, "//=", MADI_BASIC_FLOOR_DIVIDE, true);
    madi_func_set_basic(num, "%", MADI_BASIC_MOD, false);
    madi_func_set_basic(num, "%=", MADI_BASIC_MOD, true);
    madi_func_set_basic(num, "==", MADI_BASIC_EQ, false);
    madi_func_set_basic(num, "<", MADI_BASIC_LT, false);
    madi_func_set_basic(num, ">", MADI_BASIC_GT, false);
    madi_func_set_basic(num, "<=>", MADI_BASIC_CMP, false);

    // What they give
    madi_obj_set_cfunc_result(num, vm->t_bool, "==", ">", "<", "finite?", "inf?", "integer?", NULL);
    madi_obj_set_cfunc_result(num, vm->t_int, "bit_and", "bit_or", "bit_xor", "ceil", "floor", NULL);
    madi_obj_set_cfunc_result(num,
                              vm->t_num,
                              "abs",
                              "acos",
                              "asin",
                              "atan",
                              "atan2",
                              "cos",
                              "exp",
                              "log",
                              "sin",
                              "sqrt",
                              "tan",
                              "**",
                              "+",
                              "/",
                              "//",
                              "%",
                              "*",
                              "negate",
                              "round",
                              "-",
                              NULL);
    madi_obj_set_cfunc_result(num, vm->t_str, "to_base", "toString", NULL);
}
