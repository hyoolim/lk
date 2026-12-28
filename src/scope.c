#include "scope.h"
#include "char.h"
#include "gc.h"
#include "lib.h"
#include "list.h"
#include "num.h"
#include "parser.h"
#include "str.h"
#define SCOPE (LK_SCOPE(self))
#define SCOPESTACK (&SCOPE->stack)

// ext map - types
static LK_OBJ_DEFMARKFUNC(mark_scope) {
    if (VEC_ISINIT(SCOPESTACK))
        VEC_EACH_PTR(SCOPESTACK, i, v, mark(v));
    mark(LK_OBJ(SCOPE->scope));
    mark(LK_OBJ(SCOPE->receiver));
    mark(LK_OBJ(SCOPE->self));
    mark(LK_OBJ(SCOPE->caller));
    mark(LK_OBJ(SCOPE->child));
    mark(LK_OBJ(SCOPE->returnto));
    mark(LK_OBJ(SCOPE->first));
    mark(LK_OBJ(SCOPE->next));
    mark(LK_OBJ(SCOPE->current));
    mark(LK_OBJ(SCOPE->func));
    mark(SCOPE->last_read.owner);
    mark(SCOPE->last_read.key);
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
static void Dargs_scope(lk_obj_t *self, lk_scope_t *local) {
    if (!VEC_ISINIT(SCOPESTACK))
        RETURN(lk_list_new(VM));
    else {
        lk_list_t *args = lk_list_new_from_darray(VM, SCOPESTACK);

        vec_limit(VEC(args), SCOPE->argc);
        RETURN(args);
    }
}

static void DassignB_scope_str_obj(lk_obj_t *self, lk_scope_t *local) {
    lk_str_t *k = LK_STRING(ARG(0));
    lk_obj_t *v = ARG(1);
    struct lk_slot *slot = lk_obj_get_slot_from_any(self, LK_OBJ(k));
    lk_obj_t *oldval;

    if (slot == NULL) {
        lk_vm_raise_cstr(VM, "Cannot assign to undefined slot %s", k);

    } else if (LK_SLOT_CHECKOPTION(slot, LK_SLOTOPTION_READONLY)) {
        lk_vm_raise_cstr(VM, "Cannot assign to readonly slot %s", k);

    } else {
        oldval = lk_obj_get_value_from_slot(self, slot);
        if (LK_OBJ_ISFUNC(oldval))
            v = LK_OBJ(lk_func_combine(LK_FUNC(oldval), LK_FUNC(v)));
        lk_obj_set_value_on_slot(self, slot, v);
        v = lk_obj_get_value_from_slot(self, slot);
        if (LK_OBJ_ISFUNC(v)) {
            LK_SLOT_SETOPTION(slot, LK_SLOTOPTION_AUTOSEND);
            SETOPT(LK_FUNC(v)->cf.opts, LK_FUNCOASSIGNED);
        }
        RETURN(v);
    }
}

static void include_scope_str_str(lk_obj_t *self, lk_scope_t *local) {
    lk_scope_t *fr = lk_vm_eval_file(VM, vec_str_tocstr(VEC(ARG(0))), vec_str_tocstr(VEC(ARG(1))));

    if (fr != NULL) {
        ht_t *from = fr->o.slots;

        if (from != NULL) {
            ht_t *to = self->o.slots;

            if (to == NULL)
                to = self->o.slots = ht_alloc(sizeof(struct lk_slot), lk_obj_hash_code, lk_obj_key_cmp);
            HT_EACH(from, i, *LK_SLOT(ht_set(to, i->key)) = *LK_SLOT(HT_ITEM_VALUEPTR(i)););
        }
    }

    RETURN(self);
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
    (void)local;
    if (VEC_ISINIT(SCOPESTACK))
        vec_clear(SCOPESTACK);
    SCOPE->next = SCOPE->first;
    DONE;
}

static void require_scope_str_str(lk_obj_t *self, lk_scope_t *local) {
    RETURN(lk_vm_eval_file(VM, vec_str_tocstr(VEC(ARG(0))), vec_str_tocstr(VEC(ARG(1)))));
}

static void rescue_scope_f(lk_obj_t *self, lk_scope_t *local) {
    RETURN(lk_obj_get_value_from_slot(self, lk_obj_setslot(self, LK_OBJ(VM->str_rescue), VM->t_func, ARG(0))));
}

static void RESOURCE_scope(lk_obj_t *self, lk_scope_t *local) {
    RETURN(VM->rsrc != NULL && !VM->rsrc->isstr ? LK_OBJ(VM->rsrc->rsrc) : NIL);
}

static void retry_scope(lk_obj_t *self, lk_scope_t *local) {
    (void)local;
    lk_scope_t *caller = SCOPE->caller;
    lk_instr_t *i = caller->current->prev;

    SCOPE->next = NULL;
    SCOPE->returnto = caller;
    while (i->prev != NULL && !(i->prev->opts & LK_INSTROEND))
        i = i->prev;
    caller->next = i;
    DONE;
}

static void return_scope(lk_obj_t *self, lk_scope_t *local) {
    lk_scope_t *f = SCOPE;

    for (;; f = f->parent) {
        if (f == NULL || f->func == NULL)
            lk_vm_abort(VM, NULL); // NOLINT(clang-analyzer-core.NullDereference)
        if (CHKOPT(LK_FUNC(f->func)->cf.opts, LK_FUNCOASSIGNED))
            break;
    }

    assert(f != NULL);
    f = f->returnto;
    SCOPE->next = NULL;
    SCOPE->returnto = f;

    if (VEC_ISINIT(&local->stack)) {
        if (!VEC_ISINIT(SCOPESTACK))
            vec_ptr_init(SCOPESTACK);
        vec_concat(SCOPESTACK, &local->stack);
    }

    DONE;
}

static void SELF_scope(lk_obj_t *self, lk_scope_t *local) {
    RETURN(LK_SCOPE(self)->self != NULL ? LK_OBJ(LK_SCOPE(self)->self) : NIL);
}

void lk_scope_lib_init(lk_vm_t *vm) {
    lk_obj_t *scope = vm->t_scope, *obj = vm->t_obj, *instr = vm->t_instr, *str = vm->t_str, *err = vm->t_err,
             *f = vm->t_func;

    lk_global_set("Scope", scope);
    lk_obj_set_cfunc_lk(scope, "_args", Dargs_scope, NULL);
    lk_obj_set_cfunc_lk(scope, "=", DassignB_scope_str_obj, str, obj, NULL);
    lk_obj_set_cfield(scope, "_caller", scope, offsetof(lk_scope_t, caller));
    lk_obj_set_cfield(scope, "_current", instr, offsetof(lk_scope_t, current));
    lk_obj_set_cfield(scope, "_first", instr, offsetof(lk_scope_t, first));
    lk_obj_set_cfield(scope, "_scope", obj, offsetof(lk_scope_t, scope));
    lk_obj_set_cfield(scope, "_function", obj, offsetof(lk_scope_t, func));
    lk_obj_set_cfield(scope, "_next", instr, offsetof(lk_scope_t, next));
    lk_obj_set_cfield(scope, "_receiver", obj, offsetof(lk_scope_t, receiver));
    lk_obj_set_cfield(scope, "_return_to", scope, offsetof(lk_scope_t, returnto));
    lk_obj_set_cfunc_lk(scope, "include", include_scope_str_str, str, str, NULL);
    lk_obj_set_cfunc_lk(scope, "raise", raise_scope_err, err, NULL);
    lk_obj_set_cfunc_lk(scope, "raise", raise_scope_str, str, NULL);
    lk_obj_set_cfield(scope, "receiver", obj, offsetof(lk_scope_t, receiver));
    lk_obj_set_cfunc_lk(scope, "redo", redo_scope, NULL);
    lk_obj_set_cfunc_lk(scope, "require", require_scope_str_str, str, str, NULL);
    lk_obj_set_cfunc_lk(scope, "rescue", rescue_scope_f, f, NULL);
    lk_obj_set_cfunc_lk(scope, "RESOURCE", RESOURCE_scope, NULL);
    lk_obj_set_cfunc_lk(scope, "retry", retry_scope, NULL);
    lk_obj_set_cfunc_lk(scope, "return", return_scope, (lk_obj_t *)-1);
    lk_obj_set_cfunc_lk(scope, "SELF", SELF_scope, NULL);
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
        self->last_read.owner = self->last_read.key = NULL;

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
    self->receiver = LK_OBJ(self);
    self->self = parent != NULL ? parent->self : NULL;
    self->caller = self->returnto = parent;
    return self;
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

void lk_scope_set_last_read(lk_scope_t *self, lk_obj_t *owner, lk_obj_t *key) {
    // Not using lk_obj_add_ref, since a scope that it touches is never recycled. The owner can only be
    // a scope that's still running, or one that was pushed on the stack and so is already excluded
    if (LK_GC_ISMARKUSED(LK_VM(self)->gc, LK_OBJ(self))) {
        lk_gc_mark_obj_pending(owner);
        lk_gc_mark_obj_pending(key);
    }

    self->last_read.owner = owner;
    self->last_read.key = key;
}

// Returns false if old didn't come straight from a slot, list or map, like in 1 += 2
bool lk_scope_replace_last_read(lk_scope_t *self, lk_obj_t *old, lk_obj_t *new) {
    lk_vm_t *vm = LK_VM(self);
    lk_obj_t *owner = self->last_read.owner, *key = self->last_read.key;

    if (owner == NULL)
        return false;

    // Look up again, since evaluating the arguments may have moved or changed what was read
    if (LK_OBJ_ISTYPE(owner, vm->t_list) && LK_OBJ_ISTYPE(key, vm->t_num)) {
        if (vec_ptr_get(VEC(owner), CSIZE(key)) != old)
            return false;

        vec_ptr_set(VEC(owner), CSIZE(key), lk_obj_add_ref(owner, new));
        return true;
    }

    if (LK_OBJ_ISTYPE(owner, vm->t_map) && lk_map_get(LK_MAP(owner), key) == old) {
        lk_map_set(LK_MAP(owner), key, new);
        return true;
    }

    struct lk_slot *slot = lk_obj_getslot(owner, key);

    if (slot == NULL || lk_obj_get_value_from_slot(owner, slot) != old)
        return false;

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
