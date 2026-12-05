/*
 * Copyright (C) 2026 pdnguyen of HCMC University of Technology VNU-HCM
 *
 * demacOprx release
 * Source Code License Grant: The authors hereby grant to Licensee
 * personal permission to use and modify the Licensed Source Code
 * for the sole purpose of studying while attending the course CO2018.
 *
 * System OS module
 */
#include "cpu.h"
#include "timer.h"
#include "sched.h"
#include "queue.h"
#include "loader.h"
#include "mm.h"
#ifdef MM64
#include "mm64.h"
#endif

#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdatomic.h>

#include "sysbus.h"
#include "dpi_rtl.h"
#include "dma.h"

static int time_slot;
static int num_cpus;
static atomic_bool loader_done = ATOMIC_VAR_INIT(false);
static struct krnl_t os;

#ifdef MM_PAGING
static unsigned long memramsz;
static unsigned long memswpsz[PAGING_MAX_MMSWP];
#define LEGACY_MEMRAM_SIZE (256UL * 1024UL * 1024UL)
#define LEGACY_MEMSWP_SIZE (16UL * 1024UL * 1024UL)

static void set_default_mem_sizes(void) {
	memramsz = LEGACY_MEMRAM_SIZE;
	memswpsz[0] = LEGACY_MEMSWP_SIZE;
	for (int i = 1; i < PAGING_MAX_MMSWP; i++)
		memswpsz[i] = 0;
}

struct mmpaging_ld_args {
	/* A dispatched argument struct to compact many-fields passing to loader */
	int vmemsz;
	struct memphy_struct *mram;
	struct memphy_struct **mswp;
	struct memphy_struct *active_mswp;
	int active_mswp_id;
	struct timer_id_t  *timer_id;
};
#endif

static struct ld_args{
	char ** path;
	unsigned long * start_time;
#ifdef MLQ_SCHED
	unsigned long * prio;
#endif
} ld_processes;
int num_processes;

struct cpu_args {
	struct timer_id_t * timer_id;
	int id;
};

static void * cpu_routine(void * args) {
	struct timer_id_t * timer_id = ((struct cpu_args*)args)->timer_id;
	int id = ((struct cpu_args*)args)->id;
	/* Check for new process in ready queue */
	int time_left = 0;
	struct pcb_t * proc = NULL;
	while (1) {
		/* Check the status of current process */
		if (proc == NULL) {
			/* No process is running, the we load new process from
		 	* ready queue */
			proc = get_proc();
		}else if (proc->pc == proc->code->size) {
			/* The porcess has finish it job */
			printf("\tCPU %d: Processed %2d has finished\n",
				id ,proc->pid);
			remove_running_proc(proc);
			if (proc->code != NULL) {
				free(proc->code->text);
				free(proc->code);
			}
			dma_wait_pid(proc->pid);	/* no DMA may still target its memory */
			free(proc->page_table);
			free(proc);
			proc = get_proc();
			time_left = 0;
		}else if (time_left == 0) {
			/* The process has done its job in current time slot */
			printf("\tCPU %d: Put process %2d to run queue\n",
				id, proc->pid);
			put_proc(proc);
			proc = get_proc();
		}
		
		/* Recheck process status after loading new process */
		if (proc == NULL && atomic_load(&loader_done)) {
			/* No process to run, exit */
			printf("\tCPU %d stopped\n", id);
			break;
		}else if (proc == NULL) {
			/* There may be new processes to run in
			 * next time slots, just skip current slot */
			next_slot(timer_id);
			continue;
		}else if (time_left == 0) {
			printf("\tCPU %d: Dispatched process %2d\n",
				id, proc->pid);
			time_left = time_slot;
		}
		
		/* Run current process */
		run(proc);
		time_left--;
		next_slot(timer_id);
	}
	detach_event(timer_id);
	pthread_exit(NULL);
}


static void * co_processor(void *arg) {
    (void)arg;
    /* M5 DMA engine: init the Verilator RTL, then serve DMA requests
     * asynchronously until dma_engine_stop(); cleans up the RTL on exit */
    dma_engine_run();
    return NULL;
}

static void * ld_routine(void * args) {
#ifdef MM_PAGING
	struct memphy_struct* mram = ((struct mmpaging_ld_args *)args)->mram;
	struct memphy_struct** mswp = ((struct mmpaging_ld_args *)args)->mswp;
	struct memphy_struct* active_mswp = ((struct mmpaging_ld_args *)args)->active_mswp;
	struct timer_id_t * timer_id = ((struct mmpaging_ld_args *)args)->timer_id;
#else
	struct timer_id_t * timer_id = (struct timer_id_t*)args;
#endif
	int i = 0;
  /* TODO init kernel page table directory */
#ifdef MM64
	os.krnl_pgd = (addr_t*)malloc(PAGING64_MAX_PGN * sizeof(addr_t));
	os.krnl_p4d = NULL;
	os.krnl_pud = NULL;
	os.krnl_pmd = NULL;
	os.krnl_pt = NULL;
#else
	os.krnl_pgd = (uint32_t*)malloc(PAGING_MAX_PGN * sizeof(uint32_t));
#endif
	i=0;
	printf("ld_routine\n");
	os.mram = mram;
	os.mswp = mswp;
	os.active_mswp = active_mswp;
	os.mm = (struct mm_struct*)malloc(sizeof(struct mm_struct));
	init_mm(os.mm, NULL);
	while (i < num_processes) {
		struct pcb_t * proc = load(ld_processes.path[i]);
		proc->krnl = &os;

#ifdef MLQ_SCHED
	proc->prio = ld_processes.prio[i];
#endif
	while (current_time() < ld_processes.start_time[i]) {
		next_slot(timer_id);
	}
#ifdef MM_PAGING
	proc->mm = (struct mm_struct*)malloc(sizeof(struct mm_struct));
	init_mm(proc->mm, proc);
#endif
		printf("\tLoaded a process at %s, PID: %d PRIO: %ld\n",
			ld_processes.path[i], proc->pid, ld_processes.prio[i]);
		add_proc(proc);
		free(ld_processes.path[i]);
		i++;
		next_slot(timer_id);
	}
	free(ld_processes.path);
	free(ld_processes.start_time);
	atomic_store(&loader_done, true);
	detach_event(timer_id);
	pthread_exit(NULL);
}

static void read_config(const char * path) {
	FILE * file;
	if ((file = fopen(path, "r")) == NULL) {
		printf("Cannot find configure file at %s\n", path);
		exit(1);
	}
	if (fscanf(file, "%d %d %d\n", &time_slot, &num_cpus, &num_processes) != 3) {
		fprintf(stderr, "Malformed configuration header: '%s'\n", path);
		fclose(file);
		exit(1);
	}
	if (time_slot <= 0 || num_cpus <= 0 || num_processes <= 0) {
		fprintf(stderr,
			"Invalid configuration: time_slot=%d num_cpus=%d num_processes=%d\n",
			time_slot, num_cpus, num_processes);
		fclose(file);
		exit(1);
	}
	ld_processes.path = (char**)malloc(sizeof(char*) * num_processes);
	ld_processes.start_time = (unsigned long*)
		malloc(sizeof(unsigned long) * num_processes);
	if (ld_processes.path == NULL || ld_processes.start_time == NULL) {
		fprintf(stderr, "Cannot allocate process configuration arrays\n");
		fclose(file);
		exit(1);
	}
#ifdef MM_PAGING
#ifdef MM_FIXED_MEMSZ
	/* We provide here a back compatible with legacy OS simulatiom config file
         * In which, it have no addition config line for Mema, keep only one line
	 * for legacy info 
         *  [time slice] [N = Number of CPU] [M = Number of Processes to be run]
         */
	set_default_mem_sizes();
#else
	int sit;
	/* Read input config of memory size: MEMRAM and upto 4 MEMSWP (mem swap)
	 * Format: (size=0 result non-used memswap, must have RAM and at least 1 SWAP)
	 *        MEM_RAM_SZ MEM_SWP0_SZ MEM_SWP1_SZ MEM_SWP2_SZ MEM_SWP3_SZ
	*/
	long memory_line_pos = ftell(file);
	char memory_line[256];
	char trailing;
	unsigned long sizes[PAGING_MAX_MMSWP + 1];
	int parsed = 0;
	if (memory_line_pos < 0) {
		fprintf(stderr, "Cannot read configuration position in '%s'\n", path);
		fclose(file);
		exit(1);
	}
	if (fgets(memory_line, sizeof(memory_line), file) != NULL) {
		parsed = sscanf(memory_line,
			FORMAT_ARG " " FORMAT_ARG " " FORMAT_ARG " " FORMAT_ARG " "
			FORMAT_ARG " %c",
			&sizes[0], &sizes[1], &sizes[2], &sizes[3], &sizes[4],
			&trailing);
	}
	if (parsed == PAGING_MAX_MMSWP + 1) {
		memramsz = sizes[0];
		for (sit = 0; sit < PAGING_MAX_MMSWP; sit++)
			memswpsz[sit] = sizes[sit + 1];
	} else {
		set_default_mem_sizes();
		if (fseek(file, memory_line_pos, SEEK_SET) != 0) {
			fprintf(stderr, "Cannot rewind legacy configuration '%s'\n", path);
			fclose(file);
			exit(1);
		}
	}
#endif
#endif

#ifdef MLQ_SCHED
	ld_processes.prio = (unsigned long*)
		malloc(sizeof(unsigned long) * num_processes);
	if (ld_processes.prio == NULL) {
		fprintf(stderr, "Cannot allocate priority array\n");
		fclose(file);
		exit(1);
	}
#endif
	int i;
	for (i = 0; i < num_processes; i++) {
		ld_processes.path[i] = (char*)malloc(sizeof(char) * 100);
		if (ld_processes.path[i] == NULL) {
			fprintf(stderr, "Cannot allocate process path array\n");
			fclose(file);
			exit(1);
		}
		ld_processes.path[i][0] = '\0';
		strcat(ld_processes.path[i], "input/proc/");
		char proc[100];
#ifdef MLQ_SCHED
		if (fscanf(file, "%lu %99s %lu\n",
				&ld_processes.start_time[i], proc,
				&ld_processes.prio[i]) != 3 ||
			ld_processes.prio[i] >= MAX_PRIO) {
			fprintf(stderr, "Invalid process entry %d in '%s'\n", i, path);
			fclose(file);
			exit(1);
		}
#else
		if (fscanf(file, "%lu %99s\n",
				&ld_processes.start_time[i], proc) != 2) {
			fprintf(stderr, "Invalid process entry %d in '%s'\n", i, path);
			fclose(file);
			exit(1);
		}
#endif
		strcat(ld_processes.path[i], proc);
	}
	fclose(file);
}

int main(int argc, char * argv[]) {
	/* Read config */
	if (argc != 2) {
		printf("Usage: os [path to configure file]\n");
		return 1;
	}
	char path[100];
	path[0] = '\0';
	strcat(path, "input/");
	strcat(path, argv[1]);
	read_config(path);

	pthread_t * cpu = (pthread_t*)malloc(num_cpus * sizeof(pthread_t));
	pthread_t * dma = (pthread_t*)malloc(sizeof(pthread_t));
	struct cpu_args * args =
		(struct cpu_args*)malloc(sizeof(struct cpu_args) * num_cpus);
	if (cpu == NULL || dma == NULL || args == NULL) {
		fprintf(stderr, "Cannot allocate OS thread state\n");
		return 1;
	}
	pthread_t ld;
	
	/* Init timer */
	int i;
	for (i = 0; i < num_cpus; i++) {
		args[i].timer_id = attach_event();
		args[i].id = i;
	}
	struct timer_id_t * ld_event = attach_event();
	start_timer();

#ifdef MM_PAGING
	/* Init all MEMPHY include 1 MEMRAM and n of MEMSWP */
	int rdmflag = 1; /* By default memphy is RANDOM ACCESS MEMORY */

	struct memphy_struct mram;
	struct memphy_struct mswp[PAGING_MAX_MMSWP];

	/* Create MEM RAM */
	init_memphy(&mram, memramsz, rdmflag);

        /* Create all MEM SWAP */ 
	int sit;
	for(sit = 0; sit < PAGING_MAX_MMSWP; sit++)
	       init_memphy(&mswp[sit], memswpsz[sit], rdmflag);

	/* In Paging mode, it needs passing the system mem to each PCB through loader*/
	struct mmpaging_ld_args *mm_ld_args = (struct mmpaging_ld_args*)malloc(sizeof(struct mmpaging_ld_args));

	mm_ld_args->timer_id = ld_event;
	mm_ld_args->mram = (struct memphy_struct *) &mram;
	mm_ld_args->mswp = (struct memphy_struct**) &mswp;
	mm_ld_args->active_mswp = (struct memphy_struct *) &mswp[0];
        mm_ld_args->active_mswp_id = 0;


#endif

	/* Init scheduler */
	init_scheduler();

	/* Run CPU and loader */
#ifdef MM_PAGING
	pthread_create(&ld, NULL, ld_routine, (void*)mm_ld_args);
#else
	pthread_create(&ld, NULL, ld_routine, (void*)ld_event);
#endif
	for (i = 0; i < num_cpus; i++) {
		pthread_create(&cpu[i], NULL,
			cpu_routine, (void*)&args[i]);
	}

	/* Run co-processor */
	pthread_create(dma, NULL, co_processor, NULL);

	/* Wait for CPU and loader finishing */
	for (i = 0; i < num_cpus; i++) {
		pthread_join(cpu[i], NULL);
	}
	pthread_join(ld, NULL);
	dma_engine_stop();	/* finish queued DMA, cleanup RTL, close rtl_trace.vcd */
	pthread_join(*dma, NULL);
	free(cpu);
	free(dma);
	free(args);

	/* Stop timer */
	stop_timer();

	return 0;

}



