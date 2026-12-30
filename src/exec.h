// Runs code as compact steps, which is what makes programs fast. Part of vm.c, since it uses most of what's in there.
//
// The loop in run goes through the instructions one by one, and makes a scope for every call and every list of
// arguments. That can do everything, such as stopping anywhere, but it's slow. Once a statement or function ran a few
// times, make_unit turns it into steps (struct op), and exec runs those. Its values are on one stack, and variables
// that nothing else can see are there too instead of in a scope.
//
// Steps only do what's common and simple. For anything else, leave_exec makes the scopes that there would be by now,
// and run goes on from there. That also happens when C code called by a step raises an error or runs other code. So
// steps never have to be complete, but whatever they do has to be the same as what run does, and they have to find out
// whether they can do something before they change anything.
//
// MADI_RUNS says how often a statement runs before it's turned into steps. The tests of the asan build use 0

enum op_code {
    OP_LEAVE,     // Lets the loop go on from msg
    OP_SEND_SLOW, // Same, but once the arguments are there
    OP_POP,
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
    OP_RECORD, // The type in something like Point { x = 1; y = 2 }
    OP_GIVE,   // Checks one of its values
    OP_MAKE    // Puts them together
};

struct op {
    uint8_t code;
    uint8_t kind;     // See read_kind
    bool has_doubles; // If it's the same for decimals
    bool is_open;     // The last argument has any number of them
    bool is_retrying, is_self, is_at, is_size;
    bool is_method;       // Something that only a call can do, for a plain value
    uint8_t orders[2];    // What a sign like == says about two characters and two texts, see get_order
    uint8_t decisions[2]; // Same for && and what comes after False and True
    unsigned int order_version;
    bool is_recv;        // Something gets sent to it next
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

    struct madi_maker *maker; // Of a record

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
    bool has_records;
    bool is_push; // Looks like push! of a list, see push_at_once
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
    bool is_condition;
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

// What stays from one run to the next. Each virtual machine has its own
struct madi_exec_home {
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

// ---- Making them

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

// Something like Point { x = 1; y = 2 }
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
    return slot != NULL && MADI_OBJ_IS_DECLARED(madi_obj_get_value_from_slot(owner, slot));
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

            if (i->opts & MADI_INSTR_IS_START || is_name(i->v, "SCOPE") || is_name(i->v, "include") ||
                is_name(i->v, "rescue") || is_name(i->v, "redo"))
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

    u->has_records = true;

    u->ops[record].look = copy_look(msg);
    u->ops[record].maker = resize(NULL, sizeof(struct madi_maker));
    *u->ops[record].maker = (struct madi_maker){0};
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
            if (i->type == MADI_INSTR_TYPE_CHAR && i->v->o.slots == NULL) {
                add_op(c, OP_CHAR, ctx, i);
                u->ops[u->op_count - 1].k = MADI_FROM_CHAR(MADI_CHAR_DATA(i->v));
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
                code = OP_BIN;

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
            add_reg(&c, sig->is_self ? none : MADI_OBJ(sig->name), 0, i);
        }

        if (code != NULL && code->cf.rest != NULL)
            add_reg(&c, MADI_OBJ(code->cf.rest->name), 0, sigc);

        u->param_count = u->reg_count;

        // The scope of a call also has what it was called with
        for (int i = 0; i < u->param_count; i++) {
            if (u->regs[i].name == none || !changes(first, u->regs[i].name))
                continue;

            int to = add_reg(&c, u->regs[i].name, 0, i), at = add_op(&c, OP_COPY, 0, NULL);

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
        }
    }

    // .set!(.size, @value); SELF
    struct op *o = u->ops;

    u->is_push = code != NULL && u->op_count == 6 && u->param_count == 1 && !u->has_scope && o[0].code == OP_FIELD &&
                 o[1].code == OP_REG && o[1].a == 0 && o[2].code == OP_CALL_SELF && o[2].a == 2 &&
                 o[3].code == OP_POP && o[4].code == OP_NAME && o[5].code == OP_END && code->cf.result == NULL;

    return u;
}

// ---- Going back to the loop

static madi_obj_t *box(madi_vm_t *vm, val_t *v) {
    if (MADI_IS_INT(*v))
        *v = (val_t)madi_num_new_from_int(vm, MADI_TO_INT(*v));
    else if (MADI_IS_CHAR(*v))
        *v = (val_t)madi_char_new(vm, MADI_TO_CHAR(*v));

    return MADI_OBJ(*v);
}

static void push_vals(madi_vm_t *vm, madi_scope_t *to, val_t *from, val_t *end) {
    for (; from < end; from++)
        madi_scope_stack_push(to, box(vm, from));
}

static void define_regs(madi_vm_t *vm, struct frame *f, madi_scope_t *to, int ctx) {
    struct madi_unit *u = f->unit;

    for (int i = 0; i < u->reg_count; i++) {
        struct reg *r = &u->regs[i];

        if (r->ctx != ctx || r->name == MADI_OBJ(vm->str_file_separator) || (r->param >= 0 && f->base[i] == 0))
            continue;

        vec_t *sigs = f->code != NULL ? f->code->cf.sigs : NULL;

        if (r->param >= 0 && sigs != NULL && r->param < VEC_COUNT(sigs)) {
            madi_sig_t *sig = VEC_AT_PTR(sigs, r->param);

            madi_obj_set_slot(MADI_OBJ(to), r->name, madi_sig_get_check(sig), box(vm, &f->base[i]));

        } else if (r->param >= 0) {
            madi_obj_set_slot(MADI_OBJ(to), r->name, f->code->cf.rest->check, box(vm, &f->base[i]));

        } else if (f->base[i] != 0) {
            madi_obj_set_slot(
                MADI_OBJ(to), r->name, madi_check_for_name(to, MADI_STR(r->name), vm->t_obj), box(vm, &f->base[i]));
        }
    }
}

static madi_scope_t *new_from(madi_vm_t *vm, madi_scope_t *from) {
    from->child = NULL;
    vm->current_scope = from;
    return madi_scope_new(vm);
}

static madi_scope_t *
make_ctx(madi_vm_t *vm, struct frame *f, madi_scope_t *root, int at, val_t *end, madi_scope_t **cur) {
    struct ctx *x = &f->unit->ctxs[at];
    val_t *ops = f->base + f->unit->reg_count, *start = ops + x->height;

    if (x->type == CTX_BODY) {
        push_vals(vm, root, start, end);
        return root;
    }

    madi_scope_t *mine = NULL;

    if (x->has_scope) {
        mine = *cur;
        *cur = mine->parent;
    }

    madi_scope_t *p = make_ctx(vm,
                               f,
                               root,
                               x->parent,
                               x->type == CTX_BLOCK   ? start - 2
                               : x->type == CTX_FIELD ? start - x->block - 1
                                                      : start,
                               cur);

    if (x->type == CTX_BLOCK) {
        madi_scope_t *q = p->return_to;
        madi_obj_t *slotv = MADI_OBJ(start[-1]);
        madi_func_t *func = MADI_FUNC(start[-2]);

        madi_scope_stack_pop(q); // The message

        bool is_bare = x->msg->type == MADI_INSTR_TYPE_SCOPE_MSG;
        madi_obj_t *recv = madi_scope_stack_pop(q);

        for (madi_instr_t *i = MADI_INSTR(x->apply->v); i != NULL; i = i->next) {
            vm->current_scope = p;

            if (i->type == MADI_INSTR_TYPE_FUNC)
                madi_scope_stack_push(p, make_func(p, i));
        }

        p->next = NULL;
        p->child = NULL;
        vm->current_scope = p;

        madi_scope_t *b = start_relay(vm, q, p, recv, slotv, MADI_LFUNC(func), MADI_STR(x->msg->v), is_bare);

        assert(b != NULL);

        if (mine != NULL) {
            struct madi_common o = mine->o;
            vec_t stack = mine->stack;

            *mine = *b;
            mine->o = o;
            mine->stack = stack;
            mine->scope = mine;
            mine->child = NULL;
            b->return_to->child = NULL;
            b = mine;

        } else {
            define_regs(vm, f, b, at);
        }

        push_vals(vm, b, start, end);
        return b;
    }

    p->current = x->apply;
    p->next = x->apply->next;

    if (x->type == CTX_ARGS) {
        if (x->read != NULL) {
            madi_obj_t *owner = NULL;
            madi_obj_t *from = x->read->type == MADI_INSTR_TYPE_SCOPE_MSG ? MADI_OBJ(p->scope)
                               : p->self != NULL                          ? p->self
                                                                          : vm->t_nil;

            madi_obj_find_slot(from, x->read->v, x->read->type == MADI_INSTR_TYPE_SCOPE_MSG, &owner);
            p->next = x->msg;
            madi_scope_set_last_read(p, owner, x->read->v, madi_scope_stack_peek(p), false);
            p->next = x->apply->next;
        }

        if (x->msg->type == MADI_INSTR_TYPE_SCOPE_MSG)
            madi_scope_stack_push(p, MADI_OBJ(p->scope));

        else if (x->msg->type == MADI_INSTR_TYPE_SELF_MSG)
            madi_scope_stack_push(p, p->self != NULL ? p->self : vm->t_nil);

        madi_scope_stack_push(p, MADI_OBJ(x->msg));
    }

    p->child = NULL;
    vm->current_scope = p;

    // The fields before it are in the record already
    if (x->type == CTX_FIELD) {
        madi_obj_t *type = MADI_OBJ(start[-x->block - 1]), *record = madi_obj_alloc(type), *owner;
        madi_scope_t *call = madi_scope_new(vm);
        struct madi_slot *at = madi_obj_find_slot(type, MADI_OBJ(vm->str_at), false, &owner);

        madi_scope_stack_push(call, make_func(p, MADI_INSTR(x->apply->v)));
        call->receiver = type;
        call->func = madi_obj_get_value_from_slot(owner, at);
        call->argc = 1;
        call->is_bare = false;

        madi_scope_t *value = madi_record_start_value(call, record, MADI_INSTR(x->read->next->v)->next);
        madi_instr_t *i = MADI_LFUNC(MADI_INSTR(x->apply->v)->v)->first;

        for (int j = 0; j < x->block; j++, i = i->next->next)
            madi_record_set(record, MADI_INSTR(i->next->v)->v, box(vm, &start[j - x->block]));

        push_vals(vm, value, start, end);
        return value;
    }

    madi_scope_t *a = start_args(vm, p, x->apply);

    if (x->type == CTX_RIGHT)
        a->type = MADI_SCOPE_TYPE_RIGHT;

    if (x->has_name)
        madi_scope_stack_push(a, madi_obj_clone(MADI_INSTR(x->apply->v)->v));

    push_vals(vm, a, start, end);
    return a;
}

// Makes the scope of a call that only had registers, or links the one that it has
static madi_scope_t *make_root(madi_vm_t *vm, struct frame *f, madi_scope_t *prev) {
    if (f->func == NULL)
        return f->scope;

    madi_scope_t *s = f->scope;
    bool is_bare = f->recv == NULL;
    madi_obj_t *recv = is_bare ? MADI_OBJ(prev->scope) : f->recv;

    if (s == NULL) {
        s = new_from(vm, prev);

        for (int i = 0; i < f->argc; i++) {
            if (f->code->cf.rest != NULL && i >= f->unit->param_count - 1) {
                vec_t *rest = MADI_SEQ_DATA(MADI_OBJ(f->base[f->unit->param_count - 1]));
                madi_scope_stack_push(s, VEC_AT_PTR(rest, i - (f->unit->param_count - 1)));

            } else {
                madi_scope_stack_push(s, box(vm, &f->base[i]));
            }
        }

        define_regs(vm, f, s, 0);

    } else {
        prev->child = NULL;
    }

    s->caller = s->return_to = prev;

    struct madi_instr *next = prev->next;

    vm->current_scope = s;
    start_call(vm, prev, s, recv, f->func, MADI_FUNC(f->code), MADI_STR(f->msg->v), is_bare);
    prev->next = next;
    s->limit = f->limit;
    s->promise = f->promise;
    s->origin = f->origin;
    s->is_condition = f->is_condition;
    s->o.made = f->made;

    if (f->scope == NULL)
        f->cur = NULL;

    return s;
}

static madi_instr_t *get_last(madi_instr_t *i) {
    while (i != NULL && i->next != NULL)
        i = i->next;

    return i;
}

void madi_unit_free(struct madi_unit *u) {
    if (u == NULL)
        return;

    for (int i = 0; i < u->op_count; i++) {
        free(u->ops[i].look);
        free(u->ops[i].name);
        madi_maker_free(u->ops[i].maker);
    }

    free(u->ops);
    free(u->ctxs);
    free(u->regs);
    free(u->starts);
    free(u);
}

void madi_unit_mark(struct madi_unit *u, void (*mark)(madi_obj_t *)) {
    for (int i = 0; u != NULL && i < u->reg_count; i++)
        mark(u->regs[i].name);

    for (int i = 0; u != NULL && i < u->op_count; i++)
        madi_maker_mark(u->ops[i].maker, mark);
}

// Makes the scopes that everything would have had by now, and returns the one that goes on
static madi_scope_t *leave_exec(struct madi_exec *x) {
    madi_vm_t *vm = x->vm;
    madi_scope_t *s = x->entry;

    vm->exec = NULL;
    vm->exec_home->is_before = x->state == STATE_BEFORE;

    for (struct frame *f = x->frames; f <= x->f; f++) {
        struct op *o = f->pc;
        bool is_last = f == x->f;
        madi_scope_t *root = make_root(vm, f, s), *cur = f->cur;
        val_t *end = is_last ? x->sp : f[1].ret;

        if (is_last && x->state != STATE_CALLED) {
            bool is_sending = x->state != STATE_BEFORE;
            s = make_ctx(vm, f, root, is_sending ? o->args : o->ctx, end, &cur);
            s->next = is_sending ? NULL : o->msg;

            if (x->state == STATE_SENDING)
                s->current = get_last(MADI_INSTR(o->msg->next->v));

            if (x->state == STATE_BLOCKS) {
                for (s->next = MADI_INSTR(o->msg->next->v); s->next->type != MADI_INSTR_TYPE_FUNC;)
                    s->next = s->next->next;
            }

            if (is_sending)
                vm->current_instr = o->msg;
            else if (o->msg != NULL)
                s->current = vm->current_instr = o->msg;

            break;
        }

        if (is_last)
            end -= x->argc + (o->msg->type == MADI_INSTR_TYPE_APPLY_MSG);

        s = make_ctx(vm, f, root, o->ctx, end, &cur);
        vm->current_instr = s->current = o->args >= 0 ? o->msg->next : o->msg;
        s->next = s->current->next;

        if (!is_last)
            continue;

        madi_scope_t *a = new_from(vm, s);

        push_vals(vm, a, x->sp - x->argc, x->sp);
        a->func = x->func;
        a->receiver = x->recv;
        a->argc = x->argc;
        a->is_bare = o->msg->type == MADI_INSTR_TYPE_SCOPE_MSG;
        a->current = o->args >= 0 ? get_last(MADI_INSTR(o->msg->next->v)) : NULL;
        s = a;
    }

    x->left = s;
    return vm->current_scope = s;
}

static madi_scope_t *new_args(madi_vm_t *vm) {
    madi_scope_t *args = MADI_SCOPE(madi_obj_alloc(vm->t_scope));

    args->scope = args;
    args->return_to = args->caller = MADI_SCOPE(madi_obj_alloc(vm->t_scope));
    return args;
}

static void make_home(madi_vm_t *vm) {
    struct madi_exec_home *home = vm->exec_home = mem_alloc(sizeof(struct madi_exec_home));
    const char *needed = getenv("MADI_RUNS");

    home->needed = needed != NULL ? atoi(needed) : 2;
    home->args = new_args(vm);
    home->one = madi_num_new_from_int(vm, 1);
    home->half = madi_num_new_from_double(vm, 0.5);
}

static void free_home(struct madi_exec_home *home) {
    free(home->stack);
    free(home->frames);
    mem_free(home);
}

// For when C code that a step called runs other code, starting with the scope
static void leave_for_other(struct madi_exec *x, madi_scope_t *scope) {
    struct madi_exec_home *home = x->vm->exec_home;
    madi_scope_t *near = x->f->near, *left = leave_exec(x), *args = new_args(x->vm);

    // C made these from the scope that was the last one by then
    for (madi_scope_t *i = scope; i != NULL; i = i->caller) {
        if (i->return_to == near)
            i->return_to = left;

        if (i->caller == near) {
            i->caller = left;
            break;
        }
    }

    // It still uses this one, and gives it back once it's done
    args->parent = home->args;
    home->args = args;
    x->vm->current_scope = scope;
}

void madi_vm_leave_exec(madi_vm_t *vm) {
    if (vm->exec != NULL)
        leave_exec(vm->exec);
}

void madi_vm_mark_exec(madi_vm_t *vm, void (*mark)(madi_obj_t *)) {
    struct madi_exec *x = vm->exec;

    mark(MADI_OBJ(vm->exec_home->args));
    mark(MADI_OBJ(vm->exec_home->one));
    mark(MADI_OBJ(vm->exec_home->half));

    if (x == NULL)
        return;

    for (val_t *v = x->stack; v < x->sp; v++) {
        if (*v != 0 && !MADI_IS_DIRECT(*v))
            mark(MADI_OBJ(*v));
    }

    mark(MADI_OBJ(x->entry));

    for (struct frame *f = x->frames; f <= x->f; f++) {
        mark(MADI_OBJ(f->scope));
        mark(MADI_OBJ(f->cur));
        mark(MADI_OBJ(f->near));
        mark(f->self);
        mark(f->recv);
        mark(f->func);
        mark(MADI_OBJ(f->code));
    }
}

// ---- Running them

enum { KIND_NOT = 32, KIND_UPDATE = 64 };

// What the sign does with two whole numbers
static uint8_t read_kind(madi_vm_t *vm, struct op *o) {
    madi_obj_t *func = get_basic(MADI_OBJ(vm->exec_home->one), o->look), *owner, *half = MADI_OBJ(vm->exec_home->half);

    // Most of the time a sign is the same for all numbers, but a program can change that for one kind of them
    bool has_doubles = get_basic(half, o->look) == func;

    o->kind = MADI_BASIC_NONE;

    if (func != NULL && MADI_OBJ_IS_CFUNC(func)) {
        o->kind = MADI_CFUNC(func)->basic | (MADI_CFUNC(func)->is_update ? KIND_UPDATE : 0);

    } else if (func != NULL && MADI_OBJ_IS_LFUNC(func)) {
        madi_instr_t *first = get_steps(MADI_LFUNC(func)), *second = first != NULL ? first->next->next : NULL;
        madi_sig_t *sig = first != NULL ? VEC_AT_PTR(MADI_FUNC(func)->cf.sigs, 0) : NULL;

        if (first != NULL && !MADI_HAS_OPTION(second->opts, MADI_INSTR_HAS_MSG_ARGS) &&
            madi_sig_is_match(sig, MADI_OBJ(vm->exec_home->one))) {
            madi_obj_t *inner = get_basic(MADI_OBJ(vm->exec_home->one), first);
            struct madi_slot *slot = madi_obj_find_cached(vm->t_true, second, &owner);

            if (inner != NULL && MADI_OBJ_IS_CFUNC(inner) && !MADI_CFUNC(inner)->is_update && slot != NULL &&
                madi_obj_get_value_from_slot(owner, slot) == vm->t_false)
                o->kind = MADI_CFUNC(inner)->basic | KIND_NOT;

            has_doubles = has_doubles && madi_sig_is_match(sig, half) && get_basic(half, first) == inner;
        }
    }

    o->has_doubles = o->kind != MADI_BASIC_NONE && has_doubles;
    o->version = vm->lookup_version;
    return o->kind;
}

// The result often goes where one of the two is. So without one nothing changes there, since both are still needed
static inline bool do_ints(madi_vm_t *vm, uint8_t kind, val_t a, val_t b, val_t *res) {
    intptr_t r, x = (intptr_t)a, y = (intptr_t)b;

#define ANSWER(v) (*res = (val_t)((v) ? vm->t_true : vm->t_false), true)
    switch (kind) {
    case MADI_BASIC_ADD:
        if (__builtin_add_overflow(x, y - 1, &r))
            return false;

        *res = (val_t)r;
        return true;
    case MADI_BASIC_SUBTRACT:
        if (__builtin_sub_overflow(x, y - 1, &r))
            return false;

        *res = (val_t)r;
        return true;
    case MADI_BASIC_MULTIPLY:
        if (__builtin_mul_overflow(x - 1, y >> 1, &r))
            return false;

        *res = (val_t)r | 1;
        return true;
    case MADI_BASIC_MOD:
        if (y <= 1 || x < 0)
            return false;

        *res = MADI_FROM_INT(MADI_TO_INT(a) % MADI_TO_INT(b));
        return true;
    case MADI_BASIC_FLOOR_DIVIDE:
        if (y <= 1 || x < 0)
            return false;

        *res = MADI_FROM_INT(MADI_TO_INT(a) / MADI_TO_INT(b));
        return true;
    case MADI_BASIC_EQ:
        return ANSWER(x == y);
    case MADI_BASIC_LT:
        return ANSWER(x < y);
    case MADI_BASIC_GT:
        return ANSWER(x > y);
    case MADI_BASIC_EQ | KIND_NOT:
        return ANSWER(x != y);
    case MADI_BASIC_LT | KIND_NOT:
        return ANSWER(x >= y);
    case MADI_BASIC_GT | KIND_NOT:
        return ANSWER(x <= y);
    case MADI_BASIC_CMP:
        *res = MADI_FROM_INT((x > y) - (x < y));
        return true;
    default:
        return false;
    }
#undef ANSWER
}

static inline bool is_int(madi_vm_t *vm, madi_obj_t *v) {
    return v->o.view == vm->t_int->o.view && v->o.slots == NULL && v->o.mark.id == 0 &&
           MADI_FITS_INT(MADI_NUM(v)->data.i);
}

// The number or character itself, if there's no need for the object
static inline val_t get_direct(madi_vm_t *vm, madi_obj_t *v) {
    if (is_int(vm, v))
        return MADI_FROM_INT(MADI_NUM(v)->data.i);

    if (v->o.view == vm->t_char->o.view && v->o.slots == NULL && v->o.mark.id == 0)
        return MADI_FROM_CHAR(MADI_CHAR_DATA(v));

    return (val_t)v;
}

// Whether a type takes it, without asking the type
static inline bool is_direct_match(madi_vm_t *vm, val_t v, madi_obj_t *type) {
    return MADI_IS_INT(v) ? type == vm->t_num || type == vm->t_int : MADI_IS_CHAR(v) && type == vm->t_char;
}

// The number itself, which is the same for math
static inline val_t unbox(madi_vm_t *vm, val_t v) {
    return !MADI_IS_DIRECT(v) && is_int(vm, MADI_OBJ(v)) ? MADI_FROM_INT(MADI_NUM(MADI_OBJ(v))->data.i) : v;
}

static inline bool is_double(madi_vm_t *vm, val_t v) {
    return !MADI_IS_DIRECT(v) && MADI_OBJ(v)->o.view == vm->t_float->o.view && MADI_OBJ(v)->o.slots == NULL;
}

// Same with a decimal on at least one side
static bool do_doubles(madi_vm_t *vm, uint8_t kind, val_t a, val_t b, val_t *res) {
    if (is_double(vm, a) ? !MADI_IS_INT(b) && !is_double(vm, b) : !MADI_IS_INT(a) || !is_double(vm, b))
        return false;

    num_t x = MADI_IS_INT(a) ? num_from_int(MADI_TO_INT(a)) : MADI_NUM(MADI_OBJ(a))->data;
    num_t y = MADI_IS_INT(b) ? num_from_int(MADI_TO_INT(b)) : MADI_NUM(MADI_OBJ(b))->data;
    double left = num_to_double(x), right = num_to_double(y), result;

#define ANSWER(v) (*res = (val_t)((v) ? vm->t_true : vm->t_false), true)
    switch (kind) {
    case MADI_BASIC_ADD:
        result = left + right;
        break;
    case MADI_BASIC_SUBTRACT:
        result = left - right;
        break;
    case MADI_BASIC_MULTIPLY:
        result = left * right;
        break;
    case MADI_BASIC_DIVIDE:
        if (right == 0)
            return false;

        result = left / right;
        break;
    case MADI_BASIC_EQ:
        return ANSWER(num_cmp(x, y) == 0);
    case MADI_BASIC_LT:
        return ANSWER(num_cmp(x, y) == -1);
    case MADI_BASIC_GT:
        return ANSWER(num_cmp(x, y) == 1);
    case MADI_BASIC_EQ | KIND_NOT:
        return ANSWER(num_cmp(x, y) != 0);
    case MADI_BASIC_LT | KIND_NOT:
        return ANSWER(num_cmp(x, y) != -1);
    case MADI_BASIC_GT | KIND_NOT:
        return ANSWER(num_cmp(x, y) != 1);
    default:
        return false;
    }
#undef ANSWER

    *res = (val_t)madi_num_new_from_double(vm, result);
    return true;
}

static bool do_unboxed(madi_vm_t *vm, struct op *o, uint8_t kind, val_t a, val_t b, val_t *res) {
    a = unbox(vm, a);
    b = unbox(vm, b);
    return MADI_IS_INT(a) && MADI_IS_INT(b) ? do_ints(vm, kind, a, b, res)
                                            : o->has_doubles && do_doubles(vm, kind, a, b, res);
}

static inline val_t from_num(madi_vm_t *vm, num_t n) {
    return n.type == NUM_TYPE_INT && MADI_FITS_INT(n.i) ? MADI_FROM_INT(n.i) : (val_t)madi_num_new(vm, n);
}

// Same as do_basic, for anything plain
static bool do_plain(madi_vm_t *vm, struct op *o, val_t *a, val_t *b, bool is_update, val_t *res) {
    madi_obj_t *left = box(vm, a), *right = box(vm, b), *result = NULL;

    if (!is_plain(vm, left) || !is_plain(vm, right))
        return false;

    madi_obj_t *func = get_basic(left, o->look);
    num_t num;

    if (func == NULL)
        return false;

    if (MADI_OBJ_IS_LFUNC(func)) {
        *res = is_update ? 0 : (val_t)do_steps(vm, MADI_LFUNC(func), left, right, 0);
        return *res != 0;
    }

    if (!MADI_OBJ_IS_CFUNC(func) || MADI_CFUNC(func)->is_update != is_update ||
        !calc(vm, MADI_CFUNC(func)->basic, left, right, &num, &result))
        return false;

    *res = result != NULL ? (val_t)result : from_num(vm, num);
    return true;
}

// Whether something with this view can still fit other types than most others with it. That's so for the types
// themselves, and for what has a type in its slots
static inline bool is_special(madi_obj_t *v) {
    return MADI_OBJ_OWNS_VIEW(v) || (v->o.slots != NULL && v->o.slots->layout->type_at >= 0);
}

enum { ORDER_KNOWN = 8, ORDER_IS_BOOLEAN = 16 };

// Most signs for characters and texts are written in Madi, and only say which of the two comes first. This finds out
// what they say when the left one is less, the same and more, which are the lowest three bits. Returns 0 if it's
// something else
static int get_order(madi_vm_t *vm, struct op *o, bool is_text) {
    if (o->order_version != vm->lookup_version)
        o->orders[0] = o->orders[1] = 0;

    if (o->orders[is_text] == 0) {
        // Two that come after each other
        madi_obj_t *samples[2] = {
            is_text ? MADI_OBJ(madi_str_new_from_cstr(vm, "a")) : MADI_OBJ(madi_char_new(vm, 'a')),
            is_text ? MADI_OBJ(madi_str_new_from_cstr(vm, "b")) : MADI_OBJ(madi_char_new(vm, 'b'))};
        int order = ORDER_KNOWN | ORDER_IS_BOOLEAN;

        for (int i = 0; i < 3; i++) {
            val_t a = (val_t)samples[i == 2], b = (val_t)samples[i == 0], res;

            if (!do_plain(vm, o, &a, &b, false, &res) || (res != (val_t)vm->t_true && res != (val_t)vm->t_false)) {
                order = ORDER_KNOWN;
                break;
            }

            order |= (res == (val_t)vm->t_true) << i;
        }

        o->orders[is_text] = (uint8_t)order;
        o->order_version = vm->lookup_version;
    }

    return o->orders[is_text] & ORDER_IS_BOOLEAN ? o->orders[is_text] : 0;
}

static inline val_t get_answer(madi_vm_t *vm, int order, int cmp) {
    return (val_t)(order >> ((cmp > 0) - (cmp < 0) + 1) & 1 ? vm->t_true : vm->t_false);
}

// Gives the code of a character
static inline bool get_code(madi_vm_t *vm, val_t v, uint32_t *c) {
    if (MADI_IS_CHAR(v)) {
        *c = MADI_TO_CHAR(v);
        return true;
    }

    if (MADI_IS_INT(v) || MADI_OBJ(v)->o.view != vm->t_char->o.view || is_special(MADI_OBJ(v)))
        return false;

    *c = MADI_CHAR_DATA(MADI_OBJ(v));
    return true;
}

// Compares two characters or two texts
static inline bool do_order(madi_vm_t *vm, struct op *o, val_t a, val_t b, val_t *res) {
    bool is_text = !MADI_IS_DIRECT(a) && MADI_OBJ(a)->o.view == vm->t_str->o.view;
    int order, cmp;

    // Only the left one gets asked, so what else the right one has doesn't matter, such as the name of a constant
    if (is_text) {
        if (MADI_IS_DIRECT(b) || MADI_OBJ(b)->o.view != MADI_OBJ(a)->o.view || MADI_OBJ(a)->o.slots != NULL ||
            is_special(MADI_OBJ(b)) || (order = get_order(vm, o, true)) == 0)
            return false;

        cmp = vec_cmp(MADI_SEQ_DATA(MADI_OBJ(a)), MADI_SEQ_DATA(MADI_OBJ(b)));

    } else {
        uint32_t left, right;

        if (!get_code(vm, a, &left) || (!MADI_IS_DIRECT(a) && MADI_OBJ(a)->o.slots != NULL) ||
            !get_code(vm, b, &right) || (order = get_order(vm, o, false)) == 0)
            return false;

        cmp = (left > right) - (left < right);
    }

    *res = get_answer(vm, order, cmp);
    return true;
}

// Reads a variable or field that isn't a function. Numbers and characters are copied unless something gets sent to it
static inline val_t read_slot(madi_vm_t *vm, madi_obj_t *owner, struct madi_slot *slot, bool is_recv) {
    if (MADI_SLOT_GET_TYPE(slot) != MADI_SLOT_TYPE_CFIELD && !is_recv) {
        if (MADI_IS_DIRECT(slot->value.obj))
            return (val_t)slot->value.obj;

        return get_direct(vm, slot->value.obj);
    }

    return (val_t)madi_obj_get_value_from_slot(owner, slot);
}

// Where the variable is, if it's in the scope itself and was there the last time
static inline struct madi_slot *find_near(struct op *o, madi_instr_t *look, madi_scope_t *scope) {
    madi_slots_t *slots = scope->o.slots;

    if (slots == NULL || slots->layout != o->near ||
        (o->near->is_own && !madi_layout_is_name_at(o->near, o->near_at, look->v)))
        return NULL;

    struct madi_slot *slot = &slots->items[o->near_at];

    return MADI_SLOT_GET_TYPE(slot) != MADI_SLOT_TYPE_CFIELD ? slot : NULL;
}

static __attribute__((noinline)) struct madi_slot *
find_far(struct op *o, madi_instr_t *look, madi_scope_t *scope, madi_obj_t **owner) {
    struct madi_slot *slot = find_variable(scope, look, owner);

    if (look->place.depth == 1 && !look->place.is_outside) {
        o->near = look->place.at[0];
        o->near_at = look->place.index;
    }

    return slot;
}

static inline madi_obj_t *to_slot(madi_obj_t *owner, val_t v) {
    return MADI_IS_DIRECT(v) ? MADI_OBJ(v) : madi_obj_add_ref(owner, MADI_OBJ(v));
}

static inline madi_obj_t *to_item(madi_obj_t *list, val_t v) {
    if (!MADI_IS_DIRECT(v))
        return madi_obj_add_ref(list, MADI_OBJ(v));

    if (list->o.mark.no_direct)
        return madi_obj_new_from_direct(list, MADI_OBJ(v));

    list->o.mark.has_direct = true;
    return MADI_OBJ(v);
}

// If it's not frozen or out of reach
static inline bool is_changeable(madi_vm_t *vm, madi_obj_t *o) {
    return !o->o.mark.is_frozen && (o->o.slots == NULL || !o->o.slots->is_frozen) && o->o.made >= vm->exec_limit;
}

static inline bool is_answer(madi_vm_t *vm, val_t v) {
    return v == (val_t)vm->t_true || v == (val_t)vm->t_false;
}

// Changes a variable or field. Returns false if there's more to it
static bool store(madi_vm_t *vm, madi_obj_t *owner, struct madi_slot *slot, val_t *v) {
    if (MADI_SLOT_HAS_OPTION(slot, MADI_SLOT_OPTION_READONLY) || !is_changeable(vm, owner) ||
        (MADI_OBJ_IS_RECORD(owner) && madi_record_has_rules(owner)))
        return false;

    if (MADI_IS_DIRECT(*v) && MADI_SLOT_GET_TYPE(slot) != MADI_SLOT_TYPE_CFIELD &&
        (slot->check == vm->t_obj || is_direct_match(vm, *v, slot->check))) {
        slot->value.obj = MADI_OBJ(*v);
        return true;
    }

    box(vm, v);

    if (slot->check == vm->t_answer && is_answer(vm, *v) && MADI_SLOT_GET_TYPE(slot) != MADI_SLOT_TYPE_CFIELD &&
        !owner->o.slots->is_watched) {
        slot->value.obj = MADI_OBJ(*v);
        return true;
    }

    if (MADI_OBJ_IS_FUNC(MADI_OBJ(*v)) || (slot->check != NULL && MADI_OBJ_IS_LIMIT(slot->check)) ||
        (slot->check != vm->t_obj && !madi_check_fits(MADI_OBJ(*v), slot->check)))
        return false;

    // Same as setting it, if nothing has to know about it
    if (slot->check == vm->t_obj && MADI_SLOT_GET_TYPE(slot) != MADI_SLOT_TYPE_CFIELD && !owner->o.slots->is_watched)
        slot->value.obj = madi_obj_add_ref(owner, MADI_OBJ(*v));
    else
        madi_obj_set_value_on_slot(owner, slot, MADI_OBJ(*v));

    return true;
}

// Whether do_plain could do it
static bool is_maybe_basic(madi_obj_t *func) {
    if (MADI_OBJ_IS_LFUNC(func))
        return get_steps(MADI_LFUNC(func)) != NULL;

    return !MADI_OBJ_IS_CFUNC(func) || MADI_CFUNC(func)->basic != MADI_BASIC_NONE;
}

static inline struct madi_slot *find_slot(madi_vm_t *vm, struct op *o, madi_obj_t *recv, madi_obj_t **owner) {
    if (recv->o.slots != NULL) {
        madi_instr_t *look = o->look;

        // Most of the time it's a field that was in the same place before
        if (look->own == recv->o.slots->layout && look->own_index >= 0) {
            *owner = recv;
            return &recv->o.slots->items[look->own_index];
        }

        // Or something that its type has. Anything the layout says is the same for all objects that have it
        madi_layout_t *layout = recv->o.slots->layout;

        if (look->own == layout && layout->type_at >= 0) {
            struct madi_cache *cache = &look->cache;
            struct madi_slot *type = &recv->o.slots->items[layout->type_at];

            if (cache->version == vm->lookup_version && cache->view == recv->o.view && cache->type != NULL &&
                cache->type == type->value.obj && MADI_SLOT_GET_TYPE(type) == MADI_SLOT_TYPE_OBJ &&
                !MADI_OBJ_OWNS_VIEW(recv)) {
                *owner = cache->owner;
                return cache->slot;
            }
        }

        return madi_obj_find_cached(recv, look, owner);
    }

    if (o->view == recv->o.view && o->found_version == vm->lookup_version) {
        *owner = NULL;
        return o->slot;
    }

    struct madi_slot *slot = madi_obj_find_cached(recv, o->look, owner);

    o->view = recv->o.view;
    o->slot = slot;
    o->found_version = vm->lookup_version;
    o->is_size = o->is_at = false;
    o->is_method = slot == NULL || !is_maybe_basic(madi_obj_get_value_from_slot(*owner, slot));
    o->picked.slotv = NULL;
    return slot;
}

static bool takes_anything(madi_vm_t *vm, madi_lfunc_t *func) {
    vec_t *sigs = func->cf.sigs;

    func->any = 2;

    if (func->cf.bound != NULL || func->scope == NULL)
        return false;

    for (int i = 0; sigs != NULL && i < VEC_COUNT(sigs); i++) {
        madi_sig_t *sig = VEC_AT_PTR(sigs, i);

        if (sig == NULL || sig->parts != NULL || (sig->check != NULL && sig->check != vm->t_obj))
            return false;
    }

    func->any = 1;
    return true;
}

// Whether matching it can't run code. A function for a name with ? gets wrapped, so that it's checked too
static bool is_simple_sig(madi_vm_t *vm, madi_sig_t *sig) {
    if (sig->check != NULL && MADI_OBJ_IS_LIMIT(sig->check) && !madi_limit_is_simple(sig->check))
        return false;

    if (sig->parts != NULL)
        VEC_EACH_PTR(MADI_SEQ_DATA(sig->parts), i, part, {
            if (MADI_SIG(part)->check == vm->t_answer || !is_simple_sig(vm, part))
                return false;
        });

    return true;
}

static bool is_limit_free(vec_t *sigs, int argc, bool can_be_simple) {
    for (int i = 0; sigs != NULL && i < VEC_COUNT(sigs) && i < argc; i++) {
        madi_sig_t *sig = VEC_AT_PTR(sigs, i);

        if (sig != NULL && sig->check != NULL && MADI_OBJ_IS_LIMIT(sig->check) &&
            !(can_be_simple && madi_limit_is_simple(sig->check)))
            return false;
    }

    return true;
}

static madi_func_t *pick_any(madi_vm_t *vm, madi_func_t *func, val_t *args, int argc) {
    if (MADI_OBJ_IS_GFUNC(MADI_OBJ(func))) {
        VEC_EACH_PTR(MADI_GFUNC(func)->funcs, i, f, {
            madi_func_t *found = pick_any(vm, MADI_FUNC(f), args, argc);

            if (found != NULL || vm->exec_home->is_unsure)
                return found;
        });
        return NULL;
    }

    if (argc < func->cf.min_argc || argc > func->cf.max_argc ||
        (MADI_OBJ_IS_LFUNC(MADI_OBJ(func)) && MADI_LFUNC(func)->scope == NULL))
        return NULL;

    vec_t *sigs = func->cf.sigs;

    for (int i = 0; sigs != NULL && i < VEC_COUNT(sigs); i++) {
        madi_sig_t *sig = VEC_AT_PTR(sigs, i);

        if (sig == NULL || (sig->parts == NULL && (sig->check == NULL || sig->check == vm->t_obj)))
            continue;

        if (sig->parts == NULL && is_direct_match(vm, args[i], sig->check))
            continue;

        if ((sig->check == vm->t_answer && !is_answer(vm, args[i])) || !is_simple_sig(vm, sig)) {
            vm->exec_home->is_unsure = true;
            return NULL;
        }

        if (!madi_sig_is_match(sig, box(vm, &args[i])))
            return NULL;
    }

    return func;
}

// Returns the case that takes the arguments, or NULL if there's none or if it can't be said without running code
static madi_func_t *pick(madi_vm_t *vm, madi_func_t *func, val_t *args, int argc) {
    vm->exec_home->is_unsure = false;
    return pick_any(vm, func, args, argc);
}

static bool is_free_of_limits(madi_obj_t *func) {
    if (MADI_OBJ_IS_GFUNC(func)) {
        VEC_EACH_PTR(MADI_GFUNC(func)->funcs, i, f, if (!is_free_of_limits(f)) return false);
        return true;
    }

    return is_limit_free(MADI_FUNC(func)->cf.sigs, INT32_MAX, false);
}

// Such as text ++= 'more', which changes the text itself
static bool add_to_text(madi_vm_t *vm, struct op *o, val_t to, val_t more) {
    if (MADI_IS_DIRECT(to) || MADI_IS_INT(more) || MADI_OBJ(to)->o.slots != NULL ||
        (MADI_OBJ(to)->o.view != vm->t_str->o.view && MADI_OBJ(to)->o.view != vm->t_list->o.view))
        return false;

    madi_obj_t *other = box(vm, &more);

    if (!madi_obj_is_only_named(other) ||
        (other->o.view != MADI_OBJ(to)->o.view &&
         (other->o.view != vm->t_char->o.view || MADI_OBJ(to)->o.view == vm->t_list->o.view)))
        return false;

    if (o->concat == NULL || o->found_version != vm->lookup_version || o->view != MADI_OBJ(to)->o.view ||
        o->more != other->o.view || other->o.slots != NULL) {
        struct madi_lookup lookup;
        madi_obj_t *found = NULL, *name = o->look->v;

        madi_lookup_init(&lookup, MADI_OBJ(to), true, false);

        for (madi_obj_t *at = MADI_OBJ(to); at != NULL && found == NULL; at = madi_lookup_next(&lookup)) {
            struct madi_slot *slot = madi_obj_get_slot(at, name);
            madi_obj_t *func = slot != NULL ? madi_obj_get_value_from_slot(MADI_OBJ(to), slot) : NULL;

            if (func == NULL)
                continue;

            if (!MADI_OBJ_IS_CALLABLE(func))
                return false;

            // Whether one takes it could depend on what's in the text
            if (!is_free_of_limits(func))
                return false;

            found = MADI_OBJ(pick(vm, MADI_FUNC(func), &more, 1));
        }

        // So that a new case or method makes the version go up
        if (get_basic(MADI_OBJ(to), o->look) == NULL || found == NULL)
            return false;

        o->concat = found;
        o->view = MADI_OBJ(to)->o.view;
        o->more = other->o.slots == NULL ? other->o.view : NULL;
        o->found_version = vm->lookup_version;
    }

    return madi_seq_concat(MADI_OBJ(to), o->concat, other);
}

// Remembers which case of ? is for the value, if that only calls one of the blocks or nothing
static bool find_choice(madi_vm_t *vm, struct op *o, madi_obj_t *v, bool is_true) {
    madi_obj_t *owner, *slotv = get_basic(v, o->look);
    val_t blocks[2];
    int count = 0;

    if (slotv == NULL)
        return false;

    for (madi_instr_t *i = MADI_INSTR(o->msg->next->v); i != NULL; i = i->next)
        blocks[count++] = (val_t)i->v;

    // The one with all cases
    slotv = madi_obj_get_value_from_slot(v, madi_obj_find_cached(v, o->look, &owner));

    madi_func_t *func = pick(vm, MADI_FUNC(slotv), blocks, count);

    if (func == NULL || !MADI_OBJ_IS_LFUNC(MADI_OBJ(func)) || func->cf.bound != NULL)
        return false;

    if (!MADI_LFUNC(func)->is_relay_known)
        madi_lfunc_read_relay(MADI_LFUNC(func));

    if (MADI_LFUNC(func)->relay == MADI_RELAY_NONE || MADI_LFUNC(func)->is_retrying)
        return false;

    if (o->version != vm->lookup_version)
        o->choice[!is_true].func = NULL;

    o->version = vm->lookup_version;
    o->choice[is_true].slotv = slotv;
    o->choice[is_true].func = MADI_LFUNC(func);
    return true;
}

// Whether only the types of the arguments decide which case takes them, and not what they are
static bool is_by_type(madi_vm_t *vm, madi_func_t *func) {
    if (MADI_OBJ_IS_GFUNC(MADI_OBJ(func))) {
        VEC_EACH_PTR(MADI_GFUNC(func)->funcs, i, f, if (!is_by_type(vm, MADI_FUNC(f))) return false);
        return true;
    }

    vec_t *sigs = func->cf.sigs;

    for (int i = 0; sigs != NULL && i < VEC_COUNT(sigs); i++) {
        madi_sig_t *sig = VEC_AT_PTR(sigs, i);

        if (sig == NULL || sig->check == NULL)
            continue;

        if (sig->parts != NULL || MADI_OBJ_IS_LIMIT(sig->check) || sig->check == vm->t_true ||
            sig->check == vm->t_false || madi_sig_get_check(sig) != sig->check)
            return false;
    }

    return func->cf.bound == NULL;
}

static inline madi_view_t *get_type(madi_vm_t *vm, val_t v) {
    return MADI_IS_INT(v) ? vm->t_int->o.view : MADI_IS_CHAR(v) ? vm->t_char->o.view : MADI_OBJ(v)->o.view;
}

static inline bool was_picked(madi_vm_t *vm, struct op *o, madi_obj_t *slotv, val_t *args, int argc) {
    if (o->picked.slotv != slotv || o->picked.argc != argc || o->picked.version != vm->lookup_version)
        return false;

    for (int i = 0; i < argc; i++) {
        if (o->picked.types[i] != get_type(vm, args[i]) || (!MADI_IS_DIRECT(args[i]) && is_special(MADI_OBJ(args[i]))))
            return false;
    }

    return true;
}

// Only for methods of a type, since lookup_version doesn't go up when a variable gets another function
static void remember_pick(madi_vm_t *vm, struct op *o, madi_obj_t *slotv, madi_func_t *func, val_t *args, int argc) {
    if (argc > 3 || !is_by_type(vm, MADI_FUNC(slotv)))
        return;

    for (int i = 0; i < argc; i++) {
        if (!MADI_IS_DIRECT(args[i]) && is_special(MADI_OBJ(args[i])))
            return;
    }

    for (int i = 0; i < argc; i++)
        o->picked.types[i] = get_type(vm, args[i]);

    o->picked.slotv = slotv;
    o->picked.func = func;
    o->picked.argc = argc;
    o->picked.version = vm->lookup_version;
}

// Adds to a list without a call, if the steps of push! did nothing else the last time
static inline bool push_at_once(madi_vm_t *vm, madi_lfunc_t *code, struct madi_unit *u, madi_obj_t *recv, val_t *arg) {
    struct op *size = u->ops, *set = u->ops + 2, *self = u->ops + 4;

    if (recv == NULL || recv->o.view != vm->t_list->o.view || recv->o.slots != NULL || !is_changeable(vm, recv) ||
        madi_list_get_hold(recv) != NULL || code->scope->origin != MADI_ORIGIN_BASICS)
        return false;

    if (!size->is_size || size->view != recv->o.view || size->found_version != vm->lookup_version || !self->is_self ||
        self->version != vm->lookup_version || (self->bit & vm->shadows) != 0)
        return false;

    if (set->picked.slotv == NULL || set->picked.version != vm->lookup_version || set->view != recv->o.view ||
        set->found_version != vm->lookup_version || set->picked.argc != 2 || !MADI_OBJ_IS_CFUNC(set->picked.func) ||
        MADI_CFUNC(set->picked.func)->cfunc.v2 != (madi_cfunc_v2_t *)madi_list_set ||
        set->picked.types[1] != get_type(vm, *arg) || (!MADI_IS_DIRECT(*arg) && MADI_OBJ(*arg)->o.slots != NULL))
        return false;

    vec_ptr_push(MADI_SEQ_RAW_DATA(recv), to_item(recv, *arg));
    return true;
}

// Looks further up when the first function with the name doesn't take the arguments, such as the - of numbers when
// there are none, which only Object has
static madi_func_t *
pick_further(madi_vm_t *vm, struct op *o, madi_obj_t *recv, madi_obj_t **slotv, val_t *args, int argc) {
    struct madi_lookup lookup;
    uint32_t hash = madi_obj_hash_code(o->look->v);
    madi_func_t *found = NULL;

    // Those of a type can say more about what's missing
    if (vm->exec_home->is_unsure || MADI_OBJ_IS_SCOPE(recv) || is_name(o->look->v, "init!"))
        return NULL;

    madi_lookup_init(&lookup, recv, true, false);

    for (madi_obj_t *at = recv; at != NULL && found == NULL; at = madi_lookup_next(&lookup)) {
        struct madi_slot *slot = at->o.slots != NULL ? madi_slots_get(at->o.slots, o->look->v, hash) : NULL;

        if (slot == NULL)
            continue;

        madi_obj_t *func = madi_obj_get_value_from_slot(recv, slot);

        if (!MADI_OBJ_IS_CALLABLE(func))
            return NULL;

        found = pick(vm, MADI_FUNC(func), args, argc);

        if (vm->exec_home->is_unsure)
            return NULL;

        *slotv = func;
    }

    return found;
}

// Same for a character of a text. Goes on after the sign if the next steps only compare it to one that's in the code
static inline struct op *get_char(madi_vm_t *vm, struct op *o, madi_obj_t *recv, val_t at, val_t *res) {
    madi_obj_t *owner;

    if (recv->o.view != vm->t_str->o.view || recv->o.slots != NULL)
        return NULL;

    if (o->view != recv->o.view || o->found_version != vm->lookup_version) {
        find_slot(vm, o, recv, &owner);

        madi_obj_t *func = get_basic(recv, o->look);

        o->is_at = func != NULL && MADI_OBJ_IS_CFUNC(func) && MADI_CFUNC(func)->basic == MADI_BASIC_AT;
    }

    vec_t *text = MADI_SEQ_RAW_DATA(recv);
    intptr_t i = MADI_TO_INT(at);

    if (!o->is_at || i < 0 || i >= text->length)
        return NULL;

    uint32_t c = *(uint8_t *)VEC_AT(text, i);

    // A byte is only a character if none of the others need more than one
    if (c >= 0x80 || text_length(text) != text->length) {
        if (!text_get(text, (int)i, &c))
            return NULL;
    }

    if (o[1].code == OP_CHAR && o[2].code == OP_BIN) {
        int order = get_order(vm, &o[2], false);

        if (order != 0) {
            uint32_t other = MADI_TO_CHAR(o[1].k);

            *res = get_answer(vm, order, (c > other) - (c < other));
            return o + 3;
        }
    }

    *res = MADI_FROM_CHAR(c);
    return o + 1;
}

// Finds the call that return ends from inside of a block that was given to others, such as each. Returns NULL if it's
// not one of these, or if the result doesn't fit
// A return can't leave the value of a field
static bool is_in_field(struct frame *f, struct op *o) {
    if (f->unit->has_records) {
        for (int i = o->ctx; i >= 0; i = f->unit->ctxs[i].parent) {
            if (f->unit->ctxs[i].type == CTX_FIELD)
                return true;
        }
    }

    return false;
}

static struct frame *find_home_frame(madi_vm_t *vm, struct frame *frames, struct frame *f, val_t *v) {
    madi_scope_t *at = f->scope != NULL ? f->scope : f->code->scope;

    // Blocks with a scope of their own have no function here
    while (at != NULL && (at->func == NULL || !MADI_HAS_OPTION(MADI_FUNC(at->func)->cf.opts, MADI_FUNC_IS_ASSIGNED)))
        at = at->parent;

    if (at == NULL || at->is_finished || at->has_started || at->unbound != NULL)
        return NULL;

    for (struct frame *i = f - 1; i >= frames; i--) {
        // Where the call is that this one waits for
        if (is_in_field(i, i->pc))
            return NULL;

        if (i->scope != at)
            continue;

        if (at->result != NULL && (MADI_OBJ_IS_LIMIT(at->result) || !madi_func_is_match(box(vm, v), at->result)))
            return NULL;

        return i;
    }

    return NULL;
}

// If it's what at gives for a list, which goes without a call
static inline bool get_item(madi_vm_t *vm, struct op *o, madi_obj_t *recv, val_t at, val_t *res) {
    madi_obj_t *owner;

    if (!MADI_IS_INT(at) || recv->o.view != vm->t_list->o.view || recv->o.slots != NULL)
        return false;

    if (o->view != recv->o.view || o->found_version != vm->lookup_version) {
        find_slot(vm, o, recv, &owner);

        madi_obj_t *func = get_basic(recv, o->look);

        o->is_at = func != NULL && MADI_OBJ_IS_CFUNC(func) && MADI_CFUNC(func)->basic == MADI_BASIC_AT;
    }

    intptr_t i = MADI_TO_INT(at);

    if (!o->is_at || i < 0 || i > INT32_MAX)
        return false;

    madi_obj_t *v = i < VEC_COUNT(MADI_SEQ_RAW_DATA(recv)) ? VEC_AT_PTR(MADI_SEQ_RAW_DATA(recv), i) : vm->t_nil;

    if (MADI_IS_DIRECT(v)) {
        // Something gets sent to it, which could also ask which object it is
        if (o->is_recv)
            vec_ptr_set(MADI_SEQ_RAW_DATA(recv), (int)i, v = madi_obj_new_from_direct(recv, v));

        *res = (val_t)v;
        return true;
    }

    *res = !o->is_recv ? get_direct(vm, v) : (val_t)v;
    return true;
}

static bool can_set(madi_obj_t *o, madi_obj_t *name, madi_obj_t *v) {
    if (madi_obj_is_frozen(o) || madi_obj_is_out_of_reach(o) || MADI_OBJ_IS_DECLARED(o))
        return false;

    struct madi_slot *slot = madi_obj_get_slot(o, name);

    if (slot == NULL)
        return !MADI_OBJ_IS_INSTANCE(o);

    return !MADI_OBJ_IS_LIMIT(slot->check) && madi_check_fits(v, slot->check);
}

// Gives a new object all of its fields at once, if the last one that the function ran for had the same names before
static inline bool add_fields(madi_vm_t *vm, madi_lfunc_t *code, madi_obj_t *recv, val_t *args) {
    madi_slots_t *slots = recv->o.slots;

    if (slots == NULL || code->fields_before != slots->layout || slots->capacity < code->fields_after->count ||
        slots->is_frozen || slots->is_watched || slots->refc > 1 || recv->o.mark.is_frozen || recv->o.mark.is_watched ||
        madi_obj_is_out_of_reach(recv) || MADI_OBJ_IS_RECORD(recv) || MADI_OBJ_IS_SCOPE(recv))
        return false;

    vec_t *sigs = code->cf.sigs;
    struct madi_slot *slot = slots->items + slots->layout->count;

    for (int i = 0; i < VEC_COUNT(sigs); i++) {
        if (!((madi_sig_t *)VEC_AT_PTR(sigs, i))->is_self)
            continue;

        *slot++ = (struct madi_slot){.check = vm->t_obj, .value.obj = to_slot(recv, args[i])};
    }

    slots->layout = code->fields_after;
    return true;
}

// For arguments like .x. Returns false without having changed anything if there's more to them
static bool set_fields(madi_vm_t *vm, madi_lfunc_t *code, madi_obj_t *recv, val_t *args) {
    vec_t *sigs = code->cf.sigs;

    if (sigs == NULL)
        return true;

    if (add_fields(vm, code, recv, args))
        return true;

    madi_layout_t *before = recv->o.slots != NULL ? recv->o.slots->layout : NULL;
    bool is_simple = true;
    int added = 0;

    for (int i = 0; i < VEC_COUNT(sigs); i++) {
        madi_sig_t *sig = VEC_AT_PTR(sigs, i);

        if (sig == NULL || sig->parts != NULL ||
            (sig->is_self && !can_set(recv, MADI_OBJ(sig->name), box(vm, &args[i]))))
            return false;
    }

    for (int i = 0; i < VEC_COUNT(sigs); i++) {
        madi_sig_t *sig = VEC_AT_PTR(sigs, i);

        if (sig->is_self)
            madi_obj_set_slot(recv, MADI_OBJ(sig->name), madi_sig_get_check(sig), MADI_OBJ(args[i]));

        if (sig->is_self) {
            uint32_t first = vec_str_get(MADI_SEQ_DATA(sig->name), 0);

            added++;
            is_simple =
                is_simple && first != '_' && (first < 'A' || first > 'Z') && madi_sig_get_check(sig) == vm->t_obj;
        }
    }

    // If all of them were new, the next object can get them at once
    if (is_simple && added > 0 && before != NULL && !before->is_own && !recv->o.slots->layout->is_own &&
        recv->o.slots->layout->count == before->count + added && !MADI_OBJ_IS_SCOPE(recv) &&
        !MADI_OBJ_IS_RECORD(recv)) {
        code->fields_before = before;
        code->fields_after = recv->o.slots->layout;
    }

    return true;
}

static madi_scope_t *leave_with(struct madi_exec *x, struct frame *f, struct op *pc, val_t *sp, enum state state) {
    f->pc = pc;
    x->f = f;
    x->sp = sp;
    x->state = state;
    return leave_exec(x);
}

// Same as madi_scope_enter, for one without a scope
static inline void
enter_frame(madi_vm_t *vm, struct frame *from, struct frame *to, madi_scope_t *home, madi_func_t *func) {
    to->made = vm->moment;
    to->origin = home->origin;

    if (!MADI_HAS_OPTION(func->cf.opts, MADI_FUNC_IS_ASSIGNED | MADI_FUNC_IS_ASKING)) {
        to->limit = home->limit;
        to->promise = home->promise;
        to->is_condition = home->is_condition;
        return;
    }

    to->limit = to->origin == MADI_ORIGIN_LIBRARY ? 0 : from->limit;
    to->promise = from->promise;
    to->is_condition = from->is_condition;

    if (to->origin != MADI_ORIGIN_PROGRAM)
        return;

    if (MADI_HAS_OPTION(func->cf.opts, MADI_FUNC_IS_ASKING)) {
        to->promise = to->made = ++vm->moment;
        to->is_condition = false;
    }

    to->limit = to->promise;

    // Also when whoever loaded the file calls it
    if (to->limit == 0 && home->world != NULL && home->world->is_file) {
        to->limit = 1;
    }
}

static madi_scope_t *exec(madi_vm_t *vm, madi_scope_t *entry, struct madi_unit *unit, int start) {
    struct madi_exec_home *home = vm->exec_home;

    if (home->stack == NULL) {
        home->stack = resize(NULL, sizeof(val_t) * EXEC_STACK);
        home->frames = resize(NULL, sizeof(struct frame) * EXEC_FRAMES);
    }

    struct madi_exec x = {.vm = vm, .frames = home->frames, .stack = home->stack, .entry = entry};
    struct frame *f = x.frames, *frames_end = f + EXEC_FRAMES - 2;
    val_t *sp = x.stack + unit->reg_count, *stack_end = x.stack + EXEC_STACK;
    struct op *o = unit->ops + start;
    madi_gc_t *gc = vm->gc;
    madi_scope_t *args_scope = home->args;
    madi_obj_t *recv, *slotv, *owner;
    madi_func_t *func;
    struct madi_slot *slot;
    val_t v, *regs;
    madi_lfunc_t *relay;
    bool is_true;
    int argc, at;

    *f = (struct frame){.unit = unit,
                        .base = x.stack,
                        .ret = x.stack,
                        .scope = entry,
                        .cur = entry,
                        .near = entry,
                        .self = entry->self,
                        .pc = o,
                        .limit = entry->limit,
                        .promise = entry->promise,
                        .made = entry->o.made,
                        .origin = entry->origin,
                        .is_condition = entry->is_condition};
    vm->exec_limit = f->limit;
    x.f = f;
    x.sp = sp;
    regs = f->base;
    vm->exec = &x;

    // Those of blocks. Something can look at them before the block starts
    for (int i = 0; i < unit->reg_count; i++)
        regs[i] = 0;

#define LEAVE(st) return leave_with(&x, f, o, sp, (st))
#define NEXT \
    { \
        o++; \
        continue; \
    }
// If what the name stands for is what it was the last time
#define KNOWN(o) ((o)->version == vm->lookup_version && (o)->bit & ~vm->shadows)
#define SYNC(st) (f->pc = o, x.f = f, x.sp = sp, x.state = (st))
#define COLLECT \
    if (gc->new_values > gc->max_new_values) { \
        SYNC(STATE_BEFORE); \
        vm->current_scope = f->near; \
        if (gc->is_running) \
            madi_gc_collect(gc); \
        vm->objects_made += (int64_t)gc->new_values; \
        gc->new_values = 0; \
    }

    for (;;) {
        switch (o->code) {
        case OP_LEAVE:
            LEAVE(STATE_BEFORE);

        case OP_SEND_SLOW:
            LEAVE(STATE_SENDING);

        case OP_POP:
            sp--;
            NEXT;

        case OP_COPY:
            regs[o->a] = regs[o->b];
            NEXT;

        case OP_INT:
            *sp++ = o->k;
            NEXT;

        case OP_CHAR:
            if (o[1].code == OP_BIN && !MADI_IS_INT(sp[-1]) && do_order(vm, &o[1], sp[-1], o->k, &v)) {
                sp[-1] = v;
                o += 2;
                continue;
            }

            *sp++ = o->k;
            NEXT;

        case OP_CLONE:
            // Math doesn't need its own copy of the number
            if (o[1].code == OP_BIN && o[1].version == vm->lookup_version && o[1].has_doubles &&
                is_double(vm, (val_t)o->msg->v) && do_doubles(vm, o[1].kind, sp[-1], (val_t)o->msg->v, &v)) {
                sp[-1] = v;
                o += 2;
                COLLECT;
                continue;
            }

            // Nothing can see the copy of what's only compared
            if (o[1].code == OP_BIN && !MADI_IS_DIRECT(sp[-1]) && do_order(vm, &o[1], sp[-1], (val_t)o->msg->v, &v)) {
                sp[-1] = v;
                o += 2;
                continue;
            }

            *sp++ = (val_t)madi_obj_clone(o->msg->v);
            NEXT;

        case OP_FUNC: {
            madi_lfunc_t *code;

            // Its types can be calls such as list_of(Integer)
            if (!MADI_HAS_OPTION(MADI_FUNC(o->msg->v)->cf.opts, MADI_FUNC_IS_READY) &&
                (MADI_FUNC(o->msg->v)->cf.sig_def != NULL || MADI_FUNC(o->msg->v)->cf.result_def != NULL))
                LEAVE(STATE_BEFORE);

            SYNC(STATE_BEFORE);
            vm->current_scope = f->cur;
            code = madi_lfunc_new_from_code(MADI_LFUNC(o->msg->v));

            if (x.left != NULL) {
                home->args = args_scope;
                return x.left;
            }

            code->scope = MADI_SCOPE(madi_obj_add_ref(MADI_OBJ(code), MADI_OBJ(f->cur)));

            if (!MADI_HAS_OPTION(MADI_FUNC(o->msg->v)->cf.opts, MADI_FUNC_IS_CHECKED)) {
                madi_record_check_func(code);
                MADI_SET_OPTION(MADI_FUNC(o->msg->v)->cf.opts, MADI_FUNC_IS_CHECKED);

                if (x.left != NULL) {
                    home->args = args_scope;
                    return x.left;
                }
            }

            *sp++ = (val_t)code;
            NEXT;
        }

        case OP_REG_INT_BIN:
            v = regs[o->a];

            if (MADI_IS_INT(v) && o[2].version == vm->lookup_version && do_ints(vm, o[2].kind, v, o[2].k, sp)) {
                sp++;
                o += 3;
                continue;
            }

            goto reg;

        case OP_INT_BIN:
            v = sp[-1];

            if (MADI_IS_INT(v) && o[1].version == vm->lookup_version && do_ints(vm, o[1].kind, v, o[1].k, &sp[-1])) {
                o += 2;
                continue;
            }

            *sp++ = o->k;
            NEXT;

        case OP_REG_BIN:
            v = regs[o->a];

            if (MADI_IS_INT(v) && MADI_IS_INT(sp[-1]) && o[1].version == vm->lookup_version &&
                do_ints(vm, o[1].kind, sp[-1], v, &sp[-1])) {
                o += 2;
                continue;
            }

            // Falls through
        case OP_REG:
        reg:
            v = regs[o->a];

            for (int r = o->a; v == 0;) {
                r = find_reg(f->unit, o->ctx, o->msg->v, r);

                if (r < 0)
                    break;

                v = regs[r];
            }

            if (v != 0) {
                if (o->is_recv && MADI_IS_DIRECT(v) && regs[o->a] == v)
                    v = (val_t)box(vm, &regs[o->a]);

                *sp++ = v;
                NEXT;
            }

            goto name;

        case OP_NAMES_BIN: {
            struct madi_slot *left = find_near(o, o->look, f->cur), *right = find_near(&o[1], o[1].look, f->cur);

            if (left == NULL || right == NULL || o[2].version != vm->lookup_version)
                goto name;

            val_t a = (val_t)left->value.obj, b = (val_t)right->value.obj;

            if (MADI_IS_INT(a)) {
                if (!MADI_IS_INT(b) || !do_ints(vm, o[2].kind, a, b, sp))
                    goto name;

                sp++;
                o += 3;
                continue;
            }

            if (!MADI_IS_INT(b) || MADI_IS_CHAR(a))
                goto name;

            struct op *next = get_char(vm, &o[2], MADI_OBJ(a), b, sp);

            if (next == NULL) {
                if (!get_item(vm, &o[2], MADI_OBJ(a), b, sp))
                    goto name;

                next = o + 3;
            }

            sp++;
            o = next;
            continue;
        }

        case OP_NAME_INT_BIN:
            slot = find_near(o, o->look, f->cur);

            if (slot != NULL && MADI_IS_INT(slot->value.obj) && o[2].version == vm->lookup_version &&
                do_ints(vm, o[2].kind, (val_t)slot->value.obj, o[1].k, sp)) {
                sp++;
                o += 3;
                continue;
            }

            goto name;

        case OP_NAME_INT_UPD:
            slot = find_near(o, o->look, f->cur);

            if (slot != NULL && MADI_IS_INT(slot->value.obj) && o[2].version == vm->lookup_version &&
                o[2].kind & KIND_UPDATE && do_ints(vm, o[2].kind & ~KIND_UPDATE, (val_t)slot->value.obj, o[1].k, &v) &&
                (slot = find_near(&o[2], o[2].name, f->cur)) != NULL && store(vm, MADI_OBJ(f->cur), slot, &v)) {
                if (o[3].code == OP_POP) {
                    o += 4;
                    continue;
                }

                *sp++ = v;
                o += 3;
                continue;
            }

            goto name;

        case OP_NAME_BIN:
            slot = find_near(o, o->look, f->cur);

            if (slot != NULL && MADI_IS_DIRECT(slot->value.obj) && o[1].version == vm->lookup_version) {
                v = (val_t)slot->value.obj;

                if (MADI_IS_INT(v) ? MADI_IS_INT(sp[-1]) && do_ints(vm, o[1].kind, sp[-1], v, &sp[-1])
                                   : MADI_IS_CHAR(sp[-1]) && do_order(vm, &o[1], sp[-1], v, &sp[-1])) {
                    o += 2;
                    continue;
                }
            }

            // Falls through
        case OP_NAME:
        name:
            slot = find_near(o, o->look, f->cur);
            owner = MADI_OBJ(f->cur);

            if (slot != NULL) {
                if (MADI_IS_DIRECT(slot->value.obj) && !o->is_recv) {
                    *sp++ = (val_t)slot->value.obj;
                    NEXT;
                }

                goto found;
            }

            if (o->is_self && KNOWN(o)) {
                *sp++ = f->self != NULL ? (val_t)f->self : (val_t)vm->t_nil;
                NEXT;
            }

            slot = find_far(o, o->look, f->cur, &owner);

            if (slot == NULL)
                LEAVE(STATE_BEFORE);

        found:
            v = read_slot(vm, owner, slot, o->is_recv);

            if (MADI_IS_DIRECT(v) || !MADI_OBJ_IS_CALLABLE(MADI_OBJ(v)) ||
                MADI_HAS_OPTION(o->msg->opts, MADI_INSTR_IS_GET) ||
                !MADI_SLOT_HAS_OPTION(slot, MADI_SLOT_OPTION_AUTOSEND)) {
                *sp++ = v;
                NEXT;
            }

            slotv = MADI_OBJ(v);

            if (o->is_open)
                LEAVE(STATE_BEFORE);

            if (madi_scope_is_self(slotv)) {
                o->is_self = true;
                o->version = vm->lookup_version;
                *sp++ = f->self != NULL ? (val_t)f->self : (val_t)vm->t_nil;
                NEXT;
            }

            recv = NULL;
            argc = 0;
            goto call;

        case OP_FIELD:
            recv = f->self != NULL ? f->self : vm->t_nil;
            if (o->is_size && o->view == recv->o.view && o->found_version == vm->lookup_version &&
                recv->o.slots == NULL) {

                *sp++ = MADI_FROM_INT(madi_seq_size(MADI_SEQ_RAW_DATA(recv)));
                NEXT;
            }

            slot = find_slot(vm, o, recv, &owner);

            if (slot == NULL || (o->is_open && owner != recv))
                LEAVE(STATE_BEFORE);

            v = read_slot(vm, recv, slot, o->is_recv);

            if (MADI_IS_DIRECT(v) || !MADI_OBJ_IS_CALLABLE(MADI_OBJ(v)) ||
                !MADI_SLOT_HAS_OPTION(slot, MADI_SLOT_OPTION_AUTOSEND)) {
                *sp++ = v;
                NEXT;
            }

            slotv = MADI_OBJ(v);

            if (o->is_open)
                LEAVE(STATE_BEFORE);

            if (is_size(vm, recv, slot)) {
                o->is_size = recv->o.slots == NULL;
                *sp++ = MADI_FROM_INT(madi_seq_size(MADI_SEQ_RAW_DATA(recv)));
                NEXT;
            }

            argc = 0;
            goto call;

        case OP_SEND0:
            recv = box(vm, &sp[-1]);
            if (o->is_size && o->view == recv->o.view && o->found_version == vm->lookup_version &&
                recv->o.slots == NULL) {
                sp[-1] = MADI_FROM_INT(madi_seq_size(MADI_SEQ_RAW_DATA(recv)));
                NEXT;
            }

            slot = find_slot(vm, o, recv, &owner);

            if (slot == NULL)
                LEAVE(STATE_BEFORE);

            v = read_slot(vm, recv, slot, o->is_recv);

            if (MADI_IS_DIRECT(v) || !MADI_OBJ_IS_CALLABLE(MADI_OBJ(v)) ||
                !MADI_SLOT_HAS_OPTION(slot, MADI_SLOT_OPTION_AUTOSEND)) {
                sp[-1] = v;
                NEXT;
            }

            slotv = MADI_OBJ(v);

            if (is_size(vm, recv, slot)) {
                o->is_size = recv->o.slots == NULL;
                sp[-1] = MADI_FROM_INT(madi_seq_size(MADI_SEQ_RAW_DATA(recv)));
                NEXT;
            }

            argc = 0;
            goto call;

        case OP_SPLAT:
            recv = box(vm, &sp[-1]);
            slot = find_slot(vm, o, recv, &owner);
            slotv = slot != NULL ? madi_obj_get_value_from_slot(recv, slot) : NULL;

            if (slotv == NULL || !MADI_OBJ_IS_CFUNC(slotv) ||
                MADI_CFUNC(slotv)->cfunc.madi != (madi_cfunc_madi_t *)madi_list_flatten ||
                MADI_FUNC(slotv)->cf.bound != NULL || !madi_obj_has_data_of(recv, vm->t_list) ||
                VEC_COUNT(MADI_SEQ_RAW_DATA(recv)) > 1000)
                LEAVE(STATE_BEFORE);

            sp--;

            if (VEC_IS_INIT(MADI_SEQ_RAW_DATA(recv)))
                VEC_EACH_PTR(MADI_SEQ_RAW_DATA(recv), i, item, *sp++ = (val_t)item);

            NEXT;

        case OP_LIST: {
            val_t *from = f->base + f->unit->reg_count + o->a;
            madi_list_t *list = madi_list_new(vm);

            for (val_t *i = from; i < sp; i++)
                vec_ptr_push(MADI_SEQ_RAW_DATA(list), to_item(MADI_OBJ(list), *i));

            sp = from;
            *sp++ = (val_t)list;
            NEXT;
        }

        case OP_BIN:
            if (o->version != vm->lookup_version)
                read_kind(vm, o);

            if (MADI_IS_INT(sp[-1]) && MADI_IS_INT(sp[-2]) && do_ints(vm, o->kind, sp[-2], sp[-1], &sp[-2])) {
                sp--;
                NEXT;
            }

            if (o->has_doubles && do_doubles(vm, o->kind, sp[-2], sp[-1], &v)) {
                sp--;
                sp[-1] = v;
                NEXT;
            }

            if (!MADI_IS_DIRECT(sp[-2]) && MADI_OBJ(sp[-2])->o.view == vm->t_list->o.view &&
                get_item(vm, o, MADI_OBJ(sp[-2]), sp[-1], &v)) {
                sp--;
                sp[-1] = v;
                NEXT;
            }

            if (!MADI_IS_INT(sp[-2])) {
                struct op *next = NULL;

                if (!MADI_IS_INT(sp[-1]))
                    next = do_order(vm, o, sp[-2], sp[-1], &v) ? o + 1 : NULL;
                else if (!MADI_IS_CHAR(sp[-2]))
                    next = get_char(vm, o, MADI_OBJ(sp[-2]), sp[-1], &v);

                if (next != NULL) {
                    sp--;
                    sp[-1] = v;
                    o = next;
                    COLLECT;
                    continue;
                }
            }

            // Such as push!, if it was one the last time
            if (o->is_method && !MADI_IS_DIRECT(sp[-2]) && o->view == MADI_OBJ(sp[-2])->o.view &&
                MADI_OBJ(sp[-2])->o.slots == NULL && o->found_version == vm->lookup_version) {
                // What follows calls it

            } else if ((o->kind != MADI_BASIC_NONE && do_unboxed(vm, o, o->kind, sp[-2], sp[-1], &v)) ||
                       do_plain(vm, o, &sp[-2], &sp[-1], false, &v)) {
                sp--;
                sp[-1] = v;
                NEXT;
            }

            // Falls through
        case OP_CALL:
            argc = o->is_open ? (int)(sp - (f->base + f->unit->reg_count + f->unit->ctxs[o->args].height)) : o->a;
            recv = box(vm, &sp[-argc - 1]);
            slot = find_slot(vm, o, recv, &owner);
            goto call_slot;

        case OP_CALL_SELF:
            argc = o->is_open ? (int)(sp - (f->base + f->unit->reg_count + f->unit->ctxs[o->args].height)) : o->a;
            recv = f->self != NULL ? f->self : vm->t_nil;

            if (argc == 1 && MADI_IS_INT(sp[-1]) && get_item(vm, o, recv, sp[-1], &sp[-1]))
                NEXT;

            if (argc == 1 && MADI_IS_INT(sp[-1])) {
                struct op *next = get_char(vm, o, recv, sp[-1], &v);

                if (next != NULL) {
                    sp[-1] = v;
                    o = next;
                    continue;
                }
            }

            slot = find_slot(vm, o, recv, &owner);
            goto call_slot;

        case OP_RECORD:
            slot = find_near(o, o->look, f->cur);
            owner = MADI_OBJ(f->cur);

            if (slot == NULL)
                slot = find_far(o, o->look, f->cur, &owner);

            if (slot == NULL || vm->has_calls)
                LEAVE(STATE_BEFORE);

            slotv = madi_obj_get_value_from_slot(owner, slot);

            if ((o->maker->type != slotv || o->maker->version != vm->lookup_version) &&
                !madi_maker_update(o->maker, slotv, MADI_LFUNC(MADI_INSTR(o->msg->next->v)->v)))
                LEAVE(STATE_BEFORE);

            *sp++ = (val_t)slotv;
            NEXT;

        case OP_GIVE: {
            struct madi_maker *maker = f->unit->ops[o->b].maker;

            // Something in the value can have changed it
            if (maker->type != MADI_OBJ(sp[-o->a - 2]) || maker->version != vm->lookup_version || vm->has_calls)
                LEAVE(STATE_SENDING);

            madi_obj_t *check = maker->slots->items[o->a].check;

            if (check != vm->t_obj && !is_direct_match(vm, sp[-1], check) && !madi_check_fits(box(vm, &sp[-1]), check))
                LEAVE(STATE_SENDING);

            NEXT;
        }

        case OP_MAKE: {
            struct madi_maker *maker = f->unit->ops[o->b].maker;
            madi_obj_t *record = madi_maker_make(maker);

            sp -= o->a;

            for (int i = 0; i < o->a; i++)
                record->o.slots->items[i].value.obj = to_slot(record, sp[i]);

            madi_maker_finish(maker, record);
            sp[-1] = (val_t)record;
            COLLECT;
            NEXT;
        }

        case OP_CALL_NAME:
            argc = o->is_open ? (int)(sp - (f->base + f->unit->reg_count + f->unit->ctxs[o->args].height)) : o->a;
            recv = NULL;

            if (o->b >= 0) {
                int r = o->b;

                while (r >= 0 && regs[r] == 0)
                    r = find_reg(f->unit, o->ctx, o->msg->v, r);

                if (r >= 0) {
                    slotv = box(vm, &regs[r]);

                    if (!MADI_OBJ_IS_CALLABLE(slotv))
                        LEAVE(STATE_SENDING);

                    goto call;
                }
            }

            slot = find_variable(f->cur, o->look, &owner);
            goto call_slot;

        call_slot:
            if (slot == NULL)
                LEAVE(STATE_SENDING);

            slotv = madi_obj_get_value_from_slot(recv != NULL ? recv : owner, slot);

            if (!MADI_OBJ_IS_CALLABLE(slotv))
                LEAVE(STATE_SENDING);

        // The arguments are on the stack, and before them what it's for. That's NULL for a name alone
        call: {
            enum state slow = o->args >= 0 ? STATE_SENDING : STATE_BEFORE;
            val_t *args = sp - argc;

            func = MADI_FUNC(slotv);

            if (argc == 0 && MADI_OBJ_IS_CFUNC(slotv) && func->cf.min_argc == 0 && func->cf.bound == NULL) {
                // There's nothing to check

            } else if (!MADI_OBJ_IS_LFUNC(slotv) || argc < func->cf.min_argc || argc > func->cf.max_argc ||
                       !(MADI_LFUNC(slotv)->any == 1 ||
                         (MADI_LFUNC(slotv)->any == 0 && takes_anything(vm, MADI_LFUNC(slotv))))) {
                if (was_picked(vm, o, slotv, args, argc)) {
                    func = o->picked.func;

                } else {
                    func = pick(vm, func, args, argc);

                    bool is_further = func == NULL && recv != NULL;

                    if (is_further)
                        func = pick_further(vm, o, recv, &slotv, args, argc);

                    if (func == NULL || func->cf.bound != NULL || !is_limit_free(func->cf.sigs, argc, true))
                        LEAVE(slow);

                    if (!is_further && recv != NULL &&
                        (recv->o.slots == NULL || (owner != recv && !MADI_OBJ_IS_SCOPE(recv))) &&
                        !MADI_OBJ_OWNS_VIEW(recv))
                        remember_pick(vm, o, slotv, func, args, argc);
                }
            }

            if (MADI_OBJ_IS_CFUNC(MADI_OBJ(func))) {
                madi_cfunc_t *cf = MADI_CFUNC(func);
                madi_obj_t *result = NULL;

                if (recv == NULL || (cf->native != NULL && !madi_obj_has_data_of(recv, cf->native)) ||
                    (cf->cc == MADI_CFUNC_CC_MADI && !cf->is_leaf &&
                     !(cf->basic == MADI_BASIC_DEFINE && !MADI_OBJ_IS_SCOPE(recv))) ||
                    argc > 5)
                    LEAVE(slow);

                // Without making a number for where it is
                if (argc == 2 && cf->cfunc.v2 == (madi_cfunc_v2_t *)madi_list_set && MADI_IS_INT(args[0]) &&
                    MADI_TO_INT(args[0]) >= 0 && MADI_TO_INT(args[0]) <= VEC_COUNT(MADI_SEQ_RAW_DATA(recv)) &&
                    is_changeable(vm, recv) && madi_list_get_hold(recv) == NULL) {
                    madi_obj_t *item = to_item(recv, args[1]);

                    if (MADI_TO_INT(args[0]) == VEC_COUNT(MADI_SEQ_RAW_DATA(recv)))
                        vec_ptr_push(MADI_SEQ_RAW_DATA(recv), item);
                    else
                        vec_ptr_set(MADI_SEQ_RAW_DATA(recv), (int)MADI_TO_INT(args[0]), item);

                    sp = args - (o->msg->type == MADI_INSTR_TYPE_APPLY_MSG);
                    *sp++ = (val_t)recv;
                    COLLECT;
                    NEXT;
                }

                for (int i = 0; i < argc; i++)
                    box(vm, &args[i]);

                vm->current_scope = f->near;
                x.recv = recv;
                x.func = slotv;
                x.argc = argc;
                SYNC(STATE_CALLED);
#define A(i) MADI_OBJ(args[i])
#define CALL_WITH(p) \
    (argc == 0   ? cf->cfunc.p##0(recv) \
     : argc == 1 ? cf->cfunc.p##1(recv, A(0)) \
     : argc == 2 ? cf->cfunc.p##2(recv, A(0), A(1)) \
     : argc == 3 ? cf->cfunc.p##3(recv, A(0), A(1), A(2)) \
     : argc == 4 ? cf->cfunc.p##4(recv, A(0), A(1), A(2), A(3)) \
                 : cf->cfunc.p##5(recv, A(0), A(1), A(2), A(3), A(4)))

                if (cf->cc == MADI_CFUNC_CC_CRETURN) {
                    result = CALL_WITH(r);

                } else if (cf->cc == MADI_CFUNC_CC_CVOID) {
                    CALL_WITH(v);
                    result = recv;

                } else {
                    madi_scope_t *local = args_scope, *sink = local->caller;

                    vec_clear(&local->stack);

                    if (VEC_IS_INIT(&sink->stack))
                        vec_clear(&sink->stack);

                    for (int i = 0; i < argc; i++)
                        madi_scope_stack_push(local, A(i));

                    // Definitions know where they are in the code, for their comments
                    sink->current = o->args >= 0 ? o->msg->next : o->msg;
                    local->receiver = recv;
                    local->argc = argc;
                    local->is_bare = false;
                    cf->cfunc.madi(recv, local);
                    result = madi_scope_stack_peek(sink);

                    // Nothing should stay because of these
                    vec_clear(&local->stack);
                    local->receiver = NULL;
                    sink->current = NULL;

                    if (VEC_IS_INIT(&sink->stack))
                        vec_clear(&sink->stack);
                }

                if (x.left != NULL) {
                    home->args = args_scope;
                    madi_scope_t *to = x.left->return_to;

                    madi_scope_stack_push(to, result);
                    return vm->current_scope = to;
                }

                sp = args - (o->msg->type == MADI_INSTR_TYPE_APPLY_MSG);
                *sp++ = result == NULL ? (val_t)vm->t_nil : (val_t)result;
                COLLECT;
                NEXT;
            }

            // Such as Function.new, which does nothing
            if (!MADI_OBJ_IS_LFUNC(MADI_OBJ(func)))
                LEAVE(slow);

            madi_lfunc_t *code = MADI_LFUNC(func);

            if (code->first == NULL) {
                if (recv == NULL || code->cf.rest != NULL || code->cf.result != NULL ||
                    !set_fields(vm, code, recv, args))
                    LEAVE(slow);

                sp = args - (o->msg->type == MADI_INSTR_TYPE_APPLY_MSG);
                *sp++ = (val_t)vm->t_nil;
                NEXT;
            }

            struct madi_unit *u = code->first->unit;

            if (u == NULL)
                u = code->first->unit = make_unit(vm, code->scope, code->first, code, false, false);

            if (u->is_push && argc == 1 && push_at_once(vm, code, u, recv, args)) {
                sp = args - (o->msg->type == MADI_INSTR_TYPE_APPLY_MSG);
                *sp++ = (val_t)recv;
                COLLECT;
                NEXT;
            }

            if (f == frames_end || args + u->reg_count + u->max + argc + 1100 > stack_end)
                LEAVE(slow);

            if (u->has_is_self && !u->has_scope && (recv == NULL || !set_fields(vm, code, recv, args)))
                LEAVE(slow);

            f->pc = o;

            struct frame *g = f + 1;

            g->unit = u;
            g->ret = args - (o->msg->type == MADI_INSTR_TYPE_APPLY_MSG);
            g->base = args;
            g->func = slotv;
            g->code = code;
            g->msg = o->msg;
            g->recv = recv;
            g->argc = argc;
            g->self = recv == NULL || MADI_OBJ_IS_SCOPE(recv) ? code->scope->self : recv;
            g->near = f->near;

            if (u->has_scope) {
                madi_scope_t *s;

                vm->current_scope = f->near;
                s = madi_scope_new(vm);

                for (int i = 0; i < argc; i++)
                    madi_scope_stack_push(s, box(vm, &args[i]));

                s->argc = argc;
                s->func = slotv;
                s->receiver = recv != NULL ? recv : MADI_OBJ(f->near);
                s->is_bare = recv == NULL;
                x.recv = recv;
                x.func = slotv;
                x.argc = argc;
                SYNC(STATE_CALLED);
                madi_func_bind_args(func, s, s->receiver);

                if (x.left != NULL)
                    BUG("left while binding");

                s->limit = f->limit;
                s->promise = f->promise;
                s->origin = f->origin;
                s->is_condition = f->is_condition;
                madi_scope_enter(s, code->scope, func);
                s->parent = code->scope;
                s->world = code->scope->world;
                s->self = g->self;
                s->first = code->first;
                s->result = code->cf.result;
                g->scope = g->cur = g->near = s;
                g->limit = s->limit;
                g->promise = s->promise;
                g->origin = s->origin;
                g->is_condition = s->is_condition;
                g->made = s->o.made;

                // Only blocks have them here
                for (int i = 0; i < u->reg_count; i++)
                    args[i] = 0;

                sp = args + u->reg_count;

            } else {
                enter_frame(vm, f, g, code->scope, func);
                g->scope = NULL;
                g->cur = code->scope;

                int sigc = u->param_count;

                if (code->cf.rest != NULL) {
                    madi_list_t *rest = madi_list_new(vm);

                    sigc--;

                    for (int i = sigc; i < argc; i++)
                        vec_ptr_push(MADI_SEQ_RAW_DATA(rest), to_item(MADI_OBJ(rest), args[i]));

                    args[sigc++] = (val_t)rest;
                }

                for (int i = sigc; i < u->reg_count; i++)
                    args[i] = 0;

                sp = args + u->reg_count;
            }

            f = g;
            vm->exec_limit = f->limit;
            regs = f->base;
            o = u->ops;
            COLLECT;
            continue;
        }

        case OP_RETURN:
            slot = find_variable(f->cur, o->look, &owner);

            if (slot == NULL || !madi_scope_is_return(madi_obj_get_value_from_slot(owner, slot)) || f->func == NULL ||
                is_in_field(f, o))
                LEAVE(STATE_SENDING);

            if (!MADI_HAS_OPTION(MADI_FUNC(f->func)->cf.opts, MADI_FUNC_IS_ASSIGNED)) {
                v = o->a == 0 ? (val_t)vm->t_nil : sp[-1];

                struct frame *home = find_home_frame(vm, x.frames, f, &v);

                if (home == NULL)
                    LEAVE(STATE_SENDING);

                // Nothing goes on in the calls in between
                f = home;

                if (f == x.frames) {
                    sp = f->base + f->unit->reg_count;
                    *sp++ = v;
                    goto end_entry;
                }

                goto end_frame;
            }

            if (o->a == 0)
                *sp++ = (val_t)vm->t_nil;

            // Falls through
        case OP_END:
            v = sp[-1];

            if (f == x.frames) {
            end_entry:
                box(vm, &sp[-1]);
                madi_scope_stack_push(entry, MADI_OBJ(sp[-1]));
                entry->next = NULL;
                vm->exec = NULL;
                vm->exec_home->is_before = false;
                return vm->current_scope = entry;
            }

            if (f->code->cf.result != NULL) {
                madi_obj_t *check = f->code->cf.result;

                if (MADI_OBJ_IS_LIMIT(check) || !madi_func_is_match(box(vm, &sp[-1]), check)) {
                    if (o->code == OP_RETURN) {
                        if (o->a == 0)
                            sp--;

                        LEAVE(STATE_SENDING);
                    }

                    LEAVE(STATE_BEFORE);
                }

                v = sp[-1];
            }

        end_frame:
            if (f->scope != NULL)
                madi_scope_finish(f->scope);

            sp = f->ret;
            *sp++ = v;
            f--;
            vm->exec_limit = f->limit;
            regs = f->base;
            o = f->pc;
            NEXT;

        case OP_DEF_REG:
            v = sp[-1];

            if (regs[o->a] != 0 || (!MADI_IS_DIRECT(v) && MADI_OBJ_IS_FUNC(MADI_OBJ(v))))
                LEAVE(STATE_SENDING);

            if (vec_str_get(MADI_SEQ_DATA(o->name->v), -1) == '?' && v != (val_t)vm->t_true && v != (val_t)vm->t_false)
                LEAVE(STATE_SENDING);

            regs[o->a] = v;
            NEXT;

        case OP_SET_REG:
        case OP_UPD_REG: {
            int r = o->a;

            while (r >= 0 && regs[r] == 0)
                r = find_reg(f->unit, o->ctx, o->name->v, r);

            if (o->code == OP_UPD_REG) {
                if (o->version != vm->lookup_version)
                    read_kind(vm, o);

                if (!(o->kind & KIND_UPDATE && do_unboxed(vm, o, o->kind & ~KIND_UPDATE, sp[-2], sp[-1], &v)) &&
                    !do_plain(vm, o, &sp[-2], &sp[-1], true, &v)) {
                    if (!add_to_text(vm, o, sp[-2], sp[-1]))
                        LEAVE(STATE_SENDING);

                    sp--;
                    NEXT;
                }

            } else {
                v = sp[-1];
            }

            if (r < 0) {
                if (o->code == OP_UPD_REG)
                    goto update_name;

                goto set_name;
            }

            madi_obj_t *check = vm->t_obj;
            int param = f->unit->regs[r].param;

            if (vec_str_get(MADI_SEQ_DATA(o->name->v), -1) == '?')
                check = vm->t_answer;

            else if (param >= 0)
                check = f->code->cf.sigs != NULL && param < VEC_COUNT(f->code->cf.sigs)
                            ? madi_sig_get_check(VEC_AT_PTR(f->code->cf.sigs, param))
                            : f->code->cf.rest->check;

            if (!MADI_IS_DIRECT(v) && MADI_OBJ_IS_FUNC(MADI_OBJ(v)))
                LEAVE(STATE_SENDING);

            if (check != NULL && check != vm->t_obj && !is_direct_match(vm, v, check) &&
                !(check == vm->t_answer && is_answer(vm, v)) &&
                (MADI_OBJ_IS_LIMIT(check) || !madi_check_fits(box(vm, &v), check)))
                LEAVE(STATE_SENDING);

            regs[r] = v;

            if (o->code == OP_UPD_REG)
                sp--;

            sp[-1] = v;
            NEXT;
        }

        case OP_SET_NAME:
        set_name:
            if (o->name != NULL && o->look->name_kind == MADI_NAME_KIND_ASSIGN && sp[-1] != (val_t)vm->t_nil) {
                if (!KNOWN(o)) {
                    if (!is_setting_variable(f->cur, o->look))
                        LEAVE(STATE_SENDING);

                    o->version = vm->lookup_version;
                }

                slot = find_variable(f->cur, o->name, &owner);

                if (slot == NULL || (vm->has_hooks && has_hook(vm, f->cur, o->look, o->name)) ||
                    !store(vm, owner, slot, &sp[-1]))
                    LEAVE(STATE_SENDING);

                NEXT;
            }

            box(vm, &sp[-1]);

            if (has_hook(vm, f->cur, o->look, o->name) ||
                !set_variable(vm, f->cur, o->look, o->name, MADI_OBJ(sp[-1]), o->msg->comment))
                LEAVE(STATE_SENDING);

            NEXT;

        case OP_UPD_NAME:
        case OP_UPD_FIELD:
            if (o->version != vm->lookup_version)
                read_kind(vm, o);

            if (!(o->kind & KIND_UPDATE && do_unboxed(vm, o, o->kind & ~KIND_UPDATE, sp[-2], sp[-1], &v)) &&
                !do_plain(vm, o, &sp[-2], &sp[-1], true, &v)) {
                if (!add_to_text(vm, o, sp[-2], sp[-1]))
                    LEAVE(STATE_SENDING);

                sp--;
                NEXT;
            }

        update_name: {
            if (o->code == OP_UPD_FIELD) {
                owner = f->self != NULL ? f->self : vm->t_nil;
                slot = madi_obj_get_slot(owner, o->name->v);
            } else {
                slot = find_near(o, o->name, f->cur);
                owner = MADI_OBJ(f->cur);

                if (slot == NULL)
                    slot = find_far(o, o->name, f->cur, &owner);
            }

            if (slot == NULL || !store(vm, owner, slot, &v))
                LEAVE(STATE_SENDING);

            sp--;
            sp[-1] = v;
            NEXT;
        }

        case OP_LOGIC: {
            struct madi_slot *question;
            madi_obj_t *left = MADI_IS_DIRECT(sp[-1]) ? box(vm, &sp[-1]) : MADI_OBJ(sp[-1]);
            enum madi_decision decision;

            if (left == vm->t_true || left == vm->t_false) {
                bool is_true = left == vm->t_true;

                if (o->version != vm->lookup_version || o->decisions[is_true] == 0) {
                    if (o->version != vm->lookup_version)
                        o->decisions[!is_true] = 0;

                    o->decisions[is_true] = (uint8_t)(decide(vm, o->look, left, &question) + 1);
                    o->version = vm->lookup_version;
                }

                decision = (enum madi_decision)(o->decisions[is_true] - 1);

            } else {
                decision = decide(vm, o->look, left, &question);
            }

            if (decision == MADI_DECISION_LEFT) {
                sp[-1] = (val_t)get_left(vm, o->look, left);
                o = f->unit->ops + o->target[0];
                continue;
            }

            if (decision != MADI_DECISION_RIGHT)
                LEAVE(STATE_BEFORE);

            sp--;
            NEXT;
        }

        case OP_RELAY: {
            madi_instr_t *apply = o->msg->next;
            is_true = sp[-1] == (val_t)vm->t_true;

            if (KNOWN(o)) {
                slotv = apply->relay.slotv;

            } else {
                slot = find_variable(f->cur, o->look, &owner);
                slotv = slot != NULL ? madi_obj_get_value_from_slot(owner, slot) : NULL;
            }

            if (slotv == NULL || !(is_true || sp[-1] == (val_t)vm->t_false))
                LEAVE(STATE_BLOCKS);

            if (apply->relay.version != vm->lookup_version || apply->relay.slotv != slotv ||
                apply->relay.funcs[is_true] == NULL) {
                madi_scope_t *args = args_scope;

                vec_clear(&args->stack);
                madi_scope_stack_push(args, MADI_OBJ(sp[-1]));

                for (madi_instr_t *i = MADI_INSTR(apply->v); i != NULL; i = i->next) {
                    if (i->type == MADI_INSTR_TYPE_FUNC)
                        madi_scope_stack_push(args, i->v);
                }

                apply->has_blocks = true;
                args->first = MADI_INSTR(apply->v);
                args->has_words = MADI_HAS_OPTION(apply->opts, MADI_INSTR_HAS_WORDS);
                func = find_relay(vm, args, apply, slotv);
                args->has_words = false;

                if (func == NULL || apply->relay.funcs[is_true] != func)
                    LEAVE(STATE_BLOCKS);

                // Watching can have made what was found outdated
                apply->relay.version = vm->lookup_version;
            }

            o->version = vm->lookup_version;

            relay = MADI_LFUNC(apply->relay.funcs[is_true]);

            if (relay->relay == MADI_RELAY_EMPTY) {
                sp[-1] = (val_t)vm->t_nil;
                o = f->unit->ops + o->b;
                continue;
            }

            at = relay->relay - 1;

        // One of the blocks runs. The value before it is on the stack
        start_block:
            if (o->target[at] < 0)
                LEAVE(STATE_BLOCKS);

            struct op *relay_op = o;

            o->is_retrying = relay->is_retrying;
            o = f->unit->ops + o->target[at];

            struct ctx *block = &f->unit->ctxs[relay_op->block[at]];

            *sp++ = (val_t)relay;
            *sp++ = (val_t)slotv;

            if (block->has_scope) {
                vm->current_scope = f->cur;
                f->cur = f->near = madi_scope_new(vm);
                f->cur->func = NULL;
            }

            for (int i = block->first_reg; i < block->last_reg; i++)
                regs[i] = 0;

            continue;
        }

        case OP_CHOOSE: {
            is_true = sp[-1] == (val_t)vm->t_true;

            if (!is_true && sp[-1] != (val_t)vm->t_false)
                LEAVE(STATE_BLOCKS);

            if (o->version != vm->lookup_version || o->choice[is_true].func == NULL) {
                if (!find_choice(vm, o, MADI_OBJ(sp[-1]), is_true))
                    LEAVE(STATE_BLOCKS);
            }

            relay = o->choice[is_true].func;
            slotv = o->choice[is_true].slotv;

            if (relay->relay == MADI_RELAY_EMPTY) {
                sp[-1] = (val_t)vm->t_nil;
                o = f->unit->ops + o->b;
                continue;
            }

            at = relay->relay;
            goto start_block;
        }

        case OP_BLOCK_END: {
            struct op *relay = f->unit->ops + o->a;

            if (f->unit->ctxs[o->ctx].has_scope) {
                madi_scope_t *b = f->cur;

                f->cur = f->near = b->parent;
                madi_scope_finish(b);
            }

            if (relay->is_retrying) {
                sp = f->base + f->unit->reg_count + o->k;
                o = f->unit->ops + o->b;
                COLLECT;
                continue;
            }

            sp[-4] = sp[-1];
            sp -= 3;
            o = f->unit->ops + o->target[0];
            continue;
        }

        default:
            BUG("Invalid step");
        }
    }
}

// Starts at a statement if it ran before. Returns the scope that goes on, or NULL
static inline madi_scope_t *enter_exec(madi_vm_t *vm, madi_scope_t *self, madi_instr_t *instr) {
    if ((instr->prev != NULL && !MADI_HAS_OPTION(instr->prev->opts, MADI_INSTR_IS_END)) || vm->has_calls ||
        vm->gc->holds != 0 || vm->call_limit != 0 || vm->object_limit != 0 || instr->type == MADI_INSTR_TYPE_MORE)
        return NULL;

    if (instr->runs < vm->exec_home->needed) {
        instr->runs++;
        return NULL;
    }

    if (self->scope != self || self->asked != NULL || self->type != MADI_SCOPE_TYPE_RETURN || self->is_rescue ||
        self->has_started || self->first == NULL)
        return NULL;

    bool is_single = self->func == NULL;
    madi_instr_t *first = is_single ? instr : self->first;
    struct madi_unit *u = first->unit_real;

    if (u == NULL)
        u = first->unit_real = make_unit(vm, self, first, NULL, true, is_single);

    for (int i = 0; i < u->start_count; i++) {
        if (u->starts[i].instr != instr)
            continue;

        if (u->ops[u->starts[i].op].code == OP_LEAVE)
            return NULL;

        madi_scope_bind(self);
        return exec(vm, self, u, u->starts[i].op);
    }

    return NULL;
}
