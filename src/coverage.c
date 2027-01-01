// Keeps which statements ran, and which way each condition went. The environment variable MADI_COVERAGE turns it on,
// with the name of a file to keep it in. Programs that run at the same time or later can share that file, and it has
// what ran until then even if one of them is killed. Coverage in stdlib/coverage.madi compares it with the code.
//
// While it's on, the loop in run (vm.c) does everything itself, without compact steps and without doing calls at once,
// as for watch.c.
//
// The file is a table of 64-bit numbers, one for each thing that happened. A number is made from the text of the whole
// source file, a place in there, and what happened there. With the text instead of the name of the file, a copy counts
// as the same code, and so does the code in a recording. After a change it's other code, so nothing old gets mixed in.
#include "coverage.h"
#include "lib.h"
#include <fcntl.h>
#include <stdatomic.h>
#include <sys/mman.h>
#include <unistd.h>

enum {
    TABLE_LENGTH = 1 << 20,
    TABLE_SIZE = TABLE_LENGTH * 8 // Files only take up as much as is used in most file systems
};

enum { RAN = 1, WAS_NO = 2, WAS_YES = 4 };

struct madi_coverage {
    _Atomic uint64_t *table;
};

// 64-bit numbers in a file only work next to other programs if nothing has to be locked for them
_Static_assert(sizeof(_Atomic uint64_t) == 8, "atomic numbers take up nothing else");

// info
static uint64_t mix(uint64_t hash, uint64_t n) {
    hash = (hash ^ n) * 0x9e3779b97f4a7c15u;
    return hash ^ (hash >> 29);
}

// Recordings leave out empty lines at the end
uint64_t madi_coverage_hash_text(const madi_str_t *text) {
    vec_t *all = MADI_SEQ_DATA(text);
    const uint8_t *at = (const uint8_t *)all->first;
    int length = VEC_COUNT(all);
    uint64_t hash = 14695981039346656037u;

    while (length > 0 && (at[length - 1] == '\n' || at[length - 1] == ' '))
        length--;

    for (int i = 0; i < length; i++)
        hash = (hash ^ at[i]) * 1099511628211u;

    // 0 is for code that nobody asked about
    return hash != 0 ? hash : 1;
}

// Remembers where an instruction is, which starts at that byte of the text. Its line counts from the start of the text,
// also if that's a part of a recording, and what was added in front of the first one doesn't count
void madi_coverage_place(madi_parser_t *parser, madi_instr_t *instr, int at) {
    if (parser->source == 0)
        return;

    vec_t *text = MADI_SEQ_DATA(parser->text);
    const uint8_t *all = (const uint8_t *)text->first;
    int start = at, line = instr->line - (parser->first_line > 0 ? parser->first_line - 1 : 0);

    while (start > 0 && all[start - 1] != '\n')
        start--;

    if (start == 0 && parser->made_from != NULL) {
        int added = VEC_COUNT(text) - VEC_COUNT(MADI_SEQ_DATA(parser->made_from));

        start = added > 0 ? added : 0;
    }

    uint64_t origin = mix(mix(mix(parser->source, (uint64_t)line), (uint64_t)(at - start)), (uint64_t)instr->type);

    instr->origin = origin != 0 ? origin : 1;
}

static uint64_t get_key(madi_instr_t *instr, int what) {
    uint64_t key = mix(instr->origin, (uint64_t)what);

    return key != 0 ? key : 1;
}

// Where the number is or would go, or NULL if there's no room
static _Atomic uint64_t *find(_Atomic uint64_t *table, uint64_t key, bool *is_there) {
    for (size_t i = 0; i < TABLE_LENGTH; i++) {
        _Atomic uint64_t *at = &table[(key + i) % TABLE_LENGTH];
        uint64_t found = atomic_load_explicit(at, memory_order_relaxed);

        *is_there = found == key;

        if (*is_there || found == 0)
            return at;
    }

    return NULL;
}

// new
static _Atomic uint64_t *map_table(const char *path, bool is_new) {
    int fd = open(path, (is_new ? O_RDWR | O_CREAT : O_RDONLY) | O_CLOEXEC, 0666);

    if (fd < 0)
        return NULL;

    off_t size = lseek(fd, 0, SEEK_END);
    void *table = MAP_FAILED;

    // Making it longer again does nothing, so it doesn't matter who's first
    if (size == TABLE_SIZE || (is_new && size == 0 && ftruncate(fd, TABLE_SIZE) == 0))
        table = mmap(NULL, TABLE_SIZE, is_new ? PROT_READ | PROT_WRITE : PROT_READ, MAP_SHARED, fd, 0);

    close(fd);
    return table != MAP_FAILED ? table : NULL;
}

void madi_coverage_open(madi_vm_t *vm) {
    const char *path = getenv("MADI_COVERAGE");

    vm->coverage = NULL;

    if (path == NULL || *path == '\0')
        return;

    _Atomic uint64_t *table = map_table(path, true);

    // Going on would look as if nothing ran
    if (table == NULL) {
        fprintf(stderr, "Cannot keep what runs in %s, which MADI_COVERAGE says\n", path);
        exit(EXIT_FAILURE);
    }

    vm->coverage = mem_alloc(sizeof(struct madi_coverage));
    vm->coverage->table = table;
}

void madi_coverage_close(madi_vm_t *vm) {
    if (vm->coverage == NULL)
        return;

    munmap((void *)vm->coverage->table, TABLE_SIZE);
    mem_free(vm->coverage);
    vm->coverage = NULL;
}

// update
static void add(madi_vm_t *vm, madi_instr_t *instr, int what) {
    if (instr->covered & what || instr->origin == 0)
        return;

    instr->covered |= what;

    uint64_t key = get_key(instr, what);

    for (;;) {
        bool is_there;
        uint64_t empty = 0;
        _Atomic uint64_t *at = find(vm->coverage->table, key, &is_there);

        if (at == NULL) {
            fprintf(stderr, "There's no more room in the file of MADI_COVERAGE. Start with a new one\n");
            exit(EXIT_FAILURE);
        }

        // Otherwise another program was quicker
        if (is_there || atomic_compare_exchange_strong(at, &empty, key) || empty == key)
            return;
    }
}

void madi_coverage_add_statement(madi_vm_t *vm, madi_instr_t *instr) {
    if (instr->type != MADI_INSTR_TYPE_MORE)
        add(vm, instr, RAN);
}

// For a block such as { name = 'tea' } or { name : String }, which is only read. Its values run by themselves
void madi_coverage_add_fields(madi_vm_t *vm, madi_instr_t *first) {
    if (vm->coverage == NULL)
        return;

    for (madi_instr_t *i = first; i != NULL; i = madi_instr_get_step_end(i))
        madi_coverage_add_statement(vm, i);
}

void madi_coverage_add_answer(madi_vm_t *vm, madi_instr_t *msg, bool is_yes) {
    add(vm, msg, is_yes ? WAS_YES : WAS_NO);
}

// These are functions like any other, so only their names say that they're conditions
static bool is_question(madi_instr_t *instr) {
    return instr->type == MADI_INSTR_TYPE_APPLY_MSG && vec_str_cmp_cstr(MADI_SEQ_DATA(instr->v), "?") == 0;
}

static bool is_if(madi_instr_t *instr) {
    return instr->type == MADI_INSTR_TYPE_SCOPE_MSG && (vec_str_cmp_cstr(MADI_SEQ_DATA(instr->v), "if") == 0 ||
                                                        vec_str_cmp_cstr(MADI_SEQ_DATA(instr->v), "while") == 0);
}

// For if, while and ?, once their arguments are there
void madi_coverage_add_call(madi_vm_t *vm, madi_instr_t *msg, madi_obj_t *recv, madi_scope_t *args) {
    if (msg->origin == 0 || msg->covered == (WAS_NO | WAS_YES))
        return;

    madi_obj_t *answer = is_question(msg) ? recv
                         : is_if(msg) && VEC_IS_INIT(&args->stack) && VEC_COUNT(&args->stack) > 0
                             ? VEC_AT_PTR(&args->stack, 0)
                             : NULL;

    if (answer == vm->t_true || answer == vm->t_false)
        madi_coverage_add_answer(vm, msg, answer == vm->t_true);
}

// ext map - funcs
static bool has(_Atomic uint64_t *table, madi_instr_t *instr, int what) {
    bool is_there;

    find(table, get_key(instr, what), &is_there);
    return is_there;
}

static void add_place(madi_list_t *to, _Atomic uint64_t *table, madi_instr_t *instr, bool is_condition) {
    madi_vm_t *vm = MADI_VM_OF(to);
    madi_list_t *place = madi_list_new(vm);
    vec_t *all = MADI_SEQ_DATA(place);

    vec_ptr_push(MADI_SEQ_DATA(to), MADI_OBJ(place));
    vec_ptr_push(all, MADI_OBJ(madi_num_new_from_int(vm, instr->line)));

    if (is_condition) {
        vec_ptr_push(all, madi_obj_clone(instr->v));
        vec_ptr_push(all, has(table, instr, WAS_YES) ? vm->t_true : vm->t_false);
        vec_ptr_push(all, has(table, instr, WAS_NO) ? vm->t_true : vm->t_false);

    } else
        vec_ptr_push(all, has(table, instr, RAN) ? vm->t_true : vm->t_false);
}

// Goes through all of the code. Blocks without braces, as in x ? 1 ! 2, are only one side of a condition
static void add_places(madi_list_t *to, _Atomic uint64_t *table, madi_instr_t *first, bool is_body) {
    bool is_start = is_body;

    for (madi_instr_t *i = first; i != NULL; i = i->next) {
        // Recordings leave that out, since it's done before the file runs
        bool is_needs = i->type == MADI_INSTR_TYPE_SCOPE_MSG && vec_str_cmp_cstr(MADI_SEQ_DATA(i->v), "needs") == 0;

        if (is_start && !is_needs)
            add_place(to, table, i, false);

        if (MADI_HAS_OPTION(i->opts, MADI_INSTR_HAS_MSG_ARGS) &&
            (is_question(i) || is_if(i) || (i->type == MADI_INSTR_TYPE_APPLY_MSG && madi_instr_is_logic(i))))
            add_place(to, table, i, true);

        if (i->type == MADI_INSTR_TYPE_APPLY || i->type == MADI_INSTR_TYPE_LIST)
            add_places(to, table, MADI_INSTR(i->v), false);

        else if (i->type == MADI_INSTR_TYPE_FUNC)
            add_places(to, table, MADI_LFUNC(i->v)->first, i->start >= 0);

        is_start = is_body && MADI_HAS_OPTION(i->opts, MADI_INSTR_IS_END);
    }
}

// Gives all places in the code with what the file knows about them: [line, whether it ran] for a statement, and
// [line, name, whether it was True, whether it was False] for a condition
static void covered_vm_str_str(madi_obj_t *self, madi_scope_t *local) {
    madi_vm_t *vm = MADI_VM;
    _Atomic uint64_t *table = map_table(MADI_STR_TO_CSTR(MADI_ARG(0)), false);

    if (table == NULL)
        madi_vm_raise_cstr(vm, "%s is not a file from MADI_COVERAGE", MADI_ARG(0));

    munmap((void *)table, TABLE_SIZE);

    madi_parser_t *parser = madi_parser_new(vm);
    madi_list_t *result = madi_list_new(vm);

    // Keeps them while the text is read
    madi_scope_stack_push(local, MADI_OBJ(parser));
    madi_scope_stack_push(local, MADI_OBJ(result));
    parser->is_counted = true;

    // A mistake in the code raises an error, so the table is only open after that
    madi_instr_t *first = madi_parser_parse_all(parser, MADI_STR(MADI_ARG(1)));

    if (first != NULL)
        madi_scope_stack_push(local, MADI_OBJ(first));

    table = map_table(MADI_STR_TO_CSTR(MADI_ARG(0)), false);

    if (table == NULL)
        madi_vm_raise_cstr(vm, "%s is not a file from MADI_COVERAGE", MADI_ARG(0));

    add_places(result, table, first, true);
    munmap((void *)table, TABLE_SIZE);
    MADI_RETURN(result);
}

// bind all c funcs to madi equiv
void madi_coverage_lib_init(madi_vm_t *vm) {
    madi_obj_set_cfunc_madi(vm->t_vm, "covered", covered_vm_str_str, vm->t_str, vm->t_str, NULL);
}
