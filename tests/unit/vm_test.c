#include "lib.h"

#include "greatest.h"

// Programs that keep Link running, like the page of the tracker, run code from C over and over
static int count_after(lk_vm_t *vm, const char *code, int times) {
    for (int i = 0; i < times; i++)
        lk_vm_eval_str(vm, code);

    lk_gc_sweep(vm->gc);
    return lk_objgroup_size(vm->gc->unused);
}

TEST eval_leaves_nothing(const char *code) {
    lk_vm_t *vm = lk_vm_new();
    lk_scope_t *scope = vm->currscope;

    lk_gc_resume(vm->gc);
    int before = count_after(vm, code, 3);
    int after = count_after(vm, code, 50);

    ASSERT_EQ(scope, vm->currscope);
    ASSERT_EQ(before, after);
    lk_vm_free(vm);
    PASS();
}

GREATEST_MAIN_DEFS();

int main(int argc, char **argv) {
    GREATEST_MAIN_BEGIN();
    RUN_TESTp(eval_leaves_nothing, "x := 5; x + 1");
    RUN_TESTp(eval_leaves_nothing, "f := { n | [n] }; f(1)");
    RUN_TESTp(eval_leaves_nothing, "rescue({ e | 1 }); raise('x')");
    RUN_TESTp(eval_leaves_nothing, "rescue({ e | 1 }); f := { | [1, raise('x')] }; f()");
    GREATEST_MAIN_END();
}
