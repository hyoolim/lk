// Lets a page keep Link running, since main() ends when its script does. The tracker calls live_start() once, and then
// live_send() after writing a command for live.lk to /in. The playground calls play_start() and keeps a copy of the
// memory after that, so that every play_run() can begin from there
#include "lib.h"
#include <emscripten.h>

static lk_vm_t *vm;

static void start(const char *code) {
    vm = lk_vm_new();

    lk_list_t *paths = lk_list_new(vm);

    vec_ptr_insert(VEC(paths), 0, lk_str_new_from_cstr(vm, "/stdlib"));
    lk_object_set(LK_OBJ(vm->t_dl), "paths", LK_OBJ(paths));
    lk_vm_eval_file(vm, "/stdlib/Init.lk", "");
    lk_gc_resume(vm->gc);
    lk_vm_eval_str(vm, code);
}

EMSCRIPTEN_KEEPALIVE void live_start(void) {
    start("include('/playground/live.lk'); Global.App := Live('/playground', '/saved')");
}

EMSCRIPTEN_KEEPALIVE void live_send(void) {
    lk_vm_eval_str(vm, "App.send('/in')");
}

// For the other Link that a page has, which only checks what's being edited
EMSCRIPTEN_KEEPALIVE void check_start(void) {
    start("HTML; Check; include('/playground/warnings.lk'); Global.App := Warnings('/playground/languages')");
}

EMSCRIPTEN_KEEPALIVE void check_run(void) {
    lk_vm_eval_str(vm, "App.of('/code.lk', Replay.read_file('/program').trim)");
}

// HTML takes longer to load than most programs take to run
EMSCRIPTEN_KEEPALIVE void play_start(void) {
    start("HTML; CSS; Language");
}

EMSCRIPTEN_KEEPALIVE void play_run(int is_edited) {
    lk_vm_eval_str(vm, is_edited ? "Global.args := ['/playground/languages', '/old.gibo', '/change', '/new.gibo', "
                                   "'/code.lk', '/what', 'edited']; include('/playground/main.lk')"
                                 : "Global.args := ['/playground/languages', '/old.gibo', '/change', '/new.gibo', "
                                   "'/code.lk', '/what']; include('/playground/main.lk')");
}
