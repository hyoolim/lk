#include "vm.h"
#include "bool.h"
#include "char.h"
#include "charset.h"
#include "code.h"
#include "csv.h"
#include "dir.h"
#include "env.h"
#include "err.h"
#include "file.h"
#include "func.h"
#include "gc.h"
#include "instr.h"
#include "json.h"
#include "lib.h"
#include "list.h"
#include "map.h"
#include "mirror.h"
#include "num.h"
#include "obj.h"
#include "pack.h"
#include "parser.h"
#include "password.h"
#include "rand.h"
#include "record.h"
#include "scope.h"
#include "seq.h"
#include "server.h"
#include "socket.h"
#include "str.h"
#include "task.h"
#include "toml.h"
#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <sys/resource.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

// ext map - types
void madi_vm_type_init(madi_vm_t *vm) {
    vm->t_vm = madi_obj_alloc_type(vm->t_obj, sizeof(madi_obj_t));
}

// ext map - funcs
static void exit_vm(madi_obj_t *self, madi_scope_t *local) {
    (void)local;
    madi_isolate_refuse(MADI_VM, "end the program");
    madi_vm_exit(MADI_VM);
    MADI_DONE;
}

static void exit_vm_num(madi_obj_t *self, madi_scope_t *local) {
    int status = MADI_NUM_TO_INDEX(MADI_ARG(0));

    madi_isolate_refuse(MADI_VM, "end the program");
    madi_vm_free(MADI_VM);
    exit(status);
}

static void fork_vm(madi_obj_t *self, madi_scope_t *local) {
    madi_isolate_refuse(MADI_VM, "use fork");

    // What's waiting to be written would be written by both otherwise
    fflush(NULL);
    pid_t child = fork();

    if (child == -1)
        madi_vm_raise_errno(MADI_VM);

    MADI_RETURN(madi_num_new_from_int(MADI_VM, (int)child));
}

// How many can work at the same time
static void processors_vm(madi_obj_t *self, madi_scope_t *local) {
    long count = 1;

#ifdef _SC_NPROCESSORS_ONLN
    count = sysconf(_SC_NPROCESSORS_ONLN);
#endif

    MADI_RETURN(madi_num_new_from_int(MADI_VM, count > 0 ? (int)count : 1));
}

static void sleep_vm_num(madi_obj_t *self, madi_scope_t *local) {
    double seconds = MADI_NUM_TO_DOUBLE(MADI_ARG(0));

    // Also true for something that isn't a number
    if (!(seconds >= 0))
        madi_vm_raise_cstr(MADI_VM, "Cannot sleep for less than nothing");

    // That's 68 years, and fits everywhere
    if (seconds > INT32_MAX)
        seconds = INT32_MAX;

    MADI_VM->wait_on = madi_task_new_timer(MADI_VM, seconds);
}

static void seconds_since_epoch_vm(madi_obj_t *self, madi_scope_t *local) {
    struct timeval now;

    gettimeofday(&now, NULL);
    MADI_RETURN(madi_num_new_from_double(MADI_VM, (double)now.tv_sec + now.tv_usec / 1000000.0));
}

static void seconds_west_of_utc_vm(madi_obj_t *self, madi_scope_t *local) {
    time_t raw;
    struct tm gm, l;
    long offset;

    raw = time(NULL);
    gmtime_r(&raw, &gm);
    localtime_r(&raw, &l);
    offset = l.tm_sec - gm.tm_sec;
    offset += (long)(l.tm_min - gm.tm_min) * 60;
    offset += (long)(l.tm_hour - gm.tm_hour) * 3600;

    // Local time can be a day behind or ahead
    offset += (long)(l.tm_year != gm.tm_year ? l.tm_year - gm.tm_year : l.tm_yday - gm.tm_yday) * 86400;

    MADI_RETURN(madi_num_new_from_int(MADI_VM, offset));
}

static void system_vm(madi_obj_t *self, madi_scope_t *local) {
    if (local->argc == 0)
        madi_vm_raise_cstr(MADI_VM, "Cannot run a command without a name");

    for (int i = 0; i < local->argc; i++) {
        if (!MADI_OBJ_IS_TYPE(MADI_ARG(i), MADI_VM->t_str))
            madi_vm_raise_cstr(MADI_VM, "A command and its arguments have to be text");
    }

    pid_t child = fork();

    if (child == -1)
        madi_vm_raise_errno(MADI_VM);

    if (child > 0) {
        int status;

        while (waitpid(child, &status, 0) == -1) {
            if (errno != EINTR)
                madi_vm_raise_errno(MADI_VM);
        }

        // The same number as in a shell when something killed the command
        MADI_RETURN(madi_num_new_from_int(MADI_VM, WIFSIGNALED(status) ? 128 + WTERMSIG(status) : WEXITSTATUS(status)));

    } else {
        int c = local->argc;
        char **args = (char **)mem_alloc(sizeof(char *) * (c + 1));

        for (int i = 0; i < c; i++) {
            args[i] = (char *)vec_str_to_cstr(MADI_SEQ_DATA(MADI_ARG(i)));
        }

        execvp(args[0], args);

        // Raising would go on with the program in here too, next to the one that's waiting
        fprintf(stderr, "Cannot run %s: %s\n", args[0], strerror(errno));
        _exit(127);
    }
}

static void system2_vm_str(madi_obj_t *self, madi_scope_t *local) {
    FILE *out = popen(vec_str_to_cstr(MADI_SEQ_DATA(MADI_ARG(0))), "r");

    if (out != NULL) {
        char ret[4096];
        char *line = fgets(ret, 4096, out);
        pclose(out);

        if (line != NULL)
            MADI_RETURN(madi_str_new_from_cstr(MADI_VM, line));
    }

    MADI_RETURN(MADI_NIL);
}

// Numbers objects from here on, and returns where it was. A program that runs inside of another one starts
// from 0 like it did on its own, and the other one goes on as if nothing happened
static void number_from_vm_num(madi_obj_t *self, madi_scope_t *local) {
    uint32_t last = MADI_VM->last_id;

    MADI_VM->last_id = (uint32_t)MADI_NUM_TO_INDEX(MADI_ARG(0));
    MADI_RETURN(madi_num_new_from_int(MADI_VM, last));
}

static void reset_turns(madi_vm_t *vm);

// Raises an error once a program has made about that many more objects, for one that may never end. 0 is no limit.
// Returns whether that happened since the last time, which the program could have rescued
static void object_limit_vm_num(madi_obj_t *self, madi_scope_t *local) {
    bool was_reached = MADI_VM->was_limit_reached;

    MADI_VM->was_limit_reached = false;
    MADI_VM->object_limit = MADI_NUM_TO_INDEX(MADI_ARG(0));
    reset_turns(MADI_VM);

    MADI_RETURN(was_reached ? MADI_TRUE : MADI_FALSE);
}

// How many there were since the start, which says how much was done. It only changes every few thousand
static void objects_made_vm(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(madi_num_new_from_int(MADI_VM, MADI_VM->objects_made));
}

// What object@name is, for a name that's only known while the program runs
static void method_of_vm_obj_str(madi_obj_t *self, madi_scope_t *local) {
    madi_obj_t *owner = MADI_ARG(0);
    struct madi_slot *slot = madi_obj_find_slot(owner, MADI_ARG(1), false, NULL);
    madi_obj_t *v = slot != NULL ? madi_obj_get_value_from_slot(owner, slot) : MADI_NIL;

    (void)self;
    MADI_RETURN(MADI_OBJ_IS_FUNC(v) ? MADI_OBJ(madi_func_bind(MADI_FUNC(v), owner)) : v);
}

// Tells objects apart without giving them a number, which the program would see
static void address_of_vm_obj(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(madi_num_new_from_double(MADI_VM, (double)(uintptr_t)MADI_ARG(0)));
}

// For the && of every object and the ones like it. An object can still have its own, which gets both sides
static void stop_early_vm_str(madi_obj_t *self, madi_scope_t *local) {
    struct madi_slot *slot = madi_obj_get_slot(MADI_VM->t_obj, MADI_ARG(0));
    madi_obj_t *func = slot != NULL ? madi_obj_get_value_from_slot(MADI_VM->t_obj, slot) : NULL;

    if (func == NULL || !MADI_OBJ_IS_LFUNC(func) || madi_obj_is_frozen(func))
        madi_vm_raise_cstr(MADI_VM, "Only a sign in the library can stop early");

    MADI_SET_OPTION(MADI_FUNC(func)->cf.opts, MADI_FUNC_STOPS_EARLY);
    MADI_RETURN(self);
}

static void wait_vm(madi_obj_t *self, madi_scope_t *local) {
    int status;
    pid_t child = wait(&status);

    MADI_RETURN(madi_num_new_from_int(MADI_VM, (int)child));
}

void madi_vm_lib_init(madi_vm_t *vm) {
    madi_obj_t *tvm = vm->t_vm, *num = vm->t_num, *str = vm->t_str;

    madi_global_set("VirtualMachine", tvm);
    madi_obj_set_cfunc_madi(tvm, "address of", address_of_vm_obj, vm->t_obj, NULL);
    madi_obj_set_cfunc_madi(tvm, "exit", exit_vm, NULL);
    madi_obj_set_cfunc_madi(tvm, "exit", exit_vm_num, num, NULL);
    madi_obj_set_cfunc_madi(tvm, "fork", fork_vm, NULL);
    madi_obj_set_cfunc_madi(tvm, "method of", method_of_vm_obj_str, vm->t_obj, vm->t_str, NULL);
    madi_obj_set_cfunc_madi(tvm, "number from", number_from_vm_num, num, NULL);
    madi_obj_set_cfunc_madi(tvm, "object limit", object_limit_vm_num, num, NULL);
    madi_obj_set_cfunc_madi(tvm, "objects made", objects_made_vm, NULL);
    madi_obj_set_cfunc_madi(tvm, "processors", processors_vm, NULL);
    madi_func_set_leaf(tvm, "object limit");
    madi_func_set_leaf(tvm, "objects made");
    madi_obj_set_cfunc_madi(tvm, "sleep", sleep_vm_num, num, NULL);
    madi_obj_set_cfunc_madi(tvm, "seconds since epoch", seconds_since_epoch_vm, NULL);
    madi_obj_set_cfunc_madi(tvm, "seconds west of utc", seconds_west_of_utc_vm, NULL);
    madi_obj_set_cfunc_madi(tvm, "stop early", stop_early_vm_str, str, NULL);
    madi_obj_set_cfunc_madi(tvm, "system", system_vm, (madi_obj_t *)-1);
    madi_obj_set_cfunc_madi(tvm, "system2", system2_vm_str, str, NULL);
    madi_obj_set_cfunc_madi(tvm, "wait", wait_vm, NULL);
}

// new
// Leaves some for what runs without a check, and for handling the error
static size_t get_stack_limit(void) {
#ifdef __EMSCRIPTEN__
    // See STACK_SIZE in playground/build.sh
    return 3 * 1024 * 1024;
#else
    enum { MAX_STACK = 8 * 1024 * 1024 };
    struct rlimit limit;
    size_t size = MAX_STACK;

    if (getrlimit(RLIMIT_STACK, &limit) == 0 && limit.rlim_cur < size)
        size = (size_t)limit.rlim_cur;

    return size / 4 * 3;
#endif
}

static void make_home(madi_vm_t *vm);
static void free_home(struct madi_exec_home *home);

madi_vm_t *madi_vm_new(void) {
    madi_vm_t *self = mem_alloc(sizeof(madi_vm_t));

    self->stack_start = __builtin_frame_address(0);
    self->lookup_version = 1;
    madi_layout_init_all(self);
    self->stack_limit = get_stack_limit();

    // must be loaded before other primitive types
    madi_obj_type_init(self);
    madi_gc_type_init(self);
    madi_view_type_init(self);
    madi_vm_type_init(self);
    madi_record_type_init(self);
    madi_seq_type_init(self);
    madi_map_type_init(self);
    madi_str_type_init(self);

    // init all other primitive types
    madi_bool_type_init(self);
    madi_char_type_init(self);
    madi_charset_type_init(self);
    madi_code_type_init(self);
    madi_err_type_init(self);
    madi_cptr_type_init(self);
    madi_file_type_init(self);
    madi_dir_type_init(self);
    madi_num_type_init(self);
    madi_scope_type_init(self);
    madi_task_type_init(self);
    madi_snapshot_type_init(self);
    madi_state_type_init(self);
    madi_mirror_type_init(self);
    madi_func_type_init(self);
    madi_instr_type_init(self);
    madi_list_type_init(self);
    madi_hold_type_init(self);
    madi_parser_type_init(self);
    madi_pipe_type_init(self);
    madi_dl_type_init(self);
    madi_parcel_type_init(self);
    madi_isolate_type_init(self);

    // init rest of the fields in vm
    self->global = MADI_SCOPE(madi_obj_alloc(self->t_scope));
    self->current_scope = self->global;
    self->core = MADI_SCOPE(madi_obj_alloc(self->t_scope));
    self->core->scope = self->core;
    self->core->receiver = MADI_OBJ(self->core);
    self->global->parent = MADI_SCOPE(madi_obj_add_ref(MADI_OBJ(self->global), MADI_OBJ(self->core)));
    madi_global_set(".str.class",
                    MADI_OBJ(self->str_class = madi_str_share_name(madi_str_new_from_cstr(self, "_CLASS"))));
    madi_global_set(".str.forward",
                    MADI_OBJ(self->str_forward = madi_str_share_name(madi_str_new_from_cstr(self, "_forward"))));
    madi_global_set(".str.late", MADI_OBJ(self->str_late = madi_str_share_name(madi_str_new_from_cstr(self, "_late"))));
    madi_global_set(
        ".str.load_library",
        MADI_OBJ(self->str_load_library = madi_str_share_name(madi_str_new_from_cstr(self, "_load_library"))));
    madi_global_set(".str.rescue",
                    MADI_OBJ(self->str_rescue = madi_str_share_name(madi_str_new_from_cstr(self, "_rescue"))));
    madi_global_set(".str.on assign",
                    MADI_OBJ(self->str_on_assign = madi_str_share_name(madi_str_new_from_cstr(self, "_on_assign"))));
    madi_global_set(".str.on define",
                    MADI_OBJ(self->str_on_define = madi_str_share_name(madi_str_new_from_cstr(self, "_on_define"))));
    madi_global_set(".str.nil?",
                    MADI_OBJ(self->str_is_nil = madi_str_share_name(madi_str_new_from_cstr(self, "nil?"))));
    madi_global_set(".str.to boolean",
                    MADI_OBJ(self->str_to_boolean = madi_str_share_name(madi_str_new_from_cstr(self, "_to_boolean"))));
    madi_global_set(".str.at", MADI_OBJ(self->str_at = madi_str_share_name(madi_str_new_from_cstr(self, "at"))));
    madi_global_set(".str.slash",
                    MADI_OBJ(self->str_file_separator = madi_str_share_name(madi_str_new_from_cstr(self, "/"))));
    madi_global_set(".str.type", MADI_OBJ(self->str_type = madi_str_share_name(madi_str_new_from_cstr(self, "_type"))));
    madi_global_set(".str.equal", MADI_OBJ(self->str_equal = madi_str_share_name(madi_str_new_from_cstr(self, "=="))));
    madi_global_set(".str.key fields",
                    MADI_OBJ(self->str_key_fields = madi_str_share_name(madi_str_new_from_cstr(self, "_key_fields"))));

    // attach all funcs to primitive types
    madi_bool_lib_init(self);
    madi_char_lib_init(self);
    madi_charset_lib_init(self);
    madi_map_lib_init(self);
    madi_err_lib_init(self);
    madi_cptr_lib_init(self);
    madi_file_lib_init(self);
    madi_dir_lib_init(self);
    madi_num_lib_init(self);
    madi_scope_lib_init(self);
    madi_mirror_lib_init(self);
    madi_func_lib_init(self);
    madi_gc_lib_init(self);
    madi_instr_lib_init(self);
    madi_list_lib_init(self);
    madi_obj_lib_init(self);
    madi_parser_lib_init(self);
    madi_code_lib_init(self);
    madi_pipe_lib_init(self);
    madi_str_lib_init(self);
    madi_vm_lib_init(self);
    madi_task_lib_init(self);
    madi_command_lib_init(self);
    madi_show_lib_init(self);
    madi_watch_lib_init(self);
    madi_overlap_lib_init(self);
    madi_hold_lib_init(self);
    madi_coverage_lib_init(self);
    madi_snapshot_lib_init(self);
    madi_state_lib_init(self);
    madi_machine_lib_init(self);
    madi_seq_lib_init(self);
    madi_dl_lib_init(self);
    madi_record_lib_init(self);
    madi_csv_lib_init(self);
    madi_toml_lib_init(self);
    madi_pack_lib_init(self);
    madi_password_lib_init(self);
    madi_bytes_lib_init(self);
    madi_rows_lib_init(self);
    madi_encode_lib_init(self);
    madi_server_lib_init(self);
    madi_json_lib_init(self);
    madi_parcel_lib_init(self);
    madi_isolate_lib_init(self);

    // extra libs
    madi_env_ext_init(self);
    madi_rand_ext_init(self);
    madi_socket_ext_init(self);
    madi_global_set("Global", MADI_OBJ(self->global));
    make_home(self);
    madi_coverage_open(self);
    return self;
}

void madi_vm_free(madi_vm_t *self) {
    madi_coverage_close(self);
    madi_gc_free_all(self->gc);
    madi_isolate_end_all(self);

    for (int i = 0; i < MADI_VM_NAMES; i++) {
        if (VEC_IS_INIT(&self->names[i]))
            vec_fin(&self->names[i]);
    }

    vec_fin(&self->tasks);
    vec_fin(&self->ready);
    free_home(self->exec_home);
    madi_free_notes(self);
    madi_layout_free_all(self);
    madi_overlap_forget_all(&self->overlap);
    mem_free(self);
}

// update
static void freeze_type(madi_obj_t *type) {
    madi_vm_t *vm = MADI_VM_OF(type);

    // Host code can keep its own lists and maps next to the types
    if (madi_obj_is_frozen(type) || (MADI_OBJ_IS_SCOPE(type) && type != MADI_OBJ(vm->core) && type != vm->t_scope) ||
        (!MADI_OBJ_OWNS_VIEW(type) && (MADI_OBJ_IS_TYPE(type, vm->t_list) || MADI_OBJ_IS_TYPE(type, vm->t_map))))
        return;

    madi_obj_freeze(type);

    if (type->o.slots != NULL) {
        MADI_SLOTS_EACH(type->o.slots, name, slot, {
            madi_obj_t *v = madi_obj_get_value_from_slot(type, slot);

            madi_obj_freeze(name);

            if (MADI_SLOT_HAS_OPTION(slot, MADI_SLOT_OPTION_READONLY))
                freeze_type(v);

            else if (MADI_OBJ_IS_FUNC(v))
                madi_func_freeze(MADI_FUNC(v));

            else if (MADI_OBJ_IS_TYPE(v, vm->t_str))
                madi_obj_freeze(v);
        });
    }

    if (MADI_OBJ_OWNS_VIEW(type) && MADI_OBJ_HAS_PARENTS(type)) {
        VEC_EACH_PTR(MADI_OBJ_PARENTS(type), i, parent, freeze_type(parent));

    } else if (madi_obj_parent(type) != NULL) {
        freeze_type(madi_obj_parent(type));
    }
}

// Worlds share the types, so none of them can change what the others see
void madi_vm_freeze_types(madi_vm_t *self) {
    if (self->is_types_frozen)
        return;

    self->is_types_frozen = true;

    MADI_SLOTS_EACH(self->global->o.slots, name, slot, {
        if (MADI_SLOT_HAS_OPTION(slot, MADI_SLOT_OPTION_READONLY))
            freeze_type(madi_obj_get_value_from_slot(MADI_OBJ(self->global), slot));
    });
}

// Goes to everything that freeze_type does
static void mark_library_type(madi_obj_t *type) {
    madi_vm_t *vm = MADI_VM_OF(type);

    if (type->o.made == 0 || (MADI_OBJ_IS_SCOPE(type) && type != MADI_OBJ(vm->core) && type != vm->t_scope) ||
        (!MADI_OBJ_OWNS_VIEW(type) && (MADI_OBJ_IS_TYPE(type, vm->t_list) || MADI_OBJ_IS_TYPE(type, vm->t_map))))
        return;

    type->o.made = 0;

    if (type->o.slots != NULL) {
        MADI_SLOTS_EACH(type->o.slots, name, slot, {
            madi_obj_t *v = madi_obj_get_value_from_slot(type, slot);

            if (MADI_SLOT_HAS_OPTION(slot, MADI_SLOT_OPTION_READONLY))
                mark_library_type(v);

            else if (MADI_OBJ_IS_FUNC(v) || MADI_OBJ_IS_TYPE(v, vm->t_str))
                v->o.made = 0;
        });
    }

    if (MADI_OBJ_OWNS_VIEW(type) && MADI_OBJ_HAS_PARENTS(type)) {
        VEC_EACH_PTR(MADI_OBJ_PARENTS(type), i, parent, mark_library_type(parent));

    } else if (madi_obj_parent(type) != NULL) {
        mark_library_type(madi_obj_parent(type));
    }
}

// Parts of the library that were loaded later belong to everyone too, so files can't change them
void madi_vm_mark_library(madi_vm_t *self) {
    MADI_SLOTS_EACH(self->global->o.slots, name, slot, {
        madi_obj_t *v = madi_obj_get_value_from_slot(MADI_OBJ(self->global), slot);

        if (MADI_SLOT_HAS_OPTION(slot, MADI_SLOT_OPTION_READONLY))
            mark_library_type(v);

        else if (MADI_OBJ_IS_FUNC(v))
            v->o.made = 0;
    });
}

// eval
static void set_name(madi_instr_t *instr, const char *name) {
    MADI_GC_NOTE_CODE(instr);
    instr->v = madi_obj_add_ref(MADI_OBJ(instr), MADI_OBJ(madi_str_new_from_cstr(MADI_VM_OF(instr), name)));
}

// The first line of a file can say what it needs, which isn't something to run. For a module, use looked at that
// already
static madi_instr_t *read_more(madi_scope_t *self, madi_parser_t *parser) {
    madi_instr_t *first = madi_parser_get_more(parser);
    madi_vm_t *vm = MADI_VM_OF(self);
    madi_obj_t *owner = NULL;

    if (first == NULL || first->type != MADI_INSTR_TYPE_SCOPE_MSG ||
        vec_str_cmp_cstr(MADI_SEQ_DATA(first->v), "needs") != 0) {
        parser->is_start = false;
        return first;
    }

    madi_obj_find_slot(MADI_OBJ(self->scope), first->v, true, &owner);
    madi_list_t *needs = NULL;

    // A program can have a function with that name
    if (owner == MADI_OBJ(vm->global) || (owner != NULL && MADI_OBJ_IS_SCOPE(owner) && MADI_SCOPE(owner)->is_file))
        needs = madi_code_read_needs(first);

    if (needs == NULL)
        return first;

    // Before anything looks for the names
    if (!parser->is_start) {
        vm->current_instr = first;
        madi_vm_raise_cstr(vm, "needs has to be the first thing in a file");
    }

    parser->is_start = false;

    if (self->world != NULL) {
        while (first->type != MADI_INSTR_TYPE_MORE)
            first = first->next;

        return first;
    }

    // Programs can use everything, but libraries that nobody used yet still have to be loaded.
    // Runs _load_needs('Web', Nil) instead, with Nil for what's there already
    set_name(first, "_load_needs");

    for (madi_instr_t *arg = MADI_INSTR(first->next->v); arg != NULL; arg = arg->next) {
        if (arg->type != MADI_INSTR_TYPE_SCOPE_MSG)
            continue;

        if (madi_obj_find_slot(MADI_OBJ(self->scope), arg->v, true, &owner) == NULL)
            arg->type = MADI_INSTR_TYPE_STR;
        else
            set_name(arg, "Nil");
    }

    return first;
}

// Everything that the file defines goes into the module, and only what's around it is its own
static void add_part(madi_scope_t *fr, madi_scope_t *words, madi_scope_t *module) {
    madi_vm_t *vm = MADI_VM_OF(fr);
    bool is_program = MADI_OBJ(words) == MADI_OBJ(vm->global);

    if (fr->o.slots != NULL)
        madi_slots_free(fr->o.slots);

    // Another call can't have this scope later, since that would clear the variables
    fr->o.mark.isref = true;
    fr->o.slots = madi_slots_retain(module->o.slots);
    vm->lookup_version++;

    // A program can use everything, and a module sees nothing of who loaded it
    fr->world = is_program ? NULL : MADI_SCOPE(madi_obj_add_ref(MADI_OBJ(fr), MADI_OBJ(module)));

    if (!is_program)
        words->world = MADI_SCOPE(madi_obj_add_ref(MADI_OBJ(words), MADI_OBJ(module)));

    fr->parent = MADI_SCOPE(madi_obj_add_ref(MADI_OBJ(fr), MADI_OBJ(words)));
    fr->self = NULL;

    fr->origin = module->is_library ? MADI_ORIGIN_LIBRARY : MADI_ORIGIN_PROGRAM;
    fr->promise = 0;
    fr->limit = is_program || fr->origin == MADI_ORIGIN_LIBRARY ? 0 : 1;
}

static madi_scope_t *eval_instr(madi_vm_t *self, madi_instr_t *func, madi_scope_t *words, madi_scope_t *module) {
    madi_scope_t *fr = madi_scope_new(self);

    // Functions in the code keep its scope, so what's around it can't be the call that loads it, which is
    // recycled for the next call. Use the scope that made the call instead
    if (fr->parent->caller != NULL)
        fr->parent = fr->parent->caller->scope != NULL ? fr->parent->caller->scope : fr->parent->caller;

    madi_obj_add_ref(MADI_OBJ(fr), MADI_OBJ(fr->parent));
    fr->first = fr->next = func;
    fr->return_to = NULL;
    fr->is_code = true;

    if (module != NULL)
        add_part(fr, words, module);

    // Also _modules.madi, which init.madi runs with names of its own
    if (self->is_loading)
        fr->origin = MADI_ORIGIN_BASICS;

    // What the basics load can't depend on who needed it first
    else if (module == NULL && fr->origin != MADI_ORIGIN_PROGRAM) {
        fr->origin = MADI_ORIGIN_LIBRARY;
        fr->limit = fr->promise = 0;
        fr->parent = MADI_SCOPE(madi_obj_add_ref(MADI_OBJ(fr), MADI_OBJ(self->global)));
    }

    madi_vm_do_eval_func(self);
    return fr;
}

static madi_scope_t *eval(madi_vm_t *self, madi_str_t *code, madi_scope_t *words, madi_scope_t *module) {
    madi_parser_t *p = madi_parser_new(self);
    madi_instr_t *func = madi_parser_parse(p, code);

    p->is_start = true;
    return eval_instr(self, func, words, module);
}

static madi_scope_t *eval_file(madi_vm_t *self, const char *file, madi_scope_t *words, madi_scope_t *module) {
    madi_str_t *filename = madi_str_new_from_cstr(self, file);

    madi_scope_t *fr;
    struct madi_rsrc_chain rsrc;
    FILE *stream;
    const char *cfilename = vec_str_to_cstr(MADI_SEQ_DATA(filename));

    rsrc.is_str = 0;
    rsrc.rsrc = filename;
    rsrc.prev = self->rsrc;
    self->rsrc = &rsrc;
    stream = fopen(cfilename, "r");

    if (stream != NULL) {
        vec_t *src = vec_str_alloc_from_file(stream);

        fclose(stream);

        if (src != NULL) {
            fr = eval(self, madi_str_new_from_read(self, src), words, module);
            self->rsrc = self->rsrc->prev;
            return fr;

        } else {
            self->rsrc = self->rsrc->prev;
            madi_vm_raise_cstr(self, "Cannot read from file named %s", filename);
        }

    } else {
        self->rsrc = self->rsrc->prev;
        madi_vm_raise_cstr(self, "Cannot open file named %s", filename);
    }
}

madi_scope_t *madi_vm_eval_file(madi_vm_t *self, const char *file) {
    return eval_file(self, file, NULL, NULL);
}

// Runs one of the files of a module. The words are all that it can use from outside
madi_scope_t *madi_vm_eval_part(madi_vm_t *self, const char *file, madi_scope_t *words, madi_scope_t *module) {
    return eval_file(self, file, words, module);
}

// The same with code that's parsed already
madi_scope_t *madi_vm_eval_code(madi_vm_t *self, madi_lfunc_t *code, madi_scope_t *words, madi_scope_t *module) {
    return eval_instr(self, code->first, words, module);
}

// For init.madi
void madi_vm_eval_basics(madi_vm_t *self, const char *file) {
    self->is_loading = true;
    madi_vm_eval_file(self, file);
    self->is_loading = false;
    self->moment = 1;
}

// Whether that's the path of a file that comes with Madi. Either of them can have a link or a .. in it
bool madi_vm_is_library(madi_vm_t *self, const madi_str_t *path) {
    char real[PATH_MAX];

    if (self->library == NULL || path == NULL || realpath(MADI_STR_TO_CSTR(path), real) == NULL)
        return false;

    const char *library = MADI_STR_TO_CSTR(self->library);

    return strncmp(real, library, strlen(library)) == 0 && real[strlen(library)] == '/';
}

// Runs init.madi from the first of the folders that has one, and returns that folder, or NULL
madi_str_t *madi_vm_load_basics(madi_vm_t *self, madi_list_t *paths) {
    VEC_EACH_PTR(MADI_SEQ_DATA(paths), i, path, {
        madi_str_t *init = madi_file_to_absolute(self, MADI_STR(madi_obj_clone(MADI_OBJ(path))));

        vec_concat(MADI_SEQ_DATA(init), MADI_SEQ_DATA(self->str_file_separator));
        vec_concat(MADI_SEQ_DATA(init), MADI_SEQ_DATA(madi_str_new_from_cstr(self, "init.madi")));

        if (access(MADI_STR_TO_CSTR(init), F_OK) == 0) {
            char folder[PATH_MAX];

            if (realpath(MADI_STR_TO_CSTR(path), folder) != NULL)
                madi_global_set(".str.library", MADI_OBJ(self->library = madi_str_new_from_cstr(self, folder)));

            madi_vm_eval_basics(self, MADI_STR_TO_CSTR(init));
            return MADI_STR(path);
        }
    });
    return NULL;
}

madi_scope_t *madi_vm_eval_str(madi_vm_t *self, const char *code) {
    madi_scope_t *fr;
    struct madi_rsrc_chain rsrc;

    rsrc.is_str = 1;
    rsrc.rsrc = madi_str_new_from_cstr(self, code);
    rsrc.prev = self->rsrc;
    self->rsrc = &rsrc;
    fr = eval(self, rsrc.rsrc, NULL, NULL);
    self->rsrc = self->rsrc->prev;
    return fr;
}

/* dispatch a C function call with up to 5 arguments.
   argc must be set on args before calling. */
static void call_cfunc(madi_vm_t *vm, madi_scope_t *self, madi_cfunc_t *cf, madi_scope_t *args) {
    madi_obj_t *recv = args->receiver;
    int argc = args->argc;

    // import and @ can bring it to an object of another type
    if (cf->native != NULL && !madi_obj_has_data_of(recv, cf->native))
        madi_vm_raise_cstr(vm, "%s doesn't have the data that this needs", madi_check_describe(recv));

#define A(i) MADI_OBJ(VEC_AT_PTR(&args->stack, (i)))

    // Where it returns to can be used again by then
    bool is_data = vm->overlap.is_on && (MADI_OBJ_IS_TYPE(recv, vm->t_list) || MADI_OBJ_IS_TYPE(recv, vm->t_map));
    madi_obj_t *key = is_data && argc > 0 ? A(0) : NULL;

    if (vm->overlap.is_on) {
        vm->overlap.key = key;
        vm->overlap.last = NULL;
    }

    if (cf->cc == MADI_CFUNC_CC_CVOID) {
        switch (argc) {
        case 0:
            cf->cfunc.v0(recv);
            break;
        case 1:
            cf->cfunc.v1(recv, A(0));
            break;
        case 2:
            cf->cfunc.v2(recv, A(0), A(1));
            break;
        case 3:
            cf->cfunc.v3(recv, A(0), A(1), A(2));
            break;
        case 4:
            cf->cfunc.v4(recv, A(0), A(1), A(2), A(3));
            break;
        case 5:
            cf->cfunc.v5(recv, A(0), A(1), A(2), A(3), A(4));
            break;
        default:
            BUG("cc void not supported");
        }

        madi_scope_stack_push(args->return_to, recv);

    } else if (cf->cc == MADI_CFUNC_CC_CRETURN) {
        madi_obj_t *result;

        switch (argc) {
        case 0:
            result = cf->cfunc.r0(recv);
            break;
        case 1:
            result = cf->cfunc.r1(recv, A(0));
            break;
        case 2:
            result = cf->cfunc.r2(recv, A(0), A(1));
            break;
        case 3:
            result = cf->cfunc.r3(recv, A(0), A(1), A(2));
            break;
        case 4:
            result = cf->cfunc.r4(recv, A(0), A(1), A(2), A(3));
            break;
        case 5:
            result = cf->cfunc.r5(recv, A(0), A(1), A(2), A(3), A(4));
            break;
        default:
            BUG("cc return not supported");
        }

        if (cf->cfunc.r1 == (madi_cfunc_r1_t *)madi_list_at || cf->cfunc.r1 == (madi_cfunc_r1_t *)madi_map_at)
            madi_scope_set_last_read(args->return_to, recv, A(0), result, true);

        madi_scope_stack_push(args->return_to, result);

    } else {
        cf->cfunc.madi(recv, args);
    }

    if (is_data && vm->overlap.last != recv)
        madi_overlap_look(vm, recv, key, true);

#undef A
    vm->current_scope = self;
}

// Starts a call, whose arguments are on the stack of args. Returns the scope that goes on: the new one for code in
// Madi, and the one that made the call for a function in C, which is done by then
static inline madi_scope_t *call_func(madi_vm_t *vm, madi_scope_t *self, madi_func_t *func, madi_scope_t *args) {
    args->argc = VEC_IS_INIT(&args->stack) ? VEC_COUNT(&args->stack) : 0;

    if (func->cf.bound != NULL)
        args->receiver = func->cf.bound;

    if (MADI_OBJ_IS_CFUNC(MADI_OBJ(func))) {
        if (MADI_HAS_OPTION(func->cf.opts, MADI_FUNC_IS_READ_ONLY))
            madi_scope_ask(args, MADI_FUNC_GET_REASON(func));

        call_cfunc(vm, self, MADI_CFUNC(func), args);

        if (vm->go_on != NULL) {
            madi_scope_t *next = vm->go_on;

            vm->go_on = NULL;
            return vm->current_scope = next;
        }

        if (vm->is_switching) {
            vm->is_switching = false;
            return madi_task_next(vm);
        }

        if (vm->wait_on != NULL) {
            madi_task_t *on = vm->wait_on;

            vm->wait_on = NULL;
            return madi_task_pause(vm, self, NULL, on);
        }

        // Always true unless madi_obj_set_cfunc_result says something else than what the function does
        assert(func->cf.result == NULL || madi_func_is_match(madi_scope_stack_peek(self), func->cf.result));
        return self;
    }

    madi_lfunc_t *code = MADI_LFUNC(func);

    args->parent = code->scope;
    args->world = code->scope->world;
    args->self = MADI_OBJ_IS_SCOPE(args->receiver) ? madi_scope_find_self(code->scope, args->caller) : args->receiver;
    args->first = args->next = code->first;
    args->result = code->cf.result;
    madi_scope_enter(args, code->scope, func);
    return args;
}

// Returns the name of the function that can stand in for the message, or NULL
static madi_str_t *get_hook(madi_vm_t *vm, madi_instr_t *msg, madi_scope_t *args) {
    int length = VEC_COUNT(MADI_SEQ_DATA(msg->v));
    enum madi_name_kind kind = madi_instr_get_name_kind(msg);

    if (kind == MADI_NAME_KIND_ASSIGN)
        return vm->str_on_assign;

    // With a type, which := only has if there are three
    if (kind == MADI_NAME_KIND_DEFINE && VEC_COUNT(&args->stack) == length + 1)
        return vm->str_on_define;

    return NULL;
}

void madi_vm_check_stack(madi_vm_t *self) {
    ptrdiff_t used = self->stack_start - (char *)__builtin_frame_address(0);

    if (used > (ptrdiff_t)self->stack_limit)
        madi_vm_raise_cstr(self, "Too many things inside of each other");
}

static void check_stack_for_call(madi_vm_t *vm) {
    madi_scope_t *volatile inside = vm->current_scope; // Errors jump out of here

    // The call that got here is where to look for a rescue
    vm->current_scope = inside->caller;
    madi_vm_check_stack(vm);
    vm->current_scope = inside;
}

// Unlike madi_vm_raise_err this keeps where the error came from
static noreturn void raise_again(madi_vm_t *self) {
    if (self->rescue == NULL)
        madi_vm_abort(self, self->last_err);

    longjmp(self->rescue->buf, 1);
}

// Without arguments a slot with a function is called too, except to add a case to it with +=
static bool is_called_without_arguments(madi_scope_t *self, struct madi_slot *slot) {
    madi_instr_t *next = self->next;

    return MADI_SLOT_HAS_OPTION(slot, MADI_SLOT_OPTION_AUTOSEND) &&
           (next == NULL || next->type != MADI_INSTR_TYPE_APPLY_MSG ||
            madi_instr_get_name_kind(next) != MADI_NAME_KIND_ADD);
}

// For math with something built in that's clearly no number. The += of x + 1 is called on a copy of x, so
// this leaves out the =
static void raise_not_a_number(madi_vm_t *vm, madi_obj_t *recv, madi_str_t *name) {
    static const char *const signs[] = {"+", "-", "*", "/", "//"};
    bool is_joined = MADI_OBJ_IS_TYPE(recv, vm->t_str) || MADI_OBJ_IS_TYPE(recv, vm->t_list);
    bool is_known = is_joined || recv == vm->t_nil || recv == vm->t_true || recv == vm->t_false;

    if (!is_known)
        return;

    for (size_t i = 0; i < sizeof(signs) / sizeof(*signs); i++) {
        char step[4];

        snprintf(step, sizeof(step), "%s=", signs[i]);

        if (vec_str_cmp_cstr(MADI_SEQ_DATA(name), signs[i]) != 0 && vec_str_cmp_cstr(MADI_SEQ_DATA(name), step) != 0)
            continue;

        madi_str_t *sign = madi_str_new_from_cstr(vm, signs[i]);

        madi_vm_raise_cstr(vm,
                           is_joined && i == 0 ? "%s is for numbers, not %s. Use ++ to join"
                                               : "%s is for numbers, not %s",
                           sign,
                           madi_check_describe(recv));
    }
}

// Gives to_string for toString, or NULL if it has no capital letter to replace
static madi_str_t *add_underscores(madi_vm_t *vm, madi_str_t *name, bool asks) {
    vec_t *from = MADI_SEQ_DATA(name);
    madi_str_t *result = madi_str_new(vm);

    for (int i = 0; i < VEC_COUNT(from); i++) {
        uint32_t c = vec_str_get(from, i);

        if (c >= 'A' && c <= 'Z') {
            if (i == 0)
                return NULL;

            vec_str_push(MADI_SEQ_DATA(result), '_');
            c += 'a' - 'A';
        }

        vec_str_push(MADI_SEQ_DATA(result), c);
    }

    if (VEC_COUNT(MADI_SEQ_DATA(result)) == VEC_COUNT(from))
        return NULL;

    if (asks)
        vec_str_push(MADI_SEQ_DATA(result), '?');

    return result;
}

static bool is_known(madi_obj_t *recv, madi_str_t *name, bool is_bare) {
    for (madi_scope_t *scope = is_bare ? MADI_SCOPE(recv) : NULL; scope != NULL; scope = scope->parent) {
        if (madi_obj_get_slot(MADI_OBJ(scope), MADI_OBJ(name)) != NULL)
            return true;
    }

    return madi_obj_find_slot(recv, MADI_OBJ(name), is_bare, NULL) != NULL;
}

// What the library called these before, and what it does now
static const char *const former_names[][2] = {
    {"Address", "URL"},
    {"cap", "capitalize"},
    {"group", "group_by"},
    {"has?", "contains?"},
    {"inside?", "subset?"},
    {"justifyCenter", "center"},
    {"justifyLeft", "pad_end"},
    {"justifyRight", "pad_start"},
    {"keep", "filter"},
    {"lc", "lower"},
    {"limit", "take"},
    {"limit!", "take!"},
    {"offset", "drop"},
    {"offset!", "drop!"},
    {"position", "index_of"},
    {"raise", "throw"},
    {"rescue", "catch"},
    {"shared", "intersection"},
    {"trimLeft", "trim_start"},
    {"trimRight", "trim_end"},
    {"uc", "upper"},
    {"writeLine", "print"},
    {"|||", "??"},
};

static noreturn void raise_meant(madi_vm_t *vm, madi_str_t *name, madi_str_t *meant, bool is_bare) {
    madi_vm_raise_cstr(
        vm, is_bare ? "Unknown word %s. Did you mean %s?" : "Cannot find slot named %s. Did you mean %s?", name, meant);
}

// Raises an error that says what the name is here, if it's one as other languages write them and as Madi once did
static void check_meant(madi_vm_t *vm, madi_obj_t *recv, madi_str_t *name, bool is_bare) {
    for (size_t i = 0; i < sizeof(former_names) / sizeof(former_names[0]); i++) {
        if (vec_str_cmp_cstr(MADI_SEQ_DATA(name), former_names[i][0]) != 0)
            continue;

        madi_str_t *meant = madi_str_new_from_cstr(vm, former_names[i][1]);

        if (is_known(recv, meant, is_bare))
            raise_meant(vm, name, meant, is_bare);
    }

    for (int asks = 0; asks < 2; asks++) {
        madi_str_t *meant = add_underscores(vm, name, asks);

        if (meant != NULL && is_known(recv, meant, is_bare))
            raise_meant(vm, name, meant, is_bare);
    }
}

noreturn void madi_vm_raise_unknown(madi_vm_t *vm, madi_scope_t *scope, madi_str_t *name) {
    if (vec_str_cmp_cstr(MADI_SEQ_DATA(name), "list_of") == 0)
        madi_vm_raise_cstr(vm, "There is no list_of anymore. Write List(String)");

    if (vec_str_cmp_cstr(MADI_SEQ_DATA(name), "map_of") == 0)
        madi_vm_raise_cstr(
            vm,
            "There is no map_of anymore. Write Map(String, Integer), with a type for the keys and one for the values");

    if (vec_str_cmp_cstr(MADI_SEQ_DATA(name), "Character") == 0)
        madi_vm_raise_cstr(vm, "There is no Character anymore. Write String, which each character of a text is too");

    if (vec_str_cmp_cstr(MADI_SEQ_DATA(name), "leave") == 0)
        madi_vm_raise_cstr(vm, "There is no leave anymore. To go on with the next round of a loop, write continue");

    if (scope != NULL)
        check_meant(vm, MADI_OBJ(scope), name, true);

    madi_vm_raise_cstr(vm, "Unknown word %s", name);
}

static noreturn void raise_not_found(madi_vm_t *vm, madi_obj_t *recv, madi_str_t *name, bool is_bare) {
    if (!is_bare)
        madi_record_check_side(recv, name);

    if (!is_bare && vec_str_cmp_cstr(MADI_SEQ_DATA(name), "also") == 0)
        madi_vm_raise_cstr(vm, "There is no also. Parents go in front, as in Dog := type(Animal, Comparable) { ... }");

    if (!is_bare)
        check_meant(vm, recv, name, false);

    if (MADI_OBJ_IS_INSTANCE(recv))
        madi_record_raise_no_field(recv, name);

    raise_not_a_number(vm, recv, name);

    if (recv == vm->t_nil)
        madi_vm_raise_cstr(vm, "Nil has no %s", name);

    if (madi_self_is_open(vm, recv))
        madi_vm_raise_cstr(vm, "There's no object for .%s yet, since nothing called the method that this is for", name);

    if (!is_bare && MADI_OBJ_IS_SCOPE(recv) && MADI_SCOPE(recv)->module != NULL)
        madi_vm_raise_cstr(vm, "%s has no %s", MADI_SCOPE(recv)->module, name);

    if (is_bare)
        madi_vm_raise_unknown(vm, MADI_SCOPE(recv), name);

    madi_vm_raise_cstr(vm, "Cannot find slot named %s", name);
}

// Whether only the name of an argument is there, which got a function without saying what that's for
static bool is_unclear(madi_vm_t *vm, madi_scope_t *self, struct madi_slot *slot, madi_obj_t *v) {
    madi_instr_t *next = self->next;

    return MADI_SLOT_HAS_OPTION(slot, MADI_SLOT_OPTION_ARGUMENT) && MADI_OBJ_IS_CALLABLE(v) &&
           (next == NULL || next->type != MADI_INSTR_TYPE_APPLY_MSG ||
            madi_instr_get_name_kind(next) != MADI_NAME_KIND_ADD) &&
           !madi_obj_has_loose_functions(vm, self);
}

static noreturn void raise_unclear(madi_vm_t *vm, madi_str_t *name) {
    madi_vm_raise_cstr(vm,
                       "%s is a function here. To call it, write %s(). To keep it, give it a type, as in %s : Function",
                       name,
                       name,
                       name);
}

// Calls a function that didn't come from a slot, like in { x | x * 2 }(4) and callbacks.at(0)(4)
static madi_scope_t *call_value(madi_vm_t *vm, madi_scope_t *self, madi_obj_t *func, madi_scope_t *args) {
    madi_obj_t *recv = MADI_OBJ(self->scope);
    madi_func_t *match = madi_func_match(MADI_FUNC(func), args, recv);

    if (match == NULL)
        madi_func_raise_mismatch(MADI_FUNC(func), args, madi_str_new_from_cstr(vm, "the function"));

    args->type = MADI_SCOPE_TYPE_RETURN;
    args->scope = args;
    args->receiver = recv;
    args->func = func;
    args->is_bare = true;
    madi_scope_set_last_call(self, recv, NULL, args);
    return call_func(vm, self, match, args);
}

// cart.items(1) is an item of what items gives, if that takes no arguments. Whoever asks doesn't need to know whether
// items is a list or a function. A block isn't an item, and nothing with a ! is only there to give something
static bool is_item_of_result(madi_func_t *func, madi_scope_t *args, madi_str_t *name) {
    uint32_t first = vec_str_get(MADI_SEQ_DATA(name), 0);

    if (MADI_OBJ_IS_GFUNC(MADI_OBJ(func)) || func->cf.max_argc != 0 || !VEC_IS_INIT(&args->stack) ||
        VEC_COUNT(&args->stack) == 0 || vec_str_get(MADI_SEQ_DATA(name), -1) == '!' ||
        !(first == '_' || (first >= 'a' && first <= 'z') || (first >= 'A' && first <= 'Z')))
        return false;

    VEC_EACH_PTR(&args->stack, i, arg, if (MADI_OBJ_IS_FUNC(MADI_OBJ(arg))) return false);
    return true;
}

// The arguments wait for what the call gives
static madi_scope_t *call_for_item(
    madi_vm_t *vm, madi_scope_t *self, madi_obj_t *recv, madi_func_t *func, madi_scope_t *args, bool is_bare) {
    args->type = MADI_SCOPE_TYPE_ITEM;
    vm->current_scope = args;

    madi_scope_t *call = madi_scope_new(vm);

    // Whoever asks for the caller wants the one with the name. C gives its result to the caller too
    if (!MADI_OBJ_IS_CFUNC(MADI_OBJ(func)))
        call->caller = self;

    call->receiver = recv;
    call->func = MADI_OBJ(func);
    call->is_bare = is_bare;
    return call_func(vm, args, func, call);
}

static madi_scope_t *send(madi_vm_t *vm, madi_scope_t *self, madi_scope_t *args);

static bool has_call(madi_scope_t *args) {
    if (args != NULL && VEC_IS_INIT(&args->stack))
        VEC_EACH_PTR(&args->stack, i, v, if (madi_task_of(MADI_OBJ(v)) != NULL) return true);

    return false;
}

static bool is_one_of(madi_str_t *name, const char **names) {
    for (; *names != NULL; names++) {
        if (vec_str_cmp_cstr(MADI_SEQ_DATA(name), *names) == 0)
            return true;
    }

    return false;
}

static bool is_plain_word(madi_str_t *name) {
    static const char *names[] = {"cancel", "done?", "_id", NULL};
    return is_one_of(name, names);
}

// What only keeps a value can keep one that isn't there yet
static bool is_keeping(madi_str_t *name) {
    static const char *names[] = {":=",
                                  "=",
                                  "push!",
                                  "insert!",
                                  "set!",
                                  "unshift!",
                                  "return",
                                  "finish!",
                                  "_set_slot",
                                  "same_object?",
                                  "take_over",
                                  NULL};
    return is_one_of(name, names);
}

// If the code has @name anywhere
static bool gets_name(madi_instr_t *instr, madi_str_t *name) {
    for (; instr != NULL; instr = instr->next) {
        if (instr->type == MADI_INSTR_TYPE_SCOPE_MSG && MADI_HAS_OPTION(instr->opts, MADI_INSTR_IS_GET) &&
            VEC_EQ(MADI_SEQ_DATA(instr->v), MADI_SEQ_DATA(name)))
            return true;

        if ((instr->type == MADI_INSTR_TYPE_APPLY || instr->type == MADI_INSTR_TYPE_LIST) &&
            gets_name(MADI_INSTR(instr->v), name))
            return true;

        if (instr->type == MADI_INSTR_TYPE_FUNC && gets_name(MADI_LFUNC(instr->v)->first, name))
            return true;
    }

    return false;
}

// If the argument at that place has to be there before the call. Any case with a type there needs it to pick one, and C
// needs it unless it only keeps it. Without a type, a function in Madi gets the call as it is
static bool is_needed(madi_func_t *func, madi_str_t *name, madi_obj_t *recv, madi_scope_t *args, int at) {
    madi_vm_t *vm = MADI_VM_OF(args);
    int argc = VEC_COUNT(&args->stack);

    if (MADI_OBJ_IS_GFUNC(MADI_OBJ(func))) {
        VEC_EACH_PTR(MADI_GFUNC(func)->funcs, i, f, if (is_needed(f, name, recv, args, at)) return true);
        return false;
    }

    if (argc < func->cf.min_argc || argc > func->cf.max_argc)
        return false;

    // A list that knows its type checks what it gets
    if (is_keeping(name) && madi_hold_of(recv) != NULL)
        return true;

    vec_t *sigs = func->cf.sigs;
    madi_sig_t *sig = sigs != NULL && at < VEC_COUNT(sigs) ? VEC_AT_PTR(sigs, at) : NULL;

    if (sig != NULL && (sig->parts != NULL || (sig->check != NULL && sig->check != vm->t_obj)))
        return true;

    // Code that never asks for the call itself would wait in the middle, where others could change things. A name like
    // args... has a list
    if (!MADI_OBJ_IS_CFUNC(MADI_OBJ(func)))
        return sig != NULL && sig->name != NULL && !gets_name(MADI_LFUNC(func)->first, sig->name);

    // The key of a map
    if (!is_keeping(name) || (vec_str_cmp_cstr(MADI_SEQ_DATA(name), "set!") == 0 && at < argc - 1))
        return true;

    // A field of a record is a value, and a name waits and checks when it's read
    if (vec_str_cmp_cstr(MADI_SEQ_DATA(name), "=") == 0 && at == 1 && MADI_OBJ_IS_INSTANCE(recv)) {
        struct madi_slot *slot = madi_obj_get_slot(recv, VEC_AT_PTR(&args->stack, 0));
        return slot != NULL && slot->check != vm->t_obj;
    }

    return false;
}

static madi_scope_t *send_later(
    madi_vm_t *vm, madi_scope_t *self, madi_scope_t *args, madi_obj_t *recv, madi_instr_t *msg, madi_task_t *on) {
    if (on->state == MADI_TASK_FAILED)
        madi_vm_raise_from(vm, on->value, on->err_scope);

    madi_scope_stack_push(self, recv);

    if (msg != NULL)
        madi_scope_stack_push(self, MADI_OBJ(msg));

    // Without arguments there's nothing to keep, but it still has to be sent again
    if (args == NULL) {
        args = madi_scope_new(vm);
        args->type = MADI_SCOPE_TYPE_LIST;
    }

    return madi_task_pause(vm, self, args, on);
}

madi_scope_t *madi_vm_send_again(madi_vm_t *vm, madi_scope_t *self, madi_scope_t *args) {
    if (args->type == MADI_SCOPE_TYPE_LIST)
        return send(vm, self, NULL);

    vm->current_scope = args;
    return send(vm, self, args);
}

// The value of a call that's done, or NULL if it still has to be waited for
static madi_obj_t *get_done(madi_vm_t *vm, madi_task_t *t) {
    if (t->state == MADI_TASK_CANCELLED)
        madi_vm_raise_cstr(vm, "Cannot wait for a call that was cancelled");

    if (t->state == MADI_TASK_FAILED) {
        madi_task_see(vm, t);
        madi_vm_raise_from(vm, t->value, t->err_scope);
    }

    return t->state == MADI_TASK_DONE ? t->value : NULL;
}

// If a list that knows its type gets more than one item at once, or lists that have to fit too
static bool is_adding_lists(madi_str_t *name, madi_obj_t *recv, int argc) {
    madi_hold_t *hold = madi_hold_of(recv);

    if (hold == NULL)
        return false;

    if (vec_str_cmp_cstr(MADI_SEQ_DATA(name), "++=") == 0 ||
        (argc == 3 && vec_str_cmp_cstr(MADI_SEQ_DATA(name), "set!") == 0))
        return true;

    if (is_keeping(name))
        for (; hold != NULL; hold = hold->next) {
            if (madi_check_has_part(hold->item))
                return true;
        }

    return false;
}

// Like JSON.write, or prices : List(Number) = ...
static bool is_looking_inside(madi_str_t *name, madi_obj_t *recv, madi_scope_t *args) {
    if (args == NULL || !VEC_IS_INIT(&args->stack))
        return false;

    if (is_adding_lists(name, recv, VEC_COUNT(&args->stack)))
        return true;

    if (VEC_COUNT(&args->stack) == 2 && vec_str_cmp_cstr(MADI_SEQ_DATA(name), "=") == 0) {
        struct madi_slot *slot = madi_obj_get_slot(recv, VEC_AT_PTR(&args->stack, 0));
        return slot != NULL && madi_check_has_part(slot->check);
    }

    return vec_str_cmp_cstr(MADI_SEQ_DATA(name), "_write") == 0 ||
           (VEC_COUNT(&args->stack) == 3 && vec_str_cmp_cstr(MADI_SEQ_DATA(name), ":=") == 0 &&
            madi_check_has_part(VEC_AT_PTR(&args->stack, 1)));
}

// If a call in a list has to be done as well, since C looks at all of it at once
static bool is_needed_inside(madi_func_t *func, madi_str_t *name, madi_obj_t *recv, madi_scope_t *args, int at) {
    if (MADI_OBJ_IS_GFUNC(MADI_OBJ(func))) {
        VEC_EACH_PTR(MADI_GFUNC(func)->funcs, i, f, if (is_needed_inside(f, name, recv, args, at)) return true);
        return false;
    }

    vec_t *sigs = func->cf.sigs;
    madi_sig_t *sig = sigs != NULL && at < VEC_COUNT(sigs) ? VEC_AT_PTR(sigs, at) : NULL;

    if ((sig != NULL && madi_check_has_part(sig->check)) || is_adding_lists(name, recv, VEC_COUNT(&args->stack)))
        return true;

    return MADI_OBJ_IS_CFUNC(MADI_OBJ(func)) && is_looking_inside(name, recv, args);
}

// Puts in the values of the arguments that have to be there. Returns the first one to wait for, or NULL
static madi_task_t *
put_in_values(madi_vm_t *vm, madi_func_t *func, madi_str_t *name, madi_obj_t *recv, madi_scope_t *args) {
    if (!VEC_IS_INIT(&args->stack))
        return NULL;

    VEC_EACH_PTR(&args->stack, i, v, {
        madi_task_t *t = madi_task_of(MADI_OBJ(v));

        if (t != NULL && is_needed(func, name, recv, args, i)) {
            madi_obj_t *value = get_done(vm, t);

            if (value == NULL)
                return t;

            vec_ptr_set(&args->stack, i, value);
            madi_obj_add_ref(MADI_OBJ(args), value);
        }

        if (!is_needed_inside(func, name, recv, args, i))
            continue;

        t = madi_task_find_inside(VEC_AT_PTR(&args->stack, i));

        if (t != NULL && get_done(vm, t) == NULL)
            return t;
    });
    return NULL;
}

static madi_scope_t *start_call(madi_vm_t *vm,
                                madi_scope_t *self,
                                madi_scope_t *args,
                                madi_obj_t *recv,
                                madi_obj_t *slotv,
                                madi_func_t *func,
                                madi_str_t *name,
                                bool is_bare) {
    args->type = MADI_SCOPE_TYPE_RETURN;
    args->scope = args;
    args->receiver = recv;
    args->func = slotv;
    args->is_bare = is_bare;
    madi_scope_set_last_call(self, recv, name, args);
    return call_func(vm, self, func, args);
}

// Looks in the scope and everything around it, and then in what every scope has
static struct madi_slot *find_place(madi_scope_t *scope, madi_instr_t *msg, madi_obj_t **owner) {
    madi_vm_t *vm = MADI_VM_OF(scope);
    uint32_t hash = madi_instr_get_name_hash(msg);
    madi_layout_t *root = vm->no_layout;

    msg->place.depth = 0;
    msg->place.version = vm->lookup_version;

    for (int depth = 0; scope->parent != NULL; scope = scope->parent, depth++) {
        madi_slots_t *slots = scope->o.slots;
        madi_layout_t *layout = slots != NULL ? slots->layout : root;
        int at = madi_layout_find(layout, msg->v, hash);

        if (layout->is_own)
            layout->is_watched = true;

        if (depth < MADI_PLACE_DEPTH)
            msg->place.at[depth] = layout;

        if (at >= 0) {
            if (depth < MADI_PLACE_DEPTH) {
                msg->place.depth = depth + 1;
                msg->place.index = at;
                msg->place.is_outside = false;
            }

            *owner = MADI_OBJ(scope);
            return &slots->items[at];
        }

        if (scope->parent->parent == NULL && depth < MADI_PLACE_DEPTH) {
            msg->place.depth = depth + 1;
            msg->place.is_outside = true;
        }
    }

    return madi_obj_find_cached(MADI_OBJ(scope), msg, owner);
}

static inline struct madi_slot *find_variable(madi_scope_t *scope, madi_instr_t *msg, madi_obj_t **owner) {
    int depth = msg->place.depth;
    madi_scope_t *at = scope;

    if (depth > 0) {
        madi_layout_t *root = MADI_VM_OF(scope)->no_layout;

        for (int i = 0;; i++, at = at->parent) {
            madi_slots_t *slots = at->o.slots;
            madi_layout_t *layout = slots != NULL ? slots->layout : root;

            if (at->parent == NULL || layout != msg->place.at[i] ||
                (layout->is_own && msg->place.version != MADI_VM_OF(scope)->lookup_version))
                break;

            if (i + 1 < depth)
                continue;

            if (msg->place.is_outside)
                return at->parent->parent == NULL ? madi_obj_find_cached(MADI_OBJ(at->parent), msg, owner)
                                                  : find_place(scope, msg, owner);

            if (layout->is_own && !madi_layout_is_name_at(layout, msg->place.index, msg->v))
                break;

            *owner = MADI_OBJ(at);
            return &slots->items[msg->place.index];
        }
    }

    return find_place(scope, msg, owner);
}

static inline bool is_plain_num(madi_vm_t *vm, madi_obj_t *v) {
    return v->o.view == vm->t_int->o.view || v->o.view == vm->t_float->o.view;
}

// Values that only have what their type has. The types share their views, but they have slots
static inline bool is_plain(madi_vm_t *vm, madi_obj_t *v) {
    return v->o.slots == NULL && (is_plain_num(vm, v) || v->o.view == vm->t_str->o.view ||
                                  v->o.view == vm->t_list->o.view || v->o.view == vm->t_char->o.view);
}

// Finds functions that only compare in two steps. That's how <= is written, as { other | (SELF > other).not? }, and <
// for text, as { other | (SELF <=> other) < 0 }. Returns the first message of the two, or NULL if it does anything else
static madi_instr_t *get_steps(madi_lfunc_t *func) {
    if (func->is_steps_known)
        return func->steps;

    madi_sig_t *sig = func->cf.max_argc == 1 && func->cf.min_argc == 1 ? VEC_AT_PTR(func->cf.sigs, 0) : NULL;
    madi_instr_t *self = func->first, *first = self != NULL ? self->next : NULL;
    madi_instr_t *arg = first != NULL ? madi_instr_get_only_arg(first) : NULL,
                 *second = arg != NULL ? first->next->next : NULL;

    func->is_steps_known = true;

    if (second == NULL || second->type != MADI_INSTR_TYPE_APPLY_MSG || first->type != MADI_INSTR_TYPE_APPLY_MSG ||
        self->type != MADI_INSTR_TYPE_SCOPE_MSG || self->opts & (MADI_INSTR_HAS_MSG_ARGS | MADI_INSTR_IS_GET) ||
        vec_str_cmp_cstr(MADI_SEQ_DATA(self->v), "SELF") != 0)
        return NULL;

    if (sig == NULL || sig->name == NULL || sig->is_self || sig->parts != NULL ||
        arg->type != MADI_INSTR_TYPE_SCOPE_MSG || !VEC_EQ(MADI_SEQ_DATA(arg->v), MADI_SEQ_DATA(sig->name)))
        return NULL;

    if (MADI_HAS_OPTION(second->opts, MADI_INSTR_HAS_MSG_ARGS)) {
        madi_instr_t *number = madi_instr_get_only_arg(second);

        if (number == NULL || number->type != MADI_INSTR_TYPE_NUM || second->next->next != NULL)
            return NULL;

    } else if (second->next != NULL || vec_str_cmp_cstr(MADI_SEQ_DATA(second->v), "not?") != 0) {
        return NULL;
    }

    return func->steps = first;
}

// Returns the function that a plain value has for the message, or NULL
static inline madi_obj_t *get_basic(madi_obj_t *self, madi_instr_t *msg) {
    madi_obj_t *owner;
    struct madi_slot *slot = madi_obj_find_cached(self, msg, &owner);
    madi_obj_t *func = slot != NULL ? madi_obj_get_value_from_slot(self, slot) : NULL;

    if (func == NULL || !MADI_OBJ_IS_CALLABLE(func))
        return NULL;

    // The first one is the most specific, so it's the one that takes something of the same type
    if (MADI_OBJ_IS_GFUNC(func))
        func = VEC_AT_PTR(MADI_GFUNC(func)->funcs, 0);

    return MADI_FUNC(func)->cf.bound == NULL ? func : NULL;
}

// Returns true if it could work it out. The result is either a new number or an object
static inline bool
calc(madi_vm_t *vm, enum madi_basic op, madi_obj_t *left, madi_obj_t *right, num_t *num, madi_obj_t **res) {
    madi_view_t *view = left->o.view;

    if (!is_plain_num(vm, left)) {
        if (op == MADI_BASIC_NONE)
            return false;

        if (op == MADI_BASIC_AT && right->o.view == vm->t_int->o.view) {
            int64_t at = MADI_NUM(right)->data.i;
            int length = madi_seq_size(MADI_SEQ_RAW_DATA(left));

            // What that gives depends on who asks, which compact steps only say for calls, see madi_str_at
            if (at < INT_MIN || at > INT_MAX || (vm->has_loose_chars && vm->exec != NULL && view == vm->t_str->o.view))
                return false;

            if (at < 0)
                at += length;

            if (at < 0 || at >= length)
                *res = vm->t_nil;

            else if (view == vm->t_list->o.view)
                *res = madi_list_at(MADI_LIST(left), MADI_NUM(right));

            else
                *res = madi_str_at(MADI_STR(left), MADI_NUM(right));

            return true;
        }

        if ((op != MADI_BASIC_EQ && op != MADI_BASIC_CMP) || right->o.view != view || view == vm->t_list->o.view)
            return false;

        if (op == MADI_BASIC_CMP) {
            int cmp = view == vm->t_str->o.view ? vec_cmp(MADI_SEQ_DATA(left), MADI_SEQ_DATA(right))
                                                : (int)MADI_CHAR_DATA(left) - (int)MADI_CHAR_DATA(right);

            *num = num_from_int((cmp > 0) - (cmp < 0));
            return true;
        }

        bool is_equal = view == vm->t_str->o.view ? VEC_EQ(MADI_SEQ_DATA(left), MADI_SEQ_DATA(right))
                                                  : MADI_CHAR_DATA(left) == MADI_CHAR_DATA(right);

        *res = is_equal ? vm->t_true : vm->t_false;
        return true;
    }

    if (!is_plain_num(vm, right))
        return false;

    num_t a = MADI_NUM(left)->data, b = MADI_NUM(right)->data;

    switch (op) {
    case MADI_BASIC_ADD:
        return num_add(a, b, num);
    case MADI_BASIC_SUBTRACT:
        return num_subtract(a, b, num);
    case MADI_BASIC_MULTIPLY:
        return num_multiply(a, b, num);
    case MADI_BASIC_DIVIDE:
        return num_to_double(b) != 0 && num_divide(a, b, num);
    case MADI_BASIC_FLOOR_DIVIDE:
        return num_to_double(b) != 0 && num_floor_divide(a, b, num);
    case MADI_BASIC_MOD:
        return num_to_double(b) != 0 && num_mod(a, b, num);
    case MADI_BASIC_EQ:
        *res = num_cmp(a, b) == 0 ? vm->t_true : vm->t_false;
        return true;
    case MADI_BASIC_LT:
        *res = num_cmp(a, b) == -1 ? vm->t_true : vm->t_false;
        return true;
    case MADI_BASIC_GT:
        *res = num_cmp(a, b) == 1 ? vm->t_true : vm->t_false;
        return true;
    case MADI_BASIC_CMP: {
        int cmp = num_cmp(a, b);

        if (cmp == NUM_UNORDERED)
            *res = vm->t_nil;
        else
            *num = num_from_int(cmp);

        return true;
    }
    default:
        return false;
    }
}

// Changes the variable that += read. Returns false if there's something special about it
static bool update_quickly(madi_scope_t *self, madi_instr_t *msg, madi_obj_t *v) {
    madi_obj_t *place = self->last_read.owner;

    if (self->last_read.update != msg || MADI_VM_OF(self)->overlap.is_on || self->last_read.is_call ||
        self->last_read.is_item)
        return false;

    struct madi_slot *slot = madi_obj_get_slot(place, self->last_read.key);

    if (slot == NULL || madi_obj_is_frozen(place) || madi_obj_is_out_of_reach(place) ||
        MADI_SLOT_HAS_OPTION(slot, MADI_SLOT_OPTION_READONLY) || !madi_check_fits(v, slot->check))
        return false;

    // Another call may have changed it while the right side waited
    if (self->last_read.switches != MADI_VM_OF(self)->switches &&
        madi_task_get_value(madi_obj_get_value_from_slot(place, slot)) != madi_task_get_value(self->last_read.value))
        return false;

    madi_obj_set_value_on_slot(place, slot, v);
    return true;
}

static madi_obj_t *do_steps(madi_vm_t *vm, madi_lfunc_t *func, madi_obj_t *left, madi_obj_t *right, int depth);

static bool do_step(
    madi_vm_t *vm, madi_instr_t *msg, madi_obj_t *left, madi_obj_t *right, num_t *num, madi_obj_t **result, int depth) {
    madi_obj_t *func = get_basic(left, msg);

    // Like == inside of !=, which is again one of these for texts
    if (func != NULL && MADI_OBJ_IS_LFUNC(func) && depth < 2) {
        *result = do_steps(vm, MADI_LFUNC(func), left, right, depth + 1);
        return *result != NULL;
    }

    return func != NULL && MADI_OBJ_IS_CFUNC(func) && !MADI_CFUNC(func)->is_update &&
           calc(vm, MADI_CFUNC(func)->basic, left, right, num, result);
}

static madi_obj_t *do_steps(madi_vm_t *vm, madi_lfunc_t *func, madi_obj_t *left, madi_obj_t *right, int depth) {
    madi_instr_t *first = get_steps(func), *second = first != NULL ? first->next->next : NULL;
    madi_obj_t *result = NULL, *owner;
    num_t num;

    // Something else can be called with the same name inside, since the caller already said that it's a plain value
    if (first == NULL || !madi_sig_is_match(VEC_AT_PTR(func->cf.sigs, 0), right) ||
        !do_step(vm, first, left, right, &num, &result, depth))
        return NULL;

    if (MADI_HAS_OPTION(second->opts, MADI_INSTR_HAS_MSG_ARGS)) {
        // Only the numbers from <=> are compared to one
        if (result != NULL)
            return NULL;

        madi_num_t between = {.o = MADI_NUM(MADI_INSTR(second->next->v)->v)->o, .data = num};

        between.o.view = (num.type == NUM_TYPE_INT ? vm->t_int : vm->t_float)->o.view;

        if (!do_step(vm, second, MADI_OBJ(&between), MADI_INSTR(second->next->v)->v, &num, &result, depth))
            return NULL;

    } else {
        struct madi_slot *slot = result != NULL ? madi_obj_find_cached(result, second, &owner) : NULL;
        result = slot != NULL ? madi_obj_get_value_from_slot(result, slot) : NULL;
    }

    if ((result != vm->t_true && result != vm->t_false) ||
        (func->cf.result != NULL && !madi_func_is_match(result, func->cf.result)))
        return NULL;

    return result;
}

// Most of what programs do is math and comparing plain values. This returns the same as calling the function, but
// without making a scope for it. Returns NULL without having changed anything if that has to do it, also for every
// error
static madi_obj_t *do_basic(
    madi_vm_t *vm, madi_scope_t *self, madi_instr_t *msg, madi_instr_t *next, madi_obj_t *left, madi_obj_t *right) {
    madi_obj_t *func = get_basic(left, msg), *result = NULL;
    num_t num;

    // What comes next can change what this gives, and has to know where it's from
    if (func == NULL || madi_scope_is_update(next) || (vm->overlap.is_on && left->o.view == vm->t_list->o.view))
        return NULL;

    if (MADI_OBJ_IS_LFUNC(func))
        return do_steps(vm, MADI_LFUNC(func), left, right, 0);

    if (!MADI_OBJ_IS_CFUNC(func) || !calc(vm, MADI_CFUNC(func)->basic, left, right, &num, &result))
        return NULL;

    if (result == NULL)
        result = MADI_OBJ(madi_num_new(vm, num));

    if (MADI_CFUNC(func)->is_update && !update_quickly(self, msg, result))
        return NULL;

    if (MADI_CFUNC(func)->basic == MADI_BASIC_AT && left->o.view == vm->t_list->o.view)
        self->last_read.update = NULL;

    return result;
}

// Same for a message whose argument is right there in the code or in a variable
static bool do_basic_at_once(madi_vm_t *vm, madi_scope_t *self, madi_instr_t *msg) {
    madi_instr_t *arg = madi_instr_get_only_arg(msg), *apply = msg->next;

    if (arg == NULL || !VEC_IS_INIT(&self->stack) || VEC_COUNT(&self->stack) == 0 || vm->overlap.is_on)
        return false;

    madi_obj_t *left = madi_scope_stack_peek(self), *right = arg->v;

    if (!is_plain(vm, left))
        return false;

    if (arg->type == MADI_INSTR_TYPE_SCOPE_MSG) {
        madi_obj_t *owner;
        struct madi_slot *slot = find_variable(self->scope, arg, &owner);

        right = slot != NULL ? madi_obj_get_value_from_slot(MADI_OBJ(self->scope), slot) : NULL;

        if (right == NULL || !is_plain(vm, right))
            return false;
    }

    madi_obj_t *result = do_basic(vm, self, msg, apply->next, left, right);

    if (result == NULL)
        return false;

    // Where the call would have left it
    vm->current_instr = arg;
    self->current = apply;
    self->next = apply->next;
    madi_scope_stack_pop(self);
    madi_scope_stack_push(self, result);
    return true;
}

// Functions like if and while only call one of their arguments. This starts both calls at once, without looking for
// what the code of the first one says. Returns NULL without having changed anything if it does something else
static madi_scope_t *start_relay(madi_vm_t *vm,
                                 madi_scope_t *self,
                                 madi_scope_t *args,
                                 madi_obj_t *recv,
                                 madi_obj_t *slotv,
                                 madi_lfunc_t *func,
                                 madi_str_t *name,
                                 bool is_bare) {
    if (!func->is_relay_known)
        madi_lfunc_read_relay(func);

    if (func->relay == MADI_RELAY_NONE || func->cf.bound != NULL)
        return NULL;

    // Like if when it's false. Nobody can tell that this call was never made
    if (func->relay == MADI_RELAY_EMPTY && !madi_scope_is_update(self->next)) {
        vm->current_scope = self;
        madi_scope_stack_push(self, MADI_NIL);
        return self;
    }

    if (func->relay == MADI_RELAY_EMPTY) {
        start_call(vm, self, args, recv, slotv, MADI_FUNC(func), name, is_bare);
        args->unbound = func;
        return args;
    }

    madi_instr_t *apply = func->first->next, *retry = apply->next;
    madi_obj_t *block = VEC_AT_PTR(&args->stack, func->relay), *owner;
    madi_func_t *found = NULL;

    if (retry != NULL) {
        struct madi_slot *slot = find_variable(func->scope, retry, &owner);

        if (func->scope->world != NULL || self->current == NULL || slot == NULL ||
            !madi_scope_is_retry(madi_obj_get_value_from_slot(owner, slot)))
            return NULL;
    }

    if (MADI_OBJ_IS_CALLABLE(block)) {
        madi_scope_t *call = madi_scope_new(vm);

        found = madi_func_find_case(MADI_FUNC(block), call);

        if (found == NULL || !MADI_OBJ_IS_LFUNC(MADI_OBJ(found))) {
            vm->current_scope = args;
            return NULL;
        }
    }

    start_call(vm, self, args, recv, slotv, MADI_FUNC(func), name, is_bare);
    args->unbound = func;
    args->current = vm->current_instr = apply;
    args->next = NULL;

    // Once the block is done, whoever made the call starts over
    if (retry != NULL) {
        args->type = MADI_SCOPE_TYPE_RETRY;
        self->next = madi_scope_get_start(self);
    }

    if (found == NULL) {
        madi_scope_stack_push(args, block);
        return args;
    }

    madi_scope_t *call = args->child;

    call->world = args->world;
    call->self = args->self;
    madi_func_bind_args(found, call, MADI_OBJ(args));
    return start_call(vm, args, call, MADI_OBJ(args), block, found, MADI_STR(func->first->v), true);
}

static bool is_size(madi_vm_t *vm, madi_obj_t *recv, struct madi_slot *slot) {
    madi_obj_t *func = slot != NULL ? madi_obj_get_value_from_slot(recv, slot) : NULL;

    return func != NULL && MADI_OBJ_IS_CFUNC(func) && MADI_CFUNC(func)->basic == MADI_BASIC_SIZE &&
           MADI_FUNC(func)->cf.bound == NULL && is_plain(vm, recv) && !vm->overlap.is_on;
}

// Returns what a name stands for, or NULL if it has to be called first
static inline madi_obj_t *read_at_once(madi_obj_t *recv, struct madi_slot *slot) {
    madi_obj_t *v = slot != NULL ? madi_obj_get_value_from_slot(recv, slot) : NULL;

    // One that was started may have to wait, and one without a value is an error
    if (v != NULL && (madi_task_of(v) != NULL || MADI_SLOT_GET_TYPE(slot) == MADI_SLOT_TYPE_EMPTY))
        return NULL;

    if (v == NULL || !MADI_SLOT_HAS_OPTION(slot, MADI_SLOT_OPTION_AUTOSEND | MADI_SLOT_OPTION_ARGUMENT) ||
        !MADI_OBJ_IS_CALLABLE(v))
        return v;

    if (MADI_OBJ_IS_SCOPE(recv) && madi_scope_is_self(v))
        return madi_self_show(MADI_VM_OF(recv), MADI_SCOPE(recv)->self);

    return NULL;
}

// Returns true if the message is still what := or = does in every scope
static bool is_setting_variable(madi_scope_t *self, madi_instr_t *msg) {
    madi_obj_t *owner;
    struct madi_slot *slot = find_variable(self, msg, &owner);
    madi_obj_t *func = slot != NULL ? madi_obj_get_value_from_slot(MADI_OBJ(self), slot) : NULL;

    if (func == NULL || !MADI_OBJ_IS_CALLABLE(func) || MADI_FUNC(func)->cf.bound != NULL)
        return false;

    if (MADI_OBJ_IS_CFUNC(func))
        return MADI_CFUNC(func)->basic == MADI_BASIC_ASSIGN;

    if (!MADI_OBJ_IS_GFUNC(func) || VEC_COUNT(MADI_GFUNC(func)->funcs) != 2)
        return false;

    // The other one also takes a type
    VEC_EACH_PTR(MADI_GFUNC(func)->funcs, i, f, {
        if (MADI_OBJ_IS_CFUNC(MADI_OBJ(f)) && MADI_CFUNC(f)->basic == MADI_BASIC_DEFINE)
            return true;
    });
    return false;
}

// Whether an _on_assign could want to know about name = value. New variables only have hooks if they come with a type
static inline bool has_hook(madi_vm_t *vm, madi_scope_t *self, madi_instr_t *msg, madi_instr_t *name) {
    if (!vm->has_hooks || msg->name_kind != MADI_NAME_KIND_ASSIGN)
        return false;

    madi_obj_t *owner;

    return find_variable(self, name, &owner) == NULL ||
           (MADI_OBJ_IS_SCOPE(owner) && madi_obj_get_slot(owner, MADI_OBJ(vm->str_on_assign)) != NULL);
}

// Defines or changes a variable. Returns false without having done anything if there's more to it, or an error
static bool set_variable(
    madi_vm_t *vm, madi_scope_t *self, madi_instr_t *msg, madi_instr_t *name, madi_obj_t *v, madi_str_t *comment) {
    if (vm->overlap.is_on || (MADI_OBJ_IS_FUNC(v) && msg->name_kind != MADI_NAME_KIND_DEFINE) ||
        !is_setting_variable(self, msg))
        return false;

    if (msg->name_kind == MADI_NAME_KIND_DEFINE) {
        uint32_t first = vec_str_get(MADI_SEQ_DATA(name->v), 0);

        // Those with a big first letter are different, and also include the ones that are reserved
        if (self->given != NULL || VEC_COUNT(MADI_SEQ_DATA(msg->v)) != 2 || ('A' <= first && first <= 'Z') ||
            first == '_' || madi_obj_is_frozen(MADI_OBJ(self)) || madi_obj_is_out_of_reach(MADI_OBJ(self)) ||
            madi_obj_get_slot_hashed(MADI_OBJ(self), name->v, madi_instr_get_name_hash(name)) != NULL)
            return false;

        bool is_question = vec_str_get(MADI_SEQ_DATA(name->v), -1) == '?';

        if (is_question && ((v != vm->t_true && v != vm->t_false) || (self->world != NULL && self->world->is_loose)))
            return false;

        struct madi_slot *slot = madi_obj_set_slot(MADI_OBJ(self), name->v, is_question ? vm->t_answer : vm->t_obj, v);

        if (MADI_OBJ_IS_CALLABLE(v))
            madi_obj_name_func(slot, v, comment, true);

        return true;
    }

    madi_obj_t *owner;
    struct madi_slot *slot = find_variable(self, name, &owner);

    if (slot == NULL || v == MADI_NIL || madi_obj_is_frozen(owner) || madi_obj_is_out_of_reach(owner) ||
        MADI_SLOT_HAS_OPTION(slot, MADI_SLOT_OPTION_READONLY) || !madi_check_fits(v, slot->check))
        return false;

    madi_obj_set_value_on_slot(owner, slot, v);
    return true;
}

// Once it's known what a message with arguments calls. Its function isn't one that waits for others to be done
static madi_scope_t *start_found(madi_vm_t *vm,
                                 madi_scope_t *self,
                                 madi_scope_t *args,
                                 madi_obj_t *recv,
                                 madi_obj_t *slotv,
                                 madi_func_t *func,
                                 madi_str_t *name,
                                 bool is_bare) {
    madi_scope_t *next = MADI_OBJ_IS_LFUNC(MADI_OBJ(func))
                             ? start_relay(vm, self, args, recv, slotv, MADI_LFUNC(func), name, is_bare)
                             : NULL;

    if (next != NULL)
        return next;

    madi_func_bind_args(func, args, recv);
    return start_call(vm, self, args, recv, slotv, func, name, is_bare);
}

// Calls what the scope has as hook with the name, and returns whether it's worth looking for the name again
static bool load_with(madi_vm_t *vm, madi_scope_t *self, madi_str_t *hook, madi_str_t *name) {
    madi_obj_t *owner;
    struct madi_slot *slot = self->origin != MADI_ORIGIN_BASICS
                                 ? madi_obj_find_slot(MADI_OBJ(self->scope), MADI_OBJ(hook), true, &owner)
                                 : NULL;

    if (slot == NULL)
        return false;

    madi_scope_t *local = vm->current_scope;

    // Has nothing to run, and only takes the answer
    madi_scope_t *result = madi_scope_new(vm);

    result->first = result->next = NULL;
    result->return_to = NULL;

    madi_scope_t *args = madi_scope_new(vm);

    args->func = madi_obj_get_value_from_slot(owner, slot);
    madi_scope_stack_push(args, MADI_OBJ(name));
    args->receiver = MADI_OBJ(self->scope);

    madi_func_t *func = madi_func_match(MADI_FUNC(args->func), args, args->receiver);

    if (func != NULL && call_func(vm, result, func, args) == args) {
        args->caller = self;
        madi_vm_do_eval_func(vm);
    }

    vm->current_scope = local;
    return madi_scope_stack_peek(result) == vm->t_true;
}

// List(Integer) and Map(String, Integer)
static madi_scope_t *make_items(madi_vm_t *vm, madi_scope_t *self, madi_obj_t *holder, madi_scope_t *args) {
    madi_obj_t *type = madi_check_make_items(holder, args);

    vm->current_scope = self;
    madi_scope_stack_push(self, type);
    return self;
}

// Stack(Integer) { } makes a record of the type that Stack(Integer) gives. That's only for names of types, which start
// with a big letter, and for functions that don't take the block themselves. Returns NULL if it's anything else
static madi_scope_t *call_for_record(madi_vm_t *vm,
                                     madi_scope_t *self,
                                     madi_obj_t *recv,
                                     madi_obj_t *slotv,
                                     madi_scope_t *args,
                                     madi_str_t *name,
                                     bool is_bare) {
    uint32_t first = vec_str_get(MADI_SEQ_DATA(name), 0);

    if (first < 'A' || first > 'Z' || !VEC_IS_INIT(&args->stack) || VEC_COUNT(&args->stack) == 0 || args->has_words)
        return NULL;

    madi_obj_t *block = madi_scope_stack_peek(args);

    if (!MADI_OBJ_IS_LFUNC(block) || madi_task_of(block) != NULL)
        return NULL;

    vm->current_scope = args;
    madi_scope_t *call = madi_scope_new(vm);

    for (int i = 0; i < VEC_COUNT(&args->stack) - 1; i++)
        madi_scope_stack_push(call, VEC_AT_PTR(&args->stack, i));

    madi_func_t *func = madi_func_match(MADI_FUNC(slotv), call, recv);

    if (func == NULL) {
        vm->current_scope = args;
        return NULL;
    }

    // The block waits for the type
    vec_clear(&args->stack);
    madi_scope_stack_push(args, block);
    args->type = MADI_SCOPE_TYPE_ITEM;

    call->receiver = recv;
    call->func = slotv;
    call->is_bare = is_bare;

    // Whoever asks for the caller wants the one with the name. C gives its result to the caller too
    if (!MADI_OBJ_IS_CFUNC(MADI_OBJ(func)))
        call->caller = self;

    return call_func(vm, args, func, call);
}

// The files of a module can be in any order. While they're loaded, _late in what's around a file runs the one that has
// the name
bool madi_vm_load_late(madi_vm_t *vm, madi_scope_t *self, madi_str_t *name) {
    return load_with(vm, self, vm->str_late, name);
}

// Loads the library with the name if there's one, as using the name does
bool madi_vm_load_library(madi_vm_t *vm, madi_scope_t *self, madi_str_t *name) {
    return load_with(vm, self, vm->str_load_library, name);
}

// Finds the slot for the message, and calls or reads what's in it. The arguments are on the stack of args, which is
// NULL if there are none, and msg is NULL if the arguments are for recv itself. Returns the scope that goes on
static madi_scope_t *
send_to(madi_vm_t *vm, madi_scope_t *self, madi_scope_t *args, madi_obj_t *recv, madi_instr_t *msg) {
    madi_obj_t *r;
    madi_str_t *msgn = msg != NULL ? MADI_STR(msg->v) : vm->str_at, *hook;

    if (msg != NULL && msg->type == MADI_INSTR_TYPE_SLOT_MSG) {
        struct madi_slot *slot = madi_obj_find_slot(recv, MADI_OBJ(msgn), false, NULL);

        if (slot != NULL && MADI_OBJ_IS_SCOPE(recv))
            madi_scope_check_private(recv, msgn);

        if (slot != NULL && MADI_SLOT_GET_TYPE(slot) == MADI_SLOT_TYPE_EMPTY)
            madi_obj_raise_empty(vm, MADI_OBJ(msgn), slot);

        madi_obj_t *value = slot != NULL ? madi_obj_get_value_from_slot(recv, slot) : MADI_NIL;

        // What a scope has are functions that know where they belong, and others need to be told
        if (MADI_OBJ_IS_CALLABLE(value) && !MADI_OBJ_IS_SCOPE(recv))
            value = MADI_OBJ(madi_func_bind(MADI_FUNC(value), recv));

        madi_scope_stack_push(self, value);
        return self;
    }

    madi_str_t *name = msgn;
    bool is_start = msg != NULL && MADI_HAS_OPTION(msg->opts, MADI_INSTR_IS_START);

    // Anything but its own words is for the value
    if (vm->has_calls && msg != NULL && msg->type == MADI_INSTR_TYPE_APPLY_MSG && madi_task_of(recv) != NULL &&
        !is_plain_word(msgn)) {
        madi_obj_t *value = get_done(vm, madi_task_of(recv));

        if (value == NULL)
            return send_later(vm, self, args, recv, msg, madi_task_of(recv));

        recv = value;
    }

    madi_obj_t *to = recv;
    bool is_bare = msg != NULL && msg->type == MADI_INSTR_TYPE_SCOPE_MSG;

    // x = 1 and x : Number go to whoever wants to know about them instead
    if (vm->has_hooks && is_bare && args != NULL && (hook = get_hook(vm, msg, args)) != NULL &&
        (r = madi_scope_find_hook(MADI_SCOPE(recv), args, hook)) != NULL) {
        recv = r;
        msgn = hook;
        is_bare = false;
    }

    // Most variables only change here
    if (is_bare && args != NULL && VEC_IS_INIT(&args->stack) && VEC_COUNT(&args->stack) == 2 &&
        (madi_instr_get_name_kind(msg) == MADI_NAME_KIND_DEFINE || msg->name_kind == MADI_NAME_KIND_ASSIGN) &&
        args->first != NULL && args->first->type == MADI_INSTR_TYPE_STR && !args->has_words && !is_start &&
        !madi_scope_is_update(self->next)) {
        madi_obj_t *v = madi_scope_stack_peek(args);

        if (madi_task_of(v) == NULL && !(vm->has_calls && is_looking_inside(msgn, recv, args)) &&
            set_variable(vm, MADI_SCOPE(recv), msg, args->first, v, msg->comment)) {
            vm->current_scope = self;
            madi_scope_stack_push(self, v);
            return self;
        }
    }

    if (vm->has_calls && msg == NULL && args != NULL && MADI_OBJ_IS_CALLABLE(recv)) {
        madi_task_t *on = put_in_values(vm, MADI_FUNC(recv), vm->str_at, recv, args);

        if (on != NULL)
            return send_later(vm, self, args, to, msg, on);
    }

    if (msg == NULL && MADI_OBJ_IS_CALLABLE(recv))
        return call_value(vm, self, recv, args);

    if (msg == NULL && args != NULL && (recv == vm->t_list || recv == vm->t_map))
        return make_items(vm, self, recv, args);

    bool is_get = msg != NULL && MADI_HAS_OPTION(msg->opts, MADI_INSTR_IS_GET);

    if (args != NULL && !is_bare && !is_start && msg != NULL && is_plain(vm, recv) && VEC_IS_INIT(&args->stack) &&
        VEC_COUNT(&args->stack) == 1 && !args->has_words) {
        madi_obj_t *arg = madi_scope_stack_peek(args),
                   *result = is_plain(vm, arg) ? do_basic(vm, self, msg, self->next, recv, arg) : NULL;

        if (result != NULL) {
            vm->current_scope = self;
            madi_scope_stack_push(self, result);
            return self;
        }
    }

    // Most of the time the first one that's found is it. Nothing changes if it isn't, and all of them get a turn below
    if (msg != NULL && msgn == MADI_STR(msg->v) && !is_start &&
        !(vm->has_calls && (has_call(args) || is_looking_inside(msgn, recv, args)))) {
        struct madi_slot *slot =
            is_bare ? find_variable(MADI_SCOPE(recv), msg, &r) : madi_obj_find_cached(recv, msg, &r);
        madi_obj_t *slotv = slot != NULL && MADI_SLOT_GET_TYPE(slot) != MADI_SLOT_TYPE_EMPTY
                                ? madi_obj_get_value_from_slot(recv, slot)
                                : NULL;

        if (vm->has_calls && slotv != NULL && madi_task_of(slotv) != NULL) {
            // It may have to wait

        } else if (slotv != NULL && MADI_OBJ_IS_CALLABLE(slotv) &&
                   (args != NULL || (!is_get && is_called_without_arguments(self, slot)))) {
            if (args == NULL && is_size(vm, recv, slot) && !madi_scope_is_update(self->next)) {
                madi_scope_stack_push(self,
                                      MADI_OBJ(madi_num_new_from_int(vm, madi_seq_size(MADI_SEQ_RAW_DATA(recv)))));
                return self;
            }

            // Like SELF
            if (args == NULL && is_bare && !madi_scope_is_update(self->next) &&
                (r = read_at_once(recv, slot)) != NULL) {
                madi_scope_stack_push(self, r);
                return self;
            }

            if (args == NULL)
                args = madi_scope_new(vm);

            madi_func_t *func = madi_func_find_case(MADI_FUNC(slotv), args);

            if (func != NULL)
                return start_found(vm, self, args, recv, slotv, func, msgn, is_bare);

        } else if (slotv != NULL && is_bare && args == NULL) {
            if (!is_get && is_unclear(vm, self, slot, slotv))
                raise_unclear(vm, msgn);

            if (vm->overlap.is_on)
                madi_overlap_read(vm, self, r, MADI_OBJ(msgn), slotv);

            madi_scope_set_last_read(self, r, MADI_OBJ(msgn), slotv, false);
            madi_scope_stack_push(self, is_get ? madi_scope_bind_self(self, slotv) : slotv);
            return self;
        }
    }

    // Another turn looks for at of what was found, or for _forward if nothing was
    for (;;) {
        struct madi_lookup lookup;
        madi_obj_t *mismatch = NULL, *item = NULL;
        bool is_word = false;
        uint32_t hash = madi_obj_hash_code(msgn);

        bool is_itself = MADI_OBJ_IS_ITSELF(recv);

        madi_lookup_init(&lookup, recv, true, is_bare);

        for (r = recv; r != NULL; r = madi_lookup_next(&lookup)) {
            struct madi_slot *slot = r->o.slots != NULL ? madi_slots_get(r->o.slots, MADI_OBJ(msgn), hash) : NULL;

            if (slot == NULL || !MADI_SLOT_IS_FOR(slot, is_itself))
                continue;

            if (r == recv && !is_bare && MADI_OBJ_IS_SCOPE(recv))
                madi_scope_check_private(recv, msgn);

            if (MADI_SLOT_GET_TYPE(slot) == MADI_SLOT_TYPE_EMPTY)
                madi_obj_raise_empty(vm, MADI_OBJ(msgn), slot);

            madi_obj_t *slotv = madi_obj_get_value_from_slot(recv, slot);

            // Reading a name that has a call waits, and so does giving it arguments. @ gets it as it is
            if (vm->has_calls && madi_task_of(slotv) != NULL && !is_get && !is_start &&
                (args == NULL || (VEC_IS_INIT(&args->stack) && VEC_COUNT(&args->stack) > 0))) {
                madi_task_t *t = madi_task_of(slotv);

                madi_obj_t *call = slotv;

                slotv = get_done(vm, t);

                if (slotv == NULL && args == NULL) {
                    vm->current_scope = self;
                    madi_scope_set_last_read(self, r, MADI_OBJ(msgn), call, false);
                    return madi_task_pause_read(vm, self, slot->check, msgn, t);
                }

                if (slotv == NULL)
                    return send_later(vm, self, args, to, msg, t);

                if (slotv != MADI_NIL && !madi_check_fits(slotv, slot->check))
                    madi_vm_raise_cstr(vm, "%s", madi_check_explain(vm, msgn, "", NULL, slot->check, slotv));

                madi_obj_keep_type(r, slot, slotv);

                if (args == NULL) {
                    vm->current_scope = self;

                    if (vm->overlap.is_on)
                        madi_overlap_read(vm, self, r, MADI_OBJ(msgn), slotv);

                    madi_scope_set_last_read(self, r, MADI_OBJ(msgn), slotv, false);
                    madi_scope_stack_push(self, slotv);
                    return self;
                }
            }

            if (MADI_OBJ_IS_CALLABLE(slotv) && (args != NULL || (!is_get && is_called_without_arguments(self, slot)))) {
                if (args == NULL)
                    args = madi_scope_new(vm);

                if (vm->has_calls) {
                    madi_task_t *on = put_in_values(vm, MADI_FUNC(slotv), msgn, recv, args);

                    if (on != NULL)
                        return send_later(vm, self, args, to, msg, on);
                }

                madi_func_t *func = madi_func_match(MADI_FUNC(slotv), args, recv);

                if (func == NULL) {
                    if (mismatch == NULL) {
                        mismatch = slotv;
                        is_word = MADI_SLOT_HAS_OPTION(slot, MADI_SLOT_OPTION_AUTOSEND);
                    }

                    continue;
                }

                // Every object has an _init! that does nothing, and a new. They would hide that the one of the type
                // needs more
                if (mismatch != NULL && r == vm->t_obj && madi_func_has_madi_code(MADI_FUNC(mismatch)) &&
                    (vec_str_cmp_cstr(MADI_SEQ_DATA(msgn), "_init!") == 0 ||
                     (MADI_OBJ_IS_DECLARED(recv) && vec_str_cmp_cstr(MADI_SEQ_DATA(msgn), "new") == 0)))
                    break;

                return start_call(
                    vm, is_start ? madi_task_start(vm, self, args) : self, args, recv, slotv, func, msgn, is_bare);
            }

            // x(1) is x.at(1) if x isn't a function
            if (args != NULL && VEC_IS_INIT(&args->stack) && VEC_COUNT(&args->stack) > 0) {
                item = slotv;
                break;
            }

            // Leave the scope that was made for the arguments, since nothing gets called
            vm->current_scope = self;

            // = doesn't change it for everyone either
            if (!is_bare && r != recv && !MADI_OBJ_IS_FUNC(slotv) && madi_scope_is_update(self->next))
                madi_vm_raise_cstr(vm, "Cannot assign to undefined slot %s", msgn);

            if (!is_get && is_bare && is_unclear(vm, self, slot, slotv))
                raise_unclear(vm, msgn);

            if (vm->overlap.is_on)
                madi_overlap_read(vm, self, r, MADI_OBJ(msgn), slotv);

            madi_scope_set_last_read(self, r, MADI_OBJ(msgn), slotv, false);

            if (is_get && is_bare)
                slotv = madi_scope_bind_self(self, slotv);

            madi_scope_stack_push(self, is_start ? madi_task_to_func(vm, madi_task_new_done(vm, slotv)) : slotv);
            return self;
        }

        if (item != NULL && (item == vm->t_list || item == vm->t_map))
            return make_items(vm, self, item, args);

        if (item != NULL) {
            msgn = vm->str_at;
            recv = item;
            is_bare = false;
            continue;
        }

        // SELF { x = 1 } makes one of the type that a method with a dot is called on
        if (is_word && is_bare && vec_str_cmp_cstr(MADI_SEQ_DATA(msgn), "SELF") == 0) {
            recv = MADI_SCOPE(recv)->self;
            msgn = vm->str_at;
            is_bare = false;
            continue;
        }

        if (is_word && is_item_of_result(MADI_FUNC(mismatch), args, msgn))
            return call_for_item(vm, self, recv, MADI_FUNC(mismatch), args, is_bare);

        madi_scope_t *call = mismatch != NULL ? call_for_record(vm, self, recv, mismatch, args, msgn, is_bare) : NULL;

        if (call != NULL)
            return call;

        if (mismatch != NULL)
            madi_func_raise_mismatch(MADI_FUNC(mismatch), args, msgn);

        if (VEC_EQ(MADI_SEQ_DATA(msgn), MADI_SEQ_DATA(vm->str_forward)))
            raise_not_found(vm, recv, name, is_bare);

        if (is_bare && madi_vm_load_late(vm, self, msgn))
            continue;

        // That one is there to be called, also for @x
        msgn = vm->str_forward;
        is_get = false;
    }
}

// Same as send_to, for what's on the stack
static madi_scope_t *send(madi_vm_t *vm, madi_scope_t *self, madi_scope_t *args) {
    madi_obj_t *recv = madi_scope_stack_pop(self);

    if (!MADI_OBJ_IS_INSTR(recv))
        return send_to(vm, self, args, recv, NULL);

    madi_instr_t *msg = MADI_INSTR(recv);

    recv = madi_scope_stack_pop(self);

    return send_to(vm, self, args, recv, msg);
}

// The list has everything from start on, which is no longer on the stack then
static madi_list_t *take_list(madi_vm_t *vm, madi_scope_t *self, int start) {
    madi_list_t *list = madi_list_new(vm);

    if (VEC_IS_INIT(&self->stack)) {
        for (int i = start; i < VEC_COUNT(&self->stack); i++)
            vec_ptr_push(MADI_SEQ_DATA(list), VEC_AT_PTR(&self->stack, i));

        vec_limit(&self->stack, start);
    }

    return list;
}

// For what's in an argument list or a list
static madi_scope_t *start_args(madi_vm_t *vm, madi_scope_t *self, madi_instr_t *instr) {
    madi_scope_t *args = madi_scope_new(vm);

    args->first = args->next = MADI_INSTR(instr->v);
    args->type = instr->type == MADI_INSTR_TYPE_APPLY ? MADI_SCOPE_TYPE_APPLY : MADI_SCOPE_TYPE_LIST;
    args->scope = self->scope;
    args->receiver = self->receiver;
    args->has_words = MADI_HAS_OPTION(instr->opts, MADI_INSTR_HAS_WORDS);
    return args;
}

// Functions also need the scope that they're made in for closures to work
static madi_obj_t *make_func(madi_scope_t *self, madi_instr_t *instr) {
    madi_func_t *func = madi_func_new_from_code(MADI_LFUNC(instr->v), self->scope);

    madi_obj_add_ref(MADI_OBJ(func), MADI_OBJ(self->receiver));

    // The code stays the same, so once is enough
    if (!MADI_HAS_OPTION(MADI_FUNC(instr->v)->cf.opts, MADI_FUNC_IS_CHECKED)) {
        if (MADI_OBJ_IS_GFUNC(MADI_OBJ(func))) {
            VEC_EACH_PTR(MADI_GFUNC(func)->funcs, i, f, madi_record_check_func(MADI_LFUNC(f)));

        } else {
            madi_record_check_func(MADI_LFUNC(func));
        }

        MADI_SET_OPTION(MADI_FUNC(instr->v)->cf.opts, MADI_FUNC_IS_CHECKED);
    }

    return MADI_OBJ(func);
}

// Same for a name with @ in front. Functions have more to them, but not calls that were started
static madi_obj_t *get_at_once(madi_scope_t *scope, madi_instr_t *msg) {
    madi_obj_t *owner;
    struct madi_slot *slot = find_variable(scope, msg, &owner);
    madi_obj_t *v = slot != NULL && MADI_SLOT_GET_TYPE(slot) != MADI_SLOT_TYPE_EMPTY
                        ? madi_obj_get_value_from_slot(MADI_OBJ(scope), slot)
                        : NULL;

    return v != NULL && (!MADI_OBJ_IS_CALLABLE(v) || madi_task_of(v) != NULL) ? v : NULL;
}

enum madi_decision {
    MADI_DECISION_LEFT,  // It's what the left side says, and the right side doesn't run
    MADI_DECISION_RIGHT, // It's the right side
    MADI_DECISION_ASK,   // A function says whether it's Nil, or if it counts as true in old recordings
    MADI_DECISION_WRONG, // It isn't True or False
    MADI_DECISION_OWN    // The left side has a method of its own for the sign, which gets both like any other
};

static inline enum madi_decision decide_by(enum madi_name_kind kind, bool is_yes) {
    return is_yes == (kind == MADI_NAME_KIND_AND) ? MADI_DECISION_RIGHT : MADI_DECISION_LEFT;
}

// Older recordings are from when && and || took any value. The scope is the one that runs
static bool is_logic_loose(madi_vm_t *vm, madi_scope_t *scope) {
    if (!vm->has_loose_logic)
        return false;

    madi_scope_t *world = madi_scope_find_world(scope);

    return world != NULL && world->has_loose_logic;
}

// Whether the right side can be the result
static bool is_right_fine(madi_vm_t *vm, madi_scope_t *scope, madi_instr_t *msg, madi_obj_t *right) {
    return right == vm->t_true || right == vm->t_false || madi_instr_get_name_kind(msg) == MADI_NAME_KIND_NIL_OR ||
           is_logic_loose(vm, scope);
}

static noreturn void
raise_logic(madi_vm_t *vm, madi_scope_t *self, madi_instr_t *msg, const char *side, madi_obj_t *v) {
    bool is_or = msg->name_kind == MADI_NAME_KIND_OR;

    vm->current_scope = self;
    vm->current_instr = self->current = msg;
    madi_vm_raise_cstr(vm,
                       "What's %s %s must be True or False, not %s%s",
                       madi_str_new_from_cstr(vm, side),
                       msg->v,
                       madi_check_describe(v),
                       madi_str_new_from_cstr(vm, is_or ? ". To use something else instead of Nil, write ??" : ""));
}

// What && has to do after its left side, and the same for || and ??. The slot is for MADI_DECISION_ASK
static enum madi_decision
decide(madi_vm_t *vm, madi_scope_t *scope, madi_instr_t *msg, madi_obj_t *left, struct madi_slot **slot) {
    enum madi_name_kind kind = madi_instr_get_name_kind(msg);
    madi_obj_t *owner;
    struct madi_slot *sign = madi_obj_find_cached(left, msg, &owner);
    madi_obj_t *func = sign != NULL ? madi_obj_get_value_from_slot(left, sign) : NULL;

    if (func == NULL || !MADI_OBJ_IS_LFUNC(func) || !MADI_HAS_OPTION(MADI_FUNC(func)->cf.opts, MADI_FUNC_STOPS_EARLY))
        return MADI_DECISION_OWN;

    if (left == vm->t_true || left == vm->t_false)
        return kind == MADI_NAME_KIND_NIL_OR ? MADI_DECISION_LEFT : decide_by(kind, left == vm->t_true);

    if (kind != MADI_NAME_KIND_NIL_OR && !is_logic_loose(vm, scope))
        return MADI_DECISION_WRONG;

    // For ?? the question is whether it isn't Nil
    madi_str_t *question = kind == MADI_NAME_KIND_NIL_OR ? vm->str_is_nil : vm->str_to_boolean;

    *slot = madi_obj_find_slot(left, MADI_OBJ(question), false, NULL);
    madi_obj_t *answer = *slot != NULL ? madi_obj_get_value_from_slot(left, *slot) : NULL;

    if (answer == vm->t_true || answer == vm->t_false)
        return decide_by(kind, (answer == vm->t_true) != (kind == MADI_NAME_KIND_NIL_OR));

    return MADI_DECISION_ASK;
}

// What it gives if the right side doesn't run
static inline madi_obj_t *get_left(madi_vm_t *vm, madi_instr_t *msg, madi_obj_t *left) {
    return msg->name_kind == MADI_NAME_KIND_AND ? vm->t_false : left;
}

enum madi_borrow { MADI_BORROW_NOTHING, MADI_BORROW_BLOCKS, MADI_BORROW_VALUES };

static bool
do_at_once(madi_vm_t *vm, madi_scope_t *self, madi_instr_t *first, madi_instr_t *end, enum madi_borrow borrow);

enum { MADI_PURE_DEPTH = 32 };

// If the message is for a call that was started, or one of its arguments on top of the stack is one. Then someone has
// to wait, or decide not to
static bool is_waiting(madi_scope_t *self, madi_obj_t *recv, int argc) {
    if (madi_task_of(recv) != NULL)
        return true;

    for (int i = 1; i <= argc; i++) {
        if (madi_task_of(vec_ptr_get(&self->stack, -i)) != NULL)
            return true;
    }

    return false;
}

// Reads a name, or calls a function that only works something out. Its arguments are on top of the stack of self, and
// stay there. Returns NULL if it could change something, and then nothing happened yet
static madi_obj_t *call_purely(madi_vm_t *vm, madi_scope_t *self, madi_instr_t *msg, madi_obj_t *recv, int argc) {
    bool is_bare = msg->type == MADI_INSTR_TYPE_SCOPE_MSG;
    madi_obj_t *owner;
    struct madi_slot *slot =
        is_bare ? find_variable(MADI_SCOPE(recv), msg, &owner) : madi_obj_find_cached(recv, msg, &owner);

    if (slot == NULL || (vm->has_calls && is_waiting(self, recv, argc)))
        return NULL;

    if (!MADI_HAS_OPTION(msg->opts, MADI_INSTR_HAS_MSG_ARGS)) {
        madi_obj_t *v = is_size(vm, recv, slot)
                            ? MADI_OBJ(madi_num_new_from_int(vm, madi_seq_size(MADI_SEQ_RAW_DATA(recv))))
                            : read_at_once(recv, slot);

        if (v != NULL)
            return v;

        // A function in an argument without a type is an error, which isn't for here
        if (MADI_SLOT_HAS_OPTION(slot, MADI_SLOT_OPTION_ARGUMENT))
            return NULL;
    }

    madi_obj_t *slotv = madi_obj_get_value_from_slot(recv, slot), *result = NULL;

    if (MADI_OBJ_IS_CFUNC(slotv) || !MADI_OBJ_IS_CALLABLE(slotv) || vm->depth >= MADI_PURE_DEPTH)
        return NULL;

    madi_scope_t *args = madi_scope_new(vm);

    for (int i = VEC_IS_INIT(&self->stack) ? VEC_COUNT(&self->stack) - argc : 0; argc > 0; i++, argc--)
        madi_scope_stack_push(args, VEC_AT_PTR(&self->stack, i));

    madi_func_t *func = madi_func_find_case(MADI_FUNC(slotv), args);
    madi_instr_t *first =
        func != NULL && MADI_OBJ_IS_LFUNC(MADI_OBJ(func)) && func->cf.bound == NULL ? MADI_LFUNC(func)->first : NULL;

    if (!madi_instr_read_is_simple_block(first) || !first->block.is_pure || !madi_func_only_names_args(func) ||
        vm->coverage != NULL || (vm->watch.is_on && madi_watch_has_code(vm, first))) {
        vm->current_scope = self;
        return NULL;
    }

    args->type = MADI_SCOPE_TYPE_RETURN;
    args->scope = args;
    args->receiver = recv;
    args->func = slotv;
    args->is_bare = is_bare;
    madi_func_bind_args(func, args, recv);
    call_func(vm, self, func, args);
    vm->depth++;

    if (do_at_once(vm, args, first, NULL, MADI_BORROW_NOTHING))
        result = madi_scope_stack_peek(args);

    vm->depth--;
    vm->current_scope = self;

    if (result != NULL && args->result != NULL && !madi_func_is_match(result, args->result))
        return NULL;

    return result;
}

// What x._name and x._name = 5 are about, or NULL for everything else
static madi_str_t *get_private_name(madi_instr_t *msg) {
    if (msg->type != MADI_INSTR_TYPE_APPLY_MSG && msg->type != MADI_INSTR_TYPE_SLOT_MSG)
        return NULL;

    madi_obj_t *name = msg->v;

    if (madi_instr_get_name_kind(msg) == MADI_NAME_KIND_ASSIGN && msg->next != NULL &&
        msg->next->type == MADI_INSTR_TYPE_APPLY && msg->next->v != NULL &&
        MADI_INSTR(msg->next->v)->type == MADI_INSTR_TYPE_STR)
        name = MADI_INSTR(msg->next->v)->v;

    return vec_str_get(MADI_SEQ_DATA(name), 0) == '_' ? MADI_STR(name) : NULL;
}

// Works out simple arguments or items, whose values go on the stack of self. Returns false if something isn't as simple
// as it looked, and then nothing happened yet and they can still run one by one. An error in here is the same one that
// they would give
//
// To save making something that's only looked at, borrowed blocks are only the code of them, for whoever makes the
// function once it's needed, and borrowed values are the ones in the code instead of copies

static bool
do_at_once(madi_vm_t *vm, madi_scope_t *self, madi_instr_t *first, madi_instr_t *end, enum madi_borrow borrow) {
    if (vm->overlap.is_on)
        return false;

    for (madi_instr_t *i = first; i != end; i = i->next) {
        madi_obj_t *result = NULL;

        vm->current_instr = self->current = i;

        switch (i->type) {
        case MADI_INSTR_TYPE_FUNC:
            result = borrow == MADI_BORROW_BLOCKS && MADI_HAS_OPTION(MADI_FUNC(i->v)->cf.opts, MADI_FUNC_IS_CHECKED) &&
                             MADI_LFUNC(i->v)->cases == NULL
                         ? i->v
                         : make_func(self, i);
            break;

        case MADI_INSTR_TYPE_LIST: {
            int start = VEC_IS_INIT(&self->stack) ? VEC_COUNT(&self->stack) : 0;

            if (!do_at_once(vm, self, MADI_INSTR(i->v), NULL, MADI_BORROW_NOTHING))
                return false;

            result = MADI_OBJ(take_list(vm, self, start));
            break;
        }

        case MADI_INSTR_TYPE_SCOPE_MSG:
        case MADI_INSTR_TYPE_SELF_MSG:
        case MADI_INSTR_TYPE_APPLY_MSG: {
            madi_instr_t *msg = i;
            madi_obj_t *recv = msg->type == MADI_INSTR_TYPE_SCOPE_MSG   ? MADI_OBJ(self->scope)
                               : msg->type == MADI_INSTR_TYPE_APPLY_MSG ? madi_scope_stack_peek(self)
                               : self->self != NULL                     ? self->self
                                                                        : MADI_NIL;
            int argc = 0;
            madi_str_t *hidden = self->origin == MADI_ORIGIN_PROGRAM ? get_private_name(msg) : NULL;

            if (hidden != NULL && madi_record_is_private(self, recv, hidden))
                return false;

            if (MADI_HAS_OPTION(msg->opts, MADI_INSTR_IS_GET)) {
                result = get_at_once(self->scope, msg);
                break;
            }

            if (MADI_HAS_OPTION(msg->opts, MADI_INSTR_HAS_MSG_ARGS) && msg->type == MADI_INSTR_TYPE_APPLY_MSG &&
                madi_instr_is_logic(msg)) {
                struct madi_slot *slot;
                enum madi_decision decision = vm->has_calls && madi_task_of(recv) != NULL
                                                  ? MADI_DECISION_ASK
                                                  : decide(vm, self, msg, recv, &slot);

                if (decision == MADI_DECISION_ASK || decision == MADI_DECISION_WRONG)
                    return false;

                if (decision != MADI_DECISION_OWN) {
                    if (decision == MADI_DECISION_RIGHT)
                        madi_coverage_add_right(vm, msg->next);

                    int length = VEC_COUNT(&self->stack);

                    self->current = i = msg->next;

                    if (decision == MADI_DECISION_LEFT) {
                        result = get_left(vm, msg, recv);

                    } else {
                        if (!do_at_once(vm, self, MADI_INSTR(i->v), NULL, MADI_BORROW_NOTHING) ||
                            VEC_COUNT(&self->stack) != length + 1)
                            return false;

                        self->current = i;
                        result = madi_scope_stack_pop(self);

                        if (!is_right_fine(vm, self, msg, result))
                            return false;
                    }

                    madi_scope_stack_pop(self);
                    break;
                }
            }

            if (MADI_HAS_OPTION(msg->opts, MADI_INSTR_HAS_MSG_ARGS)) {
                int length = VEC_IS_INIT(&self->stack) ? VEC_COUNT(&self->stack) : 0;

                self->current = i = msg->next;

                if (!do_at_once(vm, self, MADI_INSTR(i->v), NULL, MADI_BORROW_VALUES))
                    return false;

                self->current = i;
                argc = VEC_IS_INIT(&self->stack) ? VEC_COUNT(&self->stack) - length : 0;

                if (argc == 1 && is_plain(vm, recv) && is_plain(vm, madi_scope_stack_peek(self)))
                    result = do_basic(vm, self, msg, NULL, recv, madi_scope_stack_peek(self));
            }

            if (result == NULL)
                result = call_purely(vm, self, msg, recv, argc);

            for (argc += msg->type == MADI_INSTR_TYPE_APPLY_MSG; argc > 0; argc--)
                madi_scope_stack_pop(self);

            break;
        }

        default:
            result = borrow == MADI_BORROW_VALUES ? i->v : madi_str_get_literal(vm, i->v);
        }

        if (result == NULL)
            return false;

        madi_scope_stack_push(self, result);
    }

    return true;
}

static inline bool is_simple(madi_instr_t *self) {
    if (self->simplicity == MADI_SIMPLICITY_UNKNOWN)
        madi_instr_read_is_simple(self);

    return self->simplicity == MADI_SIMPLICITY_SIMPLE;
}

// Stops trying what often isn't simple after all
static void miss(madi_instr_t *self) {
    self->misses += 8;

    if (self->misses >= 64)
        self->simplicity = MADI_SIMPLICITY_OTHER;
}

// A call that runs in run_steps. A function has its scope right away. A block that something like if calls only gets
// one once it turns out to need it, and what's called from there until then has one that nobody else may see
struct madi_call {
    struct madi_call *outer; // The one that it's called from, or NULL if that's the loop in run
    int depth;
    madi_scope_t *self; // Who made the call
    madi_instr_t *msg;
    madi_obj_t *recv;
    madi_obj_t *slotv;
    madi_func_t *func;
    madi_obj_t *args[8]; // As many as madi_lfunc_read_relay allows
    int argc;
    madi_scope_t *work;  // Has the variables, if there are any, and the values in between
    madi_slots_t *slots; // Same variables, while the scopes are being made
    madi_instr_t *step;  // The statement that it's at
    bool is_block;       // From something like if
    bool is_real;        // The scope is there for everyone
};

enum { MADI_CALL_DEPTH = 64 };

// Makes functions for the blocks of a call that do_at_once left alone
static void make_blocks(madi_scope_t *args, madi_instr_t *apply) {
    if (!apply->has_blocks || !VEC_IS_INIT(&args->stack))
        return;

    VEC_EACH_PTR(&args->stack, at, v, {
        for (madi_instr_t *i = MADI_INSTR(apply->v); i != NULL; i = i->next) {
            if (i->type == MADI_INSTR_TYPE_FUNC && i->v == MADI_OBJ(v))
                vec_ptr_set(&args->stack, at, madi_obj_add_ref(MADI_OBJ(args), make_func(args, i)));
        }
    });
}

static void keep_slots(struct madi_call *call) {
    for (; call != NULL && !call->is_real; call = call->outer) {
        call->slots = call->work->o.slots;
        call->work->o.slots = NULL;
    }
}

// Makes the scopes that the call and those around it would have had by now, and returns its own
static madi_scope_t *make_scope(madi_vm_t *vm, struct madi_call *call) {
    if (call->is_real)
        return vm->current_scope = call->work;

    madi_scope_t *self = call->outer != NULL ? make_scope(vm, call->outer) : call->self, *result;
    madi_instr_t *apply = call->msg->next;

    vm->current_scope = self;
    self->current = apply;
    self->next = apply->next;

    madi_scope_t *args = start_args(vm, self, apply);

    for (int i = 0; i < call->argc; i++)
        madi_scope_stack_push(args, call->args[i]);

    make_blocks(args, apply);
    args->next = NULL;

    if (call->is_block)
        result = start_relay(vm,
                             self,
                             args,
                             MADI_OBJ(self->scope),
                             call->slotv,
                             MADI_LFUNC(call->func),
                             MADI_STR(call->msg->v),
                             call->msg->type == MADI_INSTR_TYPE_SCOPE_MSG);
    else
        result = start_call(vm,
                            self,
                            args,
                            call->msg->type == MADI_INSTR_TYPE_SCOPE_MSG ? MADI_OBJ(self->scope) : call->recv,
                            call->slotv,
                            call->func,
                            MADI_STR(call->msg->v),
                            call->msg->type == MADI_INSTR_TYPE_SCOPE_MSG);

    assert(result != NULL);

    if (result->o.slots != NULL)
        madi_slots_free(result->o.slots);

    result->o.slots = call->slots;
    return result;
}

// Lets the loop in run go on from the statement that the call is at
static madi_scope_t *leave_call(madi_vm_t *vm, struct madi_call *call) {
    keep_slots(call);

    madi_scope_t *self = make_scope(vm, call);

    self->next = call->step;
    return self;
}

enum madi_progress {
    MADI_PROGRESS_DONE,
    MADI_PROGRESS_LEFT, // The loop in run goes on with another scope
    MADI_PROGRESS_NONE  // Nothing happened
};

static enum madi_progress call_at_once(madi_vm_t *vm,
                                       madi_scope_t *self,
                                       struct madi_call *outer,
                                       madi_instr_t *msg,
                                       madi_obj_t *recv,
                                       madi_scope_t **left,
                                       madi_obj_t **result);

// Does something like i += 1 or .x += 1. Returns NULL without having done anything if that isn't simple
static madi_obj_t *do_update(madi_vm_t *vm, madi_scope_t *work, madi_instr_t *name) {
    madi_instr_t *msg = name->next;
    madi_obj_t *owner = NULL, *result = NULL;
    madi_obj_t *recv = name->type == MADI_INSTR_TYPE_SCOPE_MSG ? MADI_OBJ(work->scope)
                       : work->self != NULL                    ? work->self
                                                               : vm->t_nil;
    struct madi_slot *slot = name->type == MADI_INSTR_TYPE_SCOPE_MSG ? find_variable(work->scope, name, &owner)
                                                                     : madi_obj_find_cached(recv, name, &owner);
    num_t num;

    if (slot == NULL || (name->type == MADI_INSTR_TYPE_SELF_MSG && owner != recv) ||
        MADI_SLOT_HAS_OPTION(slot, MADI_SLOT_OPTION_READONLY) || madi_obj_is_frozen(owner) ||
        madi_obj_is_out_of_reach(owner) || vm->overlap.is_on)
        return NULL;

    madi_obj_t *left = madi_obj_get_value_from_slot(owner, slot);

    if (!is_plain_num(vm, left) || left->o.slots != NULL ||
        !do_at_once(vm, work, MADI_INSTR(msg->next->v), NULL, MADI_BORROW_VALUES))
        return NULL;

    madi_obj_t *right = madi_scope_stack_peek(work), *func = is_plain(vm, right) ? get_basic(left, msg) : NULL;

    if (func == NULL || !MADI_OBJ_IS_CFUNC(func) || !MADI_CFUNC(func)->is_update ||
        !calc(vm, MADI_CFUNC(func)->basic, left, right, &num, &result) || result != NULL)
        return NULL;

    result = MADI_OBJ(madi_num_new(vm, num));

    if (!madi_check_fits(result, slot->check))
        return NULL;

    madi_obj_set_value_on_slot(owner, slot, result);
    return result;
}

// Runs the statements of a call, see madi_instr_read_is_simple_block
static enum madi_progress
run_steps(madi_vm_t *vm, struct madi_call *call, madi_instr_t *first, madi_scope_t **left, madi_obj_t **result) {
    madi_scope_t *work = call->work;
    int start = VEC_IS_INIT(&work->stack) ? VEC_COUNT(&work->stack) : 0;

    for (madi_instr_t *i = first, *end; i != NULL; i = end) {
        madi_obj_t *v = NULL;

        end = madi_instr_get_step_end(i);
        call->step = i;
        vm->current_scope = work;

        if (MADI_HAS_OPTION(i->opts, MADI_INSTR_HAS_MSG_ARGS) && i->next->next == end) {
            if (i->type == MADI_INSTR_TYPE_SCOPE_MSG &&
                (i->name_kind == MADI_NAME_KIND_ASSIGN || i->name_kind == MADI_NAME_KIND_DEFINE)) {
                madi_instr_t *name = MADI_INSTR(i->next->v);

                if (do_at_once(vm, work, name->next, NULL, MADI_BORROW_NOTHING) &&
                    VEC_COUNT(&work->stack) == start + 1 && !has_hook(vm, work->scope, i, name) &&
                    set_variable(vm, work->scope, i, name, madi_scope_stack_peek(work), i->comment))
                    v = madi_scope_stack_peek(work);

            } else {
                madi_obj_t *recv = i->type == MADI_INSTR_TYPE_SCOPE_MSG ? MADI_OBJ(work->scope)
                                   : work->self != NULL                 ? work->self
                                                                        : vm->t_nil;

                // For whoever asks the scope
                work->current = i->next;
                work->next = end;

                enum madi_progress progress = call_at_once(vm, work, call, i, recv, left, &v);

                if (progress == MADI_PROGRESS_LEFT)
                    return MADI_PROGRESS_LEFT;

                // A loop that ran a few times can have left something here
                if (progress == MADI_PROGRESS_NONE)
                    v = NULL;

                vm->current_scope = work;
            }

        } else if (i->next != end && i->next->type == MADI_INSTR_TYPE_APPLY_MSG &&
                   i->next->name_kind >= MADI_NAME_KIND_ADD) {
            v = do_update(vm, work, i);

        } else if (do_at_once(vm, work, i, end, MADI_BORROW_NOTHING)) {
            v = madi_scope_stack_peek(work);
        }

        if (VEC_IS_INIT(&work->stack))
            vec_limit(&work->stack, start);

        if (v == NULL) {
            *left = leave_call(vm, call);
            return MADI_PROGRESS_LEFT;
        }

        *result = v;
    }

    return MADI_PROGRESS_DONE;
}

// Whether it's a block that do_at_once left alone
static bool is_borrowed(madi_instr_t *apply, madi_obj_t *v) {
    for (madi_instr_t *i = MADI_INSTR(apply->v); i != NULL; i = i->next) {
        if (i->type == MADI_INSTR_TYPE_FUNC && i->v == v)
            return true;
    }

    return false;
}

// Whether the function in the slot is one like if and while, that only calls one of its arguments or nothing
static madi_func_t *find_relay(madi_vm_t *vm, madi_scope_t *args, madi_instr_t *apply, madi_obj_t *slotv) {
    if (slotv == NULL || !MADI_OBJ_IS_CALLABLE(slotv) || !apply->has_blocks)
        return NULL;

    madi_obj_t *first = VEC_AT_PTR(&args->stack, 0);
    madi_func_t *func = NULL;
    bool is_bool = first == vm->t_true || first == vm->t_false, is_fresh = apply->relay.version == vm->lookup_version;

    // The other arguments are always the same blocks, so the first one decides which case it is
    if (is_bool && is_fresh && apply->relay.slotv == slotv)
        func = apply->relay.funcs[first == vm->t_true];

    if (func == NULL) {
        func = madi_func_find_case(MADI_FUNC(slotv), args);

        if (func == NULL || !MADI_OBJ_IS_LFUNC(MADI_OBJ(func)) || func->cf.bound != NULL)
            return NULL;

        if (!MADI_LFUNC(func)->is_relay_known)
            madi_lfunc_read_relay(MADI_LFUNC(func));

        if (MADI_LFUNC(func)->relay == MADI_RELAY_NONE)
            return NULL;

        bool has_only_blocks = true;

        VEC_EACH_PTR(&args->stack, i, v, has_only_blocks &= i == 0 || is_borrowed(apply, v));

        if (is_bool && has_only_blocks) {
            if (!is_fresh || apply->relay.slotv != slotv)
                apply->relay.funcs[0] = apply->relay.funcs[1] = NULL;

            madi_obj_watch(slotv);
            apply->relay.slotv = slotv;
            apply->relay.version = vm->lookup_version;
            apply->relay.funcs[first == vm->t_true] = func;
        }
    }

    madi_lfunc_t *code = MADI_LFUNC(func);

    madi_obj_t *owner;
    struct madi_slot *slot = code->is_retrying ? find_variable(code->scope, code->first->next->next, &owner) : NULL;

    if (code->is_retrying &&
        (code->scope->world != NULL || slot == NULL || !madi_scope_is_retry(madi_obj_get_value_from_slot(owner, slot))))
        return NULL;

    return func;
}

static bool is_worth_trying(madi_func_t *func) {
    return MADI_OBJ_IS_LFUNC(MADI_OBJ(func)) && func->cf.bound == NULL &&
           madi_instr_read_is_simple_block(MADI_LFUNC(func)->first);
}

// Does a message whose arguments are simple. What it calls also runs right here for as long as that's simple. If the
// message comes from the loop in run, this only gives up on arguments, and starts anything else the usual way
static enum madi_progress call_at_once(madi_vm_t *vm,
                                       madi_scope_t *self,
                                       struct madi_call *outer,
                                       madi_instr_t *msg,
                                       madi_obj_t *recv,
                                       madi_scope_t **left,
                                       madi_obj_t **result) {
    madi_instr_t *apply = msg->next, *code = NULL;
    bool is_bare = msg->type == MADI_INSTR_TYPE_SCOPE_MSG,
         is_hooked = is_bare && vm->has_hooks && madi_instr_get_name_kind(msg) >= MADI_NAME_KIND_ASSIGN;
    struct madi_call call = {
        .outer = outer, .depth = outer != NULL ? outer->depth + 1 : 0, .self = self, .msg = msg, .recv = recv};

    if (call.depth > MADI_CALL_DEPTH || madi_scope_is_update(apply->next))
        return MADI_PROGRESS_NONE;

    for (;;) {
        madi_scope_t *args = start_args(vm, self, apply);

        if (!do_at_once(vm, args, args->first, NULL, MADI_BORROW_BLOCKS))
            return MADI_PROGRESS_NONE;

        // The name is looked up each time, since what runs can change it
        madi_obj_t *owner;
        struct madi_slot *slot = is_hooked ? NULL
                                 : is_bare ? find_variable(self->scope, msg, &owner)
                                           : madi_obj_find_cached(recv, msg, &owner);

        call.slotv = slot != NULL ? madi_obj_get_value_from_slot(recv, slot) : NULL;
        call.argc = VEC_IS_INIT(&args->stack) ? VEC_COUNT(&args->stack) : 0;

        // Calls that are started, and what has to wait for one, always go the usual way
        if (MADI_HAS_OPTION(msg->opts, MADI_INSTR_IS_START) || (vm->has_calls && is_waiting(args, recv, call.argc)))
            call.slotv = NULL;

        // What to call if none of the code runs here
        madi_func_t *found = NULL;

        call.func = find_relay(vm, args, apply, call.slotv);
        call.is_block = call.func != NULL;

        madi_lfunc_t *relay = MADI_LFUNC(call.func);

        if (call.is_block) {
            if (relay->relay == MADI_RELAY_EMPTY) {
                *result = vm->t_nil;
                return MADI_PROGRESS_DONE;
            }

            madi_obj_t *chosen = VEC_AT_PTR(&args->stack, relay->relay);

            if (is_borrowed(apply, chosen) && MADI_FUNC(chosen)->cf.sig_def == NULL &&
                MADI_FUNC(chosen)->cf.result_def == NULL && madi_instr_read_is_simple_block(MADI_LFUNC(chosen)->first))
                code = MADI_LFUNC(chosen)->first;
            else
                code = NULL;

            found = call.func;

        } else {
            code = NULL;

            if (call.slotv != NULL && MADI_OBJ_IS_CALLABLE(call.slotv) &&
                (outer == NULL || (!apply->has_blocks && !MADI_OBJ_IS_CFUNC(call.slotv))))
                call.func = found = madi_func_find_case(MADI_FUNC(call.slotv), args);

            if (found != NULL && call.argc <= 8 && is_worth_trying(found) &&
                (found->cf.result == NULL || outer == NULL))
                code = MADI_LFUNC(found)->first;
        }

        // Someone wants to see each of its statements
        if (vm->coverage != NULL || (vm->watch.is_on && madi_watch_has_code(vm, code)))
            code = NULL;

        if (code == NULL) {
            if (outer != NULL)
                return MADI_PROGRESS_NONE;

            // Same as if the arguments ran one by one
            make_blocks(args, apply);
            args->next = NULL;
            self->current = apply;
            self->next = apply->next;

            vm->current_instr = apply;

            // Values have math that's quicker than calling anything
            bool is_found = found != NULL && !vm->has_calls && madi_instr_get_name_kind(msg) == MADI_NAME_KIND_OTHER &&
                            !(call.argc == 1 && !is_bare && is_plain(vm, recv));

            *left = is_found ? start_found(vm, self, args, recv, call.slotv, found, MADI_STR(msg->v), is_bare)
                             : send_to(vm, self, args, recv, msg);
            return MADI_PROGRESS_LEFT;
        }

        if (call.is_block) {
            VEC_EACH_PTR(&args->stack, i, v, call.args[i] = v);
            call.is_real = false;
            call.work = args;

            // The variables go away afterwards, and what's around it doesn't have them
            if (code->block.has_definitions) {
                call.work = madi_scope_new(vm);
                call.work->parent = args->scope;
            }

        } else {
            make_blocks(args, apply);

            if (VEC_IS_INIT(&args->stack))
                VEC_EACH_PTR(&args->stack, i, v, call.args[i] = v);

            call.is_real = outer == NULL || outer->is_real;
            call.work = args;
            self->current = apply;
            self->next = apply->next;
            madi_func_bind_args(call.func, args, recv);
            start_call(vm, self, args, recv, call.slotv, call.func, MADI_STR(msg->v), is_bare);
        }

        if (run_steps(vm, &call, code, left, result) == MADI_PROGRESS_LEFT) {
            code->block.misses += 8;

            if (code->block.misses >= 64)
                code->block.simplicity = MADI_SIMPLICITY_OTHER;

            return MADI_PROGRESS_LEFT;
        }

        if (code->block.misses > 0)
            code->block.misses--;

        vm->current_scope = self;

        if (!call.is_block) {
            // The usual way raises the error
            if (args->result != NULL && !madi_func_is_match(*result, args->result)) {
                madi_scope_stack_push(args, *result);
                args->next = NULL;
                *left = vm->current_scope = args;
                return MADI_PROGRESS_LEFT;
            }

            madi_scope_finish(args);
            return MADI_PROGRESS_DONE;
        }

        if (!relay->is_retrying)
            return MADI_PROGRESS_DONE;

        // The statement starts over. Only the loop in run cleans up, so it gets a turn now and then
        self->current = apply;

        madi_instr_t *start = outer == NULL ? madi_scope_get_start(self) : msg;

        if (start != msg || vm->gc->new_values > vm->gc->max_new_values) {
            if (outer != NULL)
                return MADI_PROGRESS_NONE;

            self->next = start;
            *left = self;
            return MADI_PROGRESS_LEFT;
        }
    }
}

// For a message whose arguments are simple. Returns the scope that goes on, or NULL if they aren't
static madi_scope_t *send_at_once(madi_vm_t *vm, madi_scope_t *self, madi_instr_t *msg, madi_obj_t *recv) {
    madi_instr_t *apply = msg->next;

    if (apply == NULL || apply->type != MADI_INSTR_TYPE_APPLY || !is_simple(apply))
        return NULL;

    madi_scope_t *left;
    madi_obj_t *result;
    bool is_stacked = recv == NULL;

    if (is_stacked)
        recv = madi_scope_stack_pop(self);

    if (msg->type == MADI_INSTR_TYPE_SCOPE_MSG && !madi_scope_is_update(apply->next) &&
        (madi_instr_get_name_kind(msg) == MADI_NAME_KIND_DEFINE || msg->name_kind == MADI_NAME_KIND_ASSIGN)) {
        madi_instr_t *first = MADI_INSTR(apply->v);

        if (first != NULL && first->type == MADI_INSTR_TYPE_STR && !apply->has_blocks) {
            madi_scope_t *args = start_args(vm, self, apply);

            if (do_at_once(vm, args, first->next, NULL, MADI_BORROW_NOTHING) && VEC_IS_INIT(&args->stack) &&
                VEC_COUNT(&args->stack) == 1 && !has_hook(vm, self->scope, msg, first) &&
                set_variable(vm, self->scope, msg, first, madi_scope_stack_peek(args), msg->comment)) {
                vm->current_scope = self;
                self->current = apply;
                self->next = apply->next;
                madi_scope_stack_push(self, madi_scope_stack_peek(args));
                return self;
            }

            vm->current_scope = self;
        }
    }

    switch (call_at_once(vm, self, NULL, msg, recv, &left, &result)) {
    case MADI_PROGRESS_DONE:
        vm->current_scope = self;
        self->current = apply;
        self->next = apply->next;
        madi_scope_stack_push(self, result);
        return self;

    case MADI_PROGRESS_LEFT:
        return left;

    default:
        vm->current_scope = self;
        vm->current_instr = msg;
        miss(apply);

        if (is_stacked)
            madi_scope_stack_push(self, recv);

        return NULL;
    }
}

static noreturn void raise_result(madi_scope_t *ended, madi_obj_t *result) {
    // The mistake is in the function, not in whatever it called last
    if (ended->current != NULL)
        MADI_VM_OF(ended)->current_instr = ended->current;

    madi_func_raise_result(ended->result, ended->return_to, result);
}

// Keeps the error for a scope that has something to do before that goes on
static madi_scope_t *hold_error(madi_vm_t *vm, madi_scope_t *self, bool can_catch) {
    struct madi_ending *ending = madi_scope_need_ending(self);

    ending->kind = vm->is_stopping ? MADI_ENDING_STOP : MADI_ENDING_ERROR;
    ending->can_catch = can_catch;
    ending->value = madi_obj_add_ref(MADI_OBJ(self), MADI_OBJ(vm->last_err));
    ending->target =
        vm->err_scope != NULL ? MADI_SCOPE(madi_obj_add_ref(MADI_OBJ(self), MADI_OBJ(vm->err_scope))) : NULL;

    if (vm->is_stopping && vm->task != NULL)
        vm->task->is_cleaning = true;

    vm->is_stopping = false;
    self->next = self->asked = NULL;
    return vm->current_scope = self;
}

// For an error in a finally, or in a call that was cancelled before it. Returns the scope, which still has the others
// to run
static madi_scope_t *add_error(madi_vm_t *vm, madi_scope_t *self) {
    struct madi_ending *ending = self->ending;

    ending->is_running = false;

    // Everyone should see the first one, since this can be because of it
    if (ending->kind == MADI_ENDING_ERROR && !vm->is_stopping)
        return vm->current_scope = self;

    if (ending->kind == MADI_ENDING_STOP) {
        if (!vm->is_stopping)
            madi_task_note_error(vm);

        vm->is_stopping = false;
        return vm->current_scope = self;
    }

    return hold_error(vm, self, false);
}

// Calls what the last finally got
static madi_scope_t *start_finally(madi_vm_t *vm, madi_scope_t *self) {
    madi_obj_t *block = vec_ptr_pop(&self->ending->blocks);

    self->ending->is_running = true;

    // The report of an error still needs the calls that led to it
    self->child = NULL;
    vm->current_scope = self;

    // For one in C, this takes what it gives
    madi_scope_t *sink = NULL;

    if (!MADI_OBJ_IS_LFUNC(block)) {
        sink = madi_scope_new(vm);
        sink->type = MADI_SCOPE_TYPE_FINALLY;
        sink->first = sink->next = NULL;
        sink->current = self->current;
        madi_obj_add_ref(MADI_OBJ(self), MADI_OBJ(sink));
    }

    madi_scope_t *args = madi_scope_new(vm);

    args->receiver = MADI_OBJ(self);
    args->func = block;
    args->is_bare = true;
    args->do_depth = self->do_depth;

    madi_func_t *func = madi_func_match(MADI_FUNC(block), args, args->self);

    if (sink == NULL)
        args->type = MADI_SCOPE_TYPE_FINALLY;

    return call_func(vm, sink != NULL ? sink : self, func, args);
}

// What a scope has to do before it's done. Returns the scope that goes on, or NULL once there's nothing left
static madi_scope_t *go_on_ending(madi_vm_t *vm, madi_scope_t *self) {
    struct madi_ending *ending = self->ending;

    // These can still need what finally closes. If a finally started one that fails, that's an error of the finally
    madi_scope_t *other = madi_task_wait_for_started(vm, self);

    if (other != NULL)
        return other;

    ending->is_running = false;

    if (!ending->can_catch && VEC_COUNT(&ending->blocks) > 0) {
        madi_obj_t *result = madi_scope_stack_peek(self);

        // If it gives the wrong thing, that's an error before finally runs
        if (ending->kind == MADI_ENDING_RESULT && self->type == MADI_SCOPE_TYPE_RETURN && self->result != NULL &&
            self->first != NULL && madi_task_of(result) == NULL && !madi_func_is_match(result, self->result)) {
            vm->current_scope = self;
            raise_result(self, result);
        }

        return start_finally(vm, self);
    }

    madi_obj_t *value = ending->value;
    madi_scope_t *target = ending->target;

    vm->current_scope = self;

    switch (ending->kind) {
    case MADI_ENDING_RESULT:
        madi_scope_drop_ending(self);
        return NULL;

    case MADI_ENDING_REDO:
        madi_scope_drop_ending(self);

        if (VEC_IS_INIT(&self->stack))
            vec_clear(&self->stack);

        madi_scope_start_again(self);
        return self;

    case MADI_ENDING_LEAVE:
        madi_scope_go_on_leaving(self);
        return self;

    case MADI_ENDING_STOP:
        vm->is_stopping = true;
        break;

    case MADI_ENDING_ERROR:
        break;
    }

    if (ending->can_catch) {
        ending->can_catch = false;
        ending->kind = MADI_ENDING_RESULT;

    } else {
        self->is_rescued = true;
        madi_scope_drop_ending(self);
    }

    madi_vm_raise_from(vm, value, target);
}

static madi_func_t *match_error(madi_vm_t *vm, madi_obj_t *rescue, madi_scope_t *args) {
    madi_func_t *func = madi_func_match(MADI_FUNC(rescue), args, args->self);

    // One without arguments is for all of them
    if (func == NULL && madi_func_takes(MADI_FUNC(rescue), 0)) {
        vec_clear(&args->stack);
        func = madi_func_match(MADI_FUNC(rescue), args, args->self);

        if (func == NULL)
            madi_scope_stack_push(args, MADI_OBJ(vm->last_err));
    }

    return func;
}

// What runs instead of the scope also does what that still had to do
static struct madi_ending *take_ending(madi_scope_t *self, madi_scope_t *from) {
    struct madi_ending *ending = from->ending;

    from->ending = NULL;

    if (ending != NULL) {
        ending->kind = MADI_ENDING_RESULT;
        ending->value = NULL;
        ending->target = NULL;
        VEC_EACH_PTR(&ending->blocks, i, v, madi_obj_add_ref(MADI_OBJ(self), v));
    }

    return ending;
}

// Returns the scope that goes on after an error, or NULL if nothing rescues it here
static madi_scope_t *find_rescue(madi_vm_t *vm) {
    madi_scope_t *from = vm->current_scope;

    // This would recycle a call that led to the error, and the report still needs its arguments
    from->child = NULL;

    madi_scope_t *args = madi_scope_new(vm);

    args->caller = vm->err_scope != NULL ? vm->err_scope : from;
    madi_scope_stack_push(args, MADI_OBJ(vm->last_err));

    for (madi_scope_t *scope = from; scope != NULL; scope = scope->return_to) {
        struct madi_slot *slot = madi_obj_get_slot(MADI_OBJ(scope), MADI_OBJ(vm->str_rescue));

        // It ends here either way
        madi_task_cancel_started(vm, scope);

        if (scope->ending != NULL && (scope->ending->is_running || scope->ending->kind == MADI_ENDING_ERROR ||
                                      scope->ending->kind == MADI_ENDING_STOP))
            return add_error(vm, scope);

        // Those can have a finally too
        if (madi_task_has_started(scope))
            return hold_error(vm, scope, !scope->is_rescued && !vm->is_stopping);

        madi_obj_t *rescue = slot != NULL && !scope->is_rescued && !vm->is_stopping && MADI_OBJ_IS_FUNC(slot->check)
                                 ? madi_obj_get_value_from_slot(MADI_OBJ(scope), slot)
                                 : NULL;
        madi_func_t *func = rescue != NULL && MADI_OBJ_IS_CALLABLE(rescue) ? match_error(vm, rescue, args) : NULL;

        if (func == NULL) {
            if (scope->ending != NULL && VEC_COUNT(&scope->ending->blocks) > 0)
                return hold_error(vm, scope, false);

            madi_scope_drop_ending(scope);
            continue;
        }

        // What it gives is what the call with the rescue gives
        args->receiver = MADI_OBJ(scope);
        args->return_to = scope->return_to;
        args->func = rescue;
        args->is_rescue = scope->is_rescued = true;

        // In a finally, that's for nobody
        if (scope->type == MADI_SCOPE_TYPE_FINALLY)
            args->type = scope->type;

        if (!MADI_OBJ_IS_CFUNC(MADI_OBJ(func))) {
            call_func(vm, scope, func, args);

            if (args->result == NULL)
                args->result = scope->result;

            args->ending = take_ending(args, scope);
            return args;
        }

        // One in C is done right away. This takes what it gives, and ends without running anything
        madi_scope_t *result = madi_scope_new(vm);

        result->first = scope->first;
        result->next = NULL;
        result->return_to = scope->return_to;
        result->result = scope->result;
        result->caller = args->caller;
        result->ending = take_ending(result, scope);

        if (scope->type == MADI_SCOPE_TYPE_FINALLY)
            result->type = scope->type;

        args->caller = args->return_to = result;
        vm->current_scope = args;
        return call_func(vm, result, func, args);
    }

    return NULL;
}

// Runs && and the ones like it, with the left side on the stack. Returns NULL if that one has its own
static madi_scope_t *do_logic(madi_vm_t *vm, madi_scope_t *self, madi_instr_t *msg) {
    madi_instr_t *apply = msg->next;
    madi_obj_t *answer = NULL;
    struct madi_slot *slot;
    enum madi_decision decision;

    if (self->asked == msg)
        answer = madi_scope_stack_pop(self);

    // Either side of this may be a call that was started. Once it's done, this runs again
    madi_obj_t *top = answer != NULL ? answer : madi_scope_stack_pop(self);
    madi_task_t *t = vm->has_calls ? madi_task_of(top) : NULL;

    if (t != NULL && (top = get_done(vm, t)) == NULL) {
        self->next = msg;
        return madi_task_pause(vm, self, NULL, t);
    }

    self->asked = NULL;

    if (answer != NULL) {
        if (top != vm->t_true && top != vm->t_false)
            madi_vm_raise_cstr(vm,
                               "%s must give True or False, not %s",
                               msg->name_kind == MADI_NAME_KIND_NIL_OR ? vm->str_is_nil
                                                                       : madi_str_new_from_cstr(vm, "toBoolean"),
                               madi_check_describe(top));

        decision = decide_by(msg->name_kind, (top == vm->t_true) != (msg->name_kind == MADI_NAME_KIND_NIL_OR));

    } else {
        madi_scope_stack_push(self, top);
        decision = decide(vm, self, msg, top, &slot);
    }

    if (decision == MADI_DECISION_OWN)
        return NULL;

    madi_obj_t *left = madi_scope_stack_peek(self);

    if (decision == MADI_DECISION_WRONG)
        raise_logic(vm, self, msg, "before", left);

    if (decision == MADI_DECISION_ASK) {
        madi_str_t *question = msg->name_kind == MADI_NAME_KIND_NIL_OR ? vm->str_is_nil : vm->str_to_boolean;
        madi_obj_t *slotv = slot != NULL ? madi_obj_get_value_from_slot(left, slot) : MADI_NIL;

        self->asked = self->next = msg;

        // Not a function, so it's a wrong answer
        if (!MADI_OBJ_IS_CALLABLE(slotv) || madi_task_of(slotv) != NULL) {
            madi_scope_stack_push(self, slotv);
            return self;
        }

        madi_scope_t *args = madi_scope_new(vm);
        madi_func_t *func = madi_func_match(MADI_FUNC(slotv), args, left);

        if (func == NULL)
            madi_func_raise_mismatch(MADI_FUNC(slotv), args, question);

        return start_call(vm, self, args, left, slotv, func, question, false);
    }

    if (decision == MADI_DECISION_RIGHT)
        madi_coverage_add_right(vm, apply);

    self->current = apply;
    self->next = apply->next;
    madi_scope_stack_pop(self);

    if (decision == MADI_DECISION_LEFT) {
        madi_scope_stack_push(self, get_left(vm, msg, left));
        return self;
    }

    madi_scope_t *right = start_args(vm, self, apply);

    right->type = MADI_SCOPE_TYPE_RIGHT;

    if (is_simple(apply)) {
        if (do_at_once(vm, right, right->first, NULL, MADI_BORROW_NOTHING) && VEC_COUNT(&right->stack) == 1 &&
            is_right_fine(vm, self, msg, madi_scope_stack_peek(right))) {
            madi_scope_stack_push(self, madi_scope_stack_peek(right));
            vm->current_scope = self;
            return self;
        }

        miss(apply);
        vm->current_scope = right;
        vm->current_instr = apply;
        right->current = NULL;

        if (VEC_IS_INIT(&right->stack))
            vec_clear(&right->stack);
    }

    return right;
}

// Runs one instruction, and returns the scope that goes on
static madi_scope_t *run_instr(madi_vm_t *vm, madi_scope_t *self, madi_instr_t *instr) {
    vm->stat.total_instrs++;
    vm->current_instr = self->current = instr;
    self->next = instr->next;

    switch (instr->type) {
    // Messages wait on the stack for their arguments
    case MADI_INSTR_TYPE_SELF_MSG:
    case MADI_INSTR_TYPE_SCOPE_MSG:
    case MADI_INSTR_TYPE_SLOT_MSG:
    case MADI_INSTR_TYPE_APPLY_MSG: {
        bool has_args = MADI_HAS_OPTION(instr->opts, MADI_INSTR_HAS_MSG_ARGS);
        madi_obj_t *recv = NULL;
        madi_str_t *hidden = self->origin == MADI_ORIGIN_PROGRAM ? get_private_name(instr) : NULL;

        if (hidden != NULL)
            madi_record_check_private(self, madi_scope_stack_peek(self), hidden);

        if (instr->type == MADI_INSTR_TYPE_SELF_MSG)
            recv = self->self != NULL ? self->self : MADI_NIL;

        else if (instr->type == MADI_INSTR_TYPE_SCOPE_MSG)
            recv = MADI_OBJ(self->scope);

        else if (has_args && instr->type == MADI_INSTR_TYPE_APPLY_MSG) {
            madi_scope_t *next = madi_instr_is_logic(instr) ? do_logic(vm, self, instr) : NULL;

            if (next != NULL)
                return next;

            if (do_basic_at_once(vm, self, instr))
                return self;
        }

        if (!has_args)
            return send_to(vm, self, NULL, recv != NULL ? recv : madi_scope_stack_pop(self), instr);

        madi_scope_t *next = instr->type != MADI_INSTR_TYPE_SLOT_MSG ? send_at_once(vm, self, instr, recv) : NULL;

        if (next != NULL)
            return next;

        if (recv != NULL)
            madi_scope_stack_push(self, recv);

        madi_scope_stack_push(self, MADI_OBJ(instr));
        return self;
    }

    case MADI_INSTR_TYPE_APPLY:
    case MADI_INSTR_TYPE_LIST: {
        madi_scope_t *items = start_args(vm, self, instr);

        if (instr->type == MADI_INSTR_TYPE_LIST && is_simple(instr)) {
            if (do_at_once(vm, items, items->first, NULL, MADI_BORROW_NOTHING)) {
                madi_scope_stack_push(self, MADI_OBJ(madi_scope_stack_to_list(items)));
                vm->current_scope = self;
                return self;
            }

            miss(instr);
            vm->current_instr = instr;
            items->current = NULL;
            vec_clear(&items->stack);
        }

        return items;
    }

    // "literals" are actually generators
    case MADI_INSTR_TYPE_NUM:
    case MADI_INSTR_TYPE_STR:
    case MADI_INSTR_TYPE_CHAR:
        madi_scope_stack_push(self, madi_str_get_literal(vm, instr->v));
        return self;

    case MADI_INSTR_TYPE_FUNC:
        madi_scope_stack_push(self, make_func(self, instr));
        return self;

    // Read more instructions from the parser
    case MADI_INSTR_TYPE_MORE:
        self->next = read_more(self, MADI_PARSER(instr->v));
        return self;

    default:
        BUG("Invalid instruction type");
    }
}

// Hands what a scope made to the one that it returns to, and returns the scope that goes on
static madi_scope_t *end_scope(madi_vm_t *vm, madi_scope_t *ended) {
    if (ended->ending != NULL) {
        madi_scope_t *next = go_on_ending(vm, ended);

        if (next != NULL)
            return next;
    }

    madi_scope_t *self = ended->return_to;

    switch (ended->type) {
    case MADI_SCOPE_TYPE_FINALLY: {
        madi_scope_t *other = madi_task_wait_for_started(vm, ended);

        if (other != NULL)
            return other;

        vm->current_scope = self;
        madi_scope_finish(ended);
        return self;
    }

    case MADI_SCOPE_TYPE_RETURN: {
        madi_scope_t *other = ended->has_started || ended->is_rescue ? madi_task_wait_for_started(vm, ended) : NULL;

        if (other != NULL)
            return other;

        // Without any code, all that's on the stack are the arguments
        madi_obj_t *result = ended->first != NULL ? madi_scope_stack_peek(ended) : MADI_NIL;

        // With a type, what it gives has to be there
        if (vm->has_calls && ended->result != NULL && madi_task_of(result) != NULL) {
            madi_task_t *t = madi_task_of(result);

            vm->current_scope = ended;
            result = get_done(vm, t);

            if (result == NULL)
                return madi_task_pause(vm, ended, NULL, t);

            madi_scope_stack_push(ended, result);
        }

        if (ended->result != NULL && !madi_func_is_match(result, ended->result))
            raise_result(ended, result);

        madi_scope_stack_push(self, result);
        vm->current_scope = self;
        madi_scope_finish(ended);
        return self;
    }

    // It's for what it does to the object, and not for what it gives
    case MADI_SCOPE_TYPE_DO:
        madi_scope_stack_push(self, ended->receiver);
        vm->current_scope = self;
        madi_scope_finish(ended);
        return self;

    // The caller starts over, so there's no value for it yet
    case MADI_SCOPE_TYPE_RETRY:
        vm->current_scope = self;
        madi_scope_finish(ended);
        return self;

    case MADI_SCOPE_TYPE_LIST:
        madi_scope_stack_push(self, MADI_OBJ(madi_scope_stack_to_list(ended)));
        vm->current_scope = self;
        return self;

    case MADI_SCOPE_TYPE_APPLY:
        // A mistake from here on is in the call, not in whatever its arguments called last
        vm->current_instr = self->current;

        if (ended->has_words)
            madi_func_combine_words(ended);

        return send(vm, self, ended);

    // Can have more if there's a list with a * after the sign
    case MADI_SCOPE_TYPE_RIGHT: {
        madi_instr_t *msg = self->current->prev;

        if (!VEC_IS_INIT(&ended->stack) || VEC_COUNT(&ended->stack) != 1)
            madi_vm_raise_cstr(vm, "%s needs one value after it", msg->v);

        madi_obj_t *right = madi_scope_stack_peek(ended);

        if (!is_right_fine(vm, self, msg, right)) {
            madi_task_t *t = vm->has_calls ? madi_task_of(right) : NULL;

            // Once the call is done, what it gave takes its place and this runs again
            if (t != NULL) {
                vm->current_scope = ended;
                right = get_done(vm, t);

                if (right == NULL) {
                    madi_scope_stack_pop(ended);
                    return madi_task_pause(vm, ended, NULL, t);
                }
            }

            if (!is_right_fine(vm, self, msg, right))
                raise_logic(vm, self, msg, "after", right);
        }

        madi_scope_stack_push(self, right);
        vm->current_scope = self;
        return self;
    }

    // Some of the fields before it are done, and the rest happens in C
    case MADI_SCOPE_TYPE_FIELD: {
        madi_scope_t *local = self;

        self = local->return_to;
        vm->current_scope = local;
        madi_scope_stack_push(self, madi_record_end_value(local, ended->first, madi_scope_stack_peek(ended)));
        vm->current_scope = self;
        madi_scope_finish(local);
        return self;
    }

    // The call that gives what to take the item from is done
    case MADI_SCOPE_TYPE_ITEM: {
        madi_obj_t *from = madi_scope_stack_pop(ended);

        // See call_for_record
        if (MADI_OBJ_IS_FUNC(madi_scope_stack_peek(ended)) && !MADI_OBJ_IS_DECLARED(from))
            madi_vm_raise_cstr(vm,
                               "%s takes no block, and what it gives is no type with fields: %s",
                               madi_instr_message(MADI_OBJ(self->current)),
                               madi_check_describe(from));

        if (!MADI_OBJ_IS_CALLABLE(from) && madi_obj_find_slot(from, MADI_OBJ(vm->str_at), false, NULL) == NULL)
            madi_vm_raise_cstr(vm,
                               "%s takes no arguments, and what it gives has no items: %s",
                               madi_instr_message(MADI_OBJ(self->current)),
                               madi_check_describe(from));

        ended->type = MADI_SCOPE_TYPE_APPLY;
        madi_scope_stack_push(self, from);
        return send(vm, self, ended);
    }

    default:
        BUG("Invalid scope type");
    }
}

#include "exec.h"

bool madi_vm_has_old_methods(madi_vm_t *vm) {
    if (!vm->has_loose_methods)
        return false;

    madi_scope_t *scope = vm->current_scope;

    // Calls without a scope of their own only have their code
    if (vm->exec != NULL && vm->exec->f->code != NULL)
        scope = vm->exec->f->code->scope;

    // Otherwise it can be the one that has the arguments
    else if (scope->world == NULL && scope->parent == NULL && scope->caller != NULL)
        scope = scope->caller;

    return scope->world != NULL && scope->world->has_loose_methods;
}

bool madi_vm_has_old_caller(madi_vm_t *vm) {
    if (!vm->has_loose_methods)
        return false;

    if (vm->exec != NULL) {
        for (struct frame *f = vm->exec->f; f >= vm->exec->frames; f--) {
            if (f->code != NULL && f->code->scope->world != NULL && f->code->scope->world->has_loose_methods)
                return true;
        }
    }

    for (madi_scope_t *scope = vm->current_scope; scope != NULL; scope = scope->caller) {
        if (scope->world != NULL && scope->world->has_loose_methods)
            return true;
    }

    return false;
}

// Goes on until a scope ends that has nothing to return to, and returns that one
static madi_scope_t *run(madi_vm_t *vm, madi_scope_t *self) {
    madi_gc_t *gc = vm->gc;

    for (;;) {
#ifdef MADI_GC_STRESS
        madi_gc_stress(gc);
#endif

        if (gc->new_values > gc->max_new_values) {
            if (vm->inbox != NULL)
                madi_isolate_check_stop(vm, self);

            // The next one is close, for code that rescues this
            if (vm->call_limit != 0 && vm->stat.total_scopes >= vm->call_limit) {
                vm->call_limit = vm->stat.total_scopes + 100;
                madi_vm_raise_cstr(vm, "This takes too long");
            }

            if (gc->is_running && gc->holds == 0)
                madi_gc_collect(gc);

            // What's held back is still collected right after
            if (gc->holds == 0) {
                size_t made = madi_gc_take_made(gc);

                vm->objects_made += (int64_t)made;

                // Counted here, since this doesn't happen often. That makes it free for everything else
                if (vm->object_limit > 0) {
                    if (vm->object_limit <= made) {
                        // Saying where it was needs some too, and it can happen again if the program rescues this
                        vm->object_limit = MADI_LIMIT_AFTER;
                        vm->was_limit_reached = true;
                        vm->current_scope = self;
                        madi_vm_raise_cstr(vm, "This took too long");
                    }

                    vm->object_limit -= made;
                }
            }
        }

        if ((vm->watch.events != NULL || vm->coverage != NULL) && self->scope == self) {
            bool is_start = self->next != NULL &&
                            (self->next->prev == NULL || MADI_HAS_OPTION(self->next->prev->opts, MADI_INSTR_IS_END));

            if (vm->coverage != NULL && is_start)
                madi_coverage_add_statement(vm, self->next);

            if (vm->watch.events != NULL && self->next == NULL) {
                if (self->ending == NULL || !self->ending->is_running)
                    madi_watch_end_scope(self);
            }

            else if (vm->watch.events != NULL && is_start)
                madi_watch_start_statement(self, self->next);
        }

        if (self->next != NULL) {
            madi_scope_t *next = enter_exec(vm, self, self->next);

            if (next == NULL)
                next = run_instr(vm, self, self->next);

            // Otherwise it would start at the same one again
            else if (vm->exec_home->is_before && next->next != NULL)
                next = run_instr(vm, next, next->next);

            self = next;

        } else if (self->return_to != NULL)
            self = end_scope(vm, self);
        else {
            madi_scope_t *other = self->ending != NULL ? go_on_ending(vm, self) : NULL;

            if (other == NULL)
                other = madi_task_wait_for_started(vm, self);

            if (other != NULL)
                self = other;

            else if (vm->task == NULL || vm->task->is_main)
                return self;

            else
                self = madi_task_end(vm, self);
        }
    }
}

void madi_vm_do_eval_func(madi_vm_t *vm) {
    if (vm->exec != NULL)
        leave_for_other(vm->exec, vm->current_scope);

    check_stack_for_call(vm);

    madi_scope_t *self = vm->current_scope;
    struct madi_rescue rescue;

    rescue.prev = vm->rescue;
    rescue.rsrc = vm->rsrc;
    rescue.scope = self->caller;
    rescue.task = vm->task;
    rescue.gc_holds = vm->gc->holds;
    rescue.exec_args = vm->exec_home->args;
    rescue.call_limit = vm->call_limit;
    vm->rescue = &rescue;
    vm->task = NULL;

    // Errors come back to here
    if (setjmp(rescue.buf)) {
        vm->gc->holds = rescue.gc_holds;
        vm->exec_home->args = rescue.exec_args;
        vm->call_limit = rescue.call_limit;

        // What failed may have been reading something else, whose place in the chain is gone by now
        vm->rsrc = rescue.rsrc;
        self = find_rescue(vm);

        if (self == NULL && vm->task != NULL && !vm->task->is_main)
            self = madi_task_fail(vm);

        if (self == NULL) {
            madi_task_leave(vm);
            vm->rescue = rescue.prev;
            vm->rsrc = vm->rescue != NULL ? vm->rescue->rsrc : NULL;

            // Keep looking from the call that got here, like the one to do in x.do { raise(y) }
            vm->current_scope = rescue.scope;
            raise_again(vm);
        }
    }

    // The value goes on the stack of the scope
    if (vm->eval_wait != NULL) {
        madi_task_t *on = vm->eval_wait;

        vm->eval_wait = NULL;
        self = madi_task_pause(vm, self, NULL, on);
    }

    self = run(vm, self);
    madi_task_leave(vm);
    vm->rescue = rescue.prev;

    // A rescue can end in a scope that's further in, so its caller isn't always the one that got here
    vm->current_scope = rescue.scope;
    madi_scope_finish(self);
}

// Calls set! of an object with where the item is and its new value. Returns false if there's none that takes those
bool madi_vm_call_set(madi_vm_t *self, madi_obj_t *recv, madi_list_t *key, madi_obj_t *v) {
    madi_scope_t *local = self->current_scope;

    // Has nothing to run. This only takes what set! gives, also if that comes from a return in a block
    madi_scope_t *result = madi_scope_new(self);

    result->first = result->next = NULL;
    result->return_to = NULL;

    // The caller still gives this to the program, even if set! doesn't keep it
    madi_scope_stack_push(result, v);

    madi_scope_t *args = madi_scope_new(self);
    madi_obj_t *name = MADI_OBJ(madi_str_new_from_cstr(self, "set!"));
    struct madi_lookup lookup;
    madi_func_t *func = NULL;

    VEC_EACH_PTR(MADI_SEQ_DATA(key), i, item, madi_scope_stack_push(args, item));
    madi_scope_stack_push(args, v);
    madi_lookup_init(&lookup, recv, true, false);

    for (madi_obj_t *at = recv; at != NULL && func == NULL; at = madi_lookup_next(&lookup)) {
        struct madi_slot *slot = madi_obj_get_slot(at, name);
        bool is_there = slot != NULL && MADI_SLOT_IS_FOR(slot, MADI_OBJ_IS_ITSELF(recv));
        madi_obj_t *slotv = is_there ? madi_obj_get_value_from_slot(recv, slot) : NULL;

        if (slotv != NULL && MADI_OBJ_IS_CALLABLE(slotv)) {
            args->func = slotv;
            func = madi_func_match(MADI_FUNC(slotv), args, recv);
        }
    }

    if (func != NULL) {
        args->receiver = recv;

        // An error goes on to whoever wanted the change
        if (call_func(self, result, func, args) == args) {
            args->caller = local;
            madi_vm_do_eval_func(self);
        }
    }

    self->current_scope = local;
    return func != NULL;
}

void madi_vm_raise_cstr(madi_vm_t *self, const char *message, ...) {
    madi_vm_leave_exec(self);

    madi_obj_t *err = madi_obj_alloc(self->t_err);
    madi_str_t *msg = MADI_STR(madi_obj_alloc(self->t_str));
    va_list ap;

    if (self->current_instr != NULL)
        madi_obj_set_slot_by_cstr(err, "instr", NULL, MADI_OBJ(self->current_instr));

    va_start(ap, message);

    for (; *message != '\0'; message++) {
        if (*message == '%') {
            message++;
            switch (*message) {
            case 's':
                vec_concat(MADI_SEQ_DATA(msg), MADI_SEQ_DATA(va_arg(ap, madi_str_t *)));
                break;
            }
        } else {
            vec_str_push(MADI_SEQ_DATA(msg), *message);
        }
    }

    va_end(ap);
    madi_obj_set_slot_by_cstr(err, "message", NULL, MADI_OBJ(msg));
    madi_vm_raise_err(self, err);
}

void madi_vm_raise_errno(madi_vm_t *self) {
    madi_obj_t *err = madi_obj_alloc(self->t_err);

    madi_obj_set_slot_by_cstr(err, "message", NULL, MADI_OBJ(madi_str_new_from_cstr(self, strerror(errno))));
    madi_vm_raise_err(self, err);
}

// For an error from a call that was started with ~, which keeps where it came from
void madi_vm_raise_from(madi_vm_t *self, madi_obj_t *err, madi_scope_t *scope) {
    self->last_err = err;
    self->err_scope = scope;
    raise_again(self);
}

void madi_vm_raise_err(madi_vm_t *self, madi_obj_t *err) {
    madi_vm_leave_exec(self);
    self->last_err = err;
    self->err_scope = self->current_scope;
    raise_again(self);
}

void madi_vm_exit(madi_vm_t *self) {
    madi_vm_free(self);
    exit(EXIT_SUCCESS);
}

// Lets the library print the error, which can show the calls that led to it
static bool report(madi_vm_t *self, madi_obj_t *err) {
    struct madi_slot *slot = madi_obj_get_slot(MADI_OBJ(self->global), MADI_OBJ(self->str_rescue));
    madi_obj_t *rescue = slot != NULL ? madi_obj_get_value_from_slot(MADI_OBJ(self->global), slot) : NULL;
    madi_func_t *func;
    madi_scope_t *args;

    if (rescue == NULL || !MADI_OBJ_IS_FUNC(rescue) || self->err_scope == NULL)
        return false;

    self->reported = err;
    self->current_scope = self->err_scope;
    self->current_scope->child = NULL;
    args = madi_scope_new(self);
    args->limit = args->promise = 0;
    madi_scope_stack_push(args, err);
    func = madi_func_match(MADI_FUNC(rescue), args, args->self);

    if (func == NULL || !MADI_OBJ_IS_LFUNC(MADI_OBJ(func)))
        return false;

    // Programs can't see this part, since it can be about the code of whoever runs them
    madi_obj_t *instr = madi_obj_get_value_by_cstr(err, "instr");

    fflush(stdout);

    if (instr != NULL && MADI_OBJ_IS_INSTR(instr) && MADI_INSTR(instr)->rsrc != NULL) {
        vec_print_to_stream(MADI_SEQ_DATA(MADI_INSTR(instr)->rsrc), stderr);
        fprintf(stderr, ":%i: ", MADI_INSTR(instr)->line);
    }

    args->func = rescue;
    call_func(self, args, func, args);
    args->return_to = NULL;
    madi_vm_do_eval_func(self);
    return true;
}

void madi_vm_abort(madi_vm_t *self, madi_obj_t *err) {
    // The report can fail too, and then the first error is still the one to show
    if (self->reported != NULL) {
        err = self->reported;
        fprintf(stderr, "The report of this error failed\n");

    } else if (err != NULL && report(self, err)) {
        madi_vm_free(self);
        exit(EXIT_FAILURE);
    }

    if (err != NULL) {
        struct madi_slot *slot = madi_obj_get_slot_from_any(err, MADI_OBJ(self->str_class));
        madi_str_t *type = MADI_STR(madi_obj_get_value_from_slot(err, slot));
        madi_obj_t *instr_obj = madi_obj_get_value_by_cstr(err, "instr");
        madi_instr_t *expr = (instr_obj != NULL && instr_obj != self->t_nil) ? MADI_INSTR(instr_obj) : NULL;
        madi_obj_t *msg_obj = madi_obj_get_value_by_cstr(err, "message");
        int i = 0;

        vec_print_to_stream(MADI_SEQ_DATA(type), stdout);

        if (expr == NULL) {
            fprintf(stdout, "\n* rsrc: (no instr)");

        } else {
            fprintf(stdout, "\n* rsrc: ");
            if (expr->rsrc != NULL)
                vec_print_to_stream(MADI_SEQ_DATA(expr->rsrc), stdout);
            else
                fprintf(stdout, "(null)");
            fprintf(stdout, "\n* line: %i", expr->line);

            while (expr->prev != NULL) {
                expr = expr->prev;
                i++;
            }

            fprintf(stdout, "\n* instruction(%i): ", i);
            madi_instr_print(expr);
        }

        fprintf(stdout, "\n* text: ");
        if (msg_obj != NULL && msg_obj != self->t_nil)
            vec_print_to_stream(MADI_SEQ_DATA(MADI_OBJ_IS_TYPE(msg_obj, self->t_str) ? MADI_STR(msg_obj)
                                                                                     : madi_check_describe(msg_obj)),
                                stdout);
        printf("\n");

    } else {
        printf("Unknown err!\n");
    }

    madi_vm_free(self);
    exit(EXIT_FAILURE);
}
