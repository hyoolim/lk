#include "code.h"
#include "lib.h"
#define CODE(v) (MADI_CODE(v))

// ext map - types
static MADI_OBJ_DEF_MARK_FUNC(mark_code) {
    mark(MADI_OBJ(CODE(self)->kind));
    mark(MADI_OBJ(CODE(self)->line));
    mark(CODE(self)->on);
    mark(MADI_OBJ(CODE(self)->name));
    mark(CODE(self)->value);
    mark(MADI_OBJ(CODE(self)->args));
    mark(MADI_OBJ(CODE(self)->params));
    mark(MADI_OBJ(CODE(self)->body));
    mark(MADI_OBJ(CODE(self)->func));
    mark(CODE(self)->result);
    mark(MADI_OBJ(CODE(self)->word));
}

void madi_code_type_init(madi_vm_t *vm) {
    vm->t_code = madi_obj_alloc_type(vm->t_obj, sizeof(madi_code_t));
    madi_obj_set_mark_func(vm->t_code, mark_code);
}

// new
static madi_code_t *new_code(madi_instr_t *from, const char *kind) {
    madi_vm_t *vm = MADI_VM_OF(from);
    madi_code_t *self = CODE(madi_obj_alloc(vm->t_code));

    self->kind = madi_str_new_from_cstr(vm, kind);
    self->line = madi_num_new_from_int(vm, from->line);
    self->start = from->start;
    self->end = from->end;
    return self;
}

static madi_list_t *read_all(madi_vm_t *vm, madi_instr_t *instr);

static madi_list_t *read_args(madi_instr_t *apply) {
    return read_all(MADI_VM_OF(apply), MADI_INSTR(apply->v));
}

static madi_code_t *new_call(madi_instr_t *instr, const char *kind, madi_obj_t *on) {
    madi_vm_t *vm = MADI_VM_OF(instr);
    madi_code_t *self = new_code(instr, kind);

    self->on = on;
    self->name = MADI_STR(instr->v);

    if (MADI_HAS_OPTION(instr->opts, MADI_INSTR_IS_START))
        self->starts = vm->t_true;

    if (MADI_HAS_OPTION(instr->opts, MADI_INSTR_HAS_MSG_ARGS) && instr->next != NULL &&
        instr->next->type == MADI_INSTR_TYPE_APPLY)
        self->args = read_args(instr->next);

    return self;
}

// Instructions come one after the other, like x .y @[1 ]. This puts what belongs together into one part
static madi_list_t *read_all(madi_vm_t *vm, madi_instr_t *instr) {
    madi_list_t *result = madi_list_new(vm);
    madi_code_t *last = NULL;

    for (; instr != NULL; instr = instr->next) {
        madi_code_t *code = NULL;
        bool is_start = true;

        switch (instr->type) {
        case MADI_INSTR_TYPE_NUM:
            code = new_code(instr, "number");
            code->value = instr->v;
            break;
        case MADI_INSTR_TYPE_STR:
            code = new_code(instr, "text");
            code->value = instr->v;
            break;
        case MADI_INSTR_TYPE_CHAR:
            code = new_code(instr, "character");
            code->value = instr->v;
            break;
        case MADI_INSTR_TYPE_LIST:
            code = new_code(instr, "list");
            code->args = read_args(instr);
            break;
        case MADI_INSTR_TYPE_FUNC:
            code = new_code(instr, "function");
            code->func = MADI_LFUNC(instr->v);
            code->params = read_all(vm, MADI_LFUNC(instr->v)->cf.sig_def);
            code->body = read_all(vm, MADI_LFUNC(instr->v)->first);
            code->result = vec_ptr_get(MADI_SEQ_DATA(read_all(vm, MADI_LFUNC(instr->v)->cf.result_def)), 0);
            code->word = instr->word;
            break;
        case MADI_INSTR_TYPE_SCOPE_MSG:
            code = new_call(instr, MADI_HAS_OPTION(instr->opts, MADI_INSTR_IS_GET) ? "get" : "bare", NULL);

            // [a, b] := list has what's on the left as arguments of a function, and only the list as its own
            if (vec_str_cmp_cstr(MADI_SEQ_DATA(code->name), "[]:=") == 0 && code->args != NULL) {
                code->params = MADI_CODE(vec_ptr_get(MADI_SEQ_DATA(code->args), 0))->params;
                vec_ptr_remove(MADI_SEQ_DATA(code->args), 0);
            }

            break;
        case MADI_INSTR_TYPE_SELF_MSG:
            code = new_call(instr, "self", NULL);
            break;
        case MADI_INSTR_TYPE_APPLY_MSG:
            code = new_call(instr, "dot", MADI_OBJ(last));
            is_start = false;
            break;
        case MADI_INSTR_TYPE_SLOT_MSG:
            code = new_call(instr, "slot", MADI_OBJ(last));
            is_start = false;
            break;
        case MADI_INSTR_TYPE_APPLY:
            // The arguments of a call were read with it
            if (instr->prev != NULL && MADI_HAS_OPTION(instr->prev->opts, MADI_INSTR_HAS_MSG_ARGS))
                continue;

            code = new_code(instr, "value");
            code->on = MADI_OBJ(last);
            code->args = read_args(instr);
            is_start = false;
            break;
        default:
            continue;
        }

        if (is_start || VEC_COUNT(MADI_SEQ_DATA(result)) == 0)
            vec_ptr_push(MADI_SEQ_DATA(result), MADI_OBJ(code));

        else
            vec_ptr_set(MADI_SEQ_DATA(result), -1, MADI_OBJ(code));

        last = code;
    }

    return result;
}

// ext map - funcs
typedef madi_list_t *read_t(madi_vm_t *vm, madi_parser_t *parser, const madi_str_t *text);

static madi_list_t *read_code(madi_vm_t *vm, madi_parser_t *parser, const madi_str_t *text) {
    return read_all(vm, madi_parser_parse_all(parser, text));
}

static madi_list_t *read_parts(madi_vm_t *vm, madi_parser_t *parser, const madi_str_t *text) {
    parser->parts = madi_list_new(vm);
    madi_parser_parse_all(parser, text);
    return parser->parts;
}

// Gives a list with what was read, the line of the first mistake in how it's written, what that is, and the line and
// text for each variable that hides another one. Unlike parse this doesn't stop with an error, since it's for programs
// that look at other programs
static void read_text(madi_obj_t *self, madi_scope_t *local, read_t *read) {
    madi_vm_t *vm = MADI_VM;
    madi_parser_t *parser = madi_parser_new(vm);
    madi_list_t *result = madi_list_new(vm);
    struct madi_rsrc_chain rsrc = {.is_str = true, .rsrc = madi_str_new_from_cstr(vm, "(read)"), .prev = vm->rsrc};
    struct madi_rescue rescue = {.prev = vm->rescue, .rsrc = vm->rsrc, .scope = vm->current_scope};

    // Says itself where it stopped
    parser->is_lenient = true;

    // Keeps it while the text is read
    madi_scope_stack_push(local, MADI_OBJ(parser));
    vm->rescue = &rescue;
    vm->rsrc = &rsrc;

    if (setjmp(rescue.buf)) {
        vec_ptr_push(MADI_SEQ_DATA(result), MADI_OBJ(parser->parts != NULL ? parser->parts : madi_list_new(vm)));
        vec_ptr_push(MADI_SEQ_DATA(result), MADI_OBJ(madi_num_new_from_int(vm, parser->line)));
        vec_ptr_push(MADI_SEQ_DATA(result), madi_obj_get_value_by_cstr(vm->last_err, "message"));

    } else {
        madi_list_t *all = read(vm, parser, MADI_STR(MADI_ARG(0)));
        madi_str_t *rest = madi_parser_get_rest(parser);

        vec_ptr_push(MADI_SEQ_DATA(result), MADI_OBJ(all));
        vec_ptr_push(MADI_SEQ_DATA(result), MADI_OBJ(madi_num_new_from_int(vm, parser->line)));
        vec_ptr_push(MADI_SEQ_DATA(result), rest != NULL ? MADI_OBJ(rest) : MADI_NIL);
    }

    vec_ptr_push(MADI_SEQ_DATA(result), MADI_OBJ(parser->problems != NULL ? parser->problems : madi_list_new(vm)));
    vm->rescue = rescue.prev;
    vm->rsrc = rsrc.prev;
    MADI_RETURN(result);
}

// Whether the function gives True for the values. It only sees the names in the scope
static void try_code_scope_list_num(madi_obj_t *self, madi_scope_t *local) {
    if (CODE(self)->func == NULL || MADI_OBJ(MADI_ARG(0)) == MADI_VM->t_scope)
        madi_vm_raise_cstr(MADI_VM, "Only a function can run, and it needs a scope");

    MADI_RETURN(
        madi_check_try(
            CODE(self)->func, MADI_SCOPE(MADI_ARG(0)), MADI_SEQ_DATA(MADI_ARG(1)), MADI_NUM_TO_INDEX(MADI_ARG(2)))
            ? MADI_TRUE
            : MADI_FALSE);
}

static void start_code(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(madi_num_new_from_int(MADI_VM, CODE(self)->start));
}

static void end_code(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(madi_num_new_from_int(MADI_VM, CODE(self)->end));
}

static void read_link_str(madi_obj_t *self, madi_scope_t *local) {
    read_text(self, local, read_code);
}

// With each part as a list of its kind and its text, also comments and spaces
static void read_parts_str(madi_obj_t *self, madi_scope_t *local) {
    read_text(self, local, read_parts);
}

// Gives the names from needs(Web, File) as a list, or NULL if the code is something else
madi_list_t *madi_code_read_needs(madi_instr_t *first) {
    madi_vm_t *vm = MADI_VM_OF(first);

    if (first->type != MADI_INSTR_TYPE_SCOPE_MSG || vec_str_cmp_cstr(MADI_SEQ_DATA(first->v), "needs") != 0 ||
        !MADI_HAS_OPTION(first->opts, MADI_INSTR_HAS_MSG_ARGS) || first->next == NULL ||
        first->next->type != MADI_INSTR_TYPE_APPLY || first->next->next == NULL ||
        first->next->next->type != MADI_INSTR_TYPE_MORE)
        return NULL;

    madi_list_t *names = madi_list_new(vm);

    VEC_EACH_PTR(MADI_SEQ_DATA(read_args(first->next)), i, arg, {
        if (vec_str_cmp_cstr(MADI_SEQ_DATA(CODE(arg)->kind), "bare") != 0 || CODE(arg)->args != NULL) {
            vm->current_instr = first;
            madi_vm_raise_cstr(vm, "needs takes the names of what a file uses, as in needs(Web, File)");
        }

        vec_ptr_push(MADI_SEQ_DATA(names), madi_obj_clone(MADI_OBJ(CODE(arg)->name)));
    });
    return names;
}

// Only reads the first statement of a file, to know what it needs before it runs
static void needs_link_str(madi_obj_t *self, madi_scope_t *local) {
    madi_vm_t *vm = MADI_VM;
    FILE *stream = fopen(MADI_STR_TO_CSTR(MADI_ARG(0)), "r");

    if (stream == NULL)
        madi_vm_raise_cstr(vm, "Cannot open file named %s", MADI_ARG(0));

    vec_t *text = vec_str_alloc_from_file(stream);

    fclose(stream);

    if (text == NULL)
        madi_vm_raise_cstr(vm, "Cannot read from file named %s", MADI_ARG(0));

    madi_parser_t *parser = madi_parser_new(vm);
    madi_str_t *code = madi_str_new_from_read(vm, text);
    struct madi_rsrc_chain rsrc = {.is_str = false, .rsrc = MADI_STR(MADI_ARG(0)), .prev = vm->rsrc};

    madi_scope_stack_push(local, MADI_OBJ(parser));
    madi_scope_stack_push(local, MADI_OBJ(code));
    vm->rsrc = &rsrc;

    // Where a mistake in there is
    vm->current_instr = madi_parser_parse(parser, code);

    madi_instr_t *first = madi_parser_get_more(parser);
    madi_list_t *names = first != NULL ? madi_code_read_needs(first) : NULL;

    vm->rsrc = rsrc.prev;
    MADI_RETURN(names != NULL ? names : madi_list_new(vm));
}

// The same for the text of a file, and Nil if it asks for nothing
static void needs_in_link_str(madi_obj_t *self, madi_scope_t *local) {
    madi_vm_t *vm = MADI_VM;
    madi_parser_t *parser = madi_parser_new(vm);

    madi_scope_stack_push(local, MADI_OBJ(parser));
    vm->current_instr = madi_parser_parse(parser, MADI_STR(MADI_ARG(0)));

    madi_instr_t *first = madi_parser_get_more(parser);
    madi_list_t *names = first != NULL ? madi_code_read_needs(first) : NULL;

    MADI_RETURN(names != NULL ? MADI_OBJ(names) : MADI_NIL);
}

void madi_code_lib_init(madi_vm_t *vm) {
    madi_obj_t *code = vm->t_code;

    madi_obj_set_cfunc_madi(vm->t_madi, "read", read_link_str, vm->t_str, NULL);
    madi_obj_set_cfunc_madi(vm->t_madi, "_needs", needs_link_str, vm->t_str, NULL);
    madi_obj_set_cfunc_madi(vm->t_madi, "_needs_in", needs_in_link_str, vm->t_str, NULL);
    madi_obj_set_cfunc_madi(vm->t_madi, "_parts", read_parts_str, vm->t_str, NULL);
    madi_obj_set_by_cstr(vm->t_madi, "Code", code);
    madi_obj_set_cfunc_madi(code, "_try", try_code_scope_list_num, vm->t_scope, vm->t_list, vm->t_int, NULL);
    madi_obj_set_cfunc_madi(code, "start", start_code, NULL);
    madi_obj_set_cfunc_madi(code, "end", end_code, NULL);
    madi_obj_set_cfunc_result(code, vm->t_int, "start", "end", NULL);
    madi_obj_set_cfield(code, "kind", vm->t_str, offsetof(madi_code_t, kind));
    madi_obj_set_cfield(code, "line", vm->t_int, offsetof(madi_code_t, line));
    madi_obj_set_cfield(code, "on", vm->t_obj, offsetof(madi_code_t, on));
    madi_obj_set_cfield(code, "name", vm->t_str, offsetof(madi_code_t, name));
    madi_obj_set_cfield(code, "value", vm->t_obj, offsetof(madi_code_t, value));
    madi_obj_set_cfield(code, "args", vm->t_list, offsetof(madi_code_t, args));
    madi_obj_set_cfield(code, "params", vm->t_list, offsetof(madi_code_t, params));
    madi_obj_set_cfield(code, "body", vm->t_list, offsetof(madi_code_t, body));
    madi_obj_set_cfield(code, "gives", vm->t_obj, offsetof(madi_code_t, result));
    madi_obj_set_cfield(code, "starts?", vm->t_obj, offsetof(madi_code_t, starts));
    madi_obj_set_cfield(code, "word", vm->t_str, offsetof(madi_code_t, word));
}
