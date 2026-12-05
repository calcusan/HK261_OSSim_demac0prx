#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "sched.h"

int main(void)
{
	struct krnl_t kernel;
	struct pcb_t high_priority;
	struct pcb_t low_priority;
	memset(&kernel, 0, sizeof(kernel));
	memset(&high_priority, 0, sizeof(high_priority));
	memset(&low_priority, 0, sizeof(low_priority));
	high_priority.pid = 1;
	high_priority.prio = 0;
	high_priority.krnl = &kernel;
	low_priority.pid = 2;
	low_priority.prio = 1;
	low_priority.krnl = &kernel;

	init_scheduler();
	add_proc(&high_priority);
	add_proc(&low_priority);

	for (int i = 0; i < MAX_PRIO; i++) {
		assert(get_proc() == &high_priority);
		put_proc(&high_priority);
	}
	assert(get_proc() == &low_priority);

	puts("test_sched: PASS");
	return 0;
}
