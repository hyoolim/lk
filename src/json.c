// Reads and writes JSON as in RFC 8259. The rest of it is in stdlib/Init.madi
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

// Returns how many bytes the character has, or 0 if it's not UTF-8
static int get_char_length(const unsigned char *at, const unsigned char *end) {
    int length = at[0] < 0x80 ? 1 : at[0] < 0xc2 ? 0 : at[0] < 0xe0 ? 2 : at[0] < 0xf0 ? 3 : at[0] < 0xf5 ? 4 : 0;

    if (length > end - at)
        return 0;

    for (int i = 1; i < length; i++) {
        if ((at[i] & 0xc0) != 0x80)
            return 0;
    }

    // Written longer than needed, half of a character, or too big
    if ((at[0] == 0xe0 && at[1] < 0xa0) || (at[0] == 0xed && at[1] > 0x9f) || (at[0] == 0xf0 && at[1] < 0x90) ||
        (at[0] == 0xf4 && at[1] > 0x8f))
        return 0;

    return length;
}

static void add_char(vec_t *text, uint32_t c) {
    if (c < 0x80) {
        vec_str_push(text, c);
        return;
    }

    if (c < 0x800) {
        vec_str_push(text, 0xc0 | c >> 6);

    } else {
        if (c < 0x10000) {
            vec_str_push(text, 0xe0 | c >> 12);

        } else {
            vec_str_push(text, 0xf0 | c >> 18);
            vec_str_push(text, 0x80 | (c >> 12 & 0x3f));
        }

        vec_str_push(text, 0x80 | (c >> 6 & 0x3f));
    }

    vec_str_push(text, 0x80 | (c & 0x3f));
}

// Reading
// Nothing is freed while this runs, since memory is only cleaned up between the steps of a program
struct reader {
    lk_vm_t *vm;
    const unsigned char *first;
    const unsigned char *at;
    const unsigned char *end;
    lk_list_t *strings; // Gets the start, end and value of every string, or NULL
    int depth;
};

// Says where it is but not what's there, which can be private
static noreturn void raise_unreadable(struct reader *self, const unsigned char *at, const char *why) {
    lk_str_t *message = lk_str_new(self->vm);
    int line = 1, column = 1;

    for (const unsigned char *c = self->first; c < at; c++) {
        column++;

        if (*c == '\n') {
            line++;
            column = 1;
        }
    }

    add_cstr(VEC(message), "Cannot read JSON at line ");
    add_int(VEC(message), line);
    add_cstr(VEC(message), ", column ");
    add_int(VEC(message), column);
    add_cstr(VEC(message), ": ");
    add_cstr(VEC(message), at >= self->end ? "it ends too early" : why);
    lk_vm_raise_cstr(self->vm, "%s", message);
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

    add_char(to, code);
}

static lk_str_t *read_string(struct reader *self) {
    const unsigned char *start = self->at++, *from = self->at;
    lk_str_t *result = NULL;

    for (;;) {
        int c = peek(self);

        if (c == '"' || c == '\\') {
            lk_str_t *part = lk_str_new_from_data(self->vm, from, (int)(self->at++ - from));

            if (result == NULL)
                result = part;

            else
                vec_concat(VEC(result), VEC(part));

            if (c == '"')
                break;

            read_escape(self, VEC(result));
            from = self->at;
            continue;
        }

        if (c < ' ')
            raise_unreadable(self, self->at, "a new line, tab or the like has to be written as \\n, \\t or \\u0000");

        int length = get_char_length(self->at, self->end);

        if (length == 0)
            raise_unreadable(self, self->at, "this isn't UTF-8");

        self->at += length;
    }

    if (self->strings != NULL) {
        vec_t *strings = VEC(self->strings);

        vec_ptr_push(strings, lk_num_new_from_int(self->vm, start - self->first));
        vec_ptr_push(strings, lk_num_new_from_int(self->vm, self->at - self->first));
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

static lk_obj_t *read_number(struct reader *self) {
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

        return LK_OBJ(lk_num_new_from_int(self->vm, is_negative ? i : -i));
    }

    // Always gives the nearest double. The text ends with a 0 byte, so this can't go too far
    double d = strtod((const char *)start, NULL);

    if (isinf(d))
        raise_unreadable(self, start, "this number is too big");

    return LK_OBJ(lk_num_new_from_double(self->vm, d));
}

static lk_obj_t *read_value(struct reader *self);

static lk_obj_t *read_list(struct reader *self) {
    lk_list_t *result = lk_list_new(self->vm);

    self->at++;

    if (skip_spaces(self) == ']') {
        self->at++;
        return LK_OBJ(result);
    }

    for (;;) {
        vec_ptr_push(VEC(result), lk_obj_add_ref(LK_OBJ(result), read_value(self)));
        int c = skip_spaces(self);

        if (c != ',' && c != ']')
            raise_unreadable(self, self->at, "expected , or ]");

        self->at++;

        if (c == ']')
            return LK_OBJ(result);
    }
}

static lk_obj_t *read_map(struct reader *self) {
    lk_map_t *result = lk_map_new(self->vm);

    self->at++;

    if (skip_spaces(self) == '}') {
        self->at++;
        return LK_OBJ(result);
    }

    for (;;) {
        const unsigned char *start = self->at;

        if (skip_spaces(self) != '"')
            raise_unreadable(self, self->at, "expected a name in double quotes");

        start = self->at;
        lk_str_t *name = read_string(self);

        // Programs don't agree on which one counts
        if (lk_map_get(result, LK_OBJ(name)) != NULL)
            raise_unreadable(self, start, "this name is already used in the same object");

        if (skip_spaces(self) != ':')
            raise_unreadable(self, self->at, "expected :");

        self->at++;
        lk_map_set(result, LK_OBJ(name), read_value(self));
        int c = skip_spaces(self);

        if (c != ',' && c != '}')
            raise_unreadable(self, self->at, "expected , or }");

        self->at++;

        if (c == '}')
            return LK_OBJ(result);
    }
}

static bool skip_word(struct reader *self, const char *word) {
    size_t length = strlen(word);

    if ((size_t)(self->end - self->at) < length || memcmp(self->at, word, length) != 0)
        return false;

    self->at += length;
    return true;
}

static lk_obj_t *read_value(struct reader *self) {
    int c = skip_spaces(self);

    if (c == '"')
        return LK_OBJ(read_string(self));

    if (c == '-' || is_digit(c))
        return read_number(self);

    if (c == '[' || c == '{') {
        if (self->depth == MAX_DEPTH)
            raise_unreadable(self, self->at, "there are too many lists and objects inside of each other");

        self->depth++;
        lk_obj_t *result = c == '[' ? read_list(self) : read_map(self);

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

static lk_obj_t *read_text(lk_str_t *text, lk_list_t *strings) {
    if (VEC(text)->buf->item_size != 1)
        lk_vm_raise_cstr(LK_VM(text), "Cannot read JSON that isn't UTF-8");

    struct reader self = {.vm = LK_VM(text), .strings = strings};

    self.first = self.at = (const unsigned char *)vec_str_tocstr(VEC(text));
    self.end = self.first + VEC_COUNT(VEC(text));

    // Some programs put this mark in front of UTF-8
    skip_word(&self, "\xef\xbb\xbf");
    lk_obj_t *result = read_value(&self);

    if (skip_spaces(&self) >= 0)
        raise_unreadable(&self, self.at, "expected nothing after the value");

    return result;
}

// Using types
struct converter {
    lk_vm_t *vm;
    lk_scope_t *local;
    lk_str_t *hook;   // The name from_json or to_json
    lk_list_t *place; // Where the value for an error is gets added to this
};

// Where a value is, from the inside out. One without a name or key is an item of a list
struct place {
    struct place *outer;
    lk_str_t *field;
    lk_str_t *key;
    int at;
};

static void add_place(vec_t *text, struct place *place) {
    if (place == NULL)
        return;

    add_place(text, place->outer);

    if (place->field != NULL) {
        if (VEC_COUNT(text) > 0)
            vec_str_push(text, '.');

        vec_concat(text, VEC(place->field));

    } else if (place->key != NULL) {
        add_cstr(text, "('");
        vec_concat(text, VEC(place->key));
        add_cstr(text, "')");

    } else {
        vec_str_push(text, '(');
        add_int(text, place->at);
        vec_str_push(text, ')');
    }
}

// Returns NULL for the whole value
static lk_str_t *get_place(struct converter *self, struct place *place) {
    if (place == NULL)
        return NULL;

    lk_str_t *result = lk_str_new(self->vm);

    add_place(VEC(result), place);
    return result;
}

static void set_place(struct converter *self, struct place *place) {
    lk_str_t *text = get_place(self, place);

    vec_clear(VEC(self->place));

    if (text != NULL)
        vec_ptr_push(VEC(self->place), text);
}

// Like "items(2).price in the JSON"
static lk_str_t *describe_place(struct converter *self, struct place *place) {
    lk_str_t *result = get_place(self, place);

    if (result == NULL)
        return lk_str_new_from_cstr(self->vm, "The JSON");

    add_cstr(VEC(result), " in the JSON");
    return result;
}

// Calls a function written in Madi and returns what it does, or NULL if it doesn't take the argument
static lk_obj_t *call(struct converter *self, lk_obj_t *receiver, lk_obj_t *hook, lk_obj_t *arg) {
    lk_vm_t *vm = self->vm;

    if (!LK_OBJ_ISCALLABLE(hook))
        lk_vm_raise_cstr(vm, "%s must be a function", self->hook);

    // Has nothing to run, and only gets the result, also if it comes from a return in a block
    lk_scope_t *result = lk_scope_new(vm);

    result->first = result->next = NULL;
    result->returnto = NULL;

    lk_scope_t *args = lk_scope_new(vm);

    if (arg != NULL)
        lk_scope_stack_push(args, arg);

    lk_func_t *func = lk_func_match(LK_FUNC(hook), args, receiver);

    if (func == NULL) {
        vm->currscope = self->local;
        return NULL;
    }

    lk_lfunc_t *code = lk_func_check_link(LK_OBJ(func));

    args->argc = arg != NULL;
    args->first = args->next = code->first;
    args->receiver = args->self = receiver;
    args->func = hook;
    args->parent = code->scope;
    lk_scope_enter(args, code->scope, func);
    args->world = code->scope->world;
    lk_obj_add_ref(LK_OBJ(args), LK_OBJ(code->scope));

    // An error goes on to whoever wanted the JSON
    args->caller = self->local;
    lk_vm_do_eval_func(vm);
    vm->currscope = self->local;
    return lk_scope_stack_peek(result);
}

static lk_obj_t *find_hook(struct converter *self, lk_obj_t *v) {
    struct lk_slot *slot = lk_obj_find_slot(v, LK_OBJ(self->hook), false, NULL);
    return slot != NULL ? lk_obj_get_value_from_slot(v, slot) : NULL;
}

static noreturn void raise_misfit(struct converter *self, struct place *place, lk_obj_t *check, lk_obj_t *v) {
    set_place(self, place);
    lk_vm_raise_cstr(self->vm, "%s", lk_check_explain(self->vm, describe_place(self, place), NULL, NULL, check, v));
}

static lk_obj_t *convert(struct converter *self, lk_obj_t *v, lk_obj_t *check, struct place *outer);

static lk_obj_t *
convert_with_hook(struct converter *self, lk_obj_t *v, lk_obj_t *check, lk_obj_t *hook, struct place *place) {
    lk_vm_t *vm = self->vm;

    set_place(self, place);
    lk_obj_t *result = call(self, check, hook, v);

    // The value can be private, so these don't show it
    if (result == NULL)
        lk_vm_raise_cstr(
            vm, "%s isn't what from_json of %s takes", describe_place(self, place), lk_check_describe(check));

    lk_scope_stack_push(self->local, result);

    if (!lk_check_fits(result, check))
        lk_vm_raise_cstr(vm, "from_json of %s returned something else", lk_check_describe(check));

    vec_clear(VEC(self->place));
    lk_scope_stack_pop(self->local);
    return result;
}

// Everything is made from new, so nothing in it was shared before
static lk_obj_t *convert_list(struct converter *self, lk_obj_t *v, lk_obj_t *item, struct place *outer) {
    lk_list_t *result = lk_list_new(self->vm);

    lk_scope_stack_push(self->local, LK_OBJ(result));

    for (int i = 0; i < VEC_COUNT(VEC(v)); i++) {
        struct place place = {.outer = outer, .at = i};
        lk_obj_t *one = convert(self, VEC_ATPTR(VEC(v), i), item, &place);

        vec_ptr_push(VEC(result), lk_obj_add_ref(LK_OBJ(result), one));
    }

    return lk_scope_stack_pop(self->local);
}

static lk_obj_t *convert_map(struct converter *self, lk_obj_t *v, lk_obj_t *item, struct place *outer) {
    lk_map_t *result = lk_map_new(self->vm);

    lk_scope_stack_push(self->local, LK_OBJ(result));

    lk_list_t *names = lk_map_keys(LK_MAP(v));

    lk_scope_stack_push(self->local, LK_OBJ(names));

    VEC_EACH_PTR(VEC(names), i, name, {
        struct place place = {.outer = outer};

        place.key = LK_STRING(name);
        lk_map_set(result, name, convert(self, lk_map_get(LK_MAP(v), name), item, &place));
    });

    lk_scope_stack_pop(self->local);
    return lk_scope_stack_pop(self->local);
}

// Services add new fields over time, so the ones that aren't declared are left out
static lk_obj_t *convert_record(struct converter *self, lk_obj_t *v, lk_obj_t *type, struct place *outer) {
    lk_map_t *values = lk_map_new(self->vm);

    lk_record_close(type);
    lk_scope_stack_push(self->local, LK_OBJ(values));
    struct lk_shape *shape = LK_RECORD(type)->shape;

    for (int i = 0; i < shape->field_count; i++) {
        struct lk_field *field = &shape->fields[i];
        lk_obj_t *one = lk_map_get(LK_MAP(v), LK_OBJ(field->name));
        struct place place = {.outer = outer, .field = field->name};

        if (one != NULL)
            lk_map_set(values, LK_OBJ(field->name), convert(self, one, field->check, &place));
    }

    set_place(self, outer);
    lk_obj_t *result = lk_record_new_from_map(type, values, self->local, get_place(self, outer));

    vec_clear(VEC(self->place));
    lk_scope_stack_pop(self->local);
    lk_scope_stack_pop(self->local);
    return result;
}

// Whether it's a type with a condition, for something that isn't the same in JSON, such as a record
static bool is_converted(struct converter *self, lk_obj_t *check) {
    if (!LK_OBJ_ISLIMIT(check) || LK_LIMIT(check)->condition == NULL)
        return false;

    lk_obj_t *holder = LK_LIMIT(check)->holder;

    return is_converted(self, holder) || find_hook(self, holder) != NULL || LK_OBJ_ISDECLARED(holder) ||
           holder == self->vm->t_float || lk_check_has_part(holder);
}

static lk_obj_t *convert(struct converter *self, lk_obj_t *v, lk_obj_t *check, struct place *place) {
    lk_vm_t *vm = self->vm;

    while (LK_OBJ_ISLIMIT(check) && LK_LIMIT(check)->base != NULL) {
        if (v == vm->t_nil)
            return v;

        check = LK_LIMIT(check)->base;
    }

    lk_obj_t *hook = find_hook(self, check);

    if (hook != NULL)
        return convert_with_hook(self, v, check, hook, place);

    if (is_converted(self, check)) {
        // The condition is about what it becomes. This keeps it while that's asked
        lk_scope_stack_push(self->local, convert(self, v, LK_LIMIT(check)->holder, place));
        v = lk_scope_stack_peek(self->local);

        if (!lk_check_fits(v, check))
            raise_misfit(self, place, check, v);

        return lk_scope_stack_pop(self->local);
    }

    if (LK_OBJ_ISLIMIT(check) && LK_LIMIT(check)->item != NULL && LK_OBJ_ISTYPE(v, LK_LIMIT(check)->holder)) {
        lk_obj_t *item = LK_LIMIT(check)->item;
        return LK_OBJ_ISTYPE(v, vm->t_list) ? convert_list(self, v, item, place) : convert_map(self, v, item, place);
    }

    if (LK_OBJ_ISDECLARED(check) && LK_OBJ_ISTYPE(v, vm->t_map))
        return convert_record(self, v, check, place);

    if (check == vm->t_float && LK_OBJ_ISTYPE(v, vm->t_int)) {
        // Many programs write 5.0 as 5
        num_t exact = LK_NUMBER(v)->data, rounded = num_from_double(num_to_double(exact));

        if (num_cmp(exact, rounded) == 0)
            return LK_OBJ(lk_num_new(vm, rounded));

        set_place(self, place);
        lk_vm_raise_cstr(
            vm, "%s must be a Float, which can't hold %s exactly", describe_place(self, place), lk_check_describe(v));
    }

    if (!lk_check_fits(v, check))
        raise_misfit(self, place, check, v);

    return v;
}

// Writing
static void write_value(struct converter *self, vec_t *to, lk_obj_t *v, struct place *place, int depth);

static noreturn void raise_unwritable(struct converter *self, struct place *place, lk_str_t *what, const char *why) {
    lk_str_t *message = lk_str_new(self->vm);

    add_cstr(VEC(message), "Cannot write ");
    vec_concat(VEC(message), VEC(what));
    add_cstr(VEC(message), " as JSON");

    if (place != NULL) {
        add_cstr(VEC(message), ", at ");
        add_place(VEC(message), place);
    }

    add_cstr(VEC(message), why);
    set_place(self, place);
    lk_vm_raise_cstr(self->vm, "%s", message);
}

static void write_string(struct converter *self, vec_t *to, lk_str_t *v, struct place *place) {
    lk_vm_t *vm = self->vm;
    static const char names[] = "\"\\bfnrt", values[] = "\"\\\b\f\n\r\t", digits[] = "0123456789abcdef";

    if (VEC(v)->buf->item_size != 1)
        raise_unwritable(self, place, lk_str_new_from_cstr(vm, "a String"), ". It isn't UTF-8");

    const unsigned char *at = (const unsigned char *)VEC(v)->first, *end = at + VEC_COUNT(VEC(v)), *from = at;

    vec_str_push(to, '"');

    while (at < end) {
        int length = get_char_length(at, end);

        if (length == 0)
            raise_unwritable(self, place, lk_str_new_from_cstr(vm, "a String"), ". It isn't UTF-8");

        if (*at >= ' ' && *at != '"' && *at != '\\') {
            at += length;
            continue;
        }

        vec_concat(to, VEC(lk_str_new_from_data(vm, from, (int)(at - from))));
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

    vec_concat(to, VEC(lk_str_new_from_data(vm, from, (int)(end - from))));
    vec_str_push(to, '"');
}

static void write_list(struct converter *self, vec_t *to, lk_obj_t *v, struct place *outer, int depth) {
    vec_str_push(to, '[');

    // Counts again every time, since to_json could change the list
    for (int i = 0; i < VEC_COUNT(VEC(v)); i++) {
        struct place place = {.outer = outer, .at = i};
        lk_obj_t *one = VEC_ATPTR(VEC(v), i);

        if (i > 0)
            vec_str_push(to, ',');

        // A list that was made longer than its values has nothing in between
        write_value(self, to, one != NULL ? one : self->vm->t_nil, &place, depth);
    }

    vec_str_push(to, ']');
}

static int compare_names(const void *a, const void *b) {
    vec_t *x = VEC(*(lk_obj_t **)a), *y = VEC(*(lk_obj_t **)b);
    int shorter = VEC_COUNT(x) < VEC_COUNT(y) ? VEC_COUNT(x) : VEC_COUNT(y);
    int result = shorter > 0 ? memcmp(x->first, y->first, (size_t)shorter) : 0;

    return result != 0 ? result : VEC_COUNT(x) - VEC_COUNT(y);
}

// Sorts the names, so that maps with the same contents are always the same text
static void write_map(struct converter *self, vec_t *to, lk_obj_t *v, struct place *outer, int depth) {
    lk_list_t *names = lk_list_new(self->vm);

    lk_scope_stack_push(self->local, LK_OBJ(names));

    HT_EACH(QPHASH(v), i, {
        if (!LK_OBJ_ISTYPE(LK_OBJ(i->key), self->vm->t_str))
            lk_vm_raise_cstr(self->vm, "Names in JSON have to be text, not %s", lk_check_describe(LK_OBJ(i->key)));

        vec_ptr_push(VEC(names), (void *)i->key);
    });

    if (VEC_COUNT(VEC(names)) > 1)
        qsort(VEC(names)->first, (size_t)VEC_COUNT(VEC(names)), sizeof(lk_obj_t *), compare_names);

    vec_str_push(to, '{');

    VEC_EACH_PTR(VEC(names), i, name, {
        struct place place = {.outer = outer};

        place.key = LK_STRING(name);

        lk_obj_t *one = lk_map_get(LK_MAP(v), name);

        if (i > 0)
            vec_str_push(to, ',');

        write_string(self, to, LK_STRING(name), &place);
        vec_str_push(to, ':');
        write_value(self, to, one != NULL ? one : self->vm->t_nil, &place, depth);
    });

    vec_str_push(to, '}');
    lk_scope_stack_pop(self->local);
}

static void write_record(struct converter *self, vec_t *to, lk_obj_t *v, struct place *outer, int depth) {
    struct lk_shape *shape = LK_RECORD(lk_obj_parent(v))->shape;

    vec_str_push(to, '{');

    for (int i = 0; i < shape->field_count; i++) {
        lk_str_t *name = shape->fields[i].name;
        struct place place = {.outer = outer, .field = name};

        if (i > 0)
            vec_str_push(to, ',');

        write_string(self, to, name, &place);
        vec_str_push(to, ':');
        write_value(self, to, lk_obj_get_value_from_slot(v, lk_obj_getslot(v, LK_OBJ(name))), &place, depth);
    }

    vec_str_push(to, '}');
}

static void write_other(struct converter *self, vec_t *to, lk_obj_t *v, struct place *place, int depth) {
    lk_vm_t *vm = self->vm;
    lk_obj_t *hook = !LK_OBJ_OWNSVIEW(v) ? find_hook(self, v) : NULL;

    if (hook != NULL) {
        set_place(self, place);
        lk_obj_t *plain = call(self, v, hook, NULL);

        if (plain == NULL)
            lk_vm_raise_cstr(vm, "to_json of %s can't take arguments", lk_check_describe(v));

        vec_clear(VEC(self->place));
        write_value(self, to, plain, place, depth);

    } else if (LK_OBJ_ISINSTANCE(v)) {
        write_record(self, to, v, place, depth);

    } else {
        raise_unwritable(self, place, lk_check_describe(v), "");
    }
}

static void write_value(struct converter *self, vec_t *to, lk_obj_t *v, struct place *place, int depth) {
    lk_vm_t *vm = self->vm;

    v = lk_task_get_value(v);

    if (depth > MAX_DEPTH)
        lk_vm_raise_cstr(vm, "Cannot write JSON with so many lists and maps inside of each other");

    // Keeps it while a to_json runs
    lk_scope_stack_push(self->local, v);

    if (v == vm->t_nil) {
        add_cstr(to, "null");

    } else if (v == vm->t_true || v == vm->t_false) {
        add_cstr(to, v == vm->t_true ? "true" : "false");

    } else if (LK_OBJ_OWNSVIEW(v)) {
        raise_unwritable(self, place, lk_check_describe(v), "");

    } else if (LK_OBJ_ISTYPE(v, vm->t_str)) {
        write_string(self, to, LK_STRING(v), place);

    } else if (LK_OBJ_ISTYPE(v, vm->t_num)) {
        char cstr[NUM_CSTR_SIZE];

        if (!isfinite(CNUMBER(v)))
            raise_unwritable(self, place, lk_check_describe(v), "");

        num_to_cstr(LK_NUMBER(v)->data, cstr);
        add_cstr(to, cstr);

    } else if (LK_OBJ_ISTYPE(v, vm->t_list)) {
        write_list(self, to, v, place, depth + 1);

    } else if (LK_OBJ_ISTYPE(v, vm->t_map)) {
        write_map(self, to, v, place, depth + 1);

    } else {
        write_other(self, to, v, place, depth + 1);
    }

    lk_scope_stack_pop(self->local);
}

// ext map - funcs
static struct converter new_converter(lk_vm_t *vm, lk_scope_t *local, const char *hook, lk_obj_t *place) {
    struct converter self = {.vm = vm, .local = local, .place = LK_LIST(place)};

    self.hook = lk_str_new_from_cstr(vm, hook);
    lk_scope_stack_push(local, LK_OBJ(self.hook));
    return self;
}

static void read_json_str(lk_obj_t *self, lk_scope_t *local) {
    (void)self;
    RETURN(read_text(LK_STRING(ARG(0)), NULL));
}

// The list gets the place of a value that's wrong
static void read_json_str_obj_list(lk_obj_t *self, lk_scope_t *local) {
    if (!lk_check_is_type(ARG(1)))
        lk_vm_raise_cstr(VM, "JSON.read needs a type, not %s", lk_check_describe(ARG(1)));

    struct converter converter = new_converter(VM, local, "from_json", ARG(2));
    lk_obj_t *v = read_text(LK_STRING(ARG(0)), NULL);

    lk_scope_stack_push(local, v);
    RETURN(convert(&converter, v, ARG(1), NULL));
}

static void write_json_obj_list(lk_obj_t *self, lk_scope_t *local) {
    struct converter converter = new_converter(VM, local, "to_json", ARG(1));
    lk_str_t *result = lk_str_new(VM);

    lk_scope_stack_push(local, LK_OBJ(result));
    write_value(&converter, VEC(result), ARG(0), NULL, 0);
    RETURN(result);
}

// Returns the start, end and value of every string, one after the other
static void strings_json_str(lk_obj_t *self, lk_scope_t *local) {
    lk_list_t *strings = lk_list_new(VM);

    read_text(LK_STRING(ARG(0)), strings);
    RETURN(strings);
}

void lk_json_lib_init(lk_vm_t *vm) {
    lk_obj_t *json = lk_obj_alloc(vm->t_obj), *str = vm->t_str, *obj = vm->t_obj, *list = vm->t_list;

    lk_global_set("JSON", json);
    lk_obj_set_cfunc_lk(json, "read", read_json_str, str, NULL);
    lk_obj_set_cfunc_lk(json, "_read", read_json_str_obj_list, str, obj, list, NULL);
    lk_obj_set_cfunc_lk(json, "_write", write_json_obj_list, obj, list, NULL);
    lk_obj_set_cfunc_lk(json, "_strings", strings_json_str, str, NULL);
}
