#include "lib.h"

#include "greatest.h"

// Programs that keep Madi running, like the page of the tracker, run code from C over and over
static size_t count_after(madi_vm_t *vm, const char *code, int times) {
    for (int i = 0; i < times; i++)
        madi_vm_eval_str(vm, code);

    // Otherwise it leaves out the code
    vm->gc->is_full = true;
    madi_gc_collect(vm->gc);
    return madi_gc_count(vm->gc);
}

TEST eval_leaves_nothing(const char *code) {
    madi_vm_t *vm = madi_vm_new();
    madi_scope_t *scope = vm->current_scope;

    madi_gc_resume(vm->gc);
    size_t before = count_after(vm, code, 3);
    size_t after = count_after(vm, code, 50);

    ASSERT_EQ(scope, vm->current_scope);
    ASSERT_EQ(before, after);
    madi_vm_free(vm);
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
