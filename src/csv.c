// Takes CSV apart and puts it together as in RFC 4180. What the cells mean is in stdlib/init.madi
#include "lib.h"
#include <string.h>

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

static int get_separator(madi_obj_t *v) {
    vec_t *text = MADI_SEQ_DATA(v);
    int c = text->buf->item_size == 1 && VEC_COUNT(text) == 1 ? *(const unsigned char *)text->first : 0x80;

    if (c >= 0x80 || c == '"' || c == '\n' || c == '\r')
        madi_vm_raise_cstr(MADI_VM_OF(v), "The separator of a CSV has to be one character, such as ;");

    return c;
}

// Some programs put this mark in front of UTF-8
static bool has_mark(const unsigned char *at, const unsigned char *end) {
    return end - at >= 3 && memcmp(at, "\xef\xbb\xbf", 3) == 0;
}

// Reading
// Nothing is freed while this runs, since memory is only cleaned up between the steps of a program
struct reader {
    madi_vm_t *vm;
    const unsigned char *at;
    const unsigned char *end;
    const unsigned char *line_start;
    int line;
    int separator;
};

// Says where it is but not what's there, which can be private
static noreturn void raise_unreadable(struct reader *self, const unsigned char *at, const char *why) {
    madi_str_t *message = madi_str_new(self->vm);
    int column = 1;

    for (const unsigned char *c = self->line_start; c < at; c++)
        // The other bytes of a character don't count
        column += (*c & 0xc0) != 0x80;

    add_cstr(MADI_SEQ_DATA(message), "Cannot read CSV at line ");
    add_int(MADI_SEQ_DATA(message), self->line);
    add_cstr(MADI_SEQ_DATA(message), ", column ");
    add_int(MADI_SEQ_DATA(message), column);
    add_cstr(MADI_SEQ_DATA(message), ": ");
    add_cstr(MADI_SEQ_DATA(message), why);
    madi_vm_raise_cstr(self->vm, "%s", message);
}

static bool is_line_end(struct reader *self) {
    return self->at < self->end && (*self->at == '\n' || *self->at == '\r');
}

// A line ends with \n, \r\n, or only \r in files from old programs
static void skip_line_end(struct reader *self) {
    if (*self->at == '\r' && self->end - self->at > 1 && self->at[1] == '\n')
        self->at++;

    self->line_start = ++self->at;
    self->line++;
}

static void skip_char(struct reader *self) {
    int size = text_char_size(self->at, self->end);

    if (size == 0)
        raise_unreadable(self, self->at, "this isn't UTF-8. Spreadsheets can save a CSV as UTF-8 too");

    self->at += size;
}

static madi_str_t *read_plain(struct reader *self) {
    const unsigned char *from = self->at;

    while (self->at < self->end && *self->at != self->separator && !is_line_end(self))
        skip_char(self);

    return madi_str_new_from_data(self->vm, from, (int)(self->at - from));
}

static madi_str_t *read_quoted(struct reader *self) {
    struct reader start = *self;
    const unsigned char *from = ++self->at;
    madi_str_t *result = NULL;

    for (;;) {
        if (self->at == self->end)
            raise_unreadable(&start, start.at, "this quote has no end");

        if (is_line_end(self)) {
            skip_line_end(self);
            continue;
        }

        if (*self->at != '"') {
            skip_char(self);
            continue;
        }

        // Two quotes stand for one, so the part up to here has the first of them
        bool is_double = self->end - self->at > 1 && self->at[1] == '"';
        madi_str_t *part = madi_str_new_from_data(self->vm, from, (int)(self->at - from) + is_double);

        if (result == NULL)
            result = part;

        else
            vec_concat(MADI_SEQ_DATA(result), MADI_SEQ_DATA(part));

        self->at += 1 + is_double;
        from = self->at;

        if (!is_double)
            break;
    }

    if (self->at < self->end && *self->at != self->separator && !is_line_end(self))
        raise_unreadable(
            self, self->at, "the cell goes on after its closing quote. A quote inside of one is written twice");

    return result;
}

// Returns a list of the rows, and one of the lines that they start at. Empty lines are no rows
static void split_csv_str_str(madi_obj_t *self, madi_scope_t *local) {
    vec_t *text = MADI_SEQ_DATA(MADI_ARG(0));

    if (text->buf->item_size != 1)
        madi_vm_raise_cstr(MADI_VM, "Cannot read CSV that isn't UTF-8");

    struct reader reader = {.vm = MADI_VM, .line = 1, .separator = get_separator(MADI_ARG(1))};

    reader.at = reader.line_start = (const unsigned char *)text->first;
    reader.end = reader.at + VEC_COUNT(text);

    if (has_mark(reader.at, reader.end))
        reader.line_start = reader.at += 3;

    madi_list_t *rows = madi_list_new(MADI_VM), *lines = madi_list_new(MADI_VM), *result = madi_list_new(MADI_VM);

    while (reader.at < reader.end) {
        if (is_line_end(&reader)) {
            skip_line_end(&reader);
            continue;
        }

        madi_list_t *row = madi_list_new(MADI_VM);

        add_item(rows, MADI_OBJ(row));
        add_item(lines, MADI_OBJ(madi_num_new_from_int(MADI_VM, reader.line)));

        for (;;) {
            bool is_quoted = reader.at < reader.end && *reader.at == '"';

            add_item(row, MADI_OBJ(is_quoted ? read_quoted(&reader) : read_plain(&reader)));

            if (reader.at == reader.end || *reader.at != reader.separator)
                break;

            reader.at++;
        }

        if (reader.at < reader.end)
            skip_line_end(&reader);
    }

    add_item(result, MADI_OBJ(rows));
    add_item(result, MADI_OBJ(lines));
    MADI_RETURN(result);
}

// Writing
static void write_cell(vec_t *to, madi_str_t *cell, int separator, bool is_alone) {
    vec_t *text = MADI_SEQ_DATA(cell);
    madi_vm_t *vm = MADI_VM_OF(cell);

    if (text->buf->item_size != 1)
        madi_vm_raise_cstr(vm, "Cannot write text as CSV that isn't UTF-8");

    const unsigned char *at = (const unsigned char *)text->first, *end = at + VEC_COUNT(text), *from = at;

    // A line with nothing in it wouldn't be a row, and the mark at the start of a file wouldn't be text
    bool needs_quotes = (is_alone && at == end) || (VEC_COUNT(to) == 0 && has_mark(at, end));

    for (int size; at < end; at += size) {
        size = text_char_size(at, end);

        if (size == 0)
            madi_vm_raise_cstr(vm, "Cannot write text as CSV that isn't UTF-8");

        needs_quotes |= *at == separator || *at == '"' || *at == '\n' || *at == '\r';
    }

    if (!needs_quotes) {
        vec_concat(to, text);
        return;
    }

    vec_str_push(to, '"');

    for (at = from; at < end; at++) {
        if (*at != '"')
            continue;

        // Up to the quote, which is there again at the start of the next part
        vec_concat(to, MADI_SEQ_DATA(madi_str_new_from_data(vm, from, (int)(at - from) + 1)));
        from = at;
    }

    vec_concat(to, MADI_SEQ_DATA(madi_str_new_from_data(vm, from, (int)(end - from))));
    vec_str_push(to, '"');
}

static void write_row(vec_t *to, madi_obj_t *row, int separator) {
    madi_vm_t *vm = MADI_VM_OF(row);

    if (!MADI_OBJ_IS_TYPE(row, vm->t_list))
        madi_vm_raise_cstr(vm, "Each row of a CSV has to be a List");

    vec_t *cells = MADI_SEQ_DATA(row);

    for (int i = 0; i < VEC_COUNT(cells); i++) {
        madi_obj_t *cell = VEC_AT_PTR(cells, i);

        if (!MADI_OBJ_IS_TYPE(cell, vm->t_str))
            madi_vm_raise_cstr(vm, "Each cell of a CSV has to be a String");

        if (i > 0)
            vec_str_push(to, (unsigned char)separator);

        write_cell(to, MADI_STR(cell), separator, VEC_COUNT(cells) == 1);
    }

    vec_str_push(to, '\n');
}

// Takes a list of rows, which are lists of strings
static void join_csv_list_str(madi_obj_t *self, madi_scope_t *local) {
    int separator = get_separator(MADI_ARG(1));
    madi_str_t *result = madi_str_new(MADI_VM);
    vec_t *rows = MADI_SEQ_DATA(MADI_ARG(0));

    for (int i = 0; i < VEC_COUNT(rows); i++)
        write_row(MADI_SEQ_DATA(result), VEC_AT_PTR(rows, i), separator);

    MADI_RETURN(result);
}

void madi_csv_lib_init(madi_vm_t *vm) {
    madi_obj_t *csv = madi_obj_alloc(vm->t_obj);

    madi_global_set("CSV", csv);
    madi_obj_set_cfunc_madi(csv, "_split", split_csv_str_str, vm->t_str, vm->t_str, NULL);
    madi_obj_set_cfunc_madi(csv, "_join", join_csv_list_str, vm->t_list, vm->t_str, NULL);
}
