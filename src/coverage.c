// Keeps which statements ran. The environment variable MADI_COVERAGE turns it on,
// with the name of a file to keep it in. Programs that run at the same time or later can share that file, and it has
// what ran until then even if one of them is killed. Coverage in stdlib/coverage.madi compares it with the code.
//
// While it's on, the loop in run (vm.c) does everything itself, without compact steps and without doing calls at once,
// as for watch.c.
//
// The file is a table of 64-bit numbers, one for each statement that ran. A number is made from the text of the whole
// source file and a place in there. With the text instead of the name of the file, a copy counts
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
void madi_coverage_add_statement(madi_vm_t *vm, madi_instr_t *instr) {
    if (instr->is_covered || instr->origin == 0 || instr->type == MADI_INSTR_TYPE_MORE)
        return;

    instr->is_covered = true;

    uint64_t key = instr->origin;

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

// For a block such as { name = 'tea' } or { name : String }, which is only read. Its values run by themselves
void madi_coverage_add_fields(madi_vm_t *vm, madi_instr_t *first) {
    if (vm->coverage == NULL)
        return;

    for (madi_instr_t *i = first; i != NULL; i = madi_instr_get_step_end(i))
        madi_coverage_add_statement(vm, i);
}

// The right side of && and the others like it. It only runs if the left one doesn't say enough, as a statement of its
// own
void madi_coverage_add_right(madi_vm_t *vm, madi_instr_t *apply) {
    if (vm->coverage != NULL && apply->v != NULL)
        madi_coverage_add_statement(vm, MADI_INSTR(apply->v));
}

// ext map - funcs
static vec_t *add_list(vec_t *to, madi_vm_t *vm) {
    madi_list_t *list = madi_list_new(vm);

    vec_ptr_push(to, MADI_OBJ(list));
    return MADI_SEQ_DATA(list);
}

static void add_num(vec_t *to, madi_vm_t *vm, int n) {
    vec_ptr_push(to, MADI_OBJ(madi_num_new_from_int(vm, n)));
}

static void add_pieces(vec_t *to, madi_vm_t *vm, _Atomic uint64_t *table, madi_instr_t *first, madi_instr_t *end);

// Adds one piece of code as [start, end, statements], and its statements as [line, whether it ran, the pieces in it].
// Without braces, as in x ? 1 ! 2, there's only one statement, and the end is -1. Start and end are bytes
static void add_piece(vec_t *to, madi_vm_t *vm, _Atomic uint64_t *table, madi_instr_t *first, madi_instr_t *braces) {
    vec_t *piece = add_list(to, vm);

    add_num(piece, vm, braces != NULL ? braces->start : first->start);
    add_num(piece, vm, braces != NULL ? braces->end : -1);

    vec_t *statements = add_list(piece, vm);

    for (madi_instr_t *i = first; i != NULL;) {
        madi_instr_t *end = madi_instr_get_step_end(i);

        // Recordings leave that out, since it's done before the file runs
        if (i->type != MADI_INSTR_TYPE_SCOPE_MSG || vec_str_cmp_cstr(MADI_SEQ_DATA(i->v), "needs") != 0) {
            vec_t *statement = add_list(statements, vm);
            bool is_there;

            find(table, i->origin, &is_there);
            add_num(statement, vm, i->line);
            vec_ptr_push(statement, is_there ? vm->t_true : vm->t_false);
            add_pieces(add_list(statement, vm), vm, table, i, end);
        }

        i = end;
    }
}

// A piece is what runs only if something else asks for it: every function, every block, and every argument that's
// handed over before it runs. Nobody has to know what if or ? means for that
static void add_pieces(vec_t *to, madi_vm_t *vm, _Atomic uint64_t *table, madi_instr_t *first, madi_instr_t *end) {
    for (madi_instr_t *i = first; i != end; i = i->next) {
        if (i->type == MADI_INSTR_TYPE_FUNC) {
            // There's nothing to run in an empty one
            if (MADI_LFUNC(i->v)->first != NULL)
                add_piece(to, vm, table, MADI_LFUNC(i->v)->first, i->start >= 0 ? i : NULL);

        } else if (i->type == MADI_INSTR_TYPE_APPLY_MSG && MADI_HAS_OPTION(i->opts, MADI_INSTR_HAS_MSG_ARGS) &&
                   madi_instr_is_logic(i)) {
            i = i->next;
            add_piece(to, vm, table, MADI_INSTR(i->v), NULL);

        } else if (i->type == MADI_INSTR_TYPE_APPLY || i->type == MADI_INSTR_TYPE_LIST)
            add_pieces(to, vm, table, MADI_INSTR(i->v), NULL);
    }
}

// Gives the pieces of some code with what the file knows about them. The first one is all of it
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

    if (first != NULL)
        add_piece(MADI_SEQ_DATA(result), vm, table, first, NULL);

    munmap((void *)table, TABLE_SIZE);
    MADI_RETURN(result);
}

// bind all c funcs to madi equiv
void madi_coverage_lib_init(madi_vm_t *vm) {
    madi_obj_set_cfunc_madi(vm->t_vm, "covered", covered_vm_str_str, vm->t_str, vm->t_str, NULL);
}
