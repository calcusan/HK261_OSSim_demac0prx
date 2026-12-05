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
#define LM_MAX_PGN PAGING64_MAX_PGN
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
  if (caller == NULL || caller->mm == NULL || alloc_addr == NULL || size == 0 ||
      vmaid < 0 || rgid < 0 || rgid >= PAGING_MAX_SYMTBL_SZ)
    return -1;

  pthread_mutex_lock(&mmvm_lock);

  struct vm_area_struct *cur_vma = get_vma_by_num(caller->mm, vmaid);
  if (cur_vma == NULL)
  {
    pthread_mutex_unlock(&mmvm_lock);
    return -1;
  }

  /* Reuse a free region. It lies below sbrk, so its pages are already mapped */
  struct vm_rg_struct rgnode;
  if (get_free_vmrg_area(caller, vmaid, size, &rgnode) == 0)
  {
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
  if (caller == NULL || caller->mm == NULL || rgid < 0 || rgid >= PAGING_MAX_SYMTBL_SZ)
    return -1;

  pthread_mutex_lock(&mmvm_lock);

  /* An empty slot means the region was never allocated or is already freed */
  if (caller->mm->symrgtbl[rgid].rg_start == 0 && caller->mm->symrgtbl[rgid].rg_end == 0)
  {
    pthread_mutex_unlock(&mmvm_lock);
    return -1;
  }

  struct vm_area_struct *cur_vma = get_vma_by_num(caller->mm, vmaid);
  if (cur_vma == NULL)
  {
    pthread_mutex_unlock(&mmvm_lock);
    return -1;
  }

  /* Manage the collect freed region to freerg_list */
  struct vm_rg_struct *rgnode = get_symrg_byid(caller->mm, rgid);
  struct vm_rg_struct *rgit = cur_vma->vm_freerg_list;
  struct vm_rg_struct *temp_next = NULL;

  while (rgit) {
     temp_next = rgit->rg_next;
     if (rgit->rg_end == rgnode->rg_start) {
       rgnode->rg_start = rgit->rg_start; 
       delist_vm_freerg_list(caller->mm, rgit); 
       //printf("here?\n");
       free(rgit); 
     } else if (rgit->rg_start == rgnode->rg_end) {
       rgnode->rg_end = rgit->rg_end; 
       delist_vm_freerg_list(caller->mm, rgit);
       //printf("or here?\n");
       free(rgit);
     }
     rgit = temp_next;
   }

  struct vm_rg_struct *freerg_node = malloc(sizeof(struct vm_rg_struct));
  freerg_node->rg_start = rgnode->rg_start;
  freerg_node->rg_end = rgnode->rg_end;
  freerg_node->rg_next = NULL;

  rgnode->rg_start = rgnode->rg_end = 0;
  rgnode->rg_next = NULL;

  /*enlist the obsoleted memory region */
  enlist_vm_freerg_list(caller->mm, freerg_node);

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

/*pg_getpage - get the page in ram
 *@mm: memory region
 *@pagenum: PGN
 *@framenum: return FPN
 *@caller: caller
 *
 */
int pg_getpage(struct mm_struct *mm, int pgn, int *fpn, struct pcb_t *caller)
{
  if (mm == NULL || pgn < 0 || pgn >= LM_MAX_PGN || fpn == NULL || caller == NULL) return -1;

  uint64_t pte = pte_get_entry(mm, pgn, caller);

  if (!PAGING_PAGE_PRESENT(pte))
  { /* Page is not online, make it actively living */
    addr_t vicpgn;
    addr_t vicpte;
    addr_t vicfpn, swpfpn;
    struct sc_regs regs;

    /* The target page currently lives in MEMSWP at this frame */
    addr_t tgtfpn = PAGING_PTE_SWP(pte);

    /* Find victim page (FIFO) */
    if (find_victim_page(mm, &vicpgn) == -1)
    {
      return -1;
    }

    /* Get free frame in MEMSWP */
    if (MEMPHY_get_freefp(caller->krnl->active_mswp, &swpfpn) == -1)
    {
      return -1;
    }

    /* The victim's RAM frame will hold the target page */
    vicpte = pte_get_entry(mm, vicpgn, caller);
    vicfpn = PAGING_FPN(vicpte);

    /* Copy victim frame to swap: SWP(vicfpn --> swpfpn)
     * SYSCALL 17 sys_memmap
     */
    regs.a1 = SYSMEM_SWP_OP;
    regs.a2 = vicfpn;
    regs.a3 = swpfpn;
    if (_syscall(caller->krnl, caller->pid, 17, &regs) != 0)
    {
      MEMPHY_put_freefp(caller->krnl->active_mswp, swpfpn);
      return -1; // syscall failed
    }

    /* Bring the target page in: MEMSWP[tgtfpn] --> MEMRAM[vicfpn] */
    __swap_cp_page(caller->krnl->active_mswp, tgtfpn, caller->krnl->mram, vicfpn);
    MEMPHY_put_freefp(caller->krnl->active_mswp, tgtfpn); /* target's swap frame is free again */

    /* Update page table */
    pte_set_swap(caller, vicpgn, caller->krnl->active_mswp_id, swpfpn); /* victim swapped out */
    pte_set_fpn(mm, pgn, vicfpn, caller);                         /* target now online */

    enlist_pgn_node(&mm->fifo_pgn, pgn);
  }

  *fpn = PAGING_FPN(pte_get_entry(mm, pgn, caller));

  return 0;
}

/*pg_getval - read value at given offset
 *@mm: memory region
 *@addr: virtual address to acess
 *@value: value
 *
 */
int pg_getval(struct mm_struct *mm, addr_t addr, BYTE *data, struct pcb_t *caller)
{
  int pgn = LM_PGN(addr);
  addr_t off = LM_OFFST(addr);
  int fpn;

  if (pg_getpage(mm, pgn, &fpn, caller) != 0)
    return -1; /* invalid page access */

  addr_t phyaddr = (addr_t)fpn * LM_PAGESZ + off;

  /* Async DMA: wait only if a transfer is still copying into this byte */
  if (dma_wait_range(caller->krnl->mram, phyaddr, 1, 0) != DMA_OK)
    return -1;

  /* MEMPHY READ: SYSCALL 17 sys_memmap with SYSMEM_IO_READ */
  struct sc_regs regs;
  regs.a1 = SYSMEM_IO_READ;
  regs.a2 = phyaddr;
  regs.a3 = -1;
  if (_syscall(caller->krnl, caller->pid, 17, &regs) != 0)
    return -1; // syscall failed

  *data = (BYTE)regs.a3;
  return 0;
}

/*pg_setval - write value to given offset
 *@mm: memory region
 *@addr: virtual address to acess
 *@value: value
 *
 */
int pg_setval(struct mm_struct *mm, addr_t addr, BYTE value, struct pcb_t *caller)
{
  int pgn = LM_PGN(addr);
  addr_t off = LM_OFFST(addr);
  int fpn;

  /* Get the page to MEMRAM, swap from MEMSWAP if needed */
  if (pg_getpage(mm, pgn, &fpn, caller) != 0)
    return -1; /* invalid page access */

  addr_t phyaddr = (addr_t)fpn * LM_PAGESZ + off;

  /* Async DMA: wait only if a transfer still reads or writes this byte */
  if (dma_wait_range(caller->krnl->mram, phyaddr, 1, 1) != DMA_OK)
    return -1;

  /* MEMPHY WRITE: SYSCALL 17 sys_memmap with SYSMEM_IO_WRITE */
  struct sc_regs regs;
  regs.a1 = SYSMEM_IO_WRITE;
  regs.a2 = phyaddr;
  regs.a3 = value;
  if (_syscall(caller->krnl, caller->pid, 17, &regs) != 0)
    return -1; // syscall failed

  return 0;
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
  if (currg == NULL || cur_vma == NULL || currg->rg_start + offset >= currg->rg_end)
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

  if (val == 0)
    *destination = data;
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
  if (currg == NULL || cur_vma == NULL || currg->rg_start + offset >= currg->rg_end)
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
  struct mm_struct *kmm = caller->krnl->mm;

  pthread_mutex_lock(&kmm_lock);

  struct vm_area_struct *kvma = get_vma_by_num(kmm, vmaid);
  if (kvma == NULL)
  {
    pthread_mutex_unlock(&kmm_lock);
    return -1;
  }

  /* Kernel memory is a simple continuous allocation (spec 2.2): take it at sbrk */
  addr_t old_sbrk = kvma->sbrk;

  /* shortcut: frames come from vm_map_ram, not guaranteed physically contiguous;
   * search a contiguous run in MEMRAM once alloc_pages_range is implemented */
  if (inc_vma_limit_mm(caller, kmm, vmaid, size) != 0)
  {
    pthread_mutex_unlock(&kmm_lock);
    return -1;
  }

  kmm->symrgtbl[rgid].rg_start = old_sbrk;
  kmm->symrgtbl[rgid].rg_end = old_sbrk + size;
  *alloc_addr = old_sbrk;

  pthread_mutex_unlock(&kmm_lock);
  return 0;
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
    struct vm_rg_struct *r = get_symrg_byid(mms[i], rgid);
    if (r != NULL && r->rg_end > r->rg_start)
    {
      *rg = r;
      return mms[i];
    }
  }
  return NULL;
}

/*dma_phys - translate a virtual address of mm to a MEMRAM physical address */
static int dma_phys(struct pcb_t *caller, struct mm_struct *mm, addr_t vaddr, addr_t *paddr)
{
  int fpn;

  if (pg_getpage(mm, LM_PGN(vaddr), &fpn, caller) != 0)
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
      srg->rg_start + offset + size > srg->rg_end ||
      drg->rg_start + offset + size > drg->rg_end)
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
    if (dma_phys(caller, smm, sva, &spa) != 0 || dma_phys(caller, dmm, dva, &dpa) != 0)
      ret = -1;
    else if (do_dma(caller, spa, dpa, chunk) != 0)
      ret = -1;
    else
      submitted = 1;
    done += chunk;
  }

  pthread_mutex_unlock(&kmm_lock);
  pthread_mutex_unlock(&mmvm_lock);

  /* Success: return now, the CPU runs on while the co-processor copies.
   * pg_getval/pg_setval wait only when they touch bytes still being copied.
   * Failure: collect the pieces already queued before reporting the error. */
  if (ret != 0 && submitted)
    dma_wait_pid(caller->pid);
  return ret;
}


int libkmem_copy_from_user(struct pcb_t *caller, uint32_t source, uint32_t destination, uint32_t offset, uint32_t size)
{
  BYTE b;
  uint32_t i;

  if (caller == NULL || caller->krnl == NULL || caller->krnl->mm == NULL)
    return -1;

  /* The kernel range was mapped by kmalloc; copy byte by byte, user -> kernel */
  for (i = 0; i < size; i++)
    if (__read_user_mem(caller, 0, source, offset + i, &b) != 0 ||
        __write_kernel_mem(caller, 0, destination, offset + i, b) != 0)
      return -1;

  return 0;
}

int libkmem_copy_to_user(struct pcb_t *caller, uint32_t source, uint32_t destination, uint32_t offset, uint32_t size)
{
  BYTE b;
  uint32_t i;

  if (caller == NULL || caller->krnl == NULL || caller->krnl->mm == NULL)
    return -1;

  /* Copy byte by byte, kernel -> user */
  for (i = 0; i < size; i++)
    if (__read_kernel_mem(caller, 0, source, offset + i, &b) != 0 ||
        __write_user_mem(caller, 0, destination, offset + i, b) != 0)
      return -1;

  return 0;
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
  struct mm_struct *kmm = caller->krnl->mm;
  int ret = -1;

  pthread_mutex_lock(&kmm_lock);
  struct vm_rg_struct *rg = get_symrg_byid(kmm, rgid);
  if (rg != NULL && get_vma_by_num(kmm, vmaid) != NULL && rg->rg_start + offset < rg->rg_end)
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
  struct mm_struct *kmm = caller->krnl->mm;
  int ret = -1;

  pthread_mutex_lock(&kmm_lock);
  struct vm_rg_struct *rg = get_symrg_byid(kmm, rgid);
  if (rg != NULL && get_vma_by_num(kmm, vmaid) != NULL && rg->rg_start + offset < rg->rg_end)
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
int get_free_vmrg_area(struct pcb_t *caller, int vmaid, addr_t size, struct vm_rg_struct *newrg)
{
  struct vm_area_struct *cur_vma = get_vma_by_num(caller->mm, vmaid);

  if (cur_vma == NULL)
    return -1;

  struct vm_rg_struct *rgit = cur_vma->vm_freerg_list;

  if (rgit == NULL)
    return -1;

  /* Probe unintialized newrg */
  newrg->rg_start = newrg->rg_end = -1;

  /* Traverse on list of free vm region to find a fit space */
  while (rgit != NULL)
  {
    if (rgit->rg_start + size <= rgit->rg_end)
    { /* Current region has enough space */
      newrg->rg_start = rgit->rg_start;
      newrg->rg_end = rgit->rg_start + size;

      /* Update left space in chosen region */
      if (rgit->rg_start + size < rgit->rg_end)
      {
        rgit->rg_start = rgit->rg_start + size;
      }
      else
      { /*Use up all space, remove current node */
        /*Clone next rg node */
        struct vm_rg_struct *nextrg = rgit->rg_next;

        /*Cloning */
        if (nextrg != NULL)
        {
          rgit->rg_start = nextrg->rg_start;
          rgit->rg_end = nextrg->rg_end;

          rgit->rg_next = nextrg->rg_next;

          free(nextrg);
        }
        else
        {                                /*End of free list */
          rgit->rg_start = rgit->rg_end; // dummy, size 0 region
          rgit->rg_next = NULL;
        }
      }
      break;
    }
    else
    {
      rgit = rgit->rg_next; // Traverse next rg
    }
  }

  if (newrg->rg_start == -1) // new region not found
    return -1;

  return 0;
}

// #endif
