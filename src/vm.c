#include "vm.h"
#include "bool.h"
#include "char.h"
#include "charset.h"
#include "code.h"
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
#include "parser.h"
#include "rand.h"
#include "record.h"
#include "scope.h"
#include "seq.h"
#include "socket.h"
#include "str.h"
#include "task.h"
#include "vec.h"
#include <errno.h>
#include <stdarg.h>
#include <sys/resource.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

// ext map - types
void lk_vm_type_init(lk_vm_t *vm) {
    vm->t_vm = lk_obj_alloc_type(vm->t_obj, sizeof(lk_obj_t));
}

// ext map - funcs
static void exit_vm(lk_obj_t *self, lk_scope_t *local) {
    (void)local;
    lk_vm_exit(VM);
    DONE;
}

static void exit_vm_num(lk_obj_t *self, lk_scope_t *local) {
    int status = CSIZE(ARG(0));

    lk_vm_free(VM);
    exit(status);
}

static void fork_vm(lk_obj_t *self, lk_scope_t *local) {
    // What's waiting to be written would be written by both otherwise
    fflush(NULL);
    pid_t child = fork();

    if (child == -1)
        lk_vm_raise_errno(VM);

    RETURN(lk_num_new_from_int(VM, (int)child));
}

static void sleep_vm_num(lk_obj_t *self, lk_scope_t *local) {
    double seconds = CNUMBER(ARG(0));

    // Also true for something that isn't a number
    if (!(seconds >= 0))
        lk_vm_raise_cstr(VM, "Cannot sleep for less than nothing");

    // That's 68 years, and fits everywhere
    if (seconds > INT32_MAX)
        seconds = INT32_MAX;

    VM->wait_on = lk_task_new_timer(VM, seconds);
}

static void seconds_since_epoch_vm(lk_obj_t *self, lk_scope_t *local) {
    struct timeval now;

    gettimeofday(&now, NULL);
    RETURN(lk_num_new_from_double(VM, (double)now.tv_sec + now.tv_usec / 1000000.0));
}

static void seconds_west_of_utc_vm(lk_obj_t *self, lk_scope_t *local) {
    time_t raw;
    struct tm gm, l;
    long offset;

    raw = time(NULL);
    gm = *gmtime(&raw);
    l = *localtime(&raw);
    offset = l.tm_sec - gm.tm_sec;
    offset += (long)(l.tm_min - gm.tm_min) * 60;
    offset += (long)(l.tm_hour - gm.tm_hour) * 3600;

    // Local time can be a day behind or ahead
    offset += (long)(l.tm_year != gm.tm_year ? l.tm_year - gm.tm_year : l.tm_yday - gm.tm_yday) * 86400;

    RETURN(lk_num_new_from_int(VM, offset));
}

static void system_vm(lk_obj_t *self, lk_scope_t *local) {
    if (local->argc == 0)
        lk_vm_raise_cstr(VM, "Cannot run a command without a name");

    for (int i = 0; i < local->argc; i++) {
        if (!LK_OBJ_ISTYPE(ARG(i), VM->t_str))
            lk_vm_raise_cstr(VM, "A command and its arguments have to be text");
    }

    pid_t child = fork();

    if (child == -1)
        lk_vm_raise_errno(VM);

    if (child > 0) {
        int status;

        while (waitpid(child, &status, 0) == -1) {
            if (errno != EINTR)
                lk_vm_raise_errno(VM);
        }

        // The same number as in a shell when something killed the command
        RETURN(lk_num_new_from_int(VM, WIFSIGNALED(status) ? 128 + WTERMSIG(status) : WEXITSTATUS(status)));

    } else {
        int c = local->argc;
        char **args = (char **)mem_alloc(sizeof(char *) * (c + 1));

        for (int i = 0; i < c; i++) {
            args[i] = (char *)vec_str_tocstr(VEC(ARG(i)));
        }

        execvp(args[0], args);

        // Raising would go on with the program in here too, next to the one that's waiting
        fprintf(stderr, "Cannot run %s: %s\n", args[0], strerror(errno));
        _exit(127);
    }
}

static void system2_vm_str(lk_obj_t *self, lk_scope_t *local) {
    FILE *out = popen(vec_str_tocstr(VEC(ARG(0))), "r");

    if (out != NULL) {
        char ret[4096];
        char *line = fgets(ret, 4096, out);
        pclose(out);

        if (line != NULL)
            RETURN(lk_str_new_from_cstr(VM, line));
    }

    RETURN(NIL);
}

// Numbers objects from here on, and returns where it was. A program that runs inside of another one starts
// from 0 like it did on its own, and the other one goes on as if nothing happened
static void number_from_vm_num(lk_obj_t *self, lk_scope_t *local) {
    uint32_t last = VM->last_id;

    VM->last_id = (uint32_t)CSIZE(ARG(0));
    RETURN(lk_num_new_from_int(VM, last));
}

// Raises an error once a program has made about that many more objects, for one that may never end. 0 is no limit.
// Returns whether that happened since the last time, which the program could have rescued
static void object_limit_vm_num(lk_obj_t *self, lk_scope_t *local) {
    bool was_reached = VM->was_limit_reached;

    VM->was_limit_reached = false;
    VM->object_limit = CSIZE(ARG(0));

    // Compact steps count with numbers that aren't objects, so with a limit there are none, see enter_exec
    if (VM->object_limit != 0)
        lk_vm_leave_exec(VM);

    RETURN(was_reached ? TRUE : FALSE);
}

// How many there were since the start, which says how much was done. It only changes every few thousand
static void objects_made_vm(lk_obj_t *self, lk_scope_t *local) {
    RETURN(lk_num_new_from_int(VM, VM->objects_made));
}

// Tells objects apart without giving them a number, which the program would see
static void address_of_vm_obj(lk_obj_t *self, lk_scope_t *local) {
    RETURN(lk_num_new_from_double(VM, (double)(uintptr_t)ARG(0)));
}

// For the && of every object and the ones like it. An object can still have its own, which gets both sides
static void stop_early_vm_str(lk_obj_t *self, lk_scope_t *local) {
    struct lk_slot *slot = lk_obj_getslot(VM->t_obj, ARG(0));
    lk_obj_t *func = slot != NULL ? lk_obj_get_value_from_slot(VM->t_obj, slot) : NULL;

    if (func == NULL || !LK_OBJ_ISLFUNC(func) || lk_obj_is_frozen(func))
        lk_vm_raise_cstr(VM, "Only a sign in the library can stop early");

    SETOPT(LK_FUNC(func)->cf.opts, LK_FUNCOSTOPSEARLY);
    RETURN(self);
}

static void wait_vm(lk_obj_t *self, lk_scope_t *local) {
    int status;
    pid_t child = wait(&status);

    RETURN(lk_num_new_from_int(VM, (int)child));
}

void lk_vm_lib_init(lk_vm_t *vm) {
    lk_obj_t *tvm = vm->t_vm, *num = vm->t_num, *str = vm->t_str;

    lk_global_set("VirtualMachine", tvm);
    lk_obj_set_cfunc_lk(tvm, "address of", address_of_vm_obj, vm->t_obj, NULL);
    lk_obj_set_cfunc_lk(tvm, "exit", exit_vm, NULL);
    lk_obj_set_cfunc_lk(tvm, "exit", exit_vm_num, num, NULL);
    lk_obj_set_cfunc_lk(tvm, "fork", fork_vm, NULL);
    lk_obj_set_cfunc_lk(tvm, "number from", number_from_vm_num, num, NULL);
    lk_obj_set_cfunc_lk(tvm, "object limit", object_limit_vm_num, num, NULL);
    lk_obj_set_cfunc_lk(tvm, "objects made", objects_made_vm, NULL);
    lk_obj_set_cfunc_lk(tvm, "sleep", sleep_vm_num, num, NULL);
    lk_obj_set_cfunc_lk(tvm, "seconds since epoch", seconds_since_epoch_vm, NULL);
    lk_obj_set_cfunc_lk(tvm, "seconds west of utc", seconds_west_of_utc_vm, NULL);
    lk_obj_set_cfunc_lk(tvm, "stop early", stop_early_vm_str, str, NULL);
    lk_obj_set_cfunc_lk(tvm, "system", system_vm, (lk_obj_t *)-1);
    lk_obj_set_cfunc_lk(tvm, "system2", system2_vm_str, str, NULL);
    lk_obj_set_cfunc_lk(tvm, "wait", wait_vm, NULL);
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

static void make_home(lk_vm_t *vm);
static void free_home(struct lk_exec_home *home);

lk_vm_t *lk_vm_new(void) {
    lk_vm_t *self = mem_alloc(sizeof(lk_vm_t));

    self->stack_start = __builtin_frame_address(0);
    self->lookup_version = 1;
    lk_layout_init_all(self);
    self->stack_limit = get_stack_limit();

    // must be loaded before other primitive types
    lk_obj_type_init(self);
    lk_gc_type_init(self);
    lk_view_type_init(self);
    lk_vm_type_init(self);
    lk_record_type_init(self);
    lk_seq_type_init(self);
    lk_map_type_init(self);
    lk_str_type_init(self);

    // init all other primitive types
    lk_bool_type_init(self);
    lk_char_type_init(self);
    lk_charset_type_init(self);
    lk_code_type_init(self);
    lk_err_type_init(self);
    lk_cptr_type_init(self);
    lk_file_type_init(self);
    lk_dir_type_init(self);
    lk_vec_type_init(self);
    lk_num_type_init(self);
    lk_scope_type_init(self);
    lk_task_type_init(self);
    lk_mirror_type_init(self);
    lk_func_type_init(self);
    lk_instr_type_init(self);
    lk_list_type_init(self);
    lk_hold_type_init(self);
    lk_parser_type_init(self);
    lk_pipe_type_init(self);
    lk_dl_type_init(self);

    // init rest of the fields in vm
    self->global = LK_SCOPE(lk_obj_alloc(self->t_scope));
    self->currscope = self->global;
    self->core = LK_SCOPE(lk_obj_alloc(self->t_scope));
    self->core->scope = self->core;
    self->core->receiver = LK_OBJ(self->core);
    self->global->parent = LK_SCOPE(lk_obj_add_ref(LK_OBJ(self->global), LK_OBJ(self->core)));
    lk_global_set(".str.class", LK_OBJ(self->str_type = lk_str_share_name(lk_str_new_from_cstr(self, "_CLASS"))));
    lk_global_set(".str.forward",
                  LK_OBJ(self->str_forward = lk_str_share_name(lk_str_new_from_cstr(self, "_forward"))));
    lk_global_set(".str.rescue", LK_OBJ(self->str_rescue = lk_str_share_name(lk_str_new_from_cstr(self, "_rescue"))));
    lk_global_set(".str.on assign",
                  LK_OBJ(self->str_onassign = lk_str_share_name(lk_str_new_from_cstr(self, "_on_assign"))));
    lk_global_set(".str.on define",
                  LK_OBJ(self->str_ondefine = lk_str_share_name(lk_str_new_from_cstr(self, "_on_define"))));
    lk_global_set(".str.nil?", LK_OBJ(self->str_nilP = lk_str_share_name(lk_str_new_from_cstr(self, "nil?"))));
    lk_global_set(".str.to boolean",
                  LK_OBJ(self->str_to_boolean = lk_str_share_name(lk_str_new_from_cstr(self, "toBoolean"))));
    lk_global_set(".str.at", LK_OBJ(self->str_at = lk_str_share_name(lk_str_new_from_cstr(self, "at"))));
    lk_global_set(".str.slash", LK_OBJ(self->str_filesep = lk_str_share_name(lk_str_new_from_cstr(self, "/"))));
    lk_global_set(".str.lktype", LK_OBJ(self->str_lktype = lk_str_share_name(lk_str_new_from_cstr(self, "_type"))));

    // attach all funcs to primitive types
    lk_bool_lib_init(self);
    lk_char_lib_init(self);
    lk_charset_lib_init(self);
    lk_map_lib_init(self);
    lk_err_lib_init(self);
    lk_cptr_lib_init(self);
    lk_file_lib_init(self);
    lk_dir_lib_init(self);
    lk_vec_lib_init(self);
    lk_num_lib_init(self);
    lk_scope_lib_init(self);
    lk_mirror_lib_init(self);
    lk_func_lib_init(self);
    lk_gc_lib_init(self);
    lk_instr_lib_init(self);
    lk_list_lib_init(self);
    lk_obj_lib_init(self);
    lk_parser_lib_init(self);
    lk_code_lib_init(self);
    lk_pipe_lib_init(self);
    lk_str_lib_init(self);
    lk_vm_lib_init(self);
    lk_task_lib_init(self);
    lk_show_lib_init(self);
    lk_seq_lib_init(self);
    lk_dl_lib_init(self);
    lk_record_lib_init(self);
    lk_json_lib_init(self);

    // extra libs
    lk_env_ext_init(self);
    lk_rand_ext_init(self);
    lk_socket_ext_init(self);
    lk_global_set("Global", LK_OBJ(self->global));
    make_home(self);
    return self;
}

void lk_vm_free(lk_vm_t *self) {
    lk_gc_free_all(self->gc);

    for (int i = 0; i < LK_VM_NAMES; i++) {
        if (VEC_ISINIT(&self->names[i]))
            vec_fin(&self->names[i]);
    }

    vec_fin(&self->tasks);
    vec_fin(&self->ready);
    free_home(self->exec_home);
    lk_layout_free_all(self);
    mem_free(self);
}

// update
static void freeze_type(lk_obj_t *type) {
    lk_vm_t *vm = LK_VM(type);

    // Host code can keep its own lists and maps next to the types
    if (lk_obj_is_frozen(type) || (LK_OBJ_ISSCOPE(type) && type != LK_OBJ(vm->core) && type != vm->t_scope) ||
        (!LK_OBJ_OWNSVIEW(type) && (LK_OBJ_ISTYPE(type, vm->t_list) || LK_OBJ_ISTYPE(type, vm->t_map))))
        return;

    lk_obj_freeze(type);

    if (type->o.slots != NULL) {
        LK_SLOTS_EACH(type->o.slots, name, slot, {
            lk_obj_t *v = lk_obj_get_value_from_slot(type, slot);

            lk_obj_freeze(name);

            if (LK_SLOT_CHECKOPTION(slot, LK_SLOTOPTION_READONLY))
                freeze_type(v);

            else if (LK_OBJ_ISFUNC(v))
                lk_func_freeze(LK_FUNC(v));

            else if (LK_OBJ_ISTYPE(v, vm->t_str))
                lk_obj_freeze(v);
        });
    }

    if (LK_OBJ_OWNSVIEW(type) && LK_OBJ_HASPARENTS(type)) {
        VEC_EACH_PTR(LK_OBJ_PARENTS(type), i, parent, freeze_type(parent));

    } else if (lk_obj_parent(type) != NULL) {
        freeze_type(lk_obj_parent(type));
    }
}

// Worlds share the types, so none of them can change what the others see
void lk_vm_freeze_types(lk_vm_t *self) {
    if (self->is_types_frozen)
        return;

    self->is_types_frozen = true;

    LK_SLOTS_EACH(self->global->o.slots, name, slot, {
        if (LK_SLOT_CHECKOPTION(slot, LK_SLOTOPTION_READONLY))
            freeze_type(lk_obj_get_value_from_slot(LK_OBJ(self->global), slot));
    });
}

// Goes to everything that freeze_type does
static void mark_library_type(lk_obj_t *type) {
    lk_vm_t *vm = LK_VM(type);

    if (type->o.made == 0 || (LK_OBJ_ISSCOPE(type) && type != LK_OBJ(vm->core) && type != vm->t_scope) ||
        (!LK_OBJ_OWNSVIEW(type) && (LK_OBJ_ISTYPE(type, vm->t_list) || LK_OBJ_ISTYPE(type, vm->t_map))))
        return;

    type->o.made = 0;

    if (type->o.slots != NULL) {
        LK_SLOTS_EACH(type->o.slots, name, slot, {
            lk_obj_t *v = lk_obj_get_value_from_slot(type, slot);

            if (LK_SLOT_CHECKOPTION(slot, LK_SLOTOPTION_READONLY))
                mark_library_type(v);

            else if (LK_OBJ_ISFUNC(v) || LK_OBJ_ISTYPE(v, vm->t_str))
                v->o.made = 0;
        });
    }

    if (LK_OBJ_OWNSVIEW(type) && LK_OBJ_HASPARENTS(type)) {
        VEC_EACH_PTR(LK_OBJ_PARENTS(type), i, parent, mark_library_type(parent));

    } else if (lk_obj_parent(type) != NULL) {
        mark_library_type(lk_obj_parent(type));
    }
}

// Parts of the library that were loaded later belong to everyone too, so files can't change them
void lk_vm_mark_library(lk_vm_t *self) {
    LK_SLOTS_EACH(self->global->o.slots, name, slot, {
        lk_obj_t *v = lk_obj_get_value_from_slot(LK_OBJ(self->global), slot);

        if (LK_SLOT_CHECKOPTION(slot, LK_SLOTOPTION_READONLY))
            mark_library_type(v);

        else if (LK_OBJ_ISFUNC(v))
            v->o.made = 0;
    });
}

// eval
static void set_name(lk_instr_t *instr, const char *name) {
    instr->v = lk_obj_add_ref(LK_OBJ(instr), LK_OBJ(lk_str_new_from_cstr(LK_VM(instr), name)));
}

// The first line of a file can say what it needs, which isn't something to run. Whoever loaded the file looked at that
// already, unless it became a part of another one with include
static lk_instr_t *read_more(lk_scope_t *self, lk_parser_t *parser) {
    lk_instr_t *first = lk_parser_getmore(parser);
    lk_vm_t *vm = LK_VM(self);
    lk_obj_t *owner = NULL;

    if (first == NULL || first->type != LK_INSTRTYPE_SCOPEMSG || vec_str_cmp_cstr(VEC(first->v), "needs") != 0) {
        parser->is_start = false;
        return first;
    }

    lk_obj_find_slot(LK_OBJ(self->scope), first->v, true, &owner);
    lk_list_t *needs = NULL;

    // A program can have a function with that name
    if (owner == LK_OBJ(vm->global) || owner == LK_OBJ(self->world))
        needs = lk_code_read_needs(first);

    if (needs == NULL)
        return first;

    // Before anything looks for the names
    if (!parser->is_start) {
        vm->currinstr = first;
        lk_vm_raise_cstr(vm, "needs has to be the first thing in a file");
    }

    parser->is_start = false;

    if (self->world != NULL) {
        VEC_EACH_PTR(VEC(needs), i, name, {
            if (lk_obj_find_slot(LK_OBJ(self->scope), name, true, &owner) == NULL) {
                vm->currinstr = first;
                lk_vm_raise_cstr(vm, "This needs %s, so whatever includes it has to ask for that with needs too", name);
            }
        });

        while (first->type != LK_INSTRTYPE_MORE)
            first = first->next;

        return first;
    }

    // Programs and what they include can use everything, but libraries that nobody used yet still have to be loaded.
    // Runs _load_needs('Web', Nil) instead, with Nil for what's there already
    set_name(first, "_load_needs");

    for (lk_instr_t *arg = LK_INSTR(first->next->v); arg != NULL; arg = arg->next) {
        if (arg->type != LK_INSTRTYPE_SCOPEMSG)
            continue;

        if (lk_obj_find_slot(LK_OBJ(self->scope), arg->v, true, &owner) == NULL)
            arg->type = LK_INSTRTYPE_STRING;
        else
            set_name(arg, "Nil");
    }

    return first;
}

static lk_scope_t *eval(lk_vm_t *self, lk_str_t *code, lk_scope_t *world) {
    lk_parser_t *p = lk_parser_new(self);
    lk_instr_t *func = lk_parser_parse(p, code);

    p->is_start = true;
    lk_scope_t *fr = lk_scope_new(self);

    // Functions in the code keep its scope, so what's around it can't be the call to include, which is
    // recycled for the next call. Use the scope that made the call instead
    if (fr->parent->caller != NULL)
        fr->parent = fr->parent->caller->scope != NULL ? fr->parent->caller->scope : fr->parent->caller;

    lk_obj_add_ref(LK_OBJ(fr), LK_OBJ(fr->parent));
    fr->first = fr->next = func;
    fr->returnto = NULL;

    // It sees nothing of who loaded it
    if (world != NULL) {
        fr->parent = fr->world = LK_SCOPE(lk_obj_add_ref(LK_OBJ(fr), LK_OBJ(world)));
        fr->self = NULL;
        fr->origin = LK_ORIGIN_PROGRAM;
        fr->limit = fr->promise > 0 ? fr->promise : 1;
    }

    else if (self->is_loading)
        fr->origin = LK_ORIGIN_BASICS;

    // What the basics load can't depend on who needed it first
    else if (fr->origin != LK_ORIGIN_PROGRAM) {
        fr->origin = LK_ORIGIN_LIBRARY;
        fr->limit = fr->promise = 0;
    }

    lk_vm_do_eval_func(self);
    return fr;
}

static lk_scope_t *eval_file(lk_vm_t *self, const char *file, const char *base, lk_scope_t *world) {
    lk_str_t *filename = lk_str_new_from_cstr(self, file);

    if (base != NULL && file[0] != '/') {
        lk_str_t *root = lk_str_new_from_cstr(self, base);
        int pslen = VEC_COUNT(VEC(self->str_filesep));
        int pos = vec_find_vec(VEC(root), VEC(self->str_filesep), 0);

        if (pos >= 0) {
            lk_str_t *orig = filename;

            root = lk_str_new_from_darray(self, VEC(root));
            pos += pslen;

            for (int i; (i = vec_find_vec(VEC(root), VEC(self->str_filesep), pos)) > 0;)
                pos = i + pslen;

            vec_slice(VEC(root), 0, pos);
            vec_resize_item(VEC(root), VEC(orig));
            vec_concat(VEC(root), VEC(orig));
            filename = root;
        }
    }

    {
        lk_scope_t *fr;
        struct lk_rsrcchain rsrc;
        FILE *stream;
        const char *cfilename = vec_str_tocstr(VEC(filename));

        rsrc.isstr = 0;
        rsrc.rsrc = filename;
        rsrc.prev = self->rsrc;
        self->rsrc = &rsrc;
        stream = fopen(cfilename, "r");

        if (stream != NULL) {
            vec_t *src = vec_str_alloc_from_file(stream);

            fclose(stream);

            if (src != NULL) {
                fr = eval(self, lk_str_new_from_read(self, src), world);
                self->rsrc = self->rsrc->prev;
                return fr;

            } else {
                self->rsrc = self->rsrc->prev;
                lk_vm_raise_cstr(self, "Cannot read from file named %s", filename);
            }

        } else {
            self->rsrc = self->rsrc->prev;
            lk_vm_raise_cstr(self, "Cannot open file named %s", filename);
        }
    }
}

lk_scope_t *lk_vm_eval_file(lk_vm_t *self, const char *file, const char *base) {
    return eval_file(self, file, base, NULL);
}

// The world is all that the code in the file can use
lk_scope_t *lk_vm_eval_file_in(lk_vm_t *self, const char *file, lk_scope_t *world) {
    return eval_file(self, file, NULL, world);
}

// For Init.madi
void lk_vm_eval_basics(lk_vm_t *self, const char *file) {
    self->is_loading = true;
    lk_vm_eval_file(self, file, "");
    self->is_loading = false;
    self->moment = 1;
}

lk_scope_t *lk_vm_eval_str(lk_vm_t *self, const char *code) {
    lk_scope_t *fr;
    struct lk_rsrcchain rsrc;

    rsrc.isstr = 1;
    rsrc.rsrc = lk_str_new_from_cstr(self, code);
    rsrc.prev = self->rsrc;
    self->rsrc = &rsrc;
    fr = eval(self, rsrc.rsrc, NULL);
    self->rsrc = self->rsrc->prev;
    return fr;
}

/* dispatch a C function call with up to 5 arguments.
   argc must be set on args before calling. */
static void call_cfunc(lk_vm_t *vm, lk_scope_t *self, lk_cfunc_t *cf, lk_scope_t *args) {
    lk_obj_t *recv = args->receiver;
    int argc = args->argc;

    // import and @ can bring it to an object of another type
    if (cf->native != NULL && !lk_obj_has_data_of(recv, cf->native))
        lk_vm_raise_cstr(vm, "%s doesn't have the data that this needs", lk_check_describe(recv));

#define A(i) LK_OBJ(VEC_ATPTR(&args->stack, (i)))

    if (cf->cc == LK_CFUNC_CC_CVOID) {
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

        lk_scope_stack_push(args->returnto, recv);

    } else if (cf->cc == LK_CFUNC_CC_CRETURN) {
        lk_obj_t *result;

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

        if (cf->cfunc.r1 == (lk_cfunc_r1_t *)lk_list_at_num || cf->cfunc.r1 == (lk_cfunc_r1_t *)lk_map_at)
            lk_scope_set_last_read(args->returnto, recv, A(0), result, true);

        lk_scope_stack_push(args->returnto, result);

    } else {
        cf->cfunc.lk(recv, args);
    }

#undef A
    vm->currscope = self;
}

// Starts a call, whose arguments are on the stack of args. Returns the scope that goes on: the new one for code in
// Madi, and the one that made the call for a function in C, which is done by then
static inline lk_scope_t *call_func(lk_vm_t *vm, lk_scope_t *self, lk_func_t *func, lk_scope_t *args) {
    args->argc = VEC_ISINIT(&args->stack) ? VEC_COUNT(&args->stack) : 0;

    if (func->cf.bound != NULL)
        args->receiver = func->cf.bound;

    if (LK_OBJ_ISCFUNC(LK_OBJ(func))) {
        call_cfunc(vm, self, LK_CFUNC(func), args);

        if (vm->go_on != NULL) {
            lk_scope_t *next = vm->go_on;

            vm->go_on = NULL;
            return vm->currscope = next;
        }

        if (vm->is_switching) {
            vm->is_switching = false;
            return lk_task_next(vm);
        }

        if (vm->wait_on != NULL) {
            lk_task_t *on = vm->wait_on;

            vm->wait_on = NULL;
            return lk_task_pause(vm, self, NULL, on);
        }

        // Always true unless lk_obj_set_cfunc_result says something else than what the function does
        assert(func->cf.result == NULL || lk_func_is_match(lk_scope_stack_peek(self), func->cf.result));
        return self;
    }

    lk_lfunc_t *code = LK_LFUNC(func);

    args->parent = code->scope;
    args->world = code->scope->world;
    args->self = LK_OBJ_ISSCOPE(args->receiver) ? code->scope->self : args->receiver;
    args->first = args->next = code->first;
    args->result = code->cf.result;
    lk_scope_enter(args, code->scope, func);
    return args;
}

// Returns the name of the function that can stand in for the message, or NULL
static lk_str_t *get_hook(lk_vm_t *vm, lk_instr_t *msg, lk_scope_t *args) {
    int length = VEC_COUNT(VEC(msg->v));
    enum lk_namekind kind = lk_instr_get_name_kind(msg);

    if (kind == LK_NAMEKIND_ASSIGN)
        return vm->str_onassign;

    // With a type, which := only has if there are three
    if (kind == LK_NAMEKIND_DEFINE && VEC_COUNT(&args->stack) == length + 1)
        return vm->str_ondefine;

    return NULL;
}

void lk_vm_check_stack(lk_vm_t *self) {
    ptrdiff_t used = self->stack_start - (char *)__builtin_frame_address(0);

    if (used > (ptrdiff_t)self->stack_limit)
        lk_vm_raise_cstr(self, "Too many things inside of each other");
}

static void check_stack_for_call(lk_vm_t *vm) {
    lk_scope_t *volatile inside = vm->currscope; // Errors jump out of here

    // The call that got here is where to look for a rescue
    vm->currscope = inside->caller;
    lk_vm_check_stack(vm);
    vm->currscope = inside;
}

// Unlike lk_vm_raise_err this keeps where the error came from
static noreturn void raise_again(lk_vm_t *self) {
    if (self->rescue == NULL)
        lk_vm_abort(self, self->lasterr);

    longjmp(self->rescue->buf, 1);
}

// Without arguments a slot with a function is called too, except to add a case to it with +=
static bool is_called_without_arguments(lk_scope_t *self, struct lk_slot *slot) {
    lk_instr_t *next = self->next;

    return LK_SLOT_CHECKOPTION(slot, LK_SLOTOPTION_AUTOSEND) &&
           (next == NULL || next->type != LK_INSTRTYPE_APPLYMSG || lk_instr_get_name_kind(next) != LK_NAMEKIND_ADD);
}

// For math with something built in that's clearly no number. The += of x + 1 is called on a copy of x, so
// this leaves out the =
static void raise_not_a_number(lk_vm_t *vm, lk_obj_t *recv, lk_str_t *name) {
    static const char *const signs[] = {"+", "-", "*", "/", "//"};
    bool is_joined = LK_OBJ_ISTYPE(recv, vm->t_str) || LK_OBJ_ISTYPE(recv, vm->t_list);
    bool is_known = is_joined || recv == vm->t_nil || recv == vm->t_true || recv == vm->t_false;

    if (!is_known)
        return;

    for (size_t i = 0; i < sizeof(signs) / sizeof(*signs); i++) {
        char step[4];

        snprintf(step, sizeof(step), "%s=", signs[i]);

        if (vec_str_cmp_cstr(VEC(name), signs[i]) != 0 && vec_str_cmp_cstr(VEC(name), step) != 0)
            continue;

        lk_str_t *sign = lk_str_new_from_cstr(vm, signs[i]);

        lk_vm_raise_cstr(vm,
                         is_joined && i == 0 ? "%s is for numbers, not %s. Use ++ to join"
                                             : "%s is for numbers, not %s",
                         sign,
                         lk_check_describe(recv));
    }
}

static noreturn void raise_not_found(lk_vm_t *vm, lk_obj_t *recv, lk_str_t *name, bool is_bare) {
    if (LK_OBJ_ISINSTANCE(recv))
        lk_record_raise_no_field(recv, name);

    raise_not_a_number(vm, recv, name);

    if (recv == vm->t_nil)
        lk_vm_raise_cstr(vm, "Nil has no %s", name);

    lk_vm_raise_cstr(vm, is_bare ? "Unknown word %s" : "Cannot find slot named %s", name);
}

// Calls a function that didn't come from a slot, like in { x | x * 2 }(4) and callbacks.at(0)(4)
static lk_scope_t *call_value(lk_vm_t *vm, lk_scope_t *self, lk_obj_t *func, lk_scope_t *args) {
    lk_obj_t *recv = LK_OBJ(self->scope);
    lk_func_t *match = lk_func_match(LK_FUNC(func), args, recv);

    if (match == NULL)
        lk_func_raise_mismatch(LK_FUNC(func), args, lk_str_new_from_cstr(vm, "the function"));

    args->type = LK_SCOPETYPE_RETURN;
    args->scope = args;
    args->receiver = recv;
    args->func = func;
    args->is_bare = true;
    lk_scope_set_last_call(self, recv, NULL, args);
    return call_func(vm, self, match, args);
}

// cart.items(1) is an item of what items gives, if that takes no arguments. Whoever asks doesn't need to know whether
// items is a list or a function. A block isn't an item, and nothing with a ! is only there to give something
static bool is_item_of_result(lk_func_t *func, lk_scope_t *args, lk_str_t *name) {
    uint32_t first = vec_str_get(VEC(name), 0);

    if (LK_OBJ_ISGFUNC(LK_OBJ(func)) || func->cf.maxargc != 0 || !VEC_ISINIT(&args->stack) ||
        VEC_COUNT(&args->stack) == 0 || vec_str_get(VEC(name), -1) == '!' ||
        !(first == '_' || (first >= 'a' && first <= 'z') || (first >= 'A' && first <= 'Z')))
        return false;

    VEC_EACH_PTR(&args->stack, i, arg, if (LK_OBJ_ISFUNC(LK_OBJ(arg))) return false);
    return true;
}

// The arguments wait for what the call gives
static lk_scope_t *
call_for_item(lk_vm_t *vm, lk_scope_t *self, lk_obj_t *recv, lk_func_t *func, lk_scope_t *args, bool is_bare) {
    args->type = LK_SCOPETYPE_ITEM;
    vm->currscope = args;

    lk_scope_t *call = lk_scope_new(vm);

    // Whoever asks for the caller wants the one with the name. C gives its result to the caller too
    if (!LK_OBJ_ISCFUNC(LK_OBJ(func)))
        call->caller = self;

    call->receiver = recv;
    call->func = LK_OBJ(func);
    call->is_bare = is_bare;
    return call_func(vm, args, func, call);
}

static lk_scope_t *send(lk_vm_t *vm, lk_scope_t *self, lk_scope_t *args);

static bool has_call(lk_scope_t *args) {
    if (args != NULL && VEC_ISINIT(&args->stack))
        VEC_EACH_PTR(&args->stack, i, v, if (lk_task_of(LK_OBJ(v)) != NULL) return true);

    return false;
}

static bool is_one_of(lk_str_t *name, const char **names) {
    for (; *names != NULL; names++) {
        if (vec_str_cmp_cstr(VEC(name), *names) == 0)
            return true;
    }

    return false;
}

static bool is_plain_word(lk_str_t *name) {
    static const char *names[] = {"cancel", "done?", "_id", NULL};
    return is_one_of(name, names);
}

// What only keeps a value can keep one that isn't there yet
static bool is_keeping(lk_str_t *name) {
    static const char *names[] = {
        ":=", "=", "push!", "insert!", "set!", "unshift!", "return", "finish!", "_set_slot", "~=", "take_over", NULL};
    return is_one_of(name, names);
}

// If the code has @name anywhere
static bool gets_name(lk_instr_t *instr, lk_str_t *name) {
    for (; instr != NULL; instr = instr->next) {
        if (instr->type == LK_INSTRTYPE_SCOPEMSG && CHKOPT(instr->opts, LK_INSTROISGET) &&
            VEC_EQ(VEC(instr->v), VEC(name)))
            return true;

        if ((instr->type == LK_INSTRTYPE_APPLY || instr->type == LK_INSTRTYPE_LIST) &&
            gets_name(LK_INSTR(instr->v), name))
            return true;

        if (instr->type == LK_INSTRTYPE_FUNC && gets_name(LK_LFUNC(instr->v)->first, name))
            return true;
    }

    return false;
}

// If the argument at that place has to be there before the call. Any case with a type there needs it to pick one, and C
// needs it unless it only keeps it. Without a type, a function in Madi gets the call as it is
static bool is_needed(lk_func_t *func, lk_str_t *name, lk_obj_t *recv, lk_scope_t *args, int at) {
    lk_vm_t *vm = LK_VM(args);
    int argc = VEC_COUNT(&args->stack);

    if (LK_OBJ_ISGFUNC(LK_OBJ(func))) {
        VEC_EACH_PTR(LK_GFUNC(func)->funcs, i, f, if (is_needed(f, name, recv, args, at)) return true);
        return false;
    }

    if (argc < func->cf.minargc || argc > func->cf.maxargc)
        return false;

    // A list that knows its type checks what it gets
    if (is_keeping(name) && lk_hold_of(recv) != NULL)
        return true;

    vec_t *sigs = func->cf.sigs;
    lk_sig_t *sig = sigs != NULL && at < VEC_COUNT(sigs) ? VEC_ATPTR(sigs, at) : NULL;

    if (sig != NULL && (sig->parts != NULL || (sig->check != NULL && sig->check != vm->t_obj)))
        return true;

    // Code that never asks for the call itself would wait in the middle, where others could change things. A name like
    // args... has a list
    if (!LK_OBJ_ISCFUNC(LK_OBJ(func)))
        return sig != NULL && sig->name != NULL && !gets_name(LK_LFUNC(func)->first, sig->name);

    // The key of a map
    if (!is_keeping(name) || (vec_str_cmp_cstr(VEC(name), "set!") == 0 && at < argc - 1))
        return true;

    // A field of a record is a value, and a name waits and checks when it's read
    if (vec_str_cmp_cstr(VEC(name), "=") == 0 && at == 1 && LK_OBJ_ISINSTANCE(recv)) {
        struct lk_slot *slot = lk_obj_getslot(recv, VEC_ATPTR(&args->stack, 0));
        return slot != NULL && slot->check != vm->t_obj;
    }

    return false;
}

static lk_scope_t *
send_later(lk_vm_t *vm, lk_scope_t *self, lk_scope_t *args, lk_obj_t *recv, lk_instr_t *msg, lk_task_t *on) {
    if (on->state == LK_TASK_FAILED)
        lk_vm_raise_from(vm, on->value, on->errscope);

    lk_scope_stack_push(self, recv);

    if (msg != NULL)
        lk_scope_stack_push(self, LK_OBJ(msg));

    // Without arguments there's nothing to keep, but it still has to be sent again
    if (args == NULL) {
        args = lk_scope_new(vm);
        args->type = LK_SCOPETYPE_LIST;
    }

    return lk_task_pause(vm, self, args, on);
}

lk_scope_t *lk_vm_send_again(lk_vm_t *vm, lk_scope_t *self, lk_scope_t *args) {
    if (args->type == LK_SCOPETYPE_LIST)
        return send(vm, self, NULL);

    vm->currscope = args;
    return send(vm, self, args);
}

// The value of a call that's done, or NULL if it still has to be waited for
static lk_obj_t *get_done(lk_vm_t *vm, lk_task_t *t) {
    if (t->state == LK_TASK_CANCELLED)
        lk_vm_raise_cstr(vm, "Cannot wait for a call that was cancelled");

    if (t->state == LK_TASK_FAILED) {
        lk_task_see(vm, t);
        lk_vm_raise_from(vm, t->value, t->errscope);
    }

    return t->state == LK_TASK_DONE ? t->value : NULL;
}

// If a list that knows its type gets more than one item at once, or lists that have to fit too
static bool is_adding_lists(lk_str_t *name, lk_obj_t *recv, int argc) {
    lk_hold_t *hold = lk_hold_of(recv);

    if (hold == NULL)
        return false;

    if (vec_str_cmp_cstr(VEC(name), "++=") == 0 || (argc == 3 && vec_str_cmp_cstr(VEC(name), "set!") == 0))
        return true;

    if (is_keeping(name))
        for (; hold != NULL; hold = hold->next) {
            if (lk_check_has_part(hold->item))
                return true;
        }

    return false;
}

// Like JSON.write, or prices : list_of(Number) = ...
static bool is_looking_inside(lk_str_t *name, lk_obj_t *recv, lk_scope_t *args) {
    if (args == NULL || !VEC_ISINIT(&args->stack))
        return false;

    if (is_adding_lists(name, recv, VEC_COUNT(&args->stack)))
        return true;

    if (VEC_COUNT(&args->stack) == 2 && vec_str_cmp_cstr(VEC(name), "=") == 0) {
        struct lk_slot *slot = lk_obj_getslot(recv, VEC_ATPTR(&args->stack, 0));
        return slot != NULL && lk_check_has_part(slot->check);
    }

    return vec_str_cmp_cstr(VEC(name), "_write") == 0 ||
           (VEC_COUNT(&args->stack) == 3 && vec_str_cmp_cstr(VEC(name), ":=") == 0 &&
            lk_check_has_part(VEC_ATPTR(&args->stack, 1)));
}

// If a call in a list has to be done as well, since C looks at all of it at once
static bool is_needed_inside(lk_func_t *func, lk_str_t *name, lk_obj_t *recv, lk_scope_t *args, int at) {
    if (LK_OBJ_ISGFUNC(LK_OBJ(func))) {
        VEC_EACH_PTR(LK_GFUNC(func)->funcs, i, f, if (is_needed_inside(f, name, recv, args, at)) return true);
        return false;
    }

    vec_t *sigs = func->cf.sigs;
    lk_sig_t *sig = sigs != NULL && at < VEC_COUNT(sigs) ? VEC_ATPTR(sigs, at) : NULL;

    if ((sig != NULL && lk_check_has_part(sig->check)) || is_adding_lists(name, recv, VEC_COUNT(&args->stack)))
        return true;

    return LK_OBJ_ISCFUNC(LK_OBJ(func)) && is_looking_inside(name, recv, args);
}

// Puts in the values of the arguments that have to be there. Returns the first one to wait for, or NULL
static lk_task_t *put_in_values(lk_vm_t *vm, lk_func_t *func, lk_str_t *name, lk_obj_t *recv, lk_scope_t *args) {
    if (!VEC_ISINIT(&args->stack))
        return NULL;

    VEC_EACH_PTR(&args->stack, i, v, {
        lk_task_t *t = lk_task_of(LK_OBJ(v));

        if (t != NULL && is_needed(func, name, recv, args, i)) {
            lk_obj_t *value = get_done(vm, t);

            if (value == NULL)
                return t;

            vec_ptr_set(&args->stack, i, value);
            lk_obj_add_ref(LK_OBJ(args), value);
        }

        if (!is_needed_inside(func, name, recv, args, i))
            continue;

        t = lk_task_find_inside(VEC_ATPTR(&args->stack, i));

        if (t != NULL && get_done(vm, t) == NULL)
            return t;
    });
    return NULL;
}

static lk_scope_t *start_call(lk_vm_t *vm,
                              lk_scope_t *self,
                              lk_scope_t *args,
                              lk_obj_t *recv,
                              lk_obj_t *slotv,
                              lk_func_t *func,
                              lk_str_t *name,
                              bool is_bare) {
    args->type = LK_SCOPETYPE_RETURN;
    args->scope = args;
    args->receiver = recv;
    args->func = slotv;
    args->is_bare = is_bare;
    lk_scope_set_last_call(self, recv, name, args);
    return call_func(vm, self, func, args);
}

// Looks in the scope and everything around it, and then in what every scope has
static struct lk_slot *find_place(lk_scope_t *scope, lk_instr_t *msg, lk_obj_t **owner) {
    lk_vm_t *vm = LK_VM(scope);
    uint32_t hash = lk_instr_get_name_hash(msg);
    lk_layout_t *root = vm->no_layout;

    msg->place.depth = 0;
    msg->place.version = vm->lookup_version;

    for (int depth = 0; scope->parent != NULL; scope = scope->parent, depth++) {
        lk_slots_t *slots = scope->o.slots;
        lk_layout_t *layout = slots != NULL ? slots->layout : root;
        int at = lk_layout_find(layout, msg->v, hash);

        if (layout->is_own)
            layout->is_watched = true;

        if (depth < LK_PLACE_DEPTH)
            msg->place.at[depth] = layout;

        if (at >= 0) {
            if (depth < LK_PLACE_DEPTH) {
                msg->place.depth = depth + 1;
                msg->place.index = at;
                msg->place.is_outside = false;
            }

            *owner = LK_OBJ(scope);
            return &slots->items[at];
        }

        if (scope->parent->parent == NULL && depth < LK_PLACE_DEPTH) {
            msg->place.depth = depth + 1;
            msg->place.is_outside = true;
        }
    }

    return lk_obj_find_cached(LK_OBJ(scope), msg, owner);
}

static inline struct lk_slot *find_variable(lk_scope_t *scope, lk_instr_t *msg, lk_obj_t **owner) {
    int depth = msg->place.depth;
    lk_scope_t *at = scope;

    if (depth > 0) {
        lk_layout_t *root = LK_VM(scope)->no_layout;

        for (int i = 0;; i++, at = at->parent) {
            lk_slots_t *slots = at->o.slots;
            lk_layout_t *layout = slots != NULL ? slots->layout : root;

            if (at->parent == NULL || layout != msg->place.at[i] ||
                (layout->is_own && msg->place.version != LK_VM(scope)->lookup_version))
                break;

            if (i + 1 < depth)
                continue;

            if (msg->place.is_outside)
                return at->parent->parent == NULL ? lk_obj_find_cached(LK_OBJ(at->parent), msg, owner)
                                                  : find_place(scope, msg, owner);

            if (layout->is_own && !lk_layout_is_name_at(layout, msg->place.index, msg->v))
                break;

            *owner = LK_OBJ(at);
            return &slots->items[msg->place.index];
        }
    }

    return find_place(scope, msg, owner);
}

static inline bool is_plain_num(lk_vm_t *vm, lk_obj_t *v) {
    return v->o.view == vm->t_int->o.view || v->o.view == vm->t_float->o.view;
}

// Values that only have what their type has. The types share their views, but they have slots
static inline bool is_plain(lk_vm_t *vm, lk_obj_t *v) {
    return v->o.slots == NULL && (is_plain_num(vm, v) || v->o.view == vm->t_str->o.view ||
                                  v->o.view == vm->t_list->o.view || v->o.view == vm->t_char->o.view);
}

// Finds functions that only compare in two steps. That's how <= is written, as { other | SELF > other .>not? }, and <
// for text, as { other | (SELF <=> other) < 0 }. Returns the first message of the two, or NULL if it does anything else
static lk_instr_t *get_steps(lk_lfunc_t *func) {
    if (func->is_steps_known)
        return func->steps;

    lk_sig_t *sig = func->cf.maxargc == 1 && func->cf.minargc == 1 ? VEC_ATPTR(func->cf.sigs, 0) : NULL;
    lk_instr_t *self = func->first, *first = self != NULL ? self->next : NULL;
    lk_instr_t *arg = first != NULL ? lk_instr_get_only_arg(first) : NULL,
               *second = arg != NULL ? first->next->next : NULL;

    func->is_steps_known = true;

    if (second == NULL || second->type != LK_INSTRTYPE_APPLYMSG || first->type != LK_INSTRTYPE_APPLYMSG ||
        self->type != LK_INSTRTYPE_SCOPEMSG || self->opts & (LK_INSTROHASMSGARGS | LK_INSTROISGET) ||
        vec_str_cmp_cstr(VEC(self->v), "SELF") != 0)
        return NULL;

    if (sig == NULL || sig->name == NULL || sig->isself || sig->parts != NULL || arg->type != LK_INSTRTYPE_SCOPEMSG ||
        !VEC_EQ(VEC(arg->v), VEC(sig->name)))
        return NULL;

    if (CHKOPT(second->opts, LK_INSTROHASMSGARGS)) {
        lk_instr_t *number = lk_instr_get_only_arg(second);

        if (number == NULL || number->type != LK_INSTRTYPE_NUMBER || second->next->next != NULL)
            return NULL;

    } else if (second->next != NULL || vec_str_cmp_cstr(VEC(second->v), "not?") != 0) {
        return NULL;
    }

    return func->steps = first;
}

// Returns the function that a plain value has for the message, or NULL
static inline lk_obj_t *get_basic(lk_obj_t *self, lk_instr_t *msg) {
    lk_obj_t *owner;
    struct lk_slot *slot = lk_obj_find_cached(self, msg, &owner);
    lk_obj_t *func = slot != NULL ? lk_obj_get_value_from_slot(self, slot) : NULL;

    if (func == NULL || !LK_OBJ_ISCALLABLE(func))
        return NULL;

    // The first one is the most specific, so it's the one that takes something of the same type
    if (LK_OBJ_ISGFUNC(func))
        func = VEC_ATPTR(LK_GFUNC(func)->funcs, 0);

    return LK_FUNC(func)->cf.bound == NULL ? func : NULL;
}

// Returns true if it could work it out. The result is either a new number or an object
static inline bool calc(lk_vm_t *vm, enum lk_basic op, lk_obj_t *left, lk_obj_t *right, num_t *num, lk_obj_t **res) {
    lk_view_t *view = left->o.view;

    if (!is_plain_num(vm, left)) {
        if (op == LK_BASIC_NONE)
            return false;

        if (op == LK_BASIC_AT && right->o.view == vm->t_int->o.view) {
            int64_t at = LK_NUMBER(right)->data.i;
            int length = lk_seq_size(RAW_VEC(left));

            if (at < INT_MIN || at > INT_MAX)
                return false;

            if (at < 0)
                at += length;

            if (at < 0 || at >= length)
                *res = vm->t_nil;

            else if (view == vm->t_list->o.view)
                *res = lk_list_at_num(LK_LIST(left), LK_NUMBER(right));

            else {
                uint32_t c = 0;

                text_get(VEC(left), (int)at, &c);
                *res = LK_OBJ(lk_char_new(vm, c));
            }

            return true;
        }

        if ((op != LK_BASIC_EQ && op != LK_BASIC_CMP) || right->o.view != view || view == vm->t_list->o.view)
            return false;

        if (op == LK_BASIC_CMP) {
            int cmp = view == vm->t_str->o.view ? vec_cmp(VEC(left), VEC(right)) : (int)CHAR(left) - (int)CHAR(right);

            *num = num_from_int((cmp > 0) - (cmp < 0));
            return true;
        }

        bool is_equal = view == vm->t_str->o.view ? VEC_EQ(VEC(left), VEC(right)) : CHAR(left) == CHAR(right);

        *res = is_equal ? vm->t_true : vm->t_false;
        return true;
    }

    if (!is_plain_num(vm, right))
        return false;

    num_t a = LK_NUMBER(left)->data, b = LK_NUMBER(right)->data;

    switch (op) {
    case LK_BASIC_ADD:
        return num_add(a, b, num);
    case LK_BASIC_SUBTRACT:
        return num_subtract(a, b, num);
    case LK_BASIC_MULTIPLY:
        return num_multiply(a, b, num);
    case LK_BASIC_DIVIDE:
        return num_to_double(b) != 0 && num_divide(a, b, num);
    case LK_BASIC_FLOOR_DIVIDE:
        return num_to_double(b) != 0 && num_floor_divide(a, b, num);
    case LK_BASIC_MOD:
        return num_to_double(b) != 0 && num_mod(a, b, num);
    case LK_BASIC_EQ:
        *res = num_cmp(a, b) == 0 ? vm->t_true : vm->t_false;
        return true;
    case LK_BASIC_LT:
        *res = num_cmp(a, b) == -1 ? vm->t_true : vm->t_false;
        return true;
    case LK_BASIC_GT:
        *res = num_cmp(a, b) == 1 ? vm->t_true : vm->t_false;
        return true;
    case LK_BASIC_CMP: {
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
static bool update_quickly(lk_scope_t *self, lk_instr_t *msg, lk_obj_t *v) {
    lk_obj_t *place = self->last_read.owner;

    if (self->last_read.update != msg || self->last_read.is_call || self->last_read.is_item)
        return false;

    struct lk_slot *slot = lk_obj_getslot(place, self->last_read.key);

    if (slot == NULL || lk_obj_is_frozen(place) || lk_obj_is_out_of_reach(place) ||
        LK_SLOT_CHECKOPTION(slot, LK_SLOTOPTION_READONLY) || !lk_check_fits(v, slot->check))
        return false;

    // Another call may have changed it while the right side waited
    if (self->last_read.switches != LK_VM(self)->switches &&
        lk_task_get_value(lk_obj_get_value_from_slot(place, slot)) != lk_task_get_value(self->last_read.value))
        return false;

    lk_obj_set_value_on_slot(place, slot, v);
    return true;
}

static lk_obj_t *do_steps(lk_vm_t *vm, lk_lfunc_t *func, lk_obj_t *left, lk_obj_t *right, int depth);

static bool
do_step(lk_vm_t *vm, lk_instr_t *msg, lk_obj_t *left, lk_obj_t *right, num_t *num, lk_obj_t **result, int depth) {
    lk_obj_t *func = get_basic(left, msg);

    // Like == inside of !=, which is again one of these for texts
    if (func != NULL && LK_OBJ_ISLFUNC(func) && depth < 2) {
        *result = do_steps(vm, LK_LFUNC(func), left, right, depth + 1);
        return *result != NULL;
    }

    return func != NULL && LK_OBJ_ISCFUNC(func) && !LK_CFUNC(func)->is_update &&
           calc(vm, LK_CFUNC(func)->basic, left, right, num, result);
}

static lk_obj_t *do_steps(lk_vm_t *vm, lk_lfunc_t *func, lk_obj_t *left, lk_obj_t *right, int depth) {
    lk_instr_t *first = get_steps(func), *second = first != NULL ? first->next->next : NULL;
    lk_obj_t *result = NULL, *owner;
    num_t num;

    // Something else can be called with the same name inside, since the caller already said that it's a plain value
    if (first == NULL || !lk_sig_is_match(VEC_ATPTR(func->cf.sigs, 0), right) ||
        !do_step(vm, first, left, right, &num, &result, depth))
        return NULL;

    if (CHKOPT(second->opts, LK_INSTROHASMSGARGS)) {
        // Only the numbers from <=> are compared to one
        if (result != NULL)
            return NULL;

        lk_num_t between = {.o = LK_NUMBER(LK_INSTR(second->next->v)->v)->o, .data = num};

        between.o.view = (num.type == NUM_TYPE_INT ? vm->t_int : vm->t_float)->o.view;

        if (!do_step(vm, second, LK_OBJ(&between), LK_INSTR(second->next->v)->v, &num, &result, depth))
            return NULL;

    } else {
        struct lk_slot *slot = result != NULL ? lk_obj_find_cached(result, second, &owner) : NULL;
        result = slot != NULL ? lk_obj_get_value_from_slot(result, slot) : NULL;
    }

    if ((result != vm->t_true && result != vm->t_false) ||
        (func->cf.result != NULL && !lk_func_is_match(result, func->cf.result)))
        return NULL;

    return result;
}

// Most of what programs do is math and comparing plain values. This returns the same as calling the function, but
// without making a scope for it. Returns NULL without having changed anything if that has to do it, also for every
// error
static lk_obj_t *
do_basic(lk_vm_t *vm, lk_scope_t *self, lk_instr_t *msg, lk_instr_t *next, lk_obj_t *left, lk_obj_t *right) {
    lk_obj_t *func = get_basic(left, msg), *result = NULL;
    num_t num;

    // What comes next can change what this gives, and has to know where it's from
    if (func == NULL || lk_scope_is_update(next))
        return NULL;

    if (LK_OBJ_ISLFUNC(func))
        return do_steps(vm, LK_LFUNC(func), left, right, 0);

    if (!LK_OBJ_ISCFUNC(func) || !calc(vm, LK_CFUNC(func)->basic, left, right, &num, &result))
        return NULL;

    if (result == NULL)
        result = LK_OBJ(lk_num_new(vm, num));

    if (LK_CFUNC(func)->is_update && !update_quickly(self, msg, result))
        return NULL;

    if (LK_CFUNC(func)->basic == LK_BASIC_AT && left->o.view == vm->t_list->o.view)
        self->last_read.update = NULL;

    return result;
}

// Same for a message whose argument is right there in the code or in a variable
static bool do_basic_at_once(lk_vm_t *vm, lk_scope_t *self, lk_instr_t *msg) {
    lk_instr_t *arg = lk_instr_get_only_arg(msg), *apply = msg->next;

    if (arg == NULL || !VEC_ISINIT(&self->stack) || VEC_COUNT(&self->stack) == 0)
        return false;

    lk_obj_t *left = lk_scope_stack_peek(self), *right = arg->v;

    if (!is_plain(vm, left))
        return false;

    if (arg->type == LK_INSTRTYPE_SCOPEMSG) {
        lk_obj_t *owner;
        struct lk_slot *slot = find_variable(self->scope, arg, &owner);

        right = slot != NULL ? lk_obj_get_value_from_slot(LK_OBJ(self->scope), slot) : NULL;

        if (right == NULL || !is_plain(vm, right))
            return false;
    }

    lk_obj_t *result = do_basic(vm, self, msg, apply->next, left, right);

    if (result == NULL)
        return false;

    // Where the call would have left it
    vm->currinstr = arg;
    self->current = apply;
    self->next = apply->next;
    lk_scope_stack_pop(self);
    lk_scope_stack_push(self, result);
    return true;
}

// Functions like if and while only call one of their arguments. This starts both calls at once, without looking for
// what the code of the first one says. Returns NULL without having changed anything if it does something else
static lk_scope_t *start_relay(lk_vm_t *vm,
                               lk_scope_t *self,
                               lk_scope_t *args,
                               lk_obj_t *recv,
                               lk_obj_t *slotv,
                               lk_lfunc_t *func,
                               lk_str_t *name,
                               bool is_bare) {
    if (!func->is_relay_known)
        lk_lfunc_read_relay(func);

    if (func->relay == LK_RELAY_NONE || func->cf.bound != NULL)
        return NULL;

    // Like if when it's false. Nobody can tell that this call was never made
    if (func->relay == LK_RELAY_EMPTY && !lk_scope_is_update(self->next)) {
        vm->currscope = self;
        lk_scope_stack_push(self, NIL);
        return self;
    }

    if (func->relay == LK_RELAY_EMPTY) {
        start_call(vm, self, args, recv, slotv, LK_FUNC(func), name, is_bare);
        args->unbound = func;
        return args;
    }

    lk_instr_t *apply = func->first->next, *retry = apply->next;
    lk_obj_t *block = VEC_ATPTR(&args->stack, func->relay), *owner;
    lk_func_t *found = NULL;

    if (retry != NULL) {
        struct lk_slot *slot = find_variable(func->scope, retry, &owner);

        if (func->scope->world != NULL || self->current == NULL || slot == NULL ||
            !lk_scope_is_retry(lk_obj_get_value_from_slot(owner, slot)))
            return NULL;
    }

    if (LK_OBJ_ISCALLABLE(block)) {
        lk_scope_t *call = lk_scope_new(vm);

        found = lk_func_find_case(LK_FUNC(block), call);

        if (found == NULL || !LK_OBJ_ISLFUNC(LK_OBJ(found))) {
            vm->currscope = args;
            return NULL;
        }
    }

    start_call(vm, self, args, recv, slotv, LK_FUNC(func), name, is_bare);
    args->unbound = func;
    args->current = vm->currinstr = apply;
    args->next = NULL;

    // Once the block is done, whoever made the call starts over
    if (retry != NULL) {
        args->type = LK_SCOPETYPE_RETRY;
        self->next = lk_scope_get_start(self);
    }

    if (found == NULL) {
        lk_scope_stack_push(args, block);
        return args;
    }

    lk_scope_t *call = args->child;

    call->world = args->world;
    call->self = args->self;
    lk_func_bind_args(found, call, LK_OBJ(args));
    return start_call(vm, args, call, LK_OBJ(args), block, found, LK_STRING(func->first->v), true);
}

static bool is_size(lk_vm_t *vm, lk_obj_t *recv, struct lk_slot *slot) {
    lk_obj_t *func = slot != NULL ? lk_obj_get_value_from_slot(recv, slot) : NULL;

    return func != NULL && LK_OBJ_ISCFUNC(func) && LK_CFUNC(func)->basic == LK_BASIC_SIZE &&
           LK_FUNC(func)->cf.bound == NULL && is_plain(vm, recv);
}

// Returns what a name stands for, or NULL if it has to be called first
static inline lk_obj_t *read_at_once(lk_obj_t *recv, struct lk_slot *slot) {
    lk_obj_t *v = slot != NULL ? lk_obj_get_value_from_slot(recv, slot) : NULL;

    // One that was started may have to wait
    if (v != NULL && lk_task_of(v) != NULL)
        return NULL;

    if (v == NULL || !LK_SLOT_CHECKOPTION(slot, LK_SLOTOPTION_AUTOSEND) || !LK_OBJ_ISCALLABLE(v))
        return v;

    if (LK_OBJ_ISSCOPE(recv) && lk_scope_is_self(v))
        return LK_SCOPE(recv)->self != NULL ? LK_SCOPE(recv)->self : LK_VM(recv)->t_nil;

    return NULL;
}

// Returns true if the message is still what := or = does in every scope
static bool is_setting_variable(lk_scope_t *self, lk_instr_t *msg) {
    lk_obj_t *owner;
    struct lk_slot *slot = find_variable(self, msg, &owner);
    lk_obj_t *func = slot != NULL ? lk_obj_get_value_from_slot(LK_OBJ(self), slot) : NULL;

    if (func == NULL || !LK_OBJ_ISCALLABLE(func) || LK_FUNC(func)->cf.bound != NULL)
        return false;

    if (LK_OBJ_ISCFUNC(func))
        return LK_CFUNC(func)->basic == LK_BASIC_ASSIGN;

    if (!LK_OBJ_ISGFUNC(func) || VEC_COUNT(LK_GFUNC(func)->funcs) != 2)
        return false;

    // The other one also takes a type
    VEC_EACH_PTR(LK_GFUNC(func)->funcs, i, f, {
        if (LK_OBJ_ISCFUNC(LK_OBJ(f)) && LK_CFUNC(f)->basic == LK_BASIC_DEFINE)
            return true;
    });
    return false;
}

// Whether an _on_assign could want to know about name = value. New variables only have hooks if they come with a type
static inline bool has_hook(lk_vm_t *vm, lk_scope_t *self, lk_instr_t *msg, lk_instr_t *name) {
    if (!vm->has_hooks || msg->name_kind != LK_NAMEKIND_ASSIGN)
        return false;

    lk_obj_t *owner;

    return find_variable(self, name, &owner) == NULL ||
           (LK_OBJ_ISSCOPE(owner) && lk_obj_getslot(owner, LK_OBJ(vm->str_onassign)) != NULL);
}

// Defines or changes a variable. Returns false without having done anything if there's more to it, or an error
static bool
set_variable(lk_vm_t *vm, lk_scope_t *self, lk_instr_t *msg, lk_instr_t *name, lk_obj_t *v, lk_str_t *comment) {
    if ((LK_OBJ_ISFUNC(v) && msg->name_kind != LK_NAMEKIND_DEFINE) || !is_setting_variable(self, msg))
        return false;

    if (msg->name_kind == LK_NAMEKIND_DEFINE) {
        uint32_t first = vec_str_get(VEC(name->v), 0);

        // Those with a big first letter are different, and also include the ones that are reserved
        if (self->given != NULL || VEC_COUNT(VEC(msg->v)) != 2 || ('A' <= first && first <= 'Z') || first == '_' ||
            lk_obj_is_frozen(LK_OBJ(self)) || lk_obj_is_out_of_reach(LK_OBJ(self)) ||
            lk_obj_get_slot_hashed(LK_OBJ(self), name->v, lk_instr_get_name_hash(name)) != NULL)
            return false;

        bool is_question = vec_str_get(VEC(name->v), -1) == '?';

        if (is_question && ((v != vm->t_true && v != vm->t_false) || (self->world != NULL && self->world->is_loose)))
            return false;

        struct lk_slot *slot = lk_obj_setslot(LK_OBJ(self), name->v, is_question ? vm->t_answer : vm->t_obj, v);

        if (LK_OBJ_ISFUNC(v))
            lk_obj_name_func(slot, v, comment);

        return true;
    }

    lk_obj_t *owner;
    struct lk_slot *slot = find_variable(self, name, &owner);

    if (slot == NULL || v == NIL || lk_obj_is_frozen(owner) || lk_obj_is_out_of_reach(owner) ||
        LK_SLOT_CHECKOPTION(slot, LK_SLOTOPTION_READONLY) || !lk_check_fits(v, slot->check))
        return false;

    lk_obj_set_value_on_slot(owner, slot, v);
    return true;
}

// Once it's known what a message with arguments calls. Its function isn't one that waits for others to be done
static lk_scope_t *start_found(lk_vm_t *vm,
                               lk_scope_t *self,
                               lk_scope_t *args,
                               lk_obj_t *recv,
                               lk_obj_t *slotv,
                               lk_func_t *func,
                               lk_str_t *name,
                               bool is_bare) {
    lk_scope_t *next =
        LK_OBJ_ISLFUNC(LK_OBJ(func)) ? start_relay(vm, self, args, recv, slotv, LK_LFUNC(func), name, is_bare) : NULL;

    if (next != NULL)
        return next;

    lk_func_bind_args(func, args, recv);
    return start_call(vm, self, args, recv, slotv, func, name, is_bare);
}

// Finds the slot for the message, and calls or reads what's in it. The arguments are on the stack of args, which is
// NULL if there are none, and msg is NULL if the arguments are for recv itself. Returns the scope that goes on
static lk_scope_t *send_to(lk_vm_t *vm, lk_scope_t *self, lk_scope_t *args, lk_obj_t *recv, lk_instr_t *msg) {
    lk_obj_t *r;
    lk_str_t *msgn = msg != NULL ? LK_STRING(msg->v) : vm->str_at, *hook;

    if (msg != NULL && msg->type == LK_INSTRTYPE_SLOTMSG) {
        struct lk_slot *slot = lk_obj_find_slot(recv, LK_OBJ(msgn), false, NULL);

        lk_obj_t *value = slot != NULL ? lk_obj_get_value_from_slot(recv, slot) : NIL;

        // What a scope has are functions that know where they belong, and others need to be told
        if (LK_OBJ_ISCALLABLE(value) && !LK_OBJ_ISSCOPE(recv))
            value = LK_OBJ(lk_func_bind(LK_FUNC(value), recv));

        lk_scope_stack_push(self, value);
        return self;
    }

    lk_str_t *name = msgn;
    bool is_start = msg != NULL && CHKOPT(msg->opts, LK_INSTROSTART);

    // Anything but its own words is for the value
    if (vm->has_calls && msg != NULL && msg->type == LK_INSTRTYPE_APPLYMSG && lk_task_of(recv) != NULL &&
        !is_plain_word(msgn)) {
        lk_obj_t *value = get_done(vm, lk_task_of(recv));

        if (value == NULL)
            return send_later(vm, self, args, recv, msg, lk_task_of(recv));

        recv = value;
    }

    lk_obj_t *to = recv;
    bool is_bare = msg != NULL && msg->type == LK_INSTRTYPE_SCOPEMSG;

    // x = 1 and x : Number go to whoever wants to know about them instead
    if (vm->has_hooks && is_bare && args != NULL && (hook = get_hook(vm, msg, args)) != NULL &&
        (r = lk_scope_find_hook(LK_SCOPE(recv), args, hook)) != NULL) {
        recv = r;
        msgn = hook;
        is_bare = false;
    }

    // Most variables only change here
    if (is_bare && args != NULL && VEC_ISINIT(&args->stack) && VEC_COUNT(&args->stack) == 2 &&
        (lk_instr_get_name_kind(msg) == LK_NAMEKIND_DEFINE || msg->name_kind == LK_NAMEKIND_ASSIGN) &&
        args->first != NULL && args->first->type == LK_INSTRTYPE_STRING && !args->has_words && !is_start &&
        !lk_scope_is_update(self->next)) {
        lk_obj_t *v = lk_scope_stack_peek(args);

        if (lk_task_of(v) == NULL && !(vm->has_calls && is_looking_inside(msgn, recv, args)) &&
            set_variable(vm, LK_SCOPE(recv), msg, args->first, v, msg->comment)) {
            vm->currscope = self;
            lk_scope_stack_push(self, v);
            return self;
        }
    }

    if (vm->has_calls && msg == NULL && args != NULL && LK_OBJ_ISCALLABLE(recv)) {
        lk_task_t *on = put_in_values(vm, LK_FUNC(recv), vm->str_at, recv, args);

        if (on != NULL)
            return send_later(vm, self, args, to, msg, on);
    }

    if (msg == NULL && LK_OBJ_ISCALLABLE(recv))
        return call_value(vm, self, recv, args);

    bool is_get = msg != NULL && CHKOPT(msg->opts, LK_INSTROISGET);

    if (args != NULL && !is_bare && !is_start && msg != NULL && is_plain(vm, recv) && VEC_ISINIT(&args->stack) &&
        VEC_COUNT(&args->stack) == 1 && !args->has_words) {
        lk_obj_t *arg = lk_scope_stack_peek(args),
                 *result = is_plain(vm, arg) ? do_basic(vm, self, msg, self->next, recv, arg) : NULL;

        if (result != NULL) {
            vm->currscope = self;
            lk_scope_stack_push(self, result);
            return self;
        }
    }

    // Most of the time the first one that's found is it. Nothing changes if it isn't, and all of them get a turn below
    if (msg != NULL && msgn == LK_STRING(msg->v) && !is_start &&
        !(vm->has_calls && (has_call(args) || is_looking_inside(msgn, recv, args)))) {
        struct lk_slot *slot = is_bare ? find_variable(LK_SCOPE(recv), msg, &r) : lk_obj_find_cached(recv, msg, &r);
        lk_obj_t *slotv = slot != NULL ? lk_obj_get_value_from_slot(recv, slot) : NULL;

        if (vm->has_calls && slotv != NULL && lk_task_of(slotv) != NULL) {
            // It may have to wait

        } else if (slotv != NULL && LK_OBJ_ISCALLABLE(slotv) &&
                   (args != NULL || (!is_get && is_called_without_arguments(self, slot)))) {
            if (args == NULL && is_size(vm, recv, slot) && !lk_scope_is_update(self->next)) {
                lk_scope_stack_push(self, LK_OBJ(lk_num_new_from_int(vm, lk_seq_size(RAW_VEC(recv)))));
                return self;
            }

            // Like SELF
            if (args == NULL && is_bare && !lk_scope_is_update(self->next) && (r = read_at_once(recv, slot)) != NULL) {
                lk_scope_stack_push(self, r);
                return self;
            }

            if (args == NULL)
                args = lk_scope_new(vm);

            lk_func_t *func = lk_func_find_case(LK_FUNC(slotv), args);

            if (func != NULL)
                return start_found(vm, self, args, recv, slotv, func, msgn, is_bare);

        } else if (slotv != NULL && is_bare && args == NULL) {
            lk_scope_set_last_read(self, r, LK_OBJ(msgn), slotv, false);
            lk_scope_stack_push(self, slotv);
            return self;
        }
    }

    // Another turn looks for at of what was found, or for _forward if nothing was
    for (;;) {
        struct lk_lookup lookup;
        lk_obj_t *mismatch = NULL, *item = NULL;
        bool is_word = false;
        uint32_t hash = lk_obj_hash_code(msgn);

        lk_lookup_init(&lookup, recv, true, is_bare);

        for (r = recv; r != NULL; r = lk_lookup_next(&lookup)) {
            struct lk_slot *slot = r->o.slots != NULL ? lk_slots_get(r->o.slots, LK_OBJ(msgn), hash) : NULL;

            if (slot == NULL)
                continue;

            lk_obj_t *slotv = lk_obj_get_value_from_slot(recv, slot);

            // Reading a name that has a call waits, and so does giving it arguments. @ gets it as it is
            if (vm->has_calls && lk_task_of(slotv) != NULL && !is_get && !is_start &&
                (args == NULL || (VEC_ISINIT(&args->stack) && VEC_COUNT(&args->stack) > 0))) {
                lk_task_t *t = lk_task_of(slotv);

                lk_obj_t *call = slotv;

                slotv = get_done(vm, t);

                if (slotv == NULL && args == NULL) {
                    vm->currscope = self;
                    lk_scope_set_last_read(self, r, LK_OBJ(msgn), call, false);
                    return lk_task_pause_read(vm, self, slot->check, msgn, t);
                }

                if (slotv == NULL)
                    return send_later(vm, self, args, to, msg, t);

                if (slotv != NIL && !lk_check_fits(slotv, slot->check))
                    lk_vm_raise_cstr(vm, "%s", lk_check_explain(vm, msgn, "", NULL, slot->check, slotv));

                lk_obj_keep_type(r, slot, slotv);

                if (args == NULL) {
                    vm->currscope = self;
                    lk_scope_set_last_read(self, r, LK_OBJ(msgn), slotv, false);
                    lk_scope_stack_push(self, slotv);
                    return self;
                }
            }

            if (LK_OBJ_ISCALLABLE(slotv) && (args != NULL || (!is_get && is_called_without_arguments(self, slot)))) {
                if (args == NULL)
                    args = lk_scope_new(vm);

                if (vm->has_calls) {
                    lk_task_t *on = put_in_values(vm, LK_FUNC(slotv), msgn, recv, args);

                    if (on != NULL)
                        return send_later(vm, self, args, to, msg, on);
                }

                lk_func_t *func = lk_func_match(LK_FUNC(slotv), args, recv);

                if (func == NULL) {
                    if (mismatch == NULL) {
                        mismatch = slotv;
                        is_word = LK_SLOT_CHECKOPTION(slot, LK_SLOTOPTION_AUTOSEND);
                    }

                    continue;
                }

                // Every object has an init! that does nothing. It would hide that the one of the type needs more
                if (mismatch != NULL && r == vm->t_obj && lk_func_is_link(LK_FUNC(mismatch)) &&
                    vec_str_cmp_cstr(VEC(msgn), "init!") == 0)
                    break;

                return start_call(
                    vm, is_start ? lk_task_start(vm, self, args) : self, args, recv, slotv, func, msgn, is_bare);
            }

            // x(1) is x.at(1) if x isn't a function
            if (args != NULL && VEC_ISINIT(&args->stack) && VEC_COUNT(&args->stack) > 0) {
                item = slotv;
                break;
            }

            // Leave the scope that was made for the arguments, since nothing gets called
            vm->currscope = self;

            // = doesn't change it for everyone either
            if (!is_bare && r != recv && !LK_OBJ_ISFUNC(slotv) && lk_scope_is_update(self->next))
                lk_vm_raise_cstr(vm, "Cannot assign to undefined slot %s", msgn);

            lk_scope_set_last_read(self, r, LK_OBJ(msgn), slotv, false);

            lk_scope_stack_push(self, is_start ? lk_task_to_func(vm, lk_task_new_done(vm, slotv)) : slotv);
            return self;
        }

        if (item != NULL) {
            msgn = vm->str_at;
            recv = item;
            is_bare = false;
            continue;
        }

        if (is_word && is_item_of_result(LK_FUNC(mismatch), args, msgn))
            return call_for_item(vm, self, recv, LK_FUNC(mismatch), args, is_bare);

        if (mismatch != NULL)
            lk_func_raise_mismatch(LK_FUNC(mismatch), args, msgn);

        if (VEC_EQ(VEC(msgn), VEC(vm->str_forward)))
            raise_not_found(vm, recv, name, is_bare);

        // That one is there to be called, also for @x
        msgn = vm->str_forward;
        is_get = false;
    }
}

// Same as send_to, for what's on the stack
static lk_scope_t *send(lk_vm_t *vm, lk_scope_t *self, lk_scope_t *args) {
    lk_obj_t *recv = lk_scope_stack_pop(self);

    if (!LK_OBJ_ISINSTR(recv))
        return send_to(vm, self, args, recv, NULL);

    lk_instr_t *msg = LK_INSTR(recv);
    return send_to(vm, self, args, lk_scope_stack_pop(self), msg);
}

// The list has everything from start on, which is no longer on the stack then
static lk_list_t *take_list(lk_vm_t *vm, lk_scope_t *self, int start) {
    lk_list_t *list = lk_list_new(vm);

    if (VEC_ISINIT(&self->stack)) {
        for (int i = start; i < VEC_COUNT(&self->stack); i++)
            vec_ptr_push(VEC(list), VEC_ATPTR(&self->stack, i));

        vec_limit(&self->stack, start);
    }

    return list;
}

// For what's in an argument list or a list
static lk_scope_t *start_args(lk_vm_t *vm, lk_scope_t *self, lk_instr_t *instr) {
    lk_scope_t *args = lk_scope_new(vm);

    args->first = args->next = LK_INSTR(instr->v);
    args->type = instr->type == LK_INSTRTYPE_APPLY ? LK_SCOPETYPE_APPLY : LK_SCOPETYPE_LIST;
    args->scope = self->scope;
    args->receiver = self->receiver;
    args->has_words = CHKOPT(instr->opts, LK_INSTROHASWORDS);
    return args;
}

// Functions also need the scope that they're made in for closures to work
static lk_obj_t *make_func(lk_scope_t *self, lk_instr_t *instr) {
    lk_lfunc_t *func = lk_lfunc_new_from_code(LK_LFUNC(instr->v));

    lk_obj_add_ref(LK_OBJ(func), LK_OBJ(self->scope));
    func->scope = self->scope;
    lk_obj_add_ref(LK_OBJ(func), LK_OBJ(self->receiver));

    // The code stays the same, so once is enough
    if (!CHKOPT(LK_FUNC(instr->v)->cf.opts, LK_FUNCOCHECKED)) {
        lk_record_check_func(func);
        SETOPT(LK_FUNC(instr->v)->cf.opts, LK_FUNCOCHECKED);
    }

    return LK_OBJ(func);
}

// Same for a name with @ in front. Functions have more to them, but not calls that were started
static lk_obj_t *get_at_once(lk_scope_t *scope, lk_instr_t *msg) {
    lk_obj_t *owner;
    struct lk_slot *slot = find_variable(scope, msg, &owner);
    lk_obj_t *v = slot != NULL ? lk_obj_get_value_from_slot(LK_OBJ(scope), slot) : NULL;

    return v != NULL && (!LK_OBJ_ISCALLABLE(v) || lk_task_of(v) != NULL) ? v : NULL;
}

enum lk_decision {
    LK_DECISION_LEFT,  // It's what the left side says, and the right side doesn't run
    LK_DECISION_RIGHT, // It's the right side
    LK_DECISION_ASK,   // A function says whether the left side counts as true
    LK_DECISION_OWN    // The left side has a method of its own for the sign, which gets both like any other
};

static inline enum lk_decision decide_by(enum lk_namekind kind, bool is_yes) {
    return is_yes == (kind == LK_NAMEKIND_AND) ? LK_DECISION_RIGHT : LK_DECISION_LEFT;
}

// What && has to do after its left side, and the same for || and |||. The slot is for LK_DECISION_ASK
static enum lk_decision decide(lk_vm_t *vm, lk_instr_t *msg, lk_obj_t *left, struct lk_slot **slot) {
    enum lk_namekind kind = lk_instr_get_name_kind(msg);
    lk_obj_t *owner;
    struct lk_slot *sign = lk_obj_find_cached(left, msg, &owner);
    lk_obj_t *func = sign != NULL ? lk_obj_get_value_from_slot(left, sign) : NULL;

    if (func == NULL || !LK_OBJ_ISLFUNC(func) || !CHKOPT(LK_FUNC(func)->cf.opts, LK_FUNCOSTOPSEARLY))
        return LK_DECISION_OWN;

    if (left == vm->t_true || left == vm->t_false)
        return kind == LK_NAMEKIND_NIL_OR ? LK_DECISION_LEFT : decide_by(kind, left == vm->t_true);

    // For ||| the question is whether it isn't Nil
    lk_str_t *question = kind == LK_NAMEKIND_NIL_OR ? vm->str_nilP : vm->str_to_boolean;

    *slot = lk_obj_find_slot(left, LK_OBJ(question), false, NULL);
    lk_obj_t *answer = *slot != NULL ? lk_obj_get_value_from_slot(left, *slot) : NULL;

    if (answer == vm->t_true || answer == vm->t_false)
        return decide_by(kind, (answer == vm->t_true) != (kind == LK_NAMEKIND_NIL_OR));

    return LK_DECISION_ASK;
}

// What it gives if the right side doesn't run
static inline lk_obj_t *get_left(lk_vm_t *vm, lk_instr_t *msg, lk_obj_t *left) {
    return msg->name_kind == LK_NAMEKIND_AND ? vm->t_false : left;
}

enum lk_borrow { LK_BORROW_NOTHING, LK_BORROW_BLOCKS, LK_BORROW_VALUES };

static bool do_at_once(lk_vm_t *vm, lk_scope_t *self, lk_instr_t *first, lk_instr_t *end, enum lk_borrow borrow);

enum { LK_PURE_DEPTH = 32 };

// If the message is for a call that was started, or one of its arguments on top of the stack is one. Then someone has
// to wait, or decide not to
static bool is_waiting(lk_scope_t *self, lk_obj_t *recv, int argc) {
    if (lk_task_of(recv) != NULL)
        return true;

    for (int i = 1; i <= argc; i++) {
        if (lk_task_of(vec_ptr_get(&self->stack, -i)) != NULL)
            return true;
    }

    return false;
}

// Reads a name, or calls a function that only works something out. Its arguments are on top of the stack of self, and
// stay there. Returns NULL if it could change something, and then nothing happened yet
static lk_obj_t *call_purely(lk_vm_t *vm, lk_scope_t *self, lk_instr_t *msg, lk_obj_t *recv, int argc) {
    bool is_bare = msg->type == LK_INSTRTYPE_SCOPEMSG;
    lk_obj_t *owner;
    struct lk_slot *slot = is_bare ? find_variable(LK_SCOPE(recv), msg, &owner) : lk_obj_find_cached(recv, msg, &owner);

    if (slot == NULL || (vm->has_calls && is_waiting(self, recv, argc)))
        return NULL;

    if (!CHKOPT(msg->opts, LK_INSTROHASMSGARGS)) {
        lk_obj_t *v = is_size(vm, recv, slot) ? LK_OBJ(lk_num_new_from_int(vm, lk_seq_size(RAW_VEC(recv))))
                                              : read_at_once(recv, slot);

        if (v != NULL)
            return v;
    }

    lk_obj_t *slotv = lk_obj_get_value_from_slot(recv, slot), *result = NULL;

    if (LK_OBJ_ISCFUNC(slotv) || !LK_OBJ_ISCALLABLE(slotv) || vm->depth >= LK_PURE_DEPTH)
        return NULL;

    lk_scope_t *args = lk_scope_new(vm);

    for (int i = VEC_ISINIT(&self->stack) ? VEC_COUNT(&self->stack) - argc : 0; argc > 0; i++, argc--)
        lk_scope_stack_push(args, VEC_ATPTR(&self->stack, i));

    lk_func_t *func = lk_func_find_case(LK_FUNC(slotv), args);
    lk_instr_t *first =
        func != NULL && LK_OBJ_ISLFUNC(LK_OBJ(func)) && func->cf.bound == NULL ? LK_LFUNC(func)->first : NULL;

    if (!lk_instr_read_is_simple_block(first) || !first->block.is_pure || !lk_func_only_names_args(func)) {
        vm->currscope = self;
        return NULL;
    }

    args->type = LK_SCOPETYPE_RETURN;
    args->scope = args;
    args->receiver = recv;
    args->func = slotv;
    args->is_bare = is_bare;
    lk_func_bind_args(func, args, recv);
    call_func(vm, self, func, args);
    vm->depth++;

    if (do_at_once(vm, args, first, NULL, LK_BORROW_NOTHING))
        result = lk_scope_stack_peek(args);

    vm->depth--;
    vm->currscope = self;

    if (result != NULL && args->result != NULL && !lk_func_is_match(result, args->result))
        return NULL;

    return result;
}

// Works out simple arguments or items, whose values go on the stack of self. Returns false if something isn't as simple
// as it looked, and then nothing happened yet and they can still run one by one. An error in here is the same one that
// they would give
//
// To save making something that's only looked at, borrowed blocks are only the code of them, for whoever makes the
// function once it's needed, and borrowed values are the ones in the code instead of copies

static bool do_at_once(lk_vm_t *vm, lk_scope_t *self, lk_instr_t *first, lk_instr_t *end, enum lk_borrow borrow) {
    for (lk_instr_t *i = first; i != end; i = i->next) {
        lk_obj_t *result = NULL;

        vm->currinstr = self->current = i;

        switch (i->type) {
        case LK_INSTRTYPE_FUNC:
            result = borrow == LK_BORROW_BLOCKS && CHKOPT(LK_FUNC(i->v)->cf.opts, LK_FUNCOCHECKED) ? i->v
                                                                                                   : make_func(self, i);
            break;

        case LK_INSTRTYPE_LIST: {
            int start = VEC_ISINIT(&self->stack) ? VEC_COUNT(&self->stack) : 0;

            if (!do_at_once(vm, self, LK_INSTR(i->v), NULL, LK_BORROW_NOTHING))
                return false;

            result = LK_OBJ(take_list(vm, self, start));
            break;
        }

        case LK_INSTRTYPE_SCOPEMSG:
        case LK_INSTRTYPE_SELFMSG:
        case LK_INSTRTYPE_APPLYMSG: {
            lk_instr_t *msg = i;
            lk_obj_t *recv = msg->type == LK_INSTRTYPE_SCOPEMSG   ? LK_OBJ(self->scope)
                             : msg->type == LK_INSTRTYPE_APPLYMSG ? lk_scope_stack_peek(self)
                             : self->self != NULL                 ? self->self
                                                                  : NIL;
            int argc = 0;

            if (CHKOPT(msg->opts, LK_INSTROISGET)) {
                result = get_at_once(self->scope, msg);
                break;
            }

            if (CHKOPT(msg->opts, LK_INSTROHASMSGARGS) && msg->type == LK_INSTRTYPE_APPLYMSG &&
                lk_instr_is_logic(msg)) {
                struct lk_slot *slot;
                enum lk_decision decision =
                    vm->has_calls && lk_task_of(recv) != NULL ? LK_DECISION_ASK : decide(vm, msg, recv, &slot);

                if (decision == LK_DECISION_ASK)
                    return false;

                if (decision != LK_DECISION_OWN) {
                    int length = VEC_COUNT(&self->stack);

                    self->current = i = msg->next;

                    if (decision == LK_DECISION_LEFT) {
                        result = get_left(vm, msg, recv);

                    } else {
                        if (!do_at_once(vm, self, LK_INSTR(i->v), NULL, LK_BORROW_NOTHING) ||
                            VEC_COUNT(&self->stack) != length + 1)
                            return false;

                        self->current = i;
                        result = lk_scope_stack_pop(self);
                    }

                    lk_scope_stack_pop(self);
                    break;
                }
            }

            if (CHKOPT(msg->opts, LK_INSTROHASMSGARGS)) {
                int length = VEC_ISINIT(&self->stack) ? VEC_COUNT(&self->stack) : 0;

                self->current = i = msg->next;

                if (!do_at_once(vm, self, LK_INSTR(i->v), NULL, LK_BORROW_VALUES))
                    return false;

                self->current = i;
                argc = VEC_ISINIT(&self->stack) ? VEC_COUNT(&self->stack) - length : 0;

                if (argc == 1 && is_plain(vm, recv) && is_plain(vm, lk_scope_stack_peek(self)))
                    result = do_basic(vm, self, msg, NULL, recv, lk_scope_stack_peek(self));
            }

            if (result == NULL)
                result = call_purely(vm, self, msg, recv, argc);

            for (argc += msg->type == LK_INSTRTYPE_APPLYMSG; argc > 0; argc--)
                lk_scope_stack_pop(self);

            break;
        }

        default:
            result = borrow == LK_BORROW_VALUES ? i->v : lk_obj_clone(i->v);
        }

        if (result == NULL)
            return false;

        lk_scope_stack_push(self, result);
    }

    return true;
}

static inline bool is_simple(lk_instr_t *self) {
    if (self->simplicity == LK_SIMPLICITY_UNKNOWN)
        lk_instr_read_is_simple(self);

    return self->simplicity == LK_SIMPLICITY_SIMPLE;
}

// Stops trying what often isn't simple after all
static void miss(lk_instr_t *self) {
    self->misses += 8;

    if (self->misses >= 64)
        self->simplicity = LK_SIMPLICITY_OTHER;
}

// A call that runs in run_steps. A function has its scope right away. A block that something like if calls only gets
// one once it turns out to need it, and what's called from there until then has one that nobody else may see
struct lk_call {
    struct lk_call *outer; // The one that it's called from, or NULL if that's the loop in run
    int depth;
    lk_scope_t *self; // Who made the call
    lk_instr_t *msg;
    lk_obj_t *recv;
    lk_obj_t *slotv;
    lk_func_t *func;
    lk_obj_t *args[8]; // As many as lk_lfunc_read_relay allows
    int argc;
    lk_scope_t *work;  // Has the variables, if there are any, and the values in between
    lk_slots_t *slots; // Same variables, while the scopes are being made
    lk_instr_t *step;  // The statement that it's at
    bool is_block;     // From something like if
    bool is_real;      // The scope is there for everyone
};

enum { LK_CALL_DEPTH = 64 };

// Makes functions for the blocks of a call that do_at_once left alone
static void make_blocks(lk_scope_t *args, lk_instr_t *apply) {
    if (!apply->has_blocks || !VEC_ISINIT(&args->stack))
        return;

    VEC_EACH_PTR(&args->stack, at, v, {
        for (lk_instr_t *i = LK_INSTR(apply->v); i != NULL; i = i->next) {
            if (i->type == LK_INSTRTYPE_FUNC && i->v == LK_OBJ(v))
                vec_ptr_set(&args->stack, at, lk_obj_add_ref(LK_OBJ(args), make_func(args, i)));
        }
    });
}

static void keep_slots(struct lk_call *call) {
    for (; call != NULL && !call->is_real; call = call->outer) {
        call->slots = call->work->o.slots;
        call->work->o.slots = NULL;
    }
}

// Makes the scopes that the call and those around it would have had by now, and returns its own
static lk_scope_t *make_scope(lk_vm_t *vm, struct lk_call *call) {
    if (call->is_real)
        return vm->currscope = call->work;

    lk_scope_t *self = call->outer != NULL ? make_scope(vm, call->outer) : call->self, *result;
    lk_instr_t *apply = call->msg->next;

    vm->currscope = self;
    self->current = apply;
    self->next = apply->next;

    lk_scope_t *args = start_args(vm, self, apply);

    for (int i = 0; i < call->argc; i++)
        lk_scope_stack_push(args, call->args[i]);

    make_blocks(args, apply);
    args->next = NULL;

    if (call->is_block)
        result = start_relay(vm,
                             self,
                             args,
                             LK_OBJ(self->scope),
                             call->slotv,
                             LK_LFUNC(call->func),
                             LK_STRING(call->msg->v),
                             call->msg->type == LK_INSTRTYPE_SCOPEMSG);
    else
        result = start_call(vm,
                            self,
                            args,
                            call->msg->type == LK_INSTRTYPE_SCOPEMSG ? LK_OBJ(self->scope) : call->recv,
                            call->slotv,
                            call->func,
                            LK_STRING(call->msg->v),
                            call->msg->type == LK_INSTRTYPE_SCOPEMSG);

    assert(result != NULL);

    if (result->o.slots != NULL)
        lk_slots_free(result->o.slots);

    result->o.slots = call->slots;
    return result;
}

// Lets the loop in run go on from the statement that the call is at
static lk_scope_t *leave_call(lk_vm_t *vm, struct lk_call *call) {
    keep_slots(call);

    lk_scope_t *self = make_scope(vm, call);

    self->next = call->step;
    return self;
}

enum lk_progress {
    LK_PROGRESS_DONE,
    LK_PROGRESS_LEFT, // The loop in run goes on with another scope
    LK_PROGRESS_NONE  // Nothing happened
};

static enum lk_progress call_at_once(lk_vm_t *vm,
                                     lk_scope_t *self,
                                     struct lk_call *outer,
                                     lk_instr_t *msg,
                                     lk_obj_t *recv,
                                     lk_scope_t **left,
                                     lk_obj_t **result);

// Does something like i += 1 or .x += 1. Returns NULL without having done anything if that isn't simple
static lk_obj_t *do_update(lk_vm_t *vm, lk_scope_t *work, lk_instr_t *name) {
    lk_instr_t *msg = name->next;
    lk_obj_t *owner = NULL, *result = NULL;
    lk_obj_t *recv = name->type == LK_INSTRTYPE_SCOPEMSG ? LK_OBJ(work->scope)
                     : work->self != NULL                ? work->self
                                                         : vm->t_nil;
    struct lk_slot *slot = name->type == LK_INSTRTYPE_SCOPEMSG ? find_variable(work->scope, name, &owner)
                                                               : lk_obj_find_cached(recv, name, &owner);
    num_t num;

    if (slot == NULL || (name->type == LK_INSTRTYPE_SELFMSG && owner != recv) ||
        LK_SLOT_CHECKOPTION(slot, LK_SLOTOPTION_READONLY) || lk_obj_is_frozen(owner) || lk_obj_is_out_of_reach(owner))
        return NULL;

    lk_obj_t *left = lk_obj_get_value_from_slot(owner, slot);

    if (!is_plain_num(vm, left) || left->o.slots != NULL ||
        !do_at_once(vm, work, LK_INSTR(msg->next->v), NULL, LK_BORROW_VALUES))
        return NULL;

    lk_obj_t *right = lk_scope_stack_peek(work), *func = is_plain(vm, right) ? get_basic(left, msg) : NULL;

    if (func == NULL || !LK_OBJ_ISCFUNC(func) || !LK_CFUNC(func)->is_update ||
        !calc(vm, LK_CFUNC(func)->basic, left, right, &num, &result) || result != NULL)
        return NULL;

    result = LK_OBJ(lk_num_new(vm, num));

    if (!lk_check_fits(result, slot->check))
        return NULL;

    lk_obj_set_value_on_slot(owner, slot, result);
    return result;
}

// Runs the statements of a call, see lk_instr_read_is_simple_block
static enum lk_progress
run_steps(lk_vm_t *vm, struct lk_call *call, lk_instr_t *first, lk_scope_t **left, lk_obj_t **result) {
    lk_scope_t *work = call->work;
    int start = VEC_ISINIT(&work->stack) ? VEC_COUNT(&work->stack) : 0;

    for (lk_instr_t *i = first, *end; i != NULL; i = end) {
        lk_obj_t *v = NULL;

        end = lk_instr_get_step_end(i);
        call->step = i;
        vm->currscope = work;

        if (CHKOPT(i->opts, LK_INSTROHASMSGARGS) && i->next->next == end) {
            if (i->type == LK_INSTRTYPE_SCOPEMSG &&
                (i->name_kind == LK_NAMEKIND_ASSIGN || i->name_kind == LK_NAMEKIND_DEFINE)) {
                lk_instr_t *name = LK_INSTR(i->next->v);

                if (do_at_once(vm, work, name->next, NULL, LK_BORROW_NOTHING) && VEC_COUNT(&work->stack) == start + 1 &&
                    !has_hook(vm, work->scope, i, name) &&
                    set_variable(vm, work->scope, i, name, lk_scope_stack_peek(work), i->comment))
                    v = lk_scope_stack_peek(work);

            } else {
                lk_obj_t *recv = i->type == LK_INSTRTYPE_SCOPEMSG ? LK_OBJ(work->scope)
                                 : work->self != NULL             ? work->self
                                                                  : vm->t_nil;

                // For whoever asks the scope
                work->current = i->next;
                work->next = end;

                enum lk_progress progress = call_at_once(vm, work, call, i, recv, left, &v);

                if (progress == LK_PROGRESS_LEFT)
                    return LK_PROGRESS_LEFT;

                // A loop that ran a few times can have left something here
                if (progress == LK_PROGRESS_NONE)
                    v = NULL;

                vm->currscope = work;
            }

        } else if (i->next != end && i->next->type == LK_INSTRTYPE_APPLYMSG && i->next->name_kind >= LK_NAMEKIND_ADD) {
            v = do_update(vm, work, i);

        } else if (do_at_once(vm, work, i, end, LK_BORROW_NOTHING)) {
            v = lk_scope_stack_peek(work);
        }

        if (VEC_ISINIT(&work->stack))
            vec_limit(&work->stack, start);

        if (v == NULL) {
            *left = leave_call(vm, call);
            return LK_PROGRESS_LEFT;
        }

        *result = v;
    }

    return LK_PROGRESS_DONE;
}

// Whether it's a block that do_at_once left alone
static bool is_borrowed(lk_instr_t *apply, lk_obj_t *v) {
    for (lk_instr_t *i = LK_INSTR(apply->v); i != NULL; i = i->next) {
        if (i->type == LK_INSTRTYPE_FUNC && i->v == v)
            return true;
    }

    return false;
}

// Whether the function in the slot is one like if and while, that only calls one of its arguments or nothing
static lk_func_t *find_relay(lk_vm_t *vm, lk_scope_t *args, lk_instr_t *apply, lk_obj_t *slotv) {
    if (slotv == NULL || !LK_OBJ_ISCALLABLE(slotv) || !apply->has_blocks)
        return NULL;

    lk_obj_t *first = VEC_ATPTR(&args->stack, 0);
    lk_func_t *func = NULL;
    bool is_bool = first == vm->t_true || first == vm->t_false, is_fresh = apply->relay.version == vm->lookup_version;

    // The other arguments are always the same blocks, so the first one decides which case it is
    if (is_bool && is_fresh && apply->relay.slotv == slotv)
        func = apply->relay.funcs[first == vm->t_true];

    if (func == NULL) {
        func = lk_func_find_case(LK_FUNC(slotv), args);

        if (func == NULL || !LK_OBJ_ISLFUNC(LK_OBJ(func)) || func->cf.bound != NULL)
            return NULL;

        if (!LK_LFUNC(func)->is_relay_known)
            lk_lfunc_read_relay(LK_LFUNC(func));

        if (LK_LFUNC(func)->relay == LK_RELAY_NONE)
            return NULL;

        bool has_only_blocks = true;

        VEC_EACH_PTR(&args->stack, i, v, has_only_blocks &= i == 0 || is_borrowed(apply, v));

        if (is_bool && has_only_blocks) {
            if (!is_fresh || apply->relay.slotv != slotv)
                apply->relay.funcs[0] = apply->relay.funcs[1] = NULL;

            lk_obj_watch(slotv);
            apply->relay.slotv = slotv;
            apply->relay.version = vm->lookup_version;
            apply->relay.funcs[first == vm->t_true] = func;
        }
    }

    lk_lfunc_t *code = LK_LFUNC(func);

    lk_obj_t *owner;
    struct lk_slot *slot = code->is_retrying ? find_variable(code->scope, code->first->next->next, &owner) : NULL;

    if (code->is_retrying &&
        (code->scope->world != NULL || slot == NULL || !lk_scope_is_retry(lk_obj_get_value_from_slot(owner, slot))))
        return NULL;

    return func;
}

static bool is_worth_trying(lk_func_t *func) {
    return LK_OBJ_ISLFUNC(LK_OBJ(func)) && func->cf.bound == NULL &&
           lk_instr_read_is_simple_block(LK_LFUNC(func)->first);
}

// Does a message whose arguments are simple. What it calls also runs right here for as long as that's simple. If the
// message comes from the loop in run, this only gives up on arguments, and starts anything else the usual way
static enum lk_progress call_at_once(lk_vm_t *vm,
                                     lk_scope_t *self,
                                     struct lk_call *outer,
                                     lk_instr_t *msg,
                                     lk_obj_t *recv,
                                     lk_scope_t **left,
                                     lk_obj_t **result) {
    lk_instr_t *apply = msg->next, *code = NULL;
    bool is_bare = msg->type == LK_INSTRTYPE_SCOPEMSG,
         is_hooked = is_bare && vm->has_hooks && lk_instr_get_name_kind(msg) >= LK_NAMEKIND_ASSIGN;
    struct lk_call call = {
        .outer = outer, .depth = outer != NULL ? outer->depth + 1 : 0, .self = self, .msg = msg, .recv = recv};

    if (call.depth > LK_CALL_DEPTH || lk_scope_is_update(apply->next))
        return LK_PROGRESS_NONE;

    for (;;) {
        lk_scope_t *args = start_args(vm, self, apply);

        if (!do_at_once(vm, args, args->first, NULL, LK_BORROW_BLOCKS))
            return LK_PROGRESS_NONE;

        // The name is looked up each time, since what runs can change it
        lk_obj_t *owner;
        struct lk_slot *slot = is_hooked ? NULL
                               : is_bare ? find_variable(self->scope, msg, &owner)
                                         : lk_obj_find_cached(recv, msg, &owner);

        call.slotv = slot != NULL ? lk_obj_get_value_from_slot(recv, slot) : NULL;
        call.argc = VEC_ISINIT(&args->stack) ? VEC_COUNT(&args->stack) : 0;

        // Calls that are started, and what has to wait for one, always go the usual way
        if (CHKOPT(msg->opts, LK_INSTROSTART) || (vm->has_calls && is_waiting(args, recv, call.argc)))
            call.slotv = NULL;

        // What to call if none of the code runs here
        lk_func_t *found = NULL;

        call.func = find_relay(vm, args, apply, call.slotv);
        call.is_block = call.func != NULL;

        lk_lfunc_t *relay = LK_LFUNC(call.func);

        if (call.is_block) {
            if (relay->relay == LK_RELAY_EMPTY) {
                *result = vm->t_nil;
                return LK_PROGRESS_DONE;
            }

            lk_obj_t *chosen = VEC_ATPTR(&args->stack, relay->relay);

            if (is_borrowed(apply, chosen) && LK_FUNC(chosen)->cf.sigdef == NULL &&
                LK_FUNC(chosen)->cf.resultdef == NULL && lk_instr_read_is_simple_block(LK_LFUNC(chosen)->first))
                code = LK_LFUNC(chosen)->first;
            else
                code = NULL;

            found = call.func;

        } else {
            code = NULL;

            if (call.slotv != NULL && LK_OBJ_ISCALLABLE(call.slotv) &&
                (outer == NULL || (!apply->has_blocks && !LK_OBJ_ISCFUNC(call.slotv))))
                call.func = found = lk_func_find_case(LK_FUNC(call.slotv), args);

            if (found != NULL && call.argc <= 8 && is_worth_trying(found) &&
                (found->cf.result == NULL || outer == NULL))
                code = LK_LFUNC(found)->first;
        }

        if (code == NULL) {
            if (outer != NULL)
                return LK_PROGRESS_NONE;

            // Same as if the arguments ran one by one
            make_blocks(args, apply);
            args->next = NULL;
            self->current = apply;
            self->next = apply->next;

            if (args->first == NULL)
                vm->currinstr = apply;

            // Values have math that's quicker than calling anything
            bool is_found = found != NULL && !vm->has_calls && lk_instr_get_name_kind(msg) == LK_NAMEKIND_OTHER &&
                            !(call.argc == 1 && !is_bare && is_plain(vm, recv));

            *left = is_found ? start_found(vm, self, args, recv, call.slotv, found, LK_STRING(msg->v), is_bare)
                             : send_to(vm, self, args, recv, msg);
            return LK_PROGRESS_LEFT;
        }

        if (call.is_block) {
            VEC_EACH_PTR(&args->stack, i, v, call.args[i] = v);
            call.is_real = false;
            call.work = args;

            // The variables go away afterwards, and what's around it doesn't have them
            if (code->block.has_definitions) {
                call.work = lk_scope_new(vm);
                call.work->parent = args->scope;
            }

        } else {
            make_blocks(args, apply);

            if (VEC_ISINIT(&args->stack))
                VEC_EACH_PTR(&args->stack, i, v, call.args[i] = v);

            call.is_real = outer == NULL || outer->is_real;
            call.work = args;
            self->current = apply;
            self->next = apply->next;
            lk_func_bind_args(call.func, args, recv);
            start_call(vm, self, args, recv, call.slotv, call.func, LK_STRING(msg->v), is_bare);
        }

        if (run_steps(vm, &call, code, left, result) == LK_PROGRESS_LEFT) {
            code->block.misses += 8;

            if (code->block.misses >= 64)
                code->block.simplicity = LK_SIMPLICITY_OTHER;

            return LK_PROGRESS_LEFT;
        }

        if (code->block.misses > 0)
            code->block.misses--;

        vm->currscope = self;

        if (!call.is_block) {
            // The usual way raises the error
            if (args->result != NULL && !lk_func_is_match(*result, args->result)) {
                lk_scope_stack_push(args, *result);
                args->next = NULL;
                *left = vm->currscope = args;
                return LK_PROGRESS_LEFT;
            }

            lk_scope_finish(args);
            return LK_PROGRESS_DONE;
        }

        if (!relay->is_retrying)
            return LK_PROGRESS_DONE;

        // The statement starts over. Only the loop in run cleans up, so it gets a turn now and then
        self->current = apply;

        lk_instr_t *start = outer == NULL ? lk_scope_get_start(self) : msg;

        if (start != msg || vm->gc->newvalues > vm->gc->max_newvalues) {
            if (outer != NULL)
                return LK_PROGRESS_NONE;

            self->next = start;
            *left = self;
            return LK_PROGRESS_LEFT;
        }
    }
}

// For a message whose arguments are simple. Returns the scope that goes on, or NULL if they aren't
static lk_scope_t *send_at_once(lk_vm_t *vm, lk_scope_t *self, lk_instr_t *msg, lk_obj_t *recv) {
    lk_instr_t *apply = msg->next;

    if (apply == NULL || apply->type != LK_INSTRTYPE_APPLY || !is_simple(apply))
        return NULL;

    lk_scope_t *left;
    lk_obj_t *result;
    bool is_stacked = recv == NULL;

    if (is_stacked)
        recv = lk_scope_stack_pop(self);

    if (msg->type == LK_INSTRTYPE_SCOPEMSG && !lk_scope_is_update(apply->next) &&
        (lk_instr_get_name_kind(msg) == LK_NAMEKIND_DEFINE || msg->name_kind == LK_NAMEKIND_ASSIGN)) {
        lk_instr_t *first = LK_INSTR(apply->v);

        if (first != NULL && first->type == LK_INSTRTYPE_STRING && !apply->has_blocks) {
            lk_scope_t *args = start_args(vm, self, apply);

            if (do_at_once(vm, args, first->next, NULL, LK_BORROW_NOTHING) && VEC_ISINIT(&args->stack) &&
                VEC_COUNT(&args->stack) == 1 && !has_hook(vm, self->scope, msg, first) &&
                set_variable(vm, self->scope, msg, first, lk_scope_stack_peek(args), msg->comment)) {
                vm->currscope = self;
                self->current = apply;
                self->next = apply->next;
                lk_scope_stack_push(self, lk_scope_stack_peek(args));
                return self;
            }

            vm->currscope = self;
        }
    }

    switch (call_at_once(vm, self, NULL, msg, recv, &left, &result)) {
    case LK_PROGRESS_DONE:
        vm->currscope = self;
        self->current = apply;
        self->next = apply->next;
        lk_scope_stack_push(self, result);
        return self;

    case LK_PROGRESS_LEFT:
        return left;

    default:
        vm->currscope = self;
        vm->currinstr = msg;
        miss(apply);

        if (is_stacked)
            lk_scope_stack_push(self, recv);

        return NULL;
    }
}

// Returns the scope that goes on after an error, or NULL if nothing rescues it here
static lk_scope_t *find_rescue(lk_vm_t *vm) {
    lk_scope_t *from = vm->currscope;

    // This would recycle a call that led to the error, and the report still needs its arguments
    from->child = NULL;

    lk_scope_t *args = lk_scope_new(vm);

    args->caller = vm->errscope != NULL ? vm->errscope : from;
    lk_scope_stack_push(args, LK_OBJ(vm->lasterr));

    for (lk_scope_t *scope = from; scope != NULL; scope = scope->returnto) {
        struct lk_slot *slot = lk_obj_getslot(LK_OBJ(scope), LK_OBJ(vm->str_rescue));

        // It ends here either way
        lk_task_cancel_started(vm, scope);

        if (slot == NULL || scope->is_rescued)
            continue;

        lk_obj_t *rescue = lk_obj_get_value_from_slot(LK_OBJ(scope), slot);

        if (!LK_OBJ_ISFUNC(slot->check) || !LK_OBJ_ISCALLABLE(rescue))
            continue;

        lk_func_t *func = lk_func_match(LK_FUNC(rescue), args, args->self);

        // One without arguments is for all of them
        if (func == NULL && lk_func_takes(LK_FUNC(rescue), 0)) {
            vec_clear(&args->stack);
            func = lk_func_match(LK_FUNC(rescue), args, args->self);

            if (func == NULL)
                lk_scope_stack_push(args, LK_OBJ(vm->lasterr));
        }

        if (func == NULL)
            continue;

        // What it gives is what the call with the rescue gives
        args->receiver = LK_OBJ(scope);
        args->returnto = scope->returnto;
        args->func = rescue;
        args->is_rescue = scope->is_rescued = true;

        if (!LK_OBJ_ISCFUNC(LK_OBJ(func))) {
            call_func(vm, scope, func, args);

            if (args->result == NULL)
                args->result = scope->result;

            return args;
        }

        // One in C is done right away. This takes what it gives, and ends without running anything
        lk_scope_t *result = lk_scope_new(vm);

        result->first = scope->first;
        result->next = NULL;
        result->returnto = scope->returnto;
        result->result = scope->result;
        result->caller = args->caller;
        args->caller = args->returnto = result;
        vm->currscope = args;
        return call_func(vm, result, func, args);
    }

    return NULL;
}

// Runs && and the ones like it, with the left side on the stack. Returns NULL if that one has its own
static lk_scope_t *do_logic(lk_vm_t *vm, lk_scope_t *self, lk_instr_t *msg) {
    lk_instr_t *apply = msg->next;
    lk_obj_t *answer = NULL;
    struct lk_slot *slot;
    enum lk_decision decision;

    if (self->asked == msg)
        answer = lk_scope_stack_pop(self);

    // Either side of this may be a call that was started. Once it's done, this runs again
    lk_obj_t *top = answer != NULL ? answer : lk_scope_stack_pop(self);
    lk_task_t *t = vm->has_calls ? lk_task_of(top) : NULL;

    if (t != NULL && (top = get_done(vm, t)) == NULL) {
        self->next = msg;
        return lk_task_pause(vm, self, NULL, t);
    }

    self->asked = NULL;

    if (answer != NULL) {
        if (top != vm->t_true && top != vm->t_false)
            lk_vm_raise_cstr(vm,
                             "%s must give True or False, not %s",
                             msg->name_kind == LK_NAMEKIND_NIL_OR ? vm->str_nilP : vm->str_to_boolean,
                             lk_check_describe(top));

        decision = decide_by(msg->name_kind, (top == vm->t_true) != (msg->name_kind == LK_NAMEKIND_NIL_OR));

    } else {
        lk_scope_stack_push(self, top);
        decision = decide(vm, msg, top, &slot);
    }

    if (decision == LK_DECISION_OWN)
        return NULL;

    lk_obj_t *left = lk_scope_stack_peek(self);

    if (decision == LK_DECISION_ASK) {
        lk_str_t *question = msg->name_kind == LK_NAMEKIND_NIL_OR ? vm->str_nilP : vm->str_to_boolean;
        lk_obj_t *slotv = slot != NULL ? lk_obj_get_value_from_slot(left, slot) : NIL;

        self->asked = self->next = msg;

        // Not a function, so it's a wrong answer
        if (!LK_OBJ_ISCALLABLE(slotv) || lk_task_of(slotv) != NULL) {
            lk_scope_stack_push(self, slotv);
            return self;
        }

        lk_scope_t *args = lk_scope_new(vm);
        lk_func_t *func = lk_func_match(LK_FUNC(slotv), args, left);

        if (func == NULL)
            lk_func_raise_mismatch(LK_FUNC(slotv), args, question);

        return start_call(vm, self, args, left, slotv, func, question, false);
    }

    self->current = apply;
    self->next = apply->next;
    lk_scope_stack_pop(self);

    if (decision == LK_DECISION_LEFT) {
        lk_scope_stack_push(self, get_left(vm, msg, left));
        return self;
    }

    lk_scope_t *right = start_args(vm, self, apply);

    right->type = LK_SCOPETYPE_RIGHT;

    if (is_simple(apply)) {
        if (do_at_once(vm, right, right->first, NULL, LK_BORROW_NOTHING) && VEC_COUNT(&right->stack) == 1) {
            lk_scope_stack_push(self, lk_scope_stack_peek(right));
            vm->currscope = self;
            return self;
        }

        miss(apply);
        vm->currscope = right;
        vm->currinstr = apply;
        right->current = NULL;

        if (VEC_ISINIT(&right->stack))
            vec_clear(&right->stack);
    }

    return right;
}

// Runs one instruction, and returns the scope that goes on
static lk_scope_t *run_instr(lk_vm_t *vm, lk_scope_t *self, lk_instr_t *instr) {
    vm->stat.totalinstrs++;
    vm->currinstr = self->current = instr;
    self->next = instr->next;

    switch (instr->type) {
    // Messages wait on the stack for their arguments
    case LK_INSTRTYPE_SELFMSG:
    case LK_INSTRTYPE_SCOPEMSG:
    case LK_INSTRTYPE_SLOTMSG:
    case LK_INSTRTYPE_APPLYMSG: {
        bool has_args = CHKOPT(instr->opts, LK_INSTROHASMSGARGS);
        lk_obj_t *recv = NULL;

        if (instr->type == LK_INSTRTYPE_SELFMSG)
            recv = self->self != NULL ? self->self : NIL;

        else if (instr->type == LK_INSTRTYPE_SCOPEMSG)
            recv = LK_OBJ(self->scope);

        else if (has_args && instr->type == LK_INSTRTYPE_APPLYMSG) {
            lk_scope_t *next = lk_instr_is_logic(instr) ? do_logic(vm, self, instr) : NULL;

            if (next != NULL)
                return next;

            if (do_basic_at_once(vm, self, instr))
                return self;
        }

        if (!has_args)
            return send_to(vm, self, NULL, recv != NULL ? recv : lk_scope_stack_pop(self), instr);

        lk_scope_t *next = instr->type != LK_INSTRTYPE_SLOTMSG ? send_at_once(vm, self, instr, recv) : NULL;

        if (next != NULL)
            return next;

        if (recv != NULL)
            lk_scope_stack_push(self, recv);

        lk_scope_stack_push(self, LK_OBJ(instr));
        return self;
    }

    case LK_INSTRTYPE_APPLY:
    case LK_INSTRTYPE_LIST: {
        lk_scope_t *items = start_args(vm, self, instr);

        if (instr->type == LK_INSTRTYPE_LIST && is_simple(instr)) {
            if (do_at_once(vm, items, items->first, NULL, LK_BORROW_NOTHING)) {
                lk_scope_stack_push(self, LK_OBJ(lk_scope_stack_to_list(items)));
                vm->currscope = self;
                return self;
            }

            miss(instr);
            vm->currinstr = instr;
            items->current = NULL;
            vec_clear(&items->stack);
        }

        return items;
    }

    // "literals" are actually generators
    case LK_INSTRTYPE_NUMBER:
    case LK_INSTRTYPE_STRING:
    case LK_INSTRTYPE_CHAR:
        lk_scope_stack_push(self, lk_obj_clone(instr->v));
        return self;

    case LK_INSTRTYPE_FUNC:
        lk_scope_stack_push(self, make_func(self, instr));
        return self;

    // Read more instructions from the parser
    case LK_INSTRTYPE_MORE:
        self->next = read_more(self, LK_PARSER(instr->v));
        return self;

    default:
        BUG("Invalid instruction type");
    }
}

static noreturn void raise_result(lk_scope_t *ended, lk_obj_t *result) {
    // The mistake is in the function, not in whatever it called last
    if (ended->current != NULL)
        LK_VM(ended)->currinstr = ended->current;

    lk_func_raise_result(ended->result, ended->returnto, result);
}

// Hands what a scope made to the one that it returns to, and returns the scope that goes on
static lk_scope_t *end_scope(lk_vm_t *vm, lk_scope_t *ended) {
    lk_scope_t *self = ended->returnto;

    switch (ended->type) {
    case LK_SCOPETYPE_RETURN: {
        lk_scope_t *other = ended->has_started || ended->is_rescue ? lk_task_wait_for_started(vm, ended) : NULL;

        if (other != NULL)
            return other;

        // Without any code, all that's on the stack are the arguments
        lk_obj_t *result = ended->first != NULL ? lk_scope_stack_peek(ended) : NIL;

        // With a type, what it gives has to be there
        if (vm->has_calls && ended->result != NULL && lk_task_of(result) != NULL) {
            lk_task_t *t = lk_task_of(result);

            vm->currscope = ended;
            result = get_done(vm, t);

            if (result == NULL)
                return lk_task_pause(vm, ended, NULL, t);

            lk_scope_stack_push(ended, result);
        }

        if (ended->result != NULL && !lk_func_is_match(result, ended->result))
            raise_result(ended, result);

        lk_scope_stack_push(self, result);
        vm->currscope = self;
        lk_scope_finish(ended);
        return self;
    }

    // It's for what it does to the object, and not for what it gives
    case LK_SCOPETYPE_DO:
        lk_scope_stack_push(self, ended->receiver);
        vm->currscope = self;
        lk_scope_finish(ended);
        return self;

    // The caller starts over, so there's no value for it yet
    case LK_SCOPETYPE_RETRY:
        vm->currscope = self;
        lk_scope_finish(ended);
        return self;

    case LK_SCOPETYPE_LIST:
        lk_scope_stack_push(self, LK_OBJ(lk_scope_stack_to_list(ended)));
        vm->currscope = self;
        return self;

    case LK_SCOPETYPE_APPLY:
        return send(vm, self, ended);

    // Can have more if there's a list with a * after the sign
    case LK_SCOPETYPE_RIGHT:
        if (!VEC_ISINIT(&ended->stack) || VEC_COUNT(&ended->stack) != 1)
            lk_vm_raise_cstr(vm, "%s needs one value after it", self->current->prev->v);

        lk_scope_stack_push(self, lk_scope_stack_peek(ended));
        vm->currscope = self;
        return self;

    // Some of the fields before it are done, and the rest happens in C
    case LK_SCOPETYPE_FIELD: {
        lk_scope_t *local = self;

        self = local->returnto;
        vm->currscope = local;
        lk_scope_stack_push(self, lk_record_end_value(local, ended->first, lk_scope_stack_peek(ended)));
        vm->currscope = self;
        lk_scope_finish(local);
        return self;
    }

    // The call that gives what to take the item from is done
    case LK_SCOPETYPE_ITEM: {
        lk_obj_t *from = lk_scope_stack_pop(ended);

        if (!LK_OBJ_ISCALLABLE(from) && lk_obj_find_slot(from, LK_OBJ(vm->str_at), false, NULL) == NULL)
            lk_vm_raise_cstr(vm,
                             "%s takes no arguments, and what it gives has no items: %s",
                             lk_instr_message(LK_OBJ(self->current)),
                             lk_check_describe(from));

        ended->type = LK_SCOPETYPE_APPLY;
        lk_scope_stack_push(self, from);
        return send(vm, self, ended);
    }

    default:
        BUG("Invalid scope type");
    }
}

#include "exec.h"

// Goes on until a scope ends that has nothing to return to, and returns that one
static lk_scope_t *run(lk_vm_t *vm, lk_scope_t *self) {
    lk_gc_t *gc = vm->gc;

    for (;;) {
#ifdef LK_GC_STRESS
        lk_gc_stress(gc);
#endif

        if (gc->newvalues > gc->max_newvalues) {
            // The next one is close, for code that rescues this
            if (vm->call_limit != 0 && vm->stat.totalscopes >= vm->call_limit) {
                vm->call_limit = vm->stat.totalscopes + 100;
                lk_vm_raise_cstr(vm, "This takes too long");
            }

            if (gc->isrunning && gc->holds == 0)
                lk_gc_collect(gc);

            // What's held back is still collected right after
            if (gc->holds == 0) {
                vm->objects_made += (int64_t)gc->newvalues;

                // Counted here, since this doesn't happen often. That makes it free for everything else
                if (vm->object_limit > 0) {
                    if (vm->object_limit <= gc->newvalues) {
                        gc->newvalues = 0;

                        // Saying where it was needs some too, and it can happen again if the program rescues this
                        vm->object_limit = 1000000;
                        vm->was_limit_reached = true;
                        vm->currscope = self;
                        lk_vm_raise_cstr(vm, "This took too long");
                    }

                    vm->object_limit -= gc->newvalues;
                }

                gc->newvalues = 0;
            }
        }

        if (self->next != NULL) {
            lk_scope_t *next = enter_exec(vm, self, self->next);

            if (next == NULL)
                next = run_instr(vm, self, self->next);

            // Otherwise it would start at the same one again
            else if (vm->exec_home->is_before && next->next != NULL)
                next = run_instr(vm, next, next->next);

            self = next;

        } else if (self->returnto != NULL)
            self = end_scope(vm, self);
        else {
            lk_scope_t *other = lk_task_wait_for_started(vm, self);

            if (other != NULL)
                self = other;

            else if (vm->task == NULL || vm->task->is_main)
                return self;

            else
                self = lk_task_end(vm, self);
        }
    }
}

void lk_vm_do_eval_func(lk_vm_t *vm) {
    if (vm->exec != NULL)
        leave_for_other(vm->exec, vm->currscope);

    check_stack_for_call(vm);

    lk_scope_t *self = vm->currscope;
    struct lk_rescue rescue;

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
            self = lk_task_fail(vm);

        if (self == NULL) {
            lk_task_leave(vm);
            vm->rescue = rescue.prev;
            vm->rsrc = vm->rescue != NULL ? vm->rescue->rsrc : NULL;

            // Keep looking from the call that got here, like the one to do in x.do { raise(y) }
            vm->currscope = rescue.scope;
            raise_again(vm);
        }
    }

    // The value goes on the stack of the scope
    if (vm->eval_wait != NULL) {
        lk_task_t *on = vm->eval_wait;

        vm->eval_wait = NULL;
        self = lk_task_pause(vm, self, NULL, on);
    }

    self = run(vm, self);
    lk_task_leave(vm);
    vm->rescue = rescue.prev;

    // A rescue can end in a scope that's further in, so its caller isn't always the one that got here
    vm->currscope = rescue.scope;
    lk_scope_finish(self);
}

// Calls set! of an object with where the item is and its new value. Returns false if there's none that takes those
bool lk_vm_call_set(lk_vm_t *self, lk_obj_t *recv, lk_list_t *key, lk_obj_t *v) {
    lk_scope_t *local = self->currscope;

    // Has nothing to run. This only takes what set! gives, also if that comes from a return in a block
    lk_scope_t *result = lk_scope_new(self);

    result->first = result->next = NULL;
    result->returnto = NULL;

    // The caller still gives this to the program, even if set! doesn't keep it
    lk_scope_stack_push(result, v);

    lk_scope_t *args = lk_scope_new(self);
    lk_obj_t *name = LK_OBJ(lk_str_new_from_cstr(self, "set!"));
    struct lk_lookup lookup;
    lk_func_t *func = NULL;

    VEC_EACH_PTR(VEC(key), i, item, lk_scope_stack_push(args, item));
    lk_scope_stack_push(args, v);
    lk_lookup_init(&lookup, recv, true, false);

    for (lk_obj_t *at = recv; at != NULL && func == NULL; at = lk_lookup_next(&lookup)) {
        struct lk_slot *slot = lk_obj_getslot(at, name);
        lk_obj_t *slotv = slot != NULL ? lk_obj_get_value_from_slot(recv, slot) : NULL;

        if (slotv != NULL && LK_OBJ_ISCALLABLE(slotv)) {
            args->func = slotv;
            func = lk_func_match(LK_FUNC(slotv), args, recv);
        }
    }

    if (func != NULL) {
        args->receiver = recv;

        // An error goes on to whoever wanted the change
        if (call_func(self, result, func, args) == args) {
            args->caller = local;
            lk_vm_do_eval_func(self);
        }
    }

    self->currscope = local;
    return func != NULL;
}

void lk_vm_raise_cstr(lk_vm_t *self, const char *message, ...) {
    lk_vm_leave_exec(self);

    lk_obj_t *err = lk_obj_alloc(self->t_err);
    lk_str_t *msg = LK_STRING(lk_obj_alloc(self->t_str));
    va_list ap;

    if (self->currinstr != NULL)
        lk_obj_set_slot_by_cstr(err, "instr", NULL, LK_OBJ(self->currinstr));

    va_start(ap, message);

    for (; *message != '\0'; message++) {
        if (*message == '%') {
            message++;
            switch (*message) {
            case 's':
                vec_concat(VEC(msg), VEC(va_arg(ap, lk_str_t *)));
                break;
            }
        } else {
            vec_str_push(VEC(msg), *message);
        }
    }

    va_end(ap);
    lk_obj_set_slot_by_cstr(err, "message", NULL, LK_OBJ(msg));
    lk_vm_raise_err(self, err);
}

void lk_vm_raise_errno(lk_vm_t *self) {
    lk_obj_t *err = lk_obj_alloc(self->t_err);

    lk_obj_set_slot_by_cstr(err, "message", NULL, LK_OBJ(lk_str_new_from_cstr(self, strerror(errno))));
    lk_vm_raise_err(self, err);
}

// For an error from a call that was started with ~, which keeps where it came from
void lk_vm_raise_from(lk_vm_t *self, lk_obj_t *err, lk_scope_t *scope) {
    self->lasterr = err;
    self->errscope = scope;
    raise_again(self);
}

void lk_vm_raise_err(lk_vm_t *self, lk_obj_t *err) {
    lk_vm_leave_exec(self);
    self->lasterr = err;
    self->errscope = self->currscope;
    raise_again(self);
}

void lk_vm_exit(lk_vm_t *self) {
    lk_vm_free(self);
    exit(EXIT_SUCCESS);
}

// Lets the library print the error, which can show the calls that led to it
static bool report(lk_vm_t *self, lk_obj_t *err) {
    struct lk_slot *slot = lk_obj_getslot(LK_OBJ(self->global), LK_OBJ(self->str_rescue));
    lk_obj_t *rescue = slot != NULL ? lk_obj_get_value_from_slot(LK_OBJ(self->global), slot) : NULL;
    lk_func_t *func;
    lk_scope_t *args;

    if (rescue == NULL || !LK_OBJ_ISFUNC(rescue) || self->errscope == NULL)
        return false;

    self->reported = err;
    self->currscope = self->errscope;
    self->currscope->child = NULL;
    args = lk_scope_new(self);
    args->limit = args->promise = 0;
    lk_scope_stack_push(args, err);
    func = lk_func_match(LK_FUNC(rescue), args, args->self);

    if (func == NULL || !LK_OBJ_ISLFUNC(LK_OBJ(func)))
        return false;

    // Programs can't see this part, since it can be about the code of whoever runs them
    lk_obj_t *instr = lk_obj_get_value_by_cstr(err, "instr");

    fflush(stdout);

    if (instr != NULL && LK_OBJ_ISINSTR(instr) && LK_INSTR(instr)->rsrc != NULL) {
        vec_print_tostream(VEC(LK_INSTR(instr)->rsrc), stderr);
        fprintf(stderr, ":%i: ", LK_INSTR(instr)->line);
    }

    args->func = rescue;
    call_func(self, args, func, args);
    args->returnto = NULL;
    lk_vm_do_eval_func(self);
    return true;
}

void lk_vm_abort(lk_vm_t *self, lk_obj_t *err) {
    // The report can fail too, and then the first error is still the one to show
    if (self->reported != NULL) {
        err = self->reported;
        fprintf(stderr, "The report of this error failed\n");

    } else if (err != NULL && report(self, err)) {
        lk_vm_free(self);
        exit(EXIT_FAILURE);
    }

    if (err != NULL) {
        struct lk_slot *slot = lk_obj_get_slot_from_any(err, LK_OBJ(self->str_type));
        lk_str_t *type = LK_STRING(lk_obj_get_value_from_slot(err, slot));
        lk_obj_t *instr_obj = lk_obj_get_value_by_cstr(err, "instr");
        lk_instr_t *expr = (instr_obj != NULL && instr_obj != self->t_nil) ? LK_INSTR(instr_obj) : NULL;
        lk_obj_t *msg_obj = lk_obj_get_value_by_cstr(err, "message");
        int i = 0;

        vec_print_tostream(VEC(type), stdout);

        if (expr == NULL) {
            fprintf(stdout, "\n* rsrc: (no instr)");

        } else {
            fprintf(stdout, "\n* rsrc: ");
            if (expr->rsrc != NULL)
                vec_print_tostream(VEC(expr->rsrc), stdout);
            else
                fprintf(stdout, "(null)");
            fprintf(stdout, "\n* line: %i", expr->line);

            while (expr->prev != NULL) {
                expr = expr->prev;
                i++;
            }

            fprintf(stdout, "\n* instruction(%i): ", i);
            lk_instr_print(expr);
        }

        fprintf(stdout, "\n* text: ");
        if (msg_obj != NULL && msg_obj != self->t_nil)
            vec_print_tostream(
                VEC(LK_OBJ_ISTYPE(msg_obj, self->t_str) ? LK_STRING(msg_obj) : lk_check_describe(msg_obj)), stdout);
        printf("\n");

    } else {
        printf("Unknown err!\n");
    }

    lk_vm_free(self);
    exit(EXIT_FAILURE);
}
