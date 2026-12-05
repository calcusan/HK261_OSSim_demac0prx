#include "os-mm.h"
#include "mm64.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

_Static_assert(sizeof(addr_t) == 8, "os-mm.h must select MM64 when included first");

enum { MAX_TEST_FRAMES = 4 };

static int allocations_before_failure = -1;
static int live_allocations;

static struct memphy_struct *expected_ram;
static addr_t frame_numbers[MAX_TEST_FRAMES];
static int frame_checked_out[MAX_TEST_FRAMES];
static size_t available_frames;
static size_t acquired_frames;
static int get_calls;
static int put_calls;
static int successful_puts;
static int omit_frame_number;
static addr_t blocked_release;
static struct memphy_struct *expected_swap;
static int swap_put_calls;

static struct memphy_struct *read_device;
static struct memphy_struct *write_device;
static int read_calls;
static int write_calls;
static int fail_read_at;
static int fail_write_at;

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

int MEMPHY_get_freefp(struct memphy_struct *mp, addr_t *fpn)
{
  assert(mp == expected_ram);
  assert(fpn != NULL);
  get_calls++;
  if (omit_frame_number)
    return 0;
  if (acquired_frames == available_frames)
    return -1;

  *fpn = frame_numbers[acquired_frames];
  frame_checked_out[acquired_frames] = 1;
  acquired_frames++;
  return 0;
}

int MEMPHY_put_freefp(struct memphy_struct *mp, addr_t fpn)
{
  if (mp != NULL && mp == expected_swap) {
    assert(fpn == 9);
    swap_put_calls++;
    return 0;
  }

  assert(mp == expected_ram);
  put_calls++;
  for (size_t i = 0; i < acquired_frames; i++) {
    if (frame_numbers[i] != fpn)
      continue;
    assert(frame_checked_out[i] == 1);
    if (fpn == blocked_release)
      return -1;
    frame_checked_out[i] = 0;
    successful_puts++;
    return 0;
  }
  abort();
}

int MEMPHY_read(struct memphy_struct *mp, addr_t addr, BYTE *value)
{
  assert(mp == read_device && mp != NULL);
  assert(addr < (addr_t)mp->maxsz);
  assert(value != NULL);
  if (read_calls++ == fail_read_at)
    return -1;
  *value = mp->storage[addr];
  return 0;
}

int MEMPHY_write(struct memphy_struct *mp, addr_t addr, BYTE value)
{
  assert(mp == write_device && mp != NULL);
  assert(addr < (addr_t)mp->maxsz);
  assert(read_calls == write_calls + 1);
  if (write_calls++ == fail_write_at)
    return -1;
  mp->storage[addr] = value;
  return 0;
}

struct mapping_fixture {
  struct mm_struct process_mm;
  struct mm_struct kernel_mm;
  struct krnl_t kernel;
  struct pcb_t process;
  struct memphy_struct ram;
};

static void init_mapping_fixture(struct mapping_fixture *fixture)
{
  fixture->kernel.mm = &fixture->kernel_mm;
  fixture->kernel.mram = &fixture->ram;
  fixture->process.mm = &fixture->process_mm;
  fixture->process.krnl = &fixture->kernel;
  assert(init_mm(&fixture->process_mm, &fixture->process) == 0);
  assert(init_mm(&fixture->kernel_mm, NULL) == 0);
  expected_ram = &fixture->ram;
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

static void destroy_mapping_fixture(struct mapping_fixture *fixture)
{
  free_test_tables(fixture->process_mm.pgd, 0);
  free_test_tables(fixture->kernel_mm.pgd, 0);
  free(fixture->process_mm.mmap->vm_freerg_list);
  free(fixture->kernel_mm.mmap->vm_freerg_list);
  free(fixture->process_mm.mmap);
  free(fixture->kernel_mm.mmap);
  while (fixture->process_mm.fifo_pgn != NULL) {
    struct pgn_t *next = fixture->process_mm.fifo_pgn->pg_next;
    free(fixture->process_mm.fifo_pgn);
    fixture->process_mm.fifo_pgn = next;
  }
  while (fixture->kernel_mm.fifo_pgn != NULL) {
    struct pgn_t *next = fixture->kernel_mm.fifo_pgn->pg_next;
    free(fixture->kernel_mm.fifo_pgn);
    fixture->kernel_mm.fifo_pgn = next;
  }
  expected_ram = NULL;
  assert(live_allocations == 0);
}

static void supply_frames(const addr_t *numbers, size_t count)
{
  assert(count <= MAX_TEST_FRAMES);
  for (size_t i = 0; i < count; i++)
    frame_numbers[i] = numbers[i];
  memset(frame_checked_out, 0, sizeof(frame_checked_out));
  available_frames = count;
  acquired_frames = 0;
  get_calls = 0;
  put_calls = 0;
  successful_puts = 0;
  omit_frame_number = 0;
  blocked_release = UINT64_MAX;
}

static void assert_rolled_back_frames(void)
{
  assert(put_calls == (int)acquired_frames);
  assert(successful_puts == (int)acquired_frames);
  for (size_t i = 0; i < acquired_frames; i++)
    assert(frame_checked_out[i] == 0);
}

static void assert_region_unchanged(const struct vm_rg_struct *region,
                                    const struct vm_rg_struct *previous)
{
  assert(region->vmaid == previous->vmaid);
  assert(region->rg_start == previous->rg_start);
  assert(region->rg_end == previous->rg_end);
  assert(region->rg_next == previous->rg_next);
}

static void test_alloc_pages_range(void)
{
  struct mapping_fixture fixture = {0};
  struct framephy_struct unused = {0};
  struct framephy_struct *frames = &unused;
  const addr_t numbers[] = {0, 5};
  const addr_t failure = (addr_t)-1;
  init_mapping_fixture(&fixture);
  int before = live_allocations;

  supply_frames(numbers, 2);
  assert(alloc_pages_range(NULL, 1, &frames) == failure);
  assert(frames == NULL && get_calls == 0 && put_calls == 0);
  assert(alloc_pages_range(&fixture.process, 0, &frames) == failure);
  assert(alloc_pages_range(&fixture.process, 1, NULL) == failure);
  assert(frames == NULL && get_calls == 0 && put_calls == 0);

  assert(alloc_pages_range(&fixture.process, 2, &frames) == 0);
  assert(get_calls == 2 && put_calls == 0);
  assert(frames != NULL && frames->fpn == 0 && frames->owner == &fixture.process_mm);
  assert(frames->fp_next != NULL && frames->fp_next->fpn == 5);
  assert(frames->fp_next->owner == &fixture.process_mm && frames->fp_next->fp_next == NULL);
  while (frames != NULL) {
    struct framephy_struct *next = frames->fp_next;
    assert(MEMPHY_put_freefp(&fixture.ram, frames->fpn) == 0);
    free(frames);
    frames = next;
  }
  assert_rolled_back_frames();
  assert(live_allocations == before);

  supply_frames(numbers, 1);
  frames = &unused;
  assert(alloc_pages_range(&fixture.process, 2, &frames) == (addr_t)-3000);
  assert(frames == NULL && acquired_frames == 1 && get_calls == 2);
  assert_rolled_back_frames();
  assert(live_allocations == before);

  supply_frames(numbers, 2);
  allocations_before_failure = 1;
  assert(alloc_pages_range(&fixture.process, 2, &frames) == failure);
  allocations_before_failure = -1;
  assert(frames == NULL && acquired_frames >= 1);
  assert_rolled_back_frames();
  assert(live_allocations == before);

  supply_frames(numbers, 2);
  omit_frame_number = 1;
  assert(alloc_pages_range(&fixture.process, 1, &frames) == failure);
  assert(frames == NULL && acquired_frames == 0 && get_calls == 1 && put_calls == 0);
  assert(live_allocations == before);
  destroy_mapping_fixture(&fixture);
}

static void test_vm_map_ram_and_kernel(void)
{
  struct mapping_fixture fixture = {0};
  struct vm_rg_struct tail = {0};
  const struct vm_rg_struct previous = { .vmaid = 7, .rg_start = 10, .rg_end = 20,
                                         .rg_next = &tail };
  struct vm_rg_struct region = previous;
  const addr_t numbers[] = {0, 5, 6};
  const addr_t failure = (addr_t)-1;
  /* Cross a page table boundary beyond the virtual heap ranges. */
  const addr_t pgn = PAGING64_MAX_PGN + PAGING64_TABLE_ENTRIES - 1;
  const addr_t start = pgn * PAGING64_PAGESZ;
  const addr_t end = start + 2 * PAGING64_PAGESZ;
  init_mapping_fixture(&fixture);
  int before = live_allocations;

  supply_frames(numbers, 3);
  assert(vm_map_ram(&fixture.process, start, end, start + 1, 1, &region) == failure);
  assert(vm_map_ram(&fixture.process, start, end, start, 0, &region) == failure);
  assert(vm_map_ram(&fixture.process, end, start, start, 1, &region) == failure);
  assert(vm_map_ram(&fixture.process, start + 1, end, start, 1, &region) == failure);
  assert(vm_map_kernel(&fixture.process, start, end - 1, start, 2, &region) == failure);
  const addr_t gap = UINT64_C(0x0100000000000000);
  assert(vm_map_ram(&fixture.process, gap, gap + PAGING64_PAGESZ,
                    gap, 1, &region) == failure);
  assert(get_calls == 0 && put_calls == 0);
  assert_region_unchanged(&region, &previous);

  const addr_t invalid_number[] = {8192};
  supply_frames(invalid_number, 1);
  assert(vm_map_ram(&fixture.process, start, end, start, 1, &region) == failure);
  assert(acquired_frames == 1);
  assert_rolled_back_frames();
  assert(live_allocations == before);
  assert_region_unchanged(&region, &previous);

  supply_frames(numbers, 3);
  allocations_before_failure = 2;
  assert(vm_map_ram(&fixture.process, start, end, start, 2, &region) == failure);
  allocations_before_failure = -1;
  assert(acquired_frames == 2);
  assert_rolled_back_frames();
  assert(pte_get_entry(&fixture.process_mm, pgn, &fixture.process) == 0);
  assert(pte_get_entry(&fixture.process_mm, pgn + 1, &fixture.process) == 0);
  assert(fixture.process_mm.fifo_pgn == NULL);
  assert(live_allocations == before);
  assert_region_unchanged(&region, &previous);

  supply_frames(numbers, 3);
  assert(pte_set_fpn(&fixture.process_mm, pgn + 1, 3, &fixture.process) == 0);
  int before_collision = live_allocations;
  assert(vm_map_ram(&fixture.process, start, end, start, 2, &region) == failure);
  assert(acquired_frames == 2);
  assert_rolled_back_frames();
  assert(pte_get_entry(&fixture.process_mm, pgn, &fixture.process) == 0);
  assert(pte_get_entry(&fixture.process_mm, pgn + 1, &fixture.process) ==
         (PAGING_PTE_PRESENT_MASK | 3));
  assert(fixture.process_mm.fifo_pgn == NULL);
  assert(live_allocations == before_collision);
  assert_region_unchanged(&region, &previous);

  assert(pte_set_entry(&fixture.process_mm, pgn + 1, 0, &fixture.process) == 0);
  supply_frames(numbers, 3);
  assert(vm_map_ram(&fixture.process, start, end, start, 2, &region) == 0);
  assert(region.rg_start == start && region.rg_end == end);
  assert(region.vmaid == previous.vmaid && region.rg_next == previous.rg_next);
  assert(pte_get_entry(&fixture.process_mm, pgn, &fixture.process) == PAGING_PTE_PRESENT_MASK);
  assert(pte_get_entry(&fixture.process_mm, pgn + 1, &fixture.process) ==
         (PAGING_PTE_PRESENT_MASK | 5));
  assert(pte_get_entry(&fixture.kernel_mm, pgn, &fixture.process) == 0);
  assert(fixture.process_mm.fifo_pgn->pgn == pgn + 1);
  assert(fixture.process_mm.fifo_pgn->pg_next->pgn == pgn);
  assert(fixture.process_mm.fifo_pgn->pg_next->pg_next == NULL);
  assert(live_allocations == before_collision + 3);
  assert(frame_checked_out[0] == 1 && frame_checked_out[1] == 1 && put_calls == 0);

  region = previous;
  assert(vm_map_kernel(&fixture.process, start, end, start, 1, &region) == 0);
  assert(region.rg_start == start && region.rg_end == start + PAGING64_PAGESZ);
  assert(region.vmaid == previous.vmaid && region.rg_next == previous.rg_next);
  assert(pte_get_entry(&fixture.kernel_mm, pgn, &fixture.process) ==
         (PAGING_PTE_PRESENT_MASK | 6));
  assert(pte_get_entry(&fixture.process_mm, pgn, &fixture.process) == PAGING_PTE_PRESENT_MASK);
  assert(fixture.kernel_mm.fifo_pgn->pgn == pgn);
  assert(frame_checked_out[2] == 1 && put_calls == 0);
  destroy_mapping_fixture(&fixture);
}

static void test_frame_release_failure(void)
{
  struct mapping_fixture fixture = {0};
  const struct vm_rg_struct previous = { .vmaid = 7, .rg_start = 10, .rg_end = 20 };
  struct vm_rg_struct region = previous;
  const addr_t numbers[] = {0, 5, 7};
  const addr_t failure = (addr_t)-1;
  const addr_t start = PAGING64_PAGESZ;
  const addr_t end = 4 * PAGING64_PAGESZ;
  init_mapping_fixture(&fixture);
  int before = live_allocations;

  supply_frames(numbers, 3);
  available_frames = 2;
  blocked_release = 0;
  assert(vm_map_kernel(&fixture.process, start, end, start, 3, &region) == failure);
  assert(acquired_frames == 2 && get_calls == 3);
  assert(put_calls == 2 && successful_puts == 1);
  assert(frame_checked_out[0] == 1 && frame_checked_out[1] == 0);
  assert(live_allocations == before);
  assert(pte_get_entry(&fixture.kernel_mm, start / PAGING64_PAGESZ, &fixture.process) == 0);
  assert_region_unchanged(&region, &previous);

  available_frames = 3;
  assert(vm_map_kernel(&fixture.process, start, end, start, 1, &region) == 0);
  assert(get_calls == 4 && put_calls == 2 && successful_puts == 1);
  assert(frame_checked_out[0] == 1 && frame_checked_out[1] == 0 && frame_checked_out[2] == 1);
  assert(pte_get_entry(&fixture.kernel_mm, start / PAGING64_PAGESZ, &fixture.process) ==
         (PAGING_PTE_PRESENT_MASK | 7));
  assert(region.rg_start == start && region.rg_end == start + PAGING64_PAGESZ);
  assert(live_allocations == before + 5);
  blocked_release = UINT64_MAX;
  assert(MEMPHY_put_freefp(&fixture.ram, 0) == 0);
  destroy_mapping_fixture(&fixture);
}

static void test_destroy_mm(void)
{
  struct mapping_fixture fixture = {0};
  struct memphy_struct active_swap = {0};
  struct memphy_struct backing_swap = {0};
  struct memphy_struct *devices[PAGING_MAX_MMSWP] = {&active_swap, NULL, &backing_swap};
  struct vm_rg_struct region = {0};
  const addr_t numbers[] = {0, 5, 7};
  const addr_t distant = UINT64_C(1) << PAGING64_ADDR_PGD_LOBIT;
  const addr_t distant_pgn = distant >> PAGING64_ADDR_PT_SHIFT;
  init_mapping_fixture(&fixture);
  fixture.kernel.active_mswp = &active_swap;
  fixture.kernel.mswp = devices;
  expected_swap = &backing_swap;
  swap_put_calls = 0;
  supply_frames(numbers, 3);

  assert(vm_map_ram(&fixture.process, 0, PAGING64_PAGESZ, 0, 1, &region) == 0);
  assert(vm_map_ram(&fixture.process, distant, distant + PAGING64_PAGESZ,
                    distant, 1, &region) == 0);
  assert(vm_map_kernel(&fixture.process, 0, PAGING64_PAGESZ, 0, 1, &region) == 0);
  assert(pte_set_swap(&fixture.process, 512, 2, 9) == 0);
  assert(destroy_mm(NULL, &fixture.kernel) == -1);

  blocked_release = 5;
  assert(destroy_mm(&fixture.process_mm, &fixture.kernel) == -1);
  assert(fixture.process_mm.pgd[0] == 0 && fixture.process_mm.pgd[1] != 0);
  assert(pte_get_entry(&fixture.process_mm, distant_pgn, NULL) ==
         (PAGING_PTE_PRESENT_MASK | 5));
  assert(fixture.process_mm.mmap != NULL && fixture.process_mm.fifo_pgn != NULL);
  assert(put_calls == 2 && successful_puts == 1 && swap_put_calls == 1);
  assert(frame_checked_out[0] == 0 && frame_checked_out[1] == 1 && frame_checked_out[2] == 1);

  blocked_release = UINT64_MAX;
  assert(destroy_mm(&fixture.process_mm, &fixture.kernel) == 0);
  assert(fixture.process_mm.pgd == NULL && fixture.process_mm.mmap == NULL &&
         fixture.process_mm.fifo_pgn == NULL);
  assert(destroy_mm(&fixture.process_mm, &fixture.kernel) == 0);
  assert(put_calls == 3 && successful_puts == 2 && swap_put_calls == 1);
  assert(pte_get_entry(&fixture.kernel_mm, 0, NULL) == (PAGING_PTE_PRESENT_MASK | 7));
  assert(destroy_mm(&fixture.kernel_mm, &fixture.kernel) == 0);
  assert(put_calls == 4 && successful_puts == 3 && swap_put_calls == 1);
  assert(frame_checked_out[2] == 0 && live_allocations == 0);
  expected_ram = NULL;
  expected_swap = NULL;
}

static void test_swap_encoding(void)
{
  addr_t pte = UINT64_MAX;
  const addr_t max_offset = (UINT64_C(1) << 21) - 1;
  assert(init_pte(&pte, 1, 0, 0, 1, 0, 0) == 0);
  assert(pte == (PAGING_PTE_PRESENT_MASK | PAGING_PTE_SWAPPED_MASK));
  assert(init_pte(&pte, 1, 8191, 1, 1, 31, max_offset) == 0);
  addr_t maximum = PAGING_PTE_SWAPPED_MASK | PAGING_PTE_SWPTYP_MASK | PAGING_PTE_SWPOFF_MASK;
  addr_t initialized = maximum | PAGING_PTE_PRESENT_MASK;
  assert(pte == initialized);
  assert(PAGING_PTE_SWPTYP(pte) == 31 && PAGING_PTE_SWP(pte) == max_offset);
  assert(init_pte(&pte, 1, 0, 0, 1, -1, 0) == -1);
  assert(init_pte(&pte, 1, 0, 0, 1, 32, 0) == -1);
  assert(init_pte(&pte, 1, 0, 0, 1, 0, max_offset + 1) == -1);
  assert(pte == initialized);
  assert(init_pte(&pte, 0, 0, 0, 0, 0, 0) == 0);
  assert(pte == initialized);

  struct mapping_fixture fixture = {0};
  init_mapping_fixture(&fixture);
  const addr_t pgn = 2;
  assert(pte_set_entry(&fixture.process_mm, pgn, UINT64_MAX, &fixture.process) == 0);
  assert(pte_set_fpn(&fixture.kernel_mm, pgn, 9, &fixture.process) == 0);
  assert(pte_set_swap(&fixture.process, pgn, 31, max_offset) == 0);
  assert(pte_get_entry(&fixture.process_mm, pgn, &fixture.process) == maximum);
  assert(pte_get_entry(&fixture.kernel_mm, pgn, &fixture.process) ==
         (PAGING_PTE_PRESENT_MASK | 9));
  assert(pte_set_swap(&fixture.process, pgn, 32, 0) == -1);
  assert(pte_set_swap(&fixture.process, pgn, 0, max_offset + 1) == -1);
  assert(pte_set_swap(NULL, pgn, 0, 0) == -1);
  assert(pte_get_entry(&fixture.process_mm, pgn, &fixture.process) == maximum);
  assert(pte_set_fpn(&fixture.process_mm, pgn, 0, &fixture.process) == 0);
  assert(pte_get_entry(&fixture.process_mm, pgn, &fixture.process) == PAGING_PTE_PRESENT_MASK);

  addr_t distant_pgn = UINT64_C(1) << 36;
  int before = live_allocations;
  allocations_before_failure = 1;
  assert(pte_set_swap(&fixture.process, distant_pgn, 0, 0) == -1);
  allocations_before_failure = -1;
  assert(pte_get_entry(&fixture.process_mm, distant_pgn, &fixture.process) == 0);
  assert(live_allocations == before);
  assert(pte_set_swap(&fixture.process, distant_pgn, 0, 0) == 0);
  assert(pte_get_entry(&fixture.process_mm, distant_pgn, &fixture.process) == PAGING_PTE_SWAPPED_MASK);
  destroy_mapping_fixture(&fixture);
}

static void reset_copy_counters(void)
{
  read_calls = 0;
  write_calls = 0;
  fail_read_at = -1;
  fail_write_at = -1;
}

static void assert_filled_with(const BYTE *bytes, size_t length, BYTE value)
{
  for (size_t i = 0; i < length; i++)
    assert(bytes[i] == value);
}

static void test_swap_copy(void)
{
  BYTE source[3 * PAGING64_PAGESZ];
  BYTE destination[3 * PAGING64_PAGESZ];
  const BYTE untouched = 121;
  struct memphy_struct src = { .storage = source, .maxsz = sizeof(source), .rdmflg = 1 };
  struct memphy_struct dst = { .storage = destination, .maxsz = sizeof(destination), .rdmflg = 1 };
  read_device = &src;
  write_device = &dst;
  for (size_t i = 0; i < sizeof(source); i++)
    source[i] = (BYTE)(1 + i % 97);
  memset(destination, untouched, sizeof(destination));

  reset_copy_counters();
  assert(__swap_cp_page(&src, 1, &dst, 2) == 0);
  assert(read_calls == PAGING64_PAGESZ && write_calls == PAGING64_PAGESZ);
  assert(memcmp(source + PAGING64_PAGESZ, destination + 2 * PAGING64_PAGESZ,
                PAGING64_PAGESZ) == 0);
  assert_filled_with(destination, 2 * PAGING64_PAGESZ, untouched);

  reset_copy_counters();
  assert(__swap_cp_page(NULL, 0, &dst, 0) == -1);
  assert(__swap_cp_page(&src, 0, NULL, 0) == -1);
  assert(__swap_cp_page(&src, UINT64_MAX, &dst, 0) == -1);
  assert(__swap_cp_page(&src, 0, &dst, 3) == -1);
  src.maxsz = 2 * PAGING64_PAGESZ + 1;
  assert(__swap_cp_page(&src, 2, &dst, 0) == -1);
  src.maxsz = sizeof(source);
  dst.storage = NULL;
  assert(__swap_cp_page(&src, 0, &dst, 0) == -1);
  dst.storage = destination;
  assert(read_calls == 0 && write_calls == 0);

  memset(destination, untouched, sizeof(destination));
  reset_copy_counters();
  fail_read_at = 137;
  assert(__swap_cp_page(&src, 1, &dst, 1) == -1);
  assert(read_calls == 138 && write_calls == 137);
  assert(memcmp(source + PAGING64_PAGESZ, destination + PAGING64_PAGESZ, 137) == 0);
  assert_filled_with(destination, PAGING64_PAGESZ, untouched);
  assert_filled_with(destination + PAGING64_PAGESZ + 137,
                     sizeof(destination) - PAGING64_PAGESZ - 137, untouched);

  memset(destination, untouched, sizeof(destination));
  reset_copy_counters();
  fail_write_at = 137;
  assert(__swap_cp_page(&src, 1, &dst, 1) == -1);
  assert(read_calls == 138 && write_calls == 138);
  assert(memcmp(source + PAGING64_PAGESZ, destination + PAGING64_PAGESZ, 137) == 0);
  assert_filled_with(destination, PAGING64_PAGESZ, untouched);
  assert_filled_with(destination + PAGING64_PAGESZ + 137,
                     sizeof(destination) - PAGING64_PAGESZ - 137, untouched);
  read_device = NULL;
  write_device = NULL;
}

static void capture_dump(struct pcb_t *caller, addr_t start, addr_t end,
                         int expected_result, char *output, size_t capacity)
{
  assert(fflush(stdout) == 0);
  int saved_stdout = dup(STDOUT_FILENO);
  FILE *capture = tmpfile();
  assert(saved_stdout >= 0 && capture != NULL);
  assert(dup2(fileno(capture), STDOUT_FILENO) == STDOUT_FILENO);
  int result = print_pgtbl(caller, start, end);
  assert(fflush(stdout) == 0);
  assert(dup2(saved_stdout, STDOUT_FILENO) == STDOUT_FILENO);
  assert(close(saved_stdout) == 0);
  assert(result == expected_result);

  rewind(capture);
  size_t length = fread(output, 1, capacity - 1, capture);
  assert(feof(capture) && !ferror(capture));
  output[length] = '\0';
  assert(fclose(capture) == 0);
}

static void test_page_table_dump(void)
{
  struct mapping_fixture fixture = {0};
  char output[512];
  const char *expected_all = "VA 0x0000000000001000 -> PTE 0x0000000080000000\n"
                             "VA 0x0000000000002000 -> PTE 0x0000010000000000\n"
                             "VA 0xfffffffffffff000 -> PTE 0x0000000080001fff\n"
                             "[MM64] pid=0 tables PGD=1 P4D=2 PUD=2 PMD=2 PT=2"
                             " bytes=36864 lookup_walks=7 lookup_entry_reads=24\n";
  init_mapping_fixture(&fixture);
  capture_dump(&fixture.process, 0, (addr_t)-1, 0, output, sizeof(output));
  assert(strcmp(output, "[MM64] pid=0 tables PGD=1 P4D=0 PUD=0 PMD=0 PT=0"
                        " bytes=4096 lookup_walks=0 lookup_entry_reads=0\n") == 0);
  assert(pte_get_entry(&fixture.process_mm, 0, &fixture.process) == 0);
  capture_dump(NULL, 0, (addr_t)-1, -1, output, sizeof(output));
  assert(output[0] == '\0');

  addr_t last_pgn = UINT64_MAX >> PAGING64_ADDR_PT_SHIFT;
  assert(pte_set_fpn(&fixture.process_mm, last_pgn, 8191, &fixture.process) == 0);
  addr_t noncanonical_pgn = UINT64_C(0x01fffffffffff000) >> PAGING64_ADDR_PT_SHIFT;
  assert(pte_set_fpn(&fixture.process_mm, noncanonical_pgn, 3, &fixture.process) == -1);
  assert(pte_get_entry(&fixture.process_mm, noncanonical_pgn, &fixture.process) == 0);
  assert(pte_set_fpn(&fixture.process_mm, 1, 0, &fixture.process) == 0);
  assert(pte_set_entry(&fixture.process_mm, 2, UINT64_C(1) << 40, &fixture.process) == 0);
  assert(pte_set_fpn(&fixture.kernel_mm, 3, 5, &fixture.process) == 0);

  assert(pte_get_entry(&fixture.process_mm, 1, &fixture.process) == PAGING_PTE_PRESENT_MASK);
  assert(pte_get_entry(&fixture.process_mm, 2, &fixture.process) == (UINT64_C(1) << 40));
  assert(pte_get_entry(&fixture.process_mm, last_pgn, &fixture.process) ==
         (PAGING_PTE_PRESENT_MASK | 8191));
  assert(pte_get_entry(&fixture.process_mm, 3, &fixture.process) == 0);
  assert(pte_get_entry(&fixture.process_mm, UINT64_C(1) << 36, &fixture.process) == 0);
  assert(pte_get_entry(&fixture.process_mm, UINT64_C(1) << 27, &fixture.process) == 0);

  int before = live_allocations;
  allocations_before_failure = 0;
  capture_dump(&fixture.process, 0, (addr_t)-1, 0, output, sizeof(output));
  assert(strcmp(output, expected_all) == 0);
  capture_dump(&fixture.process, 0x1800, 0x2000, 0, output, sizeof(output));
  assert(strcmp(output, "VA 0x0000000000001000 -> PTE 0x0000000080000000\n") == 0);
  capture_dump(&fixture.process, 0x2000, 0x2000, 0, output, sizeof(output));
  assert(output[0] == '\0');
  capture_dump(&fixture.process, 0x3000, 0x2000, -1, output, sizeof(output));
  assert(output[0] == '\0');
  allocations_before_failure = -1;
  assert(live_allocations == before);
  capture_dump(&fixture.process, 0, (addr_t)-1, 0, output, sizeof(output));
  assert(strcmp(output, expected_all) == 0);

  struct pcb_t kernel_view = {.pid = 99, .mm = &fixture.kernel_mm};
  capture_dump(&kernel_view, 0, (addr_t)-1, 0, output, sizeof(output));
  assert(strstr(output, "[MM64] pid=99 tables PGD=1 P4D=1 PUD=1 PMD=1 PT=1"
                        " bytes=20480 lookup_walks=0 lookup_entry_reads=0\n") != NULL);
  destroy_mapping_fixture(&fixture);
}

static void test_list_helpers(void)
{
  struct vm_rg_struct *regions = NULL;
  struct pgn_t *pages = NULL;
  assert(init_vm_rg(20, 10) == NULL);
  assert(enlist_vm_rg_node(&regions, NULL) == -1);
  assert(enlist_pgn_node(NULL, 7) == -1);
  allocations_before_failure = 0;
  assert(init_vm_rg(10, 20) == NULL);
  assert(enlist_pgn_node(&pages, 7) == -1 && pages == NULL);
  allocations_before_failure = -1;

  struct vm_rg_struct *first = init_vm_rg(10, 20);
  struct vm_rg_struct *second = init_vm_rg(20, 20);
  assert(first != NULL && first->vmaid == 0 && first->rg_next == NULL);
  assert(first->rg_start == 10 && first->rg_end == 20);
  assert(second != NULL && second->rg_start == 20 && second->rg_end == 20);
  assert(enlist_vm_rg_node(NULL, first) == -1);
  assert(enlist_vm_rg_node(&regions, first) == 0 && regions == first);
  assert(enlist_vm_rg_node(&regions, second) == 0 && regions == second);
  assert(second->rg_next == first && first->rg_next == NULL);
  assert(enlist_pgn_node(&pages, 7) == 0 && pages->pgn == 7 && pages->pg_next == NULL);
  allocations_before_failure = 0;
  assert(enlist_pgn_node(&pages, 8) == -1 && pages->pgn == 7 && pages->pg_next == NULL);
  allocations_before_failure = -1;

  free(first);
  free(second);
  free(pages);
  assert(live_allocations == 0);
}

int main(void)
{
  test_alloc_pages_range();
  test_vm_map_ram_and_kernel();
  test_frame_release_failure();
  test_destroy_mm();
  puts("M3 RAM mapping: frame acquisition, rollback, release failures, and root selection passed");
  test_swap_encoding();
  test_swap_copy();
  puts("M3 swap: PTE encoding, page copying, and I/O failure conditions passed");
  test_page_table_dump();
  puts("M3 page-table dump: sparse traversal, range filtering, and lookup stats passed");
  test_list_helpers();
  puts("M3 list helpers: validation and allocation failures passed");
  return 0;
}
