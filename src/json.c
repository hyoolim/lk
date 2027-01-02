// Reads and writes JSON as in RFC 8259. The rest of it is in stdlib/init.madi
#include "lib.h"
#include "task.h"
#include <math.h>
#include <string.h>

// Reading and writing call themselves for what's inside of a value, so this keeps them on the stack
enum { MAX_DEPTH = 512 };

// Text
static void add_cstr(vec_t *text, const char *s) {
    for (; *s != '\0'; s++)
        vec_str_push(text, (unsigned char)*s);
}

static void add_int(vec_t *text, int64_t i) {
    char cstr[NUM_CSTR_SIZE];

    num_to_cstr(num_from_int(i), cstr);
    add_cstr(text, cstr);
}

static bool is_digit(int c) {
    return c >= '0' && c <= '9';
}

// Reading
// Nothing is freed while this runs, since memory is only cleaned up between the steps of a program
struct reader {
    madi_vm_t *vm;
    const unsigned char *first;
    const unsigned char *at;
    const unsigned char *end;
    madi_list_t *strings; // Gets the start, end and value of every string, or NULL
    int depth;
};

// Says where it is but not what's there, which can be private
static noreturn void raise_unreadable(struct reader *self, const unsigned char *at, const char *why) {
    madi_str_t *message = madi_str_new(self->vm);
    int line = 1, column = 1;

    for (const unsigned char *c = self->first; c < at; c++) {
        // The other bytes of a character don't count
        column += (*c & 0xc0) != 0x80;

        if (*c == '\n') {
            line++;
            column = 1;
        }
    }

    add_cstr(MADI_SEQ_DATA(message), "Cannot read JSON at line ");
    add_int(MADI_SEQ_DATA(message), line);
    add_cstr(MADI_SEQ_DATA(message), ", column ");
    add_int(MADI_SEQ_DATA(message), column);
    add_cstr(MADI_SEQ_DATA(message), ": ");
    add_cstr(MADI_SEQ_DATA(message), at >= self->end ? "it ends too early" : why);
    madi_vm_raise_cstr(self->vm, "%s", message);
}

// Returns the next byte, or -1 at the end
static int peek(struct reader *self) {
    return self->at < self->end ? *self->at : -1;
}

static int skip_spaces(struct reader *self) {
    while (self->at < self->end && (*self->at == ' ' || *self->at == '\n' || *self->at == '\r' || *self->at == '\t'))
        self->at++;

    return peek(self);
}

static uint32_t read_hex(struct reader *self) {
    uint32_t result = 0;

    for (int i = 0; i < 4; i++, self->at++) {
        int c = peek(self);
        int digit = is_digit(c)            ? c - '0'
                    : c >= 'a' && c <= 'f' ? c - 'a' + 10
                    : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                           : -1;

        if (digit < 0)
            raise_unreadable(self, self->at, "\\u needs four digits from 0 to f");

        result = result * 16 + (uint32_t)digit;
    }

    return result;
}

// Starts after the backslash
static void read_escape(struct reader *self, vec_t *to) {
    static const char names[] = "\"\\/bfnrt", values[] = "\"\\/\b\f\n\r\t";
    const unsigned char *start = self->at - 1;
    int c = peek(self);
    const char *name = c > 0 ? strchr(names, c) : NULL;

    if (name != NULL) {
        self->at++;
        vec_str_push(to, (unsigned char)values[name - names]);
        return;
    }

    if (c != 'u')
        raise_unreadable(self, self->at, "there's no such character after a \\");

    self->at++;
    uint32_t code = read_hex(self);

    // Characters above ffff are written as two halves
    if (code >= 0xd800 && code < 0xdc00) {
        uint32_t second = 0;

        if (self->end - self->at >= 2 && self->at[0] == '\\' && self->at[1] == 'u') {
            self->at += 2;
            second = read_hex(self);
        }

        if (second < 0xdc00 || second > 0xdfff)
            raise_unreadable(self, start, "this is only half of a character");

        code = 0x10000 + ((code - 0xd800) << 10) + (second - 0xdc00);

    } else if (code >= 0xdc00 && code < 0xe000) {
        raise_unreadable(self, start, "this is only half of a character");
    }

    text_push(to, code);
}

static madi_str_t *read_string(struct reader *self) {
    const unsigned char *start = self->at++, *from = self->at;
    madi_str_t *result = NULL;

    for (;;) {
        int c = peek(self);

        if (c == '"' || c == '\\') {
            madi_str_t *part = madi_str_new_from_data(self->vm, from, (int)(self->at++ - from));

            if (result == NULL)
                result = part;

            else
                vec_concat(MADI_SEQ_DATA(result), MADI_SEQ_DATA(part));

            if (c == '"')
                break;

            read_escape(self, MADI_SEQ_DATA(result));
            from = self->at;
            continue;
        }

        if (c < ' ')
            raise_unreadable(self, self->at, "a new line, tab or the like has to be written as \\n, \\t or \\u0000");

        int length = text_char_size(self->at, self->end);

        if (length == 0)
            raise_unreadable(self, self->at, "this isn't UTF-8");

        self->at += length;
    }

    if (self->strings != NULL) {
        vec_t *strings = MADI_SEQ_DATA(self->strings);

        vec_ptr_push(strings, madi_num_new_from_int(self->vm, start - self->first));
        vec_ptr_push(strings, madi_num_new_from_int(self->vm, self->at - self->first));
        vec_ptr_push(strings, result);
    }

    return result;
}

static void skip_digits(struct reader *self) {
    if (!is_digit(peek(self)))
        raise_unreadable(self, self->at, "expected a digit");

    while (is_digit(peek(self)))
        self->at++;
}

static madi_obj_t *read_number(struct reader *self) {
    const unsigned char *start = self->at;
    bool is_negative = peek(self) == '-', is_int = true, is_too_big = false;
    int64_t i = 0;

    if (is_negative)
        self->at++;

    const unsigned char *digits = self->at;

    skip_digits(self);

    if (*digits == '0' && self->at - digits > 1)
        raise_unreadable(self, digits, "a number can't start with 0");

    // Goes down instead of up, since there's one more number below 0 than above
    for (const unsigned char *c = digits; c < self->at && !is_too_big; c++)
        is_too_big = __builtin_mul_overflow(i, 10, &i) || __builtin_sub_overflow(i, *c - '0', &i);

    if (peek(self) == '.') {
        is_int = false;
        self->at++;
        skip_digits(self);
    }

    if (peek(self) == 'e' || peek(self) == 'E') {
        is_int = false;
        self->at++;

        if (peek(self) == '+' || peek(self) == '-')
            self->at++;

        skip_digits(self);
    }

    if (is_int) {
        if (is_too_big || (!is_negative && i == INT64_MIN))
            raise_unreadable(self, start, "this number is too big for an Integer");

        return MADI_OBJ(madi_num_new_from_int(self->vm, is_negative ? i : -i));
    }

    // Always gives the nearest double. The text ends with a 0 byte, so this can't go too far
    double d = strtod((const char *)start, NULL);

    if (isinf(d))
        raise_unreadable(self, start, "this number is too big");

    return MADI_OBJ(madi_num_new_from_double(self->vm, d));
}

static madi_obj_t *read_value(struct reader *self);

static madi_obj_t *read_list(struct reader *self) {
    madi_list_t *result = madi_list_new(self->vm);

    self->at++;

    if (skip_spaces(self) == ']') {
        self->at++;
        return MADI_OBJ(result);
    }

    for (;;) {
        vec_ptr_push(MADI_SEQ_DATA(result), madi_obj_add_ref(MADI_OBJ(result), read_value(self)));
        int c = skip_spaces(self);

        if (c != ',' && c != ']')
            raise_unreadable(self, self->at, "expected , or ]");

        self->at++;

        if (c == ']')
            return MADI_OBJ(result);
    }
}

static madi_obj_t *read_map(struct reader *self) {
    madi_map_t *result = madi_map_new(self->vm);

    self->at++;

    if (skip_spaces(self) == '}') {
        self->at++;
        return MADI_OBJ(result);
    }

    for (;;) {
        const unsigned char *start = self->at;

        if (skip_spaces(self) != '"')
            raise_unreadable(self, self->at, "expected a name in double quotes");

        start = self->at;
        madi_str_t *name = read_string(self);

        // Programs don't agree on which one counts
        if (madi_map_get(result, MADI_OBJ(name)) != NULL)
            raise_unreadable(self, start, "this name is already used in the same object");

        if (skip_spaces(self) != ':')
            raise_unreadable(self, self->at, "expected :");

        self->at++;
        madi_map_set(result, MADI_OBJ(name), read_value(self));
        int c = skip_spaces(self);

        if (c != ',' && c != '}')
            raise_unreadable(self, self->at, "expected , or }");

        self->at++;

        if (c == '}')
            return MADI_OBJ(result);
    }
}

static bool skip_word(struct reader *self, const char *word) {
    size_t length = strlen(word);

    if ((size_t)(self->end - self->at) < length || memcmp(self->at, word, length) != 0)
        return false;

    self->at += length;
    return true;
}

static madi_obj_t *read_value(struct reader *self) {
    int c = skip_spaces(self);

    if (c == '"')
        return MADI_OBJ(read_string(self));

    if (c == '-' || is_digit(c))
        return read_number(self);

    if (c == '[' || c == '{') {
        if (self->depth == MAX_DEPTH)
            raise_unreadable(self, self->at, "there are too many lists and objects inside of each other");

        self->depth++;
        madi_obj_t *result = c == '[' ? read_list(self) : read_map(self);

        self->depth--;
        return result;
    }

    if (skip_word(self, "true"))
        return self->vm->t_true;

    if (skip_word(self, "false"))
        return self->vm->t_false;

    if (skip_word(self, "null"))
        return self->vm->t_nil;

    raise_unreadable(self, self->at, "expected a value");
}

static madi_obj_t *read_text(madi_str_t *text, madi_list_t *strings) {
    if (MADI_SEQ_DATA(text)->buf->item_size != 1)
        madi_vm_raise_cstr(MADI_VM_OF(text), "Cannot read JSON that isn't UTF-8");

    struct reader self = {.vm = MADI_VM_OF(text), .strings = strings};

    self.first = self.at = (const unsigned char *)vec_str_to_cstr(MADI_SEQ_DATA(text));
    self.end = self.first + VEC_COUNT(MADI_SEQ_DATA(text));

    // Some programs put this mark in front of UTF-8
    skip_word(&self, "\xef\xbb\xbf");
    madi_obj_t *result = read_value(&self);

    if (skip_spaces(&self) >= 0)
        raise_unreadable(&self, self.at, "expected nothing after the value");

    return result;
}

// Using types
struct converter {
    madi_vm_t *vm;
    madi_scope_t *local;
    madi_str_t *hook;      // The name from_json or to_json
    madi_list_t *place;    // Where the value for an error is gets added to this
    bool is_whole;         // Also what other types added to records, see JSON.save
    bool is_pretty;        // On several lines
    int indent;            // How many lists and maps the line is in
    const char *source;    // What errors call what's read, such as JSON
    bool is_toml;          // From people instead of services, and dates are already there
    bool has_text_numbers; // From a database, which has numbers with many digits as text
    madi_list_t *others;   // Gets the places of names in TOML that no type has. Without it, one is an error
};

// Where a value is, from the inside out. One without a name or key is an item of a list
struct place {
    struct place *outer;
    madi_str_t *field;
    madi_str_t *key;
    int at;
};

static void add_place(vec_t *text, struct place *place) {
    if (place == NULL)
        return;

    add_place(text, place->outer);

    if (place->field != NULL) {
        if (VEC_COUNT(text) > 0)
            vec_str_push(text, '.');

        vec_concat(text, MADI_SEQ_DATA(place->field));

    } else if (place->key != NULL) {
        add_cstr(text, "('");
        vec_concat(text, MADI_SEQ_DATA(place->key));
        add_cstr(text, "')");

    } else {
        vec_str_push(text, '(');
        add_int(text, place->at);
        vec_str_push(text, ')');
    }
}

// Returns NULL for the whole value
static madi_str_t *get_place(struct converter *self, struct place *place) {
    if (place == NULL)
        return NULL;

    madi_str_t *result = madi_str_new(self->vm);

    add_place(MADI_SEQ_DATA(result), place);
    return result;
}

static void set_place(struct converter *self, struct place *place) {
    madi_str_t *text = get_place(self, place);

    vec_clear(MADI_SEQ_DATA(self->place));

    if (text != NULL)
        vec_ptr_push(MADI_SEQ_DATA(self->place), text);
}

// Like "items(2).price in the JSON"
static madi_str_t *describe_place(struct converter *self, struct place *place) {
    madi_str_t *result = get_place(self, place);

    if (result == NULL) {
        result = madi_str_new_from_cstr(self->vm, "The ");
        add_cstr(MADI_SEQ_DATA(result), self->source);
        return result;
    }

    add_cstr(MADI_SEQ_DATA(result), " in the ");
    add_cstr(MADI_SEQ_DATA(result), self->source);
    return result;
}

// Calls a function written in Madi and returns what it does, or NULL if it doesn't take the argument
static madi_obj_t *call(struct converter *self, madi_obj_t *receiver, madi_obj_t *hook, madi_obj_t *arg) {
    madi_vm_t *vm = self->vm;

    if (!MADI_OBJ_IS_CALLABLE(hook))
        madi_vm_raise_cstr(vm, "%s must be a function", self->hook);

    // Has nothing to run, and only gets the result, also if it comes from a return in a block
    madi_scope_t *result = madi_scope_new(vm);

    result->first = result->next = NULL;
    result->return_to = NULL;

    madi_scope_t *args = madi_scope_new(vm);

    if (arg != NULL)
        madi_scope_stack_push(args, arg);

    madi_func_t *func = madi_func_match(MADI_FUNC(hook), args, receiver);

    if (func == NULL) {
        vm->current_scope = self->local;
        return NULL;
    }

    madi_lfunc_t *code = madi_func_check_madi_code(MADI_OBJ(func));

    args->argc = arg != NULL;
    args->first = args->next = code->first;
    args->receiver = args->self = receiver;
    args->func = hook;
    args->parent = code->scope;
    madi_scope_enter(args, code->scope, func);
    args->world = code->scope->world;
    madi_obj_add_ref(MADI_OBJ(args), MADI_OBJ(code->scope));

    // An error goes on to whoever wanted the JSON
    args->caller = self->local;
    madi_vm_do_eval_func(vm);
    vm->current_scope = self->local;
    return madi_scope_stack_peek(result);
}

static madi_obj_t *find_hook(struct converter *self, madi_obj_t *v) {
    struct madi_slot *slot = madi_obj_find_slot(v, MADI_OBJ(self->hook), false, NULL);
    return slot != NULL ? madi_obj_get_value_from_slot(v, slot) : NULL;
}

static noreturn void raise_misfit(struct converter *self, struct place *place, madi_obj_t *check, madi_obj_t *v) {
    set_place(self, place);
    madi_vm_raise_cstr(self->vm, "%s", madi_check_explain(self->vm, describe_place(self, place), NULL, NULL, check, v));
}

static madi_obj_t *convert(struct converter *self, madi_obj_t *v, madi_obj_t *check, struct place *outer);

static madi_obj_t *
convert_with_hook(struct converter *self, madi_obj_t *v, madi_obj_t *check, madi_obj_t *hook, struct place *place) {
    madi_vm_t *vm = self->vm;

    set_place(self, place);
    madi_obj_t *result = call(self, check, hook, v);

    // The value can be private, so these don't show it
    if (result == NULL)
        madi_vm_raise_cstr(
            vm, "%s isn't what from_json of %s takes", describe_place(self, place), madi_check_describe(check));

    madi_scope_stack_push(self->local, result);

    if (!madi_check_fits(result, check))
        madi_vm_raise_cstr(vm, "from_json of %s returned something else", madi_check_describe(check));

    vec_clear(MADI_SEQ_DATA(self->place));
    madi_scope_stack_pop(self->local);
    return result;
}

// Everything is made from new, so nothing in it was shared before
static madi_obj_t *convert_list(struct converter *self, madi_obj_t *v, madi_obj_t *item, struct place *outer) {
    madi_list_t *result = madi_list_new(self->vm);

    madi_scope_stack_push(self->local, MADI_OBJ(result));

    for (int i = 0; i < VEC_COUNT(MADI_SEQ_DATA(v)); i++) {
        struct place place = {.outer = outer, .at = i};
        madi_obj_t *one = convert(self, VEC_AT_PTR(MADI_SEQ_DATA(v), i), item, &place);

        vec_ptr_push(MADI_SEQ_DATA(result), madi_obj_add_ref(MADI_OBJ(result), one));
    }

    return madi_scope_stack_pop(self->local);
}

// The names in JSON are always text, so that's all a key can be
static madi_obj_t *convert_map(struct converter *self, madi_obj_t *v, madi_obj_t *check, struct place *outer) {
    madi_obj_t *item = MADI_LIMIT(check)->item, *key = MADI_LIMIT(check)->key;
    madi_map_t *result = madi_map_new(self->vm);

    madi_scope_stack_push(self->local, MADI_OBJ(result));

    madi_list_t *names = madi_map_keys(MADI_MAP(v));

    madi_scope_stack_push(self->local, MADI_OBJ(names));

    VEC_EACH_PTR(MADI_SEQ_DATA(names), i, name, {
        struct place place = {.outer = outer};

        if (key != NULL && !madi_check_fits(name, key)) {
            set_place(self, outer);
            madi_vm_raise_cstr(
                self->vm, "%s", madi_check_explain_key(self->vm, describe_place(self, outer), key, name));
        }

        place.key = MADI_STR(name);
        madi_map_set(result, name, convert(self, madi_map_get(MADI_MAP(v), name), item, &place));
    });

    madi_scope_stack_pop(self->local);
    return madi_scope_stack_pop(self->local);
}

static int compare_names(const void *a, const void *b);

// Returns the value for a field, or NULL. Older data can have it under another name
static madi_obj_t *find_value(madi_obj_t *v, madi_obj_t *type, madi_str_t *field, madi_str_t **key) {
    madi_obj_t *result = madi_map_get(MADI_MAP(v), MADI_OBJ(*key = field));

    for (int i = 0; result == NULL && (*key = madi_record_get_former(type, field, i)) != NULL; i++)
        result = madi_map_get(MADI_MAP(v), MADI_OBJ(*key));

    return result;
}

static bool is_former(madi_obj_t *type, madi_str_t *field, madi_obj_t *name) {
    madi_str_t *former;

    for (int i = 0; (former = madi_record_get_former(type, field, i)) != NULL; i++) {
        if (vec_cmp(MADI_SEQ_DATA(former), MADI_SEQ_DATA(name)) == 0)
            return true;
    }

    return false;
}

// What the type doesn't have can be from a view, also from one that this program doesn't know
static void keep_others(struct converter *self, madi_obj_t *v, madi_obj_t *type, madi_obj_t *result) {
    madi_list_t *names = madi_map_keys(MADI_MAP(v));

    madi_scope_stack_push(self->local, MADI_OBJ(names));

    if (VEC_COUNT(MADI_SEQ_DATA(names)) > 1)
        qsort(
            MADI_SEQ_DATA(names)->first, (size_t)VEC_COUNT(MADI_SEQ_DATA(names)), sizeof(madi_obj_t *), compare_names);

    VEC_EACH_PTR(MADI_SEQ_DATA(names), i, name, {
        bool is_known = madi_record_has_field(type, name);

        for (int j = 0; j < MADI_RECORD(type)->shape->field_count && !is_known; j++)
            is_known = is_former(type, MADI_RECORD(type)->shape->fields[j].name, name);

        if (!is_known)
            madi_record_add_raw(result, name, madi_map_get(MADI_MAP(v), name));
    });
    madi_scope_stack_pop(self->local);
}

// People write unit-price for unit_price, and sold for sold?
static bool is_written_as(madi_str_t *field, madi_obj_t *name) {
    vec_t *a = MADI_SEQ_DATA(field), *b = MADI_SEQ_DATA(name);
    int length = VEC_COUNT(b);

    if (length != VEC_COUNT(a) && !(length == VEC_COUNT(a) - 1 && vec_str_get(a, length) == '?'))
        return false;

    for (int i = 0; i < length; i++) {
        uint32_t c = vec_str_get(b, i);

        if (vec_str_get(a, i) != (c == '-' ? '_' : c))
            return false;
    }

    return true;
}

// A misspelled setting should be found, instead of doing nothing
static noreturn void raise_other(struct converter *self, struct place *place, madi_obj_t *type) {
    struct madi_shape *shape = MADI_RECORD(type)->shape;
    madi_str_t *fields = madi_str_new_from_cstr(self->vm, shape->field_count == 0 ? "none" : "");

    for (int i = 0; i < shape->field_count; i++) {
        add_cstr(MADI_SEQ_DATA(fields), i > 0 ? ", " : "");
        vec_concat(MADI_SEQ_DATA(fields), MADI_SEQ_DATA(shape->fields[i].name));
    }

    set_place(self, place);
    madi_vm_raise_cstr(self->vm,
                       "%s isn't a field of %s, which has %s",
                       describe_place(self, place),
                       madi_check_describe(type),
                       fields);
}

// Returns a map with the names that the fields have. It's left on the stack
static madi_obj_t *use_field_names(struct converter *self, madi_obj_t *v, madi_obj_t *type, struct place *outer) {
    struct madi_shape *shape = MADI_RECORD(type)->shape;
    madi_map_t *result = madi_map_new(self->vm);

    madi_scope_stack_push(self->local, MADI_OBJ(result));
    madi_list_t *names = madi_map_keys(MADI_MAP(v));

    madi_scope_stack_push(self->local, MADI_OBJ(names));

    for (int i = 0; i < VEC_COUNT(MADI_SEQ_DATA(names)); i++) {
        madi_obj_t *name = VEC_AT_PTR(MADI_SEQ_DATA(names), i);
        madi_obj_t *field = madi_record_has_field(type, name) ? name : NULL;
        struct place place = {.outer = outer, .field = MADI_STR(name)};

        for (int j = 0; j < shape->field_count && field == NULL; j++) {
            madi_obj_t *one = MADI_OBJ(shape->fields[j].name);

            // If it's there in two ways, the second is one too many
            if ((is_written_as(shape->fields[j].name, name) || is_former(type, shape->fields[j].name, name)) &&
                madi_map_get(MADI_MAP(v), one) == NULL && madi_map_get(result, one) == NULL)
                field = one;
        }

        if (field != NULL)
            madi_map_set(result, field, madi_map_get(MADI_MAP(v), name));

        else if (self->others == NULL)
            raise_other(self, &place, type);

        else
            vec_ptr_push(MADI_SEQ_DATA(self->others),
                         madi_obj_add_ref(MADI_OBJ(self->others), MADI_OBJ(get_place(self, &place))));
    }

    madi_scope_stack_pop(self->local);
    return MADI_OBJ(result);
}

// Services add new fields over time, so the ones that aren't declared are left out
static madi_obj_t *convert_record(struct converter *self, madi_obj_t *v, madi_obj_t *type, struct place *outer) {
    madi_map_t *values = madi_map_new(self->vm);

    madi_record_close(type);
    madi_scope_stack_push(self->local, MADI_OBJ(values));
    struct madi_shape *shape = MADI_RECORD(type)->shape;

    if (self->is_toml)
        v = use_field_names(self, v, type, outer);

    for (int i = 0; i < shape->field_count; i++) {
        struct madi_field *field = &shape->fields[i];
        madi_str_t *key;
        madi_obj_t *one = find_value(v, type, field->name, &key);
        struct place place = {.outer = outer, .field = one != NULL ? key : field->name};

        if (one != NULL)
            madi_map_set(values, MADI_OBJ(field->name), convert(self, one, field->check, &place));
    }

    set_place(self, outer);

    // The list keeps the text while defaults and rules run
    vec_t *places = MADI_SEQ_DATA(self->place);
    madi_str_t *place = VEC_COUNT(places) > 0 ? MADI_STR(VEC_AT_PTR(places, 0)) : NULL;
    madi_obj_t *result = madi_record_new_from_map(type, values, self->local, place);

    if (self->is_whole)
        keep_others(self, v, type, result);

    if (self->is_toml)
        madi_scope_stack_pop(self->local);

    vec_clear(MADI_SEQ_DATA(self->place));
    madi_scope_stack_pop(self->local);
    madi_scope_stack_pop(self->local);
    return result;
}

static bool is_different(struct converter *self, madi_obj_t *check);

// Whether it's a type with a condition, for something that isn't the same in JSON, such as a record
static bool is_converted(struct converter *self, madi_obj_t *check) {
    if (!MADI_OBJ_IS_LIMIT(check) || MADI_LIMIT(check)->condition == NULL)
        return false;

    madi_obj_t *holder = MADI_LIMIT(check)->holder;

    return is_converted(self, holder) || find_hook(self, holder) != NULL || MADI_OBJ_IS_DECLARED(holder) ||
           holder == self->vm->t_float || madi_check_has_part(holder) || is_different(self, holder);
}

// Whether one_of or what's in it is about something that isn't the same in JSON, such as a record
static bool is_different(struct converter *self, madi_obj_t *check) {
    madi_vm_t *vm = self->vm;

    if (!MADI_OBJ_IS_LIMIT(check))
        return check == vm->t_float || MADI_OBJ_IS_DECLARED(check) || find_hook(self, check) != NULL;

    if (MADI_LIMIT(check)->values != NULL) {
        VEC_EACH_PTR(MADI_SEQ_DATA(MADI_LIMIT(check)->values), i, one, if (is_different(self, one)) return true);
        return false;
    }

    madi_obj_t *inside = MADI_LIMIT(check)->base != NULL   ? MADI_LIMIT(check)->base
                         : MADI_LIMIT(check)->item != NULL ? MADI_LIMIT(check)->item
                                                           : MADI_LIMIT(check)->holder;

    return inside != NULL && is_different(self, inside);
}

// Whether a type with from_json takes it. What it does with it can still be an error
static bool takes(struct converter *self, madi_obj_t *hook, madi_obj_t *check, madi_obj_t *v) {
    madi_scope_t *args = madi_scope_new(self->vm);

    madi_scope_stack_push(args, v);
    return !MADI_OBJ_IS_CALLABLE(hook) || madi_func_match(MADI_FUNC(hook), args, check) != NULL;
}

// Whether the value from JSON could become one of the type. It calls nothing, so a condition counts as true
static bool could_be(struct converter *self, madi_obj_t *v, madi_obj_t *check) {
    madi_vm_t *vm = self->vm;
    madi_obj_t *hook = find_hook(self, check);

    if (hook != NULL)
        return takes(self, hook, check, v);

    if (MADI_OBJ_IS_LIMIT(check)) {
        madi_limit_t *limit = MADI_LIMIT(check);

        if (limit->base != NULL)
            return v == vm->t_nil || could_be(self, v, limit->base);

        if (limit->values != NULL) {
            VEC_EACH_PTR(MADI_SEQ_DATA(limit->values), i, one, if (could_be(self, v, one)) return true);
            return false;
        }

        if (limit->item != NULL) {
            if (!MADI_OBJ_IS_TYPE(v, limit->holder))
                return false;

            if (limit->holder == vm->t_list) {
                VEC_EACH_PTR(MADI_SEQ_DATA(v), i, one, if (!could_be(self, one, limit->item)) return false);

            } else {
                HT_EACH(MADI_MAP_DATA(v),
                        i,
                        if ((limit->key != NULL && !could_be(self, MADI_OBJ(i->key), limit->key)) ||
                            !could_be(self, madi_map_get(MADI_MAP(v), MADI_OBJ(i->key)), limit->item)) return false);
            }

            return true;
        }

        if (limit->condition != NULL)
            return could_be(self, v, limit->holder);

        return madi_check_fits(v, check);
    }

    if (MADI_OBJ_IS_DECLARED(check)) {
        if (!MADI_OBJ_IS_TYPE(v, vm->t_map))
            return false;

        madi_record_close(check);
        struct madi_shape *shape = MADI_RECORD(check)->shape;

        for (int i = 0; i < shape->field_count; i++) {
            struct madi_field *field = &shape->fields[i];
            madi_str_t *key;
            madi_obj_t *one = find_value(v, check, field->name, &key);

            if (one == NULL ? field->first == NULL && !field->is_optional : !could_be(self, one, field->check))
                return false;
        }

        return true;
    }

    // Values such as the 'open' of one_of
    return madi_func_is_match(v, check) || (check == vm->t_float && MADI_OBJ_IS_TYPE(v, vm->t_int));
}

// How many names of the map the type has, and with is_named only whether the texts that say what it is fit, such as
// kind : one_of('cat'). Those are -1 if one doesn't
static int count_names(struct converter *self, madi_obj_t *v, madi_obj_t *check, bool is_named) {
    while (MADI_OBJ_IS_LIMIT(check)) {
        madi_obj_t *inside = MADI_LIMIT(check)->base != NULL ? MADI_LIMIT(check)->base : MADI_LIMIT(check)->holder;

        if (inside == NULL || MADI_LIMIT(check)->item != NULL)
            return 0;

        check = inside;
    }

    if (!MADI_OBJ_IS_DECLARED(check) || !MADI_OBJ_IS_TYPE(v, self->vm->t_map) || find_hook(self, check) != NULL)
        return 0;

    madi_record_close(check);
    struct madi_shape *shape = MADI_RECORD(check)->shape;
    int count = 0;

    for (int i = 0; i < shape->field_count; i++) {
        madi_str_t *key;
        madi_obj_t *one = find_value(v, check, shape->fields[i].name, &key);

        if (one == NULL)
            continue;

        if (!is_named) {
            count++;

        } else if (MADI_OBJ_IS_TYPE(one, self->vm->t_str) && MADI_OBJ_IS_LIMIT(shape->fields[i].check) &&
                   MADI_LIMIT(shape->fields[i].check)->values != NULL) {
            if (!could_be(self, one, shape->fields[i].check))
                return -1;

            count++;
        }
    }

    return count;
}

// Returns which of the types in one_of it becomes. If more than one record fits, that's the one with the most of its
// names. If none does, it's the only one whose texts say that it's meant, so that the error is about what's wrong in
// there. A Map takes the ones that nothing says anything about. It's NULL if there's nothing at all
static madi_obj_t *choose(struct converter *self, madi_obj_t *v, madi_obj_t *check) {
    madi_obj_t *best = NULL, *other = NULL, *record = NULL;
    int most = 0, meant = 0, records = 0;

    VEC_EACH_PTR(MADI_SEQ_DATA(MADI_LIMIT(check)->values), i, one, {
        if (!could_be(self, v, one))
            continue;

        if (!is_different(self, one)) {
            other = other != NULL ? other : one;
            continue;
        }

        int count = count_names(self, v, one, false) + 1;

        if (count > most) {
            best = one;
            most = count;
        }
    });

    if (best != NULL)
        return best;

    VEC_EACH_PTR(MADI_SEQ_DATA(MADI_LIMIT(check)->values), i, one, {
        if (count_names(self, v, one, true) > 0) {
            best = one;
            meant++;
        }

        if (MADI_OBJ_IS_DECLARED((madi_obj_t *)one)) {
            record = one;
            records++;
        }
    });

    if (meant == 1 || other != NULL)
        return meant == 1 ? best : other;

    return records == 1 && MADI_OBJ_IS_TYPE(v, self->vm->t_map) ? record : NULL;
}

static madi_obj_t *convert(struct converter *self, madi_obj_t *v, madi_obj_t *check, struct place *place) {
    madi_vm_t *vm = self->vm;

    while (MADI_OBJ_IS_LIMIT(check) && MADI_LIMIT(check)->base != NULL) {
        if (v == vm->t_nil)
            return v;

        check = MADI_LIMIT(check)->base;
    }

    madi_obj_t *hook = find_hook(self, check);

    // TOML has dates of its own
    if (hook != NULL && self->is_toml && MADI_OBJ_IS_RECORD(v) && madi_check_fits(v, check))
        return v;

    if (hook != NULL)
        return convert_with_hook(self, v, check, hook, place);

    if (is_converted(self, check)) {
        // The condition is about what it becomes. This keeps it while that's asked
        madi_scope_stack_push(self->local, convert(self, v, MADI_LIMIT(check)->holder, place));
        v = madi_scope_stack_peek(self->local);

        if (!madi_check_fits(v, check))
            raise_misfit(self, place, check, v);

        return madi_scope_stack_pop(self->local);
    }

    if (MADI_OBJ_IS_LIMIT(check) && MADI_LIMIT(check)->values != NULL && is_different(self, check) &&
        !(self->is_toml && MADI_OBJ_IS_RECORD(v))) {
        madi_obj_t *one = choose(self, v, check);

        if (one == NULL)
            raise_misfit(self, place, check, v);

        // Something like the 'none' in one_of('none', Tea) isn't a type
        return is_different(self, one) ? convert(self, v, one, place) : v;
    }

    if (MADI_OBJ_IS_LIMIT(check) && MADI_LIMIT(check)->item != NULL && MADI_OBJ_IS_TYPE(v, MADI_LIMIT(check)->holder)) {
        return MADI_OBJ_IS_TYPE(v, vm->t_list) ? convert_list(self, v, MADI_LIMIT(check)->item, place)
                                               : convert_map(self, v, check, place);
    }

    if (MADI_OBJ_IS_DECLARED(check) && MADI_OBJ_IS_TYPE(v, vm->t_map))
        return convert_record(self, v, check, place);

    if (check == vm->t_float && MADI_OBJ_IS_TYPE(v, vm->t_int)) {
        // Many programs write 5.0 as 5
        num_t exact = MADI_NUM(v)->data, rounded = num_from_double(num_to_double(exact));

        if (num_cmp(exact, rounded) == 0)
            return MADI_OBJ(madi_num_new(vm, rounded));

        set_place(self, place);
        madi_vm_raise_cstr(
            vm, "%s must be a Float, which can't hold %s exactly", describe_place(self, place), madi_check_describe(v));
    }

    if (!madi_check_fits(v, check))
        raise_misfit(self, place, check, v);

    return v;
}

// Writing
static void write_value(struct converter *self, vec_t *to, madi_obj_t *v, struct place *place, int depth);

static noreturn void raise_unwritable(struct converter *self, struct place *place, madi_str_t *what, const char *why) {
    madi_str_t *message = madi_str_new(self->vm);

    add_cstr(MADI_SEQ_DATA(message), "Cannot write ");
    vec_concat(MADI_SEQ_DATA(message), MADI_SEQ_DATA(what));
    add_cstr(MADI_SEQ_DATA(message), " as JSON");

    if (place != NULL) {
        add_cstr(MADI_SEQ_DATA(message), ", at ");
        add_place(MADI_SEQ_DATA(message), place);
    }

    add_cstr(MADI_SEQ_DATA(message), why);
    set_place(self, place);
    madi_vm_raise_cstr(self->vm, "%s", message);
}

static void write_string(struct converter *self, vec_t *to, madi_str_t *v, struct place *place) {
    madi_vm_t *vm = self->vm;
    static const char names[] = "\"\\bfnrt", values[] = "\"\\\b\f\n\r\t", digits[] = "0123456789abcdef";

    if (MADI_SEQ_DATA(v)->buf->item_size != 1)
        raise_unwritable(self, place, madi_str_new_from_cstr(vm, "a String"), ". It isn't UTF-8");

    const unsigned char *at = (const unsigned char *)MADI_SEQ_DATA(v)->first, *end = at + VEC_COUNT(MADI_SEQ_DATA(v)),
                        *from = at;

    vec_str_push(to, '"');

    while (at < end) {
        int length = text_char_size(at, end);

        if (length == 0)
            raise_unwritable(self, place, madi_str_new_from_cstr(vm, "a String"), ". It isn't UTF-8");

        if (*at >= ' ' && *at != '"' && *at != '\\') {
            at += length;
            continue;
        }

        vec_concat(to, MADI_SEQ_DATA(madi_str_new_from_data(vm, from, (int)(at - from))));
        const char *value = *at != '\0' ? strchr(values, *at) : NULL;

        vec_str_push(to, '\\');

        if (value != NULL) {
            vec_str_push(to, (unsigned char)names[value - values]);

        } else {
            add_cstr(to, "u00");
            vec_str_push(to, (unsigned char)digits[*at >> 4]);
            vec_str_push(to, (unsigned char)digits[*at & 15]);
        }

        from = ++at;
    }

    vec_concat(to, MADI_SEQ_DATA(madi_str_new_from_data(vm, from, (int)(end - from))));
    vec_str_push(to, '"');
}

// Starts a line for the next item, or for the end of them
static void start_line(struct converter *self, vec_t *to) {
    if (!self->is_pretty)
        return;

    vec_str_push(to, '\n');

    for (int i = 0; i < self->indent; i++)
        add_cstr(to, "  ");
}

static void write_start(struct converter *self, vec_t *to, char c) {
    vec_str_push(to, (uint8_t)c);
    self->indent++;
}

static void write_end(struct converter *self, vec_t *to, char c, bool is_empty) {
    self->indent--;

    if (!is_empty)
        start_line(self, to);

    vec_str_push(to, (uint8_t)c);
}

static void write_name(struct converter *self, vec_t *to, madi_str_t *name, struct place *place) {
    start_line(self, to);
    write_string(self, to, name, place);
    add_cstr(to, self->is_pretty ? ": " : ":");
}

static void write_list(struct converter *self, vec_t *to, madi_obj_t *v, struct place *outer, int depth) {
    write_start(self, to, '[');

    // Counts again every time, since to_json could change the list
    for (int i = 0; i < VEC_COUNT(MADI_SEQ_DATA(v)); i++) {
        struct place place = {.outer = outer, .at = i};
        madi_obj_t *one = VEC_AT_PTR(MADI_SEQ_DATA(v), i);

        if (i > 0)
            vec_str_push(to, ',');

        start_line(self, to);

        // A list that was made longer than its values has nothing in between
        write_value(self, to, one != NULL ? one : self->vm->t_nil, &place, depth);
    }

    write_end(self, to, ']', VEC_COUNT(MADI_SEQ_DATA(v)) == 0);
}

static int compare_names(const void *a, const void *b) {
    vec_t *x = MADI_SEQ_DATA(*(madi_obj_t **)a), *y = MADI_SEQ_DATA(*(madi_obj_t **)b);
    int shorter = VEC_COUNT(x) < VEC_COUNT(y) ? VEC_COUNT(x) : VEC_COUNT(y);
    int result = shorter > 0 ? memcmp(x->first, y->first, (size_t)shorter) : 0;

    return result != 0 ? result : VEC_COUNT(x) - VEC_COUNT(y);
}

// Sorts the names, so that maps with the same contents are always the same text
static void write_map(struct converter *self, vec_t *to, madi_obj_t *v, struct place *outer, int depth) {
    madi_list_t *names = madi_list_new(self->vm);

    madi_scope_stack_push(self->local, MADI_OBJ(names));

    HT_EACH(MADI_MAP_DATA(v), i, {
        if (!MADI_OBJ_IS_TYPE(MADI_OBJ(i->key), self->vm->t_str))
            madi_vm_raise_cstr(
                self->vm, "Names in JSON have to be text, not %s", madi_check_describe(MADI_OBJ(i->key)));

        vec_ptr_push(MADI_SEQ_DATA(names), (void *)i->key);
    });

    if (VEC_COUNT(MADI_SEQ_DATA(names)) > 1)
        qsort(
            MADI_SEQ_DATA(names)->first, (size_t)VEC_COUNT(MADI_SEQ_DATA(names)), sizeof(madi_obj_t *), compare_names);

    write_start(self, to, '{');

    VEC_EACH_PTR(MADI_SEQ_DATA(names), i, name, {
        struct place place = {.outer = outer};

        place.key = MADI_STR(name);

        madi_obj_t *one = madi_map_get(MADI_MAP(v), name);

        if (i > 0)
            vec_str_push(to, ',');

        write_name(self, to, MADI_STR(name), &place);
        write_value(self, to, one != NULL ? one : self->vm->t_nil, &place, depth);
    });

    write_end(self, to, '}', VEC_COUNT(MADI_SEQ_DATA(names)) == 0);
    madi_scope_stack_pop(self->local);
}

static void write_added(struct converter *self, vec_t *to, madi_obj_t *v, struct place *outer, int depth) {
    vec_t *names = madi_record_get_added(v);
    bool is_first = MADI_RECORD(madi_obj_parent(v))->shape->field_count == 0;

    VEC_EACH_PTR(names, i, name, {
        madi_obj_t *more = MADI_RECORD(v)->more;
        struct madi_slot *slot = madi_obj_get_slot(more, name);
        struct place place = {.outer = outer};

        place.field = MADI_STR(name);

        if (slot == NULL)
            continue;

        if (!is_first)
            vec_str_push(to, ',');

        is_first = false;
        write_name(self, to, MADI_STR(name), &place);
        write_value(self, to, madi_obj_get_value_from_slot(more, slot), &place, depth);
    });
    vec_free(names);
}

static void write_record(struct converter *self, vec_t *to, madi_obj_t *v, struct place *outer, int depth) {
    struct madi_shape *shape = MADI_RECORD(madi_obj_parent(v))->shape;

    write_start(self, to, '{');

    for (int i = 0; i < shape->field_count; i++) {
        madi_str_t *name = shape->fields[i].name;
        struct place place = {.outer = outer, .field = name};

        if (i > 0)
            vec_str_push(to, ',');

        write_name(self, to, name, &place);
        write_value(self, to, madi_obj_get_value_from_slot(v, madi_obj_get_slot(v, MADI_OBJ(name))), &place, depth);
    }

    if (self->is_whole)
        write_added(self, to, v, outer, depth);

    write_end(self, to, '}', shape->field_count == 0);
}

static void write_other(struct converter *self, vec_t *to, madi_obj_t *v, struct place *place, int depth) {
    madi_vm_t *vm = self->vm;
    madi_obj_t *hook = !MADI_OBJ_OWNS_VIEW(v) ? find_hook(self, v) : NULL;

    if (hook != NULL) {
        set_place(self, place);
        madi_obj_t *plain = call(self, v, hook, NULL);

        if (plain == NULL)
            madi_vm_raise_cstr(vm, "to_json of %s can't take arguments", madi_check_describe(v));

        vec_clear(MADI_SEQ_DATA(self->place));
        write_value(self, to, plain, place, depth);

    } else if (MADI_OBJ_IS_INSTANCE(v) && !madi_record_has_private(madi_obj_parent(v))) {
        write_record(self, to, v, place, depth);

    } else {
        raise_unwritable(self, place, madi_check_describe(v), "");
    }
}

static void write_value(struct converter *self, vec_t *to, madi_obj_t *v, struct place *place, int depth) {
    madi_vm_t *vm = self->vm;

    v = madi_task_get_value(v);

    // Saving something as another type saves everything
    if (self->is_whole)
        v = madi_record_get_whole(v);

    if (depth > MAX_DEPTH)
        madi_vm_raise_cstr(vm, "Cannot write JSON with so many lists and maps inside of each other");

    // Keeps it while a to_json runs
    madi_scope_stack_push(self->local, v);

    if (v == vm->t_nil) {
        add_cstr(to, "null");

    } else if (v == vm->t_true || v == vm->t_false) {
        add_cstr(to, v == vm->t_true ? "true" : "false");

    } else if (MADI_OBJ_OWNS_VIEW(v)) {
        raise_unwritable(self, place, madi_check_describe(v), "");

    } else if (MADI_OBJ_IS_TYPE(v, vm->t_str)) {
        write_string(self, to, MADI_STR(v), place);

    } else if (MADI_OBJ_IS_TYPE(v, vm->t_num)) {
        char cstr[NUM_CSTR_SIZE];

        if (!isfinite(MADI_NUM_TO_DOUBLE(v)))
            raise_unwritable(self, place, madi_check_describe(v), "");

        num_to_cstr(MADI_NUM(v)->data, cstr);
        add_cstr(to, cstr);

    } else if (MADI_OBJ_IS_TYPE(v, vm->t_list)) {
        write_list(self, to, v, place, depth + 1);

    } else if (MADI_OBJ_IS_TYPE(v, vm->t_map)) {
        write_map(self, to, v, place, depth + 1);

    } else {
        write_other(self, to, v, place, depth + 1);
    }

    madi_scope_stack_pop(self->local);
}

// ext map - funcs
static struct converter new_converter(madi_vm_t *vm, madi_scope_t *local, const char *hook, madi_obj_t *place) {
    struct converter self = {.vm = vm, .local = local, .place = MADI_LIST(place), .source = "JSON"};

    self.hook = madi_str_new_from_cstr(vm, hook);
    madi_scope_stack_push(local, MADI_OBJ(self.hook));
    return self;
}

static void read_json_str(madi_obj_t *self, madi_scope_t *local) {
    (void)self;
    MADI_RETURN(read_text(MADI_STR(MADI_ARG(0)), NULL));
}

// The list gets the place of a value that's wrong
static void read_as(madi_obj_t *self, madi_scope_t *local, bool is_whole) {
    if (!madi_check_is_type(MADI_ARG(1)))
        madi_vm_raise_cstr(MADI_VM, "JSON.read needs a type, not %s", madi_check_describe(MADI_ARG(1)));

    struct converter converter = new_converter(MADI_VM, local, "from_json", MADI_ARG(2));

    converter.is_whole = is_whole;
    madi_obj_t *v = read_text(MADI_STR(MADI_ARG(0)), NULL);

    madi_scope_stack_push(local, v);
    MADI_RETURN(convert(&converter, v, MADI_ARG(1), NULL));
}

static void read_json_str_obj_list(madi_obj_t *self, madi_scope_t *local) {
    read_as(self, local, false);
}

static void load_json_str_obj_list(madi_obj_t *self, madi_scope_t *local) {
    read_as(self, local, true);
}

// For a value from JSON whose type wasn't known until now
madi_obj_t *madi_json_convert(madi_scope_t *local, madi_str_t *name, madi_obj_t *check, madi_obj_t *v) {
    madi_vm_t *vm = MADI_VM_OF(local);
    madi_list_t *places = madi_list_new(vm);

    madi_scope_stack_push(local, MADI_OBJ(places));
    struct converter converter = new_converter(vm, local, "from_json", MADI_OBJ(places));
    struct place place = {.field = name};

    converter.is_whole = true;
    madi_obj_t *result = convert(&converter, v, check, &place);

    madi_scope_stack_pop(local);
    madi_scope_stack_pop(local);
    return result;
}

// A database has no lists, maps or records, so they're kept as JSON. It also has 0 and 1 instead of Boolean
static madi_obj_t *read_column(struct converter *self, madi_obj_t *v, madi_obj_t *check) {
    madi_vm_t *vm = self->vm;

    while (MADI_OBJ_IS_LIMIT(check) && MADI_LIMIT(check)->base != NULL)
        check = MADI_LIMIT(check)->base;

    if (find_hook(self, check) != NULL)
        return v;

    while (MADI_OBJ_IS_LIMIT(check) && MADI_LIMIT(check)->holder != NULL)
        check = MADI_LIMIT(check)->holder;

    if (check == vm->t_bool && MADI_OBJ_IS_TYPE(v, vm->t_int)) {
        num_t zero = num_from_int(0), one = num_from_int(1);

        if (num_cmp(MADI_NUM(v)->data, zero) == 0)
            return vm->t_false;

        if (num_cmp(MADI_NUM(v)->data, one) == 0)
            return vm->t_true;
    }

    // A text without a number stays one, so the error says what it is
    if (self->has_text_numbers && MADI_OBJ_IS_TYPE(v, vm->t_str) &&
        (check == vm->t_num || check == vm->t_int || check == vm->t_float)) {
        madi_num_t *num = madi_num_new_from_str(MADI_STR(v));

        return num == NULL ? v : MADI_OBJ(num);
    }

    if (MADI_OBJ_IS_TYPE(v, vm->t_str) && (check == vm->t_list || check == vm->t_map || MADI_OBJ_IS_DECLARED(check)))
        return read_text(MADI_STR(v), NULL);

    return v;
}

// Makes one of the type from the names of columns and their values. Types that aren't records get the only column.
// The last argument is whether numbers can be text, as Postgres has those with many digits
static void read_row_list_list_obj_list_bool(madi_obj_t *self, madi_scope_t *local) {
    vec_t *names = MADI_SEQ_DATA(MADI_ARG(0)), *values = MADI_SEQ_DATA(MADI_ARG(1));
    madi_obj_t *type = MADI_ARG(2);

    if (!madi_check_is_type(type))
        madi_vm_raise_cstr(MADI_VM, "Rows need a type, not %s", madi_check_describe(type));

    struct converter converter = new_converter(MADI_VM, local, "from_json", MADI_ARG(3));
    bool is_record = MADI_OBJ_IS_DECLARED(type) && find_hook(&converter, type) == NULL;

    converter.source = "row";
    converter.has_text_numbers = MADI_ARG(4) == MADI_VM->t_true;

    if (!is_record && type != MADI_VM->t_map) {
        if (VEC_COUNT(names) != 1) {
            char count[16];

            snprintf(count, sizeof(count), "%d", VEC_COUNT(names));
            madi_vm_raise_cstr(MADI_VM,
                               "%s has one value, but the row has %s columns. Use a type with a field for each",
                               madi_check_describe(type),
                               madi_str_new_from_cstr(MADI_VM, count));
        }

        madi_obj_t *v = read_column(&converter, MADI_OBJ(VEC_AT_PTR(values, 0)), type);

        madi_scope_stack_push(local, v);
        MADI_RETURN(convert(&converter, v, type, NULL));
    }

    madi_map_t *row = madi_map_new(MADI_VM);

    madi_scope_stack_push(local, MADI_OBJ(row));

    if (is_record)
        madi_record_close(type);

    VEC_EACH_PTR(names, i, name, {
        madi_obj_t *v = MADI_OBJ(VEC_AT_PTR(values, i));

        madi_obj_t *check = is_record ? madi_record_get_check(type, name) : NULL;

        // The place is only for JSON in a column that can't be read
        if (check != NULL) {
            struct place place = {.field = MADI_STR(name)};

            set_place(&converter, &place);
            v = read_column(&converter, v, check);
        }

        madi_map_set(row, name, v);
    });

    vec_clear(MADI_SEQ_DATA(converter.place));
    MADI_RETURN(is_record ? convert(&converter, MADI_OBJ(row), type, NULL) : MADI_OBJ(row));
}

// Makes one of the type from what TOML.read or YAML.read made. The first list gets the place of a value that's wrong.
// The last argument is a list for names that no type has, or anything else if there can't be any
static void read_settings(madi_obj_t *self, madi_scope_t *local, const char *source) {
    if (!madi_check_is_type(MADI_ARG(1)))
        madi_vm_raise_cstr(MADI_VM,
                           "%s.read needs a type, not %s",
                           madi_str_new_from_cstr(MADI_VM, source),
                           madi_check_describe(MADI_ARG(1)));

    struct converter converter = new_converter(MADI_VM, local, "from_json", MADI_ARG(2));

    converter.source = source;
    converter.is_toml = true;
    converter.others = MADI_OBJ_IS_TYPE(MADI_ARG(3), MADI_VM->t_list) ? MADI_LIST(MADI_ARG(3)) : NULL;
    MADI_RETURN(convert(&converter, MADI_ARG(0), MADI_ARG(1), NULL));
}

static void read_toml_map_obj_list_obj(madi_obj_t *self, madi_scope_t *local) {
    read_settings(self, local, "TOML");
}

static void read_yaml_obj_obj_list_obj(madi_obj_t *self, madi_scope_t *local) {
    read_settings(self, local, "YAML");
}

static void write_as(madi_obj_t *self, madi_scope_t *local, bool is_whole, bool is_pretty) {
    struct converter converter = new_converter(MADI_VM, local, "to_json", MADI_ARG(1));
    madi_str_t *result = madi_str_new(MADI_VM);

    converter.is_whole = is_whole;
    converter.is_pretty = is_pretty;
    madi_scope_stack_push(local, MADI_OBJ(result));
    write_value(&converter, MADI_SEQ_DATA(result), MADI_ARG(0), NULL, 0);
    MADI_RETURN(result);
}

static void write_json_obj_list(madi_obj_t *self, madi_scope_t *local) {
    write_as(self, local, false, false);
}

static void pretty_json_obj_list(madi_obj_t *self, madi_scope_t *local) {
    write_as(self, local, false, true);
}

static void save_json_obj_list(madi_obj_t *self, madi_scope_t *local) {
    write_as(self, local, true, false);
}

// Returns the start, end and value of every string, one after the other
static void strings_json_str(madi_obj_t *self, madi_scope_t *local) {
    madi_list_t *strings = madi_list_new(MADI_VM);

    read_text(MADI_STR(MADI_ARG(0)), strings);

    // Positions of characters instead of bytes. They only go up
    const uint8_t *first = (const uint8_t *)MADI_SEQ_DATA(MADI_ARG(0))->first, *at = first;
    int position = 0;

    VEC_EACH_PTR(MADI_SEQ_DATA(strings), i, v, {
        if (i % 3 == 2)
            continue;

        for (; at - first < MADI_NUM_TO_INDEX(v); at++)
            position += (*at & 0xc0) != 0x80;

        vec_ptr_set(MADI_SEQ_DATA(strings), i, madi_num_new_from_int(MADI_VM, position));
    });
    MADI_RETURN(strings);
}

void madi_json_lib_init(madi_vm_t *vm) {
    madi_obj_t *json = madi_obj_alloc(vm->t_obj), *str = vm->t_str, *obj = vm->t_obj, *list = vm->t_list;

    madi_global_set("JSON", json);
    madi_obj_set_cfunc_madi(json, "read", read_json_str, str, NULL);
    madi_obj_set_cfunc_madi(json, "_read", read_json_str_obj_list, str, obj, list, NULL);
    madi_obj_set_cfunc_madi(
        json, "_read_row", read_row_list_list_obj_list_bool, list, list, obj, list, vm->t_bool, NULL);
    madi_obj_set_cfunc_madi(json, "_read_toml", read_toml_map_obj_list_obj, vm->t_map, obj, list, obj, NULL);
    madi_obj_set_cfunc_madi(json, "_read_yaml", read_yaml_obj_obj_list_obj, obj, obj, list, obj, NULL);
    madi_obj_set_cfunc_madi(json, "_write", write_json_obj_list, obj, list, NULL);
    madi_obj_set_cfunc_madi(json, "_load", load_json_str_obj_list, str, obj, list, NULL);
    madi_obj_set_cfunc_madi(json, "_pretty", pretty_json_obj_list, obj, list, NULL);
    madi_obj_set_cfunc_madi(json, "_save", save_json_obj_list, obj, list, NULL);
    madi_obj_set_cfunc_madi(json, "_strings", strings_json_str, str, NULL);
}
