// Lets a page keep Madi running, since main() ends when its script does. The tracker calls live_start() once, and then
// live_send() after writing a command for live.madi to /in. The playground calls play_start() once, and then play_run()
// after writing the files that play.madi reads, and play_rest() after showing the answer
#include "lib.h"
#include <emscripten.h>

static lk_vm_t *vm;

static void start(const char *code) {
    vm = lk_vm_new();

    lk_list_t *paths = lk_list_new(vm);

    vec_ptr_insert(VEC(paths), 0, lk_str_new_from_cstr(vm, "/stdlib"));
    lk_object_set(LK_OBJ(vm->t_dl), "paths", LK_OBJ(paths));
    lk_vm_eval_basics(vm, "/stdlib/Init.madi");
    lk_gc_resume(vm->gc);
    lk_vm_eval_str(vm, code);
}

EMSCRIPTEN_KEEPALIVE void live_start(void) {
    start("include('/playground/live.madi'); Global.App := Live('/playground', '/saved')");
}

EMSCRIPTEN_KEEPALIVE void live_send(void) {
    lk_vm_eval_str(vm, "App.send('/in')");
}

// For the other Madi that a page has, which only checks what's being edited
EMSCRIPTEN_KEEPALIVE void check_start(void) {
    start("needs(HTML, Check); include('/playground/warnings.madi'); Global.App := Warnings('/playground/languages')");
}

EMSCRIPTEN_KEEPALIVE void check_run(void) {
    lk_vm_eval_str(vm, "App.of('/code.madi', Replay.read_file('/program').trim)");
}

// HTML takes longer to load than most programs take to run, and so does reading the rules of a property for the first
// time. So this uses the ones that a page is likely to have
EMSCRIPTEN_KEEPALIVE void play_start(void) {
    start("needs(HTML, CSS, Language); CSS.inline { background = hsl(0, 0.percent, 0.percent); color = 'white'; "
          "border = [1.px, 'solid', 'white']; border_radius = 1.px; padding = 1.px; margin = 1.px; font_size = 1.px; "
          "opacity = 1; flex = 1; gap = 1.px; align_content = 'start' }; include('/playground/play.madi')");
}

// What it drew stays for the next one, so only what's new has to be done
EMSCRIPTEN_KEEPALIVE void play_run(int is_edited) {
    lk_vm_eval_str(vm,
                   is_edited ? "Play.run(['/playground/languages', '/old.gibo', '/change', '/new.gibo', '/code.madi', "
                               "'/what', 'edited', '/want'])"
                             : "Play.run(['/playground/languages', '/old.gibo', '/change', '/new.gibo', '/code.madi', "
                               "'/what', '', '/want'])");
}

// Cleans up while nobody waits. Otherwise it happens in the middle of a later run, and a tap in a game takes twice as
// long. It starts with the instruction after collect!, so there has to be one
EMSCRIPTEN_KEEPALIVE void play_rest(void) {
    lk_vm_eval_str(vm, "GarbageCollector.collect!; Nil");
}
