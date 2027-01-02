// Steps for one sign between two whole numbers, see shorten. Part of exec, which includes this between its other steps.
//
// Each of them does what the first step, those for the other side and the one for the sign would do. If what the signs
// do may have changed, it goes back to being those. If the numbers aren't whole ones this time, those do it just once.

// Reads both sides into v and w, or goes on without them
#define READ_REG_INT (v = regs[o->a], w = o[1].k, MADI_IS_INT(v))
#define READ_REG_REG (v = regs[o->a], w = regs[o[1].a], MADI_IS_INT(v) && MADI_IS_INT(w))
#define READ_NAME(o) ((slot = find_near((o), (o)->look, f->cur)) != NULL && MADI_IS_INT(slot->value.obj))
#define READ_NAME_INT (w = o[1].k, READ_NAME(o) && (v = (val_t)slot->value.obj, true))
#define READ_NAME_NAME \
    (READ_NAME(o) && (v = (val_t)slot->value.obj, READ_NAME(&o[1])) && (w = (val_t)slot->value.obj, true))
#define READ_TOP_INT (v = sp[-1], w = o->k, MADI_IS_INT(v))
#define READ_TOP_REG (v = sp[-1], w = regs[o->a], MADI_IS_INT(v) && MADI_IS_INT(w))
#define READ_TOP_NAME (v = sp[-1], MADI_IS_INT(v) && READ_NAME(o) && (w = (val_t)slot->value.obj, true))
#define READ_TOP_TOP (v = sp[-2], w = sp[-1], MADI_IS_INT(v) && MADI_IS_INT(w))

// at is how many steps after the first one the sign is, and taken how many of the numbers are on the stack
#define SIGN(sides, sign, kind, at, taken) \
    case OP_SIGN(sides, sign): { \
        val_t w; \
        if (o->sign_version != vm->lookup_version) \
            goto lengthen; \
        if (!(READ_##sides) || !do_ints_at_once(vm, kind, v, w, &v)) \
            goto plain; \
        sp += 1 - (taken); \
        sp[-1] = v; \
        o += (at) + 1; \
        continue; \
    }

#define TEST(sides, sign, compare, at, taken) \
    case OP_TEST(sides, sign): { \
        val_t w; \
        if (o->sign_version != vm->lookup_version) \
            goto lengthen; \
        if (!(READ_##sides)) \
            goto plain; \
        sp -= (taken); \
        is_true = (intptr_t)v compare(intptr_t) w; \
        o += (at) + 1; \
        goto jump; \
    }

#define SIGNS(sides, at, taken) \
    SIGN(sides, DO_ADD, MADI_BASIC_ADD, at, taken) \
    SIGN(sides, DO_SUBTRACT, MADI_BASIC_SUBTRACT, at, taken) \
    SIGN(sides, DO_MULTIPLY, MADI_BASIC_MULTIPLY, at, taken) \
    SIGN(sides, DO_MOD, MADI_BASIC_MOD, at, taken) \
    SIGN(sides, DO_LT, MADI_BASIC_LT, at, taken) \
    SIGN(sides, DO_GT, MADI_BASIC_GT, at, taken) \
    SIGN(sides, DO_EQ, MADI_BASIC_EQ, at, taken) \
    SIGN(sides, DO_GE, MADI_BASIC_LT | KIND_NOT, at, taken) \
    SIGN(sides, DO_LE, MADI_BASIC_GT | KIND_NOT, at, taken) \
    SIGN(sides, DO_NE, MADI_BASIC_EQ | KIND_NOT, at, taken) \
    TEST(sides, DO_LT, <, at, taken) \
    TEST(sides, DO_GT, >, at, taken) \
    TEST(sides, DO_EQ, ==, at, taken) \
    TEST(sides, DO_GE, >=, at, taken) \
    TEST(sides, DO_LE, <=, at, taken) \
    TEST(sides, DO_NE, !=, at, taken)

SIGNS(REG_INT, 2, 0)
SIGNS(REG_REG, 2, 0)
SIGNS(NAME_INT, 2, 0)
SIGNS(NAME_NAME, 2, 0)
SIGNS(TOP_INT, 1, 1)
SIGNS(TOP_REG, 1, 1)
SIGNS(TOP_NAME, 1, 1)
SIGNS(TOP_TOP, 0, 2)
