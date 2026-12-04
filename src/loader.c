
#include "loader.h"
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t avail_pid = 1;

static int parse_syscall_args(char *buf, struct inst_t *ins) {
	arg_t *args[] = {
		&ins->arg_0,
		&ins->arg_1,
		&ins->arg_2,
		&ins->arg_3
	};
	char *cursor = buf;
	int count = 0;

	while (*cursor != '\0') {
		while (isspace((unsigned char)*cursor))
			cursor++;
		if (*cursor == '\0')
			break;
		if (count == 4)
			return -1;

		char *end;
		errno = 0;
		unsigned long long value = strtoull(cursor, &end, 10);
		if (end == cursor || errno == ERANGE)
			return -1;
		*args[count++] = (arg_t)value;
		cursor = end;
	}

	return count > 0 ? 0 : -1;
}

#define OPT_CALC	"calc"
#define OPT_ALLOC	"alloc"
#define OPT_FREE	"free"
#define OPT_READ	"read"
#define OPT_WRITE	"write"
#define OPT_SYSCALL	"syscall"
#define OPT_KMALLOC	            "kmalloc"
#define OPT_DMA_MEMCPY	        "dma_memcpy"
#define OPT_COPY_FROM_USER	    "copy_from_user"
#define OPT_COPY_TO_USER	    "copy_to_user"

static enum ins_opcode_t get_opcode(char * opt) {
	if (!strcmp(opt, OPT_CALC)) {
		return CALC;
	}else if (!strcmp(opt, OPT_ALLOC)) {
		return ALLOC;
	}else if (!strcmp(opt, OPT_FREE)) {
		return FREE;
	}else if (!strcmp(opt, OPT_READ)) {
		return READ;
	}else if (!strcmp(opt, OPT_WRITE)) {
		return WRITE;
	}else if (!strcmp(opt, OPT_KMALLOC)) {
		return KMALLOC;
	}else if (!strcmp(opt, OPT_COPY_FROM_USER)) {
		return COPY_FROM_USER;
	}else if (!strcmp(opt, OPT_COPY_TO_USER)) {
		return COPY_TO_USER;
	}else if (!strcmp(opt, OPT_DMA_MEMCPY)) {
		return DMA_MEMCPY;
	}else if (!strcmp(opt, OPT_SYSCALL)) {
		return SYSCALL;
	}else{
		printf("get_opcode return Opcode: %s\n", opt);
		exit(1);
	}
}

struct pcb_t * load(const char * path) {
	/* Create new PCB for the new process */
	struct pcb_t * proc = (struct pcb_t * )malloc(sizeof(struct pcb_t));
	if (proc == NULL) {
		fprintf(stderr, "Cannot allocate PCB\n");
		exit(1);
	}
	memset(proc, 0, sizeof(struct pcb_t));
	proc->pid = avail_pid;
	avail_pid++;
	proc->page_table =
		(struct page_table_t*)malloc(sizeof(struct page_table_t));
	if (proc->page_table == NULL) {
		fprintf(stderr, "Cannot allocate page table\n");
		free(proc);
		exit(1);
	}
	memset(proc->page_table, 0, sizeof(struct page_table_t));
	proc->bp = PAGE_SIZE;
	proc->pc = 0;

	/* Read process code from file */
	FILE * file;
	if ((file = fopen(path, "r")) == NULL) {
		printf("Cannot find process description at '%s'\n", path);
		exit(1);		
	}
	snprintf(proc->path, sizeof(proc->path), "%s", path);
	char opcode[32];
	proc->code = (struct code_seg_t*)malloc(sizeof(struct code_seg_t));
	if (proc->code == NULL) {
		fprintf(stderr, "Cannot allocate code segment\n");
		fclose(file);
		exit(1);
	}
	if (fscanf(file, "%u %u", &proc->priority, &proc->code->size) != 2) {
		fprintf(stderr, "Malformed process description at '%s'\n", path);
		fclose(file);
		exit(1);
	}
	if (proc->code->size == 0) {
		fprintf(stderr, "Process '%s' has no instructions\n", path);
		fclose(file);
		exit(1);
	}
	proc->code->text = (struct inst_t*)malloc(
		sizeof(struct inst_t) * proc->code->size
	);
	if (proc->code->text == NULL) {
		fprintf(stderr, "Cannot allocate process instructions\n");
		fclose(file);
		exit(1);
	}
	memset(proc->code->text, 0,
		sizeof(struct inst_t) * proc->code->size);
	uint32_t i = 0;
	char buf[200];
	for (i = 0; i < proc->code->size; i++) {
		if (fscanf(file, "%31s", opcode) != 1) {
			fprintf(stderr, "Missing instruction %u in '%s'\n", i, path);
			fclose(file);
			exit(1);
		}
		proc->code->text[i].opcode = get_opcode(opcode);
		int expected = 0;
		int scanned = 0;
		switch(proc->code->text[i].opcode) {
		case CALC:
			break;
		case KMALLOC:
		case ALLOC:
			expected = 2;
			scanned = fscanf(
				file,
				"" FORMAT_ARG " " FORMAT_ARG "\n",
				&proc->code->text[i].arg_0,
				&proc->code->text[i].arg_1
			);
			break;
		case FREE:
			expected = 1;
			scanned = fscanf(file, "" FORMAT_ARG "\n",
				&proc->code->text[i].arg_0);
			break;
		case READ:
		case WRITE:
			expected = 3;
			scanned = fscanf(
				file,
				"" FORMAT_ARG " " FORMAT_ARG " " FORMAT_ARG "\n",
				&proc->code->text[i].arg_0,
				&proc->code->text[i].arg_1,
				&proc->code->text[i].arg_2
			);
			break;
		case SYSCALL:
			if (fgets(buf, sizeof(buf), file) == NULL ||
				parse_syscall_args(buf, &proc->code->text[i]) != 0) {
				fprintf(stderr,
					"Malformed operands for instruction %u in '%s'\n",
					i, path);
				fclose(file);
				exit(1);
			}
			break;
		case DMA_MEMCPY:
		case COPY_FROM_USER:
		case COPY_TO_USER:
			expected = 4;
			if (fgets(buf, sizeof(buf), file) != NULL) {
				scanned = sscanf(buf,
					"" FORMAT_ARG " " FORMAT_ARG " " FORMAT_ARG " " FORMAT_ARG "",
					&proc->code->text[i].arg_0,
					&proc->code->text[i].arg_1,
					&proc->code->text[i].arg_2,
					&proc->code->text[i].arg_3
				);
			}
			break;
		default:
			printf("Opcode: %s\n", opcode);
			exit(1);
		}
		if (scanned != expected) {
			fprintf(stderr, "Malformed operands for instruction %u in '%s'\n",
				i, path);
			fclose(file);
			exit(1);
		}
	}
	fclose(file);
	return proc;
}



