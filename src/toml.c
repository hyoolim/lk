// Takes TOML 1.1 apart, see https://toml.io. Writing it and making dates is in stdlib/_toml.madi
#include "lib.h"
#include "record.h"
#include <math.h>
#include <string.h>

// Lists and tables inside of each other. Many functions of Madi call themselves for what's inside of a value
enum { MAX_DEPTH = 200 };

// Tables that were started in one way can't always be continued in another
enum table_kind {
    IMPLIED, // Only named in front of others, as a in [a.b]
    HEADER,  // Has a [line] of its own
    DOTTED,  // Made by a name such as a.b = 1
    ARRAY    // A list made by [[lines]]
};

// Nothing is freed while this runs, since memory is only cleaned up between the steps of a program
struct reader {
    madi_vm_t *vm;
    const unsigned char *first;
    const unsigned char *at;
    const unsigned char *end;
    madi_list_t *dates; // Gets the map or list, the key or position, and the text of each one
    int64_t section;    // Counts up with every [line] and every { }
    int depth;
};

// What's known about a table is a list with these
enum { TABLE_VALUE, TABLE_INSIDE, TABLE_KIND, TABLE_SECTION };

static void add_cstr(vec_t *text, const char *s) {
    for (; *s != '\0'; s++)
        vec_str_push(text, (unsigned char)*s);
}

static void add_int(vec_t *text, int64_t i) {
    char cstr[NUM_CSTR_SIZE];

    num_to_cstr(num_from_int(i), cstr);
    add_cstr(text, cstr);
}

static void add_item(madi_list_t *list, madi_obj_t *item) {
    vec_ptr_push(MADI_SEQ_DATA(list), madi_obj_add_ref(MADI_OBJ(list), item));
}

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

    add_cstr(MADI_SEQ_DATA(message), "Cannot read TOML at line ");
    add_int(MADI_SEQ_DATA(message), line);
    add_cstr(MADI_SEQ_DATA(message), ", column ");
    add_int(MADI_SEQ_DATA(message), column);
    add_cstr(MADI_SEQ_DATA(message), ": ");
    add_cstr(MADI_SEQ_DATA(message), why);
    madi_vm_raise_cstr(self->vm, "%s", message);
}

// Returns the next byte, or -1 at the end
static int peek(struct reader *self) {
    return self->at < self->end ? *self->at : -1;
}

static int peek_at(struct reader *self, int offset) {
    return self->end - self->at > offset ? self->at[offset] : -1;
}

static bool skip_word(struct reader *self, const char *word) {
    size_t length = strlen(word);

    if ((size_t)(self->end - self->at) < length || memcmp(self->at, word, length) != 0)
        return false;

    self->at += length;
    return true;
}

static bool is_digit(int c) {
    return c >= '0' && c <= '9';
}

static bool is_name_part(int c) {
    return is_digit(c) || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c == '-';
}

static int get_digit(int c) {
    return is_digit(c) ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : 99;
}

// Spaces, lines and comments
static int skip_spaces(struct reader *self) {
    while (peek(self) == ' ' || peek(self) == '\t')
        self->at++;

    return peek(self);
}

static bool skip_line_end(struct reader *self) {
    return skip_word(self, "\n") || skip_word(self, "\r\n");
}

// Goes over one character of a comment or string
static void skip_char(struct reader *self) {
    int c = peek(self), length = text_char_size(self->at, self->end);

    if ((c < ' ' && c != '\t') || c == 0x7f)
        raise_unreadable(self, self->at, "this character can't be here. In double quotes, it can be written as \\xHH");

    if (length == 0)
        raise_unreadable(self, self->at, "this isn't UTF-8");

    self->at += length;
}

static void skip_comment(struct reader *self) {
    if (skip_spaces(self) != '#')
        return;

    while (peek(self) >= 0 && peek(self) != '\n' && !(peek(self) == '\r' && peek_at(self, 1) == '\n'))
        skip_char(self);
}

static int skip_lines(struct reader *self) {
    do
        skip_comment(self);
    while (skip_line_end(self));

    return peek(self);
}

static void end_line(struct reader *self) {
    skip_comment(self);

    if (peek(self) >= 0 && !skip_line_end(self))
        raise_unreadable(self, self->at, "expected the end of the line");
}

// Strings
// Starts after the backslash
static void read_escape(struct reader *self, vec_t *to) {
    static const char names[] = "\"\\bfnrte", values[] = "\"\\\b\f\n\r\t\x1b";
    const unsigned char *start = self->at - 1;
    int c = peek(self);
    const char *name = c > 0 ? strchr(names, c) : NULL;

    if (name != NULL) {
        self->at++;
        vec_str_push(to, (unsigned char)values[name - names]);
        return;
    }

    int length = c == 'x' ? 2 : c == 'u' ? 4 : c == 'U' ? 8 : 0;
    uint32_t code = 0;

    if (length == 0)
        raise_unreadable(
            self, start, "there's no such character after a \\. Text in single quotes, such as 'C:\\folder', keeps it");

    self->at++;

    for (int i = 0; i < length; i++, self->at++) {
        int digit = get_digit(peek(self));

        if (digit > 15)
            raise_unreadable(self, start, "\\x needs two digits from 0 to f, \\u four and \\U eight");

        code = code * 16 + (uint32_t)digit;
    }

    if (code > 0x10ffff || (code >= 0xd800 && code < 0xe000))
        raise_unreadable(self, start, "there's no character with this number");

    text_push(to, code);
}

// A \ at the end of a line leaves out everything up to the next text
static bool skip_break(struct reader *self) {
    const unsigned char *start = self->at;

    skip_spaces(self);

    if (!skip_line_end(self)) {
        self->at = start;
        return false;
    }

    do
        skip_spaces(self);
    while (skip_line_end(self));

    return true;
}

static void add_text(struct reader *self, vec_t *to, const unsigned char *from) {
    if (self->at > from)
        vec_concat(to, MADI_SEQ_DATA(madi_str_new_from_data(self->vm, from, (int)(self->at - from))));
}

static madi_str_t *read_string(struct reader *self, bool can_be_long) {
    const unsigned char *start = self->at;
    int quote = *self->at++;
    madi_str_t *result = madi_str_new(self->vm);
    bool is_long = peek(self) == quote && peek_at(self, 1) == quote;

    if (is_long) {
        if (!can_be_long)
            raise_unreadable(self, start, "a name can't be in three quotes");

        self->at += 2;
        skip_line_end(self);
    }

    for (const unsigned char *from = self->at;;) {
        int c = peek(self);

        if (c < 0 || (!is_long && (c == '\n' || c == '\r')))
            raise_unreadable(self, start, is_long ? "these quotes have no end" : "this quote has no end");

        if (c == quote) {
            int count = 1;

            // Up to two can be in front of the three at the end
            while (is_long && count < 5 && peek_at(self, count) == quote)
                count++;

            if (!is_long || count >= 3) {
                self->at += is_long ? count - 3 : 0;
                add_text(self, MADI_SEQ_DATA(result), from);
                self->at += is_long ? 3 : 1;
                return result;
            }

            self->at += count;

        } else if (c == '\\' && quote == '"') {
            add_text(self, MADI_SEQ_DATA(result), from);
            self->at++;

            if (!is_long || !skip_break(self))
                read_escape(self, MADI_SEQ_DATA(result));

            from = self->at;

        } else if (!is_long || !skip_line_end(self)) {
            skip_char(self);
        }
    }
}

// Numbers
// Goes over digits with single _ between them, and adds the digits to the text
static int skip_digits(struct reader *self, int base, vec_t *to) {
    int count = 0;

    for (;; self->at++) {
        int c = peek(self);

        if (c == '_' && count > 0 && get_digit(peek_at(self, 1)) < base)
            continue;

        if (get_digit(c) >= base)
            return count;

        vec_str_push(to, (unsigned char)c);
        count++;
    }
}

static madi_obj_t *
make_int(struct reader *self, const unsigned char *start, vec_t *digits, int base, bool is_negative) {
    int64_t result = 0;

    // Goes down instead of up, since there's one more number below 0 than above
    for (int i = 0; i < VEC_COUNT(digits); i++)
        if (__builtin_mul_overflow(result, base, &result) ||
            __builtin_sub_overflow(result, get_digit((int)vec_str_get(digits, i)), &result))
            raise_unreadable(self, start, "this number is too big for an Integer");

    if (!is_negative && result == INT64_MIN)
        raise_unreadable(self, start, "this number is too big for an Integer");

    return MADI_OBJ(madi_num_new_from_int(self->vm, is_negative ? result : -result));
}

static madi_obj_t *read_number(struct reader *self) {
    const unsigned char *start = self->at;
    madi_str_t *text = madi_str_new(self->vm);
    vec_t *digits = MADI_SEQ_DATA(text);
    bool is_negative = peek(self) == '-', has_sign = is_negative || peek(self) == '+', is_int = true;

    self->at += has_sign;

    if (skip_word(self, "inf"))
        return MADI_OBJ(madi_num_new_from_double(self->vm, is_negative ? -INFINITY : INFINITY));

    if (skip_word(self, "nan"))
        raise_unreadable(self, start, "Madi has no nan, which isn't a number");

    int base = peek(self) != '0'         ? 10
               : peek_at(self, 1) == 'x' ? 16
               : peek_at(self, 1) == 'o' ? 8
               : peek_at(self, 1) == 'b' ? 2
                                         : 10;

    if (base != 10) {
        if (has_sign)
            raise_unreadable(self, start, "a number with 0x, 0o or 0b can't have a sign");

        self->at += 2;

        if (skip_digits(self, base, digits) == 0)
            raise_unreadable(self, self->at, "expected a digit");

        return make_int(self, start, digits, base, false);
    }

    int count = skip_digits(self, 10, digits);

    if (count == 0)
        raise_unreadable(self, start, "expected a value. Text needs quotes around it");

    if (count > 1 && vec_str_get(digits, 0) == '0')
        raise_unreadable(self, start, "a number can't start with 0");

    if (peek(self) == '.') {
        is_int = false;
        self->at++;
        vec_str_push(digits, '.');

        if (skip_digits(self, 10, digits) == 0)
            raise_unreadable(self, self->at, "expected a digit");
    }

    if (peek(self) == 'e' || peek(self) == 'E') {
        is_int = false;
        self->at++;
        vec_str_push(digits, 'e');

        if (peek(self) == '+' || peek(self) == '-')
            vec_str_push(digits, *self->at++);

        if (skip_digits(self, 10, digits) == 0)
            raise_unreadable(self, self->at, "expected a digit");
    }

    if (is_int)
        return make_int(self, start, digits, 10, is_negative);

    // Always gives the nearest double
    double d = strtod(vec_str_to_cstr(digits), NULL);

    if (isinf(d))
        raise_unreadable(self, start, "this number is too big");

    return MADI_OBJ(madi_num_new_from_double(self->vm, is_negative ? -d : d));
}

// Dates and times
// Returns a number with so many digits, or -1
static int read_part(struct reader *self, int length) {
    int result = 0;

    for (int i = 0; i < length; i++) {
        if (!is_digit(peek_at(self, i)))
            return -1;

        result = result * 10 + peek_at(self, i) - '0';
    }

    self->at += length;
    return result;
}

static void check_part(struct reader *self, const unsigned char *start, bool is_right) {
    if (!is_right)
        raise_unreadable(self, start, "there's no such date or time. They look like 2026-12-31T09:30:00+09:00");
}

static bool is_date(struct reader *self) {
    return is_digit(peek(self)) && is_digit(peek_at(self, 1)) &&
           (peek_at(self, 2) == ':' ||
            (is_digit(peek_at(self, 2)) && is_digit(peek_at(self, 3)) && peek_at(self, 4) == '-'));
}

static void read_day(struct reader *self, const unsigned char *start) {
    static const int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    int year = read_part(self, 4);

    self->at++;
    int month = read_part(self, 2);

    check_part(self, start, month >= 1 && month <= 12 && skip_word(self, "-"));
    int day = read_part(self, 2);
    bool is_leap_year = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;

    check_part(self, start, day >= 1 && day <= days[month - 1] + (month == 2 && is_leap_year));
}

static void read_clock(struct reader *self, const unsigned char *start) {
    int hour = read_part(self, 2);

    check_part(self, start, hour >= 0 && hour < 24 && skip_word(self, ":"));
    int minute = read_part(self, 2);

    check_part(self, start, minute >= 0 && minute < 60);

    if (!skip_word(self, ":"))
        return;

    int second = read_part(self, 2);

    check_part(self, start, second >= 0 && second < 60);

    if (skip_word(self, ".")) {
        check_part(self, start, is_digit(peek(self)));

        while (is_digit(peek(self)))
            self->at++;
    }
}

// Returns its text, with a T in the middle and a Z in upper case
static madi_str_t *read_date(struct reader *self) {
    const unsigned char *start = self->at;
    bool has_day = peek_at(self, 2) != ':', has_clock = !has_day;
    ptrdiff_t clock_at = -1;

    if (has_day) {
        read_day(self, start);
        int c = peek(self);

        has_clock = c == 'T' || c == 't' || (c == ' ' && is_digit(peek_at(self, 1)));
        clock_at = self->at - start;
        self->at += has_clock;
    }

    if (has_clock)
        read_clock(self, start);

    if (has_clock && has_day && !skip_word(self, "Z") && !skip_word(self, "z") &&
        (peek(self) == '+' || peek(self) == '-')) {
        self->at++;
        int hours = read_part(self, 2);

        check_part(self, start, hours >= 0 && hours < 24 && skip_word(self, ":"));
        int minutes = read_part(self, 2);

        check_part(self, start, minutes >= 0 && minutes < 60);
    }

    madi_str_t *result = madi_str_new_from_data(self->vm, start, (int)(self->at - start));

    if (has_day && has_clock)
        vec_str_set(MADI_SEQ_DATA(result), (int)clock_at, 'T');

    if (self->at[-1] == 'z')
        vec_str_set(MADI_SEQ_DATA(result), VEC_COUNT(MADI_SEQ_DATA(result)) - 1, 'Z');

    return result;
}

// Tables
static madi_list_t *new_table(struct reader *self, madi_obj_t *value, enum table_kind kind) {
    madi_list_t *result = madi_list_new(self->vm);

    add_item(result, value);
    add_item(result, MADI_OBJ(madi_map_new(self->vm)));
    add_item(result, MADI_OBJ(madi_num_new_from_int(self->vm, kind)));
    add_item(result, MADI_OBJ(madi_num_new_from_int(self->vm, self->section)));
    return result;
}

static madi_obj_t *get_part(madi_list_t *table, int part) {
    return VEC_AT_PTR(MADI_SEQ_DATA(table), part);
}

static bool has_kind(madi_list_t *table, enum table_kind kind) {
    return MADI_NUM_TO_INDEX(get_part(table, TABLE_KIND)) == (int)kind;
}

static madi_list_t *get_inside(madi_list_t *table, madi_obj_t *name) {
    return (madi_list_t *)madi_map_get(MADI_MAP(get_part(table, TABLE_INSIDE)), name);
}

// The name of the last item of an array is 0
static madi_list_t *add_table(struct reader *self, madi_list_t *to, madi_obj_t *name, enum table_kind kind) {
    madi_obj_t *value = get_part(to, TABLE_VALUE);
    madi_obj_t *made = kind == ARRAY ? MADI_OBJ(madi_list_new(self->vm)) : MADI_OBJ(madi_map_new(self->vm));
    madi_list_t *result = new_table(self, made, kind);

    if (MADI_OBJ_IS_TYPE(value, self->vm->t_list))
        add_item(MADI_LIST(value), made);

    else
        madi_map_set(MADI_MAP(value), name, made);

    madi_map_set(MADI_MAP(get_part(to, TABLE_INSIDE)), name, MADI_OBJ(result));
    return result;
}

static madi_list_t *get_last(struct reader *self, madi_list_t *array) {
    return get_inside(array, MADI_OBJ(madi_num_new_from_int(self->vm, 0)));
}

static bool is_used(madi_list_t *table, madi_obj_t *name) {
    return madi_map_get(MADI_MAP(get_part(table, TABLE_VALUE)), name) != NULL;
}

static madi_obj_t *read_name(struct reader *self) {
    int c = skip_spaces(self);

    if (c == '"' || c == '\'')
        return MADI_OBJ(read_string(self, false));

    const unsigned char *start = self->at;

    while (is_name_part(peek(self)))
        self->at++;

    if (self->at == start)
        raise_unreadable(self,
                         start,
                         c >= 0x80 ? "a name with other characters than a to z, 0 to 9, _ and - needs quotes"
                                   : "expected a name");

    return MADI_OBJ(madi_str_new_from_data(self->vm, start, (int)(self->at - start)));
}

static bool has_more_names(struct reader *self) {
    if (skip_spaces(self) != '.')
        return false;

    self->at++;
    return true;
}

static void check_depth(struct reader *self, int depth) {
    if (depth > MAX_DEPTH)
        raise_unreadable(self, self->at, "there are too many lists and tables inside of each other");
}

static void read_value(struct reader *self, madi_obj_t *to, madi_obj_t *name);

// Reads a line such as a.b = 1 into the table
static void read_pair(struct reader *self, madi_list_t *table) {
    int depth = self->depth;

    for (;;) {
        const unsigned char *start = self->at;
        madi_obj_t *name = read_name(self);

        if (!has_more_names(self)) {
            if (is_used(table, name))
                raise_unreadable(self, start, "this name already has a value");

            if (peek(self) != '=')
                raise_unreadable(self, self->at, "expected = after the name");

            self->at++;
            read_value(self, get_part(table, TABLE_VALUE), name);
            self->depth = depth;
            return;
        }

        madi_list_t *inside = get_inside(table, name);

        if (inside == NULL) {
            if (is_used(table, name))
                raise_unreadable(self, start, "this name already has a value, which can't get more inside");

            inside = add_table(self, table, name, DOTTED);

        } else if (!has_kind(inside, DOTTED) || MADI_NUM_TO_INDEX(get_part(inside, TABLE_SECTION)) != self->section) {
            raise_unreadable(self, start, "this table was already made somewhere else");
        }

        table = inside;
        check_depth(self, ++self->depth);
    }
}

// Reads a line such as [a.b] or [[a.b]], and returns the table that the next lines are for
static madi_list_t *read_header(struct reader *self, madi_list_t *table) {
    self->at++;
    bool is_array = skip_word(self, "[");

    self->section++;
    self->depth = 0;

    for (;;) {
        skip_spaces(self);
        const unsigned char *start = self->at;
        madi_obj_t *name = read_name(self);
        bool is_last = !has_more_names(self);
        madi_list_t *inside = get_inside(table, name);

        check_depth(self, ++self->depth);

        if (inside == NULL && is_used(table, name))
            raise_unreadable(self, start, "this name already has a value, which can't get more inside");

        if (!is_last) {
            if (inside == NULL)
                inside = add_table(self, table, name, IMPLIED);

            table = has_kind(inside, ARRAY) ? get_last(self, inside) : inside;
            continue;
        }

        if (!skip_word(self, is_array ? "]]" : "]"))
            raise_unreadable(self, self->at, is_array ? "expected ]]" : "expected ]");

        end_line(self);

        if (is_array) {
            if (inside == NULL)
                inside = add_table(self, table, name, ARRAY);

            else if (!has_kind(inside, ARRAY))
                raise_unreadable(self, start, "this table was already made, and isn't a list");

            return add_table(self, inside, MADI_OBJ(madi_num_new_from_int(self->vm, 0)), HEADER);
        }

        if (inside == NULL)
            return add_table(self, table, name, HEADER);

        if (!has_kind(inside, IMPLIED))
            raise_unreadable(self,
                             start,
                             has_kind(inside, ARRAY) ? "this is a list, so it needs [[ and ]]"
                                                     : "this table was already made somewhere else");

        vec_ptr_set(MADI_SEQ_DATA(inside), TABLE_KIND, madi_num_new_from_int(self->vm, HEADER));
        return inside;
    }
}

// Values
static void read_list(struct reader *self, madi_list_t *result) {
    const unsigned char *start = self->at++;

    for (;;) {
        int c = skip_lines(self);

        if (c == ']')
            break;

        if (c < 0)
            raise_unreadable(self, start, "this [ has no end");

        read_value(self, MADI_OBJ(result), NULL);
        c = skip_lines(self);

        if (c != ',' && c != ']')
            raise_unreadable(self, c < 0 ? start : self->at, c < 0 ? "this [ has no end" : "expected , or ]");

        self->at += c == ',';
    }

    self->at++;
}

static void read_map(struct reader *self, madi_map_t *result) {
    const unsigned char *start = self->at++;
    int64_t section = self->section;

    self->section = -(start - self->first) - 1;
    madi_list_t *table = new_table(self, MADI_OBJ(result), HEADER);

    for (;;) {
        int c = skip_lines(self);

        if (c == '}')
            break;

        if (c < 0)
            raise_unreadable(self, start, "this { has no end");

        read_pair(self, table);
        c = skip_lines(self);

        if (c != ',' && c != '}')
            raise_unreadable(self, c < 0 ? start : self->at, c < 0 ? "this { has no end" : "expected , or }");

        self->at += c == ',';
    }

    self->at++;
    self->section = section;
}

static void set_value(madi_obj_t *to, madi_obj_t *name, madi_obj_t *value) {
    if (name == NULL)
        add_item(MADI_LIST(to), value);

    else
        madi_map_set(MADI_MAP(to), name, value);
}

// Puts it into the map, or at the end of the list if there's no name
static void read_value(struct reader *self, madi_obj_t *to, madi_obj_t *name) {
    int c = skip_spaces(self);

    if (c == '[' || c == '{') {
        madi_obj_t *result = c == '[' ? MADI_OBJ(madi_list_new(self->vm)) : MADI_OBJ(madi_map_new(self->vm));

        check_depth(self, ++self->depth);
        set_value(to, name, result);

        if (c == '[')
            read_list(self, MADI_LIST(result));

        else
            read_map(self, MADI_MAP(result));

        self->depth--;
        return;
    }

    if (is_date(self)) {
        madi_str_t *text = read_date(self);

        if (is_name_part(peek(self)))
            raise_unreadable(self, self->at, "expected nothing after the date or time");

        set_value(to, name, MADI_OBJ(text));
        add_item(self->dates, to);
        add_item(self->dates,
                 name != NULL ? name : MADI_OBJ(madi_num_new_from_int(self->vm, VEC_COUNT(MADI_SEQ_DATA(to)) - 1)));
        add_item(self->dates, MADI_OBJ(text));
        return;
    }

    madi_obj_t *result = c == '"' || c == '\''      ? MADI_OBJ(read_string(self, true))
                         : skip_word(self, "true")  ? self->vm->t_true
                         : skip_word(self, "false") ? self->vm->t_false
                                                    : read_number(self);

    if (is_name_part(peek(self)) || peek(self) == '.')
        raise_unreadable(self, self->at, "expected nothing after the value. Text needs quotes around it");

    set_value(to, name, result);
}

// Returns a map, in which dates are text. The list gets where they are
static void read_toml_str_list(madi_obj_t *self, madi_scope_t *local) {
    (void)self;
    madi_str_t *text = MADI_STR(MADI_ARG(0));

    if (MADI_SEQ_DATA(text)->buf->item_size != 1)
        madi_vm_raise_cstr(MADI_VM, "Cannot read TOML that isn't UTF-8");

    struct reader reader = {.vm = MADI_VM, .dates = MADI_LIST(MADI_ARG(1))};

    reader.first = reader.at = (const unsigned char *)MADI_SEQ_DATA(text)->first;
    reader.end = reader.at + VEC_COUNT(MADI_SEQ_DATA(text));

    // Some programs put this mark in front of UTF-8
    skip_word(&reader, "\xef\xbb\xbf");
    madi_obj_t *result = MADI_OBJ(madi_map_new(MADI_VM));
    madi_list_t *all = new_table(&reader, result, HEADER), *table = all;

    while (skip_lines(&reader) >= 0) {
        if (peek(&reader) == '[') {
            table = read_header(&reader, all);
            continue;
        }

        read_pair(&reader, table);
        end_line(&reader);
    }

    MADI_RETURN(result);
}

void madi_toml_lib_init(madi_vm_t *vm) {
    madi_obj_t *toml = madi_obj_alloc(vm->t_obj);

    madi_global_set("TOML", toml);
    madi_obj_set_cfunc_madi(toml, "_read", read_toml_str_list, vm->t_str, vm->t_list, NULL);
}
