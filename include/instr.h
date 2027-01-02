#ifndef MADI_INSTR_H
#define MADI_INSTR_H
#include "types.h"

// type
// Where a message was found the last time, which is the same for everything with the same view and type. Outdated when
// behind madi_vm.lookup_version
struct madi_cache {
    madi_view_t *view;
    madi_obj_t *type; // In the _type slot, or NULL without one
    madi_obj_t *owner;
    struct madi_slot *slot;
    unsigned int version;
};

#define MADI_PLACE_DEPTH 4

struct madi_instr {
    struct madi_common o;
    enum madi_instr_type {
        MADI_INSTR_TYPE_NONE = 0,
        MADI_INSTR_TYPE_FUNC = 1,
        MADI_INSTR_TYPE_APPLY,
        MADI_INSTR_TYPE_LIST,
        MADI_INSTR_TYPE_GROUP,
        MADI_INSTR_TYPE_STR,
        MADI_INSTR_TYPE_CHAR,
        MADI_INSTR_TYPE_NUM,
        MADI_INSTR_TYPE_APPLY_MSG,
        MADI_INSTR_TYPE_SCOPE_MSG,
        MADI_INSTR_TYPE_SELF_MSG,
        MADI_INSTR_TYPE_SLOT_MSG,
        MADI_INSTR_TYPE_MORE
    } type;

    // What the garbage collector looks at, next to each other, since most of the objects of a big program are these
    madi_instr_t *prev;
    madi_instr_t *next;
    madi_str_t *rsrc;
    madi_obj_t *v;
    madi_str_t *comment;
    madi_str_t *word; // In front of a block, like else in if (x) { ... } else { ... }. NULL for others
    struct madi_unit *unit, *unit_real;
    madi_instr_t *original; // What this is a copy of, or NULL
    int line;
    int column;

    // Which part of the text it's from, in bytes: the name of a message, or a function with its braces. Start is -1 for
    // what isn't in there, and end is only known for functions
    int start;
    int end;
    uint8_t opts;
    struct madi_cache cache; // Only for messages

    // Where the name was the last time for scopes with the same layouts. Depth is 0 if that isn't known, and otherwise
    // how many scopes it took
    struct {
        madi_layout_t *at[MADI_PLACE_DEPTH];
        uint8_t depth;
        unsigned int version;
        bool is_outside; // In none of them, so it's in what every scope has
        int16_t index;
    } place;
    madi_layout_t *own; // Same for what an object has itself, at own_index, or -1 if it doesn't
    int own_index;

    // Only for the arguments of something like if, see find_relay in vm.c
    struct {
        madi_obj_t *slotv;
        madi_func_t *funcs[2]; // For False and True
        unsigned int version;
    } relay;

    // What the name of a message means to the interpreter, found out the first time that it runs
    enum madi_name_kind {
        MADI_NAME_KIND_UNKNOWN,
        MADI_NAME_KIND_OTHER,
        MADI_NAME_KIND_AT,
        MADI_NAME_KIND_AND,    // &&
        MADI_NAME_KIND_OR,     // ||
        MADI_NAME_KIND_NIL_OR, // |||
        MADI_NAME_KIND_ASSIGN, // =
        MADI_NAME_KIND_DEFINE, // : and :=
        MADI_NAME_KIND_ADD,    // +=
        MADI_NAME_KIND_UPDATE  // -= and the others like that
    } name_kind;
    uint32_t name_hash; // Known once name_kind is

    // Whether what's in an argument list or a list can be worked out all at once, see do_at_once in vm.c
    enum madi_simplicity { MADI_SIMPLICITY_UNKNOWN, MADI_SIMPLICITY_SIMPLE, MADI_SIMPLICITY_OTHER } simplicity;
    uint8_t misses;  // Goes up when it looked simple but wasn't
    bool has_blocks; // Somewhere inside, known once simplicity is

    uint64_t origin; // Which text it's from and where in there, or 0 if nobody wants to know. See coverage.c
    bool is_covered; // Whether the file of that has it already

    int runs;           // As the start of a statement
    long watched_since; // Which time these are for, see watch.c
    bool is_awaited;    // Whether someone wants to know if this statement runs, see await_lines_vm_func_list
    int times_watched, times_called;
    bool has_defaults; // The first one of a function that sets arguments which were left out
    bool is_body;      // What comes after those

    // Only for the first one of a block, see madi_instr_read_is_simple_block
    struct {
        enum madi_simplicity simplicity;
        uint8_t misses;
        bool has_definitions;
        bool is_pure; // Changes nothing, unless something that it calls does
    } block;
};

// ext map
void madi_instr_type_init(madi_vm_t *vm);
void madi_instr_lib_init(madi_vm_t *vm);

// new
madi_instr_t *madi_instr_new(madi_parser_t *parser);
madi_instr_t *madi_instr_new_more(madi_parser_t *parser);
madi_instr_t *madi_instr_new_func(madi_parser_t *parser, madi_instr_t *first);
madi_instr_t *madi_instr_new_arglist(madi_parser_t *parser, madi_instr_t *first);
madi_instr_t *madi_instr_new_str(madi_parser_t *parser, madi_str_t *s);
madi_instr_t *madi_instr_new_empty(madi_parser_t *parser);
madi_instr_t *madi_instr_new_number(madi_parser_t *parser, num_t num);
madi_instr_t *madi_instr_new_char(madi_parser_t *parser, uint32_t c);
madi_instr_t *madi_instr_new_message(madi_parser_t *parser, madi_str_t *name);
madi_instr_t *madi_instr_new_scope_message(madi_parser_t *parser, madi_str_t *name);

madi_instr_t *madi_instr_copy(madi_instr_t *first, madi_instr_t *end);

// info
enum madi_name_kind madi_instr_read_name_kind(madi_instr_t *self);

static inline enum madi_name_kind madi_instr_get_name_kind(madi_instr_t *self) {
    return self->name_kind != MADI_NAME_KIND_UNKNOWN ? self->name_kind : madi_instr_read_name_kind(self);
}

static inline uint32_t madi_instr_get_name_hash(madi_instr_t *self) {
    madi_instr_get_name_kind(self);
    return self->name_hash;
}

// Whether the right side is only worked out if it's needed
static inline bool madi_instr_is_logic(madi_instr_t *self) {
    enum madi_name_kind kind = madi_instr_get_name_kind(self);

    return kind >= MADI_NAME_KIND_AND && kind <= MADI_NAME_KIND_NIL_OR;
}

bool madi_instr_is_same_word(madi_instr_t *self, madi_instr_t *other);
bool madi_instr_read_is_simple(madi_instr_t *self);
bool madi_instr_read_is_simple_block(madi_instr_t *first);
madi_instr_t *madi_instr_get_step_end(madi_instr_t *self);
bool madi_instr_is_call(madi_instr_t *self);
madi_instr_t *madi_instr_get_call_end(madi_instr_t *self);
madi_instr_t *madi_instr_get_only_arg(madi_instr_t *self);
void madi_instr_print(madi_instr_t *);
madi_str_t *madi_instr_message(madi_obj_t *self);
#endif
