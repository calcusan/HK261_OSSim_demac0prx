#include "mm64.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static addr_t entry_at(struct mm_struct *mm, addr_t address)
{
  return pte_get_entry(mm, address / PAGING64_PAGESZ, NULL);
}

static addr_t resident_frame_at(struct mm_struct *mm, addr_t address)
{
  addr_t entry = entry_at(mm, address);
  assert(PAGING_PAGE_PRESENT(entry));
  return PAGING_FPN(entry);
}

static void check_vma_growth(struct pcb_t *caller, struct mm_struct *target,
                             struct mm_struct *other, addr_t start, addr_t limit)
{
  struct vm_area_struct *vma = get_vma_by_num(target, 0);
  assert(vma != NULL);
  assert(vma->vm_start == start && vma->vm_end == start && vma->sbrk == start);

  assert(inc_vma_limit_mm(caller, target, 0, 128) == 0);
  assert(vma->sbrk == start + 128 && vma->vm_end == start + PAGING64_PAGESZ);
  addr_t first_entry = entry_at(target, start);
  assert(PAGING_PAGE_PRESENT(first_entry));
  assert(entry_at(other, start) == 0);

  assert(inc_vma_limit_mm(caller, target, 0, 128) == 0);
  assert(vma->sbrk == start + 256 && vma->vm_end == start + PAGING64_PAGESZ);
  assert(entry_at(target, start) == first_entry);
  assert(entry_at(target, start + PAGING64_PAGESZ) == 0);

  assert(inc_vma_limit_mm(caller, target, 0, PAGING64_PAGESZ) == 0);
  assert(vma->sbrk == start + PAGING64_PAGESZ + 256);
  assert(vma->vm_end == start + 2 * PAGING64_PAGESZ);
  addr_t second_entry = entry_at(target, start + PAGING64_PAGESZ);
  assert(PAGING_PAGE_PRESENT(second_entry));
  assert(entry_at(other, start + PAGING64_PAGESZ) == 0);

  addr_t previous_break = vma->sbrk;
  addr_t previous_end = vma->vm_end;
  struct framephy_struct *used_frames = caller->krnl->mram->used_fp_list;
  assert(inc_vma_limit_mm(caller, target, 0, limit - previous_break + 1) == -1);
  assert(vma->sbrk == previous_break && vma->vm_end == previous_end);
  assert(caller->krnl->mram->used_fp_list == used_frames);
  assert(entry_at(target, start) == first_entry);
  assert(entry_at(target, start + PAGING64_PAGESZ) == second_entry);
  assert(entry_at(target, previous_end) == 0);
  assert(entry_at(target, limit) == 0);
}

int main(void)
{
  struct memphy_struct ram = {0};
  struct mm_struct user_mm = {0};
  struct mm_struct kernel_mm = {0};
  struct krnl_t kernel = {.mram = &ram, .mm = &kernel_mm};
  struct pcb_t process = {.mm = &user_mm, .krnl = &kernel};

  /* A cross-window request must fail even when all requested frames fit. */
  assert(init_memphy(&ram, PAGING64_KERNEL_HEAP_END + PAGING64_PAGESZ, 1) == 0);
  assert(init_mm(&kernel_mm, NULL) == 0);
  assert(init_mm(&user_mm, &process) == 0);
  assert(user_mm.pgd != kernel_mm.pgd);

  check_vma_growth(&process, &user_mm, &kernel_mm, 0, PAGING64_KERNEL_HEAP_START);
  check_vma_growth(&process, &kernel_mm, &user_mm, PAGING64_KERNEL_HEAP_START,
                   PAGING64_KERNEL_HEAP_END);

  const addr_t frame_numbers[] = {
    resident_frame_at(&user_mm, 0),
    resident_frame_at(&user_mm, PAGING64_PAGESZ),
    resident_frame_at(&kernel_mm, PAGING64_KERNEL_HEAP_START),
    resident_frame_at(&kernel_mm, PAGING64_KERNEL_HEAP_START + PAGING64_PAGESZ)
  };
  const size_t frame_count = sizeof(frame_numbers) / sizeof(frame_numbers[0]);
  for (size_t i = 0; i < frame_count; i++)
    for (size_t j = i + 1; j < frame_count; j++)
      assert(frame_numbers[i] != frame_numbers[j]);

  assert(destroy_mm(&user_mm, &kernel) == 0);
  assert(destroy_mm(&kernel_mm, &kernel) == 0);
  assert(ram.used_fp_list == NULL);
  while (ram.free_fp_list != NULL) {
    struct framephy_struct *frame = ram.free_fp_list;
    ram.free_fp_list = frame->fp_next;
    free(frame);
  }
  free(ram.storage);

  puts("M3/M2 VMA integration: independent roots, repeated growth, and rollback passed");
  return 0;
}
