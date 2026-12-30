#include "code.h"
#include "lib.h"
#define CODE(v) (LK_CODE(v))

// ext map - types
static LK_OBJ_DEFMARKFUNC(mark_code) {
    mark(LK_OBJ(CODE(self)->kind));
    mark(LK_OBJ(CODE(self)->line));
    mark(CODE(self)->on);
    mark(LK_OBJ(CODE(self)->name));
    mark(CODE(self)->value);
    mark(LK_OBJ(CODE(self)->args));
    mark(LK_OBJ(CODE(self)->params));
    mark(LK_OBJ(CODE(self)->body));
    mark(LK_OBJ(CODE(self)->func));
    mark(CODE(self)->result);
    mark(LK_OBJ(CODE(self)->word));
}

void lk_code_type_init(lk_vm_t *vm) {
    vm->t_code = lk_obj_alloc_type(vm->t_obj, sizeof(lk_code_t));
    lk_obj_set_mark_func(vm->t_code, mark_code);
}

// new
static lk_code_t *new_code(lk_instr_t *from, const char *kind) {
    lk_vm_t *vm = LK_VM(from);
    lk_code_t *self = CODE(lk_obj_alloc(vm->t_code));

    self->kind = lk_str_new_from_cstr(vm, kind);
    self->line = lk_num_new_from_int(vm, from->line);
    return self;
}

static lk_list_t *read_all(lk_vm_t *vm, lk_instr_t *instr);

static lk_list_t *read_args(lk_instr_t *apply) {
    return read_all(LK_VM(apply), LK_INSTR(apply->v));
}

static lk_code_t *new_call(lk_instr_t *instr, const char *kind, lk_obj_t *on) {
    lk_code_t *self = new_code(instr, kind);

    self->on = on;
    self->name = LK_STRING(instr->v);

    if (CHKOPT(instr->opts, LK_INSTROHASMSGARGS) && instr->next != NULL && instr->next->type == LK_INSTRTYPE_APPLY)
        self->args = read_args(instr->next);

    return self;
}

// Instructions come one after the other, like x .y @[1 ]. This puts what belongs together into one part
static lk_list_t *read_all(lk_vm_t *vm, lk_instr_t *instr) {
    lk_list_t *result = lk_list_new(vm);
    lk_code_t *last = NULL;

    for (; instr != NULL; instr = instr->next) {
        lk_code_t *code = NULL;
        bool is_start = true;

        switch (instr->type) {
        case LK_INSTRTYPE_NUMBER:
            code = new_code(instr, "number");
            code->value = instr->v;
            break;
        case LK_INSTRTYPE_STRING:
            code = new_code(instr, "text");
            code->value = instr->v;
            break;
        case LK_INSTRTYPE_CHAR:
            code = new_code(instr, "character");
            code->value = instr->v;
            break;
        case LK_INSTRTYPE_LIST:
            code = new_code(instr, "list");
            code->args = read_args(instr);
            break;
        case LK_INSTRTYPE_FUNC:
            code = new_code(instr, "function");
            code->func = LK_LFUNC(instr->v);
            code->params = read_all(vm, LK_LFUNC(instr->v)->cf.sigdef);
            code->body = read_all(vm, LK_LFUNC(instr->v)->first);
            code->result = vec_ptr_get(VEC(read_all(vm, LK_LFUNC(instr->v)->cf.resultdef)), 0);
            code->word = instr->word;
            break;
        case LK_INSTRTYPE_SCOPEMSG:
            code = new_call(instr, CHKOPT(instr->opts, LK_INSTROISGET) ? "get" : "bare", NULL);
            break;
        case LK_INSTRTYPE_SELFMSG:
            code = new_call(instr, "self", NULL);
            break;
        case LK_INSTRTYPE_APPLYMSG:
            code = new_call(instr, "dot", LK_OBJ(last));
            is_start = false;
            break;
        case LK_INSTRTYPE_SLOTMSG:
            code = new_call(instr, "slot", LK_OBJ(last));
            is_start = false;
            break;
        case LK_INSTRTYPE_APPLY:
            // The arguments of a call were read with it
            if (instr->prev != NULL && CHKOPT(instr->prev->opts, LK_INSTROHASMSGARGS))
                continue;

            code = new_code(instr, "value");
            code->on = LK_OBJ(last);
            code->args = read_args(instr);
            is_start = false;
            break;
        default:
            continue;
        }

        if (is_start || VEC_COUNT(VEC(result)) == 0)
            vec_ptr_push(VEC(result), LK_OBJ(code));

        else
            vec_ptr_set(VEC(result), -1, LK_OBJ(code));

        last = code;
    }

    return result;
}

// ext map - funcs
typedef lk_list_t *read_t(lk_vm_t *vm, lk_parser_t *parser, const lk_str_t *text);

static lk_list_t *read_code(lk_vm_t *vm, lk_parser_t *parser, const lk_str_t *text) {
    return read_all(vm, lk_parser_parse_all(parser, text));
}

static lk_list_t *read_parts(lk_vm_t *vm, lk_parser_t *parser, const lk_str_t *text) {
    parser->parts = lk_list_new(vm);
    lk_parser_parse_all(parser, text);
    return parser->parts;
}

// Gives a list with what was read, the line of the first mistake in how it's written, and what that is. Unlike parse
// this doesn't stop with an error, since it's for programs that look at other programs
static void read_text(lk_obj_t *self, lk_scope_t *local, read_t *read) {
    lk_vm_t *vm = VM;
    lk_parser_t *parser = lk_parser_new(vm);
    lk_list_t *result = lk_list_new(vm);
    struct lk_rsrcchain rsrc = {.isstr = true, .rsrc = lk_str_new_from_cstr(vm, "(read)"), .prev = vm->rsrc};
    struct lk_rescue rescue = {.prev = vm->rescue, .rsrc = vm->rsrc, .scope = vm->currscope};

    // Says itself where it stopped
    parser->is_lenient = true;

    // Keeps it while the text is read
    lk_scope_stack_push(local, LK_OBJ(parser));
    vm->rescue = &rescue;
    vm->rsrc = &rsrc;

    if (setjmp(rescue.buf)) {
        vec_ptr_push(VEC(result), LK_OBJ(lk_list_new(vm)));
        vec_ptr_push(VEC(result), LK_OBJ(lk_num_new_from_int(vm, parser->line)));
        vec_ptr_push(VEC(result), lk_obj_get_value_by_cstr(vm->lasterr, "message"));

    } else {
        lk_list_t *all = read(vm, parser, LK_STRING(ARG(0)));
        lk_str_t *rest = lk_parser_get_rest(parser);

        vec_ptr_push(VEC(result), LK_OBJ(all));
        vec_ptr_push(VEC(result), LK_OBJ(lk_num_new_from_int(vm, parser->line)));
        vec_ptr_push(VEC(result), rest != NULL ? LK_OBJ(rest) : NIL);
    }

    vm->rescue = rescue.prev;
    vm->rsrc = rsrc.prev;
    RETURN(result);
}

// Whether the function gives True for the values. It only sees the names in the scope
static void try_code_scope_list_num(lk_obj_t *self, lk_scope_t *local) {
    if (CODE(self)->func == NULL || LK_OBJ(ARG(0)) == VM->t_scope)
        lk_vm_raise_cstr(VM, "Only a function can run, and it needs a scope");

    RETURN(lk_check_try(CODE(self)->func, LK_SCOPE(ARG(0)), VEC(ARG(1)), CNUMBER(ARG(2))) ? TRUE : FALSE);
}

static void read_link_str(lk_obj_t *self, lk_scope_t *local) {
    read_text(self, local, read_code);
}

// With each part as a list of its kind and its text, also comments and spaces
static void read_parts_str(lk_obj_t *self, lk_scope_t *local) {
    read_text(self, local, read_parts);
}

// Gives the names from needs(Web, File) as a list, or NULL if the code is something else
lk_list_t *lk_code_read_needs(lk_instr_t *first) {
    lk_vm_t *vm = LK_VM(first);

    if (first->type != LK_INSTRTYPE_SCOPEMSG || vec_str_cmp_cstr(VEC(first->v), "needs") != 0 ||
        !CHKOPT(first->opts, LK_INSTROHASMSGARGS) || first->next == NULL || first->next->type != LK_INSTRTYPE_APPLY ||
        first->next->next == NULL || first->next->next->type != LK_INSTRTYPE_MORE)
        return NULL;

    lk_list_t *names = lk_list_new(vm);

    VEC_EACH_PTR(VEC(read_args(first->next)), i, arg, {
        if (vec_str_cmp_cstr(VEC(CODE(arg)->kind), "bare") != 0 || CODE(arg)->args != NULL) {
            vm->currinstr = first;
            lk_vm_raise_cstr(vm, "needs takes the names of what a file uses, as in needs(Web, File)");
        }

        vec_ptr_push(VEC(names), lk_obj_clone(LK_OBJ(CODE(arg)->name)));
    });
    return names;
}

// Only reads the first statement of a file, to know what it needs before it runs
static void needs_link_str(lk_obj_t *self, lk_scope_t *local) {
    lk_vm_t *vm = VM;
    FILE *stream = fopen(CSTRING(ARG(0)), "r");

    if (stream == NULL)
        lk_vm_raise_cstr(vm, "Cannot open file named %s", ARG(0));

    vec_t *text = vec_str_alloc_from_file(stream);

    fclose(stream);

    if (text == NULL)
        lk_vm_raise_cstr(vm, "Cannot read from file named %s", ARG(0));

    lk_parser_t *parser = lk_parser_new(vm);
    lk_str_t *code = lk_str_new_from_read(vm, text);
    struct lk_rsrcchain rsrc = {.isstr = false, .rsrc = LK_STRING(ARG(0)), .prev = vm->rsrc};

    lk_scope_stack_push(local, LK_OBJ(parser));
    lk_scope_stack_push(local, LK_OBJ(code));
    vm->rsrc = &rsrc;

    // Where a mistake in there is
    vm->currinstr = lk_parser_parse(parser, code);

    lk_instr_t *first = lk_parser_getmore(parser);
    lk_list_t *names = first != NULL ? lk_code_read_needs(first) : NULL;

    vm->rsrc = rsrc.prev;
    RETURN(names != NULL ? names : lk_list_new(vm));
}

void lk_code_lib_init(lk_vm_t *vm) {
    lk_obj_t *code = vm->t_code;

    lk_obj_set_cfunc_lk(vm->t_link, "_read", read_link_str, vm->t_str, NULL);
    lk_obj_set_cfunc_lk(vm->t_link, "_needs", needs_link_str, vm->t_str, NULL);
    lk_obj_set_cfunc_lk(vm->t_link, "_parts", read_parts_str, vm->t_str, NULL);
    lk_object_set(vm->t_link, "Code", code);
    lk_obj_set_cfunc_lk(code, "_try", try_code_scope_list_num, vm->t_scope, vm->t_list, vm->t_int, NULL);
    lk_obj_set_cfield(code, "kind", vm->t_str, offsetof(lk_code_t, kind));
    lk_obj_set_cfield(code, "line", vm->t_int, offsetof(lk_code_t, line));
    lk_obj_set_cfield(code, "on", vm->t_obj, offsetof(lk_code_t, on));
    lk_obj_set_cfield(code, "name", vm->t_str, offsetof(lk_code_t, name));
    lk_obj_set_cfield(code, "value", vm->t_obj, offsetof(lk_code_t, value));
    lk_obj_set_cfield(code, "args", vm->t_list, offsetof(lk_code_t, args));
    lk_obj_set_cfield(code, "params", vm->t_list, offsetof(lk_code_t, params));
    lk_obj_set_cfield(code, "body", vm->t_list, offsetof(lk_code_t, body));
    lk_obj_set_cfield(code, "gives", vm->t_obj, offsetof(lk_code_t, result));
    lk_obj_set_cfield(code, "word", vm->t_str, offsetof(lk_code_t, word));
}
