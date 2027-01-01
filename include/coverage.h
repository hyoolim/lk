#ifndef MADI_COVERAGE_H
#define MADI_COVERAGE_H
#include "types.h"

// type
struct madi_coverage;

// ext map
void madi_coverage_lib_init(madi_vm_t *vm);

// new
void madi_coverage_open(madi_vm_t *vm);
void madi_coverage_close(madi_vm_t *vm);

// info
uint64_t madi_coverage_hash_text(const madi_str_t *text);

// update
void madi_coverage_place(madi_parser_t *parser, madi_instr_t *instr, int at);
void madi_coverage_add_statement(madi_vm_t *vm, madi_instr_t *instr);
void madi_coverage_add_fields(madi_vm_t *vm, madi_instr_t *first);
void madi_coverage_add_answer(madi_vm_t *vm, madi_instr_t *msg, bool is_yes);
void madi_coverage_add_call(madi_vm_t *vm, madi_instr_t *msg, madi_obj_t *recv, madi_scope_t *args);
#endif
