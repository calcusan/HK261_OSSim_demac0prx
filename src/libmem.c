/*
 * Copyright (C) 2026 pdnguyen of HCMC University of Technology VNU-HCM
 *
 * demacOprx release
 * Source Code License Grant: The authors hereby grant to Licensee
 * personal permission to use and modify the Licensed Source Code
 * for the sole purpose of studying while attending the course CO2018.
 *
 * System Library
 * Memory Module Library libmem.c
 */

// #ifdef MM_PAGING

#include "string.h"
#include "mm64.h"
#include "syscall.h"
#include "libmem.h"
#include "dma.h"
#include <stdlib.h>
#include <stdio.h>
#include <unistd.h>
#include <pthread.h>

static pthread_mutex_t mmvm_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t kmm_lock = PTHREAD_MUTEX_INITIALIZER;

/* Page geometry of this build: MEMPHY frames and the M3 page table use
 * PAGING64_PAGESZ under MM64, so libmem must split addresses the same way */
#ifdef MM64
#define LM_PAGESZ  PAGING64_PAGESZ
#else
#define LM_PAGESZ  PAGING_PAGESZ
#define LM_MAX_PGN PAGING_MAX_PGN
#endif
#define LM_PGN(addr)   ((addr_t)(addr) / LM_PAGESZ)
#define LM_OFFST(addr) ((addr_t)(addr) % LM_PAGESZ)

/*enlist_vm_freerg_list - add new rg to freerg_list
 *@mm: memory region
 *@rg_elmt: new region
 *
 */
int enlist_vm_freerg_list(struct mm_struct *mm, struct vm_rg_struct *rg_elmt)
{
  struct vm_rg_struct *rg_node = mm->mmap->vm_freerg_list;

  if (rg_elmt->rg_start >= rg_elmt->rg_end)
    return -1;

  if (rg_node != NULL)
    rg_elmt->rg_next = rg_node;

  /* Enlist the new region */
  mm->mmap->vm_freerg_list = rg_elmt;

  return 0;
}

/*delist_vm_freerg_list - unlink rg from freerg_list (does not free it)
 *@mm: memory region
 *@rg_elmt: region to remove
 *
 */
int delist_vm_freerg_list(struct mm_struct *mm, struct vm_rg_struct *rg_elmt)
{
  struct vm_rg_struct **pp = &mm->mmap->vm_freerg_list;

  while (*pp != NULL && *pp != rg_elmt)
    pp = &(*pp)->rg_next;

  if (*pp == NULL)
    return -1;

  *pp = rg_elmt->rg_next;
  return 0;
}

/*get_symrg_byid - get mem region by region ID
 *@mm: memory region
 *@rgid: region ID act as symbol index of variable
 *
 */
struct vm_rg_struct *get_symrg_byid(struct mm_struct *mm, int rgid)
{
  if (mm == NULL || rgid < 0 || rgid >= PAGING_MAX_SYMTBL_SZ)
    return NULL;

  return &mm->symrgtbl[rgid];
}

static int region_contains(const struct vm_rg_struct *region, addr_t offset, addr_t size)
{
  if (region == NULL || region->rg_end <= region->rg_start)
    return 0;

  addr_t length = region->rg_end - region->rg_start;
  return offset <= length && size <= length - offset;
}

static void insert_free_region(struct vm_area_struct *vma, struct vm_rg_struct *freed)
{
  struct vm_rg_struct **link = &vma->vm_freerg_list;
  while (*link != NULL && (*link)->rg_end < freed->rg_start)
    link = &(*link)->rg_next;
  while (*link != NULL && (*link)->rg_start <= freed->rg_end)
  {
    struct vm_rg_struct *neighbor = *link;
    if (neighbor->rg_start < freed->rg_start)
      freed->rg_start = neighbor->rg_start;
    if (neighbor->rg_end > freed->rg_end)
      freed->rg_end = neighbor->rg_end;
    *link = neighbor->rg_next;
    free(neighbor);
  }
  freed->rg_next = *link;
  *link = freed;
}

static int take_free_region(struct vm_area_struct *vma, addr_t size,
                            struct vm_rg_struct *region)
{
  for (struct vm_rg_struct **link = &vma->vm_freerg_list; *link != NULL; link = &(*link)->rg_next)
  {
    struct vm_rg_struct *available = *link;
    if (!region_contains(available, 0, size))
      continue;

    *region = (struct vm_rg_struct){
      .vmaid = vma->vm_id,
      .rg_start = available->rg_start,
      .rg_end = available->rg_start + size
    };
    available->rg_start = region->rg_end;
    if (available->rg_start == available->rg_end)
    {
      *link = available->rg_next;
      free(available);
    }
    return 0;
  }
  return -1;
}

/*__alloc - allocate a region memory
 *@caller: caller
 *@vmaid: ID vm area to alloc memory region
 *@rgid: memory region ID (used to identify variable in symbole table)
 *@size: allocated size
 *@alloc_addr: address of allocated memory region
 *
 */
int __alloc(struct pcb_t *caller, int vmaid, int rgid, addr_t size, addr_t *alloc_addr)
{
  /*Allocate at the toproof */
  if (caller == NULL || caller->mm == NULL || caller->krnl == NULL ||
      alloc_addr == NULL || size == 0 ||
      vmaid < 0 || rgid < 0 || rgid >= PAGING_MAX_SYMTBL_SZ)
    return -1;

  pthread_mutex_lock(&mmvm_lock);

  struct vm_area_struct *cur_vma = get_vma_by_num(caller->mm, vmaid);
  if (cur_vma == NULL || region_contains(&caller->mm->symrgtbl[rgid], 0, 1))
  {
    pthread_mutex_unlock(&mmvm_lock);
    return -1;
  }

  /* Reuse a free region. It lies below sbrk, so its pages are already mapped */
  struct vm_rg_struct rgnode;
  if (get_free_vmrg_area(caller, vmaid, size, &rgnode) == 0)
  {
    caller->mm->symrgtbl[rgid].vmaid = vmaid;
    caller->mm->symrgtbl[rgid].rg_start = rgnode.rg_start;
    caller->mm->symrgtbl[rgid].rg_end = rgnode.rg_end;

    *alloc_addr = rgnode.rg_start;

    pthread_mutex_unlock(&mmvm_lock);
    return 0;
  }

  /* get_free_vmrg_area FAILED: grow the area at sbrk (Fig.6) */
  addr_t old_sbrk = cur_vma->sbrk;

  /* SYSCALL 17 sys_memmap: inc_vma_limit page-aligns and maps the new space */
  struct sc_regs regs;
  regs.a1 = SYSMEM_INC_OP;
  regs.a2 = vmaid;
  regs.a3 = size;
  if (_syscall(caller->krnl, caller->pid, 17, &regs) != 0)
  {
    pthread_mutex_unlock(&mmvm_lock);
    return -1;
  }

  /*Successful increase limit */
  caller->mm->symrgtbl[rgid].vmaid = vmaid;
  caller->mm->symrgtbl[rgid].rg_start = old_sbrk;
  caller->mm->symrgtbl[rgid].rg_end = old_sbrk + size;

  *alloc_addr = old_sbrk;

  pthread_mutex_unlock(&mmvm_lock);
  return 0;
}

/*__free - remove a region memory
 *@caller: caller
 *@vmaid: ID vm area to alloc memory region
 *@rgid: memory region ID (used to identify variable in symbole table)
 *@size: allocated size
 *
 */
int __free(struct pcb_t *caller, int vmaid, int rgid)
{
  if (caller == NULL || caller->mm == NULL)
    return -1;

  pthread_mutex_lock(&mmvm_lock);
  struct vm_area_struct *vma = get_vma_by_num(caller->mm, vmaid);
  struct vm_rg_struct *region = get_symrg_byid(caller->mm, rgid);
  if (vma == NULL || !region_contains(region, 0, 1) || region->vmaid != vmaid)
  {
    pthread_mutex_unlock(&mmvm_lock);
    return -1;
  }

  struct vm_rg_struct *freed = malloc(sizeof(*freed));
  if (freed == NULL)
  {
    pthread_mutex_unlock(&mmvm_lock);
    return -1;
  }

  *freed = *region;
  insert_free_region(vma, freed);
  region->rg_start = region->rg_end = 0;
  region->rg_next = NULL;

  pthread_mutex_unlock(&mmvm_lock);
  return 0;
}

/*liballoc - PAGING-based allocate a region memory
 *@proc:  Process executing the instruction
 *@size: allocated size
 *@reg_index: memory region ID (used to identify variable in symbole table)
 */
int liballoc(struct pcb_t *proc, addr_t size, uint32_t reg_index)
{
  addr_t  addr;
  int val = __alloc(proc, 0, reg_index, size, &addr);
#ifdef IODUMP
  /* Dump IO content */
  printf("Allocated region %u with size " FORMAT_ADDR ", return status: %d\n",
         reg_index, size, val);
  if (val == 0) /* proc->mm is only known to be valid on success */
    print_list_rg(proc->mm->mmap->vm_freerg_list);
#ifdef PAGETBL_DUMP
  if (val == 0)
    print_pgtbl(proc, 0, -1); // print max TBL
#endif
#endif
  if (val == -1)
    return -1;

  /* By default using vmaid = 0 */
  return val;
}

/*libfree - PAGING-based free a region memory
 *@proc: Process executing the instruction
 *@size: allocated size
 *@reg_index: memory region ID (used to identify variable in symbole table)
 */

int libfree(struct pcb_t *proc, uint32_t reg_index)
{
  int val = __free(proc, 0, reg_index);
  if (val == -1)
  {
    return -1;
  }
#ifdef IODUMP
  /* TODO dump IO content (if needed) */
  printf("%s:%d\n",__func__,__LINE__);
#ifdef PAGETBL_DUMP
  print_pgtbl(proc, 0, -1); // print max TBL
#endif
#endif
  return 0;//val;
}

/* Select the SWAP device encoded in a leaf PTE. */
static struct memphy_struct *swap_device(struct krnl_t *krnl, addr_t device)
{
  if (device >= PAGING_MAX_MMSWP)
    return NULL;
  if (krnl->mswp != NULL)
    return krnl->mswp[device];
  if (device == krnl->active_mswp_id)
    return krnl->active_mswp;
  return NULL;
}

/* Oldest eligible resident page. Keep FIFO unchanged until the swap commits. */
static struct pgn_t **swap_victim(struct mm_struct *mm, struct pcb_t *caller,
                                addr_t excluded_fpn)
{
  struct pgn_t **victim = NULL;
  for (struct pgn_t **link = &mm->fifo_pgn; *link != NULL; link = &(*link)->pg_next)
  {
    addr_t pte = pte_get_entry(mm, (*link)->pgn, caller);
    if (!PAGING_PAGE_PRESENT(pte))
      continue;

    addr_t fpn = PAGING_FPN(pte);
    if (fpn != excluded_fpn &&
        !dma_frame_busy(caller->krnl->mram, fpn * LM_PAGESZ, LM_PAGESZ))
      victim = link;
  }
  return victim;
}

static int swap_in_free_frame(struct mm_struct *mm, struct pcb_t *caller,
                              addr_t pgn, addr_t pte,
                              struct memphy_struct *source, addr_t frame)
{
  struct memphy_struct *ram = caller->krnl->mram;
  struct pgn_t *entry = malloc(sizeof(*entry));
  if (entry == NULL ||
      __swap_cp_page(source, PAGING_PTE_SWP(pte), ram, frame) != 0 ||
      pte_set_fpn(mm, pgn, frame, caller) != 0)
  {
    free(entry);
    MEMPHY_put_freefp(ram, frame);
    return -1;
  }

  if (MEMPHY_put_freefp(source, PAGING_PTE_SWP(pte)) != 0)
  {
    if (pte_set_entry(mm, pgn, pte, caller) == 0)
      MEMPHY_put_freefp(ram, frame);
    free(entry);
    return -1;
  }

  entry->pgn = pgn;
  entry->pg_next = mm->fifo_pgn;
  mm->fifo_pgn = entry;
  return 0;
}

static int swap_in_replace(struct mm_struct *mm, struct pcb_t *caller,
                           addr_t pgn, addr_t pte, struct memphy_struct *source,
                           struct pgn_t **victim_link)
{
  struct memphy_struct *ram = caller->krnl->mram;
  struct memphy_struct *saved = caller->krnl->active_mswp;
  struct pgn_t *victim = *victim_link;
  addr_t victim_pte = pte_get_entry(mm, victim->pgn, caller);
  addr_t frame = PAGING_FPN(victim_pte);
  addr_t slot, saved_pte = 0;

  if (saved == NULL || caller->krnl->active_mswp_id >= PAGING_MAX_MMSWP ||
      MEMPHY_get_freefp(saved, &slot) != 0)
    return -1;

  if ((source == saved && slot == PAGING_PTE_SWP(pte)) ||
      init_pte(&saved_pte, 1, 0, 0, 1, caller->krnl->active_mswp_id, slot) != 0)
  {
    MEMPHY_put_freefp(saved, slot);
    return -1;
  }

  saved_pte &= ~(addr_t)PAGING_PTE_PRESENT_MASK;
  if (__mm_swap_page(caller, frame, slot) != 0 ||
      pte_set_entry(mm, victim->pgn, saved_pte, caller) != 0)
  {
    MEMPHY_put_freefp(saved, slot);
    return -1;
  }

  /* The victim remains readable from its saved slot if recovery fails. */
  if (__swap_cp_page(source, PAGING_PTE_SWP(pte), ram, frame) == 0 &&
      pte_set_fpn(mm, pgn, frame, caller) == 0)
  {
    if (MEMPHY_put_freefp(source, PAGING_PTE_SWP(pte)) == 0)
    {
      *victim_link = victim->pg_next;
      victim->pgn = pgn;
      victim->pg_next = mm->fifo_pgn;
      mm->fifo_pgn = victim;
      return 0;
    }
    if (pte_set_entry(mm, pgn, pte, caller) != 0)
      return -1;
  }

  if (__swap_cp_page(saved, slot, ram, frame) == 0 &&
      pte_set_entry(mm, victim->pgn, victim_pte, caller) == 0)
  {
    MEMPHY_put_freefp(saved, slot);
  }
  else
  {
    *victim_link = victim->pg_next;
    free(victim);
    MEMPHY_put_freefp(ram, frame);
  }
  return -1;
}

static int get_page(struct mm_struct *mm, addr_t pgn, addr_t *fpn,
                    struct pcb_t *caller, addr_t excluded_fpn)
{
  if (mm == NULL || fpn == NULL || caller == NULL || caller->krnl == NULL ||
      caller->krnl->mram == NULL)
    return -1;
#ifndef MM64
  if (pgn >= LM_MAX_PGN)
    return -1;
#endif

  addr_t pte = pte_get_entry(mm, pgn, caller);
  if (!PAGING_PAGE_PRESENT(pte))
  {
    if (!(pte & PAGING_PTE_SWAPPED_MASK))
      return -1;

    struct memphy_struct *source = swap_device(caller->krnl, PAGING_PTE_SWPTYP(pte));
    if (source == NULL)
      return -1;

    addr_t frame;
    if (MEMPHY_get_freefp(caller->krnl->mram, &frame) == 0)
    {
      if (swap_in_free_frame(mm, caller, pgn, pte, source, frame) != 0)
        return -1;
    }
    else
    {
      struct pgn_t **victim = swap_victim(mm, caller, excluded_fpn);
      if (victim == NULL || swap_in_replace(mm, caller, pgn, pte, source, victim) != 0)
        return -1;
    }
    pte = pte_get_entry(mm, pgn, caller);
  }

  *fpn = PAGING_FPN(pte);
  return 0;
}

int pg_getpage(struct mm_struct *mm, addr_t pgn, addr_t *fpn, struct pcb_t *caller)
{
  return get_page(mm, pgn, fpn, caller, (addr_t)-1);
}

/*pg_getval - read value at given offset
 *@mm: memory region
 *@addr: virtual address to acess
 *@value: value
 *
 */
int pg_getval(struct mm_struct *mm, addr_t addr, BYTE *data, struct pcb_t *caller)
{
  addr_t fpn;
  if (data == NULL || pg_getpage(mm, LM_PGN(addr), &fpn, caller) != 0)
    return -1;

  return MEMPHY_read(caller->krnl->mram, fpn * LM_PAGESZ + LM_OFFST(addr), data);
}

/*pg_setval - write value to given offset
 *@mm: memory region
 *@addr: virtual address to acess
 *@value: value
 *
 */
int pg_setval(struct mm_struct *mm, addr_t addr, BYTE value, struct pcb_t *caller)
{
  addr_t fpn;
  if (pg_getpage(mm, LM_PGN(addr), &fpn, caller) != 0)
    return -1;

  return MEMPHY_write(caller->krnl->mram, fpn * LM_PAGESZ + LM_OFFST(addr), value);
}

/*__read - read value in region memory
 *@caller: caller
 *@vmaid: ID vm area to alloc memory region
 *@offset: offset to acess in memory region
 *@rgid: memory region ID (used to identify variable in symbole table)
 *@size: allocated size
 *
 */
int __read(struct pcb_t *caller, int vmaid, int rgid, addr_t offset, BYTE *data)
{
  if (caller == NULL || caller->mm == NULL || data == NULL)
    return -1;

  pthread_mutex_lock(&mmvm_lock);
  struct vm_rg_struct *currg = get_symrg_byid(caller->mm, rgid);
  struct vm_area_struct *cur_vma = get_vma_by_num(caller->mm, vmaid);

  /* Invalid memory identify: unknown region/area, or offset outside the region */
  if (cur_vma == NULL || !region_contains(currg, offset, 1) || currg->vmaid != vmaid)
  {
    pthread_mutex_unlock(&mmvm_lock);
    return -1;
  }

  int ret = pg_getval(caller->mm, currg->rg_start + offset, data, caller);
  pthread_mutex_unlock(&mmvm_lock);
  return ret;
}

/*libread - PAGING-based read a region memory */
int libread(
    struct pcb_t *proc, // Process executing the instruction
    uint32_t source,    // Index of source register
    addr_t offset,    // Source address = [source] + [offset]
    uint32_t* destination)
{
  BYTE data = 0;
  int val = __read(proc, 0, source, offset, &data);

  if (val == 0 && destination != NULL)
    *destination = (uint8_t)data;
#ifdef IODUMP
  /* TODO dump IO content (if needed) */
  printf("read region=%u offset=" FORMAT_ADDR " value=%d\n", source, offset, data);

#ifdef PAGETBL_DUMP
  print_pgtbl(proc, 0, -1); // print max TBL
#endif
  MEMPHY_dump(proc->krnl->mram);
#endif

  return val;
}

/*__write - write a region memory
 *@caller: caller
 *@vmaid: ID vm area to alloc memory region
 *@offset: offset to acess in memory region
 *@rgid: memory region ID (used to identify variable in symbole table)
 *@size: allocated size
 *
 */
int __write(struct pcb_t *caller, int vmaid, int rgid, addr_t offset, BYTE value)
{
  if (caller == NULL || caller->mm == NULL)
    return -1;

  pthread_mutex_lock(&mmvm_lock);
  struct vm_rg_struct *currg = get_symrg_byid(caller->mm, rgid);
  struct vm_area_struct *cur_vma = get_vma_by_num(caller->mm, vmaid);

  /* Invalid memory identify: unknown region/area, or offset outside the region */
  if (cur_vma == NULL || !region_contains(currg, offset, 1) || currg->vmaid != vmaid)
  {
    pthread_mutex_unlock(&mmvm_lock);
    return -1;
  }

  int ret = pg_setval(caller->mm, currg->rg_start + offset, value, caller);

  pthread_mutex_unlock(&mmvm_lock);
  return ret;
}

/*libwrite - PAGING-based write a region memory */
int libwrite(
    struct pcb_t *proc,   // Process executing the instruction
    BYTE data,            // Data to be wrttien into memory
    uint32_t destination, // Index of destination register
    addr_t offset)
{
  int val = __write(proc, 0, destination, offset, data);
  if (val == -1)
  {
    return -1;
  }
#ifdef IODUMP
  /* TODO dump IO content (if needed) */
  printf("write region=%u offset=" FORMAT_ADDR " value=%d\n", destination, offset, data);

#ifdef PAGETBL_DUMP
  print_pgtbl(proc, 0, -1); // print max TBL
#endif
  MEMPHY_dump(proc->krnl->mram);
#endif

  return val;
}


/*libkmem_malloc- alloc region memory in kmem
 *@caller: caller
 *@rgid: memory region ID (used to identify variable in symbole table)
 *@size: memory size
 */

int libkmem_malloc(struct pcb_t * caller, uint32_t size, uint32_t reg_index)
{
  addr_t addr;

  /* OS kmem allocation validation: the request comes from a user program */
  if (caller == NULL || caller->krnl == NULL || caller->krnl->mm == NULL ||
      size == 0 || reg_index >= PAGING_MAX_SYMTBL_SZ)
    return -1;

  /* Forward the request to the kernel allocator, vmaid 0 by default */
  int val = (__kmalloc(caller, 0, reg_index, size, &addr) == 0) ? 0 : -1;

#ifdef IODUMP
  printf("Kmalloc region %u with size %u, return status: %d\n", reg_index, size, val);
#endif

  return val;
}


/*kmalloc - alloc region memory in kmem
 *@caller: caller
 *@vmaid: ID vm area to alloc memory region
 *@rgid: memory region ID (used to identify variable in symbole table)
 *@size: memory size
 *@alloc_addr: allocated address
 */
addr_t __kmalloc(struct pcb_t *caller, int vmaid, int rgid, addr_t size, addr_t *alloc_addr)
{
  if (caller == NULL || caller->krnl == NULL || alloc_addr == NULL ||
      rgid < 0 || rgid >= PAGING_MAX_SYMTBL_SZ || size == 0)
    return (addr_t)-1;

  struct mm_struct *kmm = caller->krnl->mm;

  pthread_mutex_lock(&kmm_lock);

  struct vm_area_struct *kvma = get_vma_by_num(kmm, vmaid);
  if (kvma == NULL || caller->kernel_regions[rgid] != NULL)
  {
    pthread_mutex_unlock(&kmm_lock);
    return -1;
  }

  struct vm_rg_struct *region = malloc(sizeof(*region));
  if (region == NULL)
  {
    pthread_mutex_unlock(&kmm_lock);
    return -1;
  }

  if (take_free_region(kvma, size, region) != 0)
  {
    addr_t start = kvma->sbrk;
    if (inc_vma_limit_mm(caller, kmm, vmaid, size) != 0)
    {
      free(region);
      pthread_mutex_unlock(&kmm_lock);
      return -1;
    }
    *region = (struct vm_rg_struct){.vmaid = vmaid, .rg_start = start, .rg_end = kvma->sbrk};
  }

  /* The shared heap and its RAM frames may have backed a different PID. */
  for (addr_t addr = region->rg_start; addr < region->rg_end; addr++)
  {
    if (pg_setval(kmm, addr, 0, caller) != 0)
    {
      insert_free_region(kvma, region);
      pthread_mutex_unlock(&kmm_lock);
      return -1;
    }
  }

  caller->kernel_regions[rgid] = region;
  *alloc_addr = region->rg_start;

  pthread_mutex_unlock(&kmm_lock);
  return 0;
}

int libkmem_release_regions(struct pcb_t *caller)
{
  if (caller == NULL || caller->krnl == NULL || caller->krnl->mm == NULL)
    return -1;

  pthread_mutex_lock(&kmm_lock);
  for (int rgid = 0; rgid < PAGING_MAX_SYMTBL_SZ; rgid++)
  {
    struct vm_rg_struct *region = caller->kernel_regions[rgid];
    if (region == NULL)
      continue;

    struct vm_area_struct *vma = get_vma_by_num(caller->krnl->mm, region->vmaid);
    if (vma == NULL)
    {
      pthread_mutex_unlock(&kmm_lock);
      return -1;
    }
    caller->kernel_regions[rgid] = NULL;
    insert_free_region(vma, region);
  }
  pthread_mutex_unlock(&kmm_lock);
  return 0;
}

static struct vm_rg_struct *owned_region(struct pcb_t *caller, struct mm_struct *mm,
                                        uint32_t rgid)
{
  if (mm == NULL || rgid >= PAGING_MAX_SYMTBL_SZ)
    return NULL;
  if (mm == caller->krnl->mm)
    return caller->kernel_regions[rgid];
  return get_symrg_byid(mm, (int)rgid);
}


/*dma_region_mm - a register id names a user region, or else a kmalloc region
 *@caller: caller
 *@rgid: memory region ID
 *@rg: return the region
 */
static struct mm_struct *dma_region_mm(struct pcb_t *caller, uint32_t rgid, struct vm_rg_struct **rg)
{
  struct mm_struct *mms[2] = { caller->mm, caller->krnl->mm };
  int i;

  for (i = 0; i < 2; i++)
  {
    struct vm_rg_struct *r = owned_region(caller, mms[i], rgid);
    if (r != NULL && r->rg_end > r->rg_start)
    {
      *rg = r;
      return mms[i];
    }
  }
  return NULL;
}

/*dma_phys - translate a virtual address of mm to a MEMRAM physical address */
static int dma_phys(struct pcb_t *caller, struct mm_struct *mm, addr_t vaddr,
                    addr_t *paddr, addr_t excluded_fpn)
{
  addr_t fpn;

  if (get_page(mm, LM_PGN(vaddr), &fpn, caller, excluded_fpn) != 0)
    return -1;

  *paddr = (addr_t)fpn * LM_PAGESZ + LM_OFFST(vaddr);
  return 0;
}

/*libmem_dma_memcpy - DMA memcpy
 *@caller: caller
 *@src: source region
 *@dst: destination region
 *@offset: memory offset
 *@size: copied data size
 */
int libmem_dma_memcpy(struct pcb_t *caller, uint32_t src, uint32_t dst, uint32_t offset, uint32_t size)
{
  struct vm_rg_struct *srg = NULL, *drg = NULL;
  struct mm_struct *smm, *dmm;
  struct krnl_t *krnl;
  addr_t done = 0;
  int ret = 0, submitted = 0;

  if (caller == NULL || caller->mm == NULL || (krnl = caller->krnl) == NULL || krnl->mm == NULL)
    return -1;
  if (size == 0)
    return 0;

  pthread_mutex_lock(&mmvm_lock);
  pthread_mutex_lock(&kmm_lock);

  smm = dma_region_mm(caller, src, &srg);
  dmm = dma_region_mm(caller, dst, &drg);
  if (smm == NULL || dmm == NULL ||
      !region_contains(srg, offset, size) || !region_contains(drg, offset, size))
    ret = -1;

  /* do_dma only queues the copy; the wait below makes DMA_MEMCPY finish
   * before the next instruction (no scheduler support to block the process) */
  while (ret == 0 && done < size)
  {
    /* One descriptor per physically contiguous piece: split at page boundaries */
    addr_t sva = srg->rg_start + offset + done;
    addr_t dva = drg->rg_start + offset + done;
    addr_t chunk = size - done, spa, dpa;

    if (LM_PAGESZ - LM_OFFST(sva) < chunk)
      chunk = LM_PAGESZ - LM_OFFST(sva);
    if (LM_PAGESZ - LM_OFFST(dva) < chunk)
      chunk = LM_PAGESZ - LM_OFFST(dva);

    /* do_dma (M5) receives MEMRAM physical addresses, already validated */
    if (dma_phys(caller, smm, sva, &spa, (addr_t)-1) != 0 ||
        dma_phys(caller, dmm, dva, &dpa, spa / LM_PAGESZ) != 0)
      ret = -1;
    else if (do_dma(caller, spa, dpa, chunk) != 0)
      ret = -1;
    else
      submitted = 1;
    done += chunk;
  }

  pthread_mutex_unlock(&kmm_lock);
  pthread_mutex_unlock(&mmvm_lock);

  /* Wait outside the locks so other CPUs keep running; also collects pieces
   * already queued when a later piece failed */
  if (submitted && dma_wait_pid(caller->pid) != DMA_OK)
    ret = -1;
  return ret;
}


static int copy_regions(struct pcb_t *caller, struct mm_struct *source_mm,
                        struct mm_struct *destination_mm, uint32_t source,
                        uint32_t destination, addr_t offset, addr_t size)
{
  pthread_mutex_lock(&mmvm_lock);
  pthread_mutex_lock(&kmm_lock);

  int result = -1;
  struct vm_rg_struct *from = owned_region(caller, source_mm, source);
  struct vm_rg_struct *to = owned_region(caller, destination_mm, destination);
  if (region_contains(from, offset, size) && region_contains(to, offset, size))
  {
    result = 0;
    for (addr_t i = 0; i < size; i++)
    {
      BYTE value;
      if (pg_getval(source_mm, from->rg_start + offset + i, &value, caller) != 0 ||
          pg_setval(destination_mm, to->rg_start + offset + i, value, caller) != 0)
      {
        result = -1;
        break;
      }
    }
  }

  pthread_mutex_unlock(&kmm_lock);
  pthread_mutex_unlock(&mmvm_lock);
  return result;
}

int libkmem_copy_from_user(struct pcb_t *caller, uint32_t source, uint32_t destination,
                           uint32_t offset, uint32_t size)
{
  if (caller == NULL || caller->krnl == NULL)
    return -1;

  return copy_regions(caller, caller->mm, caller->krnl->mm, source, destination, offset, size);
}

int libkmem_copy_to_user(struct pcb_t *caller, uint32_t source, uint32_t destination,
                         uint32_t offset, uint32_t size)
{
  if (caller == NULL || caller->krnl == NULL)
    return -1;

  return copy_regions(caller, caller->krnl->mm, caller->mm, source, destination, offset, size);
}

/*__read_kernel_mem - read value in kernel region memory
 *@caller: caller
 *@vmaid: ID vm area to alloc memory region
 *@rgid: memory region ID (used to identify variable in symbole table)
 *@offset: offset to acess in memory region
 *@value: data value
 */
int __read_kernel_mem(struct pcb_t *caller, int vmaid, int rgid, addr_t offset, BYTE *data)
{
  if (caller == NULL || caller->krnl == NULL)
    return -1;
  struct mm_struct *kmm = caller->krnl->mm;
  int ret = -1;

  pthread_mutex_lock(&kmm_lock);
  struct vm_rg_struct *rg = owned_region(caller, kmm, rgid);
  if (get_vma_by_num(kmm, vmaid) != NULL && region_contains(rg, offset, 1) && rg->vmaid == vmaid)
    ret = pg_getval(kmm, rg->rg_start + offset, data, caller);
  pthread_mutex_unlock(&kmm_lock);

  return ret;
}

/*__write_kernel_mem - write a kernel region memory
 *@caller: caller
 *@vmaid: ID vm area to alloc memory region
 *@rgid: memory region ID (used to identify variable in symbole table)
 *@offset: offset to acess in memory region
 *@value: data value
 */
int __write_kernel_mem(struct pcb_t *caller, int vmaid, int rgid, addr_t offset, BYTE value)
{
  if (caller == NULL || caller->krnl == NULL)
    return -1;
  struct mm_struct *kmm = caller->krnl->mm;
  int ret = -1;

  pthread_mutex_lock(&kmm_lock);
  struct vm_rg_struct *rg = owned_region(caller, kmm, rgid);
  if (get_vma_by_num(kmm, vmaid) != NULL && region_contains(rg, offset, 1) && rg->vmaid == vmaid)
    ret = pg_setval(kmm, rg->rg_start + offset, value, caller);
  pthread_mutex_unlock(&kmm_lock);

  return ret;
}

/*__read_user_mem - read value in user region memory
 *@caller: caller
 *@vmaid: ID vm area to alloc memory region
 *@rgid: memory region ID (used to identify variable in symbole table)
 *@offset: offset to acess in memory region
 *@value: data value
 */
int __read_user_mem(struct pcb_t *caller, int vmaid, int rgid, addr_t offset, BYTE *data)
{
  /* Same checks and page access as a user read */
  return __read(caller, vmaid, rgid, offset, data);
}


/*__write_user_mem - write a user region memory
 *@caller: caller
 *@vmaid: ID vm area to alloc memory region
 *@rgid: memory region ID (used to identify variable in symbole table)
 *@offset: offset to acess in memory region
 *@value: data value
 */
int __write_user_mem(struct pcb_t *caller, int vmaid, int rgid, addr_t offset, BYTE value)
{
  /* Same checks and page access as a user write */
  return __write(caller, vmaid, rgid, offset, value);
}


/*free_pcb_memphy - collect all memphy of pcb
 *@caller: caller
 *@vmaid: ID vm area to alloc memory region
 *@incpgnum: number of page
 */
int free_pcb_memph(struct pcb_t *caller)
{
  struct vm_area_struct *vma;
  addr_t pgn;

  if (caller == NULL || caller->mm == NULL || caller->krnl == NULL)
    return -1;

  pthread_mutex_lock(&mmvm_lock);

  /* Only [vm_start, vm_end) of each area is mapped; give every frame back
   * to the device that holds it and clear the entry */
  for (vma = caller->mm->mmap; vma != NULL; vma = vma->vm_next)
  {
    for (pgn = LM_PGN(vma->vm_start); pgn < LM_PGN(vma->vm_end + LM_PAGESZ - 1); pgn++)
    {
      addr_t pte = pte_get_entry(caller->mm, pgn, caller);

      if (PAGING_PAGE_PRESENT(pte))
        MEMPHY_put_freefp(caller->krnl->mram, PAGING_FPN(pte));
      else if (pte & PAGING_PTE_SWAPPED_MASK)
        MEMPHY_put_freefp(caller->krnl->active_mswp, PAGING_PTE_SWP(pte));
      else
        continue; /* never mapped */

      pte_set_entry(caller->mm, pgn, 0, caller);
    }
  }

  pthread_mutex_unlock(&mmvm_lock);
  return 0;
}


/*find_victim_page - find victim page
 *@caller: caller
 *@pgn: return page number
 *
 */
int find_victim_page(struct mm_struct *mm, addr_t *retpgn)
{
  if (mm == NULL || retpgn == NULL)
    return -1;

  struct pgn_t *pg = mm->fifo_pgn;

  /* FIFO: enlist_pgn_node pushes new pages at the head,
   * so the oldest page (the victim) is the tail of the list */
  if (!pg)
  {
    return -1;
  }
  struct pgn_t *prev = NULL;
  while (pg->pg_next)
  {
    prev = pg;
    pg = pg->pg_next;
  }
  *retpgn = pg->pgn;

  /* Unlink the tail; if it was the only node, the list becomes empty */
  if (prev == NULL)
    mm->fifo_pgn = NULL;
  else
    prev->pg_next = NULL;

  free(pg);

  return 0;
}

/*get_free_vmrg_area - get a free vm region
 *@caller: caller
 *@vmaid: ID vm area to alloc memory region
 *@size: allocated size
 *
 */
int get_free_vmrg_area(struct pcb_t *caller, int vmaid, addr_t size,
                       struct vm_rg_struct *newrg)
{
  if (caller == NULL || newrg == NULL || size == 0)
    return -1;

  struct vm_area_struct *vma = get_vma_by_num(caller->mm, vmaid);
  if (vma == NULL)
    return -1;

  return take_free_region(vma, size, newrg);
}

// #endif
