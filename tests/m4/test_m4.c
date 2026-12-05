/* Integration tests for M4 with the real scheduler, MEMPHY and MM64.
 * DMA uses a stand-in that completes queued work when the caller waits.
 * Use tests/m5/run_m5_tests.sh to exercise the actual RTL.
 */
#include "common.h"
#include "mm64.h"
#include "syscall.h"
#include "libmem.h"
#include "sched.h"
#include "dma.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>

#define PGSZ PAGING64_PAGESZ

/* M4 internals that have no header prototype */
int pg_getpage(struct mm_struct *mm, addr_t pgn, addr_t *fpn, struct pcb_t *caller);
int __read_kernel_mem(struct pcb_t *caller, int vmaid, int rgid, addr_t offset, BYTE *data);

static int failures = 0;
static int checks = 0;

#define CHECK(cond)                                                    \
   do {                                                                \
      checks++;                                                        \
      if (!(cond)) {                                                   \
         failures++;                                                   \
         printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);      \
      }                                                                \
   } while (0)

#define GROUP(name) printf("\n==== %s ====\n", name)

/* ------------------------------------------------------------------ */
/* Fake M5: do_dma only queues, dma_wait_pid performs the copies      */
/* ------------------------------------------------------------------ */

static int dma_calls = 0;
static int dma_waits = 0;
static struct { struct pcb_t *p; uint64_t src, dst, len; } dma_q[64];
static int dma_qn = 0;

int do_dma(struct pcb_t *caller, uint64_t source, uint64_t destination, uint64_t length)
{
   if (dma_qn == 64)
      return DMA_ERR_BUSY;
   dma_calls++;
   dma_q[dma_qn].p = caller;
   dma_q[dma_qn].src = source;
   dma_q[dma_qn].dst = destination;
   dma_q[dma_qn].len = length;
   dma_qn++;
   return 0;
}

int dma_frame_busy(struct memphy_struct *ram, uint64_t address, uint64_t length)
{
   for (int i = 0; i < dma_qn; i++) {
      if (dma_q[i].p->krnl->mram != ram)
         continue;
      if ((address < dma_q[i].src + dma_q[i].len && dma_q[i].src < address + length) ||
          (address < dma_q[i].dst + dma_q[i].len && dma_q[i].dst < address + length))
         return 1;
   }
   return 0;
}

int dma_wait_pid(uint32_t pid)
{
   int i, ret = DMA_OK;
   uint64_t j;
   BYTE v;

   dma_waits++;
   for (i = 0; i < dma_qn; i++) {
      if (dma_q[i].p->pid != pid)
         continue;
      for (j = 0; j < dma_q[i].len; j++)
         if (MEMPHY_read(dma_q[i].p->krnl->mram, dma_q[i].src + j, &v) != 0 ||
             MEMPHY_write(dma_q[i].p->krnl->mram, dma_q[i].dst + j, v) != 0)
            ret = DMA_ERR_RANGE;
   }
   dma_qn = 0;
   return ret;
}

/* ------------------------------------------------------------------ */
/* Test world: 1 kernel, 1 running process (pid 1), RAM + 1 SWAP      */
/* ------------------------------------------------------------------ */

struct world {
   struct krnl_t k;
   struct pcb_t p;
   struct mm_struct user_mm, kernel_mm;
   struct memphy_struct ram, swp;
   struct memphy_struct *swps[PAGING_MAX_MMSWP];
};

static struct world *active_world;

static void dispose_world(void)
{
   struct world *w = active_world;
   if (w == NULL)
      return;
   finish_proc(&w->p);
   assert(libkmem_release_regions(&w->p) == 0);
   assert(destroy_mm(&w->user_mm, &w->k) == 0);
   assert(destroy_mm(&w->kernel_mm, &w->k) == 0);
   destroy_memphy(&w->ram);
   destroy_memphy(&w->swp);
   free(w);
   active_world = NULL;
}

static struct world *new_world(int ram_frames, int swp_frames)
{
   dispose_world();
   struct world *w = calloc(1, sizeof(*w));
   assert(w != NULL);
   assert(init_memphy(&w->ram, (addr_t)ram_frames * PGSZ, 1) == 0);
   assert(init_memphy(&w->swp, (addr_t)swp_frames * PGSZ, 1) == 0);
   w->swps[0] = &w->swp;
   w->k.mram = &w->ram;
   w->k.mswp = w->swps;
   w->k.active_mswp = &w->swp;
   w->k.mm = &w->kernel_mm;
   w->p.pid = 1;
   w->p.krnl = &w->k;
   w->p.mm = &w->user_mm;
   assert(init_mm(w->k.mm, NULL) == 0);
   assert(init_mm(w->p.mm, &w->p) == 0);
   init_scheduler();
   assert(add_proc(&w->p) == 0 && get_proc() == &w->p);
   active_world = w;
   return w;
}

/* BYTE is a signed char: compare bytes as uint8_t */
static uint8_t ram_at(struct world *w, addr_t a) { BYTE v = 0; MEMPHY_read(&w->ram, a, &v); return (uint8_t)v; }
static uint8_t swp_at(struct world *w, addr_t a) { BYTE v = 0; MEMPHY_read(&w->swp, a, &v); return (uint8_t)v; }
static addr_t fpn_of(struct mm_struct *mm, addr_t pgn) { return PAGING_FPN(pte_get_entry(mm, pgn, NULL)); }
static int rd(struct world *w, int reg, addr_t off) { uint32_t v = 0xFFFF; return libread(&w->p, reg, off, &v) == 0 ? (uint8_t)v : -1; }

/* ------------------------------------------------------------------ */

static void test_syscall_table(void)
{
   GROUP("T1 syscall table and dispatch");
   struct world *w = new_world(4, 4);

   CHECK(syscall_table_size == 2);
   CHECK(strcmp(sys_call_table[0], "0-sys_listsyscall") == 0);
   CHECK(strcmp(sys_call_table[1], "17-sys_memmap") == 0);
   CHECK(libsyscall(&w->p, 0, 0, 0, 0) == 0);   /* prints the table */
   CHECK(libsyscall(&w->p, 999, 0, 0, 0) == 0); /* unregistered -> sys_ni_syscall */
   finish_proc(&w->p);
   CHECK(libsyscall(&w->p, 0, 0, 0, 0) == -1); /* no longer running */
}

static void test_sys_memmap(void)
{
   GROUP("T2 sys_memmap (syscall 17)");
   struct world *w = new_world(2, 2);
   struct sc_regs r;

   CHECK(libsyscall(&w->p, 17, SYSMEM_IO_WRITE, 10, 0xAB) == -1);
   CHECK(ram_at(w, 10) == 0);

   memset(&r, 0, sizeof(r));
   r.a1 = SYSMEM_IO_READ;
   r.a2 = 10;
   CHECK(_syscall(&w->k, 1, 17, &r) == -1);

   r.a1 = SYSMEM_INC_OP; r.a2 = 0; r.a3 = 100;
   CHECK(_syscall(&w->k, 99, 17, &r) == -1);    /* pid 99 is not running */

   r.a1 = 42;
   CHECK(_syscall(&w->k, 1, 17, &r) == -1);     /* unknown memop */

   /* physical address outside RAM must be reported, not ignored */
   CHECK(libsyscall(&w->p, 17, SYSMEM_IO_WRITE, 2 * PGSZ + 5, 1) == -1);
   r.a1 = SYSMEM_IO_READ; r.a2 = 2 * PGSZ + 5;
   CHECK(_syscall(&w->k, 1, 17, &r) == -1);
}

static void test_alloc_free(void)
{
   GROUP("T3 liballoc / libfree bookkeeping");
   struct world *w = new_world(4, 4);
   struct mm_struct *mm = w->p.mm;

   CHECK(liballoc(&w->p, 100, 1) == 0);
   CHECK(mm->symrgtbl[1].rg_start == 0 && mm->symrgtbl[1].rg_end == 100);
   CHECK(mm->mmap->sbrk == 100 && mm->mmap->vm_end == PGSZ);
   CHECK(PAGING_PAGE_PRESENT(pte_get_entry(mm, 0, NULL)));

   CHECK(liballoc(&w->p, 200, 2) == 0);
   CHECK(mm->symrgtbl[2].rg_start == 100 && mm->symrgtbl[2].rg_end == 300);
   CHECK(mm->mmap->vm_end == PGSZ);             /* still fits in page 0 */

   CHECK(liballoc(&w->p, 5000, 3) == 0);
   CHECK(mm->symrgtbl[3].rg_start == 300 && mm->symrgtbl[3].rg_end == 5300);
   CHECK(mm->mmap->vm_end == 2 * PGSZ);
   CHECK(PAGING_PAGE_PRESENT(pte_get_entry(mm, 1, NULL)));

   CHECK(libfree(&w->p, 1) == 0);
   CHECK(mm->symrgtbl[1].rg_start == 0 && mm->symrgtbl[1].rg_end == 0);
   CHECK(libfree(&w->p, 1) == -1);              /* double free */
   CHECK(libfree(&w->p, 9) == -1);              /* never allocated */

   CHECK(liballoc(&w->p, 50, 4) == 0);
   CHECK(mm->symrgtbl[4].rg_start == 0);        /* reuses the freed hole */

   CHECK(liballoc(&w->p, 0, 5) == -1);
   CHECK(liballoc(&w->p, 10, PAGING_MAX_SYMTBL_SZ) == -1);

   /* Out of RAM: 1 frame only */
   w = new_world(1, 4);
   mm = w->p.mm;
   CHECK(liballoc(&w->p, 100, 1) == 0);
   CHECK(liballoc(&w->p, 5000, 2) == -1);       /* needs a 2nd frame */
   CHECK(mm->symrgtbl[2].rg_start == 0 && mm->symrgtbl[2].rg_end == 0);
   CHECK(mm->mmap->sbrk == 100);
   CHECK(liballoc(&w->p, 100, 3) == 0);         /* still room in page 0 */
}

static void test_read_write(void)
{
   GROUP("T4 libwrite / libread");
   struct world *w = new_world(4, 4);
   struct mm_struct *mm = w->p.mm;

   /* sc2-style: "P0" at the start of a region in page 0 */
   CHECK(liballoc(&w->p, 100, 1) == 0);
   CHECK(libwrite(&w->p, 80, 1, 0) == 0);
   CHECK(libwrite(&w->p, 48, 1, 1) == 0);
   CHECK(rd(w, 1, 0) == 80);
   CHECK(rd(w, 1, 1) == 48);
   CHECK(ram_at(w, fpn_of(mm, 0) * PGSZ + 0) == 80);

   CHECK(libwrite(&w->p, 1, 1, 100) == -1);     /* offset == size */
   CHECK(rd(w, 1, 100) == -1);

   /* byte 500 of page 0: past the first 256 bytes */
   CHECK(liballoc(&w->p, 600, 2) == 0);         /* [100, 700) */
   CHECK(libwrite(&w->p, 0x77, 2, 400) == 0);   /* vaddr 500 */
   CHECK(rd(w, 2, 400) == 0x77);
   CHECK(ram_at(w, fpn_of(mm, 0) * PGSZ + 500) == 0x77);

   /* a region that lives in page 1 */
   CHECK(liballoc(&w->p, 5000, 3) == 0);        /* [700, 5700) */
   CHECK(libwrite(&w->p, 0x66, 3, 4000) == 0);  /* vaddr 4700 = page 1 + 604 */
   CHECK(rd(w, 3, 4000) == 0x66);
   CHECK(ram_at(w, fpn_of(mm, 1) * PGSZ + 604) == 0x66);

   /* First page in a second PT table. */
   addr_t start = 512 * PGSZ;
   struct vm_rg_struct upper = {0};
   CHECK(vm_map_ram(&w->p, start, start + PGSZ, start, 1, &upper) == 0);
   mm->symrgtbl[4] = upper;
   CHECK(libwrite(&w->p, 0x42, 4, 0) == 0);
   CHECK(rd(w, 4, 0) == 0x42);
}

static void test_swap(void)
{
   GROUP("T5 pg_getpage swap-in (FIFO victim)");
   struct world *w = new_world(1, 4);           /* RAM holds one page */
   struct mm_struct *mm = w->p.mm;
   addr_t s;
   addr_t fpn = (addr_t)-1;

   CHECK(liballoc(&w->p, 100, 1) == 0);         /* page 0 -> frame 0 */
   CHECK(libwrite(&w->p, 0x11, 1, 0) == 0);

   /* page 1 lives in swap frame s, holding 0x5A at byte 7 */
   CHECK(MEMPHY_get_freefp(&w->swp, &s) == 0);
   MEMPHY_write(&w->swp, s * PGSZ + 7, 0x5A);
   pte_set_swap(&w->p, 1, 0, s);

   CHECK(pg_getpage(mm, 1, &fpn, &w->p) == 0);
   CHECK(fpn == 0);                             /* took the victim's frame */
   CHECK(ram_at(w, 7) == 0x5A);
   CHECK(PAGING_PAGE_PRESENT(pte_get_entry(mm, 1, NULL)));
   CHECK(!PAGING_PAGE_PRESENT(pte_get_entry(mm, 0, NULL)) && (pte_get_entry(mm, 0, NULL) & PAGING_PTE_SWAPPED_MASK));
   CHECK(swp_at(w, PAGING_PTE_SWP(pte_get_entry(mm, 0, NULL)) * PGSZ) == 0x11); /* victim saved */

   CHECK(pg_getpage(mm, 0, &fpn, &w->p) == 0);  /* page 1 is the victim now */
   CHECK(ram_at(w, (addr_t)fpn * PGSZ) == 0x11);
   CHECK(rd(w, 1, 0) == 0x11);

   /* page not in RAM and nothing to evict */
   w = new_world(1, 4);
   CHECK(pg_getpage(w->p.mm, 3, &fpn, &w->p) == -1);
}

static void test_fifo(void)
{
   GROUP("T6 find_victim_page FIFO order");
   struct mm_struct mm;
   addr_t v = 0;

   memset(&mm, 0, sizeof(mm));
   CHECK(find_victim_page(&mm, &v) == -1);
   enlist_pgn_node(&mm.fifo_pgn, 1);
   enlist_pgn_node(&mm.fifo_pgn, 2);
   enlist_pgn_node(&mm.fifo_pgn, 3);
   CHECK(find_victim_page(&mm, &v) == 0 && v == 1);
   CHECK(find_victim_page(&mm, &v) == 0 && v == 2);
   CHECK(find_victim_page(&mm, &v) == 0 && v == 3);
   CHECK(find_victim_page(&mm, &v) == -1);
}

static void test_kernel_mem(void)
{
   GROUP("T7 kmalloc / copy_from_user / copy_to_user");
   struct world *w = new_world(4, 4);
   struct mm_struct *kmm = w->k.mm;
   BYTE b = 0;
   int i;

   CHECK(libkmem_malloc(&w->p, 0, 0) == -1);
   CHECK(libkmem_malloc(&w->p, 8, PAGING_MAX_SYMTBL_SZ) == -1);

   /* end to end: kmalloc must map pages in the KERNEL page table */
   CHECK(liballoc(&w->p, 16, 1) == 0);
   for (i = 0; i < 4; i++)
      libwrite(&w->p, "abcd"[i], 1, i);
   CHECK(libkmem_malloc(&w->p, 64, 0) == 0);
   struct vm_rg_struct *kernel_region = w->p.kernel_regions[0];
   CHECK(kernel_region != NULL && kernel_region->rg_start == 0 && kernel_region->rg_end == 64);
   CHECK(PAGING_PAGE_PRESENT(pte_get_entry(kmm, 0, NULL)));
   CHECK(libkmem_copy_from_user(&w->p, 1, 0, 0, 4) == 0);
   CHECK(__read_kernel_mem(&w->p, 0, 0, 2, &b) == 0 && b == 'c');

   /* Test both copy directions with an independently allocated kernel region. */
   w = new_world(4, 4);
   CHECK(liballoc(&w->p, 16, 1) == 0);
   for (i = 0; i < 4; i++)
      libwrite(&w->p, "abcd"[i], 1, i);
   CHECK(libkmem_malloc(&w->p, 64, 0) == 0);

   CHECK(libkmem_copy_from_user(&w->p, 1, 0, 0, 4) == 0);
   CHECK(__read_kernel_mem(&w->p, 0, 0, 0, &b) == 0 && b == 'a');
   CHECK(__read_kernel_mem(&w->p, 0, 0, 3, &b) == 0 && b == 'd');
   CHECK(liballoc(&w->p, 16, 2) == 0);
   CHECK(libkmem_copy_to_user(&w->p, 0, 2, 0, 4) == 0);
   CHECK(rd(w, 2, 0) == 'a' && rd(w, 2, 3) == 'd');
   CHECK(libkmem_copy_from_user(&w->p, 1, 0, 0, 20) == -1); /* past user region */
}

static void test_kernel_regions_per_pid(void)
{
   GROUP("Kernel region IDs are local to each PID");
   struct world *w = new_world(4, 0);
   struct mm_struct other_mm;
   struct pcb_t other = {.pid = 2, .mm = &other_mm, .krnl = &w->k};
   BYTE value = 0;

   CHECK(liballoc(&w->p, 16, 1) == 0);
   CHECK(libwrite(&w->p, 'A', 1, 0) == 0);
   assert(libkmem_malloc(&w->p, 16, 2) == 0);
   CHECK(libkmem_malloc(&w->p, 16, 2) == -1); /* Duplicate within the same PID. */
   CHECK(libkmem_copy_from_user(&w->p, 1, 2, 0, 1) == 0);
   addr_t first = w->p.kernel_regions[2]->rg_start;

   finish_proc(&w->p);
   assert(init_mm(&other_mm, &other) == 0);
   assert(add_proc(&other) == 0 && get_proc() == &other);
   CHECK(liballoc(&other, 16, 1) == 0);
   CHECK(libwrite(&other, 'B', 1, 0) == 0);
   CHECK(libkmem_copy_to_user(&other, 2, 1, 0, 1) == -1);
   CHECK(libmem_dma_memcpy(&other, 1, 2, 0, 1) == -1);
   assert(libkmem_malloc(&other, 16, 2) == 0);
   addr_t second = other.kernel_regions[2]->rg_start;
   CHECK(second >= first + 16);
   CHECK(libmem_dma_memcpy(&other, 1, 2, 0, 1) == 0);
   CHECK(__read_kernel_mem(&other, 0, 2, 0, &value) == 0 && value == 'B');

   finish_proc(&other);
   CHECK(libkmem_release_regions(&other) == 0);
   CHECK(other.kernel_regions[2] == NULL);
   assert(destroy_mm(&other_mm, &w->k) == 0);
   assert(add_proc(&w->p) == 0 && get_proc() == &w->p);
   CHECK(__read_kernel_mem(&w->p, 0, 2, 0, &value) == 0 && value == 'A');
   assert(libkmem_malloc(&w->p, 16, 3) == 0);
   CHECK(w->p.kernel_regions[3]->rg_start == second);
   CHECK(__read_kernel_mem(&w->p, 0, 3, 0, &value) == 0 && value == 0);
}

static void test_dma(void)
{
   GROUP("T8 libmem_dma_memcpy -> do_dma");
   struct world *w = new_world(4, 4);
   int i, ok;

   CHECK(liballoc(&w->p, 100, 1) == 0);         /* [0, 100)   */
   CHECK(liballoc(&w->p, 100, 2) == 0);         /* [100, 200) */
   for (i = 0; i < 100; i++)
      libwrite(&w->p, (BYTE)(i * 3), 1, i);

   dma_calls = dma_waits = 0;
   CHECK(libmem_dma_memcpy(&w->p, 1, 2, 0, 100) == 0);
   CHECK(dma_calls == 1);
   CHECK(dma_waits == 1 && dma_qn == 0);        /* finished before returning */
   for (ok = 1, i = 0; i < 100; i++)
      ok &= rd(w, 2, i) == (uint8_t)(i * 3);
   CHECK(ok);

   dma_calls = dma_waits = 0;
   CHECK(libmem_dma_memcpy(&w->p, 1, 2, 50, 60) == -1); /* 50+60 > 100 */
   CHECK(libmem_dma_memcpy(&w->p, 7, 2, 0, 10) == -1);  /* no region 7 */
   CHECK(dma_calls == 0 && dma_waits == 0);     /* nothing queued, nothing to wait */
   CHECK(libmem_dma_memcpy(&w->p, 1, 2, 0, 0) == 0);

   /* source crosses the page 0 / page 1 boundary: two descriptors */
   CHECK(liballoc(&w->p, 5000, 3) == 0);        /* [200, 5200)   */
   CHECK(liballoc(&w->p, 5000, 4) == 0);        /* [5200, 10200) */
   for (ok = 1, i = 0; i < 200; i++)
      ok &= libwrite(&w->p, (BYTE)(i + 1), 3, 3800 + i) == 0; /* vaddr 4000..4199 */
   CHECK(ok);
   dma_calls = 0;
   CHECK(libmem_dma_memcpy(&w->p, 3, 4, 3800, 200) == 0);
   CHECK(dma_calls == 2);
   for (ok = 1, i = 0; i < 200; i++)
      ok &= rd(w, 4, 3800 + i) == (uint8_t)(i + 1);
   CHECK(ok);
}

static int nfree(struct memphy_struct *mp)
{
   int n = 0;
   struct framephy_struct *f;
   for (f = mp->free_fp_list; f != NULL; f = f->fp_next)
      n++;
   return n;
}

static void test_free_pcb_memph(void)
{
   GROUP("T9 destroy_mm (process exit)");
   struct world *w = new_world(4, 4);
   struct mm_struct *mm = w->p.mm;
   addr_t s;

   CHECK(nfree(&w->ram) == 4);                 /* nothing mapped */
   CHECK(nfree(&w->ram) == 4 && nfree(&w->swp) == 4);

   CHECK(liballoc(&w->p, 5000, 1) == 0);        /* pages 0 and 1 in RAM */
   CHECK(nfree(&w->ram) == 2);

   /* move page 1 to swap by hand */
   MEMPHY_put_freefp(&w->ram, fpn_of(mm, 1));
   MEMPHY_get_freefp(&w->swp, &s);
   pte_set_swap(&w->p, 1, 0, s);
   CHECK(nfree(&w->ram) == 3 && nfree(&w->swp) == 3);

   finish_proc(&w->p);
   CHECK(destroy_mm(mm, &w->k) == 0);
   CHECK(nfree(&w->ram) == 4);                  /* each frame back exactly once */
   CHECK(nfree(&w->swp) == 4);
   CHECK(mm->pgd == NULL && mm->mmap == NULL);
}

int main(void)
{
   setvbuf(stdout, NULL, _IONBF, 0);
   test_syscall_table();
   test_sys_memmap();
   test_alloc_free();
   test_read_write();
   test_swap();
   test_fifo();
   test_kernel_mem();
   test_kernel_regions_per_pid();
   test_dma();
   test_free_pcb_memph();

   dispose_world();
   printf("\n==== SUMMARY ====\n");
   printf("M4 tests: %d/%d checks passed\n", checks - failures, checks);
   return failures;
}
