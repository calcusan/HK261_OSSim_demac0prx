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
#include "queue.h"
#include <stdlib.h>

#ifdef MM64
#include "mm64.h"
#else
#include "mm.h"
#endif

//typedef char BYTE;

/* find_running_proc - get the pcb of a running process by its pid */
static struct pcb_t *find_running_proc(struct krnl_t *krnl, uint32_t pid)
{
   struct queue_t *rl = krnl->running_list;
   int i;

   if (rl == NULL)
      return NULL;

   for (i = 0; i < rl->size; i++)
      if (rl->proc[i] != NULL && rl->proc[i]->pid == pid)
         return rl->proc[i];

   return NULL;
}

int __sys_memmap(struct krnl_t *krnl, uint32_t pid, struct sc_regs* regs)
{
   int memop = regs->a1;
   int ret = 0;
   BYTE value;

   /*
    * @bksysnet: Please note in the dual spacing design
    *            syscall implementations are in kernel space.
    * user process are not allowed to access directly pcb in kernel space
    * of syscall, so the kernel looks the caller up by its pid.
    */
   struct pcb_t *caller = find_running_proc(krnl, pid);

   if (caller == NULL && memop != SYSMEM_IO_READ && memop != SYSMEM_IO_WRITE)
      return -1;

   switch (memop) {
   case SYSMEM_MAP_OP:
            /* Reserved process case*/
			vmap_pgd_memset(caller, regs->a2, regs->a3);
            break;
   case SYSMEM_INC_OP:
            ret = inc_vma_limit(caller, regs->a2, regs->a3);
            break;
   case SYSMEM_SWP_OP:
            ret = __mm_swap_page(caller, regs->a2, regs->a3);
            break;
   case SYSMEM_IO_READ:
            /* a bad physical address is an error, not a silent 0 */
            ret = MEMPHY_read(krnl->mram, regs->a2, &value);
            if (ret == 0)
               regs->a3 = (uint8_t)value; /* BYTE is signed: no sign extension */
            break;
   case SYSMEM_IO_WRITE:
            ret = MEMPHY_write(krnl->mram, regs->a2, regs->a3);
            break;
   default:
            printf("Memop code: %d\n", memop);
            ret = -1;
            break;
   }

   return ret;
}