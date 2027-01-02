#include "socket.h"
#include "lib.h"
#include "list.h"
#include "num.h"
#include "task.h"
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

// non-ansi
FILE *fdopen(int fildes, const char *mode);
int inet_aton(const char *cp, struct in_addr *pin);

// helpers
static void close_sock_file(void *ptr) {
    fclose((FILE *)ptr);
}

static void sock_setup_from_fd(madi_obj_t *self, int fd) {
    madi_vm_t *vm = MADI_VM_OF(self);

    madi_obj_set_slot_by_cstr(self, "fd", NULL, MADI_OBJ(madi_num_new_from_int(vm, fd)));

    // Closing one of them would close the other too if they had the same number
    int out_fd = dup(fd);
    FILE *in = fdopen(fd, "r"), *out = out_fd != -1 ? fdopen(out_fd, "w") : NULL;

    if (in == NULL || out == NULL) {
        int err = errno;

        if (out != NULL)
            fclose(out);

        else if (out_fd != -1)
            close(out_fd);

        if (in != NULL)
            fclose(in);

        else
            close(fd);

        errno = err;
        madi_vm_raise_errno(vm);
    }

    madi_obj_set_slot_by_cstr(self, "in", NULL, MADI_OBJ(madi_cptr_new(vm, in, close_sock_file)));
    madi_obj_set_slot_by_cstr(self, "out", NULL, MADI_OBJ(madi_cptr_new(vm, out, close_sock_file)));
}

static int sock_fd(madi_obj_t *self) {
    madi_obj_t *fd = madi_obj_get_value_by_cstr(self, "fd");

    if (fd == NULL || !MADI_OBJ_IS_TYPE(fd, MADI_VM->t_num))
        madi_vm_raise_cstr(MADI_VM, "Cannot use a socket that isn't open");

    return MADI_NUM_TO_INDEX(fd);
}

static struct in_addr get_addr(madi_obj_t *self) {
    madi_obj_t *addr = madi_obj_get_value_by_cstr(self, "addr");

    if (addr == NULL || !MADI_OBJ_IS_TYPE(addr, MADI_VM->t_cptr) || MADI_CPTR(addr)->ptr == NULL)
        madi_vm_raise_cstr(MADI_VM, "Cannot use an IpAddress without an address");

    return *(struct in_addr *)MADI_CPTR(addr)->ptr;
}

// ext map - ip addr
static void alloc_ip_str(madi_obj_t *self, madi_scope_t *local) {
    madi_vm_t *vm = MADI_VM_OF(self);
    struct in_addr parsed;

    if (inet_aton(MADI_STR_TO_CSTR(MADI_ARG(0)), &parsed) == 0)
        madi_vm_raise_cstr(vm, "%s is not an IP address", MADI_ARG(0));

    struct in_addr *addr = mem_alloc(sizeof(struct in_addr));

    *addr = parsed;
    madi_obj_set_slot_by_cstr(self, "addr", NULL, MADI_OBJ(madi_cptr_new(vm, addr, mem_free)));
    MADI_RETURN(self);
}

static void to_str_ip(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(madi_str_new_from_cstr(MADI_VM, inet_ntoa(get_addr(self))));
}

static uint16_t get_port(madi_obj_t *port) {
    int number = MADI_NUM_TO_INDEX(port);

    if (number < 0 || number > UINT16_MAX)
        madi_vm_raise_cstr(MADI_VM_OF(port), "A port is a number from 0 to 65535");

    return htons((uint16_t)number);
}

// ext map - socket
static void init_sock(madi_obj_t *self, madi_scope_t *local) {
    int yes = 1;
    int fd = socket(AF_INET, SOCK_STREAM, 0);

    if (fd == -1)
        madi_vm_raise_errno(MADI_VM);

    if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(int)) == -1) {
        int err = errno;

        close(fd);
        errno = err;
        madi_vm_raise_errno(MADI_VM);
    }

    sock_setup_from_fd(self, fd);
    MADI_RETURN(self);
}

// Goes on once someone connects, and others can go on in the meantime
static void wait_sock(madi_obj_t *self, madi_scope_t *local) {
    (void)local;
    MADI_VM->wait_on = madi_task_new_watch(MADI_VM, sock_fd(self), POLLIN, INT32_MAX);
}

static void acce_sock(madi_obj_t *self, madi_scope_t *local) {
    struct sockaddr remote;
    socklen_t len = sizeof(struct sockaddr);
    int fd = accept(sock_fd(self), &remote, &len);
    madi_obj_t *conn = madi_obj_alloc(MADI_VM->t_socket);

    if (fd == -1)
        madi_vm_raise_cstr(MADI_VM, "Cannot accept");

    sock_setup_from_fd(conn, fd);
    MADI_RETURN(conn);
}

static void bind_sock_ip_num(madi_obj_t *self, madi_scope_t *local) {
    struct sockaddr_in my;

    my.sin_family = AF_INET;
    my.sin_port = get_port(MADI_ARG(1));
    my.sin_addr = get_addr(MADI_ARG(0));
    memset(&(my.sin_zero), 0x0, 8);

    if (bind(sock_fd(self), (struct sockaddr *)&my, sizeof(struct sockaddr)) == -1)
        madi_vm_raise_cstr(MADI_VM, "Cannot bind");

    MADI_RETURN(self);
}

static void connect_sock_ip_num(madi_obj_t *self, madi_scope_t *local) {
    struct sockaddr_in remote;

    remote.sin_family = AF_INET;
    remote.sin_port = get_port(MADI_ARG(1));
    remote.sin_addr = get_addr(MADI_ARG(0));
    memset(&(remote.sin_zero), 0x0, 8);

    if (connect(sock_fd(self), (struct sockaddr *)&remote, sizeof(struct sockaddr)) == -1)
        madi_vm_raise_cstr(MADI_VM, "Cannot connect");

    MADI_RETURN(self);
}

// The one that it got, also if bind was asked for 0, which takes any that's free
static void port_sock(madi_obj_t *self, madi_scope_t *local) {
    struct sockaddr_in my;
    socklen_t size = sizeof(my);

    if (getsockname(sock_fd(self), (struct sockaddr *)&my, &size) == -1)
        madi_vm_raise_errno(MADI_VM);

    MADI_RETURN(madi_num_new_from_int(MADI_VM, ntohs(my.sin_port)));
}

static void listen_sock(madi_obj_t *self, madi_scope_t *local) {
    if (listen(sock_fd(self), 10) == -1)
        madi_vm_raise_cstr(MADI_VM, "Cannot listen");

    MADI_RETURN(self);
}

void madi_socket_ext_init(madi_vm_t *vm) {
    madi_obj_t *obj = vm->t_obj, *str = vm->t_str, *num = vm->t_num;
    madi_obj_t *ip = madi_obj_alloc_type(obj, sizeof(madi_obj_t));
    madi_obj_t *sock = madi_obj_alloc_type(obj, sizeof(madi_obj_t));
    madi_obj_t *any = madi_obj_alloc(ip);
    struct in_addr *zero_addr = mem_alloc(sizeof(struct in_addr));

    memset(zero_addr, 0, sizeof(struct in_addr));
    madi_obj_set_slot_by_cstr(any, "addr", NULL, MADI_OBJ(madi_cptr_new(vm, zero_addr, mem_free)));
    madi_global_set("IpAddress", ip);
    madi_obj_set_by_cstr(ip, "ANY", any);
    madi_obj_set_cfunc_madi(ip, "_init!", alloc_ip_str, str, NULL);
    madi_obj_set_cfunc_madi(ip, "to_string", to_str_ip, NULL);

    madi_global_set("Socket", vm->t_socket = sock);
    madi_obj_set_cfunc_madi(sock, "_init!", init_sock, NULL);
    madi_obj_set_cfunc_madi(sock, "_accept", acce_sock, NULL);
    madi_obj_set_cfunc_madi(sock, "_wait", wait_sock, NULL);
    madi_obj_set_cfunc_madi(sock, "bind", bind_sock_ip_num, ip, num, NULL);
    madi_obj_set_cfunc_madi(sock, "connect", connect_sock_ip_num, ip, num, NULL);
    madi_obj_set_cfunc_madi(sock, "listen", listen_sock, NULL);
    madi_obj_set_cfunc_madi(sock, "port", port_sock, NULL);
}
