#include "lib.h"
#include <unistd.h>

int main(int argc, const char **argv) {
    int i = 1;
    madi_vm_t *vm = madi_vm_new();
    madi_list_t *libpaths = madi_list_new(vm);
    madi_list_t *args = madi_list_new(vm);
    madi_str_t *script, *initfile = madi_str_new_from_cstr(vm, "Init.madi");

    // options for vm
    madi_object_set(MADI_OBJ(vm->t_dl), "paths", MADI_OBJ(libpaths));
    vec_ptr_insert(VEC(libpaths), 0, madi_str_new_from_cstr(vm, MADI_INSTALL_PATH "/lib/madi"));

    // Extensions are next to the executable until they're installed. A name without a path was found in PATH
    const char *slash = strrchr(argv[0], '/');

    if (slash != NULL)
        madi_object_set(
            MADI_OBJ(vm->t_dl), "home", MADI_OBJ(madi_str_new_from_data(vm, argv[0], (int)(slash - argv[0]))));

    for (; i < argc; i++) {
        if (argv[i][0] != '-') {
            break;

        } else {
            switch (argv[i][1]) {
            case 'l':
                if (++i < argc) {
                    vec_ptr_insert(VEC(libpaths), 0, madi_str_new_from_cstr(vm, argv[i]));

                } else {
                    fprintf(stderr, "%s: -l requires an argument\n", argv[0]);
                    madi_vm_free(vm);
                    mem_free_recycled();
                    return EXIT_FAILURE;
                }
                break;
            case '-':
                break;
            default:
                fprintf(stderr, "%s: -%c is not a valid option\n", argv[0], argv[i][1]);
                madi_vm_free(vm);
                mem_free_recycled();
                return EXIT_FAILURE;
            }
        }
    }

    // get script name
    if (i >= argc) {
        fprintf(stderr, "%s: script file is required\n", argv[0]);
        madi_vm_free(vm);
        mem_free_recycled();
        return EXIT_FAILURE;
    }

    // Commands are scripts in the standard library. Use ./record to run a file with the same name
    const char *commands[] = {"check", "format", "guide", "record", "replay", "try"}, *command = NULL;

    for (size_t c = 0; c < sizeof(commands) / sizeof(commands[0]); c++) {
        if (strcmp(argv[i], commands[c]) == 0)
            command = argv[i];
    }

    script = madi_str_new_from_cstr(vm, argv[i++]);

    // pass rest of the arguments to madi program
    madi_global_set("arguments", MADI_OBJ(args));
    madi_global_set("args", MADI_OBJ(args));

    for (; i < argc; i++) {
        vec_ptr_push(VEC(args), madi_str_new_from_cstr(vm, argv[i]));
    }

    // load the initial lib
    VEC_EACH_PTR(
        VEC(libpaths),
        i,
        path,
        madi_str_t *init = madi_file_to_absolute(vm, MADI_STRING(madi_obj_clone(MADI_OBJ(path))));
        vec_concat(VEC(init), VEC(vm->str_filesep));
        vec_concat(VEC(init), VEC(initfile));
        if (access(CSTRING(init), F_OK) == 0) {
            madi_vm_eval_basics(vm, vec_str_tocstr(VEC(init)));

            if (command != NULL) {
                script = madi_str_new_from_darray(vm, VEC(path));
                vec_concat(VEC(script), VEC(madi_str_new_from_cstr(vm, "/commands/")));
                vec_concat(VEC(script), VEC(madi_str_new_from_cstr(vm, command)));
                vec_concat(VEC(script), VEC(madi_str_new_from_cstr(vm, ".madi")));
            }
            break;
        });

    // The library is done, so what fails from here on is not in there
    vm->currinstr = NULL;

    // run the script
    madi_gc_resume(vm->gc);
    madi_vm_eval_file(vm, vec_str_tocstr(VEC(script)), "");
    madi_vm_free(vm);
    mem_free_recycled();
    return EXIT_SUCCESS;
}
