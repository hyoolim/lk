// Lets a page keep Link running, since main() ends when its script does. The page calls live_start() once, and then
// live_send() after writing a command for live.lk to /in
#include "lib.h"
#include <emscripten.h>

static lk_vm_t *vm;

EMSCRIPTEN_KEEPALIVE void live_start(void) {
    vm = lk_vm_new();

    lk_list_t *paths = lk_list_new(vm);

    vec_ptr_insert(VEC(paths), 0, lk_str_new_from_cstr(vm, "/stdlib"));
    lk_object_set(LK_OBJ(vm->t_dl), "paths", LK_OBJ(paths));
    lk_vm_eval_file(vm, "/stdlib/Init.lk", "");
    lk_gc_resume(vm->gc);
    lk_vm_eval_str(vm, "include('/playground/live.lk'); Global.App := Live('/playground', '/saved')");
}

EMSCRIPTEN_KEEPALIVE void live_send(void) {
    lk_vm_eval_str(vm, "App.send('/in')");
}
