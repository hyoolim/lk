#include "lib.h"

// ext map - types
static MADI_OBJ_DEFMARKFUNC(mark_instr) {
    madi_unit_mark(MADI_INSTR(self)->unit, mark);
    madi_unit_mark(MADI_INSTR(self)->unit_real, mark);
    mark(MADI_OBJ(MADI_INSTR(self)->prev));
    mark(MADI_OBJ(MADI_INSTR(self)->next));
    mark(MADI_OBJ(MADI_INSTR(self)->rsrc));
    mark(MADI_INSTR(self)->v);

    if (MADI_INSTR(self)->comment != NULL)
        mark(MADI_OBJ(MADI_INSTR(self)->comment));

    if (MADI_INSTR(self)->word != NULL)
        mark(MADI_OBJ(MADI_INSTR(self)->word));
}

static void free_instr(madi_obj_t *self) {
    madi_unit_free(MADI_INSTR(self)->unit);
    madi_unit_free(MADI_INSTR(self)->unit_real);
}

void madi_instr_type_init(madi_vm_t *vm) {
    vm->t_instr = madi_obj_alloc_type(vm->t_obj, sizeof(madi_instr_t));
    vm->t_instr->o.view->kinds |= MADI_VIEWKIND_INSTR;
    madi_obj_set_mark_func(vm->t_instr, mark_instr);
    madi_obj_set_free_func(vm->t_instr, free_instr);
}

// info
madi_str_t *madi_instr_message(madi_obj_t *self) {
    madi_instr_t *instr = MADI_INSTR(self);

    do {
        switch (instr->type) {
        case MADI_INSTRTYPE_APPLYMSG:
        case MADI_INSTRTYPE_SCOPEMSG:
        case MADI_INSTRTYPE_SELFMSG:
        case MADI_INSTRTYPE_SLOTMSG:
            return MADI_STRING(instr->v);
        default:
            instr = instr->prev;
        }
    } while (instr != NULL);
    return MADI_STRING(NIL);
}

// Errors point to the code that failed, so only a mirror can show what it says
void madi_instr_lib_init(madi_vm_t *vm) {
    madi_obj_t *instr = vm->t_instr;
    madi_object_set(vm->t_vm, "Instruction", instr);
}

enum madi_namekind madi_instr_read_name_kind(madi_instr_t *self) {
    vec_t *name = VEC(self->v);
    int length = VEC_COUNT(name);
    uint32_t first = vec_str_get(name, 0), last = vec_str_get(name, -1);

    self->name_hash = madi_obj_hash_code(self->v);
    self->name_kind = MADI_NAMEKIND_OTHER;

    if (vec_str_cmp_cstr(name, "at") == 0)
        self->name_kind = MADI_NAMEKIND_AT;

    else if (vec_str_cmp_cstr(name, "&&") == 0)
        self->name_kind = MADI_NAMEKIND_AND;

    else if (vec_str_cmp_cstr(name, "||") == 0)
        self->name_kind = MADI_NAMEKIND_OR;

    else if (vec_str_cmp_cstr(name, "|||") == 0)
        self->name_kind = MADI_NAMEKIND_NIL_OR;

    else if (vec_str_cmp_cstr(name, "=") == 0)
        self->name_kind = MADI_NAMEKIND_ASSIGN;

    else if (vec_str_cmp_cstr(name, ":") == 0 || vec_str_cmp_cstr(name, ":=") == 0)
        self->name_kind = MADI_NAMEKIND_DEFINE;

    else if (vec_str_cmp_cstr(name, "+=") == 0)
        self->name_kind = MADI_NAMEKIND_ADD;

    // But not one that compares
    else if (length > 1 && last == '=' && first != '=' && first != '!' && first != '<' && first != '>' && first != '~')
        self->name_kind = MADI_NAMEKIND_UPDATE;

    return self->name_kind;
}

// Copies the code up to the end, which isn't part of it. The end is NULL for all of it
madi_instr_t *madi_instr_copy(madi_instr_t *first, madi_instr_t *end) {
    madi_instr_t *result = NULL, *last = NULL;

    for (madi_instr_t *i = first; i != end; i = i->next) {
        madi_instr_t *copy = MADI_INSTR(madi_obj_alloc(MADI_VM(first)->t_instr));

        copy->type = i->type;
        copy->rsrc = i->rsrc;
        copy->line = i->line;
        copy->column = i->column;
        copy->v = i->v;
        copy->word = i->word;
        copy->opts = i->opts;
        copy->prev = last;

        if (last != NULL)
            last->next = copy;
        else
            result = copy;

        last = copy;
    }

    return result;
}

// What comes after a value and everything that's called on it, or NULL
madi_instr_t *madi_instr_get_call_end(madi_instr_t *self) {
    madi_instr_t *i = self->next;

    while (i != NULL && (i->type == MADI_INSTRTYPE_APPLY || i->type == MADI_INSTRTYPE_APPLYMSG))
        i = i->next;

    return i;
}

// Something like list_of(Integer) or Integer.from(0, 9), and not only a name
bool madi_instr_is_call(madi_instr_t *self) {
    return self->type == MADI_INSTRTYPE_SCOPEMSG && !CHKOPT(self->opts, MADI_INSTROISGET | MADI_INSTROSTART) &&
           madi_instr_get_call_end(self) != self->next;
}

// Returns the value or word that's the only argument, or NULL if there's more to it
madi_instr_t *madi_instr_get_only_arg(madi_instr_t *self) {
    madi_instr_t *apply = self->next, *arg;

    if (!CHKOPT(self->opts, MADI_INSTROHASMSGARGS) || apply == NULL || apply->type != MADI_INSTRTYPE_APPLY ||
        apply->opts & MADI_INSTROHASWORDS || (arg = MADI_INSTR(apply->v)) == NULL || arg->next != NULL)
        return NULL;

    switch (arg->type) {
    case MADI_INSTRTYPE_NUMBER:
    case MADI_INSTRTYPE_STRING:
    case MADI_INSTRTYPE_CHAR:
        return arg;
    case MADI_INSTRTYPE_SCOPEMSG:
        return arg->opts & (MADI_INSTROHASMSGARGS | MADI_INSTROISGET | MADI_INSTROSTART) ? NULL : arg;
    default:
        return NULL;
    }
}

// Whether it only has values, variables, blocks and messages that could turn out to be fields or simple math. Finding
// out what those are changes nothing, so it can stop at any time and do it the long way
static bool read_is_simple(madi_instr_t *self, madi_instr_t *end) {
    self->simplicity = MADI_SIMPLICITY_OTHER;
    self->has_blocks = false;

    for (madi_instr_t *i = MADI_INSTR(self->v); i != end; i = i->next) {
        switch (i->type) {
        case MADI_INSTRTYPE_NUMBER:
        case MADI_INSTRTYPE_STRING:
        case MADI_INSTRTYPE_CHAR:
            break;

        case MADI_INSTRTYPE_FUNC:
            self->has_blocks = true;
            break;

        case MADI_INSTRTYPE_LIST:
            if (!madi_instr_read_is_simple(i))
                return false;

            self->has_blocks |= i->has_blocks;
            break;

        case MADI_INSTRTYPE_SCOPEMSG:
        case MADI_INSTRTYPE_SELFMSG:
        case MADI_INSTRTYPE_APPLYMSG:
            // One like @hello, which only reads a variable
            if (i->type == MADI_INSTRTYPE_SCOPEMSG && (i->opts & ~MADI_INSTROEND) == MADI_INSTROISGET)
                break;

            if (i->opts & (MADI_INSTROISGET | MADI_INSTROSTART) ||
                (madi_instr_get_name_kind(i) != MADI_NAMEKIND_OTHER && i->name_kind != MADI_NAMEKIND_AT &&
                 !madi_instr_is_logic(i)))
                return false;

            if (CHKOPT(i->opts, MADI_INSTROHASMSGARGS)) {
                i = i->next;

                if (i == NULL || i->type != MADI_INSTRTYPE_APPLY || CHKOPT(i->opts, MADI_INSTROHASWORDS) ||
                    !madi_instr_read_is_simple(i))
                    return false;

                self->has_blocks |= i->has_blocks;
            }

            break;

        default:
            return false;
        }
    }

    self->simplicity = MADI_SIMPLICITY_SIMPLE;
    return true;
}

bool madi_instr_read_is_simple(madi_instr_t *self) {
    return read_is_simple(self, NULL);
}

// Returns what comes after the statement, or NULL if it's the last one
madi_instr_t *madi_instr_get_step_end(madi_instr_t *self) {
    while (self->next != NULL && !CHKOPT(self->opts, MADI_INSTROEND))
        self = self->next;

    return self->next;
}

static bool is_simple_call(madi_instr_t *first, madi_instr_t *msg, madi_instr_t *end) {
    madi_instr_t *apply = msg->next, *arg;

    if (apply == NULL || apply->type != MADI_INSTRTYPE_APPLY || apply->next != end || !madi_instr_read_is_simple(apply))
        return false;

    enum madi_namekind kind = madi_instr_get_name_kind(msg);

    // Sets a variable
    if (msg->type == MADI_INSTRTYPE_SCOPEMSG && (kind == MADI_NAMEKIND_ASSIGN || kind == MADI_NAMEKIND_DEFINE)) {
        first->block.has_definitions |= kind == MADI_NAMEKIND_DEFINE;
        return !apply->has_blocks && MADI_INSTR(apply->v) != NULL &&
               MADI_INSTR(apply->v)->type == MADI_INSTRTYPE_STRING && MADI_INSTR(apply->v)->next != NULL;
    }

    if (kind != MADI_NAMEKIND_OTHER && kind != MADI_NAMEKIND_AT)
        return false;

    for (arg = MADI_INSTR(apply->v); arg != NULL; arg = arg->next) {
        if (arg->type == MADI_INSTRTYPE_FUNC &&
            (MADI_FUNC(arg->v)->cf.sigdef != NULL || MADI_FUNC(arg->v)->cf.resultdef != NULL ||
             !madi_instr_read_is_simple_block(MADI_LFUNC(arg->v)->first)))
            return false;

        if ((arg->type == MADI_INSTRTYPE_LIST || arg->type == MADI_INSTRTYPE_APPLY) && arg->has_blocks)
            return false;
    }

    return true;
}

// Whether every statement in a block or function is one that run_steps in vm.c knows, so that they can run without
// going through the loop for each of their instructions
bool madi_instr_read_is_simple_block(madi_instr_t *first) {
    if (first == NULL)
        return false;

    if (first->block.simplicity != MADI_SIMPLICITY_UNKNOWN)
        return first->block.simplicity == MADI_SIMPLICITY_SIMPLE;

    first->block.simplicity = MADI_SIMPLICITY_OTHER;
    first->block.is_pure = true;

    for (madi_instr_t *i = first, *end; i != NULL; i = end) {
        madi_instr_t *update = i->next;
        bool is_name = i->type == MADI_INSTRTYPE_SCOPEMSG || i->type == MADI_INSTRTYPE_SELFMSG;

        end = madi_instr_get_step_end(i);

        if (is_name && i->opts == MADI_INSTROHASMSGARGS && update != NULL && update->next == end) {
            if (!is_simple_call(first, i, end))
                return false;

            first->block.is_pure &= !update->has_blocks && i->name_kind == MADI_NAMEKIND_OTHER;

        } else if (is_name && i->opts == 0 && update != end && update->type == MADI_INSTRTYPE_APPLYMSG &&
                   madi_instr_get_name_kind(update) >= MADI_NAMEKIND_ADD) {
            madi_instr_t *apply = update->next;

            first->block.is_pure = false;

            if (!CHKOPT(update->opts, MADI_INSTROHASMSGARGS) || apply == end || apply->type != MADI_INSTRTYPE_APPLY ||
                apply->next != end || apply->v == NULL || !madi_instr_read_is_simple(apply) || apply->has_blocks)
                return false;

        } else {
            madi_instr_t statement = {.v = MADI_OBJ(i)};

            if (!read_is_simple(&statement, end) || statement.has_blocks)
                return false;
        }
    }

    first->block.simplicity = MADI_SIMPLICITY_SIMPLE;
    return true;
}

// new
static madi_instr_t *instr_new(madi_parser_t *parser, enum madi_instrtype_t type) {
    madi_vm_t *vm = MADI_VM(parser);
    madi_instr_t *self = MADI_INSTR(madi_obj_alloc(vm->t_instr));
    self->type = type;
    self->next = NULL;
    self->rsrc = vm->rsrc->rsrc;
    self->line = parser->line;
    self->column = parser->column;
    return self;
}

madi_instr_t *madi_instr_new(madi_parser_t *parser) {
    return instr_new(parser, MADI_INSTRTYPE_NONE);
}

madi_instr_t *madi_instr_new_more(madi_parser_t *parser) {
    madi_instr_t *new = instr_new(parser, MADI_INSTRTYPE_MORE);
    new->v = MADI_OBJ(parser);
    return new;
}

madi_instr_t *madi_instr_new_func(madi_parser_t *parser, madi_instr_t *first) {
    madi_instr_t *new = instr_new(parser, MADI_INSTRTYPE_FUNC);
    new->v = MADI_OBJ(madi_lfunc_new(MADI_VM(parser), NULL, first));
    return new;
}

madi_instr_t *madi_instr_new_arglist(madi_parser_t *parser, madi_instr_t *func) {
    madi_instr_t *new = instr_new(parser, MADI_INSTRTYPE_APPLY);
    new->v = MADI_OBJ(func);
    return new;
}

madi_instr_t *madi_instr_new_str(madi_parser_t *parser, madi_str_t *s) {
    madi_instr_t *new = instr_new(parser, MADI_INSTRTYPE_STRING);
    new->v = MADI_OBJ(madi_str_share_name(s));
    return new;
}

madi_instr_t *madi_instr_new_number(madi_parser_t *parser, num_t num) {
    madi_instr_t *new = instr_new(parser, MADI_INSTRTYPE_NUMBER);
    new->v = MADI_OBJ(madi_num_new(MADI_VM(parser), num));
    return new;
}

madi_instr_t *madi_instr_new_char(madi_parser_t *parser, uint32_t c) {
    madi_instr_t *new = instr_new(parser, MADI_INSTRTYPE_CHAR);
    new->v = MADI_OBJ(madi_char_new(MADI_VM(parser), c));
    return new;
}

madi_instr_t *madi_instr_new_empty(madi_parser_t *parser) {
    return instr_new(parser, MADI_INSTRTYPE_NONE);
}

madi_instr_t *madi_instr_new_message(madi_parser_t *parser, madi_str_t *name) {
    madi_instr_t *new = instr_new(parser, MADI_INSTRTYPE_APPLYMSG);
    new->v = MADI_OBJ(madi_str_share_name(name));
    {
        vec_t *cs = parser->comments;
        madi_str_t *c = vec_ptr_remove(cs, 0);

        while (cs->length > 0) {
            vec_concat(VEC(c), VEC(vec_ptr_remove(cs, 0)));
        }
        new->comment = c;
    }
    return new;
}

madi_instr_t *madi_instr_new_scope_message(madi_parser_t *parser, madi_str_t *name) {
    madi_instr_t *new = instr_new(parser, MADI_INSTRTYPE_SCOPEMSG);
    new->v = MADI_OBJ(madi_str_share_name(name));
    return new;
}

// info
void madi_instr_print(madi_instr_t *self) {
    if (self == NULL)
        return;

    switch (self->type) {
    case MADI_INSTRTYPE_FUNC:
        printf("{");
        madi_instr_print(MADI_LFUNC(self->v)->first);
        printf("}");
        break;
    case MADI_INSTRTYPE_APPLY:
        printf("@[");
        madi_instr_print(MADI_INSTR(self->v));
        printf("]");
        break;
    case MADI_INSTRTYPE_LIST:
        printf("[");
        madi_instr_print(MADI_INSTR(self->v));
        printf("]");
        break;
    case MADI_INSTRTYPE_STRING:
        printf("'");
        vec_print_tostream(VEC(self->v), stdout);
        printf("'");
        break;
    case MADI_INSTRTYPE_NUMBER: {
        char cstr[NUM_CSTR_SIZE];

        num_to_cstr(MADI_NUMBER(self->v)->data, cstr);
        printf("%s", cstr);
        break;
    }
    case MADI_INSTRTYPE_CHAR:
        vec_print_tostream(VEC(madi_char_to_str(self->v)), stdout);
        break;
    case MADI_INSTRTYPE_APPLYMSG:
        printf(".");
        vec_print_tostream(VEC(self->v), stdout);

        if (!(self->opts & MADI_INSTROHASMSGARGS))
            printf("[]");
        break;
    case MADI_INSTRTYPE_SCOPEMSG:
        if (CHKOPT(self->opts, MADI_INSTROISGET))
            printf("@");

        vec_print_tostream(VEC(self->v), stdout);

        if (!(self->opts & MADI_INSTROHASMSGARGS))
            printf("[]");
        break;
    case MADI_INSTRTYPE_SELFMSG:
        printf(".");
        vec_print_tostream(VEC(self->v), stdout);

        if (!(self->opts & MADI_INSTROHASMSGARGS))
            printf("[]");
        break;
    case MADI_INSTRTYPE_SLOTMSG:
        printf("@");
        vec_print_tostream(VEC(self->v), stdout);
        printf("[]");
        break;
    case MADI_INSTRTYPE_MORE:
        break;
    default:
        printf("?%i", (int)self->type);
        break;
    }

    if (self->comment != NULL) {
        printf(" #*");
        vec_print_tostream(VEC(self->comment), stdout);
        printf(" *#");
    }
    printf(self->opts & MADI_INSTROEND ? "; " : " ");
    madi_instr_print(self->next);
}
