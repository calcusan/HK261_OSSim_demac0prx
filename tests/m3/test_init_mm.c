#include "mm64.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static int allocations_before_failure = -1;
static int live_allocations;

/* GNU ld redirects allocator calls from mm64.c to these test functions. */
void *__real_malloc(size_t size);
void __real_free(void *ptr);

void *__wrap_malloc(size_t size)
{
  if (allocations_before_failure == 0)
    return NULL;
  if (allocations_before_failure > 0)
    allocations_before_failure--;

  void *ptr = __real_malloc(size);
  if (ptr != NULL)
    live_allocations++;
  return ptr;
}

void __wrap_free(void *ptr)
{
  if (ptr != NULL)
    live_allocations--;
  __real_free(ptr);
}

/* These link the swap helper. Initialization must never call them. */
int MEMPHY_read(struct memphy_struct *mp, addr_t addr, BYTE *value)
{
  (void)mp;
  (void)addr;
  (void)value;
  abort();
}

int MEMPHY_write(struct memphy_struct *mp, addr_t addr, BYTE data)
{
  (void)mp;
  (void)addr;
  (void)data;
  abort();
}

int MEMPHY_get_freefp(struct memphy_struct *mp, addr_t *fpn)
{
  (void)mp;
  (void)fpn;
  abort();
}

int MEMPHY_put_freefp(struct memphy_struct *mp, addr_t fpn)
{
  (void)mp;
  (void)fpn;
  abort();
}

static void check_empty_metadata(const struct mm_struct *mm)
{
  assert(mm->p4d == NULL);
  assert(mm->pud == NULL);
  assert(mm->pmd == NULL);
  assert(mm->pt == NULL);
  assert(mm->fifo_pgn == NULL);
  assert(mm->kcpooltbl == NULL);

  for (int i = 0; i < PAGING_MAX_SYMTBL_SZ; i++) {
    assert(mm->symrgtbl[i].vmaid == 0);
    assert(mm->symrgtbl[i].rg_start == 0);
    assert(mm->symrgtbl[i].rg_end == 0);
    assert(mm->symrgtbl[i].rg_next == NULL);
  }
}

static void check_initialized_mm(const struct mm_struct *mm, addr_t base)
{
  check_empty_metadata(mm);
  assert(mm->pgd != NULL);
  for (size_t i = 0; i < PAGING64_TABLE_ENTRIES; i++)
    assert(mm->pgd[i] == 0);

  const struct vm_area_struct *vma = mm->mmap;
  assert(vma != NULL);
  assert(vma->vm_id == 0);
  assert(vma->vm_start == base);
  assert(vma->vm_end == base);
  assert(vma->sbrk == base);
  assert(vma->vm_mm == mm);
  assert(vma->vm_freerg_list != NULL);
  assert(vma->vm_freerg_list->rg_start == vma->vm_start);
  assert(vma->vm_freerg_list->rg_end == vma->vm_end);
  assert(vma->vm_freerg_list->rg_next == NULL);
  assert(vma->vm_next == NULL);
}

static void free_test_tables(addr_t *table, int level)
{
  if (level < 4) {
    for (size_t i = 0; i < PAGING64_TABLE_ENTRIES; i++) {
      if (table[i] != 0)
        free_test_tables((addr_t *)(uintptr_t)table[i], level + 1);
    }
  }
  free(table);
}

static void free_test_vma(struct vm_area_struct *vma)
{
  free(vma->vm_freerg_list);
  free(vma);
}

static void test_pte_writes(void)
{
  struct mm_struct mm;
  struct mm_struct other_mm;
  struct pcb_t caller = {0};
  caller.mm = &other_mm;
  allocations_before_failure = -1;

  int result = init_mm(&mm, NULL);
  assert(result == 0);
  result = init_mm(&other_mm, &caller);
  assert(result == 0);

  addr_t pgn = 5;
  addr_t value = (UINT64_C(1) << 40) | PAGING_PTE_PRESENT_MASK | 7;
  int before = live_allocations;
  result = pte_set_entry(&mm, pgn, value, &caller);
  assert(result == 0);
  assert(pte_get_entry(&mm, pgn, NULL) == value);
  assert(pte_get_entry(&other_mm, pgn, NULL) == 0);
  assert(live_allocations == before + 4);

  /* A neighboring leaf reuses all four allocated tables. */
  allocations_before_failure = 0;
  before = live_allocations;
  result = pte_set_entry(&mm, pgn + 1, value + 1, NULL);
  assert(result == 0);
  assert(pte_get_entry(&mm, pgn + 1, NULL) == value + 1);
  assert(live_allocations == before);

  /* Clear both an existing slot and an absent slot with allocation disabled. */
  addr_t new_pgn = UINT64_C(1) << 36;
  result = pte_set_entry(&mm, pgn + 1, 0, NULL);
  assert(result == 0);
  assert(pte_get_entry(&mm, pgn + 1, NULL) == 0);
  result = pte_set_entry(&mm, new_pgn, 0, NULL);
  assert(result == 0);
  assert(mm.pgd[1] == 0);
  assert(live_allocations == before);

  result = pte_set_entry(NULL, pgn, value, NULL);
  assert(result == -1);
  result = pte_set_entry(&mm, UINT64_MAX, 0, NULL);
  assert(result == -1);

  for (int i = 0; i < 4; i++) {
    allocations_before_failure = i;
    result = pte_set_entry(&mm, new_pgn, value, NULL);
    assert(result == -1);
    assert(mm.pgd[1] == 0);
    assert(live_allocations == before);
    assert(pte_get_entry(&mm, pgn, NULL) == value);
  }

  /* Branches missing below PGD need only three, two, or one new tables. */
  addr_t sibling_pgn[] = {UINT64_C(1) << 27, UINT64_C(1) << 18, UINT64_C(1) << 9};
  for (int i = 0; i < 3; i++) {
    int expected_allocations = 3 - i;
    allocations_before_failure = expected_allocations;
    before = live_allocations;
    result = pte_set_entry(&mm, sibling_pgn[i], value, NULL);
    assert(result == 0);
    assert(pte_get_entry(&mm, sibling_pgn[i], NULL) == value);
    assert(live_allocations == before + expected_allocations);
  }

  allocations_before_failure = -1;
  result = pte_set_entry(&mm, new_pgn, value, NULL);
  assert(result == 0);
  assert(pte_get_entry(&mm, new_pgn, NULL) == value);
  assert(pte_get_entry(&mm, pgn, NULL) == value);

  free_test_tables(mm.pgd, 0);
  free_test_tables(other_mm.pgd, 0);
  free_test_vma(mm.mmap);
  free_test_vma(other_mm.mmap);
  assert(live_allocations == 0);
}

static void test_resident_ptes(void)
{
  addr_t pte;
  int result = init_pte(&pte, 1, 0, 0, 0, 0, 0);
  assert(result == 0);
  assert(pte == PAGING_PTE_PRESENT_MASK);
  assert(PAGING_FPN(pte) == 0);

  result = init_pte(&pte, 1, 8191, 1, 0, 0, 0);
  assert(result == 0);
  assert(PAGING_FPN(pte) == 8191);
  assert((pte & PAGING_PTE_DIRTY_MASK) != 0);
  addr_t last_pte = pte;
  result = init_pte(&pte, 1, 8192, 0, 0, 0, 0);
  assert(result == -1);
  assert(pte == last_pte);
  result = init_pte(NULL, 1, 0, 0, 0, 0, 0);
  assert(result == -1);

  struct mm_struct mm;
  result = init_mm(&mm, NULL);
  assert(result == 0);
  addr_t pgn = 5;
  int before = live_allocations;
  result = pte_set_fpn(&mm, pgn, 8192, NULL);
  assert(result == -1);
  assert(live_allocations == before);
  assert(pte_get_entry(&mm, pgn, NULL) == 0);

  allocations_before_failure = 0;
  result = pte_set_fpn(&mm, pgn, 0, NULL);
  assert(result == -1);
  assert(live_allocations == before);
  assert(pte_get_entry(&mm, pgn, NULL) == 0);
  allocations_before_failure = -1;

  result = pte_set_fpn(&mm, pgn, 0, NULL);
  assert(result == 0);
  assert(pte_get_entry(&mm, pgn, NULL) == PAGING_PTE_PRESENT_MASK);

  /* A fresh resident PTE should contain only its frame number and flags. */
  result = pte_set_entry(&mm, pgn, UINT64_MAX, NULL);
  assert(result == 0);
  result = pte_set_fpn(&mm, pgn, 8191, NULL);
  assert(result == 0);
  pte = pte_get_entry(&mm, pgn, NULL);
  assert(pte == ((addr_t)PAGING_PTE_PRESENT_MASK | 8191));
  result = pte_set_fpn(&mm, pgn, 8192, NULL);
  assert(result == -1);
  assert(pte_get_entry(&mm, pgn, NULL) == pte);

  free_test_tables(mm.pgd, 0);
  free_test_vma(mm.mmap);
  assert(live_allocations == 0);
}

static void test_page_ranges(void)
{
  struct mm_struct mm;
  struct mm_struct kernel_mm;
  struct krnl_t kernel = {0};
  struct pcb_t caller = {0};
  kernel.mm = &kernel_mm;
  caller.krnl = &kernel;
  caller.mm = &mm;

  int result = init_mm(&mm, &caller);
  assert(result == 0);
  result = init_mm(&kernel_mm, NULL);
  assert(result == 0);

  struct framephy_struct second = {0};
  struct framephy_struct first = {0};
  second.fpn = 8191;
  first.fp_next = &second;

  struct vm_rg_struct next_region = {0};
  struct vm_rg_struct region = {0};
  region.vmaid = 7;
  region.rg_start = 10;
  region.rg_end = 20;
  region.rg_next = &next_region;

  addr_t pgn = 511;
  addr_t start = pgn * PAGING64_PAGESZ;
  addr_t failure = (addr_t)-1;
  assert(vmap_page_range(&caller, start + 1, 2, &first, &region) == failure);
  assert(vmap_page_range(&caller, start, 0, &first, &region) == failure);
  addr_t last_page = UINT64_MAX - (PAGING64_PAGESZ - 1);
  assert(vmap_page_range(&caller, last_page, 1, &first, &region) == failure);

  result = pte_set_fpn(&mm, pgn - 1, 9, &caller);
  assert(result == 0);
  addr_t neighbor = pte_get_entry(&mm, pgn - 1, &caller);
  int before = live_allocations;

  /* Page 511 reuses a PT. Page 512 needs another PT. */
  allocations_before_failure = 1;
  assert(vmap_page_range(&caller, start, 2, &first, &region) == failure);
  assert(pte_get_entry(&mm, pgn - 1, &caller) == neighbor);
  assert(pte_get_entry(&mm, pgn, &caller) == 0);
  assert(pte_get_entry(&mm, pgn + 1, &caller) == 0);
  assert(live_allocations == before);

  /* In a separate PGD entry, also roll back the first page's new branch. */
  addr_t distant_start = (UINT64_C(1) << 48) + start;
  for (int i = 0; i < 6; i++) {
    allocations_before_failure = i;
    assert(vmap_page_range(&caller, distant_start, 2, &first, &region) == failure);
    assert(mm.pgd[1] == 0);
    assert(live_allocations == before);
  }
  allocations_before_failure = -1;

  assert(vmap_page_range(&caller, start, 3, &first, &region) == failure);
  second.fpn = 8192;
  assert(vmap_page_range(&caller, start, 2, &first, &region) == failure);
  second.fpn = 8191;
  assert(pte_get_entry(&mm, pgn, &caller) == 0);
  assert(pte_get_entry(&mm, pgn + 1, &caller) == 0);
  assert(live_allocations == before);

  result = pte_set_fpn(&mm, pgn + 1, 11, &caller);
  assert(result == 0);
  addr_t occupied = pte_get_entry(&mm, pgn + 1, &caller);
  before = live_allocations;
  assert(vmap_page_range(&caller, start, 2, &first, &region) == failure);
  assert(pte_get_entry(&mm, pgn, &caller) == 0);
  assert(pte_get_entry(&mm, pgn + 1, &caller) == occupied);
  assert(live_allocations == before);
  assert(region.rg_start == 10 && region.rg_end == 20);

  result = pte_set_entry(&mm, pgn + 1, 0, &caller);
  assert(result == 0);
  assert(vmap_page_range(&caller, start, 2, &first, &region) == 0);
  assert(pte_get_entry(&mm, pgn, &caller) == PAGING_PTE_PRESENT_MASK);
  assert(pte_get_entry(&mm, pgn + 1, &caller) == (PAGING_PTE_PRESENT_MASK | 8191));
  assert(pte_get_entry(&mm, pgn - 1, &caller) == neighbor);
  assert(pte_get_entry(&kernel_mm, pgn, NULL) == 0);
  assert(region.rg_start == start);
  assert(region.rg_end == start + 2 * PAGING64_PAGESZ);
  assert(region.vmaid == 7 && region.rg_next == &next_region);
  assert(first.fp_next == &second && second.fp_next == NULL);

  free_test_tables(mm.pgd, 0);
  free_test_tables(kernel_mm.pgd, 0);
  free_test_vma(mm.mmap);
  free_test_vma(kernel_mm.mmap);
  assert(live_allocations == 0);
}

int main(void)
{
  struct mm_struct kernel_mm;
  struct mm_struct process_mm;
  struct pcb_t process = {0};
  process.mm = &process_mm;

  int result = init_mm(&kernel_mm, NULL);
  assert(result == 0);
  check_initialized_mm(&kernel_mm, PAGING64_KERNEL_HEAP_START);

  result = init_mm(process.mm, &process);
  assert(result == 0);
  check_initialized_mm(process.mm, 0);
  assert(kernel_mm.pgd != process_mm.pgd);
  assert(kernel_mm.mmap != process_mm.mmap);
  assert(live_allocations == 6);

  /* The test owns the two empty roots and VMAs. */
  free_test_vma(kernel_mm.mmap);
  free(kernel_mm.pgd);
  free_test_vma(process_mm.mmap);
  free(process_mm.pgd);
  assert(live_allocations == 0);

  result = init_mm(NULL, NULL);
  assert(result == -1);
  assert(live_allocations == 0);

  for (int i = 0; i < 3; i++) {
    struct mm_struct failed_mm;
    allocations_before_failure = i;
    result = init_mm(&failed_mm, NULL);
    assert(result == -1);
    assert(failed_mm.pgd == NULL);
    assert(failed_mm.mmap == NULL);
    check_empty_metadata(&failed_mm);
    assert(live_allocations == 0);
  }

  puts("init_mm: passed process and kernel initialization, NULL input, and all three allocation failures");
  test_pte_writes();
  puts("pte_set_entry: passed write/readback, branch reuse, clearing, and all four allocation failures");
  test_resident_ptes();
  puts("init_pte and pte_set_fpn: passed resident-frame encoding and rejected out-of-range frames");
  test_page_ranges();
  puts("vmap_page_range: passed cross-PT mapping and rollback tests");
  return 0;
}
