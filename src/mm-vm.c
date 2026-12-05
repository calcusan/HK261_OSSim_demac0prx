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
 * 
 * Conventions:
 *   - Address ranges are half-open: [start, end)  (end NOT included).
 *   - vm_start..vm_end : area that is already mapped (page granular).
 *   - vm_start..sbrk   : part of it handed out to regions (byte granular).
 *   - inc_vma_limit() is called by libmem __alloc() while it holds
 *     mmvm_lock, so this file takes no lock of its own.
 * 
 * */

#include "string.h"
#include "mm64.h"
#include <limits.h>
#include <stdlib.h>
#include <stdio.h>
#include <pthread.h>

#ifdef MM64
#define VM_PAGESZ     ((addr_t)PAGING64_PAGESZ)
#define VM_ADDR_LIMIT ((addr_t)1 << PAGING64_CPU_BUS_WIDTH)
#else
#define VM_PAGESZ     ((addr_t)PAGING_PAGESZ)
#define VM_ADDR_LIMIT ((addr_t)1 << PAGING_CPU_BUS_WIDTH)
#endif





// ===============================================================
// ===============================================================
// ===============================================================





/* Half-open ranges [x1,x2) and [y1,y2): touching ranges do NOT overlap.
 * Kept local so this file does not depend on the OVERLAP macro in mm.h. */
static inline int vm_range_overlap(addr_t x1, addr_t x2, addr_t y1, addr_t y2)
{
  return (x1 < y2) && (y1 < x2);
}


/*get_vma_by_num - get vm area by numID
 *@mm: memory region
 *@vmaid: ID vm area to alloc memory region
 *
 * Returns the area whose vm_id == vmaid, or NULL if there is none.
 */
struct vm_area_struct *get_vma_by_num(struct mm_struct *mm, int vmaid)
{
  struct vm_area_struct *pvma;

  if (mm == NULL || vmaid < 0)
    return NULL;

  for (pvma = mm->mmap; pvma != NULL; pvma = pvma->vm_next)
  {
    if (pvma->vm_id == (unsigned long)vmaid)
      return pvma;
  }

  return NULL;
}


int __mm_swap_page(struct pcb_t *caller, addr_t vicfpn , addr_t swpfpn)
{
  if (caller == NULL ||
      caller->krnl == NULL ||
      caller->krnl->mram == NULL || 
      caller->krnl->active_mswp == NULL)
    return -1;

  return __swap_cp_page(caller->krnl->mram,
                        vicfpn,
                        caller->krnl->active_mswp,
                        swpfpn);
}


/*get_vm_area_node_at_brk - describe a new region at the break pointer
 *@caller: caller
 *@vmaid: ID vm area
 *@alignedsz: size of the region (already aligned by the caller)
 *
 * Returns a malloc'ed region [sbrk, sbrk + alignedsz) (the caller frees it),
 * or NULL on error. It does not change the area.
 */
struct vm_rg_struct *get_vm_area_node_at_brk(struct pcb_t *caller, int vmaid, addr_t alignedsz)
{
  struct vm_area_struct *cur_vma;
  struct vm_rg_struct *newrg;

  if (caller == NULL || alignedsz == 0)
    return NULL;

  cur_vma = get_vma_by_num(caller->mm, vmaid);
  if (cur_vma == NULL)
    return NULL;

  if (cur_vma->sbrk + alignedsz < cur_vma->sbrk) /* overflow */
    return NULL;

  newrg = malloc(sizeof(struct vm_rg_struct));
  if (newrg == NULL)
    return NULL;

  newrg->vmaid = vmaid;
  newrg->rg_start = cur_vma->sbrk;
  newrg->rg_end = cur_vma->sbrk + alignedsz;
  newrg->rg_next = NULL;

  return newrg;
}





// ===============================================================
// ===============================================================
// ===============================================================





/* Same check on an arbitrary mm (process OR kernel) */
static int vm_validate_overlap_mm(struct mm_struct *mm, int vmaid, addr_t vmastart, addr_t vmaend)
{
  struct vm_area_struct *vma, *cur_area;

  if (mm == NULL)
    return -1;

  if (vmastart >= vmaend)
    return -1;

  cur_area = get_vma_by_num(mm, vmaid);
  if (cur_area == NULL)
    return -1;

  for (vma = mm->mmap; vma != NULL; vma = vma->vm_next)
  {
    if (vma == cur_area)
      continue;
    if (vma->vm_start >= vma->vm_end) /* empty area cannot collide */
      continue;
    if (vm_range_overlap(vmastart, vmaend, vma->vm_start, vma->vm_end))
      return -1;
  }

  return 0;
}


/*validate_overlap_vm_area
 *@caller: caller
 *@vmaid: ID vm area to alloc memory region
 *@vmastart: planned start of the area
 *@vmaend: planned end of the area (not included)
 *
 * Returns 0 if the PLANNED range [vmastart, vmaend) does not overlap any
 * other (non-empty) area of caller->mm, -1 otherwise or on bad arguments.
 */
int validate_overlap_vm_area(struct pcb_t *caller, int vmaid, addr_t vmastart, addr_t vmaend)
{
  if (caller == NULL)
    return -1;

  return vm_validate_overlap_mm(caller->mm, vmaid, vmastart, vmaend);
}





// ===============================================================
// ===============================================================
// ===============================================================





/*inc_vma_limit_mm - grow vm area vmaid of a given mm (process or kernel)
 *@caller: caller
 *@mm: memory map that owns the vm area
 *@vmaid: ID vm area to grow
 *@inc_sz: increment size in bytes (NOT page aligned)
 *
 * sbrk always moves by exactly inc_sz (libmem relies on that). Pages are
 * mapped only when the new break goes past vm_end. vm_end and sbrk are
 * updated only after the mapping succeeded.
 * Returns 0 on success, -1 on failure (area unchanged). inc_sz == 0 is a
 * successful no-op.
 * NOTE: the pages are mapped with vm_map_ram(), which maps into caller->mm.
 */
int inc_vma_limit_mm(struct pcb_t *caller, struct mm_struct *mm, int vmaid, addr_t inc_sz)
{
  struct vm_area_struct *cur_vma;
  struct vm_rg_struct newrg;
  addr_t old_sbrk, old_end, new_sbrk, new_end, pages;

  if (caller == NULL || mm == NULL)
    return -1;

  cur_vma = get_vma_by_num(mm, vmaid);
  if (cur_vma == NULL)
    return -1;

  if (inc_sz == 0)
    return 0;

  old_sbrk = cur_vma->sbrk;
  old_end = cur_vma->vm_end;
  new_sbrk = old_sbrk + inc_sz;

  /* overflow, or beyond the address space (leave room for page rounding) */
  if (new_sbrk < old_sbrk || new_sbrk > VM_ADDR_LIMIT - VM_PAGESZ)
    return -1;

  /* Enough mapped space left: just move the break */
  if (new_sbrk <= old_end)
  {
    cur_vma->sbrk = new_sbrk;
    return 0;
  }

  /* Need new pages: round the missing part up to whole pages */
  pages = (new_sbrk - old_end + VM_PAGESZ - 1) / VM_PAGESZ;
  if (pages > (addr_t)INT_MAX)
    return -1;
  new_end = old_end + pages * VM_PAGESZ;

  /* The grown area [vm_start, new_end) must not hit another area of this mm */
  if (vm_validate_overlap_mm(mm, vmaid, cur_vma->vm_start, new_end) < 0)
    return -1;

  /* M3: maps `pages` pages from old_end; 0 = OK */
  if (vm_map_ram(caller, cur_vma->vm_start, new_end, old_end,
                 (int)pages, &newrg) != 0)
    return -1;

  cur_vma->vm_end = new_end;
  cur_vma->sbrk = new_sbrk;

  return 0;
}


/*inc_vma_limit - increase vm area limits to reserve space for new variable
 *@caller: caller
 *@vmaid: ID vm area to alloc memory region
 *@inc_sz: increment size in bytes
 *
 * Process version: grows the area of caller->mm.
 */
int inc_vma_limit(struct pcb_t *caller, int vmaid, addr_t inc_sz)
{
  if (caller == NULL)
    return -1;

  return inc_vma_limit_mm(caller, caller->mm, vmaid, inc_sz);
}




// #endif

