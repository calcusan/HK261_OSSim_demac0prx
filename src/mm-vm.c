/*
 * Copyright (C) 2026 pdnguyen of HCMC University of Technology VNU-HCM
 */

/* Caitoa release
 * Source Code License Grant: The authors hereby grant to Licensee
 * personal permission to use and modify the Licensed Source Code
 * for the sole purpose of studying while attending the course CO2018.
 */

//#ifdef MM_PAGING
/*
 * PAGING based Memory Management
 * Virtual memory module mm/mm-vm.c
 */

#include "string.h"
#include "mm64.h"
#include <stdlib.h>
#include <stdio.h>
#include <pthread.h>

/*get_vma_by_num - get vm area by numID
 *@mm: memory region
 *@vmaid: ID vm area to alloc memory region
 *
 */
struct vm_area_struct *get_vma_by_num(struct mm_struct *mm, int vmaid)
{
  struct vm_area_struct *pvma = mm->mmap;

  if (mm->mmap == NULL)
    return NULL;

  int vmait = pvma->vm_id;

  while (vmait < vmaid)
  {
    if (pvma == NULL)
      return NULL;

    pvma = pvma->vm_next;
    vmait = pvma->vm_id;
  }

  return pvma;
}

int __mm_swap_page(struct pcb_t *caller, addr_t vicfpn , addr_t swpfpn)
{
    __swap_cp_page(caller->krnl->mram, vicfpn, caller->krnl->active_mswp, swpfpn);
    return 0;
}

/*get_vm_area_node - get vm area for a number of pages
 *@caller: caller
 *@vmaid: ID vm area to alloc memory region
 *@incpgnum: number of page
 *@vmastart: vma end
 *@vmaend: vma end
 *
 */
struct vm_rg_struct *get_vm_area_node_at_brk(struct pcb_t *caller, int vmaid, addr_t alignedsz)
{
  struct vm_rg_struct * newrg;
  /* TODO retrive current vma to obtain newrg, current comment out due to compiler redundant warning*/
  //struct vm_area_struct *cur_vma = get_vma_by_num(caller->krnl->mm, vmaid);

  //newrg = malloc(sizeof(struct vm_rg_struct));

  /* TODO: update the newrg boundary
  // newrg->rg_start = ...
  // newrg->rg_end = ...
  */
  // struct vm_area_struct *cur_vma=....

  /* END TODO */

  return newrg;
}

/*validate_overlap_vm_area
 *@caller: caller
 *@vmaid: ID vm area to alloc memory region
 *@vmastart: vma end
 *@vmaend: vma end
 *
 */
int validate_overlap_vm_area(struct pcb_t *caller, int vmaid, addr_t vmastart, addr_t vmaend)
{
  struct vm_area_struct *vma = caller->mm->mmap;

  /* TODO validate the planned memory area is not overlapped */
  if (vmastart >= vmaend)
  {
    return -1;
  }

  if (vma == NULL)
  {
    return -1;
  }

  /* TODO validate the planned memory area is not overlapped */

  struct vm_area_struct *cur_area = get_vma_by_num(caller->mm, vmaid);
  if (cur_area == NULL)
  {
    return -1;
  }

  while (vma != NULL)
  {
    if (vma != cur_area && OVERLAP(cur_area->vm_start, cur_area->vm_end, vma->vm_start, vma->vm_end))
    {
      return -1;
    }
    vma = vma->vm_next;
  }
  /* End TODO*/

  return 0;
}

/*inc_vma_limit - increase vm area limits to reserve space for new variable
 *@caller: caller
 *@vmaid: ID vm area to alloc memory region
 *@inc_sz: increment size
 *
 */
int inc_vma_limit(struct pcb_t *caller, int vmaid, addr_t inc_sz)
{
  if (caller == NULL)
    return -1;

  return inc_vma_limit_mm(caller, caller->mm, vmaid, inc_sz);
}

/*inc_vma_limit_mm - grow vm area vmaid of a given mm (process or kernel)
 *@caller: caller
 *@mm: memory map that owns the vm area
 *@vmaid: ID vm area to grow
 *@inc_sz: increment size
 *
 */
int inc_vma_limit_mm(struct pcb_t *caller, struct mm_struct *mm, int vmaid, addr_t inc_sz)
{
#ifdef MM64
  const addr_t pgsz = PAGING64_PAGESZ;
#else
  const addr_t pgsz = PAGING_PAGESZ;
#endif
  struct vm_area_struct *cur_vma;
  struct vm_rg_struct mapped_rg;
  addr_t new_sbrk, old_end, new_end;

  if (caller == NULL || mm == NULL || inc_sz == 0)
    return -1;

  /* Obtain the vm area based on vmaid */
  cur_vma = get_vma_by_num(mm, vmaid);
  if (cur_vma == NULL)
    return -1;

  new_sbrk = cur_vma->sbrk + inc_sz;
  if (new_sbrk < cur_vma->sbrk) /* address overflow */
    return -1;

  /* The space between sbrk and vm_end is already mapped: just move sbrk */
  old_end = cur_vma->vm_end;
  if (new_sbrk <= old_end)
  {
    cur_vma->sbrk = new_sbrk;
    return 0;
  }

  /* The raw inc_sz may not fit the page size: map whole pages up to new_sbrk */
  new_end = DIV_ROUND_UP(new_sbrk, pgsz) * pgsz;

  /* validate_overlap_vm_area only knows caller->mm */
  if (mm == caller->mm && validate_overlap_vm_area(caller, vmaid, old_end, new_end) < 0)
    return -1; /* Overlap and failed allocation */

  if (vm_map_ram(caller, old_end, new_end, old_end,
                 (int)((new_end - old_end) / pgsz), &mapped_rg) != 0)
    return -1;

  cur_vma->vm_end = new_end;
  cur_vma->sbrk = new_sbrk;

  return 0;
}

// #endif
