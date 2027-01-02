#include "parser.h"
#include "lib.h"
#include "str.h"
#define PARSER (MADI_PARSER(self))

// ext map - types
// Most are different from the start, so this looks there first
static bool is_text(const vec_t *self, const char *text) {
    return VEC_COUNT(self) > 0 && vec_str_get(self, 0) == (uint32_t)text[0] && vec_str_cmp_cstr(self, text) == 0;
}

static void setprec(madi_parser_t *self, const char *op, int level, enum madi_prec_assoc assoc) {
    madi_vm_t *vm = MADI_VM_OF(self);
    madi_prec_t *prec = MADI_PREC(madi_obj_alloc(vm->t_prec));

    prec->level = level;
    prec->assoc = assoc;
    *(madi_prec_t **)ht_set(self->precs, madi_str_new_from_cstr(vm, op)) = prec;
}

static void alloc_parser(madi_obj_t *self, madi_obj_t *parent) {
    (void)parent;
    PARSER->binary_ops = ht_alloc(sizeof(madi_prec_t *), madi_obj_hash_code, madi_obj_key_cmp);
    PARSER->precs = ht_alloc(sizeof(madi_prec_t *), madi_obj_hash_code, madi_obj_key_cmp);
    PARSER->token_types = vec_ptr_alloc();
    PARSER->token_values = vec_ptr_alloc();
    PARSER->words = vec_ptr_alloc();
    PARSER->ops = vec_ptr_alloc();
    PARSER->comments = vec_ptr_alloc();
    PARSER->names = vec_ptr_alloc();
    PARSER->name_lines = vec_ptr_alloc();

    // prec map
    setprec(PARSER, "@", 100000, MADI_PREC_ASSOC_LEFT); // misc
    setprec(PARSER, ".", 90000, MADI_PREC_ASSOC_LEFT);
    setprec(PARSER, "~", 90000, MADI_PREC_ASSOC_LEFT);
    setprec(PARSER, ":", 80000, MADI_PREC_ASSOC_LEFT);
    setprec(PARSER, "**", 75000, MADI_PREC_ASSOC_RIGHT); // arith
    setprec(PARSER, "*", 70000, MADI_PREC_ASSOC_LEFT);
    setprec(PARSER, "/", 70000, MADI_PREC_ASSOC_LEFT);
    setprec(PARSER, "//", 70000, MADI_PREC_ASSOC_LEFT);
    setprec(PARSER, "%", 70000, MADI_PREC_ASSOC_LEFT);
    setprec(PARSER, "+", 60000, MADI_PREC_ASSOC_LEFT); // add/concat/sub
    setprec(PARSER, "++", 60000, MADI_PREC_ASSOC_LEFT);
    setprec(PARSER, "-", 60000, MADI_PREC_ASSOC_LEFT);
    setprec(PARSER, "$", 55000, MADI_PREC_ASSOC_LEFT);
    setprec(PARSER, "==", 50000, MADI_PREC_ASSOC_NON); // comparison
    setprec(PARSER, "!=", 50000, MADI_PREC_ASSOC_NON);
    setprec(PARSER, "<", 50000, MADI_PREC_ASSOC_NON);
    setprec(PARSER, ">", 50000, MADI_PREC_ASSOC_NON);
    setprec(PARSER, "<=", 50000, MADI_PREC_ASSOC_NON);
    setprec(PARSER, ">=", 50000, MADI_PREC_ASSOC_NON);
    setprec(PARSER, "<=>", 50000, MADI_PREC_ASSOC_NON);
    setprec(PARSER, "&&", 45000, MADI_PREC_ASSOC_LEFT); // logical
    setprec(PARSER, "||", 40000, MADI_PREC_ASSOC_LEFT);
    setprec(PARSER, "??", 40000, MADI_PREC_ASSOC_LEFT);

    // What these were in old recordings, see old_code.madi
    setprec(PARSER, "&&*", 40000, MADI_PREC_ASSOC_LEFT);
    setprec(PARSER, "||*", 40000, MADI_PREC_ASSOC_LEFT);
    setprec(PARSER, "|||", 40000, MADI_PREC_ASSOC_LEFT);
    setprec(PARSER, "|||*", 40000, MADI_PREC_ASSOC_LEFT);
    setprec(PARSER, "??*", 40000, MADI_PREC_ASSOC_LEFT);
    setprec(PARSER, "?", 20000, MADI_PREC_ASSOC_RIGHT); // flow
    setprec(PARSER, "!", 19999, MADI_PREC_ASSOC_RIGHT);
}

static MADI_OBJ_DEF_MARK_FUNC(mark_parser) {
    mark(MADI_OBJ(PARSER->text));
    mark(MADI_OBJ(PARSER->parts));
    mark(MADI_OBJ(PARSER->problems));

    if (PARSER->binary_ops != NULL) {
        HT_EACH(PARSER->binary_ops, item, mark(MADI_OBJ(item->key)); mark(HT_ITEM_VALUE(madi_obj_t *, item)););
    }
    if (PARSER->precs != NULL) {
        HT_EACH(PARSER->precs, item, mark(MADI_OBJ(item->key)); mark(HT_ITEM_VALUE(madi_obj_t *, item)););
    }
    if (PARSER->token_values != NULL) {
        VEC_EACH_PTR(PARSER->token_values, i, v, mark(v));
    }
    if (PARSER->words != NULL) {
        VEC_EACH_PTR(PARSER->words, i, v, mark(v));
    }
    if (PARSER->ops != NULL) {
        VEC_EACH_PTR(PARSER->ops, i, v, mark(v));
    }
    if (PARSER->comments != NULL) {
        VEC_EACH_PTR(PARSER->comments, i, v, mark(v));
    }
    if (PARSER->names != NULL) {
        VEC_EACH_PTR(PARSER->names, i, v, mark(v));
    }
}

static void free_parser(madi_obj_t *self) {
    if (PARSER->binary_ops != NULL)
        ht_free(PARSER->binary_ops);
    if (PARSER->precs != NULL)
        ht_free(PARSER->precs);
    if (PARSER->token_types != NULL)
        vec_free(PARSER->token_types);
    if (PARSER->token_values != NULL)
        vec_free(PARSER->token_values);
    if (PARSER->words != NULL)
        vec_free(PARSER->words);
    if (PARSER->ops != NULL)
        vec_free(PARSER->ops);
    if (PARSER->comments != NULL)
        vec_free(PARSER->comments);
    if (PARSER->names != NULL)
        vec_free(PARSER->names);
    if (PARSER->name_lines != NULL)
        vec_free(PARSER->name_lines);
}

void madi_parser_type_init(madi_vm_t *vm) {
    madi_obj_t *obj = vm->t_obj;

    vm->t_prec = madi_obj_alloc_type(obj, sizeof(madi_prec_t));
    vm->t_madi = madi_obj_alloc_type(obj, sizeof(madi_obj_t));
    vm->t_parser = madi_obj_alloc_type(obj, sizeof(madi_parser_t));
    madi_obj_set_alloc_func(vm->t_parser, alloc_parser);
    madi_obj_set_mark_func(vm->t_parser, mark_parser);
    madi_obj_set_free_func(vm->t_parser, free_parser);
}

// ext map - funcs
// The line is where the text starts, for one that's a part of another. The other text is the one that this was made
// from, by adding something in front of it or leaving out what it needs, for coverage.c
static void parse_link_str_num(madi_obj_t *self, madi_scope_t *local) {
    madi_obj_t *result = madi_obj_alloc(MADI_VM->t_madi);
    struct madi_rsrc_chain rsrc = {
        .is_str = true, .rsrc = madi_str_new_from_cstr(MADI_VM, "(parsed)"), .prev = MADI_VM->rsrc};

    MADI_VM->rsrc = &rsrc;
    madi_parser_t *parser = madi_parser_new(MADI_VM);

    if (local->argc > 1)
        parser->first_line = MADI_NUM_TO_INDEX(MADI_ARG(1));

    if (local->argc > 2)
        parser->made_from = MADI_STR(MADI_ARG(2));

    madi_instr_t *first = madi_parser_parse_all(parser, MADI_STR(MADI_ARG(0)));
    MADI_VM->rsrc = rsrc.prev;

    // Until it's put in a scope, it can't use any names
    madi_lfunc_t *code = madi_lfunc_new(MADI_VM, madi_scope_new_world(MADI_VM), first);

    MADI_SET_OPTION(code->cf.opts, MADI_FUNC_IS_ASSIGNED);
    madi_obj_set_slot_by_cstr(result, "code", MADI_VM->t_func, MADI_OBJ(code));
    MADI_RETURN(result);
}

void madi_parser_lib_init(madi_vm_t *vm) {
    // What it was called before, which goes first since the last name is the one that it says
    madi_global_set("Link", vm->t_madi);
    madi_global_set("Madi", vm->t_madi);
    madi_obj_set_cfunc_madi(vm->t_madi, "parse", parse_link_str_num, vm->t_str, NULL);
    madi_obj_set_cfunc_madi(vm->t_madi, "parse", parse_link_str_num, vm->t_str, vm->t_num, NULL);
    madi_obj_set_cfunc_madi(vm->t_madi, "parse", parse_link_str_num, vm->t_str, vm->t_num, vm->t_str, NULL);
    madi_obj_set_by_cstr(vm->t_vm, "Precedence", vm->t_prec);
    madi_obj_set_by_cstr(vm->t_vm, "Parser", vm->t_parser);
}

// new
madi_parser_t *madi_parser_new(madi_vm_t *vm) {
    return MADI_PARSER(madi_obj_alloc(vm->t_parser));
}

// eval
typedef enum token_type_t {
    NONE = 0,
    TERMINATOR, // ; between what's in braces
    COMMA,      // Between values and arguments
    WORD,
    OP,
    MADI_CHAR_DATA,
    NUMBER,
    STRING,
    TEXT_PART,
    COMMENT,
    RESULT,
    WS2,
    FUNC_BEGIN,
    FUNC_SEP,
    FUNC_END,
    VEC_BEGIN,
    VEC_END,
    GROUP_BEGIN,
    GROUP_END
} token_type_t;

// parse helpers
// helper func parent
#define READTOKENFUNC(name) token_type_t name(madi_parser_t *self)
#define READFUNC(name) int name(madi_parser_t *self)
typedef READFUNC(readfunc_t);

// common calc on text
static inline uint32_t char_at(madi_parser_t *self, int at) {
    // Code is always bytes. Reading them one by one is most of what loading a file takes
    vec_t *text = MADI_SEQ_DATA(self->text);

    return 0 <= at && at < VEC_COUNT(text) ? ((const uint8_t *)text->first)[at] : 0;
}

#define CHARAT(self, at) (char_at((self), (at)))
#define CHARCURR(self) (CHARAT((self), (self)->text_at))
#define CHARNEXT(self) (CHARAT((self), ++(self)->text_at))
#define CHARPREV(self) (CHARAT((self), --(self)->text_at))
#define CHARIN(c, s) (strchr((s), (c)))
#define ISINSIDE(self) (0 <= (self)->text_at && (self)->text_at < VEC_COUNT(MADI_SEQ_DATA((self)->text)))
#define CHARCURRIN(self, s) (CHARIN(CHARCURR(self), (s)))
#define ISCURR(self, s) (ISINSIDE(self) && CHARCURRIN((self), (s)))
#define ISNOTCURR(self, s) (ISINSIDE(self) && !CHARCURRIN((self), (s)))
#define CHARNEXTWHILE(self, s) \
    while (ISCURR((self), (s))) \
    CHARNEXT(self)
#define CHARNEXTUNTIL(self, s) \
    while (ISNOTCURR((self), (s))) \
    CHARNEXT(self)

// chars
#define UPPER "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
#define LOWER "abcdefghijklmnopqrstuvwxyz"
#define ALPHA "_" UPPER LOWER
#define DIGIT "0123456789"
#define ALNUM ALPHA DIGIT
#define NEWLINE "\n\r"
#define SPACE " \t\f\v"
#define WS SPACE NEWLINE

static inline bool is_alpha(uint32_t c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

static inline bool is_digit(uint32_t c) {
    return c >= '0' && c <= '9';
}

// Instructions are in a list that's linked both ways. These are the only ones that change the links

// Next can be NULL to end the list there
static void link_next(madi_instr_t *self, madi_instr_t *next) {
    self->next = next;
    MADI_GC_NOTE_CODE(self);

    if (next != NULL) {
        next->prev = self;
        MADI_GC_NOTE_CODE(next);
    }
}

static madi_instr_t *get_last(madi_instr_t *self) {
    while (self->next != NULL)
        self = self->next;

    return self;
}

static void append(madi_instr_t *self, madi_instr_t *more) {
    link_next(get_last(self), more);
}

// Makes it the start of a list, and returns it. It can be NULL for an empty one
static madi_instr_t *cut_before(madi_instr_t *self) {
    if (self != NULL)
        self->prev = NULL;

    return self;
}

static madi_str_t *getbinaryop(madi_parser_t *self, madi_str_t *op) {
    ht_item_t *item = ht_get(self->binary_ops, op);
    return item != NULL ? HT_ITEM_VALUE(madi_str_t *, item) : op;
}

static madi_prec_t *getprec(madi_parser_t *self, madi_instr_t *op) {
    ht_item_t *item = ht_get(self->precs, op->v);
    return item != NULL ? HT_ITEM_VALUE(madi_prec_t *, item) : NULL;
}

static madi_prec_t *shiftreduce(madi_parser_t *self, madi_instr_t *op) {
    madi_prec_t *curr = op != NULL ? getprec(self, op) : NULL;

    // reduce - NULL reduces everything
    while (VEC_COUNT(self->ops) > self->ops_length) {
        int is_break = 1;
        madi_instr_t *top = vec_ptr_peek(self->ops);
        vec_t *topstr = MADI_SEQ_DATA(top->v);
        madi_prec_t *prev = getprec(self, top);

        if (op == NULL)
            is_break = 0;
        else {
            int curr_level, prev_level;
            enum madi_prec_assoc assoc;

            if (curr != NULL)
                curr_level = curr->level;
            else {
                if (vec_str_get(topstr, -1) == '=')
                    curr_level = 10000;
                else
                    curr_level = 30000;
            }

            if (prev != NULL) {
                prev_level = prev->level;
                assoc = prev->assoc;

            } else {
                if (vec_str_get(topstr, -1) == '=') {
                    prev_level = 10000;
                    assoc = MADI_PREC_ASSOC_RIGHT;

                } else {
                    prev_level = 30000;
                    assoc = MADI_PREC_ASSOC_LEFT;
                }
            }
            if (prev_level > curr_level)
                is_break = 0;
            else if (prev_level == curr_level) {
                if (assoc == MADI_PREC_ASSOC_LEFT)
                    is_break = 0;
                else if (assoc == MADI_PREC_ASSOC_NON) {
                    madi_vm_raise_cstr(MADI_VM, "Cannot chain non-associative operators");
                }
            }
        }
        if (is_break)
            break;
        else {
            madi_instr_t *arg = vec_ptr_pop(self->words);
            madi_instr_t *recv = vec_ptr_peek(self->words);

            vec_ptr_pop(self->ops);
            top->v = MADI_OBJ(getbinaryop(self, MADI_STR(top->v)));
            topstr = MADI_SEQ_DATA(top->v);

            // . / ~ / @ force RHS identifier as literal key
            if (arg->type == MADI_INSTR_TYPE_SCOPE_MSG) {
                bool is_get = MADI_HAS_OPTION(arg->opts, MADI_INSTR_IS_GET);

                if (is_text(topstr, ".") || is_text(topstr, "~")) {
                    if (vec_str_get(topstr, 0) == '~')
                        MADI_SET_OPTION(top->opts, MADI_INSTR_IS_START);

                    if (is_get)
                        madi_vm_raise_cstr(MADI_VM, "A dot needs a name after it");

                    top->type = MADI_INSTR_TYPE_APPLY_MSG;
                    top->v = arg->v;
                    top->start = arg->start;
                    top->opts &= ~MADI_INSTR_HAS_MSG_ARGS;

                    if (arg->opts & MADI_INSTR_HAS_MSG_ARGS)
                        MADI_SET_OPTION(top->opts, MADI_INSTR_HAS_MSG_ARGS);

                    if (arg->next != NULL)
                        link_next(top, arg->next);

                    goto gotarg;

                } else if (is_text(topstr, "@")) {
                    if (is_get)
                        madi_vm_raise_cstr(MADI_VM, "%s needs a name after it", MADI_STR(top->v));

                    top->type = MADI_INSTR_TYPE_SLOT_MSG;
                    top->v = arg->v;
                    top->start = arg->start;
                    top->opts &= ~MADI_INSTR_HAS_MSG_ARGS;

                    // In rex@bark(2) that calls what rex@bark is
                    if (arg->next != NULL)
                        link_next(top, arg->next);

                    goto gotarg;
                }
            }

            if (is_text(topstr, "@"))
                madi_vm_raise_cstr(MADI_VM, "%s needs a name after it", MADI_STR(top->v));

            // rec ? arg -> rec ? { arg }
            if (arg->type != MADI_INSTR_TYPE_FUNC && is_text(topstr, "?")) {
                arg = madi_instr_new_func(self, arg);
            }
            arg = madi_instr_new_arglist(self, arg);

            // Errors show this line, and the arguments can end much later
            arg->line = top->line;
            link_next(top, arg);
        gotarg:
            append(recv, top);
        }
    }

    // shift
    if (op != NULL)
        vec_ptr_push(self->ops, op);
    return curr;
}

static const token_type_t miscmap[] = {
    /*   0 */ NONE,        NONE,      NONE, NONE,       NONE,  NONE,     NONE, NONE,
    /*   8 */ NONE,        NONE,      NONE, NONE,       NONE,  NONE,     NONE, NONE,
    /*  16 */ NONE,        NONE,      NONE, NONE,       NONE,  NONE,     NONE, NONE,
    /*  24 */ NONE,        NONE,      NONE, NONE,       NONE,  NONE,     NONE, NONE,
    /*  32 */ NONE,        NONE,      NONE, NONE,       NONE,  NONE,     NONE, NONE,
    /*  40 */ GROUP_BEGIN, GROUP_END, NONE, NONE,       COMMA, NONE,     NONE, NONE,
    /*  48 */ NONE,        NONE,      NONE, NONE,       NONE,  NONE,     NONE, NONE,
    /*  56 */ NONE,        NONE,      NONE, TERMINATOR, NONE,  NONE,     NONE, NONE,
    /*  64 */ NONE,        NONE,      NONE, NONE,       NONE,  NONE,     NONE, NONE,
    /*  72 */ NONE,        NONE,      NONE, NONE,       NONE,  NONE,     NONE, NONE,
    /*  80 */ NONE,        NONE,      NONE, NONE,       NONE,  NONE,     NONE, NONE,
    /*  88 */ NONE,        NONE,      NONE, VEC_BEGIN,  NONE,  VEC_END,  NONE, NONE,
    /*  96 */ NONE,        NONE,      NONE, NONE,       NONE,  NONE,     NONE, NONE,
    /* 104 */ NONE,        NONE,      NONE, NONE,       NONE,  NONE,     NONE, NONE,
    /* 112 */ NONE,        NONE,      NONE, NONE,       NONE,  NONE,     NONE, NONE,
    /* 120 */ NONE,        NONE,      NONE, FUNC_BEGIN, NONE,  FUNC_END, NONE, NONE,
};

static READTOKENFUNC(readtoken_misc) {
    uint32_t c = CHARCURR(self);
    token_type_t type = c < sizeof(miscmap) / sizeof(miscmap[0]) ? miscmap[c] : NONE;

    if (type == NONE)
        return NONE;
    else {
        CHARNEXT(self);
        return type;
    }
}

// whitespace
static void incline(madi_parser_t *self) {
    if (CHARCURR(self) == '\r') {
        if (CHARNEXT(self) != '\n')
            CHARPREV(self);
        self->line++;

    } else if (CHARCURR(self) == '\n') {
        self->line++;
    }
}

static READTOKENFUNC(readtoken_ws) {
    if (ISCURR(self, SPACE)) {
        CHARNEXT(self);

        for (; ISINSIDE(self); CHARNEXT(self)) {
            if (CHARCURR(self) == ' ')
                continue;

            if (strchr(SPACE, CHARCURR(self)))
                continue;

            if (strchr(NEWLINE, CHARCURR(self))) {
                incline(self);
                self->is_terminated = 1;
                continue;
            }
            break;
        }
        return WS2;

    } else if (ISCURR(self, NEWLINE)) {
        incline(self);
        CHARNEXT(self);
        CHARNEXTWHILE(self, SPACE);
        self->is_terminated = 1;
        return WS2;
    }
    return NONE;
}

/* comment - ## or #* ... *# */
static READTOKENFUNC(readtoken_comment) {
    if (ISCURR(self, "#")) {
        CHARNEXT(self);

        if (ISCURR(self, "*")) {
            CHARNEXT(self);

            while (ISINSIDE(self)) {
                while (CHARNEXT(self) != '*' && ISINSIDE(self))
                    incline(self);

                if (CHARNEXT(self) == '#' && ISINSIDE(self)) {
                    CHARNEXT(self);
                    return COMMENT;
                }
            }

            madi_vm_raise_cstr(MADI_VM, "Cannot find *# to close multi-line comment");

        } else {
            while (ISINSIDE(self) && CHARCURR(self) != '\n' && CHARCURR(self) != '\r')
                self->text_at++;

            self->is_terminated = 1;
            return COMMENT;
        }
    }
    return NONE;
}

// word - identifier, variable
static READTOKENFUNC(readtoken_word) {
    int lastpos = self->text_at;

    if (is_alpha(CHARCURR(self))) {
        do {
            self->text_at++;
        } while (is_alpha(CHARCURR(self)) || is_digit(CHARCURR(self)));

        if (ISCURR(self, "=!?"))
            CHARNEXT(self);

        // varargs suffix: consume trailing ... as part of the word
        if (ISCURR(self, ".")) {
            int dotpos = self->text_at;

            CHARNEXT(self);

            if (ISCURR(self, ".")) {
                CHARNEXT(self);

                if (ISCURR(self, ".")) {
                    CHARNEXT(self);

                } else {
                    self->text_at = dotpos;
                }

            } else {
                self->text_at = dotpos;
            }
        }
        return WORD;
    }
    self->text_at = lastpos;
    return NONE;
}

// op - +, -
static READTOKENFUNC(readtoken_op) {
    if (ISCURR(self, ".")) {
        CHARNEXT(self);

        if (ISCURR(self, ">"))
            CHARNEXT(self);

        return OP;
    }
    if (!is_digit(CHARCURR(self)) && ISNOTCURR(self, "{}[]();`'\"")) { // Spaces and words come before this
        CHARNEXT(self);
        CHARNEXTUNTIL(self, WS ALNUM "{}[]();,`'\".");
        return OP;
    }
    return NONE;
}

// Goes on to the end of a text in double quotes, or to the start of the next value in it
static READTOKENFUNC(read_to_value) {
    while (ISINSIDE(self)) {
        uint32_t c = CHARCURR(self);

        if (ISCURR(self, NEWLINE))
            incline(self);

        CHARNEXT(self);

        if (c == '"')
            return STRING;

        if (c == '{')
            return TEXT_PART;

        if (c == '\\')
            CHARNEXT(self);
    }

    madi_vm_raise_cstr(MADI_VM, "Cannot find \" to close str");
}

// str - 'hello world' or "hello {name}"
static READTOKENFUNC(readtoken_str) {
    uint32_t c;

    if (ISCURR(self, "'")) {
        CHARNEXT(self);

        while (ISINSIDE(self)) {
            while (ISNOTCURR(self, "'\\")) {
                if (ISCURR(self, NEWLINE))
                    incline(self);
                CHARNEXT(self);
            }
            c = CHARCURR(self);
            CHARNEXT(self);

            switch (c) {
            case '\'':
                return STRING;
            case '\\':
                CHARNEXT(self);
                continue;
            default:
                madi_vm_raise_cstr(MADI_VM, "Cannot find ' to close str");
            }
        }

    } else if (ISCURR(self, "\"")) {
        CHARNEXT(self);
        return read_to_value(self);

    } else if (ISCURR(self, "`")) {
        CHARNEXT(self);

        while (ISNOTCURR(self, WS "{}[]();`'\"."))
            CHARNEXT(self);
        return STRING;
    }
    return NONE;
}

// num - 123_456, 123.456, 1.5e-7, 0xff
static READTOKENFUNC(readtoken_num) {
    if (is_digit(CHARCURR(self))) {
        int iszero = ISCURR(self, "0");

        CHARNEXT(self);

        // How older recordings write characters now
        if (iszero && ISCURR(self, "_") && CHARAT(self, self->text_at + 1) == 'c') {
            CHARNEXT(self);
            CHARNEXT(self);

            if (ISCURR(self, "\\"))
                CHARNEXT(self);

            if (ISINSIDE(self)) {
                const uint8_t *first = (const uint8_t *)MADI_SEQ_DATA(self->text)->first;
                uint32_t c;

                self->text_at += text_read(first + self->text_at, first + VEC_COUNT(MADI_SEQ_DATA(self->text)), &c);

            } else {
                CHARNEXT(self);
            }

            return MADI_CHAR_DATA;

        } else if (iszero && ISCURR(self, "c")) {
            madi_vm_raise_cstr(
                MADI_VM,
                "A character is a text with one letter now, so write 'a' instead of 0ca. madi format does that");

        } else if (iszero && ISCURR(self, "x")) {
            CHARNEXT(self);
            CHARNEXTWHILE(self, "_" ALNUM);
            return NUMBER;

        } else {
            CHARNEXTWHILE(self, "_" DIGIT);

            if (ISCURR(self, ".")) {
                CHARNEXT(self);

                if (!ISCURR(self, DIGIT))
                    CHARPREV(self);
                else {
                    CHARNEXT(self);
                    CHARNEXTWHILE(self, "_" DIGIT);
                }
            }

            if (ISCURR(self, "e")) {
                int epos = self->text_at;

                CHARNEXT(self);

                if (ISCURR(self, "-+"))
                    CHARNEXT(self);

                if (ISCURR(self, DIGIT))
                    CHARNEXTWHILE(self, DIGIT);
                else
                    self->text_at = epos;
            }
            return NUMBER;
        }
    }
    return NONE;
}

static const char *part_kinds[] = {
    [TERMINATOR] = "next",
    [COMMA] = "next",
    [WORD] = "word",
    [OP] = "sign",
    [MADI_CHAR_DATA] = "value",
    [NUMBER] = "value",
    [STRING] = "value",
    [TEXT_PART] = "text",
    [COMMENT] = "comment",
    [RESULT] = "arrow",
    [WS2] = "space",
    [FUNC_BEGIN] = "open",
    [FUNC_SEP] = "bar",
    [FUNC_END] = "close",
    [VEC_BEGIN] = "open",
    [VEC_END] = "close",
    [GROUP_BEGIN] = "open",
    [GROUP_END] = "close",
};

// For programs that change how code is written. All the parts together are the same text again
static void keep_part(madi_parser_t *self, const char *kind, int start) {
    if (self->parts == NULL)
        return;

    madi_list_t *part = madi_list_new(MADI_VM);

    vec_ptr_push(MADI_SEQ_DATA(self->parts), MADI_OBJ(part));
    vec_ptr_push(MADI_SEQ_DATA(part), MADI_OBJ(madi_str_new_from_cstr(MADI_VM, kind)));
    vec_ptr_push(
        MADI_SEQ_DATA(part),
        MADI_OBJ(madi_str_new_from_data(MADI_VM, MADI_SEQ_DATA(self->text)->first + start, self->text_at - start)));
}

static void readtoken(madi_parser_t *self) {
    int lastpos = self->text_at;
    token_type_t type = NONE;

    // Words come first, since there are so many. Nothing else starts like one
    if ((type = readtoken_word(self)) != NONE || (type = readtoken_misc(self)) != NONE ||
        (type = readtoken_ws(self)) != NONE || (type = readtoken_comment(self)) != NONE ||
        (type = readtoken_op(self)) != NONE || (type = readtoken_str(self)) != NONE ||
        (type = readtoken_num(self)) != NONE) {
        if (self->text_at > VEC_COUNT(MADI_SEQ_DATA(self->text)))
            madi_vm_raise_cstr(MADI_VM, "Code ends in the middle of something");

        // Has its own copy, since a slice would keep all of the code, and names are looked up by what's in them. Nobody
        // looks at spaces, so those get something that's there already
        madi_str_t *tok =
            type == WS2
                ? MADI_STR(self->text)
                : madi_str_new_from_data(MADI_VM, MADI_SEQ_DATA(self->text)->first + lastpos, self->text_at - lastpos);

        if (type == OP && (is_text(MADI_SEQ_DATA(tok), "---") || is_text(MADI_SEQ_DATA(tok), "|")))
            type = FUNC_SEP;

        if (type == OP && is_text(MADI_SEQ_DATA(tok), "->"))
            type = RESULT;

        vec_ptr_push(self->token_types, (void *)type);
        vec_ptr_push(self->token_values, tok);
        self->next_at = lastpos;
        keep_part(self, part_kinds[type], lastpos);
    }
}

static madi_str_t *getnexttoken(madi_parser_t *self, token_type_t type) {
    vec_t *tt = self->token_types;

    if (VEC_COUNT(tt) < 1)
        readtoken(self);

    if (VEC_COUNT(tt) > 0 ? (token_type_t)(intptr_t)VEC_AT_PTR(tt, 0) == type : type == NONE) {
        vec_ptr_shift(tt);
        self->token_at = self->next_at;
        return vec_ptr_shift(self->token_values);
    }
    return NULL;
}

// For mistakes that don't stop it from reading the rest, so a lenient one finds all of them
static void report(madi_parser_t *self, int line, madi_str_t *text) {
    madi_vm_t *vm = MADI_VM;

    if (!self->is_lenient) {
        // The error is there, and not where the statement starts
        self->line = line;
        vm->current_instr = madi_instr_new_empty(self);
        madi_vm_raise_cstr(vm, "%s", text);
    }

    if (self->problems == NULL)
        self->problems = madi_list_new(vm);

    madi_list_t *one = madi_list_new(vm);

    vec_ptr_push(MADI_SEQ_DATA(self->problems), MADI_OBJ(one));
    vec_ptr_push(MADI_SEQ_DATA(one), MADI_OBJ(madi_num_new_from_int(vm, line)));
    vec_ptr_push(MADI_SEQ_DATA(one), MADI_OBJ(text));
}

// whitespace
static READFUNC(readpad) {
    madi_str_t *tok;
    vec_t *types = self->token_types;

    // Most of the time there's none, which is quick to see
    if (VEC_COUNT(types) < 1)
        readtoken(self);

    if (VEC_COUNT(types) > 0) {
        token_type_t type = (token_type_t)(intptr_t)VEC_AT_PTR(types, 0);

        if (type != WS2 && type != COMMENT)
            return 0;
    }

    if (getnexttoken(self, WS2) != NULL)
        return 1;
    else if ((tok = getnexttoken(self, COMMENT)) != NULL) {
        vec_remove(MADI_SEQ_DATA(tok), 0);
        vec_ptr_push(self->comments, tok);

        // See allow_idle in old_code.madi
        if (is_text(MADI_SEQ_DATA(tok), "*idle*#"))
            self->allows_idle = true;

        return 1;
    }
    return 0;
}

// expr - obj /message[arguments...] +argument ...
static READFUNC(readobj);
static READFUNC(readmessage);
static bool is_next(madi_parser_t *self, token_type_t type, const char *text);
// Like in total := price, and then + tax on the next line. With -x the sign belongs to the x
static void check_loose_sign(madi_parser_t *self) {
    if (self->allows_idle || VEC_COUNT(self->token_types) == 0 ||
        (token_type_t)(intptr_t)vec_ptr_get(self->token_types, 0) != OP)
        return;

    madi_str_t *sign = vec_ptr_get(self->token_values, 0);
    uint32_t first = vec_str_get(MADI_SEQ_DATA(sign), 0), next = CHARCURR(self);
    bool is_loose = !ISINSIDE(self) || CHARIN(next, WS);
    int start = self->next_at;

    // These have something better to say
    if (first == '@' || first == '$' || (first == '.' && !is_loose))
        return;

    if (!is_loose && VEC_COUNT(MADI_SEQ_DATA(sign)) == 1 && CHARIN(first, "+-*!~"))
        return;

    // Right after a ( it's a value that's missing, or one with a space before it
    while (start > 0 && CHARIN(CHARAT(self, start - 1), SPACE))
        start--;

    if (start == 0 || CHARIN(CHARAT(self, start - 1), NEWLINE)) {
        madi_str_t *text = madi_str_new_from_cstr(MADI_VM, "Nothing is before ");

        vec_concat(MADI_SEQ_DATA(text), MADI_SEQ_DATA(sign));
        vec_concat(
            MADI_SEQ_DATA(text),
            MADI_SEQ_DATA(madi_str_new_from_cstr(MADI_VM, ". Over more than one line, it goes at the end of a line")));
        report(self, self->line, text);
    }
}

static READFUNC(readexpr) {
    while (readpad(self)) {
    }

    check_loose_sign(self);

    if (is_next(self, OP, "&&") || is_next(self, OP, "||"))
        madi_vm_raise_cstr(MADI_VM,
                           "Nothing is before && or ||. Over more than one line, they go at the end of a line");

    int old_ops_length = self->ops_length;

    self->ops_length = VEC_COUNT(self->ops);

    if (readobj(self)) {
        while (1)
            if (!readmessage(self))
                break;
        shiftreduce(self, NULL);
        get_last(vec_ptr_peek(self->words))->opts |= MADI_INSTR_IS_END;
        self->ops_length = old_ops_length;
        return 1;

    } else {
        self->ops_length = old_ops_length;
        return 0;
    }
}

static noreturn void raise_comma(madi_parser_t *self, int line) {
    self->line = line;
    madi_vm_raise_cstr(MADI_VM,
                       "Write ; and not , between what's in { }, as in Player { x = 0; y = 20 }. A , is for [ ] "
                       "and arguments. madi format changes that in a whole file");
}

static noreturn void raise_semicolon(madi_parser_t *self, int line) {
    self->line = line;
    madi_vm_raise_cstr(MADI_VM,
                       "Write , and not ; between arguments and between what's in [ ], as in "
                       "{ a, b | [a, b] }. madi format changes that in a whole file");
}

// receiver - part 1
static noreturn void raise_group(madi_parser_t *self) {
    madi_vm_raise_cstr(MADI_VM, "Parentheses hold one expression, as in (1 + 2) * 3. A list is [1, 2]");
}

// A group is a value in parentheses, and not the arguments of a call
static madi_instr_t *getexprs(madi_parser_t *self, bool is_group) {
    madi_instr_t *first, *last, *expr;

    bool was_result = self->is_result;

    self->is_result = false;
    first = last = madi_instr_new_empty(self);

    while (readexpr(self)) {
        if (is_group && last != first)
            raise_group(self);

        expr = vec_ptr_pop(self->words);
        link_next(last, expr);
        last = get_last(expr);

        // After a new line, the next one doesn't need a comma
        if (self->is_terminated)
            continue;

        if (getnexttoken(self, TERMINATOR) != NULL) {
            if (is_group)
                raise_group(self);

            raise_semicolon(self, self->line);
        }

        if (getnexttoken(self, COMMA) == NULL)
            break;
    }

    self->is_result = was_result;
    return cut_before(first->next);
}

// When the end is missing, the start says more about where the mistake is
static void go_to_start(madi_parser_t *self, int line) {
    if (!ISINSIDE(self))
        self->line = line;
}

// These were for everything before them, see old_code.madi
static void check_old_dot(madi_parser_t *self, const madi_str_t *tok) {
    static const char *old[] = {".>", "@>", "~>"};

    for (size_t i = 0; i < sizeof(old) / sizeof(old[0]); i++) {
        if (is_text(MADI_SEQ_DATA(tok), old[i])) {
            madi_vm_raise_cstr(
                MADI_VM,
                "There is no %s anymore. Put parentheses around what comes before it, as in (1 + 2)%sname. "
                "madi format changes that in a whole file",
                tok,
                madi_str_new_from_data(MADI_VM, MADI_SEQ_DATA(tok)->first, 1));
        }
    }
}

static noreturn void raise_arrow(madi_parser_t *self) {
    madi_vm_raise_cstr(
        MADI_VM,
        "-> says what a function gives, as in { n : Number -> Number | n }. To call a method on everything "
        "before it, use parentheses and a dot, as in (1 + 2).to_string");
}

// The arrow used to call a method on everything before it, so this can be older code
static void check_slips(madi_parser_t *self) {
    if (getnexttoken(self, RESULT) != NULL)
        raise_arrow(self);

    // Like in list[0]
    if (getnexttoken(self, VEC_BEGIN) != NULL)
        madi_vm_raise_cstr(MADI_VM, "[ ] only makes lists. To take an item, write list.at(0) or list(0)");
}

// Like in { x | return x }, where the x would be a value of its own that nobody asked for
static noreturn void raise_not_ended(madi_parser_t *self, madi_instr_t *last) {
    static const char *hints[][2] = {
        {"return", "return needs parentheses around the value, as in return(x)"},
        {"throw", "throw needs parentheses around the message, as in throw('no tea left')"},
        {"if", "if needs parentheses around the condition, as in if(x > 5) { ... }"},
        {"while", "while needs parentheses around the condition, as in while(x > 5) { ... }"},
        {"for",
         "There is no for. To go over a list, write list.each { v | ... }, or 1.to(9).each { n | ... } for numbers"},
        {"def", "There is no def. To make a function, write add := { a, b | a + b }"},
        {"function", "There is no word function. To make one, write add := { a, b | a + b }"},
        {"func", "There is no func. To make a function, write add := { a, b | a + b }"},
        {"fn", "There is no fn. To make a function, write add := { a, b | a + b }"},
        {"let", "There is no let. To make a variable, write x := 5"},
        {"var", "There is no var. To make a variable, write x := 5"},
        {"const", "There is no const. To make a name that can't change, write Limit := 5"},
        {"class",
         "There is no class. Write Dog := type { name : String }, or Puppy := type(Dog) { ... } for one with a parent"},
        {"struct", "There is no struct. To say which fields something has, write Tea := type { name : String }"},
        {"import", "There is no import. For what's in other.madi, write other := use('other')"},
        {"not", "There is no not. Write !x"},
    };
    madi_str_t *rest = madi_parser_get_rest(self);

    // The not in x := not y
    while (last->type == MADI_INSTR_TYPE_APPLY && last->v != NULL)
        last = get_last(MADI_INSTR(last->v));

    if (last->type == MADI_INSTR_TYPE_SCOPE_MSG) {
        for (size_t i = 0; i < sizeof(hints) / sizeof(hints[0]); i++) {
            if (is_text(MADI_SEQ_DATA(last->v), hints[i][0]))
                madi_vm_raise_cstr(MADI_VM, hints[i][1]);
        }
    }

    if (rest == NULL)
        madi_vm_raise_cstr(MADI_VM, "Cannot find the end of an expression");

    if (is_text(MADI_SEQ_DATA(rest), "and"))
        madi_vm_raise_cstr(MADI_VM, "There is no and. Write &&");

    if (is_text(MADI_SEQ_DATA(rest), "or"))
        madi_vm_raise_cstr(MADI_VM, "There is no or. Write ||");

    if (vec_str_cmp_cstr(MADI_SEQ_DATA(rest), "catch") == 0 || vec_str_cmp_cstr(MADI_SEQ_DATA(rest), "finally") == 0)
        madi_vm_raise_cstr(
            MADI_VM, "%s needs a try before it, as in try { ... } %s { ... }, or a line of its own", rest, rest);

    madi_vm_raise_cstr(MADI_VM, "%s has to be on a new line, or have a sign or a ; before it", rest);
}

// ( expr1, expr2, expr3, ... )
static int read_parentheses(madi_parser_t *self, bool is_group) {
    int line = self->line;

    if (getnexttoken(self, GROUP_BEGIN) == NULL)
        return 0;
    else {
        madi_instr_t *list = madi_instr_new(self);

        list->type = MADI_INSTR_TYPE_GROUP;
        list->v = MADI_OBJ(getexprs(self, is_group));
        vec_ptr_push(self->words, list);

        if (getnexttoken(self, GROUP_END) != NULL)
            return 1;

        check_slips(self);
        go_to_start(self, line);
        madi_vm_raise_cstr(MADI_VM, "Cannot find ) to close group");
    }
}

// ( expr )
static READFUNC(readgroup) {
    return read_parentheses(self, true);
}

// [ expr1, expr2, expr3, ... ]
static READFUNC(readlist) {
    int line = self->line;

    if (getnexttoken(self, VEC_BEGIN) == NULL)
        return 0;
    else {
        madi_instr_t *list = madi_instr_new(self);

        list->type = MADI_INSTR_TYPE_LIST;
        list->v = MADI_OBJ(getexprs(self, false));
        vec_ptr_push(self->words, list);

        if (getnexttoken(self, VEC_END) != NULL)
            return 1;

        check_slips(self);
        go_to_start(self, line);
        madi_vm_raise_cstr(MADI_VM, "Cannot find ] to close list");
    }
}

// The type after -> in { n : Number -> Number | ... }
static void split_maybe(madi_parser_t *self, madi_instr_t *type);
static madi_instr_t *readresult(madi_parser_t *self) {
    bool was_result = self->is_result;

    self->is_result = true;

    if (!readexpr(self))
        raise_arrow(self);

    self->is_result = was_result;

    madi_instr_t *result = vec_ptr_pop(self->words);

    while (readpad(self)) {
    }

    split_maybe(self, result);
    return result;
}

// Whether an expression in a function can end here. The others say what's wrong by themselves
static bool is_end(madi_parser_t *self) {
    if (VEC_COUNT(self->token_types) < 1)
        readtoken(self);

    if (VEC_COUNT(self->token_types) < 1)
        return true;

    token_type_t type = (token_type_t)(intptr_t)vec_ptr_get(self->token_types, 0);

    return type == FUNC_SEP || type == FUNC_END || type == RESULT || type == GROUP_END || type == VEC_END;
}

// { arg1, arg2 | expr1; expr2; expr3; ... }
static madi_instr_t *applymacros(madi_parser_t *self, madi_instr_t *it);
static READFUNC(readfunc) {
    int line = self->line;

    if (getnexttoken(self, FUNC_BEGIN) == NULL)
        return 0;
    else {
        int start_at = self->token_at;
        madi_instr_t *first, *last, *expr, *sig_def = NULL, *result_def = NULL;
        bool has_sep = false, was_result = self->is_result;

        // The lines with the first of each. Which one is wrong is only known at the | or the end
        int comma = 0, semicolon = 0;

        self->is_result = false;

        first = last = madi_instr_new_empty(self);

        do {
            while (readpad(self)) {
            }

            if (!has_sep && result_def == NULL && getnexttoken(self, RESULT) != NULL)
                result_def = readresult(self);

            if (getnexttoken(self, FUNC_SEP) != NULL) {
                if (!has_sep && semicolon > 0)
                    raise_semicolon(self, semicolon);

                has_sep = true;
                comma = 0;
                sig_def = cut_before(first->next);
                last = first;
                last->next = NULL;

            } else if (result_def != NULL && !has_sep) {
                raise_arrow(self);

            } else if (readexpr(self)) {
                expr = vec_ptr_pop(self->words);
                link_next(last, expr);
                last = get_last(expr);

                if (!self->is_terminated) {
                    if (getnexttoken(self, TERMINATOR) != NULL) {
                        semicolon = semicolon > 0 ? semicolon : self->line;

                    } else if (getnexttoken(self, COMMA) != NULL) {
                        if (has_sep)
                            raise_comma(self, self->line);

                        comma = comma > 0 ? comma : self->line;

                    } else if (!is_end(self)) {
                        check_slips(self);
                        raise_not_ended(self, last);
                    }
                }

                continue;

            } else {
                break;
            }
        } while (1);

        self->is_result = was_result;
        first = madi_instr_new_func(self, cut_before(first->next));
        MADI_LFUNC(first->v)->cf.sig_def = sig_def;
        MADI_LFUNC(first->v)->cf.result_def = result_def;
        vec_ptr_push(self->words, first);
        first->start = start_at;
        madi_coverage_place(self, first, start_at);

        if (getnexttoken(self, FUNC_END) != NULL) {
            if (comma > 0)
                raise_comma(self, comma);

            first->end = self->token_at + 1;
            return 1;
        }

        check_slips(self);
        go_to_start(self, line);
        madi_vm_raise_cstr(MADI_VM, "Cannot find } to close function");
    }
}

// Whether the ? right before this has nothing after it, like in Map(String, List(Integer)?)
static bool is_argument_end(madi_parser_t *self) {
    if (VEC_COUNT(self->token_types) < 1)
        readtoken(self);

    if (VEC_COUNT(self->token_types) < 1)
        return false;

    token_type_t type = (token_type_t)(intptr_t)vec_ptr_get(self->token_types, 0);

    return type == GROUP_END ||
           (type == TERMINATOR && is_text(MADI_SEQ_DATA(MADI_OBJ(vec_ptr_get(self->token_values, 0))), ","));
}

// Whether what was read last is a type, like in x : List(Integer)
static bool is_in_type(madi_parser_t *self) {
    if (self->is_result)
        return true;

    for (int i = self->ops_length; i < VEC_COUNT(self->ops); i++) {
        if (is_text(MADI_SEQ_DATA(MADI_INSTR(VEC_AT_PTR(self->ops, i))->v), ":"))
            return true;
    }

    return false;
}

// msg chain - receiver + receiver
static madi_instr_t *new_own_message(madi_parser_t *self, const char *name);
static READFUNC(readop) {
    madi_str_t *tok = getnexttoken(self, OP);

    if (tok == NULL)
        return 0;

    check_old_dot(self, tok);

    if (is_text(MADI_SEQ_DATA(tok), "?") && (is_in_type(self) || is_argument_end(self))) {
        // x : List(Integer)? is x : List(Integer)._maybe, and with Integer.from(0, 9)? the dot comes first
        madi_instr_t *maybe = new_own_message(self, ".");

        shiftreduce(self, maybe);
        vec_ptr_pop(self->ops);
        maybe->v = MADI_OBJ(madi_str_new_from_cstr(MADI_VM, "_maybe"));
        append(vec_ptr_peek(self->words), maybe);
        return 1;

    } else {
        // Without a level of its own it would be like +=
        if (is_text(MADI_SEQ_DATA(tok), "~="))
            madi_vm_raise_cstr(MADI_VM,
                               "There is no ~=. To ask if both are the very same object, write a.same_object?(b). "
                               "madi format changes that in a whole file");

        // In old code these could hide a variable around the block, see old_code.madi
        bool may_hide = is_text(MADI_SEQ_DATA(tok), ":=*") || is_text(MADI_SEQ_DATA(tok), ":*");

        if (may_hide)
            vec_slice(MADI_SEQ_DATA(tok), 0, -1);

        madi_instr_t *op = madi_instr_new_message(self, tok);

        if (may_hide)
            MADI_SET_OPTION(op->opts, MADI_INSTR_MAY_HIDE);

        shiftreduce(self, op);

        if (!readobj(self)) {
            madi_vm_raise_cstr(MADI_VM, "Cannot find expression after binary operator");

        } else {
            MADI_SET_OPTION(op->opts, MADI_INSTR_HAS_MSG_ARGS);
            return 1;
        }
    }
}

static READFUNC(readmessage) {
    while (readpad(self)) {
    }

    if (!self->is_terminated && (readop(self)))
        return 1;
    return 0;
}

// receiver - part 2
static READFUNC(readmsg) {
    // msg[], msg {}, msg[] {}, ...
    madi_str_t *tok = getnexttoken(self, WORD);

    if (tok == NULL)
        return 0;
    vec_ptr_push(self->words, madi_instr_new_scope_message(self, tok));
    return 1;
}

static bool is_next(madi_parser_t *self, token_type_t type, const char *text) {
    if (VEC_COUNT(self->token_types) < 1)
        readtoken(self);

    return VEC_COUNT(self->token_types) > 0 && (token_type_t)(intptr_t)vec_ptr_get(self->token_types, 0) == type &&
           is_text(MADI_SEQ_DATA(MADI_OBJ(vec_ptr_get(self->token_values, 0))), text);
}

static READFUNC(readunaryop) {
    // + receiver
    madi_str_t *tok = getnexttoken(self, OP);

    if (tok == NULL)
        return 0;

    check_old_dot(self, tok);

    if (is_text(MADI_SEQ_DATA(tok), "$"))
        madi_vm_raise_cstr(
            MADI_VM,
            "There is no $ in front of a value anymore. Write x.to_string, or \"{x}\" for a text with it. "
            "madi format changes the old ones in a whole file");

    // @hello is what's under the name, without calling it
    if (is_text(MADI_SEQ_DATA(tok), "@")) {
        madi_str_t *name = getnexttoken(self, WORD);

        if (name == NULL)
            madi_vm_raise_cstr(MADI_VM, "@ needs a name after it, as in @hello. To make a list, write [x]");

        madi_instr_t *get = madi_instr_new_scope_message(self, name);

        MADI_SET_OPTION(get->opts, MADI_INSTR_IS_GET);
        vec_ptr_push(self->words, get);
        return 1;
    }

    // -5.abs is 5, since the - belongs to the number
    bool is_whole = is_text(MADI_SEQ_DATA(tok), "!");

    if (is_text(MADI_SEQ_DATA(tok), "-")) {
        while (readpad(self)) {
        }

        is_whole =
            VEC_COUNT(self->token_types) > 0 && (token_type_t)(intptr_t)vec_ptr_get(self->token_types, 0) != NUMBER;
    }

    if (!readobj(self)) {
        madi_vm_raise_cstr(MADI_VM, "Cannot find expression after unary operator");

    } else {
        // !x.y is !(x.y), and -x.y is -(x.y)
        if (is_whole) {
            int old_ops_length = self->ops_length;

            self->ops_length = VEC_COUNT(self->ops);

            while (!self->is_terminated && (is_next(self, OP, ".") || is_next(self, OP, "@") || is_next(self, OP, "~")))
                readop(self);

            shiftreduce(self, NULL);
            self->ops_length = old_ops_length;
        }

        madi_instr_t *arg = vec_ptr_peek(self->words);

        // ~name() starts what name() calls
        if (is_text(MADI_SEQ_DATA(tok), "~")) {
            if (arg->type != MADI_INSTR_TYPE_SCOPE_MSG)
                madi_vm_raise_cstr(MADI_VM, "A ~ needs a name after it");

            // This would start what the name stands for, and then wait for it to call the rest
            if (arg->next == NULL && is_next(self, OP, ".")) {
                madi_vm_raise_cstr(
                    MADI_VM,
                    "A ~ in front only starts %s. To start what comes after the dot, write ~ in place of it, "
                    "as in %s~name",
                    MADI_STR(arg->v),
                    MADI_STR(arg->v));
            }

            MADI_SET_OPTION(arg->opts, MADI_INSTR_IS_START);
            return 1;
        }

        // /arg[] -> /arg[]
        if (is_text(MADI_SEQ_DATA(tok), ".")) {
            // Like in 1..3 and ."{name}"
            if (arg->v == NULL || !MADI_OBJ_IS_TYPE(arg->v, MADI_VM->t_str) ||
                (arg->type == MADI_INSTR_TYPE_STR && arg->next != NULL && arg->next->type == MADI_INSTR_TYPE_APPLY_MSG))
                madi_vm_raise_cstr(MADI_VM, "A dot needs a name after it");

            arg->type = MADI_INSTR_TYPE_SELF_MSG;

            // +arg[] -> arg[] /+[]

        } else {
            append(arg, madi_instr_new_message(self, tok));
        }
        return 1;
    }
}

static READFUNC(readchar) {
    madi_str_t *tok = getnexttoken(self, MADI_CHAR_DATA);

    if (tok == NULL)
        return 0;
    else {
        uint32_t c = 0;

        madi_str_unescape(tok);
        text_get(MADI_SEQ_DATA(tok), 3, &c);
        vec_ptr_push(self->words, madi_instr_new_char(self, c));
        return 1;
    }
}

static READFUNC(readnum) {
    madi_str_t *tok = getnexttoken(self, NUMBER);

    if (tok == NULL)
        return 0;
    else {
        madi_num_t *num = madi_num_new_from_str(tok);

        if (num == NULL)
            madi_vm_raise_cstr(MADI_VM, "%s is not a number", tok);

        vec_ptr_push(self->words, madi_instr_new_number(self, num->data));
        return 1;
    }
}

static READFUNC(readstr) {
    madi_str_t *tok = getnexttoken(self, STRING);

    if (tok == NULL)
        return 0;
    else {
        vec_slice(MADI_SEQ_DATA(tok), 1, -1);
        madi_str_unescape(tok);
        vec_ptr_push(self->words, madi_instr_new_str(self, tok));
        return 1;
    }
}

// Not from the start, since that would take the comment of another message
static madi_instr_t *new_own_message(madi_parser_t *self, const char *name) {
    madi_instr_t *message = madi_instr_new_scope_message(self, madi_str_new_from_cstr(MADI_VM, name));

    message->type = MADI_INSTR_TYPE_APPLY_MSG;
    return message;
}

static void add_to_text(madi_parser_t *self, madi_instr_t *text, madi_instr_t *more) {
    madi_instr_t *join = new_own_message(self, "++");

    MADI_SET_OPTION(join->opts, MADI_INSTR_HAS_MSG_ARGS);
    link_next(join, madi_instr_new_arglist(self, more));
    append(text, join);
}

static bool is_definition(madi_instr_t *self) {
    for (; self != NULL; self = self->next) {
        if (self->type == MADI_INSTR_TYPE_APPLY_MSG &&
            (is_text(MADI_SEQ_DATA(self->v), ":") || is_text(MADI_SEQ_DATA(self->v), ":=") ||
             is_text(MADI_SEQ_DATA(self->v), "=")))
            return true;
    }

    return false;
}

// The part of a text from { to }
static madi_instr_t *read_value(madi_parser_t *self, int line) {
    static const char *message = "Text in double quotes needs a value between { and }. Write \\{ for a plain {";

    while (readpad(self)) {
    }

    // Like in "{\"name\": 1}"
    madi_str_t *next = vec_ptr_get(self->token_values, 0);

    if (next != NULL && vec_str_get(MADI_SEQ_DATA(next), 0) == '\\')
        madi_vm_raise_cstr(MADI_VM, message);

    if (!readexpr(self)) {
        go_to_start(self, line);
        madi_vm_raise_cstr(MADI_VM, message);
    }

    madi_instr_t *value = vec_ptr_pop(self->words), *last = get_last(value);

    check_slips(self);

    // On its own a text is a mistake, since "{" ++ x ++ "}" has " ++ x ++ " between { and }
    if (getnexttoken(self, FUNC_END) == NULL || is_definition(value) ||
        (value == last && value->type == MADI_INSTR_TYPE_STR)) {
        go_to_start(self, line);
        madi_vm_raise_cstr(MADI_VM, message);
    }

    MADI_CLEAR_OPTION(last->opts, MADI_INSTR_IS_END);
    link_next(last, new_own_message(self, "to_string"));
    return value;
}

// "{name}: {sum}" is the same as '' ++ name.to_string ++ ': ' ++ sum.to_string
static READFUNC(readtext) {
    int line = self->line;
    madi_str_t *tok = getnexttoken(self, TEXT_PART);

    if (tok == NULL)
        return 0;

    vec_slice(MADI_SEQ_DATA(tok), 1, -1);
    madi_str_unescape(tok);

    madi_instr_t *text = madi_instr_new_str(self, tok);
    token_type_t type;

    do {
        add_to_text(self, text, read_value(self, line));

        // Only the } was read, so the text goes on right here
        int start = self->text_at;

        type = read_to_value(self);
        keep_part(self, "more", start);
        tok = madi_str_new_from_data(MADI_VM, MADI_SEQ_DATA(self->text)->first + start, self->text_at - start - 1);
        madi_str_unescape(tok);

        if (VEC_COUNT(MADI_SEQ_DATA(tok)) > 0)
            add_to_text(self, text, madi_instr_new_str(self, tok));
    } while (type == TEXT_PART);

    self->is_terminated = 0;
    vec_ptr_push(self->words, text);
    return 1;
}

// The words after a call with a block, and what follows each, like in if (x) { ... } else if (y) { ... }. Anyone can
// name an argument after a word, so which ones a function has is only known when it's called
static void readwords(madi_parser_t *self, madi_instr_t *args) {
    for (;;) {
        while (readpad(self)) {
        }

        // On another line it's a call of its own
        madi_str_t *word = self->is_terminated ? NULL : getnexttoken(self, WORD);

        if (word == NULL)
            return;

        madi_instr_t *block = readobj(self) ? vec_ptr_pop(self->words) : NULL;
        madi_instr_t *last = block != NULL ? get_last(block) : NULL;

        // Like in catch (e) { ... }
        if (last != NULL && last->type == MADI_INSTR_TYPE_APPLY && vec_str_cmp_cstr(MADI_SEQ_DATA(word), "catch") == 0)
            madi_vm_raise_cstr(MADI_VM, "What catch gets goes into its block, as in catch { e | ... }");

        // The other call only runs if it's needed
        if (last != NULL && last->type == MADI_INSTR_TYPE_APPLY && last->v != NULL &&
            get_last(MADI_INSTR(last->v))->type == MADI_INSTR_TYPE_FUNC)
            block = last = madi_instr_new_func(self, block);

        if (last == NULL || block != last || last->type != MADI_INSTR_TYPE_FUNC)
            madi_vm_raise_cstr(MADI_VM, "%s needs a block after it", word);

        block->word = word;
        append(MADI_INSTR(args->v), block);
        MADI_SET_OPTION(args->opts, MADI_INSTR_HAS_WORDS);
    }
}

static READFUNC(readobj) {
    madi_vm_check_stack(MADI_VM);

    while (readpad(self)) {
    }

    self->is_terminated = 0;

    if (readchar(self) || readnum(self) || readstr(self) || readtext(self) || readgroup(self) || readlist(self) ||
        readfunc(self) || readmsg(self) || readunaryop(self)) {
        if (VEC_COUNT(self->words) > 0) {
            madi_instr_t *o = MADI_INSTR(vec_ptr_peek(self->words));

            if (o->type == MADI_INSTR_TYPE_GROUP) {
                o = MADI_INSTR(MADI_INSTR(vec_ptr_pop(self->words))->v);

                if (o == NULL) {
                    madi_vm_raise_cstr(MADI_VM, "Group must contain at least one expression");

                } else {
                    // The expression around the group may go on after it
                    MADI_CLEAR_OPTION(get_last(o)->opts, MADI_INSTR_IS_END);
                    vec_ptr_push(self->words, o);
                }
            }
        }

        while (1) {
            while (readpad(self)) {
            }

            if (!self->is_terminated) {
                madi_instr_t *args;
                bool has_block = false;

                if (!read_parentheses(self, false))
                    args = NULL;
                else
                    args = vec_ptr_pop(self->words);

                while (readpad(self)) {
                }

                if (!self->is_terminated && readfunc(self)) {
                    madi_instr_t *f = vec_ptr_pop(self->words);

                    has_block = true;

                    if (args == NULL)
                        args = madi_instr_new_arglist(self, f);

                    else if (args->v == NULL)
                        args->v = MADI_OBJ(f);

                    else
                        append(MADI_INSTR(args->v), f);
                }

                if (args != NULL) {
                    madi_instr_t *obj = get_last(vec_ptr_peek(self->words));

                    args->type = MADI_INSTR_TYPE_APPLY;
                    args->line = obj->line;
                    link_next(obj, args);

                    if (obj->type == MADI_INSTR_TYPE_SCOPE_MSG && !MADI_HAS_OPTION(obj->opts, MADI_INSTR_IS_GET))
                        obj->opts |= MADI_INSTR_HAS_MSG_ARGS;

                    if (has_block) {
                        readwords(self, args);

                        // It isn't clear whether these would be for the block or for what the call gives
                        if (!self->is_terminated && getnexttoken(self, GROUP_BEGIN) != NULL)
                            madi_vm_raise_cstr(MADI_VM,
                                               "( can't come after a block that's given to a call. To take an item "
                                               "of what the call gives, write .at(0). To call the block, put it "
                                               "in parentheses");
                    }

                } else {
                    break;
                }

            } else {
                break;
            }
        }
        return 1;
    }
    return 0;
}

// real parse
static void start(madi_parser_t *self, const madi_str_t *text) {
    self->text = text;
    self->source = self->is_counted || MADI_VM->coverage != NULL
                       ? madi_coverage_hash_text(self->made_from != NULL ? self->made_from : text)
                       : 0;
    self->err = NULL;
    self->text_at = 0;
    self->token_at = 0;
    self->next_at = 0;
    self->line = self->first_line > 0 ? self->first_line : 1;
    self->column = 1;
    vec_clear(self->token_types);
    vec_clear(self->token_values);
    vec_clear(self->words);
    vec_clear(self->ops);
    vec_clear(self->comments);
    vec_clear(self->names);
    vec_clear(self->name_lines);
    self->problems = NULL;
    self->allows_idle = false;
    self->idle = NULL;
    self->ops_length = 0;
    self->is_terminated = 0;
    self->is_result = false;

    if (ISCURR(self, "#")) {
        CHARNEXT(self);
        CHARNEXTUNTIL(self, NEWLINE);
        keep_part(self, "comment", 0);
    }
}

madi_instr_t *madi_parser_parse(madi_parser_t *self, const madi_str_t *text) {
    start(self, text);
    return madi_instr_new_more(self);
}

// Reads everything now, so that the result can run many times
madi_instr_t *madi_parser_parse_all(madi_parser_t *self, const madi_str_t *text) {
    madi_instr_t *first = NULL, *last = NULL, *instr;

    madi_parser_parse(self, text);

    while ((instr = madi_parser_get_more(self)) != NULL) {
        if (last == NULL)
            first = instr;

        else
            link_next(last, instr);

        // Each part ends by asking for more
        while (instr->type != MADI_INSTR_TYPE_MORE)
            instr = instr->next;

        last = instr->prev;
        last->next = NULL;
    }

    return first;
}

// What it stopped at instead of the end, such as a } without a {. Nothing after that runs. NULL if there's none
madi_str_t *madi_parser_get_rest(madi_parser_t *self) {
    return VEC_COUNT(self->token_values) > 0 ? vec_ptr_get(self->token_values, 0) : NULL;
}

// A function or file while its code is looked at
struct around {
    struct around *outer;
    int from;        // Where its names start
    bool is_block;   // Handed to a call, so it belongs to the function around it
    bool has_fields; // What := makes in it isn't a variable, as in type { ... }
};

static void add_name(madi_parser_t *self, madi_obj_t *name, int line) {
    vec_ptr_push(self->names, name);
    vec_ptr_push(self->name_lines, (void *)(intptr_t)line);
}

// Names that a file asks for with needs are there from the start. That's what the line says
#define IS_NEEDED (-1)

static void add_needs(madi_parser_t *self, madi_instr_t *args) {
    for (; args != NULL; args = args->next) {
        uint32_t first = args->type == MADI_INSTR_TYPE_SCOPE_MSG ? vec_str_get(MADI_SEQ_DATA(args->v), 0) : 0;

        if (first >= 'A' && first <= 'Z')
            add_name(self, args->v, IS_NEEDED);
    }
}

static bool is_needed(madi_parser_t *self, madi_obj_t *name) {
    VEC_EACH_PTR(self->names, i, other, {
        if ((intptr_t)VEC_AT_PTR(self->name_lines, i) == IS_NEEDED && VEC_EQ(MADI_SEQ_DATA(name), MADI_SEQ_DATA(other)))
            return true;
    });

    return false;
}

// A name with a capital letter stays the same, so it can't stand for something else in a part of the program. Fields
// of a type don't count, since those have a dot in front
static bool check_fixed_name(madi_parser_t *self, madi_obj_t *name, int line, struct around *in) {
    madi_vm_t *vm = MADI_VM;
    uint32_t first = vec_str_get(MADI_SEQ_DATA(name), 0);

    if (first < 'A' || first > 'Z' || self->allows_idle || in->has_fields)
        return true;

    int end = in->from;
    char text[80];

    for (struct around *at = in->outer; at != NULL; at = at->outer) {
        for (int i = end - 1; i >= at->from && !at->has_fields; i--) {
            if (!VEC_EQ(MADI_SEQ_DATA(name), MADI_SEQ_DATA(VEC_AT_PTR(self->names, i))))
                continue;

            int old_line = (int)(intptr_t)VEC_AT_PTR(self->name_lines, i);

            if (old_line == IS_NEEDED)
                continue;

            madi_str_t *message = madi_str_new_from_darray(vm, MADI_SEQ_DATA(name));

            snprintf(text, sizeof(text), " is already on line %d", old_line);
            vec_concat(MADI_SEQ_DATA(message),
                       MADI_SEQ_DATA(madi_str_new_from_cstr(vm, old_line > 0 ? text : " is already an argument")));
            vec_concat(MADI_SEQ_DATA(message),
                       MADI_SEQ_DATA(madi_str_new_from_cstr(
                           vm, ", and a name with a capital letter stays the same. This needs another name")));
            report(self, line, message);
            return false;
        }

        end = at->from;
    }

    // Names that a file has to ask for are only there if it does. Madi itself can make all of them
    if (vm->library == NULL || vm->is_loading)
        return true;

    if (madi_obj_get_slot(MADI_OBJ(vm->core), name) == NULL && !is_needed(self, name))
        return true;

    if (vm->rsrc != NULL && madi_vm_is_library(vm, vm->rsrc->rsrc))
        return true;

    madi_str_t *message = madi_str_new_from_cstr(vm, "Madi has ");

    vec_concat(MADI_SEQ_DATA(message), MADI_SEQ_DATA(name));
    vec_concat(MADI_SEQ_DATA(message), MADI_SEQ_DATA(madi_str_new_from_cstr(vm, " already. This needs another name")));
    report(self, line, message);
    return false;
}

// What's wrong with a statement that only works something out, as the last part of it says, or NULL. A call may always
// do something, and so may a name
static bool is_name(madi_instr_t *self, const char *name);
static const char *explain_idle(madi_instr_t *last) {
    static const char *value = "Nothing uses this value. Do something with it, or leave it out",
                      *changes[] = {":=", ":", "=", "?", "!"}, *compares[] = {"==", "!=", "<=", ">="},
                      *logic[] = {"&&", "||", "|||", "&&*", "||*", "|||*"};

    switch (last->type) {
    case MADI_INSTR_TYPE_STR:
    case MADI_INSTR_TYPE_CHAR:
    case MADI_INSTR_TYPE_NUM:
    case MADI_INSTR_TYPE_LIST:
    case MADI_INSTR_TYPE_FUNC:
        return value;
    case MADI_INSTR_TYPE_SCOPE_MSG:
        return MADI_HAS_OPTION(last->opts, MADI_INSTR_IS_GET) ? value : NULL;
    case MADI_INSTR_TYPE_SLOT_MSG:
        return value;
    case MADI_INSTR_TYPE_APPLY_MSG:
    case MADI_INSTR_TYPE_APPLY:
        break;
    default:
        return NULL;
    }

    madi_instr_t *args = last->type == MADI_INSTR_TYPE_APPLY ? last : NULL, *sign = args != NULL ? last->prev : last;

    if (sign == NULL || sign->type != MADI_INSTR_TYPE_APPLY_MSG)
        return NULL;

    uint32_t first = vec_str_get(MADI_SEQ_DATA(sign->v), 0);

    if (is_alpha(first) || first >= 128)
        return NULL;

    // Like in !x and -x
    if (args == NULL) {
        return first == '-' || first == '+'
                   ? "Nothing uses this value. If it belongs to the line before, end that one with the sign"
                   : value;
    }

    for (size_t i = 0; i < sizeof(changes) / sizeof(changes[0]); i++) {
        if (is_name(sign, changes[i]))
            return NULL;
    }

    for (size_t i = 0; i < sizeof(compares) / sizeof(compares[0]); i++) {
        if (is_name(sign, compares[i]))
            return i == 0 ? "This only compares, and nothing uses the answer. To change something, write = and not =="
                          : value;
    }

    // As in ready && start()
    for (size_t i = 0; i < sizeof(logic) / sizeof(logic[0]); i++) {
        if (is_name(sign, logic[i]))
            return args->v != NULL ? explain_idle(get_last(MADI_INSTR(args->v))) : NULL;
    }

    // += and the others like it
    return vec_str_get(MADI_SEQ_DATA(sign->v), -1) == '=' ? NULL : value;
}

// The last part of the statement that starts there
static madi_instr_t *get_end(madi_instr_t *first) {
    while (first->next != NULL &&
           (first->next->type == MADI_INSTR_TYPE_APPLY_MSG || first->next->type == MADI_INSTR_TYPE_SLOT_MSG ||
            first->next->type == MADI_INSTR_TYPE_APPLY))
        first = first->next;

    return first;
}

static void report_idle(madi_parser_t *self, const char *text, int line) {
    // It can be there for its sign, or for a block in it
    for (int i = 0; self->problems != NULL && i < VEC_COUNT(MADI_SEQ_DATA(self->problems)); i++) {
        madi_obj_t *one = vec_ptr_get(MADI_SEQ_DATA(self->problems), i);

        if (MADI_NUM_TO_INDEX(vec_ptr_get(MADI_SEQ_DATA(one), 0)) == line)
            return;
    }

    if (!self->allows_idle)
        report(self, line, madi_str_new_from_cstr(MADI_VM, text));
}

// Looks at all lines of a function but the last one, which is what it gives
static void check_idle(madi_parser_t *self, madi_instr_t *first) {
    while (first != NULL) {
        madi_instr_t *last = get_end(first);
        const char *text = last->next != NULL ? explain_idle(last) : NULL;

        if (text != NULL)
            report_idle(self, text, first->line);

        first = last->next;
    }
}

static bool is_name(madi_instr_t *self, const char *name) {
    return is_text(MADI_SEQ_DATA(self->v), name);
}

// What a { } is for the call that gets it. The ones that are kept under a name are functions of their own
static void set_role(madi_instr_t *call, struct around *to) {
    static const char *keep[] = {":=", ":", "=", "+=", "set!"}, *fields[] = {"type", "extend", "action", "word"};

    to->is_block = true;

    if (call == NULL || (call->type != MADI_INSTR_TYPE_SCOPE_MSG && call->type != MADI_INSTR_TYPE_SELF_MSG &&
                         call->type != MADI_INSTR_TYPE_APPLY_MSG && call->type != MADI_INSTR_TYPE_SLOT_MSG))
        return;

    for (size_t i = 0; i < sizeof(keep) / sizeof(keep[0]); i++) {
        if (is_name(call, keep[i]))
            to->is_block = false;
    }

    if (call->type == MADI_INSTR_TYPE_SCOPE_MSG && is_name(call, "read_only"))
        to->is_block = false;

    for (size_t i = 0; i < sizeof(fields) / sizeof(fields[0]); i++) {
        if (is_name(call, fields[i]))
            to->has_fields = true;
    }

    // Language.new { dish := word { ... } }
    if (is_name(call, "new") && call->prev != NULL && call->prev->type == MADI_INSTR_TYPE_SCOPE_MSG &&
        is_name(call->prev, "Language"))
        to->has_fields = true;

    if (to->has_fields)
        to->is_block = false;
}

static void report_hidden(madi_parser_t *self, madi_str_t *name, int line, int old_line) {
    madi_vm_t *vm = MADI_VM;
    madi_str_t *text = madi_str_new_from_cstr(vm, "Cannot redefine ");
    char where[80] = ", which is an argument of the function around this block";
    uint32_t first = vec_str_get(MADI_SEQ_DATA(name), 0);

    if (old_line > 0)
        snprintf(where, sizeof(where), ", which is already on line %d, around this block", old_line);

    vec_concat(MADI_SEQ_DATA(text), MADI_SEQ_DATA(name));
    vec_concat(MADI_SEQ_DATA(text), MADI_SEQ_DATA(madi_str_new_from_cstr(vm, where)));

    // A name with a capital letter can't change
    if (old_line == 0 || first < 'A' || first > 'Z') {
        vec_concat(MADI_SEQ_DATA(text), MADI_SEQ_DATA(madi_str_new_from_cstr(vm, ". To change it, write ")));
        vec_concat(MADI_SEQ_DATA(text), MADI_SEQ_DATA(name));
        vec_concat(MADI_SEQ_DATA(text), MADI_SEQ_DATA(madi_str_new_from_cstr(vm, " = and not :=")));
    }

    vec_concat(MADI_SEQ_DATA(text), MADI_SEQ_DATA(madi_str_new_from_cstr(vm, ". A new variable needs another name")));

    report(self, line, text);
}

// total := 0; list.each { v | total := total + v } would leave the outer one at 0. So a block can't make a variable
// with a name that's already there around it, up to the function that it's in
static void define_name(madi_parser_t *self, madi_instr_t *sign, madi_obj_t *name, bool is_same, struct around *in) {
    int end = in->from;

    for (struct around *at = in; at->is_block && !MADI_HAS_OPTION(sign->opts, MADI_INSTR_MAY_HIDE); at = at->outer) {
        for (int i = end - 1; i >= at->outer->from && !at->outer->has_fields; i--) {
            if ((intptr_t)VEC_AT_PTR(self->name_lines, i) != IS_NEEDED &&
                VEC_EQ(MADI_SEQ_DATA(name), MADI_SEQ_DATA(VEC_AT_PTR(self->names, i)))) {
                report_hidden(self, MADI_STR(name), sign->line, (int)(intptr_t)VEC_AT_PTR(self->name_lines, i));
                return;
            }
        }

        end = at->outer->from;
    }

    if (!is_same && !MADI_HAS_OPTION(sign->opts, MADI_INSTR_MAY_HIDE))
        check_fixed_name(self, name, sign->line, in);

    add_name(self, name, sign->line);
}

// The names in front of a | or in [a, b] := list. With a sign they're variables that it makes there, and otherwise
// arguments
static void add_names(madi_parser_t *self, madi_instr_t *it, madi_instr_t *sign, struct around *in) {
    for (; it != NULL; it = it->next) {
        if (it->type == MADI_INSTR_TYPE_LIST)
            add_names(self, MADI_INSTR(it->v), sign, in);

        if (it->type != MADI_INSTR_TYPE_SCOPE_MSG)
            continue;

        // [a, b] := [1, 2] as an argument with a default
        if (is_name(it, "[]:=")) {
            add_names(self, MADI_LFUNC(MADI_INSTR(it->next->v)->v)->cf.sig_def, sign, in);
            continue;
        }

        bool is_typed = madi_instr_get_name_kind(it) == MADI_NAME_KIND_DEFINE;

        // Something like x : A : B has none, and running it says what's wrong
        if (is_typed && (it->next == NULL || it->next->type != MADI_INSTR_TYPE_APPLY || it->next->v == NULL))
            continue;

        madi_obj_t *name = is_typed ? MADI_INSTR(it->next->v)->v : it->v;

        // others...
        if (vec_str_get(MADI_SEQ_DATA(name), -1) == '.') {
            name = madi_obj_clone(name);
            vec_slice(MADI_SEQ_DATA(name), 0, -3);
        }

        if (sign == NULL) {
            check_fixed_name(self, name, it->line, in);
            add_name(self, name, 0);

        } else if (vec_str_cmp_cstr(MADI_SEQ_DATA(name), "_") != 0) {
            define_name(self, sign, name, false, in);
        }
    }
}

// The call is what gets the code as its arguments, if that's known
static void
check_hidden(madi_parser_t *self, madi_instr_t *first, struct around *in, bool is_args, madi_instr_t *call) {
    madi_vm_check_stack(MADI_VM);

    for (madi_instr_t *it = first; it != NULL; it = it->next) {
        madi_instr_t *next = it->next;

        if (it->type == MADI_INSTR_TYPE_FUNC) {
            struct around inner = {.outer = in, .from = VEC_COUNT(self->names)};

            // Not for { ... }() or { ... }.name
            if (is_args &&
                (next == NULL || (next->type != MADI_INSTR_TYPE_APPLY && next->type != MADI_INSTR_TYPE_APPLY_MSG)))
                set_role(call, &inner);

            add_names(self, MADI_LFUNC(it->v)->cf.sig_def, NULL, &inner);

            // What's in a default is code like any other
            for (madi_instr_t *i = MADI_LFUNC(it->v)->cf.sig_def; i != NULL; i = i->next) {
                if (i->type == MADI_INSTR_TYPE_APPLY && i->v != NULL)
                    check_hidden(self, MADI_INSTR(i->v), &inner, true, i->prev);
            }

            check_hidden(self, MADI_LFUNC(it->v)->first, &inner, false, NULL);
            check_idle(self, MADI_LFUNC(it->v)->first);
            vec_limit(self->names, inner.from);
            vec_limit(self->name_lines, inner.from);

        } else if (it->type == MADI_INSTR_TYPE_LIST) {
            check_hidden(self, MADI_INSTR(it->v), in, false, NULL);

        } else if (it->type == MADI_INSTR_TYPE_APPLY && it->v != NULL) {
            check_hidden(self, MADI_INSTR(it->v), in, true, it->prev);

            if (in->outer == NULL && it->prev != NULL && it->prev->type == MADI_INSTR_TYPE_SCOPE_MSG &&
                is_name(it->prev, "needs"))
                add_needs(self, MADI_INSTR(it->v));

            if (it->prev != NULL && it->prev->type == MADI_INSTR_TYPE_SCOPE_MSG &&
                madi_instr_get_name_kind(it->prev) == MADI_NAME_KIND_DEFINE &&
                MADI_INSTR(it->v)->type == MADI_INSTR_TYPE_STR) {
                madi_instr_t *name = MADI_INSTR(it->v), *value = name->next;

                // Money := Money gives it to those who get this scope, and it's the same one
                bool is_same = value != NULL && value->type == MADI_INSTR_TYPE_SCOPE_MSG && value->next == NULL &&
                               VEC_EQ(MADI_SEQ_DATA(name->v), MADI_SEQ_DATA(value->v));

                define_name(self, it->prev, name->v, is_same, in);
            }

            if (it->prev != NULL && it->prev->type == MADI_INSTR_TYPE_SCOPE_MSG && is_name(it->prev, "[]:="))
                add_names(self, MADI_LFUNC(MADI_INSTR(it->v)->v)->cf.sig_def, it->prev, in);
        }
    }
}

madi_instr_t *madi_parser_get_more(madi_parser_t *self) {
    struct around file = {0};
    madi_instr_t *first = NULL;

    if (readexpr(self)) {
        first = vec_ptr_pop(self->words);

        madi_instr_t *last = get_last(first);

        append(first, madi_instr_new_more(self));
        first = applymacros(self, first);
        check_hidden(self, first, &file, false, NULL);

        // There's something after the one before
        if (self->idle != NULL)
            report_idle(self, self->idle, self->idle_line);

        self->idle = explain_idle(get_end(first));
        self->idle_line = first->line;

        if (self->is_terminated)
            goto done;

        if (getnexttoken(self, TERMINATOR) != NULL)
            goto done;

        if (getnexttoken(self, COMMA) != NULL)
            raise_comma(self, self->line);

        // The last expression can end with the text
        if (!ISINSIDE(self) && VEC_COUNT(self->token_types) == 0)
            goto done;

        check_slips(self);
        raise_not_ended(self, last);
    }

    check_slips(self);

    if (!self->is_lenient) {
        madi_str_t *rest = madi_parser_get_rest(self);

        // What comes after it would never run
        if (rest != NULL)
            madi_vm_raise_cstr(MADI_VM, "There's a %s too many", rest);
    }
done:
    assert(VEC_COUNT(self->words) == 0);
    assert(VEC_COUNT(self->ops) == 0);
    return first;
}

// name : Date? -> name : Date._maybe, and shop.Order? -> shop.Order._maybe
static void split_maybe(madi_parser_t *self, madi_instr_t *type) {
    if (type->type != MADI_INSTR_TYPE_SCOPE_MSG || MADI_HAS_OPTION(type->opts, MADI_INSTR_IS_GET))
        return;

    while (type->next != NULL && !MADI_HAS_OPTION(type->opts, MADI_INSTR_IS_END))
        type = type->next;

    if (type->type != MADI_INSTR_TYPE_SCOPE_MSG && type->type != MADI_INSTR_TYPE_APPLY_MSG)
        return;

    vec_t *name = MADI_SEQ_DATA(type->v);
    uint32_t first = vec_str_get(name, 0);

    if (!(('a' <= first && first <= 'z') || ('A' <= first && first <= 'Z')) || vec_str_get(name, -1) != '?')
        return;

    madi_instr_t *maybe = new_own_message(self, "_maybe"), *rest = type->next;

    type->v = MADI_OBJ(madi_str_new_from_darray(MADI_VM, name));
    vec_limit(MADI_SEQ_DATA(type->v), -1);
    maybe->line = type->line;
    link_next(type, maybe);

    if (rest != NULL) {
        MADI_CLEAR_OPTION(type->opts, MADI_INSTR_IS_END);
        MADI_SET_OPTION(maybe->opts, MADI_INSTR_IS_END);
        link_next(maybe, rest);
    }
}

// The arguments of List(Tea?), Map(String, Tea?) and functions of the program that give a type, such as Stack(Tea?).
// Their names start with a big letter. Only what's between the parentheses of List and Map is always a type, so for
// the others a name like open? is a variable
static void split_maybes(madi_parser_t *self, madi_instr_t *maker) {
    uint32_t first = vec_str_get(MADI_SEQ_DATA(maker->v), 0);

    if (first < 'A' || 'Z' < first || MADI_HAS_OPTION(maker->opts, MADI_INSTR_IS_GET | MADI_INSTR_IS_END) ||
        maker->next == NULL || maker->next->type != MADI_INSTR_TYPE_APPLY)
        return;

    bool is_known = is_text(MADI_SEQ_DATA(maker->v), "List") || is_text(MADI_SEQ_DATA(maker->v), "Map");

    for (madi_instr_t *i = MADI_INSTR(maker->next->v); i != NULL; i = i->next) {
        uint32_t letter = i->type == MADI_INSTR_TYPE_SCOPE_MSG ? vec_str_get(MADI_SEQ_DATA(i->v), 0) : 0;

        if (is_known || ('A' <= letter && letter <= 'Z'))
            split_maybe(self, i);

        while (i->next != NULL && !MADI_HAS_OPTION(i->opts, MADI_INSTR_IS_END))
            i = i->next;
    }
}

static bool has_args(madi_instr_t *self) {
    return self != NULL && self->type == MADI_INSTR_TYPE_APPLY && self->v != NULL;
}

// For x : Integer := 1. Only says which type it is if that's one word
static noreturn void raise_typed(madi_parser_t *self, madi_instr_t *name, int line) {
    madi_vm_t *vm = MADI_VM;
    madi_instr_t *type = name->next;
    bool is_maybe = type->next != NULL && type->next->type == MADI_INSTR_TYPE_APPLY_MSG &&
                    is_text(MADI_SEQ_DATA(type->next->v), "_maybe");
    bool is_word =
        type->type == MADI_INSTR_TYPE_SCOPE_MSG && (type->next == NULL || (is_maybe && type->next->next == NULL));

    self->line = line;
    madi_vm_raise_cstr(vm,
                       "After a type, write = and not :=, as in %s : %s%s = ... "
                       "madi format changes that in a whole file",
                       name->v,
                       is_word ? type->v : MADI_OBJ(madi_str_new_from_cstr(vm, "Type")),
                       madi_str_new_from_cstr(vm, is_maybe && is_word ? "?" : ""));
}

// x := 1 -> := @['x' 1 ], and the same for x = 1, x : Integer, .x = 1, y.x = 1 and y@x = 1
static void move_name(madi_parser_t *self, madi_instr_t *sign) {
    madi_instr_t *name = sign->prev, *args = sign->next, *more = args->next;

    // With y@x the sign is a message for y, and the others are found where the name would be
    sign->type = name->type == MADI_INSTR_TYPE_SLOT_MSG ? MADI_INSTR_TYPE_APPLY_MSG : name->type;

    if (name->prev != NULL)
        link_next(name->prev, sign);
    else
        cut_before(sign);

    cut_before(name)->type = MADI_INSTR_TYPE_STR;
    link_next(name, MADI_INSTR(args->v));
    args->v = MADI_OBJ(name);

    // x : Integer = 1 -> := @['x' Integer 1 ]
    if (more != NULL && more->type == MADI_INSTR_TYPE_APPLY_MSG && has_args(more->next) &&
        (is_text(MADI_SEQ_DATA(more->v), "=") || is_text(MADI_SEQ_DATA(more->v), ":="))) {
        if (is_text(MADI_SEQ_DATA(more->v), ":="))
            raise_typed(self, name, more->line);

        madi_instr_t *all = more->next;

        append(name, MADI_INSTR(all->v));
        all->v = MADI_OBJ(name);
        sign->v = MADI_OBJ(madi_str_new_from_cstr(MADI_VM_OF(sign), ":="));
        link_next(sign, all);
    }
}

// Arguments of a function
struct param {
    madi_instr_t *first, *end; // Its code, and what comes after it
    madi_instr_t *value;       // What it is if it's left out, or NULL
    bool is_rest;
};

enum { MAX_PARAMS = 100 };

static bool is_named(madi_instr_t *self, const char *name) {
    return (self->type == MADI_INSTR_TYPE_SCOPE_MSG || self->type == MADI_INSTR_TYPE_SELF_MSG) &&
           vec_str_cmp_cstr(MADI_SEQ_DATA(self->v), name) == 0;
}

// Where the value starts in := @['x' Integer 1 ] and := @['x' 1 ]
static madi_instr_t *find_value(madi_instr_t *args) {
    madi_instr_t *first = MADI_INSTR(args->v)->next, *i = first->next;

    while (i != NULL && (i->type == MADI_INSTR_TYPE_APPLY || i->type == MADI_INSTR_TYPE_APPLY_MSG ||
                         i->type == MADI_INSTR_TYPE_SLOT_MSG))
        i = i->next;

    return i != NULL ? i : first;
}

static noreturn void raise_param(madi_parser_t *self, madi_instr_t *at, const char *message) {
    self->line = at->line;
    madi_vm_raise_cstr(MADI_VM, message);
}

static void check_item_params(madi_parser_t *self, madi_instr_t *first) {
    for (madi_instr_t *i = first; i != NULL; i = i->next) {
        if (i->type == MADI_INSTR_TYPE_LIST)
            check_item_params(self, MADI_INSTR(i->v));

        else if (is_named(i, ":=") || is_named(i, "=") || is_named(i, "[]:="))
            raise_param(self,
                        i,
                        "An item in [ ] can't have a default, since the list has to have all of them. To get the "
                        "others, end with a name like others...");
    }
}

static struct param read_param(madi_parser_t *self, madi_instr_t *first) {
    struct param result = {.first = first, .end = first->next};
    madi_str_t *name =
        first->type == MADI_INSTR_TYPE_SCOPE_MSG || first->type == MADI_INSTR_TYPE_SELF_MSG ? MADI_STR(first->v) : NULL;

    if (first->type == MADI_INSTR_TYPE_LIST)
        check_item_params(self, MADI_INSTR(first->v));

    if (is_named(first, "="))
        raise_param(self,
                    first,
                    "A default without a type needs :=, as in { name := 'you' | ... }. With a type it's "
                    "{ name : String = 'you' | ... }");

    if (is_named(first, "[]:=")) {
        check_item_params(self, MADI_LFUNC(MADI_INSTR(first->next->v)->v)->cf.sig_def);
        result.value = MADI_INSTR(first->next->v)->next;
        result.end = first->next->next;

    } else if ((is_named(first, ":") || is_named(first, ":=")) && has_args(first->next)) {
        name = MADI_STR(MADI_INSTR(first->next->v)->v);
        result.end = first->next->next;

        if (is_named(first, ":="))
            result.value = find_value(first->next);
    }

    result.is_rest = name != NULL && vec_str_get(MADI_SEQ_DATA(name), -1) == '.' &&
                     vec_str_get(MADI_SEQ_DATA(name), -2) == '.' && vec_str_get(MADI_SEQ_DATA(name), -3) == '.';

    if (result.value != NULL && result.is_rest)
        raise_param(self, first, "An argument that takes the rest can't have a default. It's an empty list then");

    if (result.value != NULL && first->type == MADI_INSTR_TYPE_SELF_MSG)
        raise_param(self, first, "An argument like .name sets a field, and can't have a default");

    return result;
}

// Adds an argument without its default. Returns the last one
static madi_instr_t *add_param(madi_instr_t *last, struct param *param) {
    madi_instr_t *copy;

    if (param->value != NULL && param->first->type == MADI_INSTR_TYPE_SCOPE_MSG && is_named(param->first, "[]:=")) {
        copy = madi_instr_copy(MADI_LFUNC(MADI_INSTR(param->first->next->v)->v)->cf.sig_def, NULL);

    } else if (param->value != NULL) {
        madi_vm_t *vm = MADI_VM_OF(param->first);
        madi_instr_t *name = MADI_INSTR(param->first->next->v);

        copy = madi_instr_copy(param->first, param->end);

        if (param->value == name->next) {
            // Without a type it's only the name
            copy->v = name->v;
            copy->start = name->start;
            copy->opts &= (uint8_t)~MADI_INSTR_HAS_MSG_ARGS;
            copy->next = NULL;

        } else {
            copy->v = MADI_OBJ(madi_str_new_from_cstr(vm, ":"));
            copy->next->v = MADI_OBJ(madi_instr_copy(name, param->value));
        }

    } else {
        copy = madi_instr_copy(param->first, param->end);
    }

    link_next(last, copy);
    last = get_last(copy);
    MADI_SET_OPTION(last->opts, MADI_INSTR_IS_END);
    return last;
}

// Adds a statement that gives the argument its value. Returns the last instruction
static madi_instr_t *add_default(madi_parser_t *self, madi_instr_t *last, struct param *param) {
    madi_instr_t *copy;

    if (param->is_rest) {
        // others... is an empty list
        bool is_typed = is_named(param->first, ":");
        madi_instr_t *name = is_typed ? madi_instr_copy(MADI_INSTR(param->first->next->v), NULL)
                                      : madi_instr_new_str(self, MADI_STR(param->first->v));
        madi_instr_t *list = madi_instr_new_empty(self);

        name->v = madi_obj_clone(name->v);
        vec_limit(MADI_SEQ_DATA(name->v), -3);
        list->type = MADI_INSTR_TYPE_LIST;
        append(name, list);
        copy = madi_instr_new_scope_message(self, madi_str_new_from_cstr(MADI_VM, ":="));
        MADI_SET_OPTION(copy->opts, MADI_INSTR_HAS_MSG_ARGS);
        link_next(copy, madi_instr_new_arglist(self, name));
        copy->line = copy->next->line = name->line = list->line = param->first->line;

    } else {
        copy = madi_instr_copy(param->first, param->end);
    }

    link_next(last, copy);
    last = get_last(copy);
    MADI_SET_OPTION(last->opts, MADI_INSTR_IS_END);
    return last;
}

// With { a, b := 2, c := 3 | ... }, a call can have one, two or three arguments. Each of them gets code of its own.
// What isn't there is defined at its start, so { a | b := 2; c := 3; ... } is one of them. After that, they're the same
// as cases that someone wrote
static void make_cases(madi_parser_t *self, madi_lfunc_t *whole) {
    struct param params[MAX_PARAMS];
    int count = 0, first = -1, last = -1, rest = -1;
    madi_instr_t *doc = NULL, *i = whole->cf.sig_def;

    if (i != NULL && i->type == MADI_INSTR_TYPE_STR) {
        doc = i;
        i = i->next;
    }

    while (i != NULL) {
        // Nobody writes that many, and without a default nothing else has to know
        if (count == MAX_PARAMS) {
            if (first >= 0)
                raise_param(self, i, "A function with defaults can't have more than 100 arguments");

            return;
        }

        params[count] = read_param(self, i);
        i = params[count].end;

        if (params[count].is_rest)
            rest = count;

        if (params[count].value != NULL) {
            if (rest >= 0)
                raise_param(
                    self, params[count].first, "An argument with a default has to come before one like others...");

            if (first >= 0 && last != count - 1)
                raise_param(self,
                            params[count].first,
                            "Arguments with a default have to be next to each other. Otherwise it isn't clear which "
                            "ones are left out");

            first = first < 0 ? count : first;
            last = count;
        }

        count++;
    }

    if (first < 0)
        return;

    madi_vm_t *vm = MADI_VM;
    madi_list_t *cases = madi_list_new(vm);

    // From all arguments to only those without a default
    for (int given = last + 1; given >= first; given--) {
        madi_instr_t *sigs = madi_instr_new_empty(self), *start = madi_instr_new_empty(self), *end = sigs;

        if (doc != NULL) {
            link_next(end, madi_instr_copy(doc, doc->next));
            end = end->next;
        }

        for (int at = 0; at < count; at++) {
            if (at < given || (at > last && at != rest) || (at == rest && given > last))
                end = add_param(end, &params[at]);
        }

        end = start;

        for (int at = given; at < count; at++) {
            if (at <= last || (at == rest && given <= last))
                end = add_default(self, end, &params[at]);
        }

        if (whole->first != NULL) {
            link_next(end, madi_instr_copy(whole->first, NULL));
            start->next->has_defaults = end != start;
            end->next->is_body = end != start;
        }

        madi_lfunc_t *one = madi_lfunc_new(vm, NULL, cut_before(start->next));

        one->cf.sig_def = cut_before(sigs->next);
        one->cf.result_def = whole->cf.result_def;
        one->whole = whole;
        vec_ptr_push(MADI_SEQ_DATA(cases), MADI_OBJ(one));
    }

    whole->cases = cases;
}

// [a, b] := list -> []:= @[{ [a, b] | } list ]
static void move_pattern(madi_parser_t *self, madi_instr_t *sign) {
    madi_instr_t *list = sign->prev, *args = sign->next;

    if (list->prev != NULL && !MADI_HAS_OPTION(list->prev->opts, MADI_INSTR_IS_END))
        madi_vm_raise_cstr(MADI_VM, "%s needs a name before it and a value after it", sign->v);

    for (madi_instr_t *i = MADI_INSTR(list->v); i != NULL; i = i->next) {
        if (i->type == MADI_INSTR_TYPE_SELF_MSG)
            raise_param(self, i, "[a, b] := list only makes variables. For a field, write .a = list.at(0)");
    }

    if (list->prev != NULL)
        link_next(list->prev, sign);
    else
        cut_before(sign);

    madi_instr_t *func = madi_instr_new_func(self, NULL);

    func->line = list->line;
    cut_before(list)->next = NULL;
    MADI_LFUNC(func->v)->cf.sig_def = list;
    link_next(func, MADI_INSTR(args->v));
    args->v = MADI_OBJ(func);
    sign->type = MADI_INSTR_TYPE_SCOPE_MSG;
    sign->v = MADI_OBJ(madi_str_share_name(madi_str_new_from_cstr(MADI_VM, "[]:=")));
}

static madi_instr_t *applymacros(madi_parser_t *self, madi_instr_t *it) {
    madi_instr_t *first = it;

    madi_vm_check_stack(MADI_VM);

    for (; it != NULL; it = it->next) {
        if (it->type == MADI_INSTR_TYPE_FUNC) {
            MADI_LFUNC(it->v)->cf.sig_def = applymacros(self, MADI_LFUNC(it->v)->cf.sig_def);
            MADI_LFUNC(it->v)->first = applymacros(self, MADI_LFUNC(it->v)->first);
            make_cases(self, MADI_LFUNC(it->v));

        } else if (it->type == MADI_INSTR_TYPE_APPLY || it->type == MADI_INSTR_TYPE_LIST) {
            it->v = MADI_OBJ(applymacros(self, MADI_INSTR(it->v)));

            if (it->type == MADI_INSTR_TYPE_APPLY && it->v != NULL && it->prev != NULL &&
                (it->prev->type == MADI_INSTR_TYPE_SCOPE_MSG || it->prev->type == MADI_INSTR_TYPE_APPLY_MSG))
                split_maybes(self, it->prev);

        } else if (it->type == MADI_INSTR_TYPE_APPLY_MSG &&
                   (is_text(MADI_SEQ_DATA(it->v), ":") || is_text(MADI_SEQ_DATA(it->v), "=") ||
                    is_text(MADI_SEQ_DATA(it->v), ":="))) {
            madi_instr_t *name = it->prev, *args = it->next;

            if (is_text(MADI_SEQ_DATA(it->v), ":") && args != NULL && args->v != NULL)
                split_maybe(self, MADI_INSTR(args->v));

            // It can be read as a sign too, such as =x
            if (name == NULL || !has_args(args))
                madi_vm_raise_cstr(MADI_VM, "%s needs a name before it and a value after it", it->v);

            if (name->type == MADI_INSTR_TYPE_SCOPE_MSG && MADI_HAS_OPTION(name->opts, MADI_INSTR_IS_GET))
                madi_vm_raise_cstr(MADI_VM, "@%s only gets the value. To change it, leave out the @", name->v);

            if (name->type == MADI_INSTR_TYPE_SELF_MSG || name->type == MADI_INSTR_TYPE_SCOPE_MSG ||
                name->type == MADI_INSTR_TYPE_APPLY_MSG || name->type == MADI_INSTR_TYPE_SLOT_MSG) {
                if (name == first)
                    first = it;

                move_name(self, it);

            } else if (name->type == MADI_INSTR_TYPE_APPLY) {
                // list @[1 ] /= @[2 ] -> list[] /@= @[1 2 ]
                madi_instr_t *atargs = name;

                if (atargs->v == NULL || atargs->prev == NULL)
                    madi_vm_raise_cstr(MADI_VM, "Cannot assign to a call without arguments");

                name = name->prev;
                name->opts &= ~MADI_INSTR_HAS_MSG_ARGS;
                link_next(name, it);
                it->v = MADI_OBJ(madi_str_new_from_cstr(MADI_VM_OF(it), "set!"));
                append(MADI_INSTR(atargs->v), MADI_INSTR(args->v));
                args->v = atargs->v;

            } else if (name->type == MADI_INSTR_TYPE_LIST && is_text(MADI_SEQ_DATA(it->v), ":=")) {
                if (name == first)
                    first = it;

                move_pattern(self, it);

            } else if (name->type == MADI_INSTR_TYPE_LIST && is_text(MADI_SEQ_DATA(it->v), "=")) {
                madi_vm_raise_cstr(MADI_VM,
                                   "To take a list apart, write := and new names, as in [a, b] := list. To change "
                                   "a variable, write a = list.at(0)");
            }

        } else if (it->type == MADI_INSTR_TYPE_APPLY_MSG && MADI_HAS_OPTION(it->opts, MADI_INSTR_HAS_MSG_ARGS) &&
                   is_text(MADI_SEQ_DATA(it->v), "!")) {
            // 1 /? @[2 ]  /! @[3 ]   -> 1 /? @[2 3 ]
            // op  add(a) it  args(b) ->   op  args
            madi_instr_t *args = it->next;

            if (has_args(args)) {
                madi_instr_t *add = it->prev;

                if (has_args(add) && add->prev != NULL) {
                    madi_instr_t *op = add->prev;
                    madi_instr_t *a = MADI_INSTR(add->v), *b = applymacros(self, MADI_INSTR(args->v));

                    args->line = add->line;
                    link_next(op, args);

                    // convert b to func if op is ? for short-circuiting
                    if (b->type != MADI_INSTR_TYPE_FUNC && is_text(MADI_SEQ_DATA(op->v), "?")) {
                        b = madi_instr_new_func(self, b);
                    }

                    args->v = MADI_OBJ(a);
                    append(a, b);

                    // Both sides are done, and doing the first one again would change x.y = 1 twice
                    it = args;
                }
            }
        }
    }
    return first;
}
