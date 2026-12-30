#include "scope.h"
#include "char.h"
#include "gc.h"
#include "lib.h"
#include "list.h"
#include "num.h"
#include "parser.h"
#include "record.h"
#include "str.h"
#define SCOPE (LK_SCOPE(self))
#define SCOPESTACK (&SCOPE->stack)

// ext map - types
static LK_OBJ_DEFMARKFUNC(mark_scope) {
    if (VEC_ISINIT(SCOPESTACK))
        VEC_EACH_PTR(SCOPESTACK, i, v, mark(v));
    mark(LK_OBJ(SCOPE->parent));
    mark(LK_OBJ(SCOPE->scope));
    mark(LK_OBJ(SCOPE->world));
    mark(LK_OBJ(SCOPE->receiver));
    mark(LK_OBJ(SCOPE->self));
    mark(LK_OBJ(SCOPE->caller));
    mark(LK_OBJ(SCOPE->child));
    mark(LK_OBJ(SCOPE->returnto));
    mark(LK_OBJ(SCOPE->first));
    mark(LK_OBJ(SCOPE->next));
    mark(LK_OBJ(SCOPE->current));
    mark(LK_OBJ(SCOPE->func));
    mark(SCOPE->result);
    mark(SCOPE->last_read.owner);
    mark(SCOPE->last_read.key);
    mark(LK_OBJ(SCOPE->last_read.update));
    mark(LK_OBJ(SCOPE->given));
}

static void free_scope(lk_obj_t *self) {
    if (VEC_ISINIT(SCOPESTACK))
        vec_fin(SCOPESTACK);
}

void lk_scope_type_init(lk_vm_t *vm) {
    vm->t_scope = lk_obj_alloc_type(vm->t_obj, sizeof(lk_scope_t));
    lk_obj_set_mark_func(vm->t_scope, mark_scope);
    lk_obj_set_free_func(vm->t_scope, free_scope);
}

// ext map - funcs
static void DassignB_scope_str_obj(lk_obj_t *self, lk_scope_t *local) {
    lk_obj_t *owner = self;
    struct lk_slot *slot = local->is_bare ? lk_obj_find_slot(self, ARG(0), true, &owner) : lk_obj_getslot(self, ARG(0));

    RETURN(lk_obj_assign(owner, slot, LK_STRING(ARG(0)), ARG(1)));
}

static void include(lk_obj_t *self, lk_str_t *file, const char *base) {
    lk_obj_check_change(self);
    lk_scope_t *fr = lk_vm_eval_file(VM, vec_str_tocstr(VEC(file)), base);

    if (fr != NULL)
        lk_obj_copy_slots(self, LK_OBJ(fr));
}

// Files are found next to the one that's running
static const char *get_base(lk_vm_t *vm) {
    return vm->rsrc != NULL && !vm->rsrc->isstr ? vec_str_tocstr(VEC(vm->rsrc->rsrc)) : NULL;
}

static void include_scope_str(lk_obj_t *self, lk_scope_t *local) {
    include(self, LK_STRING(ARG(0)), get_base(VM));
    RETURN(self);
}

static void include_scope_str_str(lk_obj_t *self, lk_scope_t *local) {
    include(self, LK_STRING(ARG(0)), vec_str_tocstr(VEC(ARG(1))));
    RETURN(self);
}

// For f(1, return(2)) and [1, leave], where the call or the list isn't finished yet. Gives up on it
static void drop_unfinished(lk_scope_t *self, lk_scope_t *local) {
    lk_scope_t *args = local->returnto;

    if (args == self || args->scope != self)
        return;

    args->next = NULL;
    args->returnto = self;
    args->type = LK_SCOPETYPE_RETRY;

    // It has what the call is made on. Without a value on top, that would be what the function gives
    vec_clear(&self->stack);
    lk_scope_stack_push(self, LK_VM(self)->t_nil);
}

static void leave_scope(lk_obj_t *self, lk_scope_t *local) {
    SCOPE->next = NULL;
    drop_unfinished(SCOPE, local);
    RETURN(NIL);
}

static void raise_scope_err(lk_obj_t *self, lk_scope_t *local) {
    lk_vm_raise_err(VM, ARG(0));
}

static void raise_scope_str(lk_obj_t *self, lk_scope_t *local) {
    lk_obj_t *err = lk_err_new(VM, VM->t_err, NULL);

    lk_obj_set_slot_by_cstr(err, "message", NULL, ARG(0));
    lk_vm_raise_err(VM, err);
}

static void redo_scope(lk_obj_t *self, lk_scope_t *local) {
    // The code of a file is read bit by bit, and what ran is gone
    if (SCOPE->func == NULL)
        lk_vm_raise_cstr(VM, "Cannot redo without a block to start over");

    if (VEC_ISINIT(SCOPESTACK))
        vec_clear(SCOPESTACK);

    drop_unfinished(SCOPE, local);
    SCOPE->next = SCOPE->first;
    DONE;
}

static void require_scope_str(lk_obj_t *self, lk_scope_t *local) {
    RETURN(lk_vm_eval_file(VM, vec_str_tocstr(VEC(ARG(0))), get_base(VM)));
}

static void require_scope_str_str(lk_obj_t *self, lk_scope_t *local) {
    RETURN(lk_vm_eval_file(VM, vec_str_tocstr(VEC(ARG(0))), vec_str_tocstr(VEC(ARG(1)))));
}

static void rescue_scope_f(lk_obj_t *self, lk_scope_t *local) {
    if (!lk_func_takes(LK_FUNC(ARG(0)), 0) && !lk_func_takes(LK_FUNC(ARG(0)), 1))
        lk_vm_raise_cstr(VM, "A rescue takes the error or nothing");

    RETURN(lk_obj_get_value_from_slot(self, lk_obj_setslot(self, LK_OBJ(VM->str_rescue), VM->t_func, ARG(0))));
}

static void RESOURCE_scope(lk_obj_t *self, lk_scope_t *local) {
    RETURN(VM->rsrc != NULL && !VM->rsrc->isstr ? LK_OBJ(VM->rsrc->rsrc) : NIL);
}

static void retry_scope(lk_obj_t *self, lk_scope_t *local) {
    lk_scope_t *caller = SCOPE->caller;

    if (caller == NULL || caller->current == NULL)
        lk_vm_raise_cstr(VM, "Cannot retry without a call to go back to");

    // The caller is the one that starts over, so it can't be on the outside
    if (SCOPE->world != NULL && SCOPE->world != caller->world)
        lk_vm_raise_cstr(VM, "Cannot retry something outside of this world");

    lk_instr_t *i = caller->current;

    SCOPE->next = NULL;
    SCOPE->returnto = caller;
    while (i->prev != NULL && !(i->prev->opts & LK_INSTROEND))
        i = i->prev;
    caller->next = i;

    // The caller gets its value from the last try, and keeping one for each would fill up its stack
    SCOPE->type = LK_SCOPETYPE_RETRY;
    drop_unfinished(SCOPE, local);
    DONE;
}

static void return_scope(lk_obj_t *self, lk_scope_t *local) {
    if (local->argc > 1)
        lk_vm_raise_cstr(VM, "Cannot return more than one value, use a list for that");

    lk_scope_t *f = SCOPE;

    for (;; f = f->parent) {
        if (f == NULL || f->func == NULL)
            lk_vm_raise_cstr(VM, "Cannot return without a function to leave");
        if (CHKOPT(LK_FUNC(f->func)->cf.opts, LK_FUNCOASSIGNED))
            break;
    }

    assert(f != NULL);

    if (f->is_finished)
        lk_vm_raise_cstr(VM, "Cannot return from a function that has already returned");

    lk_obj_t *result = local->argc > 0 ? lk_scope_stack_peek(local) : NIL;

    if (f->result != NULL && !lk_func_is_match(result, f->result))
        lk_func_raise_result(f->result, f->returnto, result);

    // That was about the function, and a block that this leaves has nothing to do with it
    SCOPE->result = NULL;
    f = f->returnto;

    // The start of a value or of do { ... } has nothing to go back to, and going on from there would run
    // the rest of the program inside of it
    for (lk_scope_t *i = SCOPE; i != f; i = i->returnto) {
        if (i == NULL)
            lk_vm_raise_cstr(VM, "Cannot return from inside of a value in a record or a do block");
    }

    SCOPE->next = NULL;
    SCOPE->returnto = f;
    drop_unfinished(SCOPE, local);

    lk_scope_stack_push(SCOPE, result);

    DONE;
}

// Only _forward calls this, so the mistake is in whoever called that
static void check_known_str_bool(lk_obj_t *self, lk_scope_t *local) {
    if (ARG(1) == VM->t_true)
        DONE;

    lk_scope_t *frame = local->caller->caller;

    if (frame != NULL && frame->current != NULL)
        VM->currinstr = frame->current;

    lk_vm_raise_cstr(VM, "Unknown word %s", LK_STRING(ARG(0)));
}

// Others can't ask for these with a dot, since they would show where a scope came from. Neither can whoever gets one as
// @SCOPE, since that would be about their own scope
static void check_bare(lk_scope_t *local, const char *name) {
    lk_instr_t *at = local->caller != NULL ? local->caller->current : NULL;

    if (!local->is_bare || at == NULL || at->type != LK_INSTRTYPE_SCOPEMSG || vec_str_cmp_cstr(VEC(at->v), name) != 0)
        lk_vm_raise_cstr(LK_VM(local), "Cannot find slot named %s", lk_str_new_from_cstr(LK_VM(local), name));
}

static void SCOPE_scope(lk_obj_t *self, lk_scope_t *local) {
    check_bare(local, "SCOPE");
    RETURN(self);
}

static void SELF_scope(lk_obj_t *self, lk_scope_t *local) {
    check_bare(local, "SELF");
    RETURN(LK_SCOPE(self)->self != NULL ? LK_OBJ(LK_SCOPE(self)->self) : NIL);
}

static bool is_word(lk_vm_t *vm, const void *name) {
    lk_str_t *hidden[] = {vm->str_type, vm->str_lktype, vm->str_rescue};

    for (size_t i = 0; i < sizeof(hidden) / sizeof(hidden[0]); i++) {
        if (VEC_EQ(VEC(name), VEC(hidden[i])))
            return false;
    }

    return true;
}

// Copies the words instead of pointing to where they came from, so there's nothing to follow back
static void add_words(lk_scope_t *world, lk_obj_t *words) {
    lk_vm_t *vm = LK_VM(world);

    if (words->o.slots == NULL)
        return;

    HT_EACH(words->o.slots, i, {
        if (!is_word(vm, i->key))
            continue;

        lk_obj_t *v = lk_obj_get_value_from_slot(words, LK_SLOT(HT_ITEM_VALUEPTR(i)));
        *LK_SLOT(ht_set(world->o.slots, i->key)) = *LK_SLOT(HT_ITEM_VALUEPTR(i));
        lk_obj_add_ref(LK_OBJ(world), v);

        // Worlds share these, so none of them can leave something on them for the others
        lk_obj_freeze(LK_OBJ(i->key));

        if (LK_OBJ_ISFUNC(v))
            lk_func_freeze(LK_FUNC(v));

        else if (LK_OBJ_ISDECLARED(v))
            lk_record_close(v);

        else if (LK_OBJ_ISLIMIT(v))
            lk_obj_freeze(v);
    });
}

static void sealed_scope_scope(lk_obj_t *self, lk_scope_t *local) {
    lk_scope_t *world = lk_scope_new_world(VM);

    add_words(world, ARG(0));
    RETURN(world);
}

static void sealed_scope_scope_scope(lk_obj_t *self, lk_scope_t *local) {
    lk_scope_t *world = lk_scope_new_world(VM);

    // Words replace basics with the same name
    add_words(world, ARG(1));
    add_words(world, ARG(0));
    RETURN(world);
}

void lk_scope_lib_init(lk_vm_t *vm) {
    lk_obj_t *scope = vm->t_scope, *obj = vm->t_obj, *str = vm->t_str, *err = vm->t_err, *f = vm->t_func;
    lk_obj_t *core = LK_OBJ(vm->core), *global = LK_OBJ(vm->global);

    // Every scope has these, even in a sealed world
    lk_global_set("Scope", scope);
    lk_obj_set_cfunc_lk(scope, "=", DassignB_scope_str_obj, str, obj, NULL);
    lk_obj_set_cfunc_lk(scope, "sealed", sealed_scope_scope, scope, NULL);
    lk_obj_set_cfunc_lk(scope, "sealed", sealed_scope_scope_scope, scope, scope, NULL);
    lk_obj_set_cfunc_lk(scope, "SCOPE", SCOPE_scope, NULL);
    lk_obj_set_cfunc_lk(scope, "SELF", SELF_scope, NULL);

    // These only reach the code that uses them
    lk_global_set("Core", core);
    lk_obj_set_cfunc_lk(core, "leave", leave_scope, NULL);
    lk_obj_set_cfunc_lk(core, "raise", raise_scope_err, err, NULL);
    lk_obj_set_cfunc_lk(core, "raise", raise_scope_str, str, NULL);
    lk_obj_set_cfunc_lk(core, "redo", redo_scope, NULL);
    lk_obj_set_cfunc_lk(core, "rescue", rescue_scope_f, f, NULL);
    lk_obj_set_cfunc_lk(core, "retry", retry_scope, NULL);
    lk_obj_set_cfunc_lk(core, "return", return_scope, (lk_obj_t *)-1);

    // These reach outside of the program
    lk_obj_set_cfunc_lk(global, "include", include_scope_str, str, NULL);
    lk_obj_set_cfunc_lk(global, "include", include_scope_str_str, str, str, NULL);
    lk_obj_set_cfunc_lk(global, "require", require_scope_str, str, NULL);
    lk_obj_set_cfunc_lk(global, "require", require_scope_str_str, str, str, NULL);
    lk_obj_set_cfunc_lk(global, "RESOURCE", RESOURCE_scope, NULL);
    lk_obj_set_cfunc_lk(global, "_check_known", check_known_str_bool, str, vm->t_bool, NULL);
}

// Nothing is around it, so code inside can only use what's added to it
lk_scope_t *lk_scope_new_world(lk_vm_t *vm) {
    lk_scope_t *self = LK_SCOPE(lk_obj_alloc(vm->t_scope));

    lk_vm_freeze_types(vm);
    self->o.slots = ht_alloc(sizeof(struct lk_slot), lk_obj_hash_code, lk_obj_key_cmp);
    self->type = LK_SCOPETYPE_RETURN;
    self->scope = self->world = self;
    self->receiver = LK_OBJ(self);
    return self;
}

static void clear_last_read(lk_scope_t *self) {
    self->last_read.owner = self->last_read.key = NULL;
    self->last_read.update = NULL;
    self->last_read.is_call = self->last_read.is_item = false;
}

// create a new scope based on the current one set in vm
lk_scope_t *lk_scope_new(lk_vm_t *vm) {
    lk_scope_t *parent = vm->currscope;
    lk_scope_t *self;

    // optimization to reduce the num of scopes created
    if (parent->child != NULL && parent->child->o.mark.isref == 0) {
        vm->stat.recycledscopes++;
        self = parent->child;
        self->parent = parent;
        vec_clear(&self->stack);
        clear_last_read(self);
        self->o.mark.id = 0;

        if (self->o.slots != NULL) {
            ht_clear(self->o.slots);
        }

    } else {
        self = parent->child = LK_SCOPE(lk_obj_alloc(LK_OBJ(parent)));
        self->parent = parent;
    }

    // init scope struct
    vm->stat.totalscopes++;
    vm->currscope = self;
    self->type = LK_SCOPETYPE_RETURN;
    self->scope = self;
    self->world = parent->world;
    self->receiver = LK_OBJ(self);
    self->has_words = false;
    self->result = NULL;
    self->self = parent != NULL ? parent->self : NULL;
    self->caller = self->returnto = parent;
    return self;
}

// A function can outlive the call that it was made in, and only needs the variables of that. Without this, it
// would also keep whoever made the call, whoever called them, and everything in there
void lk_scope_finish(lk_scope_t *self) {
    // Nothing kept this one, so the next call uses it again
    if (!self->o.mark.isref)
        return;

    lk_scope_t *returnto = self->returnto;

    self->is_finished = true;
    self->caller = self->returnto = self->child = NULL;
    clear_last_read(self);

    // A call by name alone was made on the scope of whoever made it
    if (self->is_bare)
        self->receiver = LK_OBJ(self);

    // Without anyone to return to, C is still going to take the result from here
    if (returnto != NULL && VEC_ISINIT(&self->stack))
        vec_clear(&self->stack);
}

void lk_scope_stack_push(lk_scope_t *self, lk_obj_t *v) {
    assert(v != NULL);
    if (!VEC_ISINIT(&self->stack))
        vec_ptr_init(&self->stack);
    vec_ptr_push(&self->stack, lk_obj_add_ref(LK_OBJ(self), v));
}

// update
lk_obj_t *lk_scope_stack_pop(lk_scope_t *self) {
    assert(VEC_ISINIT(&self->stack));
    assert(VEC_COUNT(&self->stack) > 0);
    return vec_ptr_pop(&self->stack);
}

lk_obj_t *lk_scope_stack_peek(lk_scope_t *self) {
    lk_vm_t *vm = LK_VM(self);

    if (!VEC_ISINIT(&self->stack))
        return vm->t_nil;
    if (VEC_COUNT(&self->stack) < 1)
        return vm->t_nil;
    return vec_ptr_peek(&self->stack);
}

// A scope with _on_assign gets the name and the value when one of its variables is assigned by name alone, and
// for names that aren't defined anywhere. Returns NULL if there's none for this name.
// The same goes for _on_define and x : Number, but for every name
lk_obj_t *lk_scope_find_hook(lk_scope_t *self, lk_scope_t *args, lk_str_t *hook) {
    lk_vm_t *vm = LK_VM(self);
    lk_obj_t *name = LK_OBJ(hook), *owner = NULL;

    if (hook == vm->str_ondefine || lk_obj_find_slot(LK_OBJ(self), vec_ptr_get(&args->stack, 0), true, &owner) == NULL)
        lk_obj_find_slot(LK_OBJ(self), name, true, &owner);

    struct lk_slot *slot = owner != NULL && LK_OBJ_ISSCOPE(owner) ? lk_obj_getslot(owner, name) : NULL;

    if (slot == NULL)
        return NULL;

    // What it assigns itself would never end
    for (lk_scope_t *s = self; s != NULL && LK_OBJ(s) != owner; s = s->parent) {
        if (s->func != NULL && s->func == lk_obj_get_value_from_slot(owner, slot))
            return NULL;
    }

    return owner;
}

void lk_scope_set_last_read(lk_scope_t *self, lk_obj_t *owner, lk_obj_t *key, bool is_item) {
    // Not using lk_obj_add_ref, since a scope that it touches is never recycled. The owner can only be
    // a scope that's still running, or one that was pushed on the stack and so is already excluded
    self->last_read.owner = owner;
    self->last_read.key = key;
    self->last_read.update = lk_scope_is_update(self->next) ? self->next : NULL;
    self->last_read.is_call = false;
    self->last_read.is_item = is_item;
}

// One of +=, -= and so on, but not one that compares
bool lk_scope_is_update(lk_instr_t *instr) {
    if (instr == NULL || instr->type != LK_INSTRTYPE_APPLYMSG)
        return false;

    int length = VEC_COUNT(VEC(instr->v));

    if (length < 2 || vec_str_get(VEC(instr->v), length - 1) != '=')
        return false;

    uint32_t first = vec_str_get(VEC(instr->v), 0);
    return first != '=' && first != '!' && first != '<' && first != '>';
}

// For p(0) += 1, when at of p isn't the one of a list or a map. The arguments are kept to call set! with them
// The name is NULL if a function was called that didn't come from a slot
void lk_scope_set_last_call(lk_scope_t *self, lk_obj_t *owner, lk_str_t *name, lk_scope_t *args) {
    if (!lk_scope_is_update(self->next))
        return;

    if (name == NULL || !VEC_ISINIT(&args->stack) || VEC_COUNT(&args->stack) == 0 ||
        vec_str_cmp_cstr(VEC(name), "at") != 0) {
        // Not the one from the last time that this ran
        if (self->last_read.update != NULL)
            clear_last_read(self);

        return;
    }

    lk_obj_t *key = LK_OBJ(lk_list_new(LK_VM(self)));

    VEC_EACH_PTR(&args->stack, i, v, vec_ptr_push(VEC(key), lk_obj_add_ref(key, v)));
    self->last_read.owner = lk_obj_add_ref(LK_OBJ(self), owner);
    self->last_read.key = lk_obj_add_ref(LK_OBJ(self), key);
    self->last_read.update = self->next;
    self->last_read.is_call = true;
    self->last_read.is_item = false;
}

bool lk_scope_is_reserved(lk_str_t *name) {
    return vec_str_cmp_cstr(VEC(name), "SCOPE") == 0 || vec_str_cmp_cstr(VEC(name), "SELF") == 0;
}

// For the value that += read. Returns false if that didn't come straight from a slot, list or map, like in 1 += 2
bool lk_scope_replace_last_read(lk_scope_t *self, lk_obj_t *new) {
    lk_vm_t *vm = LK_VM(self);
    lk_obj_t *owner = self->last_read.owner, *key = self->last_read.key;

    // Something else can come after it, like 5 += 1
    if (self->last_read.update == NULL || self->current == NULL || self->current->prev != self->last_read.update)
        return false;

    if (self->last_read.is_call) {
        clear_last_read(self);

        if (!lk_vm_call_set(vm, owner, LK_LIST(key), new))
            lk_vm_raise_cstr(vm,
                             lk_obj_get_value_by_cstr(owner, "set!") == NULL ? "Cannot find slot named set!"
                                                                             : "No case of set! takes these arguments");

        return true;
    }

    // Evaluating the arguments may have moved or changed what was read, or taken items out of the list
    if (self->last_read.is_item && LK_OBJ_ISTYPE(owner, vm->t_list)) {
        if (vec_ptr_get(VEC(owner), CSIZE(key)) == NULL)
            lk_vm_raise_cstr(vm, "Cannot change an item that isn't there anymore");

        lk_obj_check_change(owner);
        vec_ptr_set(VEC(owner), CSIZE(key), lk_obj_add_ref(owner, new));
        return true;
    }

    if (self->last_read.is_item) {
        lk_obj_check_change(owner);
        lk_map_set(LK_MAP(owner), key, new);
        return true;
    }

    struct lk_slot *slot = lk_obj_getslot(owner, key);

    if (slot == NULL)
        return false;

    if (lk_obj_is_frozen(owner))
        lk_vm_raise_cstr(vm, "Cannot change %s, which is frozen", key);

    // Constants can only gain overloads
    if (LK_SLOT_CHECKOPTION(slot, LK_SLOTOPTION_READONLY) && !LK_OBJ_ISFUNC(new))
        lk_vm_raise_cstr(vm, "Cannot assign to readonly slot %s", key);

    lk_obj_set_value_on_slot(owner, slot, new);
    return true;
}

lk_list_t *lk_scope_stack_to_list(lk_scope_t *self) {
    lk_list_t *stack = lk_list_new(LK_VM(self));

    if (VEC_ISINIT(&self->stack))
        vec_assign(VEC(stack), &self->stack);
    return stack;
}
