#ifndef MADI_MYSQL_H
#define MADI_MYSQL_H
#include <madi/types.h>
#include <mysql.h>

/* type */
typedef struct {
    struct madi_common o;
    MYSQL *conn;
    int nconn;
    madi_str_t *query;
    MYSQL_RES *result;
    MYSQL_FIELD *fields;
    unsigned int nfields;
} madi_mysql_t;
#define MADI_MYSQL(obj) ((madi_mysql_t *)(obj))

/* init */
void madi_mysql_libinit(madi_vm_t *vm);
#endif
