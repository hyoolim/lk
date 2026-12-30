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

    // What the name of a message means to the interpreter, found out the first time that it runs
    enum lk_namekind {
        LK_NAMEKIND_UNKNOWN,
        LK_NAMEKIND_OTHER,
        LK_NAMEKIND_AT,
        LK_NAMEKIND_ASSIGN, // =
        LK_NAMEKIND_DEFINE, // : and :=
        LK_NAMEKIND_ADD,    // +=
        LK_NAMEKIND_UPDATE  // -= and the others like that
    } name_kind;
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

// info
enum lk_namekind lk_instr_read_name_kind(lk_instr_t *self);

static inline enum lk_namekind lk_instr_get_name_kind(lk_instr_t *self) {
    return self->name_kind != LK_NAMEKIND_UNKNOWN ? self->name_kind : lk_instr_read_name_kind(self);
}

void lk_instr_print(lk_instr_t *);
lk_str_t *lk_instr_message(lk_obj_t *self);
#endif
