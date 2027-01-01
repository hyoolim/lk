#include "lib.h"
#include <sys/stat.h>
#include <unistd.h>

static bool ends_with(const char *text, const char *end) {
    size_t length = strlen(text), end_length = strlen(end);

    return length >= end_length && strcmp(text + length - end_length, end) == 0;
}

int main(int argc, const char **argv) {
    int i = 1;
    madi_vm_t *vm = madi_vm_new();
    madi_list_t *libpaths = madi_list_new(vm);
    madi_list_t *args = madi_list_new(vm);
    madi_str_t *script, *initfile = madi_str_new_from_cstr(vm, "init.madi");

    // options for vm
    madi_obj_set_by_cstr(MADI_OBJ(vm->t_dl), "paths", MADI_OBJ(libpaths));
    vec_ptr_insert(MADI_SEQ_DATA(libpaths), 0, madi_str_new_from_cstr(vm, MADI_INSTALL_PATH "/lib/madi"));

    // For madi test, which starts this again for each test
    madi_obj_set_by_cstr(MADI_OBJ(vm->t_dl), "program", MADI_OBJ(madi_str_new_from_cstr(vm, argv[0])));

    // Extensions are next to the executable until they're installed. A name without a path was found in PATH
    const char *slash = strrchr(argv[0], '/');

    if (slash != NULL)
        madi_obj_set_by_cstr(
            MADI_OBJ(vm->t_dl), "home", MADI_OBJ(madi_str_new_from_data(vm, argv[0], (int)(slash - argv[0]))));

    for (; i < argc; i++) {
        // The first thing that many try
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            argv[i] = "help";
            break;

        } else if (argv[i][0] != '-') {
            break;

        } else {
            switch (argv[i][1]) {
            case 'l':
                if (++i < argc) {
                    vec_ptr_insert(MADI_SEQ_DATA(libpaths), 0, madi_str_new_from_cstr(vm, argv[i]));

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
        fprintf(stderr, "%s: script file is required. %s --help says more\n", argv[0], argv[0]);
        madi_vm_free(vm);
        mem_free_recycled();
        return EXIT_FAILURE;
    }

    // Commands are scripts in the standard library. Use ./record to run a file with the same name
    const char *commands[] = {"api",
                              "check",
                              "compare",
                              "coverage",
                              "format",
                              "guide",
                              "help",
                              "record",
                              "replay",
                              "run",
                              "server",
                              "shorten",
                              "show",
                              "test",
                              "try"},
               *command = NULL;

    for (size_t c = 0; c < sizeof(commands) / sizeof(commands[0]); c++) {
        if (strcmp(argv[i], commands[c]) == 0)
            command = argv[i];
    }

    script = madi_str_new_from_cstr(vm, argv[i++]);

    // pass rest of the arguments to madi program
    madi_global_set("arguments", MADI_OBJ(args));
    madi_global_set("args", MADI_OBJ(args));

    for (; i < argc; i++) {
        vec_ptr_push(MADI_SEQ_DATA(args), madi_str_new_from_cstr(vm, argv[i]));
    }

    // load the initial lib
    VEC_EACH_PTR(
        MADI_SEQ_DATA(libpaths),
        i,
        path,
        madi_str_t *init = madi_file_to_absolute(vm, MADI_STR(madi_obj_clone(MADI_OBJ(path))));
        vec_concat(MADI_SEQ_DATA(init), MADI_SEQ_DATA(vm->str_file_separator));
        vec_concat(MADI_SEQ_DATA(init), MADI_SEQ_DATA(initfile));
        if (access(MADI_STR_TO_CSTR(init), F_OK) == 0) {
            madi_vm_eval_basics(vm, vec_str_to_cstr(MADI_SEQ_DATA(init)));

            if (command != NULL) {
                script = madi_str_new_from_darray(vm, MADI_SEQ_DATA(path));
                vec_concat(MADI_SEQ_DATA(script), MADI_SEQ_DATA(madi_str_new_from_cstr(vm, "/commands/")));
                vec_concat(MADI_SEQ_DATA(script), MADI_SEQ_DATA(madi_str_new_from_cstr(vm, command)));
                vec_concat(MADI_SEQ_DATA(script), MADI_SEQ_DATA(madi_str_new_from_cstr(vm, ".madi")));
            }
            break;
        });

    // The library is done, so what fails from here on is not in there
    vm->current_instr = NULL;

    // run the script
    madi_gc_resume(vm->gc);

    madi_global_set("_script", MADI_OBJ(script));

    struct stat info;

    bool is_folder = stat(MADI_STR_TO_CSTR(script), &info) == 0 && S_ISDIR(info.st_mode);

    // All files in a folder are one program, and a test is a part of the one that it's next to
    if (is_folder || ends_with(MADI_STR_TO_CSTR(script), "_test.madi")) {
        madi_vm_eval_str(vm, is_folder ? "_run_as('folder', _script)" : "_run_as('test', _script)");

    } else {
        madi_vm_eval_file(vm, vec_str_to_cstr(MADI_SEQ_DATA(script)));
    }

    madi_vm_free(vm);
    mem_free_recycled();
    return EXIT_SUCCESS;
}
