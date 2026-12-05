/*
 * Copyright (C) 2026 pdnguyen of HCMC University of Technology VNU-HCM
 */

/* LamiaAtrium release
 * Source Code License Grant: The authors hereby grant to Licensee
 * personal permission to use and modify the Licensed Source Code
 * for the sole purpose of studying while attending the course CO2018.
 */

#include "queue.h"
#include "sched.h"
#include <pthread.h>

#include <stdlib.h>
#include <stdio.h>
static struct queue_t ready_queue;
static struct queue_t run_queue;
static pthread_mutex_t queue_lock = PTHREAD_MUTEX_INITIALIZER;

static struct queue_t running_list;
static _Thread_local struct pcb_t *running_proc;
#ifdef MLQ_SCHED
static struct queue_t mlq_ready_queue[MAX_PRIO];
static int slot[MAX_PRIO];
static int current_prio;
#endif

int queue_empty(void) {
	int result = 1;
	pthread_mutex_lock(&queue_lock);
#ifdef MLQ_SCHED
	for (int prio = 0; prio < MAX_PRIO; prio++) {
		if (!empty(&mlq_ready_queue[prio])) {
			result = 0;
			break;
		}
	}
#endif
	result = result && empty(&ready_queue) && empty(&run_queue);
	pthread_mutex_unlock(&queue_lock);
	return result;
}

void init_scheduler(void) {
#ifdef MLQ_SCHED
    int i ;

	for (i = 0; i < MAX_PRIO; i ++) {
		mlq_ready_queue[i].size = 0;
		slot[i] = MAX_PRIO - i; 
	}
	current_prio = 0;
#endif
	ready_queue.size = 0;
	run_queue.size = 0;
	running_list.size = 0;
	running_proc = NULL;
}

#ifdef MLQ_SCHED
/* 
 *  Stateful design for routine calling
 *  based on the priority and our MLQ policy
 *  We implement stateful here using transition technique
 *  State representation   prio = 0 .. MAX_PRIO, curr_slot = 0..(MAX_PRIO - prio)
 */
static struct pcb_t *get_mlq_proc(void) {
	struct pcb_t * proc = NULL;

	for (int checked = 0; checked < MAX_PRIO; checked++) {
		int prio = current_prio;
		if (empty(&mlq_ready_queue[prio])) {
			slot[prio] = MAX_PRIO - prio;
			current_prio = (current_prio + 1) % MAX_PRIO;
			continue;
		}
		proc = dequeue(&mlq_ready_queue[prio]);
		slot[prio]--;
		if (slot[prio] == 0) {
			slot[prio] = MAX_PRIO - prio;
			current_prio = (current_prio + 1) % MAX_PRIO;
		}
		break;
	}
	return proc;
}
#endif

static struct queue_t *ready_queue_for(struct pcb_t *proc) {
#ifdef MLQ_SCHED
	if (proc->prio >= MAX_PRIO)
		proc->prio = MAX_PRIO - 1;
	return &mlq_ready_queue[proc->prio];
#else
	(void)proc;
	return &ready_queue;
#endif
}

struct pcb_t *get_proc(void) {
	struct pcb_t *proc = NULL;
	pthread_mutex_lock(&queue_lock);
	if (running_proc == NULL && running_list.size < MAX_QUEUE_SIZE) {
#ifdef MLQ_SCHED
		proc = get_mlq_proc();
#else
		proc = dequeue(&ready_queue);
#endif
		if (proc != NULL) {
			enqueue(&running_list, proc);
			running_proc = proc;
		}
	}
	pthread_mutex_unlock(&queue_lock);
	return proc;
}

int put_proc(struct pcb_t *proc) {
	if (proc == NULL || running_proc != proc)
		return -1;
	pthread_mutex_lock(&queue_lock);
	struct queue_t *queue = ready_queue_for(proc);
	int result = -1;
	if (queue->size < MAX_QUEUE_SIZE) {
		purgequeue(&running_list, proc);
		enqueue(queue, proc);
		running_proc = NULL;
		result = 0;
	}
	pthread_mutex_unlock(&queue_lock);
	return result;
}

int add_proc(struct pcb_t *proc) {
	if (proc == NULL || proc->krnl == NULL)
		return -1;
	pthread_mutex_lock(&queue_lock);
	struct queue_t *queue = ready_queue_for(proc);
	if (queue->size == MAX_QUEUE_SIZE) {
		pthread_mutex_unlock(&queue_lock);
		return -1;
	}
	proc->krnl->ready_queue = &ready_queue;
	proc->krnl->running_list = &running_list;
#ifdef MLQ_SCHED
	proc->krnl->mlq_ready_queue = mlq_ready_queue;
#endif
	enqueue(queue, proc);
	pthread_mutex_unlock(&queue_lock);
	return 0;
}

void finish_proc(struct pcb_t *proc) {
	if (proc == NULL || running_proc != proc)
		return;
	pthread_mutex_lock(&queue_lock);
	purgequeue(&running_list, proc);
	running_proc = NULL;
	pthread_mutex_unlock(&queue_lock);
}

struct pcb_t *find_running_proc(struct krnl_t *krnl, uint32_t pid) {
	struct pcb_t *proc = running_proc;
	if (proc == NULL || proc->krnl != krnl || proc->pid != pid)
		return NULL;
	return proc;
}


