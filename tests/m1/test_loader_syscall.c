#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "loader.h"

int main(void)
{
	struct pcb_t *proc = load("tests/m1/syscall_program.proc");
	assert(proc->code->size == 3);

	assert(proc->code->text[0].arg_0 == 440);
	assert(proc->code->text[0].arg_1 == 1);
	assert(proc->code->text[0].arg_2 == 0);
	assert(proc->code->text[0].arg_3 == 0);

	assert(proc->code->text[1].arg_0 == 17);
	assert(proc->code->text[1].arg_1 == 1);
	assert(proc->code->text[1].arg_2 == 2);
	assert(proc->code->text[1].arg_3 == 3);

	assert(proc->code->text[2].arg_0 == 0);
	assert(proc->code->text[2].arg_1 == 0);
	assert(proc->code->text[2].arg_2 == 0);
	assert(proc->code->text[2].arg_3 == 0);

	free(proc->code->text);
	free(proc->code);
	free(proc->page_table);
	free(proc);
	puts("test_loader_syscall: PASS");
	return 0;
}
