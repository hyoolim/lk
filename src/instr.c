#include "lib.h"

// ext map - types
static LK_OBJ_DEFMARKFUNC(mark_instr) {
    lk_unit_mark(LK_INSTR(self)->unit, mark);
    lk_unit_mark(LK_INSTR(self)->unit_real, mark);
    mark(LK_OBJ(LK_INSTR(self)->prev));
    mark(LK_OBJ(LK_INSTR(self)->next));
    mark(LK_OBJ(LK_INSTR(self)->rsrc));
    mark(LK_INSTR(self)->v);

    if (LK_INSTR(self)->comment != NULL)
        mark(LK_OBJ(LK_INSTR(self)->comment));

    if (LK_INSTR(self)->word != NULL)
        mark(LK_OBJ(LK_INSTR(self)->word));
}

static void free_instr(lk_obj_t *self) {
    lk_unit_free(LK_INSTR(self)->unit);
    lk_unit_free(LK_INSTR(self)->unit_real);
}

void lk_instr_type_init(lk_vm_t *vm) {
    vm->t_instr = lk_obj_alloc_type(vm->t_obj, sizeof(lk_instr_t));
    vm->t_instr->o.view->kinds |= LK_VIEWKIND_INSTR;
    lk_obj_set_mark_func(vm->t_instr, mark_instr);
    lk_obj_set_free_func(vm->t_instr, free_instr);
}

// info
lk_str_t *lk_instr_message(lk_obj_t *self) {
    lk_instr_t *instr = LK_INSTR(self);

    do {
        switch (instr->type) {
        case LK_INSTRTYPE_APPLYMSG:
        case LK_INSTRTYPE_SCOPEMSG:
        case LK_INSTRTYPE_SELFMSG:
        case LK_INSTRTYPE_SLOTMSG:
            return LK_STRING(instr->v);
        default:
            instr = instr->prev;
        }
    } while (instr != NULL);
    return LK_STRING(NIL);
}

// Errors point to the code that failed, so only a mirror can show what it says
void lk_instr_lib_init(lk_vm_t *vm) {
    lk_obj_t *instr = vm->t_instr;
    lk_object_set(vm->t_vm, "Instruction", instr);
}

enum lk_namekind lk_instr_read_name_kind(lk_instr_t *self) {
    vec_t *name = VEC(self->v);
    int length = VEC_COUNT(name);
    uint32_t first = vec_str_get(name, 0), last = vec_str_get(name, -1);

    self->name_hash = lk_obj_hash_code(self->v);
    self->name_kind = LK_NAMEKIND_OTHER;

    if (vec_str_cmp_cstr(name, "at") == 0)
        self->name_kind = LK_NAMEKIND_AT;

    else if (vec_str_cmp_cstr(name, "&&") == 0)
        self->name_kind = LK_NAMEKIND_AND;

    else if (vec_str_cmp_cstr(name, "||") == 0)
        self->name_kind = LK_NAMEKIND_OR;

    else if (vec_str_cmp_cstr(name, "|||") == 0)
        self->name_kind = LK_NAMEKIND_NIL_OR;

    else if (vec_str_cmp_cstr(name, "=") == 0)
        self->name_kind = LK_NAMEKIND_ASSIGN;

    else if (vec_str_cmp_cstr(name, ":") == 0 || vec_str_cmp_cstr(name, ":=") == 0)
        self->name_kind = LK_NAMEKIND_DEFINE;

    else if (vec_str_cmp_cstr(name, "+=") == 0)
        self->name_kind = LK_NAMEKIND_ADD;

    // But not one that compares
    else if (length > 1 && last == '=' && first != '=' && first != '!' && first != '<' && first != '>' && first != '~')
        self->name_kind = LK_NAMEKIND_UPDATE;

    return self->name_kind;
}

// Copies the code up to the end, which isn't part of it. The end is NULL for all of it
lk_instr_t *lk_instr_copy(lk_instr_t *first, lk_instr_t *end) {
    lk_instr_t *result = NULL, *last = NULL;

    for (lk_instr_t *i = first; i != end; i = i->next) {
        lk_instr_t *copy = LK_INSTR(lk_obj_alloc(LK_VM(first)->t_instr));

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
lk_instr_t *lk_instr_get_call_end(lk_instr_t *self) {
    lk_instr_t *i = self->next;

    while (i != NULL && (i->type == LK_INSTRTYPE_APPLY || i->type == LK_INSTRTYPE_APPLYMSG))
        i = i->next;

    return i;
}

// Something like list_of(Integer) or Integer.from(0, 9), and not only a name
bool lk_instr_is_call(lk_instr_t *self) {
    return self->type == LK_INSTRTYPE_SCOPEMSG && !CHKOPT(self->opts, LK_INSTROISGET | LK_INSTROSTART) &&
           lk_instr_get_call_end(self) != self->next;
}

// Returns the value or word that's the only argument, or NULL if there's more to it
lk_instr_t *lk_instr_get_only_arg(lk_instr_t *self) {
    lk_instr_t *apply = self->next, *arg;

    if (!CHKOPT(self->opts, LK_INSTROHASMSGARGS) || apply == NULL || apply->type != LK_INSTRTYPE_APPLY ||
        apply->opts & LK_INSTROHASWORDS || (arg = LK_INSTR(apply->v)) == NULL || arg->next != NULL)
        return NULL;

    switch (arg->type) {
    case LK_INSTRTYPE_NUMBER:
    case LK_INSTRTYPE_STRING:
    case LK_INSTRTYPE_CHAR:
        return arg;
    case LK_INSTRTYPE_SCOPEMSG:
        return arg->opts & (LK_INSTROHASMSGARGS | LK_INSTROISGET | LK_INSTROSTART) ? NULL : arg;
    default:
        return NULL;
    }
}

// Whether it only has values, variables, blocks and messages that could turn out to be fields or simple math. Finding
// out what those are changes nothing, so it can stop at any time and do it the long way
static bool read_is_simple(lk_instr_t *self, lk_instr_t *end) {
    self->simplicity = LK_SIMPLICITY_OTHER;
    self->has_blocks = false;

    for (lk_instr_t *i = LK_INSTR(self->v); i != end; i = i->next) {
        switch (i->type) {
        case LK_INSTRTYPE_NUMBER:
        case LK_INSTRTYPE_STRING:
        case LK_INSTRTYPE_CHAR:
            break;

        case LK_INSTRTYPE_FUNC:
            self->has_blocks = true;
            break;

        case LK_INSTRTYPE_LIST:
            if (!lk_instr_read_is_simple(i))
                return false;

            self->has_blocks |= i->has_blocks;
            break;

        case LK_INSTRTYPE_SCOPEMSG:
        case LK_INSTRTYPE_SELFMSG:
        case LK_INSTRTYPE_APPLYMSG:
            // One like @hello, which only reads a variable
            if (i->type == LK_INSTRTYPE_SCOPEMSG && (i->opts & ~LK_INSTROEND) == LK_INSTROISGET)
                break;

            if (i->opts & (LK_INSTROISGET | LK_INSTROSTART) ||
                (lk_instr_get_name_kind(i) != LK_NAMEKIND_OTHER && i->name_kind != LK_NAMEKIND_AT &&
                 !lk_instr_is_logic(i)))
                return false;

            if (CHKOPT(i->opts, LK_INSTROHASMSGARGS)) {
                i = i->next;

                if (i == NULL || i->type != LK_INSTRTYPE_APPLY || CHKOPT(i->opts, LK_INSTROHASWORDS) ||
                    !lk_instr_read_is_simple(i))
                    return false;

                self->has_blocks |= i->has_blocks;
            }

            break;

        default:
            return false;
        }
    }

    self->simplicity = LK_SIMPLICITY_SIMPLE;
    return true;
}

bool lk_instr_read_is_simple(lk_instr_t *self) {
    return read_is_simple(self, NULL);
}

// Returns what comes after the statement, or NULL if it's the last one
lk_instr_t *lk_instr_get_step_end(lk_instr_t *self) {
    while (self->next != NULL && !CHKOPT(self->opts, LK_INSTROEND))
        self = self->next;

    return self->next;
}

static bool is_simple_call(lk_instr_t *first, lk_instr_t *msg, lk_instr_t *end) {
    lk_instr_t *apply = msg->next, *arg;

    if (apply == NULL || apply->type != LK_INSTRTYPE_APPLY || apply->next != end || !lk_instr_read_is_simple(apply))
        return false;

    enum lk_namekind kind = lk_instr_get_name_kind(msg);

    // Sets a variable
    if (msg->type == LK_INSTRTYPE_SCOPEMSG && (kind == LK_NAMEKIND_ASSIGN || kind == LK_NAMEKIND_DEFINE)) {
        first->block.has_definitions |= kind == LK_NAMEKIND_DEFINE;
        return !apply->has_blocks && LK_INSTR(apply->v) != NULL && LK_INSTR(apply->v)->type == LK_INSTRTYPE_STRING &&
               LK_INSTR(apply->v)->next != NULL;
    }

    if (kind != LK_NAMEKIND_OTHER && kind != LK_NAMEKIND_AT)
        return false;

    for (arg = LK_INSTR(apply->v); arg != NULL; arg = arg->next) {
        if (arg->type == LK_INSTRTYPE_FUNC &&
            (LK_FUNC(arg->v)->cf.sigdef != NULL || LK_FUNC(arg->v)->cf.resultdef != NULL ||
             !lk_instr_read_is_simple_block(LK_LFUNC(arg->v)->first)))
            return false;

        if ((arg->type == LK_INSTRTYPE_LIST || arg->type == LK_INSTRTYPE_APPLY) && arg->has_blocks)
            return false;
    }

    return true;
}

// Whether every statement in a block or function is one that run_steps in vm.c knows, so that they can run without
// going through the loop for each of their instructions
bool lk_instr_read_is_simple_block(lk_instr_t *first) {
    if (first == NULL)
        return false;

    if (first->block.simplicity != LK_SIMPLICITY_UNKNOWN)
        return first->block.simplicity == LK_SIMPLICITY_SIMPLE;

    first->block.simplicity = LK_SIMPLICITY_OTHER;
    first->block.is_pure = true;

    for (lk_instr_t *i = first, *end; i != NULL; i = end) {
        lk_instr_t *update = i->next;
        bool is_name = i->type == LK_INSTRTYPE_SCOPEMSG || i->type == LK_INSTRTYPE_SELFMSG;

        end = lk_instr_get_step_end(i);

        if (is_name && i->opts == LK_INSTROHASMSGARGS && update != NULL && update->next == end) {
            if (!is_simple_call(first, i, end))
                return false;

            first->block.is_pure &= !update->has_blocks && i->name_kind == LK_NAMEKIND_OTHER;

        } else if (is_name && i->opts == 0 && update != end && update->type == LK_INSTRTYPE_APPLYMSG &&
                   lk_instr_get_name_kind(update) >= LK_NAMEKIND_ADD) {
            lk_instr_t *apply = update->next;

            first->block.is_pure = false;

            if (!CHKOPT(update->opts, LK_INSTROHASMSGARGS) || apply == end || apply->type != LK_INSTRTYPE_APPLY ||
                apply->next != end || apply->v == NULL || !lk_instr_read_is_simple(apply) || apply->has_blocks)
                return false;

        } else {
            lk_instr_t statement = {.v = LK_OBJ(i)};

            if (!read_is_simple(&statement, end) || statement.has_blocks)
                return false;
        }
    }

    first->block.simplicity = LK_SIMPLICITY_SIMPLE;
    return true;
}

// new
static lk_instr_t *instr_new(lk_parser_t *parser, enum lk_instrtype_t type) {
    lk_vm_t *vm = LK_VM(parser);
    lk_instr_t *self = LK_INSTR(lk_obj_alloc(vm->t_instr));
    self->type = type;
    self->next = NULL;
    self->rsrc = vm->rsrc->rsrc;
    self->line = parser->line;
    self->column = parser->column;
    return self;
}

lk_instr_t *lk_instr_new(lk_parser_t *parser) {
    return instr_new(parser, LK_INSTRTYPE_NONE);
}

lk_instr_t *lk_instr_new_more(lk_parser_t *parser) {
    lk_instr_t *new = instr_new(parser, LK_INSTRTYPE_MORE);
    new->v = LK_OBJ(parser);
    return new;
}

lk_instr_t *lk_instr_new_func(lk_parser_t *parser, lk_instr_t *first) {
    lk_instr_t *new = instr_new(parser, LK_INSTRTYPE_FUNC);
    new->v = LK_OBJ(lk_lfunc_new(LK_VM(parser), NULL, first));
    return new;
}

lk_instr_t *lk_instr_new_arglist(lk_parser_t *parser, lk_instr_t *func) {
    lk_instr_t *new = instr_new(parser, LK_INSTRTYPE_APPLY);
    new->v = LK_OBJ(func);
    return new;
}

lk_instr_t *lk_instr_new_str(lk_parser_t *parser, lk_str_t *s) {
    lk_instr_t *new = instr_new(parser, LK_INSTRTYPE_STRING);
    new->v = LK_OBJ(lk_str_share_name(s));
    return new;
}

lk_instr_t *lk_instr_new_number(lk_parser_t *parser, num_t num) {
    lk_instr_t *new = instr_new(parser, LK_INSTRTYPE_NUMBER);
    new->v = LK_OBJ(lk_num_new(LK_VM(parser), num));
    return new;
}

lk_instr_t *lk_instr_new_char(lk_parser_t *parser, uint32_t c) {
    lk_instr_t *new = instr_new(parser, LK_INSTRTYPE_CHAR);
    new->v = LK_OBJ(lk_char_new(LK_VM(parser), c));
    return new;
}

lk_instr_t *lk_instr_new_empty(lk_parser_t *parser) {
    return instr_new(parser, LK_INSTRTYPE_NONE);
}

lk_instr_t *lk_instr_new_message(lk_parser_t *parser, lk_str_t *name) {
    lk_instr_t *new = instr_new(parser, LK_INSTRTYPE_APPLYMSG);
    new->v = LK_OBJ(lk_str_share_name(name));
    {
        vec_t *cs = parser->comments;
        lk_str_t *c = vec_ptr_remove(cs, 0);

        while (cs->length > 0) {
            vec_concat(VEC(c), VEC(vec_ptr_remove(cs, 0)));
        }
        new->comment = c;
    }
    return new;
}

lk_instr_t *lk_instr_new_scope_message(lk_parser_t *parser, lk_str_t *name) {
    lk_instr_t *new = instr_new(parser, LK_INSTRTYPE_SCOPEMSG);
    new->v = LK_OBJ(lk_str_share_name(name));
    return new;
}

// info
void lk_instr_print(lk_instr_t *self) {
    if (self == NULL)
        return;

    switch (self->type) {
    case LK_INSTRTYPE_FUNC:
        printf("{");
        lk_instr_print(LK_LFUNC(self->v)->first);
        printf("}");
        break;
    case LK_INSTRTYPE_APPLY:
        printf("@[");
        lk_instr_print(LK_INSTR(self->v));
        printf("]");
        break;
    case LK_INSTRTYPE_LIST:
        printf("[");
        lk_instr_print(LK_INSTR(self->v));
        printf("]");
        break;
    case LK_INSTRTYPE_STRING:
        printf("'");
        vec_print_tostream(VEC(self->v), stdout);
        printf("'");
        break;
    case LK_INSTRTYPE_NUMBER: {
        char cstr[NUM_CSTR_SIZE];

        num_to_cstr(LK_NUMBER(self->v)->data, cstr);
        printf("%s", cstr);
        break;
    }
    case LK_INSTRTYPE_CHAR:
        vec_print_tostream(VEC(lk_char_to_str(self->v)), stdout);
        break;
    case LK_INSTRTYPE_APPLYMSG:
        printf(".");
        vec_print_tostream(VEC(self->v), stdout);

        if (!(self->opts & LK_INSTROHASMSGARGS))
            printf("[]");
        break;
    case LK_INSTRTYPE_SCOPEMSG:
        if (CHKOPT(self->opts, LK_INSTROISGET))
            printf("@");

        vec_print_tostream(VEC(self->v), stdout);

        if (!(self->opts & LK_INSTROHASMSGARGS))
            printf("[]");
        break;
    case LK_INSTRTYPE_SELFMSG:
        printf(".");
        vec_print_tostream(VEC(self->v), stdout);

        if (!(self->opts & LK_INSTROHASMSGARGS))
            printf("[]");
        break;
    case LK_INSTRTYPE_SLOTMSG:
        printf("@");
        vec_print_tostream(VEC(self->v), stdout);
        printf("[]");
        break;
    case LK_INSTRTYPE_MORE:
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
    printf(self->opts & LK_INSTROEND ? "; " : " ");
    lk_instr_print(self->next);
}
