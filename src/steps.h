// What compact steps are, and how code is turned into them. Part of vm.c, see exec.h for the whole idea.
//
// make_unit goes through a function or statement once, and writes a step (struct op) for each thing to do. For what it
// doesn't know, it writes a step that leaves. Nothing runs here.

enum op_code {
    OP_LEAVE,     // Lets the loop go on from msg
    OP_SEE,       // Says that a statement runs, for watch.c
    OP_SEND_SLOW, // Same, but once the arguments are there
    OP_POP,
    OP_NEXT, // Same after the block in the loop of each, where it's often the next item's turn. See next_item
    OP_COPY,
    OP_END,
    OP_INT,
    OP_CHAR,
    OP_CLONE,
    OP_FUNC,
    OP_REG,
    OP_NAME,
    OP_FIELD,
    OP_SEND0,
    OP_SPLAT,
    OP_LIST,
    OP_CALL_NAME,
    OP_CALL_SELF,
    OP_CALL,
    OP_BIN,
    OP_PUSH, // Same for push!, which most of the time is the one of lists
    OP_DEF_REG,
    OP_SET_REG,
    OP_SET_NAME,
    OP_UPD_REG,
    OP_UPD_NAME,
    OP_UPD_FIELD,
    OP_LOGIC,
    OP_RIGHT_END,
    OP_RELAY,
    OP_CHOOSE,
    OP_BLOCK_END,
    OP_RETURN,
    OP_REG_INT_BIN, // a register and a number that's in the code
    OP_INT_BIN,     // Same for what's on the stack
    OP_REG_BIN,     // What's on the stack and a register
    OP_NAMES_BIN,   // Same for variables of a scope, see find_near
    OP_NAME_INT_BIN,
    OP_NAME_INT_UPD, // Such as += 1
    OP_NAME_BIN,
    OP_RECORD,      // The type in something like Point { x = 1; y = 2 }
    OP_GIVE,        // Checks one of its values
    OP_MAKE,        // Puts them together
    OP_REG_FIELD,   // A field of what's in a register
    OP_REG_INT_UPD, // Such as += 1
    OP_SET_VAR,     // A register that takes anything
    OP_MAP,         // A call that did something with a map the last time, see remember_map_use
    OP_SIGNS        // The first of those in signs.h
};

// A sign that had whole numbers on both sides gets a step that only does that one, see shorten. It starts where the
// sides do. There's one for each sign and for where the numbers are: in a register, in the code, in a variable of a
// scope, or on the stack
enum sides { REG_INT, REG_REG, NAME_INT, NAME_NAME, TOP_INT, TOP_REG, TOP_NAME, TOP_TOP, SIDES_COUNT };

enum sign { DO_ADD, DO_SUBTRACT, DO_MULTIPLY, DO_MOD, DO_LT, DO_GT, DO_EQ, DO_GE, DO_LE, DO_NE, SIGN_COUNT };

// Those that compare come twice. The second ones also do what if, while or ? would do with the result
enum { SIGNS_PER_SIDES = SIGN_COUNT + SIGN_COUNT - DO_LT };

#define OP_SIGN(sides, sign) (OP_SIGNS + (sides) * SIGNS_PER_SIDES + (sign))
#define OP_TEST(sides, sign) (OP_SIGN(sides, sign) + SIGN_COUNT - DO_LT)

_Static_assert(OP_SIGN(SIDES_COUNT, 0) <= UINT8_MAX, "The code of a step has to fit");

// Where a test goes on for False and True
struct jump {
    int to; // Or 0 if that isn't known
    int first_reg, last_reg;
    bool is_retrying;
    madi_obj_t *func;
};

struct op {
    uint8_t code;
    uint8_t plain;             // The code for when its own step can't do it
    unsigned int sign_version; // When it got a step from signs.h
    uint8_t kind;              // See read_kind
    bool has_doubles;          // If it's the same for decimals
    bool is_open;              // The last argument has any number of them
    bool is_retrying, is_self, is_at, is_size;
    bool is_method;       // Something that only a call can do, for a plain value
    uint8_t order;        // What a sign like == says about two texts, see get_order
    uint8_t map_use;      // What a call did with a map the last time, see can_use_map
    uint8_t decisions[2]; // Same for && and what comes after False and True
    unsigned int order_version;
    bool is_recv;        // Something gets sent to it next
    bool is_argument;    // One without a type, or it can be
    unsigned int bit;    // Of the name
    madi_layout_t *near; // Of the scope, if that's where the variable was the last time
    int near_at;
    madi_view_t *view; // Of the plain value that slot was found for
    unsigned int found_version;
    struct madi_slot *slot;

    // What was found out for the kind of step that it is
    union {
        // What ++= does for these two
        struct {
            madi_obj_t *concat;
            madi_view_t *more;
        };

        // What ? is for False and True
        struct {
            madi_obj_t *slotv;
            madi_lfunc_t *func;
        } choice[2];

        // Which case took arguments of these types the last time
        struct {
            madi_obj_t *slotv;
            madi_func_t *func;
            madi_view_t *types[3];
            unsigned int version;
            int argc; // Different every time with a *
        } picked;
    };

    struct jump jumps[2]; // For if, while and ?
    madi_obj_t *jump_slotv;
    unsigned int jump_version;

    struct madi_maker *maker; // Of a record
    madi_lfunc_t *push;       // What push! was, if push_at_once did it the last time

    int16_t ctx;  // Where msg is
    int16_t args; // For its arguments
    int a, b;
    int target[2], block[2];
    unsigned int version;
    val_t k;
    madi_instr_t *msg;
    madi_instr_t *look, *name; // Copies that remember where something was
};

struct ctx {
    enum { CTX_BODY, CTX_ARGS, CTX_LIST, CTX_RIGHT, CTX_BLOCK, CTX_FIELD } type;
    int parent;
    int height; // How many values were there when it started
    madi_instr_t *msg, *apply;
    madi_instr_t *read; // What += changes, or the = of a field
    bool has_name, has_splat;
    bool has_scope;
    int block; // Which of them
    int first_reg, last_reg;
};

struct reg {
    madi_obj_t *name;
    int ctx;
    int param; // Or -1
    bool is_typed;
};

struct start {
    madi_instr_t *instr;
    int op;
};

struct madi_unit {
    struct op *ops;
    struct ctx *ctxs;
    struct reg *regs;
    struct start *starts;
    int op_count, ctx_count, reg_count, start_count, max;
    int param_count;
    bool has_scope;
    bool has_is_self;
    struct madi_maker *makers; // Of all records, or NULL
    bool is_push;              // Looks like push! of a list, see push_at_once
    bool is_at_default;        // Same for at of a map with a default, see find_at_once
};

struct frame {
    struct madi_unit *unit;
    struct op *pc;
    val_t *base;         // The registers, and then the values in between
    val_t *ret;          // Where the result goes
    madi_scope_t *scope; // The one of the call, or NULL if it has registers instead
    madi_scope_t *cur;   // The innermost one, or the one around the code
    madi_scope_t *near;  // To make others from
    madi_obj_t *self, *recv;
    madi_obj_t *func;
    madi_lfunc_t *code;
    madi_instr_t *msg;
    int argc;
    uint64_t limit, promise, made; // Same as in its scope
    enum madi_origin origin;
    enum madi_reason reason;
};

enum state { STATE_BEFORE, STATE_SENDING, STATE_BLOCKS, STATE_CALLED };

struct madi_exec {
    madi_vm_t *vm;
    struct frame *f, *frames, *frames_end;
    val_t *stack, *sp, *stack_end;
    enum state state;
    madi_obj_t *recv, *func; // Of a function in C that runs
    int argc;
    madi_scope_t *entry;
    madi_scope_t *left; // Set when the loop has to go on
};

enum { EXEC_STACK = 1 << 17, EXEC_FRAMES = 1 << 13 };

enum {
    TURNS = 1024, // How many loops and calls to count at once
    TURN_COST = 1 // In objects, so that it's about as much code as without steps
};

// What stays from one run to the next. Each virtual machine has its own
struct madi_exec_home {
    unsigned int turns; // How many loops and calls there were, see count_turn
    val_t *stack;
    struct frame *frames;
    madi_scope_t *args; // What functions in C get. The one that it returns to gets the result
    madi_num_t *one, *half;
    int needed;     // How often a statement runs before it's worth it
    bool is_before; // If it left before an instruction, which has to run before steps are tried again
    bool is_unsure; // If which case takes the arguments depends on a condition, which could run other code
};

// These are only looked up again if something changed, or if some scope has one of its own
unsigned int madi_vm_name_bit(madi_obj_t *name) {
    static const char *names[] = {"if", "while", "=", ":=", "return", "SELF", NULL};

    if (VEC_COUNT(MADI_SEQ_DATA(name)) > 6 || VEC_COUNT(MADI_SEQ_DATA(name)) == 0)
        return 0;

    // New variables get here, and most names start with something else
    switch (vec_str_get(MADI_SEQ_DATA(name), 0)) {
    case 'i':
    case 'w':
    case '=':
    case ':':
    case 'r':
    case 'S':
        break;
    default:
        return 0;
    }

    for (int i = 0; names[i] != NULL; i++) {
        if (vec_str_cmp_cstr(MADI_SEQ_DATA(name), names[i]) == 0)
            return 1u << i;
    }

    return 0;
}

struct comp {
    madi_vm_t *vm;
    madi_scope_t *scope;
    struct madi_unit *u;
    int h;
    bool is_dead;
};

// Everything but math, which is the same for a copy
static bool is_sent(madi_instr_t *i) {
    madi_instr_t *next = i->next;

    if (next == NULL || MADI_HAS_OPTION(i->opts, MADI_INSTR_IS_END) || next->type != MADI_INSTR_TYPE_APPLY_MSG)
        return false;

    enum madi_name_kind kind = madi_instr_get_name_kind(next);
    uint32_t first = vec_str_get(MADI_SEQ_DATA(next->v), 0);

    return kind == MADI_NAME_KIND_DEFINE || kind == MADI_NAME_KIND_ASSIGN || first == '_' ||
           (first >= 'a' && first <= 'z');
}

static void *resize(void *old, size_t size) {
    void *new = realloc(old, size);

    if (new == NULL)
        ERR("Unable to allocate mem!");

    return new;
}

// Whether that's a text in the code with one letter, which needs no object
static bool get_letter(madi_vm_t *vm, madi_instr_t *i, uint32_t *letter) {
    return i->type == MADI_INSTR_TYPE_STR && i->v->o.view == vm->t_str->o.view && i->v->o.slots == NULL &&
           !vm->has_loose_text && madi_str_get_char(i->v, letter);
}

static int add_op(struct comp *c, enum op_code code, int ctx, madi_instr_t *msg) {
    struct madi_unit *u = c->u;

    if ((u->op_count & (u->op_count - 1)) == 0)
        u->ops = resize(u->ops, sizeof(struct op) * (u->op_count ? u->op_count * 2 : 1));

    u->ops[u->op_count] =
        (struct op){.code = code,
                    .ctx = ctx,
                    .args = -1,
                    .msg = msg,
                    .is_recv = msg != NULL && is_sent(msg),
                    .bit = msg != NULL && msg->type == MADI_INSTR_TYPE_SCOPE_MSG ? madi_vm_name_bit(msg->v) : 0};

    if (c->h + 2 > u->max)
        u->max = c->h + 2;

    return u->op_count++;
}

static int add_ctx(struct comp *c, int type, int parent, madi_instr_t *msg, madi_instr_t *apply) {
    struct madi_unit *u = c->u;

    u->ctxs = resize(u->ctxs, sizeof(struct ctx) * (u->ctx_count + 1));
    u->ctxs[u->ctx_count] = (struct ctx){
        .type = type, .parent = parent, .height = c->h, .msg = msg, .apply = apply, .first_reg = u->reg_count};
    return u->ctx_count++;
}

static int add_reg(struct comp *c, madi_obj_t *name, int ctx, int param) {
    struct madi_unit *u = c->u;

    u->regs = resize(u->regs, sizeof(struct reg) * (u->reg_count + 1));
    u->regs[u->reg_count] = (struct reg){.name = name, .ctx = ctx, .param = param};
    return u->reg_count++;
}

// Looks from the inside out, starting after the register given
static int find_reg(struct madi_unit *u, int ctx, madi_obj_t *name, int after) {
    bool is_on = after < 0;

    for (; ctx >= 0; ctx = u->ctxs[ctx].parent) {
        if (u->ctxs[ctx].type != CTX_BODY && u->ctxs[ctx].type != CTX_BLOCK)
            continue;

        for (int i = 0; i < u->reg_count; i++) {
            if (u->regs[i].ctx != ctx || !VEC_EQ(MADI_SEQ_DATA(u->regs[i].name), MADI_SEQ_DATA(name)))
                continue;

            if (is_on)
                return i;

            is_on = i == after;
        }
    }

    return -1;
}

static madi_instr_t *copy_look(madi_instr_t *msg) {
    madi_instr_t *copy = resize(NULL, sizeof(madi_instr_t));

    madi_instr_get_name_kind(msg);
    *copy = *msg;
    copy->place.depth = 0;
    copy->cache.version = 0;
    copy->own = NULL;
    return copy;
}

static bool is_name(madi_obj_t *name, const char *s) {
    return vec_str_cmp_cstr(MADI_SEQ_DATA(name), s) == 0;
}

static bool is_relay_func(madi_obj_t *f) {
    if (MADI_OBJ_IS_GFUNC(f)) {
        VEC_EACH_PTR(MADI_GFUNC(f)->funcs, i, v, if (!is_relay_func(MADI_OBJ(v))) return false);
        return true;
    }

    if (!MADI_OBJ_IS_LFUNC(f) || MADI_FUNC(f)->cf.bound != NULL)
        return false;

    if (!MADI_LFUNC(f)->is_relay_known)
        madi_lfunc_read_relay(MADI_LFUNC(f));

    return MADI_LFUNC(f)->relay != MADI_RELAY_NONE;
}

// Something like if (x) { ... } whose blocks can run in place
static bool is_relay_site(struct comp *c, madi_instr_t *msg, madi_instr_t *start) {
    if (msg->type != MADI_INSTR_TYPE_SCOPE_MSG || msg->opts & (MADI_INSTR_IS_START | MADI_INSTR_IS_GET) || msg != start)
        return false;

    madi_instr_t *i = MADI_INSTR(msg->next->v);
    int blocks = 0;

    if (i == NULL || i->type == MADI_INSTR_TYPE_FUNC)
        return false;

    for (; i != NULL; i = i->next) {
        if (i->type != MADI_INSTR_TYPE_FUNC) {
            if (blocks > 0)
                return false;

            continue;
        }

        madi_func_t *f = MADI_FUNC(i->v);

        if (f->cf.sig_def != NULL || f->cf.result_def != NULL || ++blocks > 2)
            return false;
    }

    if (blocks == 0)
        return false;

    madi_obj_t *owner;
    madi_instr_t *look = copy_look(msg);
    struct madi_slot *slot = find_variable(c->scope, look, &owner);

    free(look);
    return slot != NULL && is_relay_func(madi_obj_get_value_from_slot(owner, slot));
}

// Something like Point { x = 1; y = 2 } or SELF { x = 1; y = 2 }
static bool is_record_site(struct comp *c, madi_instr_t *msg) {
    if (msg->type != MADI_INSTR_TYPE_SCOPE_MSG || msg->opts != MADI_INSTR_HAS_MSG_ARGS ||
        msg->next->type != MADI_INSTR_TYPE_APPLY || MADI_HAS_OPTION(msg->next->opts, MADI_INSTR_HAS_WORDS) ||
        madi_scope_is_update(msg->next->next))
        return false;

    madi_instr_t *arg = MADI_INSTR(msg->next->v);

    if (arg == NULL || arg->next != NULL || arg->type != MADI_INSTR_TYPE_FUNC ||
        !madi_record_is_code(MADI_LFUNC(arg->v)))
        return false;

    madi_obj_t *owner;
    madi_instr_t *look = copy_look(msg);
    struct madi_slot *slot = find_variable(c->scope, look, &owner);

    free(look);

    if (slot == NULL)
        return false;

    madi_obj_t *type = madi_obj_get_value_from_slot(owner, slot);

    // In a function of the type itself, such as new, that's SELF. Which one it is shows when it runs
    return MADI_OBJ_IS_DECLARED(type) || madi_scope_is_self(type);
}

// Something like x ? { ... } ! { ... }, where the parser made blocks of other values too
static bool is_choice_site(madi_instr_t *msg) {
    if (msg->type != MADI_INSTR_TYPE_APPLY_MSG || msg->opts != MADI_INSTR_HAS_MSG_ARGS || !is_name(msg->v, "?") ||
        msg->next->type != MADI_INSTR_TYPE_APPLY || MADI_HAS_OPTION(msg->next->opts, MADI_INSTR_HAS_WORDS))
        return false;

    int blocks = 0;

    for (madi_instr_t *i = MADI_INSTR(msg->next->v); i != NULL; i = i->next) {
        if (i->type != MADI_INSTR_TYPE_FUNC || MADI_FUNC(i->v)->cf.sig_def != NULL ||
            MADI_FUNC(i->v)->cf.result_def != NULL || ++blocks > 2)
            return false;
    }

    return blocks > 0;
}

static bool needs_scope(struct comp *c, madi_instr_t *first) {
    madi_instr_t *start = first;

    for (madi_instr_t *i = first; i != NULL; i = i->next) {
        if (i->prev != NULL && MADI_HAS_OPTION(i->prev->opts, MADI_INSTR_IS_END))
            start = i;

        switch (i->type) {
        case MADI_INSTR_TYPE_FUNC:
        case MADI_INSTR_TYPE_MORE:
            return true;

        case MADI_INSTR_TYPE_LIST:
        case MADI_INSTR_TYPE_APPLY:
            if (needs_scope(c, MADI_INSTR(i->v)))
                return true;

            break;

        case MADI_INSTR_TYPE_APPLY_MSG:
            if (!MADI_HAS_OPTION(i->opts, MADI_INSTR_HAS_MSG_ARGS) || !is_choice_site(i))
                break;

            for (madi_instr_t *j = MADI_INSTR(i->next->v); j != NULL; j = j->next) {
                if (needs_scope(c, MADI_LFUNC(j->v)->first))
                    return true;
            }

            i = i->next;
            break;

        case MADI_INSTR_TYPE_SCOPE_MSG: {
            enum madi_name_kind kind = madi_instr_get_name_kind(i);

            if (i->opts & MADI_INSTR_IS_START || is_name(i->v, "SCOPE") || is_name(i->v, "rescue") ||
                is_name(i->v, "_old_rescue") || is_name(i->v, "catch") || is_name(i->v, "finally") ||
                is_name(i->v, "redo"))
                return true;

            if (!MADI_HAS_OPTION(i->opts, MADI_INSTR_HAS_MSG_ARGS))
                break;

            if (kind == MADI_NAME_KIND_DEFINE) {
                madi_instr_t *name = MADI_INSTR(i->next->v);
                uint32_t c0 =
                    name != NULL && name->type == MADI_INSTR_TYPE_STR ? vec_str_get(MADI_SEQ_DATA(name->v), 0) : '_';

                if (is_name(i->v, ":") || c0 == '_' || ('A' <= c0 && c0 <= 'Z'))
                    return true;

                // With a type
                for (madi_instr_t *j = name->next->next; j != NULL; j = j->next) {
                    if (j->type != MADI_INSTR_TYPE_APPLY_MSG && j->type != MADI_INSTR_TYPE_APPLY)
                        return true;
                }
            }

            if (is_record_site(c, i)) {
                for (madi_instr_t *j = MADI_LFUNC(MADI_INSTR(i->next->v)->v)->first; j != NULL; j = j->next->next) {
                    if (needs_scope(c, MADI_INSTR(j->next->v)->next))
                        return true;
                }

                i = i->next;
                break;
            }

            if (is_relay_site(c, i, start)) {
                for (madi_instr_t *j = MADI_INSTR(i->next->v); j != NULL; j = j->next) {
                    if (j->type == MADI_INSTR_TYPE_FUNC ? needs_scope(c, MADI_LFUNC(j->v)->first)
                        : j->type == MADI_INSTR_TYPE_APPLY || j->type == MADI_INSTR_TYPE_LIST
                            ? needs_scope(c, MADI_INSTR(j->v))
                            : false)
                        return true;
                }

                i = i->next;
            }

            break;
        }

        default:
            break;
        }
    }

    return false;
}

static bool comp_values(struct comp *c, int ctx, madi_instr_t *first);
static void comp_body(struct comp *c, int ctx, madi_instr_t *first, bool is_single);

static int comp_die(struct comp *c, int ctx, madi_instr_t *i) {
    c->is_dead = true;
    return add_op(c, OP_LEAVE, ctx, i);
}

static void comp_name(struct comp *c, int ctx, madi_instr_t *i) {
    int r = find_reg(c->u, ctx, i->v, -1);
    int at = add_op(c, r >= 0 ? OP_REG : OP_NAME, ctx, i);

    c->u->ops[at].a = r;
    c->u->ops[at].look = copy_look(i);
    c->h++;

    // One inside of a block can have the same name, and only gets its value later
    for (; r >= 0 && !MADI_HAS_OPTION(i->opts, MADI_INSTR_IS_GET); r = find_reg(c->u, ctx, i->v, r)) {
        if (c->u->regs[r].param >= 0 && !c->u->regs[r].is_typed)
            c->u->ops[at].is_argument = true;
    }
}

static bool comp_relay(struct comp *c, int ctx, madi_instr_t *msg, int start_op, int start_h) {
    madi_instr_t *apply = msg->next, *i;
    struct madi_unit *u = c->u;
    int args = add_ctx(c, CTX_ARGS, ctx, msg, apply), h = c->h, count = 0, blocks = 0, ends[2];
    madi_instr_t *rest = MADI_INSTR(apply->v), *last = rest;
    bool is_choice = msg->type == MADI_INSTR_TYPE_APPLY_MSG;

    if (!is_choice) {
        while (last->next->type != MADI_INSTR_TYPE_FUNC)
            last = last->next;

        // The arguments before the blocks
        rest = last->next;
        last->next = NULL;
        comp_values(c, args, MADI_INSTR(apply->v));
        last->next = rest;

        if (c->is_dead)
            return false;

        if (c->h != h + 1) {
            c->is_dead = true;
            return false;
        }

    } else {
        // What it's sent to is there already
        h--;
    }

    int relay = add_op(c, is_choice ? OP_CHOOSE : OP_RELAY, ctx, msg);

    u->ops[relay].args = args;
    u->ops[relay].look = copy_look(msg);
    u->ops[relay].target[0] = u->ops[relay].target[1] = -1;

    for (i = rest; i != NULL; i = i->next, count++) {
        madi_instr_t *first = MADI_LFUNC(i->v)->first;

        if (first == NULL)
            continue;

        c->h = h + 3;

        int block = add_ctx(c, CTX_BLOCK, args, msg, apply);

        u->ctxs[block].block = count;

        // Registers or a scope of its own if anything is defined in there. Blocks inside of one with registers can have
        // them too
        bool has_scope = u->has_scope && needs_scope(c, first);

        for (madi_instr_t *j = first; j != NULL; j = j->next) {
            if (j->type == MADI_INSTR_TYPE_SCOPE_MSG && is_name(j->v, "[]:="))
                u->ctxs[block].has_scope = true;

            if (j->type == MADI_INSTR_TYPE_SCOPE_MSG && madi_instr_get_name_kind(j) == MADI_NAME_KIND_DEFINE &&
                MADI_HAS_OPTION(j->opts, MADI_INSTR_HAS_MSG_ARGS)) {
                if (has_scope)
                    u->ctxs[block].has_scope = true;

                else if (find_reg(u, block, MADI_INSTR(j->next->v)->v, -1) < 0 ||
                         u->regs[find_reg(u, block, MADI_INSTR(j->next->v)->v, -1)].ctx != block)
                    add_reg(c, MADI_INSTR(j->next->v)->v, block, -1);
            }
        }

        u->ctxs[block].last_reg = u->reg_count;
        u->ops[relay].target[count] = u->op_count;
        u->ops[relay].block[count] = block;
        c->h = h + 3;
        comp_body(c, block, first, false);

        ends[blocks] = add_op(c, OP_BLOCK_END, block, NULL);
        u->ops[ends[blocks]].a = relay;
        u->ops[ends[blocks]].b = start_op;
        u->ops[ends[blocks]].k = start_h;
        blocks++;
    }

    for (int j = 0; j < blocks; j++)
        u->ops[ends[j]].target[0] = u->op_count;

    u->ops[relay].b = u->op_count;
    c->h = h + 1;
    return true;
}

// The values stay on the stack until there's a record for them
static bool comp_record(struct comp *c, int ctx, madi_instr_t *msg) {
    struct madi_unit *u = c->u;
    int h = c->h, record = add_op(c, OP_RECORD, ctx, msg), count = 0;

    u->ops[record].look = copy_look(msg);
    u->ops[record].maker = resize(NULL, sizeof(struct madi_maker));
    *u->ops[record].maker = (struct madi_maker){.next = u->makers};
    u->makers = u->ops[record].maker;
    c->h++;

    for (madi_instr_t *i = MADI_LFUNC(MADI_INSTR(msg->next->v)->v)->first; i != NULL; i = i->next->next, count++) {
        int field = add_ctx(c, CTX_FIELD, ctx, msg, msg->next);

        u->ctxs[field].read = i;
        u->ctxs[field].block = count;

        if (!comp_values(c, field, MADI_INSTR(i->next->v)->next))
            return false;

        if (c->h != h + count + 2) {
            comp_die(c, field, NULL);
            return false;
        }

        int at = add_op(c, OP_GIVE, field, i);

        u->ops[at].args = field;
        u->ops[at].a = count;
        u->ops[at].b = record;
    }

    int at = add_op(c, OP_MAKE, ctx, msg);

    u->ops[at].a = count;
    u->ops[at].b = record;
    c->h = h + 1;
    return true;
}

// Every value of an argument list, or one statement of a body, up to the end. Returns false if it can't go on
static bool comp_run(struct comp *c, int ctx, madi_instr_t *first, bool is_statement) {
    struct madi_unit *u = c->u;
    int start_op = u->op_count, start_h = c->h;
    madi_instr_t *start = first;

    for (madi_instr_t *i = first; i != NULL; i = i->next) {
        bool has_args = MADI_HAS_OPTION(i->opts, MADI_INSTR_HAS_MSG_ARGS);
        uint32_t letter;

        if (i != first && MADI_HAS_OPTION(i->prev->opts, MADI_INSTR_IS_END)) {
            start = i;
            start_op = u->op_count;
            start_h = c->h;
        }

        // What += changes has to be known by then
        madi_instr_t *after = has_args ? i->next->next : i->next;
        bool is_msg = i->type >= MADI_INSTR_TYPE_APPLY_MSG && i->type <= MADI_INSTR_TYPE_SLOT_MSG;

        if (is_msg && has_args && (i->next == NULL || i->next->type != MADI_INSTR_TYPE_APPLY)) {
            comp_die(c, ctx, i);
            return false;
        }

        if (is_msg && madi_scope_is_update(after)) {
            madi_instr_t *arg = after->next;

            if (has_args || i->type == MADI_INSTR_TYPE_APPLY_MSG || i->type == MADI_INSTR_TYPE_SLOT_MSG ||
                i->opts & (MADI_INSTR_IS_START | MADI_INSTR_IS_GET) ||
                !MADI_HAS_OPTION(after->opts, MADI_INSTR_HAS_MSG_ARGS) || after->opts & MADI_INSTR_IS_START ||
                MADI_HAS_OPTION(arg->opts, MADI_INSTR_HAS_WORDS)) {
                comp_die(c, ctx, i);
                return false;
            }

            int r = -1;

            if (i->type == MADI_INSTR_TYPE_SCOPE_MSG) {
                comp_name(c, ctx, i);
                r = u->ops[u->op_count - 1].a;

            } else {
                add_op(c, OP_FIELD, ctx, i);
                u->ops[u->op_count - 1].look = copy_look(i);
                c->h++;
            }

            u->ops[u->op_count - 1].is_open = true;

            int args = add_ctx(c, CTX_ARGS, ctx, after, arg), h = c->h;

            u->ctxs[args].read = i;

            if (!comp_values(c, args, MADI_INSTR(arg->v)))
                return false;

            if (c->h != h + 1) {
                comp_die(c, args, NULL);
                return false;
            }

            int at = add_op(c,
                            i->type == MADI_INSTR_TYPE_SELF_MSG ? OP_UPD_FIELD
                            : r >= 0                            ? OP_UPD_REG
                                                                : OP_UPD_NAME,
                            ctx,
                            after);

            u->ops[at].args = args;
            u->ops[at].a = r;
            u->ops[at].look = copy_look(after);
            u->ops[at].name = copy_look(i);
            c->h--;
            i = arg;
            goto next;
        }

        switch (i->type) {
        case MADI_INSTR_TYPE_NUM:
            if (MADI_NUM(i->v)->data.type == NUM_TYPE_INT && MADI_FITS_INT(MADI_NUM(i->v)->data.i) &&
                i->v->o.slots == NULL) {
                add_op(c, OP_INT, ctx, i);
                u->ops[u->op_count - 1].k = MADI_FROM_INT(MADI_NUM(i->v)->data.i);
                c->h++;
                break;
            }

            // Falls through
        case MADI_INSTR_TYPE_STR:
        case MADI_INSTR_TYPE_CHAR:
            letter = 0;

            if (get_letter(c->vm, i, &letter)) {
                add_op(c, OP_CHAR, ctx, i);
                u->ops[u->op_count - 1].k = MADI_FROM_CHAR(letter);
                c->h++;
                break;
            }

            add_op(c, OP_CLONE, ctx, i);
            c->h++;
            break;

        case MADI_INSTR_TYPE_FUNC:
            add_op(c, OP_FUNC, ctx, i);
            c->h++;
            break;

        case MADI_INSTR_TYPE_LIST: {
            int list = add_ctx(c, CTX_LIST, ctx, NULL, i), h = c->h;

            u->ctxs[list].has_splat = true;

            if (!comp_values(c, list, MADI_INSTR(i->v)))
                return false;

            int at = add_op(c, OP_LIST, ctx, i);

            u->ops[at].a = h;
            c->h = h + 1;
            break;
        }

        case MADI_INSTR_TYPE_SCOPE_MSG:
        case MADI_INSTR_TYPE_SELF_MSG:
        case MADI_INSTR_TYPE_APPLY_MSG: {
            // Whether it can have x._name depends on where that is, and run finds out
            if (c->scope->origin == MADI_ORIGIN_PROGRAM && get_private_name(i) != NULL) {
                comp_die(c, ctx, i);
                return false;
            }

            if (MADI_HAS_OPTION(i->opts, MADI_INSTR_IS_START) ||
                (MADI_HAS_OPTION(i->opts, MADI_INSTR_IS_GET) && (has_args || i->type != MADI_INSTR_TYPE_SCOPE_MSG))) {
                comp_die(c, ctx, i);
                return false;
            }

            if (!has_args) {
                if (i->type == MADI_INSTR_TYPE_SCOPE_MSG) {
                    comp_name(c, ctx, i);

                } else if (i->type == MADI_INSTR_TYPE_SELF_MSG) {
                    add_op(c, OP_FIELD, ctx, i);
                    u->ops[u->op_count - 1].look = copy_look(i);
                    c->h++;

                } else if (is_name(i->v, "*")) {
                    // Only as the last argument
                    if (i->next != NULL || is_statement || !u->ctxs[ctx].has_splat) {
                        comp_die(c, ctx, i);
                        return false;
                    }

                    add_op(c, OP_SPLAT, ctx, i);
                    u->ops[u->op_count - 1].look = copy_look(i);

                } else {
                    add_op(c, OP_SEND0, ctx, i);
                    u->ops[u->op_count - 1].look = copy_look(i);
                }

                break;
            }

            madi_instr_t *apply = i->next, *arg = MADI_INSTR(apply->v);
            enum madi_name_kind kind = madi_instr_get_name_kind(i);

            if (i->type == MADI_INSTR_TYPE_APPLY_MSG && madi_instr_is_logic(i)) {
                int at = add_op(c, OP_LOGIC, ctx, i);

                u->ops[at].look = copy_look(i);
                c->h--;

                int right = add_ctx(c, CTX_RIGHT, ctx, i, apply), h = c->h;

                if (!comp_values(c, right, arg)) {
                    // The left side can still be enough
                    c->is_dead = false;
                    c->h = h + 1;

                } else if (c->h != h + 1) {
                    add_op(c, OP_LEAVE, right, NULL);
                    c->h = h + 1;

                } else if (kind != MADI_NAME_KIND_NIL_OR) {
                    add_op(c, OP_RIGHT_END, right, NULL);
                }

                u->ops[at].target[0] = u->op_count;
                i = apply;
                break;
            }

            if (i->type == MADI_INSTR_TYPE_SCOPE_MSG &&
                (kind == MADI_NAME_KIND_DEFINE || kind == MADI_NAME_KIND_ASSIGN) && arg != NULL &&
                arg->type == MADI_INSTR_TYPE_STR && !MADI_HAS_OPTION(apply->opts, MADI_INSTR_HAS_WORDS)) {
                int args = add_ctx(c, CTX_ARGS, ctx, i, apply), h = c->h;

                u->ctxs[args].has_name = true;

                if (!comp_values(c, args, arg->next))
                    return false;

                int r = find_reg(u, ctx, arg->v, -1);
                int at = add_op(c,
                                c->h != h + 1                   ? OP_SEND_SLOW
                                : r < 0                         ? OP_SET_NAME
                                : kind == MADI_NAME_KIND_DEFINE ? OP_DEF_REG
                                                                : OP_SET_REG,
                                ctx,
                                i);

                u->ops[at].args = args;
                u->ops[at].a = r;
                u->ops[at].look = copy_look(i);
                u->ops[at].name = copy_look(arg);
                c->h = h + 1;
                i = apply;
                break;
            }

            if (is_choice_site(i) || is_relay_site(c, i, start)) {
                if (!comp_relay(c, ctx, i, start_op, start_h))
                    return false;

                i = apply;
                break;
            }

            if (find_reg(u, ctx, i->v, -1) < 0 && is_record_site(c, i)) {
                if (!comp_record(c, ctx, i))
                    return false;

                i = apply;
                break;
            }

            int args = add_ctx(c, CTX_ARGS, ctx, i, apply), h = c->h;

            u->ctxs[args].has_splat = true;

            if (!comp_values(c, args, arg))
                return false;

            bool is_open = u->op_count > 0 && u->ops[u->op_count - 1].code == OP_SPLAT;
            int argc = c->h - h, code = OP_CALL;

            if (MADI_HAS_OPTION(apply->opts, MADI_INSTR_HAS_WORDS))
                code = OP_SEND_SLOW;
            else if (i->type == MADI_INSTR_TYPE_SCOPE_MSG)
                code = is_name(i->v, "return") && argc <= 1 && !is_open ? OP_RETURN : OP_CALL_NAME;
            else if (i->type == MADI_INSTR_TYPE_SELF_MSG)
                code = OP_CALL_SELF;
            else if (argc == 1 && !is_open)
                code = is_name(i->v, "push!") ? OP_PUSH : OP_BIN;

            int at = add_op(c, code, ctx, i);

            u->ops[at].args = args;
            u->ops[at].a = argc;
            u->ops[at].is_open = is_open;
            u->ops[at].look = copy_look(i);

            if (code == OP_CALL_NAME)
                u->ops[at].b = find_reg(u, ctx, i->v, -1);

            c->h = h + (i->type != MADI_INSTR_TYPE_APPLY_MSG);
            i = apply;
            break;
        }

        default:
            comp_die(c, ctx, i);
            return false;
        }

    next:
        if (is_statement && MADI_HAS_OPTION(i->opts, MADI_INSTR_IS_END))
            break;
    }

    return true;
}

static bool comp_values(struct comp *c, int ctx, madi_instr_t *first) {
    return comp_run(c, ctx, first, false);
}

static void comp_body(struct comp *c, int ctx, madi_instr_t *first, bool is_single) {
    struct madi_unit *u = c->u;
    int h = c->h;

    for (madi_instr_t *i = first; i != NULL;) {
        madi_instr_t *end = madi_instr_get_step_end(i);

        if (i != first) {
            c->h = h + 1;
            add_op(c, OP_POP, ctx, i);
        }

        if (u->ctxs[ctx].type == CTX_BODY) {
            u->starts = resize(u->starts, sizeof(struct start) * (u->start_count + 1));
            u->starts[u->start_count++] = (struct start){i, u->op_count};
        }

        c->h = h;
        c->is_dead = false;

        if (i->is_awaited)
            add_op(c, OP_SEE, ctx, i);

        if (i->type == MADI_INSTR_TYPE_MORE)
            comp_die(c, ctx, i);

        else if (comp_run(c, ctx, i, true) && c->h != h + 1)
            add_op(c, OP_LEAVE, ctx, end);

        c->is_dead = false;
        c->h = h + 1;

        if (is_single) {
            add_op(c, OP_LEAVE, ctx, end);
            break;
        }

        i = end;
    }
}

static bool changes(madi_instr_t *i, madi_obj_t *name) {
    for (; i != NULL; i = i->next) {
        madi_instr_t *inside = i->type == MADI_INSTR_TYPE_FUNC ? MADI_LFUNC(i->v)->first
                               : i->type == MADI_INSTR_TYPE_APPLY || i->type == MADI_INSTR_TYPE_LIST ? MADI_INSTR(i->v)
                                                                                                     : NULL;

        if (changes(inside, name))
            return true;

        if (i->type != MADI_INSTR_TYPE_SCOPE_MSG)
            continue;

        if (madi_scope_is_update(i->next) && VEC_EQ(MADI_SEQ_DATA(i->v), MADI_SEQ_DATA(name)))
            return true;

        madi_instr_t *arg = MADI_HAS_OPTION(i->opts, MADI_INSTR_HAS_MSG_ARGS) ? MADI_INSTR(i->next->v) : NULL;

        if (arg != NULL && madi_instr_get_name_kind(i) == MADI_NAME_KIND_ASSIGN && arg->type == MADI_INSTR_TYPE_STR &&
            VEC_EQ(MADI_SEQ_DATA(arg->v), MADI_SEQ_DATA(name)))
            return true;
    }

    return false;
}

static bool is_same_name(struct op *a, struct op *b) {
    return a->code == OP_REG ? a->a == b->a : VEC_EQ(MADI_SEQ_DATA(a->msg->v), MADI_SEQ_DATA(b->msg->v));
}

// Finds the loop that each has for lists, see Sequence in init.madi:
//
//     while(i < .size) { block(.at(i)); i += 1 }
//
// It can give i to the block too. The variables are in a scope if the call to each started without steps. This is only
// how it looks, and next_item finds out whether it does what it says
static void find_loop(struct madi_unit *u, int start) {
    bool has_reg = u->ops[start].code == OP_REG;
    uint8_t read = has_reg ? OP_REG : OP_NAME, update = has_reg ? OP_UPD_REG : OP_UPD_NAME;
    uint8_t codes[] = {
        read, OP_FIELD, OP_BIN, OP_RELAY, read, OP_CALL_SELF, OP_CALL_NAME, OP_POP, read, OP_INT, update, OP_BLOCK_END};
    struct op *o[12];
    int at = start, count = sizeof(codes) / sizeof(codes[0]), argc = 1;

    for (int i = 0; i < count; i++) {
        // The i that the block gets
        if (i == 4 && at + 1 < u->op_count && u->ops[at].code == read && u->ops[at + 1].code == read) {
            if (!is_same_name(&u->ops[start], &u->ops[at++]))
                return;

            argc = 2;
        }

        if (at >= u->op_count || u->ops[at].code != codes[i])
            return;

        o[i] = &u->ops[at++];
    }

    struct op *i = o[0], *at_item = o[5], *call = o[6], *add = o[10];

    if (!is_same_name(i, o[4]) || !is_same_name(i, o[8]) || o[9]->k != MADI_FROM_INT(1) ||
        !VEC_EQ(MADI_SEQ_DATA(i->msg->v), MADI_SEQ_DATA(add->name->v)) ||
        (has_reg && (add->a != i->a || u->regs[i->a].param >= 0 || call->b < 0 || u->regs[call->b].param < 0)) ||
        (!has_reg && call->b >= 0) || vec_str_get(MADI_SEQ_DATA(i->msg->v), -1) == '?')
        return;

    if (!is_name(o[1]->look->v, "size") || !is_name(o[3]->look->v, "while") || !is_name(at_item->look->v, "at") ||
        at_item->a != 1 || at_item->is_open || at_item->is_recv || call->a != argc || call->is_open ||
        o[11]->a != o[3] - u->ops || u->ctxs[call->ctx].has_scope)
        return;

    o[7]->code = OP_NEXT;
    o[7]->a = start;
    o[7]->b = argc;
}

// Whether a variable that gets a value has a register and takes anything
static bool is_open_var(struct madi_unit *u, struct op *o) {
    return o->a >= 0 && u->regs[o->a].param < 0 && vec_str_get(MADI_SEQ_DATA(o->name->v), -1) != '?';
}

static struct madi_unit *
make_unit(madi_vm_t *vm, madi_scope_t *scope, madi_instr_t *first, madi_lfunc_t *code, bool has_scope, bool is_single) {
    struct madi_unit *u = resize(NULL, sizeof(struct madi_unit));
    memset(u, 0, sizeof(struct madi_unit));
    struct comp c = {.vm = vm, .scope = scope, .u = u};
    vec_t *sigs = code != NULL ? code->cf.sigs : NULL;
    int sigc = sigs != NULL ? VEC_COUNT(sigs) : 0;

    u->has_scope = has_scope;

    for (int i = 0; i < sigc; i++) {
        madi_sig_t *sig = VEC_AT_PTR(sigs, i);

        // A hook has to be somewhere that it's found
        if (sig == NULL || sig->name == NULL || sig->parts != NULL ||
            VEC_EQ(MADI_SEQ_DATA(sig->name), MADI_SEQ_DATA(vm->str_on_assign)))
            u->has_scope = true;
        else if (sig->is_self)
            u->has_is_self = true;
    }

    if (code != NULL && code->cf.rest != NULL && (code->cf.rest->name == NULL || code->cf.rest->is_self))
        u->has_scope = true;

    if (!u->has_scope)
        u->has_scope = needs_scope(&c, first);

    add_ctx(&c, CTX_BODY, -1, NULL, NULL);

    if (!u->has_scope) {
        madi_obj_t *none = MADI_OBJ(vm->str_file_separator);

        for (int i = 0; i < sigc; i++) {
            madi_sig_t *sig = VEC_AT_PTR(sigs, i);
            int at = add_reg(&c, sig->is_self ? none : MADI_OBJ(sig->name), 0, i);

            u->regs[at].is_typed = sig->is_typed;
        }

        // It's always a list
        if (code != NULL && code->cf.rest != NULL) {
            int at = add_reg(&c, MADI_OBJ(code->cf.rest->name), 0, sigc);

            u->regs[at].is_typed = true;
        }

        u->param_count = u->reg_count;

        // The scope of a call also has what it was called with
        for (int i = 0; i < u->param_count; i++) {
            if (u->regs[i].name == none || !changes(first, u->regs[i].name))
                continue;

            int to = add_reg(&c, u->regs[i].name, 0, i), at = add_op(&c, OP_COPY, 0, NULL);

            u->regs[to].is_typed = u->regs[i].is_typed;
            u->regs[i].name = none;
            u->ops[at].a = to;
            u->ops[at].b = i;
        }

        for (madi_instr_t *j = first; j != NULL; j = j->next) {
            if (j->type == MADI_INSTR_TYPE_SCOPE_MSG && madi_instr_get_name_kind(j) == MADI_NAME_KIND_DEFINE &&
                MADI_HAS_OPTION(j->opts, MADI_INSTR_HAS_MSG_ARGS) && find_reg(u, 0, MADI_INSTR(j->next->v)->v, -1) < 0)
                add_reg(&c, MADI_INSTR(j->next->v)->v, 0, -1);
        }
    }

    comp_body(&c, 0, first, is_single);
    add_op(&c, OP_END, 0, NULL);

    for (int i = 0; i < u->op_count; i++) {
        if (u->ops[i].code == OP_RELAY && i >= 3)
            find_loop(u, i - 3);
    }

    // Both sides are often right there
    for (int i = 0; i + 1 < u->op_count; i++) {
        struct op *o = &u->ops[i];

        if (o->code == OP_NAME && i + 2 < u->op_count) {
            if (o[1].code == OP_NAME && o[2].code == OP_BIN)
                o->code = OP_NAMES_BIN;
            else if (o[1].code == OP_INT && o[2].code == OP_BIN)
                o->code = OP_NAME_INT_BIN;
            else if (o[1].code == OP_INT && o[2].code == OP_UPD_NAME)
                o->code = OP_NAME_INT_UPD;
            else if (o[1].code == OP_BIN)
                o->code = OP_NAME_BIN;

        } else if (o->code == OP_INT && o[1].code == OP_BIN) {
            o[1].k = o->k;
            o->code = OP_INT_BIN;

            if (i > 0 && o[-1].code == OP_REG && !o[-1].is_open) {
                bool is_target = false;

                for (int j = 0; j < u->op_count; j++)
                    is_target |= u->ops[j].code == OP_LOGIC && u->ops[j].target[0] == i;

                if (!is_target)
                    o[-1].code = OP_REG_INT_BIN;
            }

        } else if (o->code == OP_REG && o[1].code == OP_BIN) {
            o->code = OP_REG_BIN;

        } else if (o->code == OP_REG && o[1].code == OP_SEND0) {
            o->code = OP_REG_FIELD;

        } else if (o->code == OP_REG && o[1].code == OP_INT && i + 2 < u->op_count && o[2].code == OP_UPD_REG &&
                   o[2].a == o->a && is_open_var(u, &o[2])) {
            o->code = OP_REG_INT_UPD;

        } else if (o->code == OP_SET_REG && is_open_var(u, o)) {
            o->code = OP_SET_VAR;
        }
    }

    for (int i = 0; i < u->op_count; i++)
        u->ops[i].plain = u->ops[i].code;

    // .set!(.size, @value); SELF
    struct op *o = u->ops;

    u->is_push = code != NULL && u->op_count == 6 && u->param_count == 1 && !u->has_scope && o[0].code == OP_FIELD &&
                 o[1].code == OP_REG && o[1].a == 0 && o[2].code == OP_CALL_SELF && o[2].a == 2 &&
                 o[3].code == OP_POP && o[4].code == OP_NAME && o[5].code == OP_END && code->cf.result == NULL;

    // .has?(key) ? { .at(key) } ! { @default }
    u->is_at_default = code != NULL && u->op_count == 9 && u->param_count == 2 && !u->has_scope &&
                       o[0].code == OP_REG && o[0].a == 0 && o[1].code == OP_CALL_SELF && o[1].a == 1 &&
                       o[2].code == OP_CHOOSE && o[3].code == OP_REG && o[3].a == 0 && o[4].code == OP_CALL_SELF &&
                       o[4].a == 1 && o[5].code == OP_BLOCK_END && o[6].code == OP_REG && o[6].a == 1 &&
                       o[7].code == OP_BLOCK_END && o[8].code == OP_END && code->cf.result == NULL;

    return u;
}
