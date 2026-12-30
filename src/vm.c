#include "vm.h"
#include "bool.h"
#include "char.h"
#include "charset.h"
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

// What's waiting to be written would be written by both otherwise
static pid_t flush_and_fork(void) {
    fflush(NULL);
    return fork();
}

static void fork_vm(lk_obj_t *self, lk_scope_t *local) {
    pid_t child = flush_and_fork();

    if (child == -1)
        lk_vm_raise_errno(VM);

    RETURN(lk_num_new_from_int(VM, (int)child));
}

static void fork_vm_f(lk_obj_t *self, lk_scope_t *local) {
    pid_t child = flush_and_fork();

    if (child == -1)
        lk_vm_raise_errno(VM);

    if (child > 0)
        RETURN(lk_num_new_from_int(VM, (int)child));

    else {
        lk_lfunc_t *lf = lk_func_check_link(ARG(0));
        lk_scope_t *fr = lk_scope_new(VM);

        fr->first = fr->next = lf->first;
        fr->receiver = fr->self = self;
        fr->func = LK_OBJ(lf);
        fr->returnto = NULL;
        fr->parent = lf->scope;
        fr->world = lf->scope->world;
        lk_vm_do_eval_func(VM);
        lk_vm_exit(VM);
        DONE;
    }
}

static void sleep_vm_num(lk_obj_t *self, lk_scope_t *local) {
    double seconds = CNUMBER(ARG(0));

    // Also true for something that isn't a number
    if (!(seconds >= 0))
        lk_vm_raise_cstr(VM, "Cannot sleep for less than nothing");

    // That's 68 years, and fits everywhere
    if (seconds > INT32_MAX)
        seconds = INT32_MAX;

    struct timespec left = {.tv_sec = (time_t)seconds};
    left.tv_nsec = (long)((seconds - (double)left.tv_sec) * 1e9);

    while (nanosleep(&left, &left) == -1 && errno == EINTR) {
    }

    RETURN(self);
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

// Tells objects apart without giving them a number, which the program would see
static void address_of_vm_obj(lk_obj_t *self, lk_scope_t *local) {
    RETURN(lk_num_new_from_double(VM, (double)(uintptr_t)ARG(0)));
}

static void wait_vm(lk_obj_t *self, lk_scope_t *local) {
    int status;
    pid_t child = wait(&status);

    RETURN(lk_num_new_from_int(VM, (int)child));
}

void lk_vm_lib_init(lk_vm_t *vm) {
    lk_obj_t *tvm = vm->t_vm, *f = vm->t_func, *num = vm->t_num, *str = vm->t_str;

    lk_global_set("VirtualMachine", tvm);
    lk_obj_set_cfunc_lk(tvm, "address of", address_of_vm_obj, vm->t_obj, NULL);
    lk_obj_set_cfunc_lk(tvm, "exit", exit_vm, NULL);
    lk_obj_set_cfunc_lk(tvm, "exit", exit_vm_num, num, NULL);
    lk_obj_set_cfunc_lk(tvm, "fork", fork_vm, NULL);
    lk_obj_set_cfunc_lk(tvm, "fork", fork_vm_f, f, NULL);
    lk_obj_set_cfunc_lk(tvm, "number from", number_from_vm_num, num, NULL);
    lk_obj_set_cfunc_lk(tvm, "sleep", sleep_vm_num, num, NULL);
    lk_obj_set_cfunc_lk(tvm, "seconds since epoch", seconds_since_epoch_vm, NULL);
    lk_obj_set_cfunc_lk(tvm, "seconds west of utc", seconds_west_of_utc_vm, NULL);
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

lk_vm_t *lk_vm_new(void) {
    lk_vm_t *self = mem_alloc(sizeof(lk_vm_t));

    self->stack_start = __builtin_frame_address(0);
    self->lookup_version = 1;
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
    lk_mirror_type_init(self);
    lk_func_type_init(self);
    lk_instr_type_init(self);
    lk_list_type_init(self);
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
    return self;
}

void lk_vm_free(lk_vm_t *self) {
    lk_gc_free_all(self->gc);

    for (int i = 0; i < LK_VM_NAMES; i++) {
        if (VEC_ISINIT(&self->names[i]))
            vec_fin(&self->names[i]);
    }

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
        HT_EACH(type->o.slots, i, {
            struct lk_slot *slot = LK_SLOT(HT_ITEM_VALUEPTR(i));
            lk_obj_t *v = lk_obj_get_value_from_slot(type, slot);

            lk_obj_freeze(LK_OBJ(i->key));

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

    HT_EACH(self->global->o.slots, i, {
        struct lk_slot *slot = LK_SLOT(HT_ITEM_VALUEPTR(i));

        if (LK_SLOT_CHECKOPTION(slot, LK_SLOTOPTION_READONLY))
            freeze_type(lk_obj_get_value_from_slot(LK_OBJ(self->global), slot));
    });
}

// eval
static lk_scope_t *eval(lk_vm_t *self, lk_str_t *code) {
    lk_parser_t *p = lk_parser_new(self);
    lk_instr_t *func = lk_parser_parse(p, code);
    lk_scope_t *fr = lk_scope_new(self);

    // Functions in the code keep its scope, so what's around it can't be the call to include, which is
    // recycled for the next call. Use the scope that made the call instead
    if (fr->parent->caller != NULL)
        fr->parent = fr->parent->caller->scope != NULL ? fr->parent->caller->scope : fr->parent->caller;

    lk_obj_add_ref(LK_OBJ(fr), LK_OBJ(fr->parent));
    fr->first = fr->next = func;
    fr->returnto = NULL;
    lk_vm_do_eval_func(self);
    return fr;
}

lk_scope_t *lk_vm_eval_file(lk_vm_t *self, const char *file, const char *base) {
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
                fr = eval(self, lk_str_new_from_read(self, src));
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

lk_scope_t *lk_vm_eval_str(lk_vm_t *self, const char *code) {
    lk_scope_t *fr;
    struct lk_rsrcchain rsrc;

    rsrc.isstr = 1;
    rsrc.rsrc = lk_str_new_from_cstr(self, code);
    rsrc.prev = self->rsrc;
    self->rsrc = &rsrc;
    fr = eval(self, rsrc.rsrc);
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
            lk_scope_set_last_read(args->returnto, recv, A(0), true);

        lk_scope_stack_push(args->returnto, result);

    } else {
        cf->cfunc.lk(recv, args);
    }

#undef A
    vm->currscope = self;
}

// Starts a call, whose arguments are on the stack of args. Returns the scope that goes on: the new one for code in
// Link, and the one that made the call for a function in C, which is done by then
static inline lk_scope_t *call_func(lk_vm_t *vm, lk_scope_t *self, lk_func_t *func, lk_scope_t *args) {
    args->argc = VEC_ISINIT(&args->stack) ? VEC_COUNT(&args->stack) : 0;

    if (func->cf.bound != NULL)
        args->receiver = func->cf.bound;

    if (LK_OBJ_ISCFUNC(LK_OBJ(func))) {
        call_cfunc(vm, self, LK_CFUNC(func), args);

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

static noreturn void raise_not_found(lk_vm_t *vm, lk_obj_t *recv, lk_str_t *name, bool is_bare) {
    if (LK_OBJ_ISINSTANCE(recv))
        lk_record_raise_no_field(recv, name);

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
static inline struct lk_slot *
find_variable(lk_scope_t *scope, lk_str_t *name, struct lk_cache *cache, lk_obj_t **owner) {
    uint32_t hash = lk_obj_hash_code(name);

    for (;; scope = scope->parent) {
        ht_t *slots = scope->o.slots;
        ht_item_t *item = slots != NULL ? ht_get_hashed(slots, name, hash) : NULL;

        if (item != NULL) {
            *owner = LK_OBJ(scope);
            return LK_SLOT(HT_ITEM_VALUEPTR(item));
        }

        if (scope->parent == NULL)
            return lk_obj_find_cached(LK_OBJ(scope), LK_OBJ(name), cache, owner);
    }
}

// Returns the value or word that's the only argument, or NULL if there's more to it
static inline lk_instr_t *get_only_arg(lk_instr_t *msg) {
    lk_instr_t *apply = msg->next, *arg;

    if (!CHKOPT(msg->opts, LK_INSTROHASMSGARGS) || apply == NULL || apply->type != LK_INSTRTYPE_APPLY ||
        apply->opts & LK_INSTROHASWORDS || (arg = LK_INSTR(apply->v)) == NULL || arg->next != NULL)
        return NULL;

    switch (arg->type) {
    case LK_INSTRTYPE_NUMBER:
    case LK_INSTRTYPE_STRING:
    case LK_INSTRTYPE_CHAR:
        return arg;
    case LK_INSTRTYPE_SCOPEMSG:
        return arg->opts & (LK_INSTROHASMSGARGS | LK_INSTROISGET) ? NULL : arg;
    default:
        return NULL;
    }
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
    lk_instr_t *arg = first != NULL ? get_only_arg(first) : NULL, *second = arg != NULL ? first->next->next : NULL;

    func->is_steps_known = true;

    if (second == NULL || second->type != LK_INSTRTYPE_APPLYMSG || first->type != LK_INSTRTYPE_APPLYMSG ||
        self->type != LK_INSTRTYPE_SCOPEMSG || self->opts & (LK_INSTROHASMSGARGS | LK_INSTROISGET) ||
        vec_str_cmp_cstr(VEC(self->v), "SELF") != 0)
        return NULL;

    if (sig == NULL || sig->name == NULL || sig->isself || sig->parts != NULL || arg->type != LK_INSTRTYPE_SCOPEMSG ||
        !VEC_EQ(VEC(arg->v), VEC(sig->name)))
        return NULL;

    if (CHKOPT(second->opts, LK_INSTROHASMSGARGS)) {
        lk_instr_t *number = get_only_arg(second);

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
    struct lk_slot *slot = lk_obj_find_cached(self, msg->v, &msg->cache, &owner);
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
            int length = VEC_COUNT(VEC(left));

            if (at < INT_MIN || at > INT_MAX)
                return false;

            if (at < 0)
                at += length;

            if (at < 0 || at >= length)
                *res = vm->t_nil;

            else if (view == vm->t_list->o.view)
                *res = VEC_ATPTR(VEC(left), at);

            else
                *res = LK_OBJ(lk_char_new(vm, *(uint8_t *)VEC_AT(VEC(left), at)));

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

    if (slot == NULL || lk_obj_is_frozen(place) || LK_SLOT_CHECKOPTION(slot, LK_SLOTOPTION_READONLY) ||
        !lk_check_fits(v, slot->check))
        return false;

    lk_obj_set_value_on_slot(place, slot, v);
    return true;
}

static bool do_step(lk_vm_t *vm, lk_instr_t *msg, lk_obj_t *left, lk_obj_t *right, num_t *num, lk_obj_t **result) {
    lk_obj_t *func = get_basic(left, msg);

    return func != NULL && LK_OBJ_ISCFUNC(func) && !LK_CFUNC(func)->is_update &&
           calc(vm, LK_CFUNC(func)->basic, left, right, num, result);
}

static lk_obj_t *do_steps(lk_vm_t *vm, lk_lfunc_t *func, lk_obj_t *left, lk_obj_t *right) {
    lk_instr_t *first = get_steps(func), *second = first != NULL ? first->next->next : NULL;
    lk_obj_t *result = NULL, *owner;
    num_t num;

    // Something else can be called with the same name inside, since the caller already said that it's a plain value
    if (first == NULL || !lk_sig_is_match(VEC_ATPTR(func->cf.sigs, 0), right) ||
        !do_step(vm, first, left, right, &num, &result))
        return NULL;

    if (CHKOPT(second->opts, LK_INSTROHASMSGARGS)) {
        // Only the numbers from <=> are compared to one
        if (result != NULL)
            return NULL;

        lk_num_t between = {.o = LK_NUMBER(LK_INSTR(second->next->v)->v)->o, .data = num};

        between.o.view = (num.type == NUM_TYPE_INT ? vm->t_int : vm->t_float)->o.view;

        if (!do_step(vm, second, LK_OBJ(&between), LK_INSTR(second->next->v)->v, &num, &result))
            return NULL;

    } else {
        struct lk_slot *slot = result != NULL ? lk_obj_find_cached(result, second->v, &second->cache, &owner) : NULL;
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
        return do_steps(vm, LK_LFUNC(func), left, right);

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
    lk_instr_t *arg = get_only_arg(msg), *apply = msg->next;

    if (arg == NULL || !VEC_ISINIT(&self->stack) || VEC_COUNT(&self->stack) == 0)
        return false;

    lk_obj_t *left = lk_scope_stack_peek(self), *right = arg->v;

    if (!is_plain(vm, left))
        return false;

    if (arg->type == LK_INSTRTYPE_SCOPEMSG) {
        lk_obj_t *owner;
        struct lk_slot *slot = find_variable(self->scope, LK_STRING(arg->v), &arg->cache, &owner);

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

    // Like if when it's false
    if (func->relay == LK_RELAY_EMPTY) {
        start_call(vm, self, args, recv, slotv, LK_FUNC(func), name, is_bare);
        args->unbound = func;
        return args;
    }

    lk_instr_t *apply = func->first->next, *retry = apply->next;
    lk_obj_t *block = VEC_ATPTR(&args->stack, func->relay), *owner;
    lk_func_t *found = NULL;

    if (retry != NULL) {
        struct lk_slot *slot = find_variable(func->scope, LK_STRING(retry->v), &retry->cache, &owner);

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
    bool is_bare = msg != NULL && msg->type == LK_INSTRTYPE_SCOPEMSG;

    // x = 1 and x : Number go to whoever wants to know about them instead
    if (is_bare && args != NULL && (hook = get_hook(vm, msg, args)) != NULL &&
        (r = lk_scope_find_hook(LK_SCOPE(recv), args, hook)) != NULL) {
        recv = r;
        msgn = hook;
        is_bare = false;
    }

    if (msg == NULL && LK_OBJ_ISCALLABLE(recv))
        return call_value(vm, self, recv, args);

    bool is_get = msg != NULL && CHKOPT(msg->opts, LK_INSTROISGET);

    if (args != NULL && !is_bare && msg != NULL && is_plain(vm, recv) && VEC_ISINIT(&args->stack) &&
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
    if (msg != NULL && msgn == LK_STRING(msg->v)) {
        struct lk_slot *slot = is_bare ? find_variable(LK_SCOPE(recv), msgn, &msg->cache, &r)
                                       : lk_obj_find_cached(recv, LK_OBJ(msgn), &msg->cache, &r);
        lk_obj_t *slotv = slot != NULL ? lk_obj_get_value_from_slot(recv, slot) : NULL;

        if (slotv != NULL && LK_OBJ_ISCALLABLE(slotv) &&
            (args != NULL || (!is_get && is_called_without_arguments(self, slot)))) {
            if (args == NULL && LK_OBJ_ISCFUNC(slotv) && LK_CFUNC(slotv)->basic == LK_BASIC_SIZE &&
                is_plain(vm, recv) && LK_FUNC(slotv)->cf.bound == NULL && !lk_scope_is_update(self->next)) {
                lk_scope_stack_push(self, LK_OBJ(lk_num_new_from_int(vm, VEC_COUNT(VEC(recv)))));
                return self;
            }

            if (args == NULL)
                args = lk_scope_new(vm);

            lk_func_t *func = lk_func_find_case(LK_FUNC(slotv), args);

            if (func != NULL) {
                lk_scope_t *next = LK_OBJ_ISLFUNC(LK_OBJ(func))
                                       ? start_relay(vm, self, args, recv, slotv, LK_LFUNC(func), msgn, is_bare)
                                       : NULL;

                if (next != NULL)
                    return next;

                lk_func_bind_args(func, args, recv);
                return start_call(vm, self, args, recv, slotv, func, msgn, is_bare);
            }

        } else if (slotv != NULL && is_bare && args == NULL) {
            lk_scope_set_last_read(self, r, LK_OBJ(msgn), false);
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
            ht_item_t *si = r->o.slots != NULL ? ht_get_hashed(r->o.slots, msgn, hash) : NULL;

            if (si == NULL)
                continue;

            struct lk_slot *slot = LK_SLOT(HT_ITEM_VALUEPTR(si));
            lk_obj_t *slotv = lk_obj_get_value_from_slot(recv, slot);

            if (LK_OBJ_ISCALLABLE(slotv) && (args != NULL || (!is_get && is_called_without_arguments(self, slot)))) {
                if (args == NULL)
                    args = lk_scope_new(vm);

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

                return start_call(vm, self, args, recv, slotv, func, msgn, is_bare);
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

            lk_scope_set_last_read(self, r, LK_OBJ(msgn), false);
            lk_scope_stack_push(self, slotv);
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

// Returns the scope that goes on after an error, or NULL if nothing rescues it here
static lk_scope_t *find_rescue(lk_vm_t *vm) {
    lk_scope_t *from = vm->currscope;

    // This would recycle a call that led to the error, and the report still needs its arguments
    from->child = NULL;

    lk_scope_t *args = lk_scope_new(vm);

    lk_scope_stack_push(args, LK_OBJ(vm->lasterr));

    for (lk_scope_t *scope = from; scope != NULL; scope = scope->returnto) {
        struct lk_slot *slot = lk_obj_getslot(LK_OBJ(scope), LK_OBJ(vm->str_rescue));

        if (slot == NULL)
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

        else if (has_args && instr->type == LK_INSTRTYPE_APPLYMSG && do_basic_at_once(vm, self, instr))
            return self;

        if (!has_args)
            return send_to(vm, self, NULL, recv != NULL ? recv : lk_scope_stack_pop(self), instr);

        if (recv != NULL)
            lk_scope_stack_push(self, recv);

        lk_scope_stack_push(self, LK_OBJ(instr));
        return self;
    }

    case LK_INSTRTYPE_APPLY:
    case LK_INSTRTYPE_LIST: {
        lk_scope_t *items = lk_scope_new(vm);

        items->first = items->next = LK_INSTR(instr->v);
        items->type = instr->type == LK_INSTRTYPE_APPLY ? LK_SCOPETYPE_APPLY : LK_SCOPETYPE_LIST;
        items->scope = self->scope;
        items->receiver = self->receiver;
        items->has_words = CHKOPT(instr->opts, LK_INSTROHASWORDS);
        return items;
    }

    // "literals" are actually generators
    case LK_INSTRTYPE_NUMBER:
    case LK_INSTRTYPE_STRING:
    case LK_INSTRTYPE_CHAR:
        lk_scope_stack_push(self, lk_obj_clone(instr->v));
        return self;

    // Functions also need the scope that they're made in for closures to work
    case LK_INSTRTYPE_FUNC: {
        lk_lfunc_t *clone = lk_lfunc_new_from_code(LK_LFUNC(instr->v));

        lk_obj_add_ref(LK_OBJ(clone), LK_OBJ(self->scope));
        clone->scope = self->scope;
        lk_obj_add_ref(LK_OBJ(clone), LK_OBJ(self->receiver));
        lk_scope_stack_push(self, LK_OBJ(clone));

        // The code stays the same, so once is enough
        if (!CHKOPT(LK_FUNC(instr->v)->cf.opts, LK_FUNCOCHECKED)) {
            lk_record_check_func(clone);
            SETOPT(LK_FUNC(instr->v)->cf.opts, LK_FUNCOCHECKED);
        }

        return self;
    }

    // Read more instructions from the parser
    case LK_INSTRTYPE_MORE:
        self->next = lk_parser_getmore(LK_PARSER(instr->v));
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
        // Without any code, all that's on the stack are the arguments
        lk_obj_t *result = ended->first != NULL ? lk_scope_stack_peek(ended) : NIL;

        if (ended->result != NULL && !lk_func_is_match(result, ended->result))
            raise_result(ended, result);

        lk_scope_stack_push(self, result);
        vm->currscope = self;
        lk_scope_finish(ended);
        return self;
    }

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

// Goes on until a scope ends that has nothing to return to, and returns that one
static lk_scope_t *run(lk_vm_t *vm, lk_scope_t *self) {
    lk_gc_t *gc = vm->gc;

    for (;;) {
#ifdef LK_GC_STRESS
        lk_gc_stress(gc);
#endif

        if (gc->newvalues > gc->max_newvalues) {
            if (gc->isrunning)
                lk_gc_collect(gc);

            gc->newvalues = 0;
        }

        if (self->next != NULL)
            self = run_instr(vm, self, self->next);
        else if (self->returnto != NULL)
            self = end_scope(vm, self);
        else
            return self;
    }
}

void lk_vm_do_eval_func(lk_vm_t *vm) {
    check_stack_for_call(vm);

    lk_scope_t *self = vm->currscope;
    struct lk_rescue rescue;

    rescue.prev = vm->rescue;
    rescue.rsrc = vm->rsrc;
    rescue.scope = self->caller;
    vm->rescue = &rescue;

    // Errors come back to here
    if (setjmp(rescue.buf)) {
        // What failed may have been reading something else, whose place in the chain is gone by now
        vm->rsrc = rescue.rsrc;
        self = find_rescue(vm);

        if (self == NULL) {
            vm->rescue = rescue.prev;
            vm->rsrc = vm->rescue != NULL ? vm->rescue->rsrc : NULL;

            // Keep looking from the call that got here, like the one to do in x.do { raise(y) }
            vm->currscope = rescue.scope;
            raise_again(vm);
        }
    }

    self = run(vm, self);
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

void lk_vm_raise_err(lk_vm_t *self, lk_obj_t *err) {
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
