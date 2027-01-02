#ifndef MADI_RECORD_H
#define MADI_RECORD_H
#include "types.h"

// type
struct madi_field {
    madi_str_t *name;
    madi_obj_t *check;   // What a value has to be, or NULL until it's looked up
    madi_instr_t *type;  // Where the type is named
    madi_instr_t *call;  // The code of one like List(Date), or NULL for a name
    madi_instr_t *first; // Code for the default, or NULL without one
    bool is_optional;
    bool is_inferred;   // The default says what it has to be, as in count := 0
    madi_obj_t *value;  // What that gave if it ran already, only until the type is made
    madi_obj_t *origin; // The type that declares it, if it comes from a parent
    madi_hold_t *hold;  // What lists and maps in it can hold, or NULL if none was put there yet
};

// Like always('ends after it starts') { end >= start }
struct madi_rule {
    madi_str_t *text;
    madi_func_t *func; // Finds the fields as variables
};

// Like formerly('name') { first_name }, for data from before the field got another name
struct madi_former {
    madi_str_t *key;
    madi_str_t *name; // The field that it is now
};

// A method that's about a type which isn't there yet, often the one that it's for
struct madi_late {
    madi_str_t *name;
    madi_str_t *comment;
    madi_instr_t *type; // What it gives, as in total : Integer = { .price * 2 }, or NULL. The code comes right after
    madi_instr_t *code; // A block, or a call that gives a function
    bool is_own;        // With a dot
    bool is_case;       // With +=
};

// Only on declared types, not on the records made from them
struct madi_shape {
    struct madi_field *fields;
    int field_count;
    struct madi_rule *rules; // What has to be true about the fields together
    int rule_count;
    struct madi_former *formers;
    int former_count;
    struct madi_late *late; // In the order of the code
    int late_count;
    int late_capacity;
    vec_t *parents;         // From type(Animal, Comparable) { ... }, or NULL
    madi_lfunc_t *block;    // What's between the braces of the declaration
    vec_t *pending;         // Code that uses names it doesn't have yet, checked when it closes
    struct madi_made *made; // How a function made it, or NULL
    bool is_closed;         // No more methods, set once something is made from it
};
struct madi_record {
    struct madi_common o;
    struct madi_shape *shape;

    // Has the fields that other types added to a record, or is NULL. All fields of a record have different names, so
    // this is one map with the ones that the record has itself. A lens has no data, and this is the record or map that
    // it shows
    madi_obj_t *more;

    // Whether it shows the data of another record or map as another type
    bool is_lens;
};

// Accepts fewer values than a type does, like Date?, one_of('a', 'b') or List(Date)
struct madi_limit {
    struct madi_common o;
    madi_obj_t *base;       // Accepts this and Nil, or NULL for a limit with values
    madi_list_t *values;    // Accepts only these
    madi_obj_t *holder;     // Accepts lists or maps, either t_list or t_map
    madi_obj_t *item;       // What everything in the holder has to be, or NULL to accept the holder's own values
    madi_obj_t *key;        // What the keys of a map have to be, or NULL for any
    madi_obj_t *low;        // The smallest number, or the fewest characters, or NULL
    madi_obj_t *high;       // The biggest number, or the most characters, or NULL
    madi_str_t *characters; // What text can be made of, as in 0-9, or NULL
    madi_charset_t *set;    // The same to look them up
    madi_str_t *phrase;     // What errors call it, or with a condition what they say about it, or NULL
    madi_func_t *condition; // Asked about what the holder accepts, or NULL
};

// Stands for the object in the methods of a type that went through a function first, such as logged { | .x * 2 }. Which
// object that is depends on the call, see madi_scope_find_self
struct madi_open {
    struct madi_common o;
    madi_obj_t *type;
    madi_obj_t *outer; // What SELF is around the type, or NULL
};

// ext map
void madi_record_type_init(madi_vm_t *vm);
void madi_record_lib_init(madi_vm_t *vm);

// new
madi_obj_t *madi_record_new_from_map(madi_obj_t *type, madi_map_t *values, madi_scope_t *local, madi_str_t *place);

// What the steps for something like Point { x = 1; y = 2 } know about the type, see OP_RECORD in exec.h
struct madi_maker {
    madi_obj_t *type;  // NULL if it can't be made this way
    madi_obj_t *other; // The type that it was tried for, which can be gone
    unsigned int version;
    madi_slots_t *slots; // The checks, and values that are the same for all
    int given;           // How many come first, from the code. The others have a default
    bool has_parts;      // If lists and maps have to remember what's in them
    struct madi_maker *next;
};
bool madi_maker_update(
    struct madi_maker *self, madi_obj_t *type, madi_lfunc_t *block, bool is_program, madi_obj_t *from);
void madi_maker_free(struct madi_maker *self);
void madi_maker_mark(struct madi_maker *self, void (*mark)(madi_obj_t *));
madi_obj_t *madi_maker_make(struct madi_maker *self);
void madi_maker_finish(struct madi_maker *self, madi_obj_t *record);
bool madi_record_is_code(madi_lfunc_t *block);
madi_scope_t *madi_record_start_value(madi_scope_t *local, madi_obj_t *record, madi_instr_t *first);
void madi_record_set(madi_obj_t *self, madi_obj_t *name, madi_obj_t *v);
madi_obj_t *madi_record_end_value(madi_scope_t *local, madi_instr_t *first, madi_obj_t *v);

// update
void madi_record_keep(madi_obj_t *self, madi_obj_t *check, madi_str_t *name, madi_obj_t *v);
void madi_record_set_link(madi_obj_t *self, struct madi_slot *slot, madi_obj_t *v);
void madi_record_add_raw(madi_obj_t *self, madi_obj_t *name, madi_obj_t *v);
void madi_record_close(madi_obj_t *type);
void madi_record_add_late(madi_obj_t *type, bool is_last);
bool madi_record_is_members(madi_obj_t *self, madi_lfunc_t *block);
bool madi_record_has_private(madi_obj_t *type);
noreturn void madi_record_raise_is_type(madi_obj_t *self);
void madi_record_extend(madi_obj_t *self, madi_lfunc_t *block, madi_scope_t *local);
void madi_record_check_method(madi_obj_t *self, madi_str_t *name);
void madi_record_check_side(madi_obj_t *self, madi_str_t *name);
bool madi_record_is_private(madi_scope_t *scope, madi_obj_t *self, madi_str_t *name);
void madi_record_check_private(madi_scope_t *scope, madi_obj_t *self, madi_str_t *name);
void madi_record_check_func(madi_lfunc_t *func);
bool madi_record_has_rules(madi_obj_t *self);
void madi_record_check_rules(madi_obj_t *self, struct madi_slot *changed, madi_obj_t *v, madi_str_t *place);
noreturn void madi_record_raise_no_field(madi_obj_t *self, madi_str_t *name);

// info
madi_obj_t *madi_record_get_link(madi_obj_t *self, struct madi_slot *slot);
madi_obj_t *madi_record_get_whole(madi_obj_t *self);
vec_t *madi_record_get_added(madi_obj_t *self);
madi_str_t *madi_record_get_former(madi_obj_t *type, madi_str_t *name, int at);
bool madi_record_has_field(madi_obj_t *type, madi_obj_t *name);
madi_obj_t *madi_record_get_check(madi_obj_t *type, madi_obj_t *name);
bool madi_check_fits(madi_obj_t *v, madi_obj_t *check); // Runs code in Madi if the type has a condition
bool madi_limit_is_simple(madi_obj_t *check);
bool madi_check_try(madi_lfunc_t *code, madi_scope_t *scope, vec_t *values, int calls);
bool madi_check_is_type(madi_obj_t *v);
bool madi_check_has_part(madi_obj_t *check);
bool madi_check_is_same(madi_obj_t *a, madi_obj_t *b);
bool madi_check_is_within(madi_obj_t *a, madi_obj_t *b);
bool madi_check_is_lasting(madi_obj_t *check);
int madi_check_distance(madi_obj_t *check);
madi_obj_t *madi_check_for_name(madi_scope_t *local, madi_str_t *name, madi_obj_t *check);
madi_obj_t *madi_check_run(madi_scope_t *scope, madi_instr_t *first);
madi_str_t *madi_check_describe(madi_obj_t *v);
madi_str_t *madi_check_describe_check(madi_obj_t *check);
madi_str_t *madi_check_explain_result(madi_vm_t *vm, madi_str_t *name, madi_obj_t *check, madi_obj_t *v);
madi_str_t *madi_check_explain(
    madi_vm_t *vm, madi_str_t *name, const char *of, madi_str_t *owner, madi_obj_t *check, madi_obj_t *v);
madi_str_t *madi_check_explain_key(madi_vm_t *vm, madi_str_t *name, madi_obj_t *check, madi_obj_t *key);
madi_str_t *madi_check_explain_hold(madi_hold_t *hold, madi_obj_t *v, bool is_key);
madi_obj_t *madi_check_make_items(madi_obj_t *holder, madi_scope_t *args);
#define MADI_OBJ_IS_RECORD(self) (((self)->o.view->kinds & MADI_VIEW_KIND_RECORD) != 0)
#define MADI_OBJ_IS_DECLARED(self) (MADI_OBJ_IS_RECORD(self) && MADI_RECORD(self)->shape != NULL)
#define MADI_OBJ_IS_INSTANCE(self) \
    (MADI_OBJ_IS_RECORD(self) && MADI_RECORD(self)->shape == NULL && MADI_OBJ(self) != MADI_VM_OF(self)->t_record)
#define MADI_OBJ_IS_LENS(self) (MADI_OBJ_IS_RECORD(self) && MADI_RECORD(self)->is_lens)
#define MADI_OBJ_IS_LIMIT(self) (((self)->o.view->kinds & MADI_VIEW_KIND_LIMIT) != 0)
#endif
