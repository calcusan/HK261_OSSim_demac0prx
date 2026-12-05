#include <assert.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include "sched.h"

static struct krnl_t *stress_kernel;
static struct pcb_t *stress_procs[2];
static atomic_bool lookup_done = ATOMIC_VAR_INIT(false);

static void *schedule_stress(void *arg)
{
	(void)arg;
	for (int i = 0; i < 10000; i++) {
		struct pcb_t *proc = get_proc();
		if (proc != NULL)
			put_proc(proc);
	}
	return NULL;
}

static void *lookup_stress(void *arg)
{
	(void)arg;
	while (!atomic_load(&lookup_done)) {
		for (int i = 0; i < 2; i++) {
			struct pcb_t *proc = get_running_proc(stress_kernel,
				stress_procs[i]->pid);
			assert(proc == NULL || proc == stress_procs[i]);
			release_running_proc(proc);
		}
	}
	return NULL;
}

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
		struct pcb_t *proc = get_proc();
		assert(proc == &high_priority);
		if (i == 0) {
			struct pcb_t *lookup = get_running_proc(&kernel, proc->pid);
			assert(lookup == proc);
			release_running_proc(lookup);
		}
		put_proc(proc);
	}
	assert(get_proc() == &low_priority);

	put_proc(&low_priority);
	stress_kernel = &kernel;
	stress_procs[0] = &high_priority;
	stress_procs[1] = &low_priority;

	pthread_t schedulers[2];
	pthread_t lookup_thread;
	assert(pthread_create(&lookup_thread, NULL, lookup_stress, NULL) == 0);
	for (int i = 0; i < 2; i++)
		assert(pthread_create(&schedulers[i], NULL, schedule_stress, NULL) == 0);
	for (int i = 0; i < 2; i++)
		assert(pthread_join(schedulers[i], NULL) == 0);

	for (int i = 0; i < 2; i++) {
		struct pcb_t *proc = get_proc();
		assert(proc != NULL);
		remove_running_proc(proc);
	}
	assert(get_proc() == NULL);
	atomic_store(&lookup_done, true);
	assert(pthread_join(lookup_thread, NULL) == 0);

	puts("test_sched: PASS");
	return 0;
}
