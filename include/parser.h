#ifndef LK_PARSER_H
#define LK_PARSER_H
#include "types.h"

// type
struct lk_parser {
    struct lk_common o;
    const lk_str_t *text;
    const char *err;
    ht_t *binaryops;
    ht_t *precs;
    vec_t *tokentypes;
    vec_t *tokenvalues;
    vec_t *words;
    vec_t *ops;
    vec_t *comments;
    int textpos;
    int line;
    int column;
    int opsize;
    bool isterminated;
    bool is_lenient; // Leaves a } without a { to whoever asked for the code
    bool has_plain_braces; // Only while it reads code from before { had a meaning in double quotes
};
struct lk_prec {
    struct lk_common o;
    int level;
    enum lk_precassoc_t { LK_PREC_ASSOC_LEFT = 1, LK_PREC_ASSOC_RIGHT, LK_PREC_ASSOC_NON } assoc;
};

// ext map
void lk_parser_type_init(lk_vm_t *vm);
void lk_parser_lib_init(lk_vm_t *vm);

// new
lk_parser_t *lk_parser_new(lk_vm_t *vm);

// eval
lk_instr_t *lk_parser_parse(lk_parser_t *self, const lk_str_t *text);
lk_instr_t *lk_parser_parse_all(lk_parser_t *self, const lk_str_t *text);
lk_instr_t *lk_parser_getmore(lk_parser_t *self);
lk_str_t *lk_parser_get_rest(lk_parser_t *self);
lk_str_t *lk_parser_escape_braces(lk_parser_t *self, const lk_str_t *text);
lk_str_t *lk_parser_renew_signs(lk_parser_t *self, lk_str_t *text);
#endif
