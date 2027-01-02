#include "str.h"
#include "char.h"
#include "charset.h"
#include "lib.h"
#include "num.h"
#include <limits.h>

// type
void madi_str_type_init(madi_vm_t *vm) {
    vm->t_str = madi_obj_alloc_type(vm->t_seq, sizeof(madi_seq_t));
    vec_fin(MADI_SEQ_DATA(vm->t_str));
    vec_init(MADI_SEQ_DATA(vm->t_str), sizeof(uint8_t), 16);
}

// new
madi_str_t *madi_str_new(madi_vm_t *vm) {
    return MADI_STR(madi_obj_alloc(vm->t_str));
}

madi_str_t *madi_str_new_from_darray(madi_vm_t *vm, vec_t *list) {
    madi_str_t *self = MADI_STR(madi_obj_alloc(vm->t_str));

    vec_assign(MADI_SEQ_DATA(self), list);
    return self;
}

// Nothing can change a text, so the most common ones are only made once
madi_obj_t *madi_str_new_from_char(madi_vm_t *vm, uint32_t c) {
    bool is_kept = c < MADI_VM_LETTERS && !vm->has_loose_text;

    if (is_kept && vm->letters[c] != NULL)
        return vm->letters[c];

    madi_obj_t *self = MADI_OBJ(madi_str_new(vm));

    text_push(MADI_SEQ_DATA(self), c);

    if (is_kept)
        vm->letters[c] = self;

    return self;
}

// Frees the vector, and returns Nil for a read that found nothing
madi_str_t *madi_str_new_from_read(madi_vm_t *vm, vec_t *read) {
    if (read == NULL)
        return MADI_STR(vm->t_nil);

    madi_str_t *self = madi_str_new_from_darray(vm, read);
    vec_free(read);
    return self;
}

madi_str_t *madi_str_new_from_data(madi_vm_t *vm, const void *data, int len) {
    madi_str_t *self = madi_str_new(vm);

    vec_str_set_data(MADI_SEQ_DATA(self), data, len);
    return self;
}

madi_str_t *madi_str_new_from_num(madi_vm_t *vm, num_t num) {
    char cstr[NUM_CSTR_SIZE];
    int length = num_to_cstr(num, cstr);

    return madi_str_new_from_data(vm, cstr, length);
}

madi_str_t *madi_str_new_from_cstr(madi_vm_t *vm, const char *cstr) {
    return madi_str_new_from_data(vm, cstr, (int)strlen(cstr));
}

// Has it use the characters of another one that's equal, if there was one lately. Either can still change without the
// other one noticing, like a copy
madi_str_t *madi_str_share_name(madi_str_t *self) {
    enum { LONGEST = 32 };

    if (VEC_COUNT(MADI_SEQ_DATA(self)) > LONGEST)
        return self;

    vec_t *name = &MADI_VM->names[madi_obj_hash_code(self) % MADI_VM_NAMES];

    if (!VEC_IS_INIT(name)) {
        vec_copy(name, MADI_SEQ_DATA(self));

    } else if (VEC_COUNT(name) == VEC_COUNT(MADI_SEQ_DATA(self)) && vec_cmp(name, MADI_SEQ_DATA(self)) == 0) {
        vec_assign(MADI_SEQ_DATA(self), name);

    } else {
        vec_assign(name, MADI_SEQ_DATA(self));
    }

    return self;
}

// update
// Gives a part of a text, from one byte up to another. An ordinary text knows if every character is one byte, and so do
// its parts
static madi_obj_t *get_part(madi_obj_t *self, int start, int end) {
    bool is_plain = self->o.slots == NULL && self->o.view == MADI_VM->t_str->o.view;
    madi_obj_t *part =
        is_plain ? madi_obj_clone(self) : MADI_OBJ(madi_str_new_from_darray(MADI_VM, MADI_SEQ_DATA(self)));

    text_slice_bytes(MADI_SEQ_DATA(part), start, end - start);
    return part;
}

static madi_list_t *split_by(madi_obj_t *self, const vec_t *separator) {
    vec_t *text = MADI_SEQ_DATA(self);

    if (VEC_COUNT(separator) == 0)
        madi_vm_raise_cstr(MADI_VM, "Cannot split by empty text");

    text_length(text);
    madi_list_t *parts = madi_list_new(MADI_VM);

    for (int from = 0, to; from >= 0; from = to < 0 ? -1 : to + VEC_COUNT(separator)) {
        to = from < VEC_COUNT(text) ? text_find_byte(text, separator, from) : -1;
        vec_ptr_push(MADI_SEQ_RAW_DATA(parts), get_part(self, from, to < 0 ? VEC_COUNT(text) : to));
    }

    return parts;
}

static madi_list_t *split_str(madi_obj_t *self, madi_str_t *separator) {
    return split_by(self, MADI_SEQ_DATA(separator));
}

static madi_list_t *split_char(madi_obj_t *self, madi_char_t *separator) {
    madi_str_t *text = madi_str_new(MADI_VM);

    text_push(MADI_SEQ_DATA(text), MADI_CHAR_DATA(separator));
    return split_by(self, MADI_SEQ_DATA(text));
}

// At each of the characters
static madi_list_t *split_charset(madi_obj_t *self, madi_charset_t *separators) {
    vec_t *text = MADI_SEQ_DATA(self);
    int length = text_length(text);
    madi_list_t *parts = madi_list_new(MADI_VM);

    for (int from = 0, to; from >= 0; from = to < 0 ? -1 : to + 1) {
        madi_obj_t *part = get_part(self, 0, VEC_COUNT(text));

        to = from < length ? text_find_charset(text, MADI_CHARSET_DATA(separators), from) : -1;
        text_slice(MADI_SEQ_DATA(part), from, (to < 0 ? length : to) - from);
        vec_ptr_push(MADI_SEQ_RAW_DATA(parts), part);
    }

    return parts;
}

// Whether the code that runs there is from a recording where text still changed
bool madi_str_is_loose(madi_vm_t *vm, madi_scope_t *scope) {
    return vm->has_loose_text && scope != NULL && scope->world != NULL && scope->world->has_loose_text;
}

// What to write instead of a method that changed a text
static const struct {
    const char *name, *instead;
} changes[] = {
    {"cap!", "text = text.cap"},
    {"clear!", "text = ''"},
    {"fill!", "text = 'x' ** 5"},
    {"lc!", "text = text.lc"},
    {"limit!", "text = text.limit(2)"},
    {"map!", "text = text.map { c | c.uc }.join"},
    {"offset!", "text = text.offset(2)"},
    {"pop!", "text = text.limit(-1)"},
    {"push!", "text ++= 'more'"},
    {"replace!", "text = text.replace('old', 'new')"},
    {"rest!", "text = text.rest"},
    {"reverse!", "text = text.reverse"},
    {"set!", "text = text.limit(2) ++ 'new' ++ text.offset(3)"},
    {"shift!", "text = text.rest"},
    {"shuffle!", "text = text.shuffle(@random)"},
    {"slice!", "text = text.slice(0, 2)"},
    {"sort!", "text = text.sort.join"},
    {"swap!", "text = text.limit(2) ++ 'new' ++ text.offset(3)"},
    {"trim!", "text = text.trim"},
    {"trimLeft!", "text = text.trimLeft"},
    {"trimRight!", "text = text.trimRight"},
    {"uc!", "text = text.uc"},
    {"unshift!", "text = 'more' ++ text"},
};

static const char *find_instead(madi_str_t *name) {
    for (size_t i = 0; i < sizeof(changes) / sizeof(changes[0]); i++) {
        if (vec_str_cmp_cstr(MADI_SEQ_DATA(name), changes[i].name) == 0)
            return changes[i].instead;
    }

    return NULL;
}

static madi_str_t *write_instead(madi_vm_t *vm, const char *instead) {
    madi_str_t *result = madi_str_new_from_cstr(vm, "A text never changes. Give the variable a new one, as in ");

    vec_concat(MADI_SEQ_DATA(result), MADI_SEQ_DATA(madi_str_new_from_cstr(vm, instead)));
    return result;
}

// What madi check says about a method, or Nil if that one is fine
static madi_obj_t *instead_of(madi_obj_t *self, madi_str_t *name) {
    const char *instead = find_instead(name);

    return instead != NULL ? MADI_OBJ(write_instead(MADI_VM, instead)) : MADI_NIL;
}

static noreturn void raise_change(madi_obj_t *self) {
    madi_vm_leave_exec(MADI_VM);

    // Something like push! calls set!, and the one to talk about is the first
    madi_scope_t *asked = MADI_VM->current_scope->caller;

    while (asked->origin == MADI_ORIGIN_BASICS && asked->caller != NULL)
        asked = asked->caller;

    madi_instr_t *msg = asked->current;

    if (msg != NULL && msg->type == MADI_INSTR_TYPE_APPLY)
        msg = msg->prev;

    const char *instead = msg != NULL && msg->v != NULL && MADI_OBJ_IS_TYPE(msg->v, MADI_VM->t_str)
                              ? find_instead(MADI_STR(msg->v))
                              : NULL;

    madi_vm_raise_cstr(MADI_VM, "%s", write_instead(MADI_VM, instead != NULL ? instead : "text = text.uc"));
}

void madi_str_check_change(madi_obj_t *self) {
    // The library does this for the code that called it, and compact steps go on without a scope for each call
    if (MADI_VM->has_loose_text) {
        madi_vm_leave_exec(MADI_VM);

        for (madi_scope_t *s = MADI_VM->current_scope; s != NULL; s = s->caller) {
            if (madi_str_is_loose(MADI_VM, s))
                return;
        }
    }

    raise_change(self);
}

// The new one goes on in the memory of the first if nothing else did yet, so adding many times is quick
madi_obj_t *madi_str_join(madi_obj_t *self, madi_obj_t *other) {
    madi_obj_t *result = madi_obj_clone(self);

    if (MADI_OBJ_IS_TYPE(other, MADI_VM->t_char))
        text_push(MADI_SEQ_DATA(result), MADI_CHAR_DATA(other));
    else
        text_concat(MADI_SEQ_DATA(result), MADI_SEQ_DATA(other));

    return result;
}

madi_obj_t *madi_str_replace(madi_scope_t *local, madi_obj_t *new) {
    if (!madi_scope_replace_last_read(local->caller, new))
        madi_vm_raise_cstr(MADI_VM_OF(new), "Cannot change a value that isn't in a variable, a field, a list or a map");

    return new;
}

void madi_str_add_char(madi_obj_t *self, madi_scope_t *local) {
    if (!madi_str_is_loose(MADI_VM, local->caller))
        MADI_RETURN(madi_str_replace(local, madi_str_join(self, MADI_ARG(0))));

    madi_obj_check_change(self);
    text_push(MADI_SEQ_DATA(self), MADI_CHAR_DATA(MADI_ARG(0)));
    MADI_RETURN(self);
}

// The ones with a ! are only for older recordings
static void setB_str_num_char(madi_obj_t *self, madi_scope_t *local) {
    madi_str_check_change(self);
    madi_obj_check_change(self);

    if (MADI_NUM_TO_INDEX(MADI_ARG(0)) < -text_length(MADI_SEQ_DATA(self)))
        madi_vm_raise_cstr(MADI_VM, "Cannot change a character before the start of the text");

    text_set(MADI_SEQ_DATA(self), MADI_NUM_TO_INDEX(MADI_ARG(0)), MADI_CHAR_DATA(MADI_ARG(1)));
    MADI_RETURN(self);
}

static void setB_str_num_num_str(madi_obj_t *self, madi_scope_t *local) {
    int from = MADI_NUM_TO_INDEX(MADI_ARG(0)), to = MADI_NUM_TO_INDEX(MADI_ARG(1));

    madi_str_check_change(self);
    madi_obj_check_change(self);
    madi_seq_check_range(self, from, to);
    text_set_range(MADI_SEQ_DATA(self), from, to, MADI_SEQ_DATA(MADI_ARG(2)));
    MADI_RETURN(self);
}

// For anything else, so that text.push!('more') says what to write too
static void refuse_str(madi_obj_t *self, madi_scope_t *local) {
    (void)local;
    madi_str_check_change(self);
    madi_vm_raise_cstr(MADI_VM, "No case of set! takes these arguments");
}

static void lcB_str(madi_obj_t *self, madi_scope_t *local) {
    madi_str_check_change(self);
    madi_obj_check_change(self);
    text_set_lower(MADI_SEQ_DATA(self));
    MADI_RETURN(self);
}

static void ucB_str(madi_obj_t *self, madi_scope_t *local) {
    madi_str_check_change(self);
    madi_obj_check_change(self);
    text_set_upper(MADI_SEQ_DATA(self));
    MADI_RETURN(self);
}

void madi_str_unescape(madi_str_t *self) {
    vec_t *data = MADI_SEQ_DATA(self);
    int i;
    uint32_t c;

    for (i = 0; (i = vec_str_find(data, '\\', i)) >= 0; i++) {
        vec_str_remove(data, i);
        switch (c = vec_str_get(data, i)) {
        case 'n':
            vec_str_set(data, i, '\012');
            break;
        case 'r':
            vec_str_set(data, i, '\015');
            break;
        case 't':
            vec_str_set(data, i, '\t');
            break;
        default:
            vec_str_set(data, i, c);
            break;
        }
    }
}

// info
bool madi_str_get_char(madi_obj_t *self, uint32_t *c) {
    vec_t *text = MADI_SEQ_DATA(self);
    const uint8_t *at = (const uint8_t *)text->first;

    return VEC_COUNT(text) > 0 && text_read(at, at + VEC_COUNT(text), c) == VEC_COUNT(text);
}

static madi_num_t *get_code(madi_obj_t *self) {
    uint32_t c;

    if (!madi_str_get_char(self, &c))
        madi_vm_raise_cstr(MADI_VM, "Only a text with one character has a code, not '%s'", self);

    return madi_num_new_from_int(MADI_VM, c);
}

static void from_code(madi_obj_t *self, madi_scope_t *local) {
    int code = MADI_NUM_TO_INDEX(MADI_ARG(0));

    if (!text_is_char(code))
        madi_vm_raise_cstr(MADI_VM, "There's no character with the code %s", madi_num_to_str(MADI_NUM(MADI_ARG(0))));

    MADI_RETURN(madi_str_new_from_char(MADI_VM, (uint32_t)code));
}

// Whether it has any characters and they're all one of these, where every second one is the end of a range
static madi_obj_t *has_only(madi_obj_t *self, const char *ranges) {
    vec_t *text = MADI_SEQ_DATA(self);

    for (int i = 0; i < VEC_COUNT(text); i++) {
        const char *at = ranges;

        while (*at != '\0' && (text->first[i] < at[0] || text->first[i] > at[1]))
            at += 2;

        if (*at == '\0')
            return MADI_FALSE;
    }

    return VEC_COUNT(text) > 0 ? MADI_TRUE : MADI_FALSE;
}

static madi_obj_t *is_digit(madi_obj_t *self) {
    return has_only(self, "09");
}

static madi_obj_t *is_letter(madi_obj_t *self) {
    return has_only(self, "azAZ");
}

static madi_obj_t *is_space(madi_obj_t *self) {
    return has_only(self, "\t\n\r\r  ");
}

// Whether the code that asked is from an older recording, where a text has characters. The basics of the library ask
// for whoever called them
static bool is_asked_by_loose(madi_vm_t *vm) {
    if (!vm->has_loose_chars)
        return false;

    madi_scope_t *world = madi_vm_find_world(vm);

    return world != NULL && world->has_loose_chars;
}

madi_obj_t *madi_str_at(madi_str_t *self, madi_num_t *at) {
    uint32_t c;

    if (!text_get(MADI_SEQ_DATA(self), MADI_NUM_TO_INDEX(at), &c))
        return MADI_NIL;

    return is_asked_by_loose(MADI_VM) ? MADI_OBJ(madi_char_new(MADI_VM, c)) : madi_str_new_from_char(MADI_VM, c);
}

madi_obj_t *madi_str_find_char(madi_str_t *self, madi_char_t *pattern, madi_num_t *starting) {
    int i = text_find_char(MADI_SEQ_DATA(self), MADI_CHAR_DATA(pattern), MADI_NUM_TO_INDEX(starting));
    return i >= 0 ? MADI_OBJ(madi_num_new_from_int(MADI_VM, i)) : MADI_NIL;
}

madi_obj_t *madi_str_find_charset(madi_str_t *self, madi_charset_t *pattern, madi_num_t *starting) {
    int i = text_find_charset(MADI_SEQ_DATA(self), MADI_CHARSET_DATA(pattern), MADI_NUM_TO_INDEX(starting));
    return i >= 0 ? MADI_OBJ(madi_num_new_from_int(MADI_VM, i)) : MADI_NIL;
}

madi_obj_t *madi_str_find(madi_str_t *self, madi_str_t *pattern, madi_num_t *starting) {
    int i = text_find(MADI_SEQ_DATA(self), MADI_SEQ_DATA(pattern), MADI_NUM_TO_INDEX(starting));
    return i >= 0 ? MADI_OBJ(madi_num_new_from_int(MADI_VM, i)) : MADI_NIL;
}

static madi_obj_t *position_char(madi_str_t *self, madi_char_t *what) {
    return madi_str_find_char(self, what, madi_num_new_from_int(MADI_VM, 0));
}

static madi_obj_t *position_charset(madi_str_t *self, madi_charset_t *what) {
    return madi_str_find_charset(self, what, madi_num_new_from_int(MADI_VM, 0));
}

static madi_obj_t *position_str(madi_str_t *self, madi_str_t *what) {
    return madi_str_find(self, what, madi_num_new_from_int(MADI_VM, 0));
}

// What's there, or Nil. Older recordings get the position, which is from position now
static madi_obj_t *find_char(madi_str_t *self, madi_char_t *what) {
    madi_obj_t *at = position_char(self, what);

    return at == MADI_NIL || madi_vm_has_old_methods(MADI_VM) ? at : MADI_OBJ(what);
}

static madi_obj_t *find_charset(madi_str_t *self, madi_charset_t *what) {
    madi_obj_t *at = position_charset(self, what);

    return at == MADI_NIL || madi_vm_has_old_methods(MADI_VM) ? at : madi_str_at(self, MADI_NUM(at));
}

static madi_obj_t *find_str(madi_str_t *self, madi_str_t *what) {
    madi_obj_t *at = position_str(self, what);

    return at == MADI_NIL || madi_vm_has_old_methods(MADI_VM) ? at : madi_obj_clone(MADI_OBJ(what));
}

static void check_old_find(madi_str_t *self) {
    if (!madi_vm_has_old_methods(MADI_VM))
        madi_vm_raise_cstr(MADI_VM,
                           "find gives what it found, and has no start. For the place in a text, write "
                           "position(what, start)");
}

static madi_obj_t *find_char_from(madi_str_t *self, madi_char_t *what, madi_num_t *start) {
    check_old_find(self);
    return madi_str_find_char(self, what, start);
}

static madi_obj_t *find_charset_from(madi_str_t *self, madi_charset_t *what, madi_num_t *start) {
    check_old_find(self);
    return madi_str_find_charset(self, what, start);
}

static madi_obj_t *find_str_from(madi_str_t *self, madi_str_t *what, madi_num_t *start) {
    check_old_find(self);
    return madi_str_find(self, what, start);
}

static madi_obj_t *has_char(madi_str_t *self, madi_char_t *what) {
    return text_find_char(MADI_SEQ_DATA(self), MADI_CHAR_DATA(what), 0) >= 0 ? MADI_TRUE : MADI_FALSE;
}

static madi_obj_t *has_charset(madi_str_t *self, madi_charset_t *what) {
    return text_find_charset(MADI_SEQ_DATA(self), MADI_CHARSET_DATA(what), 0) >= 0 ? MADI_TRUE : MADI_FALSE;
}

static madi_obj_t *has_str(madi_str_t *self, madi_str_t *what) {
    return text_find(MADI_SEQ_DATA(self), MADI_SEQ_DATA(what), 0) >= 0 ? MADI_TRUE : MADI_FALSE;
}

// These give a new text. Programs use them all the time, so they don't go through the methods that change one

static madi_obj_t *lc(madi_obj_t *self) {
    madi_obj_t *result = madi_obj_clone(self);

    text_set_lower(MADI_SEQ_DATA(result));
    return result;
}

static madi_obj_t *uc(madi_obj_t *self) {
    madi_obj_t *result = madi_obj_clone(self);

    text_set_upper(MADI_SEQ_DATA(result));
    return result;
}

static madi_obj_t *reverse(madi_obj_t *self) {
    madi_obj_t *result = madi_obj_clone(self);

    text_reverse(MADI_SEQ_DATA(result));
    return result;
}

static madi_obj_t *rest(madi_obj_t *self) {
    madi_obj_t *result = madi_obj_clone(self);

    text_offset(MADI_SEQ_DATA(result), 1);
    return result;
}

static madi_obj_t *limit(madi_obj_t *self, madi_num_t *limit) {
    madi_obj_t *result = madi_obj_clone(self);
    int count = MADI_NUM_TO_INDEX(limit);

    // Leaving out more than there is leaves nothing
    text_limit(MADI_SEQ_DATA(result), count < -text_length(MADI_SEQ_DATA(self)) ? 0 : count);
    return result;
}

static madi_obj_t *offset(madi_obj_t *self, madi_num_t *offset) {
    madi_obj_t *result = madi_obj_clone(self);
    int count = MADI_NUM_TO_INDEX(offset);

    // The last ones are all of them if there are fewer
    text_offset(MADI_SEQ_DATA(result), count < -text_length(MADI_SEQ_DATA(self)) ? 0 : count);
    return result;
}

static madi_obj_t *slice(madi_str_t *self, madi_num_t *start, madi_num_t *length) {
    madi_obj_t *result = madi_obj_clone(MADI_OBJ(self));

    madi_seq_cut(result, MADI_NUM_TO_INDEX(start), MADI_NUM_TO_INDEX(length));
    return result;
}

static madi_obj_t *slice_to_end(madi_str_t *self, madi_num_t *start) {
    madi_obj_t *result = madi_obj_clone(MADI_OBJ(self));

    madi_seq_cut(result, MADI_NUM_TO_INDEX(start), INT_MAX);
    return result;
}

static madi_obj_t *repeat(madi_obj_t *self, madi_num_t *times) {
    int count = MADI_NUM_TO_INDEX(times), length = VEC_COUNT(MADI_SEQ_DATA(self));

    if (count < 0)
        madi_vm_raise_cstr(MADI_VM, "Cannot repeat something less than 0 times");

    if ((int64_t)count * length > INT_MAX)
        madi_vm_raise_cstr(MADI_VM, "Cannot repeat it that often, since the text would be too long");

    madi_obj_t *result = MADI_OBJ(madi_str_new(MADI_VM));

    vec_resize(MADI_SEQ_DATA(result), count * length);

    for (int i = 0; i < count && length > 0; i++)
        memcpy(MADI_SEQ_DATA(result)->first + (ptrdiff_t)i * length, MADI_SEQ_DATA(self)->first, (size_t)length);

    return result;
}

static bool is_whitespace(char c) {
    return c == ' ' || c == '\n' || c == '\r' || c == '\t';
}

// These are never a part of other characters, so there's no need to know where those start
static madi_obj_t *trim_ends(madi_obj_t *self, bool is_left, bool is_right) {
    madi_obj_t *result = madi_obj_clone(self);
    vec_t *text = MADI_SEQ_DATA(result);
    int start = 0, end = VEC_COUNT(text);

    while (is_left && start < end && is_whitespace(text->first[start]))
        start++;

    while (is_right && end > start && is_whitespace(text->first[end - 1]))
        end--;

    if (end - start < VEC_COUNT(text))
        text_slice_bytes(text, start, end - start);

    return result;
}

static madi_obj_t *trim(madi_obj_t *self) {
    return trim_ends(self, true, true);
}

static madi_obj_t *trim_left(madi_obj_t *self) {
    return trim_ends(self, true, false);
}

static madi_obj_t *trim_right(madi_obj_t *self) {
    return trim_ends(self, false, true);
}

// In bytes, or -1
static int find_next(const vec_t *text, const vec_t *pattern, int after) {
    return after + 1 < VEC_COUNT(text) ? text_find_byte(text, pattern, after + 1) : -1;
}

static madi_str_t *replace(madi_str_t *self, madi_str_t *from, madi_str_t *to) {
    vec_t *text = MADI_SEQ_DATA(self), *pattern = MADI_SEQ_DATA(from), *other = MADI_SEQ_DATA(to);

    if (VEC_COUNT(pattern) == 0)
        madi_vm_raise_cstr(MADI_VM, "Cannot split by empty text");

    int64_t length = VEC_COUNT(text);
    int count = 0;

    for (int at = -1; (at = find_next(text, pattern, at)) >= 0; at += VEC_COUNT(pattern) - 1, count++)
        length += VEC_COUNT(other) - VEC_COUNT(pattern);

    if (count == 0)
        return madi_str_new_from_darray(MADI_VM, text);

    if (length > INT_MAX)
        madi_vm_raise_cstr(MADI_VM, "Cannot replace, since the text would be too long");

    madi_str_t *result = madi_str_new(MADI_VM);

    vec_resize(MADI_SEQ_DATA(result), (int)length);

    char *to_bytes = MADI_SEQ_DATA(result)->first;
    int start = 0;

    for (; count > 0; count--) {
        int at = find_next(text, pattern, start - 1);

        memcpy(to_bytes, text->first + start, (size_t)(at - start));
        to_bytes += at - start;
        memcpy(to_bytes, other->first, (size_t)VEC_COUNT(other));
        to_bytes += VEC_COUNT(other);
        start = at + VEC_COUNT(pattern);
    }

    memcpy(to_bytes, text->first + start, (size_t)(VEC_COUNT(text) - start));
    return result;
}

// For what isn't text, or has to be written in a certain way
static void bytes_str(madi_obj_t *self, madi_scope_t *local) {
    madi_list_t *result = madi_list_new(MADI_VM);

    // Keeps it while the numbers are made
    madi_scope_stack_push(local, MADI_OBJ(result));
    VEC_EACH(MADI_SEQ_DATA(self), i, v, {
        vec_ptr_push(MADI_SEQ_DATA(result),
                     madi_obj_add_ref(MADI_OBJ(result), MADI_OBJ(madi_num_new_from_int(MADI_VM, *(uint8_t *)v))));
    });
    MADI_RETURN(result);
}

static void from_bytes_str_list(madi_obj_t *self, madi_scope_t *local) {
    madi_str_t *result = madi_str_new(MADI_VM);

    VEC_EACH_PTR(MADI_SEQ_DATA(MADI_ARG(0)), i, v, {
        if (!MADI_OBJ_IS_TYPE(MADI_OBJ(v), MADI_VM->t_int) || MADI_NUM(v)->data.i < 0 ||
            MADI_NUM(v)->data.i > UINT8_MAX)
            madi_vm_raise_cstr(
                MADI_VM, "A byte is a whole number from 0 to 255, not %s", madi_check_describe(MADI_OBJ(v)));

        vec_str_push(MADI_SEQ_DATA(result), (uint32_t)MADI_NUM(v)->data.i);
    });
    MADI_RETURN(result);
}

// For the places in code from madi_code, which are in bytes
static madi_num_t *get_byte_size(madi_str_t *self) {
    return madi_num_new_from_int(MADI_VM, VEC_COUNT(MADI_SEQ_DATA(self)));
}

static madi_str_t *byte_slice(madi_str_t *self, madi_num_t *start, madi_num_t *length) {
    int size = VEC_COUNT(MADI_SEQ_DATA(self)), first = MADI_NUM_TO_INDEX(start), count = MADI_NUM_TO_INDEX(length);

    first = first < 0 ? 0 : first > size ? size : first;
    count = count < 0 ? 0 : count > size - first ? size - first : count;
    return madi_str_new_from_data(MADI_VM, MADI_SEQ_DATA(self)->first + first, count);
}

madi_charset_t *madi_str_to_charset(madi_str_t *self) {
    madi_charset_t *charset = madi_charset_new(MADI_VM);

    charset_add_darray(MADI_CHARSET_DATA(charset), MADI_SEQ_DATA(self));
    return charset;
}

madi_obj_t *madi_str_to_num(madi_str_t *self) {
    madi_num_t *num = madi_num_new_from_str(self);
    return num != NULL ? MADI_OBJ(num) : MADI_NIL;
}

madi_obj_t *madi_str_to_int(madi_str_t *self) {
    madi_num_t *num = madi_num_new_from_str(self);
    return num != NULL && num->data.type == NUM_TYPE_INT ? MADI_OBJ(num) : MADI_NIL;
}

// Nil if it's not a whole number in that base
static void to_int_str_num(madi_obj_t *self, madi_scope_t *local) {
    int64_t base = MADI_NUM_TO_INDEX(MADI_ARG(0));

    if (base < 2 || base > 36)
        madi_vm_raise_cstr(MADI_VM, "A base has to be from 2 to 36");

    vec_t *data = MADI_SEQ_DATA(self);
    int i = VEC_COUNT(data) > 0 && vec_str_get(data, 0) == '-' ? 1 : 0;
    bool is_negative = i == 1;
    uint64_t num = 0, limit = is_negative ? (uint64_t)INT64_MAX + 1 : (uint64_t)INT64_MAX;

    if (i == VEC_COUNT(data))
        MADI_RETURN(MADI_NIL);

    for (; i < VEC_COUNT(data); i++) {
        uint32_t c = vec_str_get(data, i);
        int64_t digit = '0' <= c && c <= '9'   ? c - '0'
                        : 'a' <= c && c <= 'z' ? c - 'a' + 10
                        : 'A' <= c && c <= 'Z' ? c - 'A' + 10
                                               : base;

        if (digit >= base)
            MADI_RETURN(MADI_NIL);

        if (num > (limit - (uint64_t)digit) / (uint64_t)base)
            madi_vm_raise_cstr(MADI_VM, "%s is too big for an Integer", MADI_STR(self));

        num = num * (uint64_t)base + (uint64_t)digit;
    }

    MADI_RETURN(madi_num_new(MADI_VM, num_from_int(is_negative ? (int64_t)(0 - num) : (int64_t)num)));
}

// bind all c funcs to madi equiv
void madi_str_lib_init(madi_vm_t *vm) {
    madi_obj_t *str = vm->t_str, *num = vm->t_num, *charset = vm->t_charset, *ch = vm->t_char;

    madi_global_set("Newline", MADI_OBJ(madi_str_new_from_cstr(vm, "\n")));
    madi_global_set("String", str);

    // update
    madi_obj_set_cfunc_madi(str, "lc!", lcB_str, NULL);
    madi_obj_set_cfunc_madi(str, "uc!", ucB_str, NULL);
    madi_obj_set_cfunc_madi(str, "++=", madi_str_add_char, ch, NULL);
    madi_obj_set_cfunc_madi(str, "set!", setB_str_num_char, num, ch, NULL);
    madi_obj_set_cfunc_madi(str, "set!", setB_str_num_num_str, num, num, str, NULL);
    madi_obj_set_cfunc_madi(str, "_refuse", refuse_str, NULL);
    madi_obj_set_cfunc_creturn(str, "_instead_of", instead_of, str, NULL);

    // new
    madi_obj_set_cfunc_creturn(str, "++", madi_str_join, ch, NULL);
    madi_obj_set_cfunc_creturn(str, "++", madi_str_join, str, NULL);
    madi_obj_set_cfunc_creturn(str, "lc", lc, NULL);
    madi_obj_set_cfunc_creturn(str, "uc", uc, NULL);
    madi_obj_set_cfunc_creturn(str, "limit", limit, num, NULL);
    madi_obj_set_cfunc_creturn(str, "offset", offset, num, NULL);
    madi_obj_set_cfunc_creturn(str, "rest", rest, NULL);
    madi_obj_set_cfunc_creturn(str, "reverse", reverse, NULL);
    madi_obj_set_cfunc_creturn(str, "replace", replace, str, str, NULL);
    madi_obj_set_cfunc_creturn(str, "slice", slice, num, num, NULL);
    madi_obj_set_cfunc_creturn(str, "_repeat", repeat, vm->t_int, NULL);
    madi_obj_set_cfunc_creturn(str, "slice", slice_to_end, num, NULL);
    madi_obj_set_cfunc_creturn(str, "trim", trim, NULL);
    madi_obj_set_cfunc_creturn(str, "trimLeft", trim_left, NULL);
    madi_obj_set_cfunc_creturn(str, "trimRight", trim_right, NULL);

    // info
    madi_obj_set_cfunc_creturn(str, "at", madi_str_at, num, NULL);
    madi_func_set_basic(str, "at", MADI_BASIC_AT, false);
    madi_obj_set_cfunc_creturn(str, "split", split_charset, charset, NULL);
    madi_obj_set_cfunc_creturn(str, "split", split_char, ch, NULL);
    madi_obj_set_cfunc_creturn(str, "split", split_str, str, NULL);
    madi_obj_set_cfunc_madi(str, "bytes", bytes_str, NULL);
    madi_obj_set_cfunc_creturn(str, "_byte_size", get_byte_size, NULL);
    madi_obj_set_cfunc_creturn(str, "_byte_slice", byte_slice, vm->t_int, vm->t_int, NULL);
    madi_obj_set_cfunc_creturn(str, "code", get_code, NULL);
    madi_obj_set_cfunc_madi(str, "from_code", from_code, num, NULL);
    madi_obj_set_cfunc_creturn(str, "digit?", is_digit, NULL);
    madi_obj_set_cfunc_creturn(str, "letter?", is_letter, NULL);
    madi_obj_set_cfunc_creturn(str, "space?", is_space, NULL);
    madi_obj_set_cfunc_madi(str, "from_bytes", from_bytes_str_list, vm->t_list, NULL);
    madi_obj_set_cfunc_creturn(str, "find", find_char, ch, NULL);
    madi_obj_set_cfunc_creturn(str, "find", find_charset, charset, NULL);
    madi_obj_set_cfunc_creturn(str, "find", find_str, str, NULL);
    madi_obj_set_cfunc_creturn(str, "find", find_char_from, ch, num, NULL);
    madi_obj_set_cfunc_creturn(str, "find", find_charset_from, charset, num, NULL);
    madi_obj_set_cfunc_creturn(str, "find", find_str_from, str, num, NULL);
    madi_obj_set_cfunc_creturn(str, "position", madi_str_find_char, ch, num, NULL);
    madi_obj_set_cfunc_creturn(str, "position", madi_str_find_charset, charset, num, NULL);
    madi_obj_set_cfunc_creturn(str, "position", madi_str_find, str, num, NULL);
    madi_obj_set_cfunc_creturn(str, "position", position_char, ch, NULL);
    madi_obj_set_cfunc_creturn(str, "position", position_charset, charset, NULL);
    madi_obj_set_cfunc_creturn(str, "position", position_str, str, NULL);
    madi_obj_set_cfunc_creturn(str, "has?", has_char, ch, NULL);
    madi_obj_set_cfunc_creturn(str, "has?", has_charset, charset, NULL);
    madi_obj_set_cfunc_creturn(str, "has?", has_str, str, NULL);
    madi_obj_set_cfunc_creturn(str, "toCharacterSet", madi_str_to_charset, NULL);
    madi_obj_set_cfunc_creturn(str, "toInteger", madi_str_to_int, NULL);
    madi_obj_set_cfunc_madi(str, "toInteger", to_int_str_num, num, NULL);
    madi_obj_set_cfunc_creturn(str, "toNumber", madi_str_to_num, NULL);

    // What they give
    madi_obj_set_cfunc_result(str, vm->t_charset, "toCharacterSet", NULL);
    madi_obj_set_cfunc_result(str, vm->t_list, "bytes", "split", NULL);
    madi_obj_set_cfunc_result(str,
                              str,
                              "from_bytes",
                              "from_code",
                              "lc",
                              "limit",
                              "offset",
                              "replace",
                              "rest",
                              "reverse",
                              "trim",
                              "trimLeft",
                              "trimRight",
                              "uc",
                              NULL);
    madi_obj_set_cfunc_result(str, vm->t_bool, "digit?", "has?", "letter?", "space?", NULL);
    madi_obj_set_cfunc_result(str, vm->t_int, "code", NULL);
}
