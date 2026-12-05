/* Include the implementation so this test can call the private walker. */
#include "../../src/mm64.c"

#include <assert.h>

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

static void test_address_geometry(void)
{
  struct address_case {
    addr_t address;
    addr_t offset;
    addr_t index[5];
  } cases[] = {
    {UINT64_C(0xfff), 4095, {0, 0, 0, 0, 0}},
    {UINT64_C(0x1000), 0, {0, 0, 0, 0, 1}},
    {UINT64_C(0x1fffff), 4095, {0, 0, 0, 0, 511}},
    {UINT64_C(0x200000), 0, {0, 0, 0, 1, 0}},
    {UINT64_C(0x40000000), 0, {0, 0, 1, 0, 0}},
    {UINT64_C(0x8000000000), 0, {0, 1, 0, 0, 0}},
    {UINT64_C(0x0001000000000000), 0, {1, 0, 0, 0, 0}},
    {UINT64_C(0x00ffffffffffffff), 4095, {255, 511, 511, 511, 511}},
    {UINT64_C(0xff00000000000000), 0, {256, 0, 0, 0, 0}},
    {UINT64_MAX, 4095, {511, 511, 511, 511, 511}},
  };

  for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
    addr_t va = cases[i].address;
    addr_t va_index[5];
    addr_t pgn_index[5];
    assert(PAGING64_ADDR_OFFST(va) == cases[i].offset);
    assert(get_pd_from_address(va, &va_index[0], &va_index[1], &va_index[2],
                               &va_index[3], &va_index[4]) == 0);
    assert(get_pd_from_pagenum(va >> 12, &pgn_index[0], &pgn_index[1], &pgn_index[2],
                               &pgn_index[3], &pgn_index[4]) == 0);
    for (int level = 0; level < 5; level++) {
      assert(va_index[level] == cases[i].index[level]);
      assert(pgn_index[level] == va_index[level]);
    }
  }

  addr_t index[5] = {99, 99, 99, 99, 99};
  assert(get_pd_from_address(0, &index[0], &index[1], NULL, &index[3], &index[4]) == -1);
  assert(get_pd_from_pagenum(UINT64_MAX, &index[0], &index[1], &index[2],
                             &index[3], &index[4]) == -1);
  for (int level = 0; level < 5; level++)
    assert(index[level] == 99);

  assert(PAGING64_ADDR_OFFST(UINT64_C(0xff0) | UINT64_C(0xf)) == 4095);
}

static addr_t *read_pte_slot(struct mm_struct *mm, addr_t pgn)
{
  struct pte_walk_result result;
  walk_to_pte(mm, pgn, 0, &result);
  return result.pte;
}

int main(void)
{
  test_address_geometry();

  struct mm_struct mm = {0};
  struct mm_struct other_mm = {0};
  struct pcb_t caller = {0};
  caller.mm = &other_mm;
  addr_t p4d[512] = {0};
  addr_t pud[512] = {0};
  addr_t pmd[512] = {0};
  addr_t pt[512] = {0};

  /* Each level uses a different index to check the order of the walk. */
  addr_t va = (UINT64_C(1) << 48) | (UINT64_C(2) << 39) |
              (UINT64_C(3) << 30) | (UINT64_C(4) << 21) |
              (UINT64_C(5) << 12);
  addr_t pgn = va >> 12;

  assert(read_pte_slot(NULL, pgn) == NULL);
  assert(read_pte_slot(&mm, pgn) == NULL);
  assert(pte_get_entry(NULL, pgn, NULL) == 0);
  assert(pte_get_entry(&mm, pgn, &caller) == 0);

  int status = init_mm(&mm, NULL);
  assert(status == 0);
  status = init_mm(&other_mm, NULL);
  assert(status == 0);

  assert(read_pte_slot(&mm, pgn) == NULL);
  assert(mm.pgd[1] == 0);
  mm.pgd[1] = (addr_t)(uintptr_t)p4d;
  assert(read_pte_slot(&mm, pgn) == NULL);
  assert(pte_get_entry(&mm, pgn, &caller) == 0);
  assert(p4d[2] == 0);
  p4d[2] = (addr_t)(uintptr_t)pud;
  assert(read_pte_slot(&mm, pgn) == NULL);
  assert(pud[3] == 0);
  pud[3] = (addr_t)(uintptr_t)pmd;
  assert(read_pte_slot(&mm, pgn) == NULL);
  assert(pmd[4] == 0);
  pmd[4] = (addr_t)(uintptr_t)pt;

  addr_t *slot = read_pte_slot(&mm, pgn);
  assert(slot == &pt[5]);
  assert(*slot == 0);
  assert(pte_get_entry(&mm, pgn, &caller) == 0);
  pt[5] = PAGING_PTE_PRESENT_MASK | 7;
  assert(*read_pte_slot(&mm, pgn) == (PAGING_PTE_PRESENT_MASK | 7));
  assert(read_pte_slot(&mm, pgn + 1) == &pt[6]);
  assert(read_pte_slot(&other_mm, pgn) == NULL);
  assert(pte_get_entry(&mm, pgn, &caller) == pt[5]);
  assert(pte_get_entry(&other_mm, pgn, &caller) == 0);
  assert(pte_get_entry(&mm, pgn, NULL) == pt[5]);

  /* The getter returns all bits in the slot. */
  pt[6] = (UINT64_C(1) << 40) | PAGING_PTE_SWAPPED_MASK;
  assert(pte_get_entry(&mm, pgn + 1, &caller) == pt[6]);

  /* Shifting this page number left by 12 would lose its highest bit. */
  addr_t too_large = pgn | ((UINT64_MAX >> 12) + 1);
  assert(read_pte_slot(&mm, too_large) == NULL);
  assert(pte_get_entry(&mm, too_large, &caller) == 0);

  free(mm.mmap->vm_freerg_list);
  free(mm.mmap);
  free(mm.pgd);
  free(other_mm.mmap->vm_freerg_list);
  free(other_mm.mmap);
  free(other_mm.pgd);

  puts("MM64 address geometry, walker, and getter: passed isolated tests");
  return 0;
}
