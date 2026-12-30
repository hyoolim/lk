#ifndef LK_VM_H
#define LK_VM_H

// generic lib for handling common types of data
#include "made.h"
#include "types.h"
#include <setjmp.h>

enum { LK_VM_NAMES = 1024 };

// actual def - add header to above #include's on lk_vm_t change
struct lk_unit;

struct lk_vm {
    struct lk_rsrcchain {
        bool isstr;
        lk_str_t *rsrc;
        struct lk_rsrcchain *prev;
    } *rsrc;
    struct lk_rescue {
        jmp_buf buf;
        struct lk_rescue *prev;
        lk_scope_t *scope; // What started this part of the evaluation
        struct lk_rsrcchain *rsrc;
        struct lk_task *task;  // What was running before this
        int gc_holds;          // Those that an error leaves behind are over
        long call_limit;       // Same
        lk_scope_t *exec_args; // Same
    } *rescue;
    struct lk_task *task;      // What's running, or NULL if nothing had to wait yet
    struct lk_task *wait_on;   // Set by a function in C that has to wait
    lk_scope_t *go_on;         // Set by a function in C for code in Madi that takes over from it
    lk_list_t *type_calls;     // What types like list_of(Integer) gave for the function that's being made, or NULL
    struct lk_task *eval_wait; // For the next loop in C to wait for first
    vec_t tasks, ready;        // Everything that isn't done, and what can go on
    long switches;             // How often another one went on
    long call_limit;           // Which call is one too many, or 0. Code that never ends makes calls all the time
    bool has_calls;            // Any was started with ~
    bool has_loose_types;      // Any world has them, see lk_hold_is_off
    bool is_switching;         // Set by a function in C to let the next one go on
    char *stack_start;         // Of the C stack
    size_t stack_limit;        // How much of it can be used
    struct lk_exec *exec;      // Code that runs as compact steps, see exec.h. NULL if other code is running
    struct lk_exec_home *exec_home;
    uint64_t exec_limit;  // Same as the limit of the scope that runs, while exec isn't NULL
    unsigned int shadows; // Which of the names in lk_vm_name_bit some scope has
    lk_instr_t *currinstr;
    lk_scope_t *currscope;
    lk_scope_t *spare; // One that's done, with those inside of it, for the next call that needs a new one. Or NULL
    lk_obj_t *lasterr;
    lk_scope_t *errscope; // Where that was raised
    lk_obj_t *reported;   // The error that ends the program, while _rescue in the library prints it
    lk_gc_t *gc;
    lk_layout_t *no_layout; // The one without any names
    lk_layout_t *layouts;   // The others that are shared
    int layout_count;       // How many
    lk_scope_t *global;
    lk_scope_t *core; // Basics that are safe for any program, and where global continues
    bool is_types_frozen;
    uint64_t moment;              // Goes up whenever a function starts that can only change what it made. The library
                                  // is from moment 0, and programs start at 1
    bool is_loading;              // The basics of the library are being read
    uint32_t last_id;             // Of the objects that were asked for one
    int64_t objects_made;         // Until the garbage collector last ran
    bool was_limit_reached;       // Since the last time that anyone asked
    size_t object_limit;          // How many more can be made until something took too long, or 0
    unsigned int parents_version; // Goes up whenever any object gets a new parent
    bool has_hooks;               // If anything ever had an _on_assign or _on_define
    int depth;                    // How many calls are inside of each other in call_purely
    unsigned int lookup_version;  // Goes up whenever something changes that a remembered lookup went through

    // freq used primitive types
    lk_obj_t *t_nil, *t_bool, *t_true, *t_false;              // bool
    lk_obj_t *t_char;                                         // char
    lk_obj_t *t_charset;                                      // charset
    lk_obj_t *t_code;                                         // code
    lk_obj_t *t_cptr;                                         // cptr
    lk_obj_t *t_dl;                                           // dl
    lk_obj_t *t_err;                                          // err
    lk_obj_t *t_file, *t_dir, *t_stdin, *t_stdout, *t_stderr; // file
    lk_obj_t *t_vec;                                          // vec
    lk_obj_t *t_num, *t_int, *t_float;                        // num
    lk_obj_t *t_scope;                                        // scope
    lk_obj_t *t_func, *t_sig, *t_lfunc, *t_cfunc, *t_gfunc;   // func
    lk_obj_t *t_seq;                                          // seq
    lk_obj_t *t_instr;                                        // instr
    lk_obj_t *t_list;                                         // list
    lk_obj_t *t_map;                                          // map
    lk_obj_t *t_hold;                                         // hold
    lk_obj_t *t_mirror;                                       // mirror
    lk_obj_t *t_obj;                                          // obj
    lk_obj_t *t_link;                                         // parsed code
    lk_obj_t *t_parser, *t_prec;                              // parser
    lk_obj_t *t_pipe;                                         // pipe
    lk_obj_t *t_record, *t_limit, *t_answer;                  // record
    lk_obj_t *t_socket;                                       // socket
    lk_obj_t *t_str;                                          // str
    lk_obj_t *t_view;                                         // view
    lk_obj_t *t_task;
    lk_obj_t *t_vm; // vm

    // freq used strs
    lk_str_t *str_type;
    lk_str_t *str_forward;
    lk_str_t *str_rescue;
    lk_str_t *str_onassign;
    lk_str_t *str_ondefine;
    lk_str_t *str_at;
    lk_str_t *str_nilP;
    lk_str_t *str_to_boolean;
    lk_str_t *str_filesep;
    lk_str_t *str_lktype;

    // Names that were used lately, by their hash. The same name in many places shares its characters, and comparing
    // those is quick
    vec_t names[LK_VM_NAMES];

    // Types that functions made, by where and from what, see made.c
    lk_obj_t *made[LK_MADE_BUCKETS];

    // statistics
    struct {
        long totalinstrs;
        long totalscopes;
        long recycledscopes;
    } stat;
};

// ext map
void lk_vm_type_init(lk_vm_t *vm);
void lk_vm_lib_init(lk_vm_t *vm);

// new
lk_vm_t *lk_vm_new(void);
void lk_vm_free(lk_vm_t *self);

// update
void lk_vm_freeze_types(lk_vm_t *self);
void lk_vm_mark_library(lk_vm_t *self);

// eval

// Code as compact steps, see exec.h
void lk_unit_free(struct lk_unit *u);
void lk_unit_mark(struct lk_unit *u, void (*mark)(lk_obj_t *));
unsigned int lk_vm_name_bit(lk_obj_t *name);
void lk_vm_leave_exec(lk_vm_t *vm);
void lk_vm_mark_exec(lk_vm_t *vm, void (*mark)(lk_obj_t *));
lk_scope_t *lk_vm_eval_file(lk_vm_t *self, const char *file, const char *base);
lk_scope_t *lk_vm_eval_file_in(lk_vm_t *self, const char *file, lk_scope_t *world);
void lk_vm_eval_basics(lk_vm_t *self, const char *file);
lk_scope_t *lk_vm_eval_str(lk_vm_t *self, const char *code);
// Raises when what's inside of something else goes so deep that the C stack would run out
void lk_vm_check_stack(lk_vm_t *self);
bool lk_vm_call_set(lk_vm_t *self, lk_obj_t *recv, lk_list_t *key, lk_obj_t *v);
void lk_vm_do_eval_func(lk_vm_t *vm);
noreturn void lk_vm_raise_cstr(lk_vm_t *self, const char *message, ...);
noreturn void lk_vm_raise_errno(lk_vm_t *self);
noreturn void lk_vm_raise_from(lk_vm_t *self, lk_obj_t *err, lk_scope_t *scope);
noreturn void lk_vm_raise_err(lk_vm_t *self, lk_obj_t *err);
noreturn void lk_vm_exit(lk_vm_t *self);
noreturn void lk_vm_abort(lk_vm_t *self, lk_obj_t *err);
#endif
