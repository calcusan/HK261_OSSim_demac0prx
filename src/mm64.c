/*
 * Copyright (C) 2026 pdnguyen of HCMC University of Technology VNU-HCM
 */

/* LamiaAtrium release
 * Source Code License Grant: The authors hereby grant to Licensee
 * personal permission to use and modify the Licensed Source Code
 * for the sole purpose of studying while attending the course CO2018.
 */

/*
 * PAGING based Memory Management
 * Memory management unit mm/mm.c
 */

#include "mm64.h"
#include <inttypes.h>
#include <stdlib.h>
#include <stdio.h>
#include <time.h>
#include <stdlib.h>

#if defined(MM64)

/*
 * init_pte - Initialize PTE entry
 */
int init_pte(addr_t *pte,
             int pre,    // present
             addr_t fpn,    // FPN
             int drt,    // dirty
             int swp,    // swap
             int swptyp, // swap type
             addr_t swpoff) // swap offset
{
  if (pte == NULL)
    return -1;

  if (pre != 0) {
    addr_t value = 0;
    if (swp == 0) { // Non swap ~ page online
      addr_t max_fpn = PAGING_PTE_FPN_MASK >> PAGING_PTE_FPN_LOBIT;
      if (fpn > max_fpn)
        return -1;  // Invalid setting

      /* Valid setting with FPN */
      SETBIT(value, PAGING_PTE_PRESENT_MASK);
      SETVAL(value, fpn, PAGING_PTE_FPN_MASK, PAGING_PTE_FPN_LOBIT);
      if (drt != 0)
        SETBIT(value, PAGING_PTE_DIRTY_MASK);
    }
    else
    { // page swapped
      addr_t max_swap_type = PAGING_PTE_SWPTYP_MASK >> PAGING_PTE_SWPTYP_LOBIT;
      addr_t max_swap_offset = PAGING_PTE_SWPOFF_MASK >> PAGING_PTE_SWPOFF_LOBIT;
      if (swptyp < 0 || (addr_t)swptyp > max_swap_type || swpoff > max_swap_offset)
        return -1;

      SETBIT(value, PAGING_PTE_PRESENT_MASK);
      SETBIT(value, PAGING_PTE_SWAPPED_MASK);
      SETVAL(value, swptyp, PAGING_PTE_SWPTYP_MASK, PAGING_PTE_SWPTYP_LOBIT);
      SETVAL(value, swpoff, PAGING_PTE_SWPOFF_MASK, PAGING_PTE_SWPOFF_LOBIT);
    }
    *pte = value;
  }

  return 0;
}


/*
 * get_pd_from_pagenum - Parse address to 5 page directory level
 * @pgn   : pagenumer
 * @pgd   : page global directory
 * @p4d   : page level directory
 * @pud   : page upper directory
 * @pmd   : page middle directory
 * @pt    : page table 
 */
int get_pd_from_address(addr_t addr, addr_t* pgd, addr_t* p4d, addr_t* pud, addr_t* pmd, addr_t* pt)
{
	if (pgd == NULL || p4d == NULL || pud == NULL || pmd == NULL || pt == NULL)
		return -1;

	/* Extract page direactories */
	*pgd = (addr&PAGING64_ADDR_PGD_MASK)>>PAGING64_ADDR_PGD_LOBIT;
	*p4d = (addr&PAGING64_ADDR_P4D_MASK)>>PAGING64_ADDR_P4D_LOBIT;
	*pud = (addr&PAGING64_ADDR_PUD_MASK)>>PAGING64_ADDR_PUD_LOBIT;
	*pmd = (addr&PAGING64_ADDR_PMD_MASK)>>PAGING64_ADDR_PMD_LOBIT;
	*pt = (addr&PAGING64_ADDR_PT_MASK)>>PAGING64_ADDR_PT_LOBIT;

	/* TODO: implement the page direactories mapping */

	return 0;
}

/*
 * get_pd_from_pagenum - Parse page number to 5 page directory level
 * @pgn   : pagenumer
 * @pgd   : page global directory
 * @p4d   : page level directory
 * @pud   : page upper directory
 * @pmd   : page middle directory
 * @pt    : page table 
 */
int get_pd_from_pagenum(addr_t pgn, addr_t* pgd, addr_t* p4d, addr_t* pud, addr_t* pmd, addr_t* pt)
{
	if (pgn > (UINT64_MAX >> PAGING64_ADDR_PT_SHIFT))
		return -1;

	/* Shift the address to get page num and perform the mapping*/
	return get_pd_from_address(pgn << PAGING64_ADDR_PT_SHIFT,
                         pgd,p4d,pud,pmd,pt);
}

static int is_canonical_address(addr_t addr)
{
  addr_t upper_bits = addr >> PAGING64_CPU_BUS_WIDTH;
  if ((addr & BIT_ULL(PAGING64_ADDR_PGD_HIBIT)) == 0)
    return upper_bits == 0;

  return upper_bits == (UINT64_MAX >> PAGING64_CPU_BUS_WIDTH);
}

struct pte_walk_result {
  addr_t *pte;
  addr_t *parent_entry;
  addr_t *new_tables[4];
  int first_level;
  unsigned int parent_reads;
};

static addr_t *allocate_page_table(void)
{
  addr_t *table = malloc(PAGING64_TABLE_ENTRIES * sizeof(*table));
  if (table == NULL)
    return NULL;

  for (size_t i = 0; i < PAGING64_TABLE_ENTRIES; i++)
    table[i] = 0;

  return table;
}

static int create_pte_branch(addr_t *parent_entry, const addr_t index[5],
                             int first_level, struct pte_walk_result *result)
{
  addr_t **new_tables = result->new_tables;

  for (int level = first_level; level < 4; level++) {
    new_tables[level] = allocate_page_table();
    if (new_tables[level] == NULL) {
      for (int i = first_level; i < level; i++)
        free(new_tables[i]);
      return -1;
    }
  }

  for (int level = first_level; level < 3; level++) {
    new_tables[level][index[level + 1]] = (addr_t)(uintptr_t)new_tables[level + 1];
  }

  *parent_entry = (addr_t)(uintptr_t)new_tables[first_level];
  result->pte = &new_tables[3][index[4]];
  result->parent_entry = parent_entry;
  result->first_level = first_level;
  return 0;
}

static int walk_to_pte(struct mm_struct *mm, addr_t pgn, int create_tables,
                       struct pte_walk_result *result)
{
  addr_t index[5];
  result->pte = NULL;
  result->parent_entry = NULL;
  result->parent_reads = 0;

  if (mm == NULL || mm->pgd == NULL)
    return -1;

  if (get_pd_from_pagenum(pgn, &index[0], &index[1], &index[2],
                         &index[3], &index[4]) != 0)
    return -1;
  if (!is_canonical_address(pgn << PAGING64_ADDR_PT_SHIFT))
    return -1;

  addr_t *table = mm->pgd;
  for (int level = 0; level < 4; level++) {
    addr_t *entry = &table[index[level]];
    addr_t next = *entry;
    result->parent_reads++;
    if (next == 0) {
      if (!create_tables)
        return 0;

      return create_pte_branch(entry, index, level, result);
    }

    table = (addr_t *)(uintptr_t)next;
  }

  result->pte = &table[index[4]];
  return 0;
}


/*
 * pte_set_swap - Set PTE entry for swapped page
 * @pte    : target page table entry (PTE)
 * @swptyp : swap type
 * @swpoff : swap offset
 */
int pte_set_swap(struct pcb_t *caller, addr_t pgn, int swptyp, addr_t swpoff)
{
  if (caller == NULL)
    return -1;

  addr_t value;
  if (init_pte(&value, 1, 0, 0, 1, swptyp, swpoff) != 0)
    return -1;
  CLRBIT(value, PAGING_PTE_PRESENT_MASK);

  /* Get value from the system */
  /* TODO Perform multi-level page mapping */
  return pte_set_entry(caller->mm, pgn, value, caller);
}

/*
 * pte_set_fpn - Set PTE entry for on-line page
 * @pte   : target page table entry (PTE)
 * @fpn   : frame page number (FPN)
 * @caller: caller
 */
int pte_set_fpn(struct mm_struct *mm, addr_t pgn, addr_t fpn, struct pcb_t *caller)
{
  addr_t value;
  if (init_pte(&value, 1, fpn, 0, 0, 0, 0) != 0)
    return -1;

  /* Get value from the system */
  /* TODO Perform multi-level page mapping */
  return pte_set_entry(mm, pgn, value, caller);
}


/* Get PTE page table entry
 * @caller : caller
 * @pgn    : page number
 * @caller: caller
 * @ret    : page table entry
 **/
addr_t pte_get_entry(struct mm_struct *mm, addr_t pgn, struct pcb_t *caller)
{
  (void)caller;

  struct pte_walk_result result;
  if (walk_to_pte(mm, pgn, 0, &result) != 0)
    return 0;

  addr_t entry = result.pte != NULL ? *result.pte : 0;
  unsigned int reads = result.parent_reads + (result.pte != NULL);
  __atomic_fetch_add(&mm->pte_lookups_by_depth[reads - 1], 1, __ATOMIC_RELAXED);
  return entry;
}

/* Set PTE page table entry
 * @caller : caller
 * @pgn    : page number
 * @ret    : page table entry
 **/
int pte_set_entry(struct mm_struct *mm, addr_t pgn, uint64_t pte_val, struct pcb_t *caller)
{
  (void)caller;

  /* Get value from the system */
  /* TODO Perform multi-level page mapping */
  struct pte_walk_result result;
  if (walk_to_pte(mm, pgn, pte_val != 0, &result) != 0)
    return -1;

  if (result.pte != NULL)
    *result.pte = pte_val;

  return 0;
}

/*
 * vmap_pgd_memset - map a range of page at aligned address
 */
int vmap_pgd_memset(struct pcb_t *caller,           // process call
                    addr_t addr,                       // start address which is aligned to pagesz
                    int pgnum)                      // num of mapping page
{
  //int pgit = 0;
  //uint64_t pattern = 0xdeadbeef;

  /* TODO memset the page table with given pattern
   */

  (void)caller;
  (void)addr;
  (void)pgnum;
  return 0;
}

static int page_range_end(addr_t start, int pages, addr_t *end)
{
  if (pages <= 0 || !is_canonical_address(start) || PAGING64_ADDR_OFFST(start) != 0 ||
      (addr_t)pages > (UINT64_MAX - start) / PAGING64_PAGESZ)
    return -1;

  addr_t limit = start + (addr_t)pages * PAGING64_PAGESZ;
  if (!is_canonical_address(limit - 1))
    return -1;

  *end = limit;
  return 0;
}

static addr_t map_page_range(struct mm_struct *mm, addr_t addr, int pgnum,
                            struct framephy_struct *frames, struct vm_rg_struct *ret_rg)
{
  addr_t end;
  if (mm == NULL || mm->pgd == NULL || frames == NULL || ret_rg == NULL ||
      page_range_end(addr, pgnum, &end) != 0)
    return (addr_t)-1;

  struct pte_walk_result *pages;
  if ((size_t)pgnum > SIZE_MAX / sizeof(*pages))
    return (addr_t)-1;
  pages = malloc((size_t)pgnum * sizeof(*pages));
  if (pages == NULL)
    return (addr_t)-1;

  addr_t first_pgn = addr >> PAGING64_ADDR_PT_SHIFT;
  int mapped;
  for (mapped = 0; mapped < pgnum; mapped++) {
    addr_t value;
    if (frames == NULL || init_pte(&value, 1, frames->fpn, 0, 0, 0, 0) != 0)
      break;

    struct pte_walk_result *page = &pages[mapped];
    if (walk_to_pte(mm, first_pgn + mapped, 1, page) != 0 || *page->pte != 0)
      break;

    *page->pte = value;
    frames = frames->fp_next;
  }

  if (mapped < pgnum) {
    for (int i = mapped - 1; i >= 0; i--) {
      struct pte_walk_result *page = &pages[i];
      *page->pte = 0;
      if (page->parent_entry != NULL) {
        *page->parent_entry = 0;
        for (int level = 3; level >= page->first_level; level--)
          free(page->new_tables[level]);
      }
    }
    free(pages);
    return (addr_t)-1;
  }

  free(pages);

  ret_rg->rg_start = addr;
  ret_rg->rg_end = end;

  return 0;
}

/*
 * vmap_page_range - map a range of page at aligned address
 */
addr_t vmap_page_range(struct pcb_t *caller,           // process call
                    addr_t addr,                       // start address which is aligned to pagesz // start
                    int pgnum,                      // num of mapping page
                    struct framephy_struct *frames, // list of the mapped frames
                    struct vm_rg_struct *ret_rg)    // return mapped region, the real mapped fp
{                                                   // no guarantee all given pages are mapped
//struct framephy_struct *fpit;
//int pgit = 0;
//addr_t pgn;

  /* TODO: update the rg_end and rg_start of ret_rg
  //ret_rg->rg_end =  ....
  //ret_rg->rg_start = ...
  //ret_rg->vmaid = ...
  */

  /* TODO map range of frame to address space
   *      [addr to addr + pgnum*PAGING_PAGESZ
   *      in page table caller->krnl->mm->pgd,
   *                    caller->krnl->mm->pud...
   *                    ...
   */
  if (caller == NULL)
    return (addr_t)-1;

  return map_page_range(caller->mm, addr, pgnum, frames, ret_rg);
}

static void free_page_nodes(struct pgn_t *pages)
{
  while (pages != NULL) {
    struct pgn_t *next = pages->pg_next;
    free(pages);
    pages = next;
  }
}

static int release_ram_frames(struct memphy_struct *ram, struct framephy_struct *frames)
{
  int result = 0;
  while (frames != NULL) {
    struct framephy_struct *frame = frames;
    frames = frame->fp_next;

    if (MEMPHY_put_freefp(ram, frame->fpn) != 0)
      result = -1;
    free(frame);
  }
  return result;
}

enum { RAM_OUT_OF_FRAMES = -3000 };

/*
 * alloc_pages_range - allocate req_pgnum of frame in ram
 * @caller    : caller
 * @req_pgnum : request page num
 * @frm_lst   : frame list
 */

addr_t alloc_pages_range(struct pcb_t *caller, int req_pgnum, struct framephy_struct **frm_lst)
{
  //addr_t fpn;
  //int pgit;
  //struct framephy_struct *newfp_str = NULL;
  //struct framephy_struct **cur = frm_lst;

  if (frm_lst == NULL)
    return (addr_t)-1;
  *frm_lst = NULL;
  if (caller == NULL || caller->krnl == NULL || caller->krnl->mram == NULL || req_pgnum <= 0)
    return (addr_t)-1;

  /* TODO: allocate the page
  //caller-> ...
  //frm_lst-> ...
  */
  struct memphy_struct *ram = caller->krnl->mram;
  struct framephy_struct *head = NULL;
  struct framephy_struct *tail = NULL;
  int error = -1;
  int acquired;
  for (acquired = 0; acquired < req_pgnum; acquired++) {
    // TODO: allocate the page
    struct framephy_struct *frame = malloc(sizeof(*frame));
    if (frame == NULL)
      break;

    addr_t fpn = (addr_t)-1;
    if (MEMPHY_get_freefp(ram, &fpn) != 0) {
      /* Out of memory */
      // TODO: ERROR CODE of obtaining somes but not enough frames
      error = RAM_OUT_OF_FRAMES;
      free(frame);
      break;
    }
    if (fpn == (addr_t)-1) {
      free(frame);
      break;
    }

    frame->fpn = fpn;
    frame->owner = caller->mm;
    frame->fp_next = NULL;
    if (tail == NULL)
      head = frame;
    else
      tail->fp_next = frame;
    tail = frame;
  }

  if (acquired < req_pgnum) {
    if (release_ram_frames(ram, head) != 0)
      return (addr_t)-1;
    return (addr_t)error;
  }

  *frm_lst = head;
  /* End TODO */
  return 0;
}

static int ram_range_fits(struct mm_struct *mm, addr_t astart, addr_t aend,
                         addr_t mapstart, int count, struct vm_rg_struct *ret_rg)
{
  addr_t end;
  if (mm == NULL || mm->pgd == NULL || ret_rg == NULL)
    return 0;
  if (page_range_end(mapstart, count, &end) != 0)
    return 0;
  return INCLUDE(astart, aend, mapstart, end);
}

static addr_t map_ram_range(struct pcb_t *caller, struct mm_struct *mm,
                            addr_t astart, addr_t aend, addr_t mapstart, int count,
                            struct vm_rg_struct *ret_rg)
{
  if (!ram_range_fits(mm, astart, aend, mapstart, count, ret_rg))
    return (addr_t)-1;

  struct framephy_struct *frames = NULL;
  if (alloc_pages_range(caller, count, &frames) != 0)
    return (addr_t)-1;

  /* Allocate all replacement metadata before changing the page tables. */
  struct pgn_t *new_pages = NULL;
  struct pgn_t **next = &new_pages;
  addr_t first_pgn = mapstart >> PAGING64_ADDR_PT_SHIFT;
  int remaining = count;
  while (remaining > 0) {
    if (enlist_pgn_node(next, first_pgn + (addr_t)(remaining - 1)) != 0)
      break;
    next = &(*next)->pg_next;
    remaining--;
  }

  if (remaining != 0 || map_page_range(mm, mapstart, count, frames, ret_rg) != 0) {
    free_page_nodes(new_pages);
    release_ram_frames(caller->krnl->mram, frames);
    return (addr_t)-1;
  }

  *next = mm->fifo_pgn;
  mm->fifo_pgn = new_pages;
  while (frames != NULL) {
    struct framephy_struct *next = frames->fp_next;
    free(frames);
    frames = next;
  }
  return 0;
}

/*
 * vm_map_ram - do the mapping all vm are to ram storage device
 * @caller    : caller
 * @astart    : vm area start
 * @aend      : vm area end
 * @mapstart  : start mapping point
 * @incpgnum  : number of mapped page
 * @ret_rg    : returned region
 */
addr_t vm_map_ram(struct pcb_t *caller, addr_t astart, addr_t aend, addr_t mapstart, int incpgnum, struct vm_rg_struct *ret_rg)
{
  if (caller == NULL || caller->krnl == NULL)
    return (addr_t)-1;
  /* VMA growth supplies its bounds but does not forward the target mm. */
  if (OVERLAP(astart, aend, PAGING64_KERNEL_HEAP_START, PAGING64_KERNEL_HEAP_END)) {
    struct mm_struct *kernel_mm = caller->krnl->mm;
    const struct vm_area_struct *heap = kernel_mm != NULL ? kernel_mm->mmap : NULL;
    if (astart != PAGING64_KERNEL_HEAP_START || aend > PAGING64_KERNEL_HEAP_END ||
        heap == NULL || heap->vm_start != astart || heap->vm_end != mapstart)
      return (addr_t)-1;

    return map_ram_range(caller, kernel_mm, astart, aend, mapstart, incpgnum, ret_rg);
  }

  return map_ram_range(caller, caller->mm, astart, aend, mapstart, incpgnum, ret_rg);
}

addr_t vm_map_kernel(struct pcb_t *caller, addr_t astart, addr_t aend, addr_t mapstart,
                     int incpgnum, struct vm_rg_struct *ret_rg)
{
  if (caller == NULL || caller->krnl == NULL)
    return (addr_t)-1;
  return map_ram_range(caller, caller->krnl->mm, astart, aend, mapstart, incpgnum, ret_rg);
}

/* Swap copy content page from source frame to destination frame
 * @mpsrc  : source memphy
 * @srcfpn : source physical page number (FPN)
 * @mpdst  : destination memphy
 * @dstfpn : destination physical page number (FPN)
 **/
int __swap_cp_page(struct memphy_struct *mpsrc, addr_t srcfpn,
                   struct memphy_struct *mpdst, addr_t dstfpn)
{
  int cellidx;
  addr_t addrsrc, addrdst;
  if (mpsrc == NULL || mpdst == NULL ||
      mpsrc->storage == NULL || mpdst->storage == NULL ||
      mpsrc->maxsz < PAGING64_PAGESZ || mpdst->maxsz < PAGING64_PAGESZ)
    return -1;
  if (srcfpn >= (addr_t)(mpsrc->maxsz / PAGING64_PAGESZ) ||
      dstfpn >= (addr_t)(mpdst->maxsz / PAGING64_PAGESZ))
    return -1;

#ifdef MM64
  for (cellidx = 0; cellidx < PAGING64_PAGESZ; cellidx++)
  {
    addrsrc = srcfpn * PAGING64_PAGESZ + cellidx;
    addrdst = dstfpn * PAGING64_PAGESZ + cellidx;
#else
  for (cellidx = 0; cellidx < PAGING64_PAGESZ; cellidx++)
  {
    addrsrc = srcfpn * PAGING64_PAGESZ + cellidx;
    addrdst = dstfpn * PAGING64_PAGESZ + cellidx;
#endif

    BYTE data;
    if (MEMPHY_read(mpsrc, addrsrc, &data) != 0)
      return -1;
    if (MEMPHY_write(mpdst, addrdst, data) != 0)
      return -1;
  }

  return 0;
}

/*
 *Initialize a empty Memory Management instance
 * @mm:     self mm
 * @caller: process owner, or NULL for the kernel's address space
 */
int init_mm(struct mm_struct *mm, struct pcb_t *caller)
{
  if (mm == NULL) {
    return -1;
  }

  mm->pgd = NULL;
  mm->p4d = NULL;
  mm->pud = NULL;
  mm->pmd = NULL;
  mm->pt = NULL;
  for (size_t level = 0; level < PAGING64_LEVELS; level++)
    mm->pte_lookups_by_depth[level] = 0;
  mm->mmap = NULL;
  mm->fifo_pgn = NULL;
  mm->kcpooltbl = NULL;
  for (int i = 0; i < PAGING_MAX_SYMTBL_SZ; i++) {
    mm->symrgtbl[i].vmaid = 0;
    mm->symrgtbl[i].rg_start = 0;
    mm->symrgtbl[i].rg_end = 0;
    mm->symrgtbl[i].rg_next = NULL;
  }

  struct vm_area_struct *vma0 = malloc(sizeof(struct vm_area_struct));
  if (vma0 == NULL) {
    return -1;
  }

  /* TODO init page table directory */
   //mm->pgd = ...
   //mm->p4d = ...
   //mm->pud = ...
   //mm->pmd = ...
   //mm->pt = ...
  addr_t *pgd = allocate_page_table();
  if (pgd == NULL) {
    free(vma0);
    return -1;
  }

  /* By default the owner comes with at least one vma */
  vma0->vm_id = 0;
  vma0->vm_start = caller == NULL ? PAGING64_KERNEL_HEAP_START : 0;
  vma0->vm_end = vma0->vm_start;
  vma0->sbrk = vma0->vm_start;
  vma0->vm_freerg_list = NULL;
  struct vm_rg_struct *first_rg = init_vm_rg(vma0->vm_start, vma0->vm_end);
  if (first_rg == NULL) {
    free(vma0);
    free(pgd);
    return -1;
  }
  enlist_vm_rg_node(&vma0->vm_freerg_list, first_rg);

  /* TODO update VMA0 next */
  // vma0->next = ...
  vma0->vm_next = NULL;

  /* Point vma owner backward */
  //vma0->vm_mm = mm;
  vma0->vm_mm = mm;

  /* TODO: update mmap */
  //mm->mmap = ...
  //mm->symrgtbl = ...
  //mm->kcpooltbl
  mm->pgd = pgd;
  mm->mmap = vma0;

  return 0;
}

static int release_pte_backing(addr_t entry, struct krnl_t *krnl)
{
  if (entry & PAGING_PTE_SWAPPED_MASK) {
    addr_t device_id = PAGING_PTE_SWPTYP(entry);
    if (device_id >= PAGING_MAX_MMSWP || krnl->mswp == NULL || krnl->mswp[device_id] == NULL)
      return -1;
    return MEMPHY_put_freefp(krnl->mswp[device_id], PAGING_PTE_SWP(entry));
  }
  if (PAGING_PAGE_PRESENT(entry)) {
    if (krnl->mram == NULL)
      return -1;
    return MEMPHY_put_freefp(krnl->mram, PAGING_FPN(entry));
  }
  return 0;
}

static int destroy_page_table(addr_t *table, int level, struct krnl_t *krnl)
{
  int result = 0;
  for (size_t index = 0; index < PAGING64_TABLE_ENTRIES; index++) {
    addr_t entry = table[index];
    if (entry == 0)
      continue;

    int released = level == 4
      ? release_pte_backing(entry, krnl)
      : destroy_page_table((addr_t *)(uintptr_t)entry, level + 1, krnl);
    if (released == 0)
      table[index] = 0;
    else
      result = -1;
  }
  if (result == 0)
    free(table);
  return result;
}

int destroy_mm(struct mm_struct *mm, struct krnl_t *krnl)
{
  if (mm == NULL || krnl == NULL)
    return -1;

  /* Failed leaves remain reachable. Successful releases are not retried. */
  if (mm->pgd != NULL && destroy_page_table(mm->pgd, 0, krnl) != 0)
    return -1;

  struct vm_area_struct *vma = mm->mmap;
  while (vma != NULL) {
    struct vm_rg_struct *region = vma->vm_freerg_list;
    while (region != NULL) {
      struct vm_rg_struct *next = region->rg_next;
      free(region);
      region = next;
    }

    struct vm_area_struct *next = vma->vm_next;
    free(vma);
    vma = next;
  }
  free_page_nodes(mm->fifo_pgn);
  free(mm->kcpooltbl);
  *mm = (struct mm_struct){0};
  return 0;
}

struct vm_rg_struct *init_vm_rg(addr_t rg_start, addr_t rg_end)
{
  if (rg_start > rg_end)
    return NULL;

  struct vm_rg_struct *rgnode = malloc(sizeof(struct vm_rg_struct));
  if (rgnode == NULL)
    return NULL;

  rgnode->vmaid = 0;
  rgnode->rg_start = rg_start;
  rgnode->rg_end = rg_end;
  rgnode->rg_next = NULL;

  return rgnode;
}

int enlist_vm_rg_node(struct vm_rg_struct **rglist, struct vm_rg_struct *rgnode)
{
  if (rglist == NULL || rgnode == NULL)
    return -1;

  rgnode->rg_next = *rglist;
  *rglist = rgnode;

  return 0;
}

int enlist_pgn_node(struct pgn_t **plist, addr_t pgn)
{
  if (plist == NULL)
    return -1;

  struct pgn_t *pnode = malloc(sizeof(struct pgn_t));
  if (pnode == NULL)
    return -1;

  pnode->pgn = pgn;
  pnode->pg_next = *plist;
  *plist = pnode;

  return 0;
}

int print_list_fp(struct framephy_struct *ifp)
{
  struct framephy_struct *fp = ifp;

  printf("print_list_fp: ");
  if (fp == NULL) { printf("NULL list\n"); return -1;}
  printf("\n");
  while (fp != NULL)
  {
    printf("fp[" FORMAT_ADDR "]\n", fp->fpn);
    fp = fp->fp_next;
  }
  printf("\n");
  return 0;
}

int print_list_rg(struct vm_rg_struct *irg)
{
  struct vm_rg_struct *rg = irg;

  printf("print_list_rg: ");
  if (rg == NULL) { printf("NULL list\n"); return -1; }
  printf("\n");
  while (rg != NULL)
  {
    printf("rg[" FORMAT_ADDR "->"  FORMAT_ADDR "]\n", rg->rg_start, rg->rg_end);
    rg = rg->rg_next;
  }
  printf("\n");
  return 0;
}

int print_list_vma(struct vm_area_struct *ivma)
{
  struct vm_area_struct *vma = ivma;

  printf("print_list_vma: ");
  if (vma == NULL) { printf("NULL list\n"); return -1; }
  printf("\n");
  while (vma != NULL)
  {
    printf("va[" FORMAT_ADDR "->" FORMAT_ADDR "]\n", vma->vm_start, vma->vm_end);
    vma = vma->vm_next;
  }
  printf("\n");
  return 0;
}

int print_list_pgn(struct pgn_t *ip)
{
  printf("print_list_pgn: ");
  if (ip == NULL) { printf("NULL list\n"); return -1; }
  printf("\n");
  while (ip != NULL)
  {
    printf("va[" FORMAT_ADDR "]-\n", ip->pgn);
    ip = ip->pg_next;
  }
  printf("\n");
  return 0;
}

static void print_pgtbl_level(const addr_t *table, int level, addr_t prefix,
                             addr_t first_byte, addr_t last_byte, size_t *table_counts)
{
  static const unsigned int shifts[] = {
    PAGING64_ADDR_PGD_LOBIT,
    PAGING64_ADDR_P4D_LOBIT,
    PAGING64_ADDR_PUD_LOBIT,
    PAGING64_ADDR_PMD_LOBIT,
    PAGING64_ADDR_PT_LOBIT
  };
  unsigned int shift = shifts[level];
  addr_t entry_mask = ((addr_t)1 << shift) - 1;

  if (table_counts != NULL)
    table_counts[level]++;

  for (size_t index = 0; index < PAGING64_TABLE_ENTRIES; index++) {
    addr_t va = prefix | ((addr_t)index << shift);
    if (level == 0 && (va & ((addr_t)1 << PAGING64_ADDR_PGD_HIBIT)) != 0)
      va |= ~(((addr_t)1 << PAGING64_CPU_BUS_WIDTH) - 1);
    if (va > last_byte)
      break;
    if ((va | entry_mask) < first_byte)
      continue;

    addr_t entry = table[index];
    if (entry == 0)
      continue;

    if (shift == PAGING64_ADDR_PT_LOBIT) {
      printf("VA 0x%016llx -> PTE 0x%016llx\n",
             (unsigned long long)va, (unsigned long long)entry);
    } else {
      print_pgtbl_level((const addr_t *)(uintptr_t)entry, level + 1, va,
                        first_byte, last_byte, table_counts);
    }
  }
}

int print_pgtbl(struct pcb_t *caller, addr_t start, addr_t end)
{
  if (caller == NULL || caller->mm == NULL || caller->mm->pgd == NULL ||
      end < start)
    return -1;
  if (start == end)
    return 0;

  struct mm_struct *mm = caller->mm;
  int full_dump = start == 0 && end == (addr_t)-1;
  size_t table_counts[PAGING64_LEVELS] = {0};
  print_pgtbl_level(mm->pgd, 0, 0, start, full_dump ? end : end - 1,
                    full_dump ? table_counts : NULL);
  if (full_dump) {
    size_t table_bytes = 0;
    uint64_t lookup_walks = 0;
    uint64_t lookup_reads = 0;
    for (size_t level = 0; level < PAGING64_LEVELS; level++) {
      table_bytes += table_counts[level] * PAGING64_TABLE_ENTRIES * sizeof(addr_t);
      uint64_t walks = __atomic_load_n(&mm->pte_lookups_by_depth[level], __ATOMIC_RELAXED);
      lookup_walks += walks;
      lookup_reads += walks * (level + 1);
    }

    printf("[MM64] pid=%" PRIu32 " tables PGD=%zu P4D=%zu PUD=%zu PMD=%zu PT=%zu"
           " bytes=%zu lookup_walks=%" PRIu64 " lookup_entry_reads=%" PRIu64 "\n",
           caller->pid, table_counts[0], table_counts[1], table_counts[2],
           table_counts[3], table_counts[4], table_bytes, lookup_walks, lookup_reads);
  }
  return 0;
}

#endif  //def MM64
