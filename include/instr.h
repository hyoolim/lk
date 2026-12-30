#ifndef LK_INSTR_H
#define LK_INSTR_H
#include "types.h"

// type
// Where a message was found the last time, which is the same for everything with the same view and type. Outdated when
// behind lk_vm.lookup_version
struct lk_cache {
    lk_view_t *view;
    lk_obj_t *type; // In the _type slot, or NULL without one
    lk_obj_t *owner;
    struct lk_slot *slot;
    unsigned int version;
};

#define LK_PLACE_DEPTH 4

struct lk_instr {
    struct lk_common o;
    enum lk_instrtype_t {
        LK_INSTRTYPE_NONE = 0,
        LK_INSTRTYPE_FUNC = 1,
        LK_INSTRTYPE_APPLY,
        LK_INSTRTYPE_LIST,
        LK_INSTRTYPE_GROUP,
        LK_INSTRTYPE_STRING,
        LK_INSTRTYPE_CHAR,
        LK_INSTRTYPE_NUMBER,
        LK_INSTRTYPE_APPLYMSG,
        LK_INSTRTYPE_SCOPEMSG,
        LK_INSTRTYPE_SELFMSG,
        LK_INSTRTYPE_SLOTMSG,
        LK_INSTRTYPE_MORE
    } type;
    lk_instr_t *prev;
    lk_instr_t *next;
    lk_str_t *rsrc;
    int line;
    int column;
    lk_obj_t *v;
    lk_str_t *comment;
    lk_str_t *word; // In front of a block, like else in if (x) { ... } else { ... }. NULL for others
    uint8_t opts;
    struct lk_cache cache; // Only for messages

    // Where the name was the last time for scopes with the same layouts. Depth is 0 if that isn't known, and otherwise
    // how many scopes it took
    struct {
        lk_layout_t *at[LK_PLACE_DEPTH];
        uint8_t depth;
        unsigned int version;
        bool is_outside; // In none of them, so it's in what every scope has
        int16_t index;
    } place;
    lk_layout_t *own; // Same for what an object has itself, at own_index, or -1 if it doesn't
    int own_index;

    // Only for the arguments of something like if, see find_relay in vm.c
    struct {
        lk_obj_t *slotv;
        lk_func_t *funcs[2]; // For False and True
        unsigned int version;
    } relay;

    // What the name of a message means to the interpreter, found out the first time that it runs
    enum lk_namekind {
        LK_NAMEKIND_UNKNOWN,
        LK_NAMEKIND_OTHER,
        LK_NAMEKIND_AT,
        LK_NAMEKIND_AND,    // &&
        LK_NAMEKIND_OR,     // ||
        LK_NAMEKIND_NIL_OR, // |||
        LK_NAMEKIND_ASSIGN, // =
        LK_NAMEKIND_DEFINE, // : and :=
        LK_NAMEKIND_ADD,    // +=
        LK_NAMEKIND_UPDATE  // -= and the others like that
    } name_kind;
    uint32_t name_hash; // Known once name_kind is

    // Whether what's in an argument list or a list can be worked out all at once, see do_at_once in vm.c
    enum lk_simplicity { LK_SIMPLICITY_UNKNOWN, LK_SIMPLICITY_SIMPLE, LK_SIMPLICITY_OTHER } simplicity;
    uint8_t misses;  // Goes up when it looked simple but wasn't
    bool has_blocks; // Somewhere inside, known once simplicity is

    int runs; // As the start of a statement
    struct lk_unit *unit, *unit_real;

    // Only for the first one of a block, see lk_instr_read_is_simple_block
    struct {
        enum lk_simplicity simplicity;
        uint8_t misses;
        bool has_definitions;
        bool is_pure; // Changes nothing, unless something that it calls does
    } block;
};

// ext map
void lk_instr_type_init(lk_vm_t *vm);
void lk_instr_lib_init(lk_vm_t *vm);

// new
lk_instr_t *lk_instr_new(lk_parser_t *parser);
lk_instr_t *lk_instr_new_more(lk_parser_t *parser);
lk_instr_t *lk_instr_new_func(lk_parser_t *parser, lk_instr_t *first);
lk_instr_t *lk_instr_new_arglist(lk_parser_t *parser, lk_instr_t *first);
lk_instr_t *lk_instr_new_str(lk_parser_t *parser, lk_str_t *s);
lk_instr_t *lk_instr_new_empty(lk_parser_t *parser);
lk_instr_t *lk_instr_new_number(lk_parser_t *parser, num_t num);
lk_instr_t *lk_instr_new_char(lk_parser_t *parser, uint32_t c);
lk_instr_t *lk_instr_new_message(lk_parser_t *parser, lk_str_t *name);
lk_instr_t *lk_instr_new_scope_message(lk_parser_t *parser, lk_str_t *name);

lk_instr_t *lk_instr_copy(lk_instr_t *first, lk_instr_t *end);

// info
enum lk_namekind lk_instr_read_name_kind(lk_instr_t *self);

static inline enum lk_namekind lk_instr_get_name_kind(lk_instr_t *self) {
    return self->name_kind != LK_NAMEKIND_UNKNOWN ? self->name_kind : lk_instr_read_name_kind(self);
}

static inline uint32_t lk_instr_get_name_hash(lk_instr_t *self) {
    lk_instr_get_name_kind(self);
    return self->name_hash;
}

// Whether the right side is only worked out if it's needed
static inline bool lk_instr_is_logic(lk_instr_t *self) {
    enum lk_namekind kind = lk_instr_get_name_kind(self);

    return kind >= LK_NAMEKIND_AND && kind <= LK_NAMEKIND_NIL_OR;
}

bool lk_instr_read_is_simple(lk_instr_t *self);
bool lk_instr_read_is_simple_block(lk_instr_t *first);
lk_instr_t *lk_instr_get_step_end(lk_instr_t *self);
bool lk_instr_is_call(lk_instr_t *self);
lk_instr_t *lk_instr_get_call_end(lk_instr_t *self);
lk_instr_t *lk_instr_get_only_arg(lk_instr_t *self);
void lk_instr_print(lk_instr_t *);
lk_str_t *lk_instr_message(lk_obj_t *self);
#endif
