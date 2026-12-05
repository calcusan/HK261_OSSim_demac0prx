#ifndef SCHED_H
#define SCHED_H

#include "common.h"

#ifdef __cplusplus
extern "C" {
#endif

#ifndef MLQ_SCHED
#define MLQ_SCHED
#endif

#define MAX_PRIO 140

int queue_empty(void);

void init_scheduler(void);
void finish_scheduler(void);

/* Get the next process from ready queue */
struct pcb_t * get_proc(void);

/* Requeue the CPU's process; it remains running on failure. */
int put_proc(struct pcb_t *proc);

/* Publish a new process to the ready queue. */
int add_proc(struct pcb_t *proc);

/* Remove the current CPU's process before destroying it. */
void finish_proc(struct pcb_t *proc);

/* Borrow the current CPU's running PCB until it yields or finishes. */
struct pcb_t *find_running_proc(struct krnl_t *krnl, uint32_t pid);

#ifdef __cplusplus
}
#endif

#endif
