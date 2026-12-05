/*
 * Copyright (C) 2026 pdnguyen of HCMC University of Technology VNU-HCM
 */

/* Caitoa release
 * Source Code License Grant: The authors hereby grant to Licensee
 * personal permission to use and modify the Licensed Source Code
 * for the sole purpose of studying while attending the course CO2018.
 */

#include "os-mm.h"
#include "syscall.h"
#include "libmem.h"
#include "sched.h"
#include <limits.h>

#ifdef MM64
#include "mm64.h"
#else
#include "mm.h"
#endif

int __sys_memmap(struct krnl_t *krnl, uint32_t pid, struct sc_regs *regs)
{
   struct pcb_t *caller = find_running_proc(krnl, pid);
   if (caller == NULL || regs == NULL)
      return -1;

   if (regs->a1 == SYSMEM_INC_OP && regs->a2 <= INT_MAX)
      return inc_vma_limit(caller, (int)regs->a2, regs->a3);

   /* The pager performs physical I/O using its own resolved frames. */
   return -1;
}
