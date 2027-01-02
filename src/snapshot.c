// What a session was like at some moment, to go back to it. madi record needs that when it refuses a click, since doing
// all clicks again takes longer the more there were.
//
// It keeps what's in every object that the session can reach and that was made since it started. Going back puts that
// into the same objects, so whatever leads to them stays right
#include "lib.h"
#include "rand.h"
#include "task.h"
#include <stdlib.h>

// type
struct saved {
    madi_obj_t *obj;
    madi_view_t *view;
    madi_layout_t *layout; // NULL without slots
    size_t slots_at;       // Where they start in the slots of the snapshot
    uint32_t id;
    bool is_frozen, has_direct, no_direct, is_slots_frozen;
    enum { SAVED_PLAIN, SAVED_SEQ, SAVED_MAP, SAVED_CHARSET, SAVED_GFUNC, SAVED_RECORD, SAVED_RAND } kind;
    union {
        vec_t items; // Shares them until one of the two changes
        ht_t table;
        charset_t charset;
        madi_rand_t *rand;
        struct {
            madi_obj_t *more;
            bool is_closed;
        } record;
    } data;
    madi_hold_t *hold;
    int64_t next_order;
};

struct madi_snapshot {
    struct madi_common o;
    struct saved *items;
    size_t length, capacity;
    struct madi_slot *slots;
    size_t slots_length, slots_capacity;
};
#define SNAPSHOT(self) ((struct madi_snapshot *)(self))

static void *grow(void *items, size_t size) {
    items = realloc(items, size);

    if (items == NULL)
        ERR("Unable to allocate mem!");

    return items;
}

static void clear_saved(struct saved *s) {
    if (s->layout != NULL)
        madi_layout_release(s->layout);

    if (s->kind == SAVED_SEQ || s->kind == SAVED_GFUNC)
        vec_fin(&s->data.items);

    else if (s->kind == SAVED_MAP)
        ht_fin(&s->data.table);

    else if (s->kind == SAVED_CHARSET)
        charset_fin(&s->data.charset);

    else if (s->kind == SAVED_RAND)
        free(s->data.rand);
}

static void free_snapshot(madi_obj_t *self) {
    for (size_t i = 0; i < SNAPSHOT(self)->length; i++)
        clear_saved(&SNAPSHOT(self)->items[i]);

    free(SNAPSHOT(self)->items);
    free(SNAPSHOT(self)->slots);
}

static MADI_OBJ_DEF_MARK_FUNC(mark_snapshot) {
    for (size_t i = 0; i < SNAPSHOT(self)->length; i++) {
        struct saved *s = &SNAPSHOT(self)->items[i];

        mark(s->obj);
        mark(MADI_OBJ(s->view));
        mark(MADI_OBJ(s->hold));

        for (int at = 0; s->layout != NULL && at < s->layout->count; at++) {
            struct madi_slot *slot = &SNAPSHOT(self)->slots[s->slots_at + (size_t)at];

            mark(s->layout->names[at].name);
            mark(slot->check);

            if (!MADI_IS_DIRECT(slot->value.obj))
                mark(slot->value.obj);
        }

        if (s->kind == SAVED_GFUNC || (s->kind == SAVED_SEQ && s->data.items.buf->item_size == sizeof(madi_obj_t *))) {
            VEC_EACH_PTR(&s->data.items, at, v, if (!MADI_IS_DIRECT(v)) mark(v));

        } else if (s->kind == SAVED_MAP) {
            HT_EACH(&s->data.table, at, mark(MADI_OBJ(at->key)); mark(HT_ITEM_VALUE(madi_obj_t *, at)););

        } else if (s->kind == SAVED_RAND) {
            mark(MADI_OBJ(s->data.rand->seed));

        } else if (s->kind == SAVED_RECORD) {
            mark(s->data.record.more);
        }
    }
}

void madi_snapshot_type_init(madi_vm_t *vm) {
    vm->t_snapshot = madi_obj_alloc_type(vm->t_obj, sizeof(struct madi_snapshot));
    madi_obj_set_mark_func(vm->t_snapshot, mark_snapshot);
    madi_obj_set_free_func(vm->t_snapshot, free_snapshot);
}

// Everything that was found so far. The marks are the ones of the garbage collector, which doesn't run in between
static struct {
    madi_obj_t **items;
    size_t length, capacity;
    uint64_t since;
} found;

static void visit(madi_obj_t *v) {
    if (v == NULL || MADI_IS_DIRECT(v) || v->o.mark.is_marked)
        return;

    // Views and code have no moment of their own. Views lead to the types, and code never changes. Neither does what a
    // program was like when it started
    if ((v->o.made < found.since && v->o.view != MADI_VIEW(MADI_VM_OF(v)->t_view)) || MADI_OBJ_IS_INSTR(v) ||
        v->o.view->type == MADI_VM_OF(v)->t_start)
        return;

    if (found.length == found.capacity) {
        found.capacity = found.capacity > 0 ? found.capacity * 2 : 1024;
        found.items = grow(found.items, sizeof(madi_obj_t *) * found.capacity);
    }

    v->o.mark.is_marked = true;
    found.items[found.length++] = v;
}

static struct saved *add_saved(struct madi_snapshot *self, madi_obj_t *v) {
    if (self->length == self->capacity) {
        self->capacity = self->capacity > 0 ? self->capacity * 2 : 256;
        self->items = grow(self->items, sizeof(struct saved) * self->capacity);
    }

    struct saved *s = &self->items[self->length++];

    *s = (struct saved){.obj = v,
                        .view = v->o.view,
                        .id = v->o.mark.id,
                        .is_frozen = v->o.mark.is_frozen,
                        .has_direct = v->o.mark.has_direct,
                        .no_direct = v->o.mark.no_direct};

    if (v->o.slots != NULL) {
        size_t count = (size_t)v->o.slots->layout->count;

        if (self->slots_length + count > self->slots_capacity) {
            self->slots_capacity = (self->slots_length + count) * 2;
            self->slots = grow(self->slots, sizeof(struct madi_slot) * self->slots_capacity);
        }

        if (count > 0)
            memcpy(&self->slots[self->slots_length], v->o.slots->items, sizeof(struct madi_slot) * count);

        s->layout = madi_layout_keep(v->o.slots->layout);
        s->slots_at = self->slots_length;
        s->is_slots_frozen = v->o.slots->is_frozen;
        self->slots_length += count;
    }

    return s;
}

static void visit_scope(madi_scope_t *self) {
    // Not who called it, since that's over
    visit(MADI_OBJ(self->parent));
    visit(MADI_OBJ(self->scope));
    visit(MADI_OBJ(self->world));
    visit(self->receiver);
    visit(self->self);
    visit(self->func);
    visit(self->result);
    visit(MADI_OBJ(self->given));
}

// Returns false for something that can't be put back
static bool save(struct madi_snapshot *self, madi_obj_t *v) {
    madi_vm_t *vm = MADI_VM_OF(v);

    if (v->o.view == MADI_VIEW(vm->t_view)) {
        v->o.view->mark_func(v, visit);
        return true;
    }

    visit(MADI_OBJ(v->o.view));

    // Has to be there before the slots are copied
    if (MADI_OBJ_IS_SCOPE(v))
        madi_scope_bind(MADI_SCOPE(v));

    if (v->o.slots != NULL) {
        MADI_SLOTS_EACH(v->o.slots, name, slot, {
            if (MADI_SLOT_GET_TYPE(slot) == MADI_SLOT_TYPE_CFIELD)
                return false;

            visit(slot->check);
            visit(slot->value.obj);
        });
    }

    if (madi_obj_has_data_of(v, vm->t_seq)) {
        // Most texts are names and the like
        if (v->o.mark.is_frozen && v->o.slots == NULL && MADI_SEQ_RAW_DATA(v)->buf->item_size == sizeof(uint8_t))
            return true;

        struct saved *s = add_saved(self, v);

        s->kind = SAVED_SEQ;
        vec_copy(&s->data.items, MADI_SEQ_RAW_DATA(v));

        if (madi_obj_has_data_of(v, vm->t_list)) {
            s->hold = madi_list_get_hold(v);
            VEC_EACH_PTR(&s->data.items, i, item, visit(item));
        }

    } else if (madi_obj_has_data_of(v, vm->t_map)) {
        struct saved *s = add_saved(self, v);

        s->kind = SAVED_MAP;
        ht_copy(&s->data.table, MADI_MAP_DATA(v));
        s->next_order = MADI_MAP(v)->next_order;
        s->hold = MADI_MAP(v)->hold;
        v->o.view->mark_func(v, visit);

    } else if (madi_obj_has_data_of(v, vm->t_charset)) {
        struct saved *s = add_saved(self, v);

        s->kind = SAVED_CHARSET;
        charset_copy(&s->data.charset, MADI_CHARSET_DATA(v));

    } else if (madi_obj_has_data_of(v, vm->t_gfunc)) {
        struct saved *s = add_saved(self, v);

        s->kind = SAVED_GFUNC;
        vec_copy(&s->data.items, MADI_GFUNC(v)->funcs);
        v->o.view->mark_func(v, visit);

    } else if (MADI_OBJ_IS_RECORD(v)) {
        struct madi_shape *shape = MADI_RECORD(v)->shape;
        struct saved *s = add_saved(self, v);

        s->kind = SAVED_RECORD;
        s->data.record.more = MADI_RECORD(v)->more;
        s->data.record.is_closed = shape != NULL && shape->is_closed;
        v->o.view->mark_func(v, visit);

    } else if (MADI_OBJ_IS_SCOPE(v)) {
        if (MADI_SCOPE(v)->has_started || MADI_SCOPE(v)->ending != NULL)
            return false;

        add_saved(self, v);
        visit_scope(MADI_SCOPE(v));

    } else if (madi_rand_is(v)) {
        struct saved *s = add_saved(self, v);

        s->kind = SAVED_RAND;
        s->data.rand = grow(NULL, sizeof(madi_rand_t));
        *s->data.rand = *MADI_RAND(v);

    } else if (madi_obj_has_data_of(v, vm->t_func) || madi_obj_has_data_of(v, vm->t_num) ||
               madi_obj_has_data_of(v, vm->t_char) || madi_obj_has_data_of(v, vm->t_sig) ||
               madi_obj_has_data_of(v, vm->t_limit) || madi_obj_has_data_of(v, vm->t_hold) ||
               madi_obj_has_data_of(v, vm->t_mirror) || madi_obj_has_data_of(v, vm->t_code) ||
               madi_obj_has_data_of(v, vm->t_open) || v->o.view->size == sizeof(madi_obj_t) ||
               (MADI_OBJ_IS_TASK(v) && MADI_TASK(v)->state == MADI_TASK_DONE)) {
        // What's special about these never changes
        if (v->o.slots != NULL || v->o.view->type == v || v->o.view->size == sizeof(madi_obj_t))
            add_saved(self, v);

        if (v->o.view->mark_func != NULL)
            v->o.view->mark_func(v, visit);

    } else {
        return false;
    }

    return true;
}

// Calls that wait for something later can't go back. Whoever they're for is the group
static bool is_waiting(madi_vm_t *vm) {
    VEC_EACH_PTR(&vm->tasks, i, v, {
        if (MADI_TASK(v)->group != NULL && MADI_TASK(v)->group != MADI_OBJ(v))
            return true;
    });
    return false;
}

static void put_back(struct madi_snapshot *self, struct saved *s) {
    madi_obj_t *v = s->obj;

    MADI_GC_NOTE_CODE(v);
    v->o.view = s->view;
    v->o.mark.id = s->id;
    v->o.mark.is_frozen = s->is_frozen;
    v->o.mark.has_direct = s->has_direct;
    v->o.mark.no_direct = s->no_direct;

    if (s->layout == NULL) {
        if (v->o.slots != NULL)
            madi_slots_free(v->o.slots);

        v->o.slots = NULL;

    } else {
        if (v->o.slots == NULL)
            v->o.slots = madi_slots_alloc(MADI_VM_OF(v));

        madi_slots_put(v->o.slots, s->layout, &self->slots[s->slots_at]);
        v->o.slots->is_frozen = s->is_slots_frozen;
    }

    if (s->kind == SAVED_SEQ) {
        vec_assign(MADI_SEQ_RAW_DATA(v), &s->data.items);

        if (madi_obj_has_data_of(v, MADI_VM_OF(v)->t_list))
            ((struct madi_held_list *)v)->hold = s->hold;

    } else if (s->kind == SAVED_MAP) {
        ht_fin(MADI_MAP_DATA(v));
        ht_copy(MADI_MAP_DATA(v), &s->data.table);
        MADI_MAP(v)->next_order = s->next_order;
        MADI_MAP(v)->hold = s->hold;

    } else if (s->kind == SAVED_CHARSET) {
        charset_fin(MADI_CHARSET_DATA(v));
        charset_copy(MADI_CHARSET_DATA(v), &s->data.charset);

    } else if (s->kind == SAVED_GFUNC) {
        vec_assign(MADI_GFUNC(v)->funcs, &s->data.items);

    } else if (s->kind == SAVED_RECORD) {
        MADI_RECORD(v)->more = s->data.record.more;

        if (MADI_RECORD(v)->shape != NULL) {
            MADI_RECORD(v)->shape->is_closed = s->data.record.is_closed;
        }

    } else if (s->kind == SAVED_RAND) {
        struct madi_common common = v->o;

        *MADI_RAND(v) = *s->data.rand;
        v->o = common;
    }
}

// ext map - funcs
// Everything that's made from here on is at least that new
static void new_moment_vm(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(madi_num_new_from_int(MADI_VM, (int64_t)++MADI_VM->moment));
}

// A job often changes something and then changes it back, as in busy? = True and later busy? = False, or a name that's
// only in a set while the job runs. That's no change for the rules. So the first time that a variable, a field or a
// small map changes, what it was gets kept here, and compared with what it is at the end. Anything else counts right
// away
enum { MAX_NOTES = 8, MAX_NOTED_ITEMS = 8 };

struct madi_note {
    madi_obj_t *self;
    uint8_t depth;         // Of the one that it's for, see noted_depth
    madi_layout_t *layout; // For a slot. NULL for a map
    int at;
    madi_obj_t *value;
    int count; // For a map
    struct {
        const void *key;
        struct madi_map_entry entry;
    } items[MAX_NOTED_ITEMS];
};

// Returns where to keep something, or NULL if that isn't needed or there's no place left
static struct madi_note *add_note(madi_vm_t *vm, madi_obj_t *self, madi_layout_t *layout, int at) {
    for (int i = vm->note_count - 1; i >= 0 && vm->notes[i].depth == vm->noted_depth; i--) {
        if (vm->notes[i].self == self && vm->notes[i].layout == layout && vm->notes[i].at == at)
            return NULL;
    }

    if (vm->note_count == MAX_NOTES) {
        vm->has_changed = true;
        return NULL;
    }

    if (vm->notes == NULL)
        vm->notes = mem_alloc(sizeof(struct madi_note) * MAX_NOTES);

    struct madi_note *note = &vm->notes[vm->note_count++];

    *note = (struct madi_note){.self = self, .depth = vm->noted_depth, .layout = layout, .at = at};
    return note;
}

void madi_note_slot(madi_vm_t *vm, madi_obj_t *self, struct madi_slot *slot) {
    madi_slots_t *slots = self->o.slots;

    // Another function can make a call do something else in the meantime, and the same one can have got another case
    if (slots == NULL || MADI_SLOT_GET_TYPE(slot) != MADI_SLOT_TYPE_OBJ ||
        (!MADI_IS_DIRECT(slot->value.obj) && slot->value.obj != NULL && MADI_OBJ_IS_FUNC(slot->value.obj))) {
        vm->has_changed = true;
        return;
    }

    struct madi_note *note = add_note(vm, self, slots->layout, (int)(slot - slots->items));

    if (note != NULL)
        note->value = slot->value.obj;
}

void madi_note_map(madi_vm_t *vm, madi_map_t *map) {
    if (ht_length(MADI_MAP_DATA(map)) > MAX_NOTED_ITEMS) {
        vm->has_changed = true;
        return;
    }

    struct madi_note *note = add_note(vm, MADI_OBJ(map), NULL, 0);

    if (note == NULL)
        return;

    HT_EACH(MADI_MAP_DATA(map), i, {
        note->items[note->count].key = i->key;
        note->items[note->count++].entry = HT_ITEM_VALUE(struct madi_map_entry, i);
    });
}

static bool is_as_noted(struct madi_note *note) {
    if (note->layout != NULL) {
        madi_slots_t *slots = note->self->o.slots;

        return slots != NULL && slots->layout == note->layout &&
               MADI_SLOT_GET_TYPE(&slots->items[note->at]) == MADI_SLOT_TYPE_OBJ &&
               slots->items[note->at].value.obj == note->value;
    }

    ht_t *data = MADI_MAP_DATA(note->self);

    if (ht_length(data) != note->count)
        return false;

    for (int i = 0; i < note->count; i++) {
        ht_item_t *item = ht_get(data, note->items[i].key);

        if (item == NULL || item->key != note->items[i].key)
            return false;

        struct madi_map_entry *entry = &HT_ITEM_VALUE(struct madi_map_entry, item);

        if (entry->value != note->items[i].entry.value || entry->order != note->items[i].entry.order)
            return false;
    }

    return true;
}

// Forgets what's noted from this depth on. Says if any of it isn't as it was
static bool end_notes(madi_vm_t *vm, uint8_t depth) {
    bool has_changed = false;

    for (; vm->note_count > 0 && vm->notes[vm->note_count - 1].depth >= depth; vm->note_count--)
        has_changed = has_changed || !is_as_noted(&vm->notes[vm->note_count - 1]);

    return has_changed;
}

void madi_mark_notes(madi_vm_t *vm, void (*mark)(madi_obj_t *)) {
    for (int i = 0; i < vm->note_count; i++) {
        struct madi_note *note = &vm->notes[i];

        mark(note->self);

        if (note->layout != NULL && !MADI_IS_DIRECT(note->value))
            mark(note->value);

        for (int j = 0; j < note->count; j++) {
            mark(MADI_OBJ(note->items[j].key));
            mark(note->items[j].entry.value);
        }
    }
}

void madi_free_notes(madi_vm_t *vm) {
    mem_free(vm->notes);
}

// Notes from here on whether something older changes, which tells the rules of a program that they still give the same.
// What's new doesn't matter, since nothing older can lead to it without a change. Gives what noted_vm needs
static madi_obj_t *note_changes_vm(madi_obj_t *self) {
    madi_vm_t *vm = MADI_VM;
    int64_t before = (int64_t)vm->noted_since * 4 + vm->has_changed * 2 + vm->has_asked;

    vm->noted_depth = (uint8_t)(vm->noted_depth + 1);
    before = before * 256 + vm->noted_depth;
    vm->noted_since = ++vm->moment;
    vm->has_changed = vm->has_asked = false;
    return MADI_OBJ(madi_num_new_from_int(vm, before));
}

// Goes back to how it was before that. Adds whether something changed to the list, and whether something was asked
// that's never the same for long. If another one is going on, it's told too, unless the changes don't count
static madi_obj_t *noted_vm_num_list_bool(madi_obj_t *self, madi_num_t *token, madi_list_t *list, madi_obj_t *is_told) {
    madi_vm_t *vm = MADI_VM;
    int64_t before = token->data.i;
    vec_t *result = MADI_SEQ_DATA(list);
    bool counts = is_told == vm->t_true;
    uint8_t depth = (uint8_t)(before & 255);

    // An error can have ended one inside of this, and what that one knew about this is lost
    if (vm->noted_depth != depth)
        vm->has_changed = vm->has_asked = true;

    if (end_notes(vm, depth))
        vm->has_changed = true;

    before /= 256;
    vm->noted_depth = (uint8_t)(depth - 1);

    // Whoever looks at what runs wants to see the rules too
    vec_ptr_push(result, vm->has_changed || vm->watch.is_on ? vm->t_true : vm->t_false);
    vec_ptr_push(result, vm->has_asked ? vm->t_true : vm->t_false);
    vm->noted_since = (uint64_t)before / 4;
    vm->has_changed = (before & 2) != 0 || (counts && vm->has_changed);
    vm->has_asked = (before & 1) != 0 || (counts && vm->has_asked);
    return MADI_OBJ(list);
}

// For words that give something else every time, such as now
static void note_asked_vm(madi_obj_t *self) {
    MADI_VM->has_asked = true;
}

// Keeps what a value has by now, with everything that it leads to and that's as new as the moment. Gives Nil if some
// of it can't be put back
static void keep_vm_obj_num(madi_obj_t *self, madi_scope_t *local) {
    if (is_waiting(MADI_VM))
        MADI_RETURN(MADI_NIL);

    struct madi_snapshot *result = SNAPSHOT(madi_obj_alloc(MADI_VM->t_snapshot));
    bool is_kept = true;

    found.length = 0;
    found.since = (uint64_t)MADI_NUM(MADI_ARG(1))->data.i;
    visit(MADI_ARG(0));

    for (size_t i = 0; i < found.length && is_kept; i++)
        is_kept = save(result, found.items[i]);

    for (size_t i = 0; i < found.length; i++)
        found.items[i]->o.mark.is_marked = false;

    MADI_RETURN(is_kept ? MADI_OBJ(result) : MADI_NIL);
}

static void put_back_vm_obj(madi_obj_t *self, madi_scope_t *local) {
    if (!MADI_OBJ_IS_TYPE(MADI_ARG(0), MADI_VM->t_snapshot))
        madi_vm_raise_cstr(MADI_VM, "Only what was kept can be put back");

    struct madi_snapshot *from = SNAPSHOT(MADI_ARG(0));

    for (size_t i = 0; i < from->length; i++)
        put_back(from, &from->items[i]);

    // Nobody goes on with calls that never started
    VEC_EACH_PTR(&MADI_VM->tasks, i, v, {
        if (MADI_TASK(v)->group != NULL)
            MADI_TASK(v)->group = v;
    });
    MADI_VM->parents_version++;
    MADI_VM->lookup_version++;
    MADI_RETURN(MADI_NIL);
}

// bind all c funcs to madi equiv
void madi_snapshot_lib_init(madi_vm_t *vm) {
    madi_obj_set_cfunc_madi(vm->t_vm, "new moment", new_moment_vm, NULL);
    madi_obj_set_cfunc_creturn(vm->t_vm, "note changes", note_changes_vm, NULL);
    madi_obj_set_cfunc_creturn(vm->t_vm, "noted", noted_vm_num_list_bool, vm->t_num, vm->t_list, vm->t_bool, NULL);
    madi_obj_set_cfunc_cvoid(vm->t_vm, "note asked", note_asked_vm, NULL);
    madi_obj_set_cfunc_madi(vm->t_vm, "keep", keep_vm_obj_num, vm->t_obj, vm->t_num, NULL);
    madi_obj_set_cfunc_madi(vm->t_vm, "put back", put_back_vm_obj, vm->t_obj, NULL);
}
