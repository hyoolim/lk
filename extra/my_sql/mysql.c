#include "mysql.h"
#include <madi/lib.h>

/* new */
void madi_mysql_init(
    madi_mysql_t *self, madi_str_t *host, madi_str_t *user, madi_str_t *pw, madi_str_t *db, madi_num_t *port) {
    self->conn = mysql_init(NULL);
    self->nconn = 1;
    if (mysql_real_connect(self->conn,
                           MADI_STR_TO_CSTR(host),
                           MADI_STR_TO_CSTR(user),
                           MADI_STR_TO_CSTR(pw),
                           MADI_STR_TO_CSTR(db),
                           MADI_NUM_TO_DOUBLE(port),
                           NULL,
                           0) == NULL) {
        madi_vm_raise_cstr(
            MADI_VM, "Unable to connect to the database: %s", madi_str_new_from_cstr(MADI_VM, mysql_error(self->conn)));
    }
}

/* info */
madi_mysql_t *madi_mysql_query(madi_mysql_t *self, madi_str_t *query) {
    self = MADI_MYSQL(madi_obj_clone(MADI_OBJ(self)));
    self->query = query;
    return self;
}
madi_obj_t *madi_mysql_fetch(madi_mysql_t *self) {
    if (self->result == NULL) {
        darray_t *query = DARRAY(self->query);
        if (mysql_real_query(self->conn, darray_str_tocstr(query), DARRAY_COUNT(query)) == 0) {
            self->result = mysql_store_result(self->conn);
            if (self->result != NULL) {
                self->fields = mysql_fetch_fields(self->result);
                self->nfields = mysql_num_fields(self->result);
            }
        } else {
            madi_vm_raise_cstr(
                MADI_VM, "Unable to execute query: %s", madi_str_new_from_cstr(MADI_VM, mysql_error(self->conn)));
        }
    }
    if (self->result != NULL) {
        MYSQL_ROW fields = mysql_fetch_row(self->result);
        if (fields != NULL) {
            unsigned int i;
            unsigned long *lengths = mysql_fetch_lengths(self->result);
            madi_list_t *row = madi_list_new(MADI_VM);
            for (i = 0; i < self->nfields; i++) {
                darray_ptr_push(DARRAY(row), madi_str_new_from_data(MADI_VM, fields[i], lengths[i]));
            }
            return MADI_OBJ(row);
        } else {
            mysql_free_result(self->result);
            self->result = NULL;
        }
    }
    return MADI_NIL;
}

/* bind all c funcs to madi equiv */
static void alloc_mysql(madi_obj_t *self, madi_obj_t *parent) {
    MADI_MYSQL(self)->conn = MADI_MYSQL(parent)->conn;
    MADI_MYSQL(self)->nconn++;
    if (MADI_MYSQL(self)->query != NULL) {
        MADI_MYSQL(self)->query = MADI_STR(madi_obj_clone(MADI_OBJ(MADI_MYSQL(parent)->query)));
    }
}
static MADI_OBJ_DEF_MARK_FUNC(mark_mysql) {
    mark(MADI_OBJ(MADI_MYSQL(self)->query));
}
static void free_mysql(madi_obj_t *self) {
    if (MADI_MYSQL(self)->result != NULL) {
        mysql_free_result(MADI_MYSQL(self)->result);
    }
    if (MADI_MYSQL(self)->conn != NULL) {
        if (--MADI_MYSQL(self)->nconn <= 0) {
            mysql_close(MADI_MYSQL(self)->conn);
        }
    }
}
void madi_mysql_libinit(madi_vm_t *vm) {
    madi_obj_t *obj = vm->t_obj, *str = vm->t_str, *num = vm->t_num;
    madi_obj_t *mysql = madi_obj_alloc_type(obj, sizeof(madi_mysql_t));
    madi_obj_set_alloc_func(mysql, alloc_mysql);
    madi_obj_set_mark_func(mysql, mark_mysql);
    madi_obj_set_free_func(mysql, free_mysql);
    madi_global_set("MySQL", mysql);

    /* new */
    madi_obj_set_cfunc_cvoid(mysql, "_init!", madi_mysql_init, str, str, str, str, num, NULL);

    /* info */
    madi_obj_set_cfunc_creturn(mysql, "query", madi_mysql_query, str, NULL);
    madi_obj_set_cfunc_creturn(mysql, "fetch", madi_mysql_fetch, NULL);
}
