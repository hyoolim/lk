#include "lib.h"

// ext map - types
static LK_OBJ_DEFMARKFUNC(mark_instr) {
    mark(LK_OBJ(LK_INSTR(self)->prev));
    mark(LK_OBJ(LK_INSTR(self)->next));
    mark(LK_OBJ(LK_INSTR(self)->rsrc));
    mark(LK_INSTR(self)->v);

    if (LK_INSTR(self)->comment != NULL)
        mark(LK_OBJ(LK_INSTR(self)->comment));

    if (LK_INSTR(self)->word != NULL)
        mark(LK_OBJ(LK_INSTR(self)->word));
}

void lk_instr_type_init(lk_vm_t *vm) {
    vm->t_instr = lk_obj_alloc_type(vm->t_obj, sizeof(lk_instr_t));
    vm->t_instr->o.view->kinds |= LK_VIEWKIND_INSTR;
    lk_obj_set_mark_func(vm->t_instr, mark_instr);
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

    self->name_kind = LK_NAMEKIND_OTHER;

    if (vec_str_cmp_cstr(name, "at") == 0)
        self->name_kind = LK_NAMEKIND_AT;

    else if (vec_str_cmp_cstr(name, "=") == 0)
        self->name_kind = LK_NAMEKIND_ASSIGN;

    else if (vec_str_cmp_cstr(name, ":") == 0 || vec_str_cmp_cstr(name, ":=") == 0)
        self->name_kind = LK_NAMEKIND_DEFINE;

    else if (vec_str_cmp_cstr(name, "+=") == 0)
        self->name_kind = LK_NAMEKIND_ADD;

    // But not one that compares
    else if (length > 1 && last == '=' && first != '=' && first != '!' && first != '<' && first != '>')
        self->name_kind = LK_NAMEKIND_UPDATE;

    return self->name_kind;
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
        printf("%c", CHAR(self->v));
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
