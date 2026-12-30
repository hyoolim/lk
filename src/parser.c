#include "parser.h"
#include "lib.h"
#include "str.h"
#define PARSER (LK_PARSER(self))

// ext map - types
static void setprec(lk_parser_t *self, const char *op, int level, enum lk_precassoc_t assoc) {
    lk_vm_t *vm = LK_VM(self);
    lk_prec_t *prec = LK_PREC(lk_obj_alloc(vm->t_prec));

    prec->level = level;
    prec->assoc = assoc;
    *(lk_prec_t **)ht_set(self->precs, lk_str_new_from_cstr(vm, op)) = prec;
}

static void alloc_parser(lk_obj_t *self, lk_obj_t *parent) {
    (void)parent;
    PARSER->binaryops = ht_alloc(sizeof(lk_prec_t *), lk_obj_hash_code, lk_obj_key_cmp);
    PARSER->precs = ht_alloc(sizeof(lk_prec_t *), lk_obj_hash_code, lk_obj_key_cmp);
    PARSER->tokentypes = vec_ptr_alloc();
    PARSER->tokenvalues = vec_ptr_alloc();
    PARSER->words = vec_ptr_alloc();
    PARSER->ops = vec_ptr_alloc();
    PARSER->comments = vec_ptr_alloc();

    // prec map
    setprec(PARSER, "@", 100000, LK_PREC_ASSOC_LEFT); // misc
    setprec(PARSER, ".", 90000, LK_PREC_ASSOC_LEFT);
    setprec(PARSER, ":", 80000, LK_PREC_ASSOC_LEFT);
    setprec(PARSER, "**", 75000, LK_PREC_ASSOC_RIGHT); // arith
    setprec(PARSER, "*", 70000, LK_PREC_ASSOC_LEFT);
    setprec(PARSER, "/", 70000, LK_PREC_ASSOC_LEFT);
    setprec(PARSER, "//", 70000, LK_PREC_ASSOC_LEFT);
    setprec(PARSER, "%", 70000, LK_PREC_ASSOC_LEFT);
    setprec(PARSER, "+", 60000, LK_PREC_ASSOC_LEFT); // add/concat/sub
    setprec(PARSER, "++", 60000, LK_PREC_ASSOC_LEFT);
    setprec(PARSER, "-", 60000, LK_PREC_ASSOC_LEFT);
    setprec(PARSER, "$", 55000, LK_PREC_ASSOC_LEFT);
    setprec(PARSER, "==", 50000, LK_PREC_ASSOC_NON); // comparison
    setprec(PARSER, "!=", 50000, LK_PREC_ASSOC_NON);
    setprec(PARSER, "~=", 50000, LK_PREC_ASSOC_NON);
    setprec(PARSER, "<", 50000, LK_PREC_ASSOC_NON);
    setprec(PARSER, ">", 50000, LK_PREC_ASSOC_NON);
    setprec(PARSER, "<=", 50000, LK_PREC_ASSOC_NON);
    setprec(PARSER, ">=", 50000, LK_PREC_ASSOC_NON);
    setprec(PARSER, "<=>", 50000, LK_PREC_ASSOC_NON);
    setprec(PARSER, "&&", 40000, LK_PREC_ASSOC_LEFT); // logical
    setprec(PARSER, "||", 40000, LK_PREC_ASSOC_LEFT);
    setprec(PARSER, "|||", 40000, LK_PREC_ASSOC_LEFT);
    setprec(PARSER, "?", 20000, LK_PREC_ASSOC_RIGHT); // flow
    setprec(PARSER, "!", 19999, LK_PREC_ASSOC_RIGHT);

    // Below everything that makes a value, and above := and =, which take whatever it gives
    setprec(PARSER, ".>", 15000, LK_PREC_ASSOC_LEFT);
    setprec(PARSER, "@>", 15000, LK_PREC_ASSOC_LEFT);
}

static LK_OBJ_DEFMARKFUNC(mark_parser) {
    mark(LK_OBJ(PARSER->text));

    if (PARSER->binaryops != NULL) {
        HT_EACH(PARSER->binaryops, item, mark(LK_OBJ(item->key)); mark(HT_ITEM_VALUE(lk_obj_t *, item)););
    }
    if (PARSER->precs != NULL) {
        HT_EACH(PARSER->precs, item, mark(LK_OBJ(item->key)); mark(HT_ITEM_VALUE(lk_obj_t *, item)););
    }
    if (PARSER->tokenvalues != NULL) {
        VEC_EACH_PTR(PARSER->tokenvalues, i, v, mark(v));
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
}

static void free_parser(lk_obj_t *self) {
    if (PARSER->binaryops != NULL)
        ht_free(PARSER->binaryops);
    if (PARSER->precs != NULL)
        ht_free(PARSER->precs);
    if (PARSER->tokentypes != NULL)
        vec_free(PARSER->tokentypes);
    if (PARSER->tokenvalues != NULL)
        vec_free(PARSER->tokenvalues);
    if (PARSER->words != NULL)
        vec_free(PARSER->words);
    if (PARSER->ops != NULL)
        vec_free(PARSER->ops);
    if (PARSER->comments != NULL)
        vec_free(PARSER->comments);
}

void lk_parser_type_init(lk_vm_t *vm) {
    lk_obj_t *obj = vm->t_obj;

    vm->t_prec = lk_obj_alloc_type(obj, sizeof(lk_prec_t));
    vm->t_link = lk_obj_alloc_type(obj, sizeof(lk_obj_t));
    vm->t_parser = lk_obj_alloc_type(obj, sizeof(lk_parser_t));
    lk_obj_set_alloc_func(vm->t_parser, alloc_parser);
    lk_obj_set_mark_func(vm->t_parser, mark_parser);
    lk_obj_set_free_func(vm->t_parser, free_parser);
}

// ext map - funcs
static void parse_link_str(lk_obj_t *self, lk_scope_t *local) {
    lk_obj_t *result = lk_obj_alloc(VM->t_link);
    struct lk_rsrcchain rsrc = {.isstr = true, .rsrc = lk_str_new_from_cstr(VM, "(parsed)"), .prev = VM->rsrc};

    VM->rsrc = &rsrc;
    lk_instr_t *first = lk_parser_parse_all(lk_parser_new(VM), LK_STRING(ARG(0)));
    VM->rsrc = rsrc.prev;

    // Until it's put in a scope, it can't use any names
    lk_lfunc_t *code = lk_lfunc_new(VM, lk_scope_new_world(VM), first);

    SETOPT(code->cf.opts, LK_FUNCOASSIGNED);
    lk_obj_set_slot_by_cstr(result, "code", VM->t_func, LK_OBJ(code));
    RETURN(result);
}

void lk_parser_lib_init(lk_vm_t *vm) {
    lk_global_set("Link", vm->t_link);
    lk_obj_set_cfunc_lk(vm->t_link, "parse", parse_link_str, vm->t_str, NULL);
    lk_object_set(vm->t_vm, "Precedence", vm->t_prec);
    lk_object_set(vm->t_vm, "Parser", vm->t_parser);
}

// new
lk_parser_t *lk_parser_new(lk_vm_t *vm) {
    return LK_PARSER(lk_obj_alloc(vm->t_parser));
}

// eval
typedef enum tokentype_t {
    NONE = 0,
    TERMINATOR,
    WORD,
    OP,
    CHAR,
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
} tokentype_t;

// parse helpers
// helper func parent
#define READTOKENFUNC(name) tokentype_t name(lk_parser_t *self)
#define READFUNC(name) int name(lk_parser_t *self)
typedef READFUNC(readfunc_t);

// common calc on text
#define CHARAT(self, at) (vec_str_get(VEC((self)->text), (at)))
#define CHARCURR(self) (CHARAT((self), (self)->textpos))
#define CHARNEXT(self) (CHARAT((self), ++(self)->textpos))
#define CHARPREV(self) (CHARAT((self), --(self)->textpos))
#define CHARIN(c, s) (strchr((s), (c)))
#define ISINSIDE(self) (0 <= (self)->textpos && (self)->textpos < VEC_COUNT(VEC((self)->text)))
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
#define LETTER "_" ALNUM
#define NEWLINE "\n\r"
#define SPACE " \t\f\v"
#define WS SPACE NEWLINE

// Instructions are in a list that's linked both ways. These are the only ones that change the links

// Next can be NULL to end the list there
static void link_next(lk_instr_t *self, lk_instr_t *next) {
    self->next = next;

    if (next != NULL)
        next->prev = self;
}

static lk_instr_t *get_last(lk_instr_t *self) {
    while (self->next != NULL)
        self = self->next;

    return self;
}

static void append(lk_instr_t *self, lk_instr_t *more) {
    link_next(get_last(self), more);
}

// Makes it the start of a list, and returns it. It can be NULL for an empty one
static lk_instr_t *cut_before(lk_instr_t *self) {
    if (self != NULL)
        self->prev = NULL;

    return self;
}

static lk_str_t *getbinaryop(lk_parser_t *self, lk_str_t *op) {
    ht_item_t *item = ht_get(self->binaryops, op);
    return item != NULL ? HT_ITEM_VALUE(lk_str_t *, item) : op;
}

static lk_prec_t *getprec(lk_parser_t *self, lk_instr_t *op) {
    ht_item_t *item = ht_get(self->precs, op->v);
    return item != NULL ? HT_ITEM_VALUE(lk_prec_t *, item) : NULL;
}

static lk_prec_t *shiftreduce(lk_parser_t *self, lk_instr_t *op) {
    lk_prec_t *curr = op != NULL ? getprec(self, op) : NULL;

    // reduce - NULL reduces everything
    while (VEC_COUNT(self->ops) > self->opsize) {
        int is_break = 1;
        lk_instr_t *top = vec_ptr_peek(self->ops);
        vec_t *topstr = VEC(top->v);
        lk_prec_t *prev = getprec(self, top);

        if (op == NULL)
            is_break = 0;
        else {
            int curr_level, prev_level;
            enum lk_precassoc_t assoc;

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
                    assoc = LK_PREC_ASSOC_RIGHT;

                } else {
                    prev_level = 30000;
                    assoc = LK_PREC_ASSOC_LEFT;
                }
            }
            if (prev_level > curr_level)
                is_break = 0;
            else if (prev_level == curr_level) {
                if (assoc == LK_PREC_ASSOC_LEFT)
                    is_break = 0;
                else if (assoc == LK_PREC_ASSOC_NON) {
                    lk_vm_raise_cstr(VM, "Cannot chain non-associative operators");
                }
            }
        }
        if (is_break)
            break;
        else {
            lk_instr_t *arg = vec_ptr_pop(self->words);
            lk_instr_t *recv = vec_ptr_peek(self->words);

            vec_ptr_pop(self->ops);
            top->v = LK_OBJ(getbinaryop(self, LK_STRING(top->v)));
            topstr = VEC(top->v);

            // . / .> / @ / @> force RHS identifier as literal key
            if (arg->type == LK_INSTRTYPE_SCOPEMSG) {
                bool is_get = CHKOPT(arg->opts, LK_INSTROISGET);

                if (vec_str_cmp_cstr(topstr, ".") == 0 || vec_str_cmp_cstr(topstr, ".>") == 0) {
                    if (is_get)
                        lk_vm_raise_cstr(VM, "A dot needs a name after it");

                    top->type = LK_INSTRTYPE_APPLYMSG;
                    top->v = arg->v;
                    top->opts &= ~LK_INSTROHASMSGARGS;

                    if (arg->opts & LK_INSTROHASMSGARGS)
                        SETOPT(top->opts, LK_INSTROHASMSGARGS);

                    if (arg->next != NULL)
                        link_next(top, arg->next);

                    goto gotarg;

                } else if (vec_str_cmp_cstr(topstr, "@") == 0 || vec_str_cmp_cstr(topstr, "@>") == 0) {
                    if (is_get)
                        lk_vm_raise_cstr(VM, "%s needs a name after it", LK_STRING(top->v));

                    top->type = LK_INSTRTYPE_SLOTMSG;
                    top->v = arg->v;
                    top->opts &= ~LK_INSTROHASMSGARGS;

                    // In rex@bark(2) that calls what rex@bark is
                    if (arg->next != NULL)
                        link_next(top, arg->next);

                    goto gotarg;
                }
            }

            if (vec_str_cmp_cstr(topstr, "@") == 0 || vec_str_cmp_cstr(topstr, "@>") == 0)
                lk_vm_raise_cstr(VM, "%s needs a name after it", LK_STRING(top->v));

            // rec ? arg -> rec ? { arg }
            if (arg->type != LK_INSTRTYPE_FUNC && vec_str_cmp_cstr(topstr, "?") == 0) {
                arg = lk_instr_new_func(self, arg);
            }
            arg = lk_instr_new_arglist(self, arg);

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

static const tokentype_t miscmap[] = {
    /*   0 */ NONE,        NONE,      NONE, NONE,       NONE,       NONE,     NONE, NONE,
    /*   8 */ NONE,        NONE,      NONE, NONE,       NONE,       NONE,     NONE, NONE,
    /*  16 */ NONE,        NONE,      NONE, NONE,       NONE,       NONE,     NONE, NONE,
    /*  24 */ NONE,        NONE,      NONE, NONE,       NONE,       NONE,     NONE, NONE,
    /*  32 */ NONE,        NONE,      NONE, NONE,       NONE,       NONE,     NONE, NONE,
    /*  40 */ GROUP_BEGIN, GROUP_END, NONE, NONE,       TERMINATOR, NONE,     NONE, NONE,
    /*  48 */ NONE,        NONE,      NONE, NONE,       NONE,       NONE,     NONE, NONE,
    /*  56 */ NONE,        NONE,      NONE, TERMINATOR, NONE,       NONE,     NONE, NONE,
    /*  64 */ NONE,        NONE,      NONE, NONE,       NONE,       NONE,     NONE, NONE,
    /*  72 */ NONE,        NONE,      NONE, NONE,       NONE,       NONE,     NONE, NONE,
    /*  80 */ NONE,        NONE,      NONE, NONE,       NONE,       NONE,     NONE, NONE,
    /*  88 */ NONE,        NONE,      NONE, VEC_BEGIN,  NONE,       VEC_END,  NONE, NONE,
    /*  96 */ NONE,        NONE,      NONE, NONE,       NONE,       NONE,     NONE, NONE,
    /* 104 */ NONE,        NONE,      NONE, NONE,       NONE,       NONE,     NONE, NONE,
    /* 112 */ NONE,        NONE,      NONE, NONE,       NONE,       NONE,     NONE, NONE,
    /* 120 */ NONE,        NONE,      NONE, FUNC_BEGIN, NONE,       FUNC_END, NONE, NONE,
};

static READTOKENFUNC(readtoken_misc) {
    uint32_t c = CHARCURR(self);
    tokentype_t type = c < sizeof(miscmap) / sizeof(miscmap[0]) ? miscmap[c] : NONE;

    if (type == NONE)
        return NONE;
    else {
        CHARNEXT(self);
        return type;
    }
}

// whitespace
static void incline(lk_parser_t *self) {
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
            if (strchr(SPACE, CHARCURR(self)))
                continue;

            if (strchr(NEWLINE, CHARCURR(self))) {
                incline(self);
                self->isterminated = 1;
                continue;
            }
            break;
        }
        return WS2;

    } else if (ISCURR(self, NEWLINE)) {
        incline(self);
        CHARNEXT(self);
        CHARNEXTWHILE(self, SPACE);
        self->isterminated = 1;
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

            lk_vm_raise_cstr(VM, "Cannot find *# to close multi-line comment");

        } else {
            CHARNEXTUNTIL(self, NEWLINE);
            self->isterminated = 1;
            return COMMENT;
        }
    }
    return NONE;
}

// word - identifier, variable
static READTOKENFUNC(readtoken_word) {
    int lastpos = self->textpos;

    if (ISCURR(self, ALPHA)) {
        CHARNEXT(self);
        CHARNEXTWHILE(self, LETTER);

        if (ISCURR(self, "=!?"))
            CHARNEXT(self);

        // varargs suffix: consume trailing ... as part of the word
        if (ISCURR(self, ".")) {
            int dotpos = self->textpos;

            CHARNEXT(self);

            if (ISCURR(self, ".")) {
                CHARNEXT(self);

                if (ISCURR(self, ".")) {
                    CHARNEXT(self);

                } else {
                    self->textpos = dotpos;
                }

            } else {
                self->textpos = dotpos;
            }
        }
        return WORD;
    }
    self->textpos = lastpos;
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
    if (ISNOTCURR(self, WS ALNUM "{}[]();`'\"")) {
        CHARNEXT(self);
        CHARNEXTUNTIL(self, WS ALNUM "{}[]();`'\".");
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

        if (c == '{' && !self->has_plain_braces)
            return TEXT_PART;

        if (c == '\\')
            CHARNEXT(self);
    }

    lk_vm_raise_cstr(VM, "Cannot find \" to close str");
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
                lk_vm_raise_cstr(VM, "Cannot find ' to close str");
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
    if (ISCURR(self, DIGIT)) {
        int iszero = ISCURR(self, "0");

        CHARNEXT(self);

        if (iszero && ISCURR(self, "c")) {
            CHARNEXT(self);

            if (ISCURR(self, "\\"))
                CHARNEXT(self);
            CHARNEXT(self);
            return CHAR;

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
                int epos = self->textpos;

                CHARNEXT(self);

                if (ISCURR(self, "-+"))
                    CHARNEXT(self);

                if (ISCURR(self, DIGIT))
                    CHARNEXTWHILE(self, DIGIT);
                else
                    self->textpos = epos;
            }
            return NUMBER;
        }
    }
    return NONE;
}

static void readtoken(lk_parser_t *self) {
    int lastpos = self->textpos;
    tokentype_t type = NONE;

    if ((type = readtoken_misc(self)) != NONE || (type = readtoken_ws(self)) != NONE ||
        (type = readtoken_comment(self)) != NONE || (type = readtoken_word(self)) != NONE ||
        (type = readtoken_op(self)) != NONE || (type = readtoken_str(self)) != NONE ||
        (type = readtoken_num(self)) != NONE) {
        if (self->textpos > VEC_COUNT(VEC(self->text)))
            lk_vm_raise_cstr(VM, "Code ends in the middle of something");

        // Has its own copy, since a slice would keep all of the code, and names are looked up by what's in them
        lk_str_t *tok = lk_str_new_from_data(VM, VEC(self->text)->first + lastpos, self->textpos - lastpos);

        if (type == OP && (vec_str_cmp_cstr(VEC(tok), "---") == 0 || vec_str_cmp_cstr(VEC(tok), "|") == 0))
            type = FUNC_SEP;

        if (type == OP && vec_str_cmp_cstr(VEC(tok), "->") == 0)
            type = RESULT;

        vec_ptr_push(self->tokentypes, (void *)type);
        vec_ptr_push(self->tokenvalues, tok);
    }
}

static lk_str_t *getnexttoken(lk_parser_t *self, tokentype_t type) {
    vec_t *tt = self->tokentypes;

    if (VEC_COUNT(tt) < 1)
        readtoken(self);

    if ((tokentype_t)(intptr_t)vec_ptr_get(tt, 0) == type) {
        vec_ptr_shift(tt);
        return vec_ptr_shift(self->tokenvalues);
    }
    return NULL;
}

// whitespace
static READFUNC(readpad) {
    lk_str_t *tok;

    if (getnexttoken(self, WS2) != NULL)
        return 1;
    else if ((tok = getnexttoken(self, COMMENT)) != NULL) {
        vec_remove(VEC(tok), 0);
        vec_ptr_push(self->comments, tok);
        return 1;
    }
    return 0;
}

// expr - obj /message[arguments...] +argument ...
static READFUNC(readobj);
static READFUNC(readmessage);
static READFUNC(readexpr) {
    int old_opsize = self->opsize;

    self->opsize = VEC_COUNT(self->ops);

    if (readobj(self)) {
        while (1)
            if (!readmessage(self))
                break;
        shiftreduce(self, NULL);
        get_last(vec_ptr_peek(self->words))->opts |= LK_INSTROEND;
        self->opsize = old_opsize;
        return 1;

    } else {
        self->opsize = old_opsize;
        return 0;
    }
}

// receiver - part 1
static lk_instr_t *getexprs(lk_parser_t *self, tokentype_t separator) {
    lk_instr_t *first, *last, *expr;

    first = last = lk_instr_new_empty(self);

    while (readexpr(self)) {
        expr = vec_ptr_pop(self->words);
        link_next(last, expr);
        last = get_last(expr);

        if (!(self->isterminated || getnexttoken(self, separator)) != NONE)
            break;
    }

    return cut_before(first->next);
}

// When the end is missing, the start says more about where the mistake is
static void go_to_start(lk_parser_t *self, int line) {
    if (!ISINSIDE(self))
        self->line = line;
}

static noreturn void raise_arrow(lk_parser_t *self) {
    lk_vm_raise_cstr(
        VM,
        "-> says what a function gives, as in { n : Number -> Number | n }. To call a method on everything "
        "before it, write .>");
}

// It used to be what .> is now, so this can be older code
static void check_arrow(lk_parser_t *self) {
    if (getnexttoken(self, RESULT) != NULL)
        raise_arrow(self);
}

// ( expr1, expr2, expr3, ... )
static READFUNC(readgroup) {
    int line = self->line;

    if (getnexttoken(self, GROUP_BEGIN) == NULL)
        return 0;
    else {
        lk_instr_t *list = lk_instr_new(self);

        list->type = LK_INSTRTYPE_GROUP;
        list->v = LK_OBJ(getexprs(self, TERMINATOR));
        vec_ptr_push(self->words, list);

        if (getnexttoken(self, GROUP_END) != NULL)
            return 1;

        check_arrow(self);
        go_to_start(self, line);
        lk_vm_raise_cstr(VM, "Cannot find ) to close group");
    }
}

// [ expr1; expr2; expr3; ... ]
static READFUNC(readlist) {
    int line = self->line;

    if (getnexttoken(self, VEC_BEGIN) == NULL)
        return 0;
    else {
        lk_instr_t *list = lk_instr_new(self);

        list->type = LK_INSTRTYPE_LIST;
        list->v = LK_OBJ(getexprs(self, TERMINATOR));
        vec_ptr_push(self->words, list);

        if (getnexttoken(self, VEC_END) != NULL)
            return 1;

        check_arrow(self);
        go_to_start(self, line);
        lk_vm_raise_cstr(VM, "Cannot find ] to close list");
    }
}

// The type after -> in { n : Number -> Number | ... }
static void split_maybe(lk_parser_t *self, lk_instr_t *type);
static lk_instr_t *readresult(lk_parser_t *self) {
    if (!readexpr(self))
        raise_arrow(self);

    lk_instr_t *result = vec_ptr_pop(self->words);

    while (readpad(self)) {
    }

    split_maybe(self, result);
    return result;
}

// { expr1; expr2; expr3; ... }
static lk_instr_t *applymacros(lk_parser_t *self, lk_instr_t *it);
static READFUNC(readfunc) {
    int line = self->line;

    if (getnexttoken(self, FUNC_BEGIN) == NULL)
        return 0;
    else {
        lk_instr_t *first, *last, *expr, *sigdef = NULL, *resultdef = NULL;
        bool has_sep = false;

        first = last = lk_instr_new_empty(self);

        do {
            while (readpad(self)) {
            }

            if (!has_sep && resultdef == NULL && getnexttoken(self, RESULT) != NULL)
                resultdef = readresult(self);

            if (getnexttoken(self, FUNC_SEP) != NULL) {
                has_sep = true;
                sigdef = cut_before(first->next);
                last = first;
                last->next = NULL;

            } else if (resultdef != NULL && !has_sep) {
                raise_arrow(self);

            } else if (readexpr(self)) {
                expr = vec_ptr_pop(self->words);
                link_next(last, expr);
                last = get_last(expr);
                (void)(self->isterminated || getnexttoken(self, TERMINATOR));
                continue;

            } else {
                break;
            }
        } while (1);

        first = lk_instr_new_func(self, cut_before(first->next));
        LK_LFUNC(first->v)->cf.sigdef = sigdef;
        LK_LFUNC(first->v)->cf.resultdef = resultdef;
        vec_ptr_push(self->words, first);

        if (getnexttoken(self, FUNC_END) != NULL)
            return 1;

        check_arrow(self);
        go_to_start(self, line);
        lk_vm_raise_cstr(VM, "Cannot find } to close function");
    }
}

// msg chain - receiver + receiver
static READFUNC(readop) {
    lk_str_t *tok = getnexttoken(self, OP);

    if (tok == NULL)
        return 0;
    else {
        lk_instr_t *op = lk_instr_new_message(self, tok);

        shiftreduce(self, op);

        if (!readobj(self)) {
            lk_vm_raise_cstr(VM, "Cannot find expression after binary operator");

        } else {
            SETOPT(op->opts, LK_INSTROHASMSGARGS);
            return 1;
        }
    }
}

static READFUNC(readmessage) {
    while (readpad(self)) {
    }

    if (!self->isterminated && (readop(self)))
        return 1;
    return 0;
}

// receiver - part 2
static READFUNC(readmsg) {
    // msg[], msg {}, msg[] {}, ...
    lk_str_t *tok = getnexttoken(self, WORD);

    if (tok == NULL)
        return 0;
    vec_ptr_push(self->words, lk_instr_new_scope_message(self, tok));
    return 1;
}

static bool is_next(lk_parser_t *self, tokentype_t type, const char *text) {
    if (VEC_COUNT(self->tokentypes) < 1)
        readtoken(self);

    return VEC_COUNT(self->tokentypes) > 0 && (tokentype_t)(intptr_t)vec_ptr_get(self->tokentypes, 0) == type &&
           vec_str_cmp_cstr(VEC(LK_OBJ(vec_ptr_get(self->tokenvalues, 0))), text) == 0;
}

static READFUNC(readunaryop) {
    // + receiver
    lk_str_t *tok = getnexttoken(self, OP);

    if (tok == NULL)
        return 0;

    // @hello is what's under the name, without calling it
    if (vec_str_cmp_cstr(VEC(tok), "@") == 0) {
        lk_str_t *name = getnexttoken(self, WORD);

        if (name == NULL)
            lk_vm_raise_cstr(VM, "@ needs a name after it, as in @hello. To make a list, write [x]");

        lk_instr_t *get = lk_instr_new_scope_message(self, name);

        SETOPT(get->opts, LK_INSTROISGET);
        vec_ptr_push(self->words, get);
        return 1;
    }

    if (!readobj(self)) {
        lk_vm_raise_cstr(VM, "Cannot find expression after unary operator");

    } else {
        // !x.y is !(x.y)
        if (vec_str_cmp_cstr(VEC(tok), "!") == 0) {
            int old_opsize = self->opsize;

            self->opsize = VEC_COUNT(self->ops);

            while (!self->isterminated && (is_next(self, OP, ".") || is_next(self, OP, "@")))
                readop(self);

            shiftreduce(self, NULL);
            self->opsize = old_opsize;
        }

        lk_instr_t *arg = vec_ptr_peek(self->words);

        // /arg[] -> /arg[]
        if (vec_str_cmp_cstr(VEC(tok), ".") == 0) {
            // Like in 1..3 and ."{name}"
            if (arg->v == NULL || !LK_OBJ_ISTYPE(arg->v, VM->t_str) ||
                (arg->type == LK_INSTRTYPE_STRING && arg->next != NULL && arg->next->type == LK_INSTRTYPE_APPLYMSG))
                lk_vm_raise_cstr(VM, "A dot needs a name after it");

            arg->type = LK_INSTRTYPE_SELFMSG;

            // +arg[] -> arg[] /+[]

        } else {
            append(arg, lk_instr_new_message(self, tok));
        }
        return 1;
    }
}

static READFUNC(readchar) {
    lk_str_t *tok = getnexttoken(self, CHAR);

    if (tok == NULL)
        return 0;
    else {
        lk_str_unescape(tok);
        vec_ptr_push(self->words, lk_instr_new_char(self, vec_str_get(VEC(tok), 2)));
        return 1;
    }
}

static READFUNC(readnum) {
    lk_str_t *tok = getnexttoken(self, NUMBER);

    if (tok == NULL)
        return 0;
    else {
        lk_num_t *num = lk_num_new_from_str(tok);

        if (num == NULL)
            lk_vm_raise_cstr(VM, "%s is not a number", tok);

        vec_ptr_push(self->words, lk_instr_new_number(self, num->data));
        return 1;
    }
}

static READFUNC(readstr) {
    lk_str_t *tok = getnexttoken(self, STRING);

    if (tok == NULL)
        return 0;
    else {
        vec_slice(VEC(tok), 1, -1);
        lk_str_unescape(tok);
        vec_ptr_push(self->words, lk_instr_new_str(self, tok));
        return 1;
    }
}

// Not from the start, since that would take the comment of another message
static lk_instr_t *new_own_message(lk_parser_t *self, const char *name) {
    lk_instr_t *message = lk_instr_new_scope_message(self, lk_str_new_from_cstr(VM, name));

    message->type = LK_INSTRTYPE_APPLYMSG;
    return message;
}

static void add_to_text(lk_parser_t *self, lk_instr_t *text, lk_instr_t *more) {
    lk_instr_t *join = new_own_message(self, "++");

    SETOPT(join->opts, LK_INSTROHASMSGARGS);
    link_next(join, lk_instr_new_arglist(self, more));
    append(text, join);
}

static bool is_definition(lk_instr_t *self) {
    for (; self != NULL; self = self->next) {
        if (self->type == LK_INSTRTYPE_APPLYMSG &&
            (vec_str_cmp_cstr(VEC(self->v), ":") == 0 || vec_str_cmp_cstr(VEC(self->v), ":=") == 0 ||
             vec_str_cmp_cstr(VEC(self->v), "=") == 0))
            return true;
    }

    return false;
}

// The part of a text from { to }
static lk_instr_t *read_value(lk_parser_t *self, int line) {
    static const char *message = "Text in double quotes needs a value between { and }. Write \\{ for a plain {";

    while (readpad(self)) {
    }

    // Like in "{\"name\": 1}"
    lk_str_t *next = vec_ptr_get(self->tokenvalues, 0);

    if (next != NULL && vec_str_get(VEC(next), 0) == '\\')
        lk_vm_raise_cstr(VM, message);

    if (!readexpr(self)) {
        go_to_start(self, line);
        lk_vm_raise_cstr(VM, message);
    }

    lk_instr_t *value = vec_ptr_pop(self->words), *last = get_last(value);

    check_arrow(self);

    // On its own a text is a mistake, since "{" ++ x ++ "}" has " ++ x ++ " between { and }
    if (getnexttoken(self, FUNC_END) == NULL || is_definition(value) ||
        (value == last && value->type == LK_INSTRTYPE_STRING)) {
        go_to_start(self, line);
        lk_vm_raise_cstr(VM, message);
    }

    CLROPT(last->opts, LK_INSTROEND);
    link_next(last, new_own_message(self, "toString"));
    return value;
}

// "{name}: {sum}" is the same as '' ++ name.toString ++ ': ' ++ sum.toString
static READFUNC(readtext) {
    int line = self->line;
    lk_str_t *tok = getnexttoken(self, TEXT_PART);

    if (tok == NULL)
        return 0;

    vec_slice(VEC(tok), 1, -1);
    lk_str_unescape(tok);

    lk_instr_t *text = lk_instr_new_str(self, tok);
    tokentype_t type;

    do {
        add_to_text(self, text, read_value(self, line));

        // Only the } was read, so the text goes on right here
        int start = self->textpos;

        type = read_to_value(self);
        tok = lk_str_new_from_data(VM, VEC(self->text)->first + start, self->textpos - start - 1);
        lk_str_unescape(tok);

        if (VEC_COUNT(VEC(tok)) > 0)
            add_to_text(self, text, lk_instr_new_str(self, tok));
    } while (type == TEXT_PART);

    self->isterminated = 0;
    vec_ptr_push(self->words, text);
    return 1;
}

// The words after a call with a block, and what follows each, like in if (x) { ... } else if (y) { ... }. Anyone can
// name an argument after a word, so which ones a function has is only known when it's called
static void readwords(lk_parser_t *self, lk_instr_t *args) {
    for (;;) {
        while (readpad(self)) {
        }

        // On another line it's a call of its own
        lk_str_t *word = self->isterminated ? NULL : getnexttoken(self, WORD);

        if (word == NULL)
            return;

        lk_instr_t *block = readobj(self) ? vec_ptr_pop(self->words) : NULL;
        lk_instr_t *last = block != NULL ? get_last(block) : NULL;

        // The other call only runs if it's needed
        if (last != NULL && last->type == LK_INSTRTYPE_APPLY && last->v != NULL &&
            get_last(LK_INSTR(last->v))->type == LK_INSTRTYPE_FUNC)
            block = last = lk_instr_new_func(self, block);

        if (last == NULL || block != last || last->type != LK_INSTRTYPE_FUNC)
            lk_vm_raise_cstr(VM, "%s needs a block after it", word);

        block->word = word;
        append(LK_INSTR(args->v), block);
        SETOPT(args->opts, LK_INSTROHASWORDS);
    }
}

static READFUNC(readobj) {
    lk_vm_check_stack(VM);

    while (readpad(self)) {
    }

    self->isterminated = 0;

    if (readchar(self) || readnum(self) || readstr(self) || readtext(self) || readgroup(self) || readlist(self) ||
        readfunc(self) || readmsg(self) || readunaryop(self)) {
        if (VEC_COUNT(self->words) > 0) {
            lk_instr_t *o = LK_INSTR(vec_ptr_peek(self->words));

            if (o->type == LK_INSTRTYPE_GROUP) {
                o = LK_INSTR(LK_INSTR(vec_ptr_pop(self->words))->v);

                if (o == NULL) {
                    lk_vm_raise_cstr(VM, "Group must contain at least one expression");

                } else {
                    lk_instr_t *l = o;

                    while (l->next != NULL) {
                        if (l->opts & LK_INSTROEND)
                            break;
                        l = l->next;
                    }
                    if (l->next != NULL) {
                        lk_vm_raise_cstr(VM, "Group cannot contain more than one expression");

                    } else {
                        // The expression around the group may go on after it
                        CLROPT(l->opts, LK_INSTROEND);
                        vec_ptr_push(self->words, o);
                    }
                }
            }
        }

        while (1) {
            while (readpad(self)) {
            }

            if (!self->isterminated) {
                lk_instr_t *args;
                bool has_block = false;

                if (!readgroup(self))
                    args = NULL;
                else
                    args = vec_ptr_pop(self->words);

                while (readpad(self)) {
                }

                if (!self->isterminated && readfunc(self)) {
                    lk_instr_t *f = vec_ptr_pop(self->words);

                    has_block = true;

                    if (args == NULL)
                        args = lk_instr_new_arglist(self, f);

                    else if (args->v == NULL)
                        args->v = LK_OBJ(f);

                    else
                        append(LK_INSTR(args->v), f);
                }

                if (args != NULL) {
                    lk_instr_t *obj = get_last(vec_ptr_peek(self->words));

                    args->type = LK_INSTRTYPE_APPLY;
                    args->line = obj->line;
                    link_next(obj, args);

                    if (obj->type == LK_INSTRTYPE_SCOPEMSG && !CHKOPT(obj->opts, LK_INSTROISGET))
                        obj->opts |= LK_INSTROHASMSGARGS;

                    if (has_block) {
                        readwords(self, args);

                        // It isn't clear whether these would be for the block or for what the call gives
                        if (!self->isterminated && getnexttoken(self, GROUP_BEGIN) != NULL)
                            lk_vm_raise_cstr(VM,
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
static void start(lk_parser_t *self, const lk_str_t *text) {
    self->text = text;
    self->err = NULL;
    self->textpos = 0;
    self->line = 1;
    self->column = 1;
    vec_clear(self->tokentypes);
    vec_clear(self->tokenvalues);
    vec_clear(self->words);
    vec_clear(self->ops);
    vec_clear(self->comments);
    self->opsize = 0;
    self->isterminated = 0;

    if (ISCURR(self, "#")) {
        CHARNEXT(self);
        CHARNEXTUNTIL(self, NEWLINE);
    }
}

lk_instr_t *lk_parser_parse(lk_parser_t *self, const lk_str_t *text) {
    start(self, text);
    return lk_instr_new_more(self);
}

// Code from before there could be values in double quotes, written so that it means the same now
lk_str_t *lk_parser_escape_braces(lk_parser_t *self, const lk_str_t *text) {
    lk_str_t *result = lk_str_new(VM);
    int at = 0;

    start(self, text);
    self->has_plain_braces = true;

    while (at < VEC_COUNT(VEC(text))) {
        int from = self->textpos;

        readtoken(self);

        // The rest can't be read, and stays like it is
        bool is_rest = VEC_COUNT(self->tokentypes) == 0;
        int end = is_rest ? VEC_COUNT(VEC(text)) : self->textpos;
        bool is_text = !is_rest && CHARAT(self, from) == '"';

        for (; at < end; at++) {
            uint32_t c = CHARAT(self, at);

            if (is_text && c == '{')
                vec_str_push(VEC(result), '\\');

            vec_str_push(VEC(result), c);

            if (is_text && c == '\\')
                vec_str_push(VEC(result), CHARAT(self, ++at));
        }

        vec_clear(self->tokentypes);
        vec_clear(self->tokenvalues);
    }

    self->has_plain_braces = false;
    return result;
}

static void add_cstr(vec_t *text, const char *more) {
    while (*more != '\0')
        vec_str_push(text, *more++);
}

// What to add in front of each character when old code is renewed
struct renewal {
    int opens;   // How many ( go there
    bool closes; // Whether a ) goes there
    bool makes_list;
    bool takes_item; // Whether .at goes there
    bool is_gone;
};

// What's between two brackets while old code is renewed
struct nesting {
    int start; // Of the expression, or -1 if there's none yet
    bool is_text;
    bool has_assign;
    bool makes_list; // There was a @ in front of the value
};

// Goes on after a value, unless a call follows it
static void end_value(lk_parser_t *self, struct nesting *in, struct renewal *changes) {
    int at = self->textpos;

    while (at < VEC_COUNT(VEC(self->text)) && CHARIN(CHARAT(self, at), SPACE))
        at++;

    if (!in->makes_list || (at < VEC_COUNT(VEC(self->text)) && CHARIN(CHARAT(self, at), "({")))
        return;

    changes[self->textpos].makes_list = true;
    in->makes_list = false;
}

// Finds what has another meaning now:
//
//   x ->f       is x .>f
//   y := x ->f  is (y := x) .>f, since the loose dot was looser than := too
//   @x          is x.toList
//   f { ... }(0) is f { ... }.at(0), since the parentheses belonged to the whole call
static void renew_signs(lk_parser_t *self, struct renewal *changes, struct nesting *nestings) {
    bool needs_value = true, is_after_block = false;
    int last_end = 0, depth = 0;

    nestings[0] = (struct nesting){.start = -1};

    while (ISINSIDE(self)) {
        struct nesting *in = &nestings[depth];
        int from = self->textpos;

        self->isterminated = 0;
        readtoken(self);

        // The rest can't be read, and stays like it is
        if (VEC_COUNT(self->tokentypes) == 0)
            return;

        tokentype_t type = (tokentype_t)(intptr_t)vec_ptr_shift(self->tokentypes);
        lk_str_t *token = vec_ptr_shift(self->tokenvalues);

        if (type == WS2 || type == COMMENT) {
            if (self->isterminated && !needs_value)
                *in = (struct nesting){.start = -1, .is_text = in->is_text};

            continue;
        }

        if (type == GROUP_BEGIN && is_after_block && !needs_value && in->start >= 0)
            changes[from].takes_item = true;

        is_after_block = type == FUNC_END && !in->is_text;

        if (type == TERMINATOR || type == FUNC_SEP) {
            *in = (struct nesting){.start = -1, .is_text = in->is_text};
            needs_value = true;
            continue;
        }

        if (type == FUNC_END || type == VEC_END || type == GROUP_END) {
            if (depth == 0)
                return;

            bool goes_on = in->is_text && read_to_value(self) == TEXT_PART;

            if (!goes_on)
                in = &nestings[--depth];

            needs_value = goes_on;
            last_end = self->textpos;

            if (goes_on)
                *in = (struct nesting){.start = -1, .is_text = true};
            else
                end_value(self, in, changes);

            continue;
        }

        if (in->start < 0)
            in->start = from;

        if (type == RESULT) {
            if (in->has_assign) {
                changes[in->start].opens++;
                changes[last_end].closes = true;
                in->has_assign = false;
            }

            changes[from].is_gone = true;

        } else if (type == OP && needs_value && vec_str_cmp_cstr(VEC(token), "@") == 0) {
            changes[from].is_gone = in->makes_list = true;

        } else if (type == OP && vec_str_get(VEC(token), -1) == '=' && ht_get(self->precs, token) == NULL) {
            in->has_assign = true;
        }

        last_end = self->textpos;
        needs_value = type == RESULT || type == OP;

        if (type == FUNC_BEGIN || type == VEC_BEGIN || type == GROUP_BEGIN || type == TEXT_PART) {
            nestings[++depth] = (struct nesting){.start = -1, .is_text = type == TEXT_PART};
            needs_value = true;

        } else if (!needs_value) {
            end_value(self, in, changes);
        }
    }
}

// Code from before there was .> or @hello, written so that it means the same now. It stays like it is if it can't be
// read, since it did nothing before either
lk_str_t *lk_parser_renew_signs(lk_parser_t *self, lk_str_t *text) {
    int length = VEC_COUNT(VEC(text));
    struct renewal *changes = mem_alloc(sizeof(struct renewal) * (length + 1));
    struct nesting *nestings = mem_alloc(sizeof(struct nesting) * (length + 1));
    struct lk_rescue rescue = {.prev = VM->rescue, .rsrc = VM->rsrc, .scope = VM->currscope};
    lk_str_t *result = text;

    VM->rescue = &rescue;

    if (!setjmp(rescue.buf)) {
        start(self, text);
        renew_signs(self, changes, nestings);
        result = lk_str_new(VM);

        for (int i = 0; i <= length; i++) {
            if (changes[i].makes_list)
                add_cstr(VEC(result), ".toList");

            if (changes[i].closes)
                add_cstr(VEC(result), ")");

            if (changes[i].takes_item)
                add_cstr(VEC(result), ".at");

            for (int opened = 0; opened < changes[i].opens; opened++)
                add_cstr(VEC(result), "(");

            if (i == length)
                break;

            // The - of -> or the @ of @x
            if (!changes[i].is_gone)
                vec_str_push(VEC(result), CHARAT(self, i));
            else if (CHARAT(self, i) == '-')
                add_cstr(VEC(result), ".");
        }
    }

    VM->rescue = rescue.prev;
    mem_free(changes);
    mem_free(nestings);
    return result;
}
// Reads everything now, so that the result can run many times
lk_instr_t *lk_parser_parse_all(lk_parser_t *self, const lk_str_t *text) {
    lk_instr_t *first = NULL, *last = NULL, *instr;

    lk_parser_parse(self, text);

    while ((instr = lk_parser_getmore(self)) != NULL) {
        if (last == NULL)
            first = instr;

        else
            link_next(last, instr);

        // Each part ends by asking for more
        while (instr->type != LK_INSTRTYPE_MORE)
            instr = instr->next;

        last = instr->prev;
        last->next = NULL;
    }

    return first;
}

// What it stopped at instead of the end, such as a } without a {. Nothing after that runs. NULL if there's none
lk_str_t *lk_parser_get_rest(lk_parser_t *self) {
    return VEC_COUNT(self->tokenvalues) > 0 ? vec_ptr_get(self->tokenvalues, 0) : NULL;
}

lk_instr_t *lk_parser_getmore(lk_parser_t *self) {
    lk_instr_t *first = NULL;

    if (readexpr(self)) {
        first = vec_ptr_pop(self->words);
        append(first, lk_instr_new_more(self));
        first = applymacros(self, first);

        if (self->isterminated)
            goto done;

        if (getnexttoken(self, TERMINATOR) != NULL) {
            goto done;
        }

        // The last expression can end with the text
        if (!ISINSIDE(self) && VEC_COUNT(self->tokentypes) == 0)
            goto done;

        check_arrow(self);
        lk_vm_raise_cstr(VM, "Cannot find terminator after expression");
    }

    check_arrow(self);

    if (!self->is_lenient) {
        lk_str_t *rest = lk_parser_get_rest(self);

        // What comes after it would never run
        if (rest != NULL)
            lk_vm_raise_cstr(VM, "There's a %s too many", rest);
    }
done:
    assert(VEC_COUNT(self->words) == 0);
    assert(VEC_COUNT(self->ops) == 0);
    return first;
}

// name : Date? -> name : Date._maybe
static void split_maybe(lk_parser_t *self, lk_instr_t *type) {
    if (type->type != LK_INSTRTYPE_SCOPEMSG || type->next != NULL || CHKOPT(type->opts, LK_INSTROISGET))
        return;

    vec_t *name = VEC(type->v);
    uint32_t first = vec_str_get(name, 0);

    if (first < 'A' || 'Z' < first || vec_str_get(name, -1) != '?')
        return;

    lk_instr_t *maybe = new_own_message(self, "_maybe");

    type->v = LK_OBJ(lk_str_new_from_darray(VM, name));
    vec_limit(VEC(type->v), -1);
    maybe->line = type->line;
    link_next(type, maybe);
}

static bool has_args(lk_instr_t *self) {
    return self != NULL && self->type == LK_INSTRTYPE_APPLY && self->v != NULL;
}

// x := 1 -> := @['x' 1 ], and the same for x = 1, x : Integer, .x = 1, y.x = 1 and y@x = 1
static void move_name(lk_instr_t *sign) {
    lk_instr_t *name = sign->prev, *args = sign->next, *more = args->next;

    // With y@x the sign is a message for y, and the others are found where the name would be
    sign->type = name->type == LK_INSTRTYPE_SLOTMSG ? LK_INSTRTYPE_APPLYMSG : name->type;

    if (name->prev != NULL)
        link_next(name->prev, sign);
    else
        cut_before(sign);

    cut_before(name)->type = LK_INSTRTYPE_STRING;
    link_next(name, LK_INSTR(args->v));
    args->v = LK_OBJ(name);

    // x : Integer = 1 -> := @['x' Integer 1 ]
    if (more != NULL && more->type == LK_INSTRTYPE_APPLYMSG && has_args(more->next) &&
        (vec_str_cmp_cstr(VEC(more->v), "=") == 0 || vec_str_cmp_cstr(VEC(more->v), ":=") == 0)) {
        lk_instr_t *all = more->next;

        append(name, LK_INSTR(all->v));
        all->v = LK_OBJ(name);
        sign->v = LK_OBJ(lk_str_new_from_cstr(LK_VM(sign), ":="));
        link_next(sign, all);
    }
}

static lk_instr_t *applymacros(lk_parser_t *self, lk_instr_t *it) {
    lk_instr_t *first = it;

    lk_vm_check_stack(VM);

    for (; it != NULL; it = it->next) {
        if (it->type == LK_INSTRTYPE_FUNC) {
            LK_LFUNC(it->v)->cf.sigdef = applymacros(self, LK_LFUNC(it->v)->cf.sigdef);
            LK_LFUNC(it->v)->first = applymacros(self, LK_LFUNC(it->v)->first);

        } else if (it->type == LK_INSTRTYPE_APPLY || it->type == LK_INSTRTYPE_LIST) {
            it->v = LK_OBJ(applymacros(self, LK_INSTR(it->v)));

        } else if (it->type == LK_INSTRTYPE_APPLYMSG &&
                   (vec_str_cmp_cstr(VEC(it->v), ":") == 0 || vec_str_cmp_cstr(VEC(it->v), "=") == 0 ||
                    vec_str_cmp_cstr(VEC(it->v), ":=") == 0)) {
            lk_instr_t *name = it->prev, *args = it->next;

            if (vec_str_cmp_cstr(VEC(it->v), ":") == 0 && args != NULL && args->v != NULL)
                split_maybe(self, LK_INSTR(args->v));

            // It can be read as a sign too, such as =x
            if (name == NULL || !has_args(args))
                lk_vm_raise_cstr(VM, "%s needs a name before it and a value after it", it->v);

            if (name->type == LK_INSTRTYPE_SCOPEMSG && CHKOPT(name->opts, LK_INSTROISGET))
                lk_vm_raise_cstr(VM, "@%s only gets the value. To change it, leave out the @", name->v);

            if (name->type == LK_INSTRTYPE_SELFMSG || name->type == LK_INSTRTYPE_SCOPEMSG ||
                name->type == LK_INSTRTYPE_APPLYMSG || name->type == LK_INSTRTYPE_SLOTMSG) {
                if (name == first)
                    first = it;

                move_name(it);

            } else if (name->type == LK_INSTRTYPE_APPLY) {
                // list @[1 ] /= @[2 ] -> list[] /@= @[1 2 ]
                lk_instr_t *atargs = name;

                if (atargs->v == NULL || atargs->prev == NULL)
                    lk_vm_raise_cstr(VM, "Cannot assign to a call without arguments");

                name = name->prev;
                name->opts &= ~LK_INSTROHASMSGARGS;
                link_next(name, it);
                it->v = LK_OBJ(lk_str_new_from_cstr(LK_VM(it), "set!"));
                append(LK_INSTR(atargs->v), LK_INSTR(args->v));
                args->v = atargs->v;
            }

        } else if (it->type == LK_INSTRTYPE_APPLYMSG && CHKOPT(it->opts, LK_INSTROHASMSGARGS) &&
                   vec_str_cmp_cstr(VEC(it->v), "!") == 0) {
            // 1 /? @[2 ]  /! @[3 ]   -> 1 /? @[2 3 ]
            // op  add(a) it  args(b) ->   op  args
            lk_instr_t *args = it->next;

            if (has_args(args)) {
                lk_instr_t *add = it->prev;

                if (has_args(add) && add->prev != NULL) {
                    lk_instr_t *op = add->prev;
                    lk_instr_t *a = LK_INSTR(add->v), *b = applymacros(self, LK_INSTR(args->v));

                    args->line = add->line;
                    link_next(op, args);

                    // convert b to func if op is ? for short-circuiting
                    if (b->type != LK_INSTRTYPE_FUNC && vec_str_cmp_cstr(VEC(op->v), "?") == 0) {
                        b = lk_instr_new_func(self, b);
                    }

                    args->v = LK_OBJ(a);
                    append(a, b);

                    // Both sides are done, and doing the first one again would change x.y = 1 twice
                    it = args;
                }
            }
        }
    }
    return first;
}
