#ifndef MADI_VM_H
#define MADI_VM_H

// generic lib for handling common types of data
#include "made.h"
#include "overlap.h"
#include "types.h"
#include "watch.h"
#include <setjmp.h>

enum { MADI_VM_NAMES = 1024, MADI_VM_LETTERS = 128 };

// How many more objects a program can make after something took too long, see object_limit
enum { MADI_LIMIT_AFTER = 1000000 };

// actual def - add header to above #include's on madi_vm_t change
struct madi_unit;

struct madi_vm {
    struct madi_rsrc_chain {
        bool is_str;
        madi_str_t *rsrc;
        struct madi_rsrc_chain *prev;
    } *rsrc;
    struct madi_rescue {
        jmp_buf buf;
        struct madi_rescue *prev;
        madi_scope_t *scope; // What started this part of the evaluation
        struct madi_rsrc_chain *rsrc;
        struct madi_task *task;  // What was running before this
        int gc_holds;            // Those that an error leaves behind are over
        long call_limit;         // Same
        madi_scope_t *exec_args; // Same
    } *rescue;
    struct madi_task *task;      // What's running, or NULL if nothing had to wait yet
    struct madi_task *wait_on;   // Set by a function in C that has to wait
    madi_scope_t *go_on;         // Set by a function in C for code in Madi that takes over from it
    madi_list_t *type_calls;     // What types like List(Integer) gave for the function that's being made, or NULL
    struct madi_task *eval_wait; // For the next loop in C to wait for first
    vec_t tasks, ready;          // Everything that isn't done, and what can go on
    long switches;               // How often another one went on
    long call_limit;             // Which call is one too many, or 0. Code that never ends makes calls all the time
    bool has_calls;              // Any was started with ~
    bool has_loose_types;        // Any world has them, see madi_hold_is_off
    bool has_loose_marks;        // Same for what's shown and for x : Integer, see madi_obj_has_old_marks
    bool has_loose_methods;      // Same for what methods such as at and find did, see madi_vm_has_old_methods
    bool has_loose_functions;    // Same for what names give, see madi_obj_has_loose_functions
    bool has_loose_logic;        // Same for && and ||, see is_logic_loose
    bool has_loose_text;         // Same for text that changes in place, see madi_str_is_loose
    bool has_loose_chars;        // Same for text that has characters, see madi_str_at
    bool is_switching;           // Set by a function in C to let the next one go on
    char *stack_start;           // Of the C stack
    size_t stack_limit;          // How much of it can be used
    struct madi_exec *exec;      // Code that runs as compact steps, see exec.h. NULL if other code is running
    struct madi_exec_home *exec_home;
    uint64_t exec_limit;            // Same as the limit of the scope that runs, while exec isn't NULL
    unsigned int shadows;           // Which of the names in madi_vm_name_bit some scope has
    struct madi_watch watch;        // What the program did, if anyone wants to know
    struct madi_overlap overlap;    // What calls decided before they waited, if anyone wants to know
    struct madi_coverage *coverage; // What ran of each file, or NULL if nobody wants to know
    madi_instr_t *current_instr;
    madi_scope_t *current_scope;
    madi_scope_t *spare; // One that's done, with those inside of it, for the next call that needs a new one. Or NULL
    madi_obj_t *last_err;
    madi_scope_t *err_scope; // Where that was raised
    madi_obj_t *reported;    // The error that ends the program, while _rescue in the library prints it
    madi_gc_t *gc;
    madi_layout_t *no_layout; // The one without any names
    madi_layout_t *layouts;   // The others that are shared
    int layout_count;         // How many
    madi_scope_t *global;
    madi_scope_t *core; // Basics that are safe for any program, and where global continues
    bool is_types_frozen;
    uint64_t moment;         // Goes up whenever a function starts that can only change what it made. The library
                             // is from moment 0, and programs start at 1
    uint64_t noted_since;    // Changes to anything older are noted, or 0 if nobody wants to know. See snapshot.c
    uint8_t noted_depth;     // How many of those are going on, which can be inside of each other
    bool has_changed;        // Since then
    struct madi_note *notes; // What may have changed, but can also end up as it was, see madi_note_slot
    int note_count;
    bool has_asked;               // Same for something that's never the same for long, such as the time
    bool is_loading;              // The basics of the library are being read
    uint32_t last_id;             // Of the objects that were asked for one
    int64_t objects_made;         // Until the garbage collector last ran
    bool was_limit_reached;       // Since the last time that anyone asked
    size_t object_limit;          // How many more can be made until something took too long, or 0
    unsigned int parents_version; // Goes up whenever any object gets a new parent
    bool has_hooks;               // If anything ever had an _on_assign or _on_define
    struct madi_inbox *inbox;     // For messages from other threads, or NULL if there aren't any, see isolate.c
    bool is_stopping;             // The call that runs was cancelled from another thread, so nothing rescues it
    int depth;                    // How many calls are inside of each other in call_purely
    unsigned int lookup_version;  // Goes up whenever something changes that a remembered lookup went through

    madi_obj_t *letters[MADI_VM_LETTERS]; // Texts with one letter, or NULL if nothing needed that one yet

    // freq used primitive types
    madi_obj_t *t_nil, *t_bool, *t_true, *t_false;              // bool
    madi_obj_t *t_char;                                         // char, only for older recordings
    madi_obj_t *t_charset;                                      // charset
    madi_obj_t *t_code;                                         // code
    madi_obj_t *t_cptr;                                         // cptr
    madi_obj_t *t_dl;                                           // dl
    madi_obj_t *t_err;                                          // err
    madi_obj_t *t_file, *t_dir, *t_stdin, *t_stdout, *t_stderr; // file
    madi_obj_t *t_num, *t_int, *t_float;                        // num
    madi_obj_t *t_scope;                                        // scope
    madi_obj_t *t_func, *t_sig, *t_lfunc, *t_cfunc, *t_gfunc;   // func
    madi_obj_t *t_seq;                                          // seq
    madi_obj_t *t_instr;                                        // instr
    madi_obj_t *t_list;                                         // list
    madi_obj_t *t_map;                                          // map
    madi_obj_t *t_hold;                                         // hold
    madi_obj_t *t_mirror;                                       // mirror
    madi_obj_t *t_obj;                                          // obj
    madi_obj_t *t_madi;                                         // parsed code
    madi_obj_t *t_parser, *t_prec;                              // parser
    madi_obj_t *t_pipe;                                         // pipe
    madi_obj_t *t_process;                                      // command
    madi_obj_t *t_server;                                       // server
    madi_obj_t *t_record, *t_limit, *t_answer, *t_open;         // record
    madi_obj_t *t_socket;                                       // socket
    madi_obj_t *t_str;                                          // str
    madi_obj_t *t_view;                                         // view
    madi_obj_t *t_task;
    madi_obj_t *t_snapshot; // snapshot
    madi_obj_t *t_start;    // state
    madi_obj_t *t_vm;       // vm
    madi_obj_t *t_parcel;   // parcel
    madi_obj_t *t_isolate;  // isolate

    // freq used strs
    madi_str_t *str_class;
    madi_str_t *str_forward;
    madi_str_t *str_late;
    madi_str_t *str_load_library;
    madi_str_t *library; // The folder of init.madi, or NULL before it's found
    madi_str_t *str_rescue;
    madi_str_t *str_on_assign;
    madi_str_t *str_on_define;
    madi_str_t *str_at;
    madi_str_t *str_is_nil;
    madi_str_t *str_to_boolean; // What && asks in old recordings, which called it toBoolean
    madi_str_t *str_file_separator;
    madi_str_t *str_type;
    madi_str_t *str_equal;
    madi_str_t *str_key_fields; // See has_key_fields

    // Names that were used lately, by their hash. The same name in many places shares its characters, and comparing
    // those is quick
    vec_t names[MADI_VM_NAMES];

    // Types that functions made, by where and from what, see made.c
    madi_obj_t *made[MADI_MADE_BUCKETS];

    // statistics
    struct {
        long total_instrs;
        long total_scopes;
        long recycled_scopes;
    } stat;
};

// ext map
void madi_vm_type_init(madi_vm_t *vm);
void madi_vm_lib_init(madi_vm_t *vm);

// new
madi_vm_t *madi_vm_new(void);
void madi_vm_free(madi_vm_t *self);

// update
void madi_vm_freeze_types(madi_vm_t *self);
void madi_vm_mark_library(madi_vm_t *self);

// eval

// Code as compact steps, see exec.h
void madi_unit_free(struct madi_unit *u);
void madi_unit_mark(struct madi_unit *u, void (*mark)(madi_obj_t *));
bool madi_unit_has_makers(struct madi_unit *u);
unsigned int madi_vm_name_bit(madi_obj_t *name);
void madi_vm_leave_exec(madi_vm_t *vm);

// Whether a function in C does what it did before at(1, 3), find, remove! and others changed, which is only for the
// code of older recordings. The library always gets what they do now
bool madi_vm_has_old_methods(madi_vm_t *vm);

// The same if that code called the library, and the library got here
bool madi_vm_has_old_caller(madi_vm_t *vm);

// The world of the code that runs, or that called the basics of the library if those do
madi_scope_t *madi_vm_find_world(madi_vm_t *vm);
void madi_vm_mark_exec(madi_vm_t *vm, void (*mark)(madi_obj_t *));
madi_scope_t *madi_vm_eval_file(madi_vm_t *self, const char *file);
madi_scope_t *madi_vm_eval_part(madi_vm_t *self, const char *file, madi_scope_t *words, madi_scope_t *module);
madi_scope_t *madi_vm_eval_code(madi_vm_t *self, madi_lfunc_t *code, madi_scope_t *words, madi_scope_t *module);
void madi_vm_eval_basics(madi_vm_t *self, const char *file);
madi_str_t *madi_vm_load_basics(madi_vm_t *self, madi_list_t *paths);
madi_scope_t *madi_vm_eval_str(madi_vm_t *self, const char *code);
// Raises when what's inside of something else goes so deep that the C stack would run out
void madi_vm_check_stack(madi_vm_t *self);
bool madi_vm_load_late(madi_vm_t *vm, madi_scope_t *self, madi_str_t *name);
bool madi_vm_is_library(madi_vm_t *self, const madi_str_t *path);
bool madi_vm_load_library(madi_vm_t *vm, madi_scope_t *self, madi_str_t *name);
bool madi_vm_call_set(madi_vm_t *self, madi_obj_t *recv, madi_list_t *key, madi_obj_t *v);
void madi_vm_do_eval_func(madi_vm_t *vm);
noreturn void madi_vm_raise_cstr(madi_vm_t *self, const char *message, ...);
noreturn void
madi_vm_raise_unknown(madi_vm_t *vm, madi_scope_t *scope, madi_str_t *name); // For a name that isn't there
noreturn void madi_vm_raise_errno(madi_vm_t *self);
noreturn void madi_vm_raise_from(madi_vm_t *self, madi_obj_t *err, madi_scope_t *scope);
noreturn void madi_vm_raise_err(madi_vm_t *self, madi_obj_t *err);
noreturn void madi_vm_exit(madi_vm_t *self);
noreturn void madi_vm_abort(madi_vm_t *self, madi_obj_t *err);
#endif
