// Keeps data with SQLite. How values of Madi become ones of SQLite, and what a program with steps may ask for, is up to
// stdlib/database
#include "lib.h"
#include <math.h>
#include <pthread.h>
#include "sqlite3.h"
#include <stdlib.h>
#include <string.h>

// Milliseconds from the start of Julian days to 1970
#define EPOCH ((sqlite3_int64)210866760000000)

typedef struct {
    struct madi_common o;
    sqlite3 *db;
    bool is_strict;    // Only what gives the same in a replay
    bool is_ours;      // While stdlib/database starts or ends a change
    char refused[128]; // Why the last statement isn't possible
} madi_database_t;

#define DATABASE(v) ((madi_database_t *)(v))

// The clock of SQLite. In a program with steps it stands still, as now does
static sqlite3_vfs clock_vfs;
static sqlite3_vfs *system_vfs;
static _Thread_local sqlite3_int64 fixed_time = -1;
static _Thread_local bool was_time_asked;

static int current_time_in_ms(sqlite3_vfs *vfs, sqlite3_int64 *to) {
    (void)vfs;
    was_time_asked = true;

    if (fixed_time < 0)
        return system_vfs->xCurrentTimeInt64(system_vfs, to);

    *to = fixed_time + EPOCH;
    return SQLITE_OK;
}

static int current_time(sqlite3_vfs *vfs, double *to) {
    sqlite3_int64 ms;
    int result = current_time_in_ms(vfs, &ms);

    *to = (double)ms / 86400000.0;
    return result;
}

static void free_database(madi_obj_t *self) {
    sqlite3_close_v2(DATABASE(self)->db);
}

static sqlite3 *get_db(madi_obj_t *self) {
    if (DATABASE(self)->db == NULL)
        madi_vm_raise_cstr(MADI_VM, "This database is closed");

    return DATABASE(self)->db;
}

static bool is_any(const char *name, const char *const *of) {
    for (; *of != NULL; of++) {
        if (sqlite3_stricmp(name, *of) == 0)
            return true;
    }

    return false;
}

static int refuse(madi_database_t *self, const char *format, const char *name) {
    sqlite3_snprintf(sizeof(self->refused), self->refused, format, name);
    return SQLITE_DENY;
}

// Asked by SQLite for everything that a statement does
static int
check_action(void *data, int action, const char *name, const char *second, const char *third, const char *fourth) {
    static const char *const random[] = {"random", "randomblob", NULL};
    static const char *const counts[] = {"last_insert_rowid", "changes", "total_changes", NULL};
    static const char *const fine[] = {"table_info", "table_xinfo", "table_list", "index_list", "user_version", NULL};
    madi_database_t *self = data;

    (void)third;
    (void)fourth;

    if (self->is_ours)
        return SQLITE_OK;

    if (action == SQLITE_TRANSACTION || action == SQLITE_SAVEPOINT)
        return refuse(self, "Use change { ... } instead of %s", action == SQLITE_TRANSACTION ? name : "SAVEPOINT");

    if (!self->is_strict)
        return SQLITE_OK;

    if (action == SQLITE_FUNCTION && is_any(second, random))
        return refuse(self, "A program with steps cannot use %s in a database. Use the word random instead", second);

    if (action == SQLITE_FUNCTION && is_any(second, counts))
        return refuse(self,
                      "A program with steps cannot use %s in a database. add gives the id, and run the number of rows",
                      second);

    if (action == SQLITE_ATTACH || action == SQLITE_DETACH)
        return refuse(self, "A program with steps can only use its own database, without %s", "ATTACH or VACUUM");

    if (action == SQLITE_PRAGMA && !is_any(name, fine))
        return refuse(self, "A program with steps cannot use PRAGMA %s", name);

    if (action == SQLITE_CREATE_VTABLE)
        return refuse(self, "A recording cannot have a virtual table such as %s", name);

    return SQLITE_OK;
}

static noreturn void raise_from(madi_obj_t *self) {
    madi_database_t *d = DATABASE(self);

    if (d->refused[0] != '\0')
        madi_vm_raise_cstr(MADI_VM, "%s", madi_str_new_from_cstr(MADI_VM, d->refused));

    const char *why =
        sqlite3_errcode(d->db) == SQLITE_BUSY ? "Another program is using the database" : sqlite3_errmsg(d->db);

    madi_vm_raise_cstr(MADI_VM, "%s", madi_str_new_from_cstr(MADI_VM, why));
}

// Whether it's UTF-8 without a 0, which is what SQLite takes for text. Everything else is bytes
static bool is_text(const unsigned char *data, int size) {
    for (int i = 0; i < size;) {
        int c = data[i++], more = c < 0x80 ? 0 : c < 0xc2 ? -1 : c < 0xe0 ? 1 : c < 0xf0 ? 2 : c < 0xf5 ? 3 : -1;

        if (c == 0 || more < 0 || more > size - i)
            return false;

        if ((c == 0xe0 && data[i] < 0xa0) || (c == 0xed && data[i] > 0x9f) || (c == 0xf0 && data[i] < 0x90) ||
            (c == 0xf4 && data[i] > 0x8f))
            return false;

        for (; more > 0; more--) {
            if ((data[i++] & 0xc0) != 0x80)
                return false;
        }
    }

    return true;
}

static bool bind(madi_obj_t *self, sqlite3_stmt *stmt, int at, madi_obj_t *v) {
    if (v == MADI_NIL)
        return sqlite3_bind_null(stmt, at) == SQLITE_OK;

    if (v == MADI_TRUE || v == MADI_FALSE)
        return sqlite3_bind_int(stmt, at, v == MADI_TRUE) == SQLITE_OK;

    if (MADI_OBJ_IS_TYPE(v, MADI_VM->t_int))
        return sqlite3_bind_int64(stmt, at, MADI_NUM(v)->data.i) == SQLITE_OK;

    if (MADI_OBJ_IS_TYPE(v, MADI_VM->t_num))
        return sqlite3_bind_double(stmt, at, MADI_NUM_TO_DOUBLE(v)) == SQLITE_OK;

    if (!MADI_OBJ_IS_TYPE(v, MADI_VM->t_str))
        return false;

    vec_t *data = MADI_SEQ_DATA(v);
    int size = VEC_COUNT(data);
    const char *first = size > 0 ? data->first : "";

    if (is_text((const unsigned char *)first, size))
        return sqlite3_bind_text(stmt, at, first, size, SQLITE_TRANSIENT) == SQLITE_OK;

    return sqlite3_bind_blob(stmt, at, first, size, SQLITE_TRANSIENT) == SQLITE_OK;
}

static madi_obj_t *get_column(madi_vm_t *vm, sqlite3_stmt *stmt, int i) {
    const void *first;

    switch (sqlite3_column_type(stmt, i)) {
    case SQLITE_NULL:
        return vm->t_nil;

    case SQLITE_INTEGER:
        return MADI_OBJ(madi_num_new_from_int(vm, sqlite3_column_int64(stmt, i)));

    case SQLITE_FLOAT:
        return MADI_OBJ(madi_num_new_from_double(vm, sqlite3_column_double(stmt, i)));

    default:
        first = sqlite3_column_blob(stmt, i);
        return MADI_OBJ(madi_str_new_from_data(vm, first != NULL ? first : "", sqlite3_column_bytes(stmt, i)));
    }
}

static void push(madi_list_t *list, madi_obj_t *v) {
    vec_ptr_push(MADI_SEQ_DATA(list), madi_obj_add_ref(MADI_OBJ(list), v));
}

static madi_list_t *push_list(madi_vm_t *vm, madi_list_t *to) {
    madi_list_t *result = madi_list_new(vm);

    push(to, MADI_OBJ(result));
    return result;
}

// ext map - funcs
// Opens a file, or :memory:. With the second argument it only does what gives the same in a replay
static void open_database(madi_obj_t *self, madi_scope_t *local) {
    madi_database_t *result = DATABASE(madi_obj_alloc(self));

    madi_scope_stack_push(local, MADI_OBJ(result));

    int code = sqlite3_open_v2(
        MADI_STR_TO_CSTR(MADI_ARG(0)), &result->db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, clock_vfs.zName);

    if (code != SQLITE_OK)
        raise_from(MADI_OBJ(result));

    result->is_strict = MADI_ARG(1) == MADI_TRUE;
    sqlite3_extended_result_codes(result->db, 0);
    sqlite3_busy_timeout(result->db, 5000);
    sqlite3_set_authorizer(result->db, check_action, result);
    MADI_RETURN(result);
}

static void close_database(madi_obj_t *self, madi_scope_t *local) {
    sqlite3_close_v2(DATABASE(self)->db);
    DATABASE(self)->db = NULL;
    MADI_RETURN(self);
}

// Runs SQL with a list of values. Gives the names of the columns, the rows, how many rows it changed, the id of the
// last new one, whether it could have changed something, and whether it needed the time. With the third argument it may
// only read. The last one is the time in milliseconds since 1970, or -1 for the one of the computer
static void ask_database(madi_obj_t *self, madi_scope_t *local) {
    sqlite3 *db = get_db(self);
    vec_t *sql = MADI_SEQ_DATA(MADI_ARG(0));
    const char *at = VEC_COUNT(sql) > 0 ? sql->first : "", *end = at + VEC_COUNT(sql);
    vec_t *values = MADI_SEQ_DATA(MADI_ARG(1));
    bool only_reads = MADI_ARG(2) == MADI_TRUE, has_run = false, is_change = false;
    madi_list_t *result = madi_list_new(MADI_VM);
    int64_t before = sqlite3_total_changes(db);

    // Keeps it while others are made
    madi_scope_stack_push(local, MADI_OBJ(result));

    madi_list_t *columns = push_list(MADI_VM, result), *rows = push_list(MADI_VM, result);

    DATABASE(self)->refused[0] = '\0';
    fixed_time = MADI_NUM(MADI_ARG(3))->data.i;
    was_time_asked = false;

    while (at < end) {
        sqlite3_stmt *stmt = NULL;

        if (sqlite3_prepare_v2(db, at, (int)(end - at), &stmt, &at) != SQLITE_OK) {
            fixed_time = -1;
            raise_from(self);
        }

        // Only a comment or spaces
        if (stmt == NULL)
            continue;

        int wanted = sqlite3_bind_parameter_count(stmt), given = VEC_COUNT(values);

        // SQLite checks what it runs only for mistakes of its own
        if (has_run && given > 0)
            refuse(DATABASE(self), "Only one statement at a time can have values%s", "");

        else if (only_reads && !sqlite3_stmt_readonly(stmt))
            refuse(DATABASE(self), "Only reading is possible here, and not changing the database%s", "");

        else if (wanted != given)
            sqlite3_snprintf(sizeof(DATABASE(self)->refused),
                             DATABASE(self)->refused,
                             "This SQL needs as many values as it has ?, which is %d, and got %d",
                             wanted,
                             given);

        for (int i = 0; i < given && DATABASE(self)->refused[0] == '\0'; i++) {
            if (!bind(self, stmt, i + 1, MADI_OBJ(VEC_AT_PTR(values, i))))
                refuse(DATABASE(self), "This value cannot be in a database%s", "");
        }

        if (DATABASE(self)->refused[0] != '\0') {
            fixed_time = -1;
            sqlite3_finalize(stmt);
            raise_from(self);
        }

        // What counts is what the last one gives
        int count = sqlite3_column_count(stmt), code;

        vec_clear(MADI_SEQ_DATA(columns));
        vec_clear(MADI_SEQ_DATA(rows));

        for (int i = 0; i < count; i++)
            push(columns, MADI_OBJ(madi_str_new_from_cstr(MADI_VM, sqlite3_column_name(stmt, i))));

        while ((code = sqlite3_step(stmt)) == SQLITE_ROW) {
            madi_list_t *row = push_list(MADI_VM, rows);

            for (int i = 0; i < count; i++)
                push(row, get_column(MADI_VM, stmt, i));
        }

        is_change = is_change || !sqlite3_stmt_readonly(stmt);
        has_run = true;
        sqlite3_finalize(stmt);

        if (code != SQLITE_DONE) {
            fixed_time = -1;
            raise_from(self);
        }
    }

    fixed_time = -1;
    push(result, MADI_OBJ(madi_num_new_from_int(MADI_VM, sqlite3_total_changes(db) - before)));
    push(result, MADI_OBJ(madi_num_new_from_int(MADI_VM, sqlite3_last_insert_rowid(db))));
    push(result, is_change ? MADI_TRUE : MADI_FALSE);
    push(result, was_time_asked ? MADI_TRUE : MADI_FALSE);
    MADI_RETURN(result);
}

// Runs SQL of stdlib/database, which may start and end changes
static void control_database(madi_obj_t *self, madi_scope_t *local) {
    sqlite3 *db = get_db(self);

    DATABASE(self)->refused[0] = '\0';
    DATABASE(self)->is_ours = true;

    int code = sqlite3_exec(db, MADI_STR_TO_CSTR(MADI_ARG(0)), NULL, NULL, NULL);

    DATABASE(self)->is_ours = false;

    if (code != SQLITE_OK)
        raise_from(self);

    MADI_RETURN(self);
}

// Whether a change is going on. SQLite ends it by itself after some errors, such as a full disk
static void is_changing_database(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(sqlite3_get_autocommit(get_db(self)) ? MADI_FALSE : MADI_TRUE);
}

// Runs a query and calls add for each row. Gives a code of SQLite
static int
each_row(sqlite3 *db, sqlite3_str *to, char *sql, void (*add)(sqlite3 *db, sqlite3_str *to, sqlite3_stmt *row)) {
    sqlite3_stmt *stmt = NULL;
    int code = sql == NULL ? SQLITE_NOMEM : sqlite3_prepare_v2(db, sql, -1, &stmt, NULL);

    sqlite3_free(sql);

    if (code != SQLITE_OK)
        return code;

    while (sqlite3_step(stmt) == SQLITE_ROW)
        add(db, to, stmt);

    return sqlite3_finalize(stmt);
}

// A line that makes a table, index and so on. It can end with a comment
static void add_statement(sqlite3 *db, sqlite3_str *to, sqlite3_stmt *row) {
    const char *sql = (const char *)sqlite3_column_text(row, 0);

    (void)db;
    sqlite3_str_appendf(to, "%s%s;\n", sql, strstr(sql, "--") != NULL && sql[strlen(sql) - 1] != '\n' ? "\n" : "");
}

static void add_bytes(sqlite3_str *to, const unsigned char *data, int size) {
    sqlite3_str_appendall(to, "x'");

    for (int i = 0; i < size; i++)
        sqlite3_str_appendf(to, "%02x", data[i]);

    sqlite3_str_appendall(to, "'");
}

static void add_double(sqlite3_str *to, double v) {
    char text[64];

    if (isinf(v)) {
        sqlite3_str_appendall(to, v > 0 ? "9e999" : "-9e999");
        return;
    }

    // So that it's the same number again
    sqlite3_snprintf(sizeof(text), text, "%!.15g", v);

    if (strtod(text, NULL) != v)
        sqlite3_snprintf(sizeof(text), text, "%!.17g", v);

    sqlite3_str_appendall(to, text);
}

// The values of a row, after the start of the statement in the first column
static void add_row(sqlite3 *db, sqlite3_str *to, sqlite3_stmt *row) {
    (void)db;
    sqlite3_str_appendall(to, (const char *)sqlite3_column_text(row, 0));

    for (int i = 1; i < sqlite3_column_count(row); i++) {
        int type = sqlite3_column_type(row, i);

        if (i > 1)
            sqlite3_str_appendall(to, ", ");

        if (type == SQLITE_NULL)
            sqlite3_str_appendall(to, "null");

        else if (type == SQLITE_INTEGER)
            sqlite3_str_appendf(to, "%lld", sqlite3_column_int64(row, i));

        else if (type == SQLITE_FLOAT)
            add_double(to, sqlite3_column_double(row, i));

        else {
            const unsigned char *data = sqlite3_column_blob(row, i);
            int size = sqlite3_column_bytes(row, i);

            if (type == SQLITE_BLOB)
                add_bytes(to, data, size);

            else if (size == 0 || is_text(data, size))
                sqlite3_str_appendf(to, "'%.*q'", size, size > 0 ? (const char *)data : "");

            else {
                // Another program put something else into text
                sqlite3_str_appendall(to, "cast(");
                add_bytes(to, data, size);
                sqlite3_str_appendall(to, " as text)");
            }
        }
    }

    sqlite3_str_appendall(to, ");\n");
}

// A table with all of its rows. They keep their hidden numbers, since that's the order that queries find them in
static void add_table(sqlite3 *db, sqlite3_str *to, sqlite3_stmt *row) {
    const char *name = (const char *)sqlite3_column_text(row, 1);
    const char *const hidden[] = {"rowid", "_rowid_", "oid"};
    sqlite3_str *columns = sqlite3_str_new(db);
    sqlite3_stmt *stmt = NULL;
    bool is_taken[3] = {false, false, false}, has_numbers = false;
    int keys = 0;

    add_statement(db, to, row);

    char *sql = sqlite3_mprintf("select name, type, pk, hidden from pragma_table_xinfo(%Q)", name);

    if (sql != NULL && sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) == SQLITE_OK) {
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            const char *column = (const char *)sqlite3_column_text(stmt, 0);
            const char *type = (const char *)sqlite3_column_text(stmt, 1);

            for (int i = 0; i < 3; i++)
                is_taken[i] = is_taken[i] || sqlite3_stricmp(column, hidden[i]) == 0;

            // What's worked out from others can't be given
            if (sqlite3_column_int(stmt, 3) == 0)
                sqlite3_str_appendf(columns, "%s\"%w\"", sqlite3_str_length(columns) > 0 ? ", " : "", column);

            if (sqlite3_column_int(stmt, 2) > 0) {
                keys++;
                has_numbers = type != NULL && sqlite3_stricmp(type, "INTEGER") == 0;
            }
        }
    }

    sqlite3_finalize(stmt);
    sqlite3_free(sql);
    stmt = NULL;

    // An integer primary key is the hidden number itself. Tables without rowid don't have one
    const char *number = NULL;

    for (int i = 0; i < 3 && number == NULL && !(keys == 1 && has_numbers); i++) {
        if (!is_taken[i])
            number = hidden[i];
    }

    if (number != NULL) {
        sql = sqlite3_mprintf("select %s from \"%w\" limit 0", number, name);

        if (sql == NULL || sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK)
            number = NULL;

        sqlite3_finalize(stmt);
        sqlite3_free(sql);
    }

    char *list = sqlite3_str_finish(columns);
    const char *before = number != NULL ? number : "", *comma = number != NULL ? ", " : "";
    char *start = sqlite3_mprintf("insert into \"%w\" (%s%s%s) values (", name, before, comma, list);

    each_row(db,
             to,
             sqlite3_mprintf("select %Q, %s%s%s from \"%w\"%s%s",
                             start,
                             before,
                             comma,
                             list,
                             name,
                             number != NULL ? " order by " : "",
                             before),
             add_row);
    sqlite3_free(start);
    sqlite3_free(list);
}

// Everything in it as SQL, which makes the same database again
static void content_of_database(madi_obj_t *self, madi_scope_t *local) {
    sqlite3 *db = get_db(self);
    sqlite3_str *text = sqlite3_str_new(db);
    sqlite3_stmt *stmt = NULL;

    DATABASE(self)->refused[0] = '\0';
    DATABASE(self)->is_ours = true;

    int code =
        each_row(db,
                 text,
                 sqlite3_mprintf(
                     "select sql, name from sqlite_master where type = 'table' and sql is not null and name not like "
                     "'sqlite\\_%%' escape '\\' order by rowid"),
                 add_table);

    // How far the ids of tables with autoincrement are. It's there once one of them is made
    if (code == SQLITE_OK &&
        sqlite3_prepare_v2(db, "select 1 from sqlite_sequence limit 1", -1, &stmt, NULL) == SQLITE_OK)
        code = each_row(
            db,
            text,
            sqlite3_mprintf(
                "select 'delete from sqlite_sequence' union all select 'insert into sqlite_sequence values (' || "
                "quote(name) || ', ' || quote(seq) || ')' from sqlite_sequence"),
            add_statement);

    sqlite3_finalize(stmt);

    // Afterwards, so that no trigger runs
    if (code == SQLITE_OK)
        code = each_row(
            db,
            text,
            sqlite3_mprintf("select sql from sqlite_master where type != 'table' and sql is not null order by rowid"),
            add_statement);

    if (code == SQLITE_OK)
        code =
            each_row(db,
                     text,
                     sqlite3_mprintf("select 'pragma user_version = ' || user_version from pragma_user_version where "
                                     "user_version != 0"),
                     add_statement);

    DATABASE(self)->is_ours = false;

    int size = sqlite3_str_length(text);
    char *first = sqlite3_str_finish(text);

    if (code != SQLITE_OK) {
        sqlite3_free(first);
        raise_from(self);
    }

    madi_str_t *result = madi_str_new_from_data(MADI_VM, first != NULL ? first : "", size);

    sqlite3_free(first);
    MADI_RETURN(result);
}

static void register_clock(void) {
    system_vfs = sqlite3_vfs_find(NULL);
    clock_vfs = *system_vfs;
    clock_vfs.pNext = NULL;
    clock_vfs.zName = "madi";
    clock_vfs.xCurrentTime = current_time;
    clock_vfs.xCurrentTimeInt64 = current_time_in_ms;
    sqlite3_vfs_register(&clock_vfs, 0);
}

void madi_database_libinit(madi_vm_t *vm) {
    madi_obj_t *database = madi_obj_alloc_type(vm->t_obj, sizeof(madi_database_t));
    madi_obj_t *str = vm->t_str;

    // Once for all threads
    static pthread_once_t once = PTHREAD_ONCE_INIT;

    pthread_once(&once, register_clock);
    madi_obj_set_free_func(database, free_database);
    madi_global_set("DatabaseFile", database);
    madi_obj_set_cfunc_madi(database, "open", open_database, str, vm->t_bool, NULL);
    madi_obj_set_cfunc_madi(database, "close", close_database, NULL);
    madi_obj_set_cfunc_madi(database, "ask", ask_database, str, vm->t_list, vm->t_bool, vm->t_int, NULL);
    madi_obj_set_cfunc_madi(database, "control", control_database, str, NULL);
    madi_obj_set_cfunc_madi(database, "content", content_of_database, NULL);
    madi_obj_set_cfunc_madi(database, "changing?", is_changing_database, NULL);
}
