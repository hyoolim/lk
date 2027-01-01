// The rows that databases send. Reading them in Madi would take much longer than everything else about a question. The
// words for them are in stdlib/postgres/line.madi and stdlib/my_sql/line.madi
#include "lib.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BYTES(v) ((const uint8_t *)MADI_SEQ_DATA(v)->first)
#define SIZE(v) ((size_t)VEC_COUNT(MADI_SEQ_DATA(v)))

// What's left of a message
struct reader {
    madi_vm_t *vm;
    const uint8_t *at;
    const uint8_t *end;
};

static size_t left(struct reader *self) {
    return (size_t)(self->end - self->at);
}

// Returns where the next bytes are, and goes on after them
static const uint8_t *skip(struct reader *self, uint64_t size) {
    if (size > left(self))
        madi_vm_raise_cstr(self->vm, "The data ends too early");

    const uint8_t *result = self->at;

    self->at += size;
    return result;
}

static uint64_t read_big(struct reader *self, size_t size) {
    const uint8_t *from = skip(self, size);
    uint64_t result = 0;

    for (size_t i = 0; i < size; i++)
        result = result << 8 | from[i];

    return result;
}

static uint64_t read_little(struct reader *self, size_t size) {
    const uint8_t *from = skip(self, size);
    uint64_t result = 0;

    for (size_t i = size; i > 0; i--)
        result = result << 8 | from[i - 1];

    return result;
}

static void push(madi_obj_t *list, madi_obj_t *value) {
    vec_ptr_push(MADI_SEQ_DATA(list), madi_obj_add_ref(list, value));
}

static madi_obj_t *new_text(madi_vm_t *vm, const void *from, size_t size) {
    return MADI_OBJ(madi_str_new_from_data(vm, from, (int)size));
}

// A whole number that's written as text. One that's too big for an Integer stays text
static madi_obj_t *read_whole(madi_vm_t *vm, const uint8_t *at, size_t size) {
    bool is_negative = size > 0 && *at == '-';
    int64_t result = 0;

    // Goes down instead of up, since there's one more number below 0 than above
    for (size_t i = is_negative; i < size; i++) {
        int digit = at[i] - '0';

        if (digit < 0 || digit > 9 || __builtin_mul_overflow(result, 10, &result) ||
            __builtin_sub_overflow(result, digit, &result))
            return new_text(vm, at, size);
    }

    if (size == (size_t)is_negative || (!is_negative && result == INT64_MIN))
        return new_text(vm, at, size);

    return MADI_OBJ(madi_num_new_from_int(vm, is_negative ? result : -result));
}

// Adds the rows that Postgres sent from a position on to a list, and returns where the first message begins that's
// something else, or that isn't all there yet. Each column has a letter: i for whole numbers, b for yes or no, and
// anything else stays text. https://www.postgresql.org/docs/current/protocol-message-formats.html has DataRow
static void postgres_rows_str_num_str_list(madi_obj_t *self, madi_scope_t *local) {
    madi_vm_t *vm = MADI_VM;
    struct reader all = {.vm = vm, .at = BYTES(self), .end = BYTES(self) + SIZE(self)};
    size_t count = SIZE(MADI_ARG(1));
    const uint8_t *kinds = BYTES(MADI_ARG(1));
    madi_obj_t *rows = MADI_ARG(2);

    skip(&all, (uint64_t)MADI_NUM_TO_INDEX(MADI_ARG(0)));

    while (left(&all) >= 5 && *all.at == 'D') {
        struct reader in = all;

        in.at++;

        uint64_t size = read_big(&in, 4);

        // The size counts itself too
        if (size < 4 || size - 4 > left(&in))
            break;

        in.end = in.at + size - 4;
        all.at = in.end;

        madi_obj_t *row = MADI_OBJ(madi_list_new(vm));

        if (read_big(&in, 2) != count)
            madi_vm_raise_cstr(vm, "A row has another number of columns");

        for (size_t i = 0; i < count; i++) {
            uint64_t length = read_big(&in, 4);

            // Nothing at all has the size -1
            if (length == UINT32_MAX) {
                push(row, vm->t_nil);
                continue;
            }

            const uint8_t *from = skip(&in, length);

            if (kinds[i] == 'i')
                push(row, read_whole(vm, from, length));

            else if (kinds[i] == 'b')
                push(row, length == 1 && *from == 't' ? vm->t_true : vm->t_false);

            else
                push(row, new_text(vm, from, length));
        }

        push(rows, row);
    }

    MADI_RETURN(madi_num_new_from_int(vm, all.at - BYTES(self)));
}

// The types of MySQL and MariaDB that are more than text. Others, such as DECIMAL and JSON, are texts, and so is a
// BLOB. https://dev.mysql.com/doc/dev/mysql-server/latest/field__types_8h.html
enum mysql_type {
    MYSQL_TINY = 1,
    MYSQL_SHORT = 2,
    MYSQL_LONG = 3,
    MYSQL_FLOAT = 4,
    MYSQL_DOUBLE = 5,
    MYSQL_NULL = 6,
    MYSQL_TIMESTAMP = 7,
    MYSQL_LONGLONG = 8,
    MYSQL_INT24 = 9,
    MYSQL_DATE = 10,
    MYSQL_TIME = 11,
    MYSQL_DATETIME = 12,
    MYSQL_YEAR = 13,
    MYSQL_BIT = 16,
};

// Sizes have 1, 3, 4 or 9 bytes. Returns false for nothing at all, which only a row as text has
static bool read_mysql_size(struct reader *self, uint64_t *size) {
    uint64_t first = read_little(self, 1);

    if (first == 0xfb)
        return false;

    *size = first < 0xfb ? first : read_little(self, first == 0xfc ? 2 : first == 0xfd ? 3 : 8);
    return true;
}

static madi_obj_t *new_double(madi_vm_t *vm, double d) {
    return MADI_OBJ(madi_num_new_from_double(vm, d));
}

// 2026-01-02 03:04:05.250000 as 2026-01-02T03:04:05.25Z, since the connection has UTC. Times of a day have no Z
static madi_obj_t *read_mysql_time(madi_vm_t *vm, const char *from, size_t size, bool has_date) {
    char text[40];

    if (size > sizeof(text) - 2)
        return new_text(vm, from, size);

    memcpy(text, from, size);

    if (memchr(text, '.', size) != NULL) {
        while (text[size - 1] == '0')
            size--;

        if (text[size - 1] == '.')
            size--;
    }

    if (has_date) {
        char *space = memchr(text, ' ', size);

        if (space != NULL)
            *space = 'T';

        text[size++] = 'Z';
    }

    return new_text(vm, text, size);
}

static madi_obj_t *read_mysql_text(struct reader *self, enum mysql_type type, size_t size) {
    madi_vm_t *vm = self->vm;
    const uint8_t *from = skip(self, size);

    switch (type) {
    case MYSQL_TINY:
    case MYSQL_SHORT:
    case MYSQL_LONG:
    case MYSQL_LONGLONG:
    case MYSQL_INT24:
    case MYSQL_YEAR:
        return read_whole(vm, from, size);

    case MYSQL_FLOAT:
    case MYSQL_DOUBLE: {
        char text[400] = "";

        memcpy(text, from, size < sizeof(text) ? size : sizeof(text) - 1);
        return new_double(vm, strtod(text, NULL));
    }

    case MYSQL_TIMESTAMP:
    case MYSQL_DATETIME:
    case MYSQL_TIME:
        return read_mysql_time(vm, (const char *)from, size, type != MYSQL_TIME);

    case MYSQL_BIT: {
        struct reader bits = {.vm = vm, .at = from, .end = from + size};

        return MADI_OBJ(madi_num_new_from_int(vm, (int64_t)read_big(&bits, size)));
    }

    default:
        return new_text(vm, from, size);
    }
}

// Years, days and the rest as numbers, where what's 0 at the end is left out
static madi_obj_t *read_mysql_moment(struct reader *self, enum mysql_type type) {
    struct reader in = {.vm = self->vm};
    size_t size = (size_t)read_little(self, 1);
    uint8_t all[12] = {0};
    char text[64];
    int length;

    if (size > sizeof(all))
        madi_vm_raise_cstr(self->vm, "MySQL sent a time that Madi cannot read");

    memcpy(all, skip(self, size), size);
    in.at = all;
    in.end = all + sizeof(all);

    if (type == MYSQL_TIME) {
        bool is_negative = read_little(&in, 1) == 1;
        unsigned hours = (unsigned)read_little(&in, 4) * 24, rest = (unsigned)read_little(&in, 3);

        length = snprintf(text,
                          sizeof(text),
                          "%s%02u:%02u:%02u.%06u",
                          is_negative ? "-" : "",
                          hours + (rest & 0xff),
                          rest >> 8 & 0xff,
                          rest >> 16,
                          (unsigned)read_little(&in, 4));

    } else {
        unsigned year = (unsigned)read_little(&in, 2), day = (unsigned)read_little(&in, 2);
        unsigned time = (unsigned)read_little(&in, 3);

        length = snprintf(text,
                          sizeof(text),
                          "%04u-%02u-%02u %02u:%02u:%02u.%06u",
                          year,
                          day & 0xff,
                          day >> 8,
                          time & 0xff,
                          time >> 8 & 0xff,
                          time >> 16,
                          (unsigned)read_little(&in, 4));

        if (type == MYSQL_DATE)
            return new_text(self->vm, text, 10);
    }

    return read_mysql_time(self->vm, text, (size_t)length, type != MYSQL_TIME);
}

static madi_obj_t *read_mysql_whole(struct reader *self, size_t size, bool is_unsigned) {
    uint64_t bits = read_little(self, size);

    if (is_unsigned && bits > INT64_MAX) {
        char text[24];

        return new_text(self->vm, text, (size_t)snprintf(text, sizeof(text), "%llu", (unsigned long long)bits));
    }

    if (!is_unsigned && size < 8 && bits >> (8 * size - 1) != 0)
        bits |= UINT64_MAX << 8 * size;

    int64_t result;

    memcpy(&result, &bits, sizeof(result));
    return MADI_OBJ(madi_num_new_from_int(self->vm, result));
}

static madi_obj_t *read_mysql_value(struct reader *self, enum mysql_type type, bool is_unsigned) {
    switch (type) {
    case MYSQL_NULL:
        return self->vm->t_nil;

    case MYSQL_TINY:
        return read_mysql_whole(self, 1, is_unsigned);

    case MYSQL_SHORT:
    case MYSQL_YEAR:
        return read_mysql_whole(self, 2, is_unsigned);

    case MYSQL_LONG:
    case MYSQL_INT24:
        return read_mysql_whole(self, 4, is_unsigned);

    case MYSQL_LONGLONG:
        return read_mysql_whole(self, 8, is_unsigned);

    case MYSQL_FLOAT: {
        uint32_t bits = (uint32_t)read_little(self, 4);
        float f;
        char text[32];

        // 1.1 has fewer digits than what's closest to it in 4 bytes, and MySQL writes those as text
        memcpy(&f, &bits, sizeof(f));

        for (int digits = 6; digits <= 9; digits++) {
            snprintf(text, sizeof(text), "%.*g", digits, (double)f);

            if (strtof(text, NULL) == f)
                break;
        }

        return new_double(self->vm, strtod(text, NULL));
    }

    case MYSQL_DOUBLE: {
        uint64_t bits = read_little(self, 8);
        double d;

        memcpy(&d, &bits, sizeof(d));
        return new_double(self->vm, d);
    }

    case MYSQL_TIMESTAMP:
    case MYSQL_DATETIME:
    case MYSQL_DATE:
    case MYSQL_TIME:
        return read_mysql_moment(self, type);

    default: {
        uint64_t size;

        return read_mysql_size(self, &size) ? read_mysql_text(self, type, (size_t)size) : self->vm->t_nil;
    }
    }
}

// Each column has two bytes in kinds: its type, and 1 if it can't be below 0. A question with values gets its rows
// as numbers, and others as text. https://dev.mysql.com/doc/dev/mysql-server/latest/page_protocol_binary_resultset.html
static madi_obj_t *read_mysql_row(struct reader *in, madi_obj_t *kinds, bool is_text) {
    madi_obj_t *row = MADI_OBJ(madi_list_new(in->vm));
    size_t count = SIZE(kinds) / 2;
    const uint8_t *nothing = NULL;

    // A byte that's always 0, and a bit for each column that's Nil. The first two bits aren't used
    if (!is_text) {
        skip(in, 1);
        nothing = skip(in, (count + 9) / 8);
    }

    for (size_t i = 0; i < count; i++) {
        enum mysql_type type = BYTES(kinds)[2 * i];
        uint64_t size;

        if (is_text)
            push(row, read_mysql_size(in, &size) ? read_mysql_text(in, type, (size_t)size) : in->vm->t_nil);

        else if (nothing[(i + 2) / 8] >> (i + 2) % 8 & 1)
            push(row, in->vm->t_nil);

        else
            push(row, read_mysql_value(in, type, BYTES(kinds)[2 * i + 1] == 1));
    }

    return row;
}

// The same as for Postgres. A row that's so big that it's in several packets counts as something else
static void mysql_rows_str_num_str_bool_list(madi_obj_t *self, madi_scope_t *local) {
    madi_vm_t *vm = MADI_VM;
    struct reader all = {.vm = vm, .at = BYTES(self), .end = BYTES(self) + SIZE(self)};

    skip(&all, (uint64_t)MADI_NUM_TO_INDEX(MADI_ARG(0)));

    while (left(&all) > 4) {
        struct reader in = all;
        uint64_t size = read_little(&in, 3);

        // The number of the packet
        skip(&in, 1);

        if (size == 0xffffff || size > left(&in) || *in.at >= 0xfe)
            break;

        in.end = in.at + size;
        all.at = in.end;
        push(MADI_ARG(3), read_mysql_row(&in, MADI_ARG(1), MADI_ARG(2) == vm->t_true));
    }

    MADI_RETURN(madi_num_new_from_int(vm, all.at - BYTES(self)));
}

// Only one, without what's in front of it in a packet
static void mysql_row_str_str_bool(madi_obj_t *self, madi_scope_t *local) {
    struct reader in = {.vm = MADI_VM, .at = BYTES(self), .end = BYTES(self) + SIZE(self)};

    MADI_RETURN(read_mysql_row(&in, MADI_ARG(0), MADI_ARG(1) == MADI_VM->t_true));
}

void madi_rows_lib_init(madi_vm_t *vm) {
    madi_obj_t *str = vm->t_str;

    madi_obj_set_cfunc_madi(str, "_postgres_rows", postgres_rows_str_num_str_list, vm->t_int, str, vm->t_list, NULL);
    madi_obj_set_cfunc_madi(
        str, "_mysql_rows", mysql_rows_str_num_str_bool_list, vm->t_int, str, vm->t_bool, vm->t_list, NULL);
    madi_obj_set_cfunc_madi(str, "_mysql_row", mysql_row_str_str_bool, str, vm->t_bool, NULL);
}
