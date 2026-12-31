// Lets a page keep Madi running, since main() ends when its script does. The tracker calls live_start() once, and then
// live_send() after writing a command for live.madi to /in. The playground calls play_start() once, and then play_run()
// after writing the files that play.madi reads, and play_rest() after showing the answer
#include "lib.h"
#include <emscripten.h>

static madi_vm_t *vm;

static void start(const char *code) {
    vm = madi_vm_new();

    madi_list_t *paths = madi_list_new(vm);

    vec_ptr_insert(MADI_SEQ_DATA(paths), 0, madi_str_new_from_cstr(vm, "/stdlib"));
    madi_obj_set_by_cstr(MADI_OBJ(vm->t_dl), "paths", MADI_OBJ(paths));
    madi_vm_eval_basics(vm, "/stdlib/init.madi");
    madi_gc_resume(vm->gc);
    madi_vm_eval_str(vm, code);
}

EMSCRIPTEN_KEEPALIVE void live_start(void) {
    start("Global.App := use('/playground/live') { Mirror = Mirror } .Live('/playground', '/saved')");
}

EMSCRIPTEN_KEEPALIVE void live_send(void) {
    madi_vm_eval_str(vm, "App.send('/in')");
}

// For the other Madi that a page has, which only checks what's being edited
EMSCRIPTEN_KEEPALIVE void check_start(void) {
    start("needs(HTML, Check); Global.App := use('/playground/warnings').Warnings('/playground/languages')");
}

EMSCRIPTEN_KEEPALIVE void check_run(void) {
    madi_vm_eval_str(vm, "App.of('/code.madi', Replay.read_file('/program').trim)");
}

// HTML takes longer to load than most programs take to run, and so does reading the rules of a property for the first
// time. So this uses the ones that a page is likely to have
EMSCRIPTEN_KEEPALIVE void play_start(void) {
    start("needs(HTML, CSS, Language); CSS.inline { background = hsl(0, 0.percent, 0.percent); color = 'white'; "
          "border = [1.px, 'solid', 'white']; border_radius = 1.px; padding = 1.px; margin = 1.px; font_size = 1.px; "
          "opacity = 1; flex = 1; gap = 1.px; align_content = 'start' }; "
          "Global.Play := use('/playground/play') { Mirror = Mirror } .Play");
}

// What it drew stays for the next one, so only what's new has to be done
EMSCRIPTEN_KEEPALIVE void play_run(int is_edited) {
    madi_vm_eval_str(vm,
                     is_edited
                         ? "Play.run(['/playground/languages', '/old.gibo', '/change', '/new.gibo', '/code.madi', "
                           "'/what', 'edited', '/want', '/example'])"
                         : "Play.run(['/playground/languages', '/old.gibo', '/change', '/new.gibo', '/code.madi', "
                           "'/what', '', '/want', '/example'])");
}

// Cleans up while nobody waits. Otherwise it happens in the middle of a later run, and a tap in a game takes twice as
// long. It starts with the instruction after collect!, so there has to be one
EMSCRIPTEN_KEEPALIVE void play_rest(void) {
    madi_vm_eval_str(vm, "GarbageCollector.collect!; Nil");
}
