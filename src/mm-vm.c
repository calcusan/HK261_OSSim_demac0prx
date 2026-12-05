/*
 * Copyright (C) 2026 pdnguyen of HCMC University of Technology VNU-HCM
 */

/* Caitoa release
 * Source Code License Grant: The authors hereby grant to Licensee
 * personal permission to use and modify the Licensed Source Code
 * for the sole purpose of studying while attending the course CO2018.
 */

#include "mm64.h"
#include <limits.h>
#include <stdlib.h>

/*get_vma_by_num - get vm area by numID
 *@mm: memory region
 *@vmaid: ID vm area to alloc memory region
 *
 */
struct vm_area_struct *get_vma_by_num(struct mm_struct *mm, int vmaid)
{
  if (mm == NULL || vmaid < 0)
    return NULL;

  for (struct vm_area_struct *vma = mm->mmap; vma != NULL; vma = vma->vm_next) {
    if (vma->vm_id == (unsigned long)vmaid)
      return vma;
  }
  return NULL;
}

int __mm_swap_page(struct pcb_t *caller, addr_t vicfpn, addr_t swpfpn)
{
  if (caller == NULL || caller->krnl == NULL ||
      caller->krnl->mram == NULL || caller->krnl->active_mswp == NULL)
    return -1;
  return __swap_cp_page(caller->krnl->mram, vicfpn, caller->krnl->active_mswp, swpfpn);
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
  if (caller == NULL || alignedsz == 0)
    return NULL;

  struct vm_area_struct *cur_vma = get_vma_by_num(caller->mm, vmaid);
  if (cur_vma == NULL || alignedsz > (addr_t)-1 - cur_vma->sbrk)
    return NULL;

  struct vm_rg_struct *newrg = malloc(sizeof(*newrg));
  if (newrg == NULL)
    return NULL;

  newrg->vmaid = vmaid;
  newrg->rg_start = cur_vma->sbrk;
  newrg->rg_end = newrg->rg_start + alignedsz;
  newrg->rg_next = NULL;

  return newrg;
}

static int validate_vma_range(struct mm_struct *mm, const struct vm_area_struct *current,
                              addr_t start, addr_t end)
{
  if (current == NULL || start >= end)
    return -1;

  for (struct vm_area_struct *vma = mm->mmap; vma != NULL; vma = vma->vm_next) {
    if (vma != current && OVERLAP(start, end, vma->vm_start, vma->vm_end))
      return -1;
  }
  return 0;
}

int validate_overlap_vm_area(struct pcb_t *caller, int vmaid, addr_t vmastart, addr_t vmaend)
{
  if (caller == NULL)
    return -1;

  struct mm_struct *mm = caller->mm;
  return validate_vma_range(mm, get_vma_by_num(mm, vmaid), vmastart, vmaend);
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
  if (caller == NULL || mm == NULL)
    return -1;

  int user_mm = mm == caller->mm;
#ifdef MM64
  if (!user_mm && (caller->krnl == NULL || mm != caller->krnl->mm))
    return -1;
#else
  if (!user_mm)
    return -1;
#endif

  struct vm_area_struct *cur_vma = get_vma_by_num(mm, vmaid);
  if (cur_vma == NULL || cur_vma->vm_start > cur_vma->sbrk ||
      cur_vma->sbrk > cur_vma->vm_end || inc_sz > (addr_t)-1 - cur_vma->sbrk)
    return -1;

  if (inc_sz == 0)
    return 0;

  /* The space between sbrk and vm_end is already mapped: just move sbrk */
  addr_t new_sbrk = cur_vma->sbrk + inc_sz;
  addr_t old_end = cur_vma->vm_end;
  if (new_sbrk <= old_end) {
    cur_vma->sbrk = new_sbrk;
    return 0;
  }

  addr_t padding = (pgsz - new_sbrk % pgsz) % pgsz;
  if (old_end % pgsz != 0 || padding > (addr_t)-1 - new_sbrk)
    return -1;

  addr_t new_end = new_sbrk + padding;
  addr_t count = (new_end - old_end) / pgsz;
  if (count > INT_MAX || validate_vma_range(mm, cur_vma, cur_vma->vm_start, new_end) != 0)
    return -1;

  struct vm_rg_struct mapped_rg;
  addr_t map_result;
#ifdef MM64
  if (!user_mm)
    map_result = vm_map_kernel(caller, old_end, new_end, old_end, (int)count, &mapped_rg);
  else
#endif
    map_result = vm_map_ram(caller, old_end, new_end, old_end, (int)count, &mapped_rg);
  if (map_result != 0)
    return -1;

  cur_vma->vm_end = new_end;
  cur_vma->sbrk = new_sbrk;

  return 0;
}
