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
static pthread_cond_t proc_refs_released = PTHREAD_COND_INITIALIZER;

static struct queue_t running_list;
#ifdef MLQ_SCHED
static struct queue_t mlq_ready_queue[MAX_PRIO];
static int slot[MAX_PRIO];
static int current_prio;
#endif

int queue_empty(void) {
	int result = 1;

	pthread_mutex_lock(&queue_lock);
#ifdef MLQ_SCHED
	unsigned long prio;
	for (prio = 0; prio < MAX_PRIO; prio++)
		if (!empty(&mlq_ready_queue[prio])) {
			result = 0;
			break;
		}
#endif
	if (result && (!empty(&ready_queue) || !empty(&run_queue)))
		result = 0;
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
}

struct pcb_t *get_running_proc(struct krnl_t *krnl, uint32_t pid)
{
	struct pcb_t *proc = NULL;

	if (krnl == NULL)
		return NULL;

	pthread_mutex_lock(&queue_lock);
	struct queue_t *rl = krnl->running_list;
	if (rl != NULL) {
		for (int i = 0; i < rl->size; i++) {
			if (rl->proc[i] != NULL && rl->proc[i]->pid == pid) {
				proc = rl->proc[i];
				proc->syscall_refs++;
				break;
			}
		}
	}
	pthread_mutex_unlock(&queue_lock);
	return proc;
}

void release_running_proc(struct pcb_t *proc)
{
	if (proc == NULL)
		return;

	pthread_mutex_lock(&queue_lock);
	if (proc->syscall_refs == 0) {
		fprintf(stderr, "Process reference underflow for PID %u\n", proc->pid);
		abort();
	}
	proc->syscall_refs--;
	if (proc->syscall_refs == 0)
		pthread_cond_broadcast(&proc_refs_released);
	pthread_mutex_unlock(&queue_lock);
}

void remove_running_proc(struct pcb_t *proc)
{
	if (proc == NULL)
		return;

	pthread_mutex_lock(&queue_lock);
	if (proc->krnl != NULL && proc->krnl->running_list != NULL)
		purgequeue(proc->krnl->running_list, proc);
	while (proc->syscall_refs != 0)
		pthread_cond_wait(&proc_refs_released, &queue_lock);
	pthread_mutex_unlock(&queue_lock);
}

#ifdef MLQ_SCHED
/* 
 *  Stateful design for routine calling
 *  based on the priority and our MLQ policy
 *  We implement stateful here using transition technique
 *  State representation   prio = 0 .. MAX_PRIO, curr_slot = 0..(MAX_PRIO - prio)
 */
struct pcb_t * get_mlq_proc(void) {
	struct pcb_t * proc = NULL;

	pthread_mutex_lock(&queue_lock);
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
	if (proc != NULL)
		enqueue(&running_list, proc);
	pthread_mutex_unlock(&queue_lock);
	return proc;	
}

void put_mlq_proc(struct pcb_t * proc) {
	pthread_mutex_lock(&queue_lock);
	proc->krnl->ready_queue = &ready_queue;
	proc->krnl->mlq_ready_queue = mlq_ready_queue;
	proc->krnl->running_list = &running_list;
	purgequeue(&running_list, proc);
	if (proc->prio >= MAX_PRIO)
		proc->prio = MAX_PRIO - 1;
	enqueue(&mlq_ready_queue[proc->prio], proc);
	pthread_mutex_unlock(&queue_lock);
}

void add_mlq_proc(struct pcb_t * proc) {
	pthread_mutex_lock(&queue_lock);
	proc->krnl->ready_queue = &ready_queue;
	proc->krnl->mlq_ready_queue = mlq_ready_queue;
	proc->krnl->running_list = &running_list;
	proc->syscall_refs = 0;
	if (proc->prio >= MAX_PRIO)
		proc->prio = MAX_PRIO - 1;
	enqueue(&mlq_ready_queue[proc->prio], proc);
	pthread_mutex_unlock(&queue_lock);	
}

struct pcb_t * get_proc(void) {
	return get_mlq_proc();
}

void put_proc(struct pcb_t * proc) {
	return put_mlq_proc(proc);
}

void add_proc(struct pcb_t * proc) {
	return add_mlq_proc(proc);
}
#else
struct pcb_t * get_proc(void) {
	struct pcb_t * proc = NULL;

	pthread_mutex_lock(&queue_lock);
	proc = dequeue(&ready_queue);
	if (proc != NULL)
		enqueue(&running_list, proc);
	pthread_mutex_unlock(&queue_lock);

	return proc;
}

void put_proc(struct pcb_t * proc) {
	pthread_mutex_lock(&queue_lock);
	proc->krnl->ready_queue = &ready_queue;
	proc->krnl->running_list = &running_list;
	purgequeue(&running_list, proc);
	enqueue(&ready_queue, proc);
	pthread_mutex_unlock(&queue_lock);
}

void add_proc(struct pcb_t * proc) {
	pthread_mutex_lock(&queue_lock);
	proc->krnl->ready_queue = &ready_queue;
	proc->krnl->running_list = &running_list;
	proc->syscall_refs = 0;
	enqueue(&ready_queue, proc);
	pthread_mutex_unlock(&queue_lock);	
}
#endif


