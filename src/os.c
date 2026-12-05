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
#include "dma.h"
#include "libmem.h"
#include "loader.h"
#include "mm.h"
#include "sched.h"
#include "timer.h"
#ifdef MM64
#include "mm64.h"
#endif

#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int time_slot;
static int num_cpus;
static atomic_bool loader_done = ATOMIC_VAR_INIT(false);
static atomic_bool execution_failed = ATOMIC_VAR_INIT(false);
static struct krnl_t os;

#ifdef MM_PAGING
static unsigned long memramsz;
static unsigned long memswpsz[PAGING_MAX_MMSWP];
#endif

static struct ld_args {
	char **path;
	unsigned long *start_time;
#ifdef MLQ_SCHED
	unsigned long *prio;
#endif
} ld_processes;
int num_processes;

struct cpu_args {
	struct timer_id_t *timer_id;
	int id;
	struct pcb_t *retired;
};

struct dma_startup {
	pthread_mutex_t lock;
	pthread_cond_t ready;
	bool initialized;
	int result;
};

static void free_pcb(struct pcb_t *proc) {
	if (proc->code != NULL) {
		free(proc->code->text);
		free(proc->code);
	}
	free(proc->page_table);
	free(proc->mm);
	free(proc);
}

/* An unqueued PCB can be cleaned once no DMA request references its frames. */
static int retire_process(struct pcb_t *proc) {
	int result = dma_wait_pid(proc->pid);
	if (result != DMA_OK)
		fprintf(stderr, "DMA for process %u: %s\n", proc->pid, dma_strerror(result));
	if (dma_pending_pid(proc->pid) != 0)
		return -1;
#ifdef MM_PAGING
	if (libkmem_release_regions(proc) != 0) {
		fprintf(stderr, "Cannot release kernel regions for process %u\n", proc->pid);
		return -1;
	}
#endif
#ifdef MM64
	if (proc->mm != NULL && destroy_mm(proc->mm, proc->krnl) != 0) {
		fprintf(stderr, "Cannot destroy address space for process %u\n", proc->pid);
		return -1;
	}
#endif
	free_pcb(proc);
	return 0;
}

static void *cpu_routine(void *args) {
	struct cpu_args *cpu = args;
	struct timer_id_t *timer_id = cpu->timer_id;
	int id = cpu->id;
	int time_left = 0;
	struct pcb_t *proc = NULL;
	while (1) {
		if (proc == NULL) {
			proc = get_proc();
		} else if (proc->pc == proc->code->size) {
			printf("\tCPU %d: Processed %2u has finished\n", id, proc->pid);
			finish_proc(proc);
			if (retire_process(proc) != 0) {
				/* Main can retry after the co-processor has stopped. */
				cpu->retired = proc;
				atomic_store(&execution_failed, true);
				break;
			}
			proc = get_proc();
			time_left = 0;
		} else if (time_left == 0) {
			uint32_t pid = proc->pid;
			if (put_proc(proc) == 0) {
				printf("\tCPU %d: Put process %2u to run queue\n", id, pid);
				proc = get_proc();
			}
		}

		if (proc == NULL && atomic_load(&loader_done)) {
			printf("\tCPU %d stopped\n", id);
			break;
		}
		if (proc == NULL) {
			next_slot(timer_id);
			continue;
		}
		if (time_left == 0) {
			printf("\tCPU %d: Dispatched process %2u\n", id, proc->pid);
			time_left = time_slot;
		}

		uint32_t pc = proc->pc;
		if (run(proc) != 0)
			fprintf(stderr, "CPU %d: process %u instruction %u failed\n",
				id, proc->pid, pc);
		time_left--;
		next_slot(timer_id);
	}
	detach_event(timer_id);
	return NULL;
}

static void *co_processor(void *arg) {
	struct dma_startup *startup = arg;
	int result = dma_engine_init();
	pthread_mutex_lock(&startup->lock);
	startup->result = result;
	startup->initialized = true;
	pthread_cond_signal(&startup->ready);
	pthread_mutex_unlock(&startup->lock);
	if (result == DMA_OK)
		dma_engine_run();
	return NULL;
}

static void *ld_routine(void *arg) {
	struct timer_id_t *timer_id = arg;
	printf("ld_routine\n");
	for (int i = 0; i < num_processes; i++) {
		while (current_time() < ld_processes.start_time[i] &&
		       !atomic_load(&execution_failed))
			next_slot(timer_id);
		if (atomic_load(&execution_failed))
			break;
		struct pcb_t *proc = load(ld_processes.path[i]);
		proc->krnl = &os;
#ifdef MLQ_SCHED
		proc->prio = ld_processes.prio[i];
#endif
#ifdef MM_PAGING
		proc->mm = calloc(1, sizeof(*proc->mm));
		if (proc->mm == NULL || init_mm(proc->mm, proc) != 0) {
			fprintf(stderr, "Cannot initialize address space for process %u\n", proc->pid);
			free_pcb(proc);
			atomic_store(&execution_failed, true);
			break;
		}
#endif
		/* Save log fields before publishing the PCB to a CPU. */
		uint32_t pid = proc->pid;
		int submitted = -1;
		while (!atomic_load(&execution_failed)) {
			submitted = add_proc(proc);
			if (submitted == 0)
				break;
			next_slot(timer_id);
		}
		if (submitted != 0) {
			retire_process(proc);
			break;
		}
#ifdef MLQ_SCHED
		printf("\tLoaded a process at %s, PID: %u PRIO: %lu\n",
			ld_processes.path[i], pid, ld_processes.prio[i]);
#else
		printf("\tLoaded a process at %s, PID: %u\n", ld_processes.path[i], pid);
#endif
		next_slot(timer_id);
	}
	atomic_store(&loader_done, true);
	detach_event(timer_id);
	return NULL;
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
	int sit;
#ifdef MM_FIXED_MEMSZ
	/* We provide here a back compatible with legacy OS simulatiom config file
         * In which, it have no addition config line for Mema, keep only one line
	 * for legacy info 
         *  [time slice] [N = Number of CPU] [M = Number of Processes to be run]
         */
        memramsz  =  0x100000000;
        memswpsz[0] = 0x1000000;
	for(sit = 1; sit < PAGING_MAX_MMSWP; sit++)
		memswpsz[sit] = 0;
#else
	/* Read input config of memory size: MEMRAM and upto 4 MEMSWP (mem swap)
	 * Format: (size=0 result non-used memswap, must have RAM and at least 1 SWAP)
	 *        MEM_RAM_SZ MEM_SWP0_SZ MEM_SWP1_SZ MEM_SWP2_SZ MEM_SWP3_SZ
	*/
	if (fscanf(file, FORMAT_ARG "\n", &memramsz) != 1) {
		fprintf(stderr, "Missing RAM size in configuration '%s'\n", path);
		fclose(file);
		exit(1);
	}
	for(sit = 0; sit < PAGING_MAX_MMSWP; sit++) {
		if (fscanf(file, FORMAT_ARG, &(memswpsz[sit])) != 1) {
			fprintf(stderr, "Missing swap size %d in configuration '%s'\n",
				sit, path);
			fclose(file);
			exit(1);
		}
	}

	fscanf(file, "\n"); /* Final character */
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
		size_t process_path_size = sizeof("input/proc/") + strlen(proc);
		ld_processes.path[i] = malloc(process_path_size);
		if (ld_processes.path[i] == NULL) {
			fprintf(stderr, "Cannot allocate process path\n");
			fclose(file);
			exit(1);
		}
		snprintf(ld_processes.path[i], process_path_size, "input/proc/%s", proc);
	}
	fclose(file);
}

static void free_config(void) {
	for (int i = 0; i < num_processes; i++)
		free(ld_processes.path[i]);
	free(ld_processes.path);
	free(ld_processes.start_time);
#ifdef MLQ_SCHED
	free(ld_processes.prio);
#endif
}

#ifdef MM_PAGING
static int init_os_memory(struct memphy_struct *ram, struct memphy_struct *swap,
                          struct memphy_struct **swap_devices) {
	addr_t ram_size = memramsz;
#ifdef MM64
	const addr_t max_ram = ((addr_t)PAGING_PTE_FPN(PAGING_PTE_FPN_MASK) + 1) *
		PAGING64_PAGESZ;
	if (ram_size > max_ram) {
		fprintf(stderr, "Configured RAM is %llu bytes; using %llu bytes representable by MM64 PTEs\n",
			(unsigned long long)ram_size, (unsigned long long)max_ram);
		ram_size = max_ram;
	}
#endif
	if (ram_size == 0 || init_memphy(ram, ram_size, 1) != 0)
		return -1;

	os.mram = ram;
	os.mswp = swap_devices;
	for (int i = 0; i < PAGING_MAX_MMSWP; i++) {
		if (init_memphy(&swap[i], memswpsz[i], 1) != 0)
			return -1;
		swap_devices[i] = &swap[i];
		if (os.active_mswp == NULL && swap[i].storage != NULL) {
			os.active_mswp = &swap[i];
			os.active_mswp_id = i;
		}
	}

	os.mm = calloc(1, sizeof(*os.mm));
	if (os.mm == NULL)
		return -1;
	if (init_mm(os.mm, NULL) != 0) {
		free(os.mm);
		os.mm = NULL;
		return -1;
	}
#ifdef MM64
	/* The kernel mm owns the directory; this field is a compatibility alias. */
	os.krnl_pgd = os.mm->pgd;
#else
	os.krnl_pgd = calloc(PAGING_MAX_PGN, sizeof(*os.krnl_pgd));
	if (os.krnl_pgd == NULL)
		return -1;
#endif
	return 0;
}

static int dispose_os_memory(struct memphy_struct *ram, struct memphy_struct *swap) {
#ifdef MM64
	if (os.mm != NULL && destroy_mm(os.mm, &os) != 0)
		return -1;
#else
	free(os.krnl_pgd);
#endif
	os.krnl_pgd = NULL;
	free(os.mm);
	os.mm = NULL;
	for (int i = 0; i < PAGING_MAX_MMSWP; i++)
		destroy_memphy(&swap[i]);
	destroy_memphy(ram);
	return 0;
}
#endif

int main(int argc, char *argv[]) {
	if (argc != 2) {
		fprintf(stderr, "Usage: os [path to configure file]\n");
		return 1;
	}
	char path[100];
	if (snprintf(path, sizeof(path), "input/%s", argv[1]) >= (int)sizeof(path)) {
		fprintf(stderr, "Configuration path is too long\n");
		return 1;
	}
	read_config(path);

	pthread_t *cpu = calloc(num_cpus, sizeof(*cpu));
	struct cpu_args *args = calloc(num_cpus, sizeof(*args));
	pthread_t loader, dma;
	int status = 1;
	int started_cpus = 0;
	bool scheduler_initialized = false;
	bool dma_started = false;
	struct dma_startup startup = {
		.lock = PTHREAD_MUTEX_INITIALIZER,
		.ready = PTHREAD_COND_INITIALIZER
	};
#ifdef MM_PAGING
	struct memphy_struct ram = {0};
	struct memphy_struct swap[PAGING_MAX_MMSWP] = {0};
	struct memphy_struct *swap_devices[PAGING_MAX_MMSWP] = {0};
#endif

	if (cpu == NULL || args == NULL) {
		fprintf(stderr, "Cannot allocate OS thread state\n");
		goto shutdown;
	}
#ifdef MM_PAGING
	if (init_os_memory(&ram, swap, swap_devices) != 0) {
		fprintf(stderr, "Cannot initialize OS memory\n");
		goto shutdown;
	}
#endif
	init_scheduler();
	scheduler_initialized = true;

	for (int i = 0; i < num_cpus; i++) {
		args[i].timer_id = attach_event();
		args[i].id = i;
		if (args[i].timer_id == NULL) {
			fprintf(stderr, "Cannot attach CPU %d to the timer\n", i);
			goto shutdown;
		}
	}
	struct timer_id_t *loader_event = attach_event();
	if (loader_event == NULL) {
		fprintf(stderr, "Cannot attach loader to the timer\n");
		goto shutdown;
	}
	if (pthread_create(&dma, NULL, co_processor, &startup) != 0) {
		fprintf(stderr, "Cannot start the DMA worker\n");
		goto shutdown;
	}
	dma_started = true;
	pthread_mutex_lock(&startup.lock);
	while (!startup.initialized)
		pthread_cond_wait(&startup.ready, &startup.lock);
	pthread_mutex_unlock(&startup.lock);
	if (startup.result != DMA_OK) {
		fprintf(stderr, "Cannot initialize the DMA worker\n");
		goto shutdown;
	}
	if (start_timer() != 0) {
		fprintf(stderr, "Cannot start timer\n");
		goto shutdown;
	}

	while (started_cpus < num_cpus &&
	       pthread_create(&cpu[started_cpus], NULL, cpu_routine, &args[started_cpus]) == 0)
		started_cpus++;
	if (started_cpus < num_cpus) {
		fprintf(stderr, "Cannot start CPU %d\n", started_cpus);
		for (int i = started_cpus; i < num_cpus; i++)
			detach_event(args[i].timer_id);
		atomic_store(&loader_done, true);
		detach_event(loader_event);
	} else if (pthread_create(&loader, NULL, ld_routine, loader_event) != 0) {
		fprintf(stderr, "Cannot start loader\n");
		atomic_store(&loader_done, true);
		detach_event(loader_event);
	} else {
		pthread_join(loader, NULL);
		status = 0;
	}
	for (int i = 0; i < started_cpus; i++)
		pthread_join(cpu[i], NULL);

shutdown:
	if (dma_started) {
		dma_engine_stop();
		pthread_join(dma, NULL);
	}
	pthread_cond_destroy(&startup.ready);
	pthread_mutex_destroy(&startup.lock);
	stop_timer();
	if (atomic_load(&execution_failed))
		status = 1;

	/* Recover address spaces held until DMA drained during shutdown. */
	bool reclaimed_all = true;
	for (int i = 0; i < started_cpus; i++)
		if (args[i].retired != NULL && retire_process(args[i].retired) != 0)
			reclaimed_all = false;
	if (scheduler_initialized) {
		struct pcb_t *proc;
		while ((proc = get_proc()) != NULL) {
			finish_proc(proc);
			if (retire_process(proc) != 0)
				reclaimed_all = false;
		}
	}
#ifdef MM_PAGING
	if (!reclaimed_all || dispose_os_memory(&ram, swap) != 0) {
		fprintf(stderr, "Cannot safely reclaim all OS address spaces\n");
		status = 1;
	}
#else
	if (!reclaimed_all)
		status = 1;
#endif
	free(cpu);
	free(args);
	free_config();
	return status;
}



