#ifndef LK_RECORD_H
#define LK_RECORD_H
#include "types.h"

// type
struct lk_field {
    lk_str_t *name;
    lk_obj_t *check;   // What a value has to be, or NULL until it's looked up
    lk_instr_t *type;  // Where the type is named
    lk_instr_t *call;  // The code of one like list_of(Date), or NULL for a name
    lk_instr_t *first; // Code for the default, or NULL without one
    bool is_optional;
    lk_hold_t *hold; // What lists and maps in it can hold, or NULL if none was put there yet
};

// Like always('ends after it starts') { end >= start }
struct lk_rule {
    lk_str_t *text;
    lk_func_t *func; // Finds the fields as variables
};

// Only on declared types, not on the records made from them
struct lk_shape {
    struct lk_field *fields;
    int field_count;
    struct lk_rule *rules; // What has to be true about the fields together
    int rule_count;
    lk_lfunc_t *block;    // What's between the braces of the declaration
    vec_t *pending;       // Code that uses names it doesn't have yet, checked when it closes
    struct lk_made *made; // How a function made it, or NULL
    bool is_closed;       // No more methods, set once something is made from it
};
struct lk_record {
    struct lk_common o;
    struct lk_shape *shape;
};

// Accepts fewer values than a type does, like Date?, one_of('a', 'b') or list_of(Date)
struct lk_limit {
    struct lk_common o;
    lk_obj_t *base;       // Accepts this and Nil, or NULL for a limit with values
    lk_list_t *values;    // Accepts only these
    lk_obj_t *holder;     // Accepts lists or maps, either t_list or t_map
    lk_obj_t *item;       // What everything in the holder has to be, or NULL to accept the holder's own values
    lk_obj_t *low;        // The smallest number, or NULL
    lk_obj_t *high;       // The biggest number, or NULL
    lk_str_t *phrase;     // What errors call it, or with a condition what they say about it, or NULL
    lk_func_t *condition; // Asked about what the holder accepts, or NULL
};

// ext map
void lk_record_type_init(lk_vm_t *vm);
void lk_record_lib_init(lk_vm_t *vm);

// new
lk_obj_t *lk_record_new_from_map(lk_obj_t *type, lk_map_t *values, lk_scope_t *local, lk_str_t *place);

// What the steps for something like Point { x = 1; y = 2 } know about the type, see OP_RECORD in exec.h
struct lk_maker {
    lk_obj_t *type;  // NULL if it can't be made this way
    lk_obj_t *other; // The type that it was tried for, which can be gone
    unsigned int version;
    lk_slots_t *slots; // The checks, and values that are the same for all
    int given;         // How many come first, from the code. The others have a default
    bool has_parts;    // If lists and maps have to remember what's in them
};
bool lk_maker_update(struct lk_maker *self, lk_obj_t *type, lk_lfunc_t *block);
void lk_maker_free(struct lk_maker *self);
void lk_maker_mark(struct lk_maker *self, void (*mark)(lk_obj_t *));
lk_obj_t *lk_maker_make(struct lk_maker *self);
void lk_maker_finish(struct lk_maker *self, lk_obj_t *record);
bool lk_record_is_code(lk_lfunc_t *block);
lk_scope_t *lk_record_start_value(lk_scope_t *local, lk_obj_t *record, lk_instr_t *first);
void lk_record_set(lk_obj_t *self, lk_obj_t *name, lk_obj_t *v);
lk_obj_t *lk_record_end_value(lk_scope_t *local, lk_instr_t *first, lk_obj_t *v);

// update
void lk_record_keep(lk_obj_t *self, lk_obj_t *check, lk_str_t *name, lk_obj_t *v);
void lk_record_close(lk_obj_t *type);
void lk_record_check_func(lk_lfunc_t *func);
bool lk_record_has_rules(lk_obj_t *self);
void lk_record_check_rules(lk_obj_t *self, struct lk_slot *changed, lk_obj_t *v, lk_str_t *place);
noreturn void lk_record_raise_no_field(lk_obj_t *self, lk_str_t *name);

// info
bool lk_check_fits(lk_obj_t *v, lk_obj_t *check); // Runs code in Madi if the type has a condition
bool lk_limit_is_simple(lk_obj_t *check);
bool lk_check_try(lk_lfunc_t *code, lk_scope_t *scope, vec_t *values, int calls);
bool lk_check_is_type(lk_obj_t *v);
bool lk_check_has_part(lk_obj_t *check);
bool lk_check_is_same(lk_obj_t *a, lk_obj_t *b);
bool lk_check_is_within(lk_obj_t *a, lk_obj_t *b);
bool lk_check_is_lasting(lk_obj_t *check);
int lk_check_distance(lk_obj_t *check);
lk_obj_t *lk_check_for_name(lk_scope_t *local, lk_str_t *name, lk_obj_t *check);
lk_obj_t *lk_check_run(lk_scope_t *scope, lk_instr_t *first);
lk_str_t *lk_check_describe(lk_obj_t *v);
lk_str_t *lk_check_describe_check(lk_obj_t *check);
lk_str_t *lk_check_explain_result(lk_vm_t *vm, lk_str_t *name, lk_obj_t *check, lk_obj_t *v);
lk_str_t *lk_check_explain(lk_vm_t *vm, lk_str_t *name, const char *of, lk_str_t *owner, lk_obj_t *check, lk_obj_t *v);
lk_str_t *lk_check_explain_hold(lk_hold_t *hold, lk_obj_t *v);
#define LK_OBJ_ISRECORD(self) (((self)->o.view->kinds & LK_VIEWKIND_RECORD) != 0)
#define LK_OBJ_ISDECLARED(self) (LK_OBJ_ISRECORD(self) && LK_RECORD(self)->shape != NULL)
#define LK_OBJ_ISINSTANCE(self) \
    (LK_OBJ_ISRECORD(self) && LK_RECORD(self)->shape == NULL && LK_OBJ(self) != LK_VM(self)->t_record)
#define LK_OBJ_ISLIMIT(self) (((self)->o.view->kinds & LK_VIEWKIND_LIMIT) != 0)
#endif
