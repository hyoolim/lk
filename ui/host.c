#include "host.h"
#include "lib.h"
#include <stdlib.h>

static madi_vm_t *vm;
static char *command_path;
static char *printed;

static char *format(const char *pattern, const char *a, const char *b) {
    int length = snprintf(NULL, 0, pattern, a, b);
    char *text = malloc(length + 1);

    snprintf(text, length + 1, pattern, a, b);
    return text;
}

// What Madi prints goes there instead of to the terminal, which a phone doesn't have
static void print_to(FILE *stream) {
    MADI_CPTR(madi_obj_get_value_by_cstr(vm->t_stdout, "fd"))->ptr = stream;
}

void ui_start(const char *root, const char *folder) {
    vm = madi_vm_new();

    char *stdlib = format("%s/stdlib%s", root, ""), *init = format("%s/init.madi%s", stdlib, "");
    madi_list_t *paths = madi_list_new(vm);

    vec_ptr_insert(MADI_SEQ_DATA(paths), 0, madi_str_new_from_cstr(vm, stdlib));
    madi_obj_set_by_cstr(MADI_OBJ(vm->t_dl), "paths", MADI_OBJ(paths));
    madi_vm_eval_basics(vm, init);
    madi_gc_resume(vm->gc);

    // As values and not in the code, since a path can have any character in it
    madi_global_set("Root", MADI_OBJ(madi_str_new_from_cstr(vm, root)));
    madi_global_set("Folder", MADI_OBJ(madi_str_new_from_cstr(vm, folder)));
    madi_vm_eval_str(vm,
                     "Global.App := use(Root ++ '/playground/live') { Mirror = Mirror } "
                     ".Live(Root ++ '/ui', Folder ++ '/saved.gibo')");
    command_path = format("%s/command%s", folder, "");
    free(init);
    free(stdlib);
}

const char *ui_send(const char *command) {
    FILE *file = fopen(command_path, "w");
    size_t size;

    if (file == NULL)
        return "stopped\tCannot write to the folder of the app\n";

    fputs(command, file);
    fclose(file);
    free(printed);
    printed = NULL;

    FILE *stream = open_memstream(&printed, &size);

    print_to(stream);
    madi_vm_eval_str(vm, "App.send(Folder ++ '/command')");
    print_to(stdout);
    fclose(stream);
    return printed;
}
