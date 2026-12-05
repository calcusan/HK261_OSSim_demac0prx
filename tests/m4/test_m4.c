/*
 * M4 standalone tests: libmem.c, libstd.c, syscall.c, sys_mem.c, sys_listsyscall.c
 *
 * Real code under test : all M4 files above
 * Real code used       : M2 mm-memphy.c (RAM/SWAP frames), M2 mm-vm.c (inc_vma_limit)
 * Faked in this file   : M3 page table (pte_*, vm_map_ram, __swap_cp_page, ...)
 *                        and M5 do_dma/dma_wait_pid/dma_wait_range (async: queued
 *                        copies happen when the CPU waits, like the real engine). The fakes follow the contract of the
 *                        M3 branch: 4096-byte pages (pgn = vaddr >> 12, MM64),
 *                        PTE bits from mm.h, vm_map_ram maps into caller->mm.
 *
 * Run from anywhere:  tests/m4/run_m4_tests.sh
 * Exit code = number of failed checks.
 */
#include "common.h"
#include "mm64.h"
#include "syscall.h"
#include "libmem.h"
#include "queue.h"
#include "dma.h"
#include <stdlib.h>
#include <string.h>

#define PGSZ PAGING64_PAGESZ
#define NPGN 512 /* 2 MB of virtual space per mm is plenty here */

/* M4 internals that have no header prototype */
int pg_getpage(struct mm_struct *mm, int pgn, int *fpn, struct pcb_t *caller);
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
/* Fake M3: flat page table in mm->pgd, one addr_t PTE per 4 KB page   */
/* ------------------------------------------------------------------ */

addr_t pte_get_entry(struct mm_struct *mm, addr_t pgn, struct pcb_t *caller)
{
   (void)caller;
   if (mm == NULL || mm->pgd == NULL || pgn >= NPGN)
      return 0;
   return mm->pgd[pgn];
}

int pte_set_entry(struct mm_struct *mm, addr_t pgn, uint64_t pte_val, struct pcb_t *caller)
{
   (void)caller;
   if (mm == NULL || mm->pgd == NULL || pgn >= NPGN)
      return -1;
   mm->pgd[pgn] = pte_val;
   return 0;
}

int pte_set_fpn(struct mm_struct *mm, addr_t pgn, addr_t fpn, struct pcb_t *caller)
{
   (void)caller;
   if (mm == NULL || mm->pgd == NULL || pgn >= NPGN)
      return -1;
   mm->pgd[pgn] = PAGING_PTE_PRESENT_MASK | (fpn << PAGING_PTE_FPN_LOBIT);
   return 0;
}

/* Same signature as M3: always writes caller->mm */
int pte_set_swap(struct pcb_t *caller, addr_t pgn, int swptyp, addr_t swpoff)
{
   if (caller == NULL || caller->mm == NULL || pgn >= NPGN)
      return -1;
   caller->mm->pgd[pgn] = PAGING_PTE_SWAPPED_MASK |
                          ((addr_t)swptyp << PAGING_PTE_SWPTYP_LOBIT) |
                          (swpoff << PAGING_PTE_SWPOFF_LOBIT);
   return 0;
}

/* Like the M3 branch: take incpgnum RAM frames (all or nothing), map them
 * at mapstart in caller->mm. No mm argument, so it cannot map kernel pages. */
addr_t vm_map_ram(struct pcb_t *caller, addr_t astart, addr_t aend, addr_t mapstart,
                  int incpgnum, struct vm_rg_struct *ret_rg)
{
   addr_t got[64];
   int i;
   (void)astart;
   (void)aend;

   if (caller == NULL || incpgnum < 0 || incpgnum > 64)
      return (addr_t)-1;
   for (i = 0; i < incpgnum; i++)
      if (MEMPHY_get_freefp(caller->krnl->mram, &got[i]) != 0) {
         while (i--)
            MEMPHY_put_freefp(caller->krnl->mram, got[i]);
         return (addr_t)-1;
      }
   for (i = 0; i < incpgnum; i++)
      pte_set_fpn(caller->mm, mapstart / PGSZ + i, got[i], caller);
   if (ret_rg) {
      ret_rg->rg_start = mapstart;
      ret_rg->rg_end = mapstart + (addr_t)incpgnum * PGSZ;
   }
   return 0;
}

int __swap_cp_page(struct memphy_struct *mpsrc, addr_t srcfpn,
                   struct memphy_struct *mpdst, addr_t dstfpn)
{
   addr_t i;
   BYTE v;
   for (i = 0; i < PGSZ; i++) {
      if (MEMPHY_read(mpsrc, srcfpn * PGSZ + i, &v) != 0 ||
          MEMPHY_write(mpdst, dstfpn * PGSZ + i, v) != 0)
         return -1;
   }
   return 0;
}

int enlist_pgn_node(struct pgn_t **plist, addr_t pgn)
{
   struct pgn_t *n = malloc(sizeof(*n));
   n->pgn = pgn;
   n->pg_next = *plist; /* newest at head, as in M3 */
   *plist = n;
   return 0;
}

int vmap_pgd_memset(struct pcb_t *caller, addr_t addr, int pgnum) { (void)caller; (void)addr; (void)pgnum; return 0; }
int print_list_rg(struct vm_rg_struct *rg) { (void)rg; return 0; }
int print_pgtbl(struct pcb_t *ip, addr_t start, addr_t end) { (void)ip; (void)start; (void)end; return 0; }

/* ------------------------------------------------------------------ */
/* Fake M5: do_dma only queues; a wait performs the queued copies     */
/* ------------------------------------------------------------------ */

static int dma_calls = 0;
static int dma_waits = 0;        /* dma_wait_pid calls   */
static int dma_range_waits = 0;  /* dma_wait_range calls that had to wait */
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

/* The "engine" finishes the queued copies of pid */
static int dma_run(uint32_t pid)
{
   int i, ret = DMA_OK;
   uint64_t j;
   BYTE v;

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

int dma_wait_pid(uint32_t pid)
{
   dma_waits++;
   return dma_run(pid);
}

/* Waits only when [address, address+length) touches a queued destination,
 * or a queued source when writing */
int dma_wait_range(struct memphy_struct *ram, uint64_t address, uint64_t length, int is_write)
{
   int i;

   for (i = 0; i < dma_qn; i++) {
      int dst = address < dma_q[i].dst + dma_q[i].len && dma_q[i].dst < address + length;
      int src = address < dma_q[i].src + dma_q[i].len && dma_q[i].src < address + length;
      if (dma_q[i].p->krnl->mram == ram && (dst || (is_write && src))) {
         dma_range_waits++;
         return dma_run(dma_q[i].p->pid) == DMA_OK ? DMA_OK : DMA_ERR_HW;
      }
   }
   return DMA_OK;
}

/* ------------------------------------------------------------------ */
/* Test world: 1 kernel, 1 running process (pid 1), RAM + 1 SWAP      */
/* ------------------------------------------------------------------ */

struct world {
   struct krnl_t k;
   struct pcb_t p;
   struct queue_t running;
   struct memphy_struct ram, swp;
   struct memphy_struct *swps[1];
};

static struct mm_struct *new_mm(void)
{
   struct mm_struct *mm = calloc(1, sizeof(*mm));
   struct vm_area_struct *vma = calloc(1, sizeof(*vma));
   mm->pgd = calloc(NPGN, sizeof(addr_t));
   vma->vm_id = 0;
   vma->vm_mm = mm;
   mm->mmap = vma;
   return mm;
}

static struct world *new_world(int ram_frames, int swp_frames)
{
   struct world *w = calloc(1, sizeof(*w));
   init_memphy(&w->ram, (addr_t)ram_frames * PGSZ, 1);
   init_memphy(&w->swp, (addr_t)swp_frames * PGSZ, 1);
   w->swps[0] = &w->swp;
   w->k.mram = &w->ram;
   w->k.mswp = w->swps;
   w->k.active_mswp = &w->swp;
   w->k.active_mswp_id = 0;
   w->k.mm = new_mm();
   w->k.running_list = &w->running;
   w->p.pid = 1;
   w->p.krnl = &w->k;
   w->p.mm = new_mm();
   w->running.proc[0] = &w->p;
   w->running.size = 1;
   return w;
}

/* BYTE is a signed char: compare bytes as uint8_t */
static uint8_t ram_at(struct world *w, addr_t a) { BYTE v = 0; MEMPHY_read(&w->ram, a, &v); return (uint8_t)v; }
static uint8_t swp_at(struct world *w, addr_t a) { BYTE v = 0; MEMPHY_read(&w->swp, a, &v); return (uint8_t)v; }
static addr_t fpn_of(struct mm_struct *mm, addr_t pgn) { return PAGING_FPN(mm->pgd[pgn]); }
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
}

static void test_sys_memmap(void)
{
   GROUP("T2 sys_memmap (syscall 17)");
   struct world *w = new_world(2, 2);
   struct sc_regs r;

   CHECK(libsyscall(&w->p, 17, SYSMEM_IO_WRITE, 10, 0xAB) == 0);
   CHECK(ram_at(w, 10) == 0xAB);

   memset(&r, 0, sizeof(r));
   r.a1 = SYSMEM_IO_READ;
   r.a2 = 10;
   CHECK(_syscall(&w->k, 1, 17, &r) == 0);
   CHECK((uint8_t)r.a3 == 0xAB);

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
   CHECK(PAGING_PAGE_PRESENT(mm->pgd[0]));

   CHECK(liballoc(&w->p, 200, 2) == 0);
   CHECK(mm->symrgtbl[2].rg_start == 100 && mm->symrgtbl[2].rg_end == 300);
   CHECK(mm->mmap->vm_end == PGSZ);             /* still fits in page 0 */

   CHECK(liballoc(&w->p, 5000, 3) == 0);
   CHECK(mm->symrgtbl[3].rg_start == 300 && mm->symrgtbl[3].rg_end == 5300);
   CHECK(mm->mmap->vm_end == 2 * PGSZ);
   CHECK(PAGING_PAGE_PRESENT(mm->pgd[1]));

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
}

static void test_swap(void)
{
   GROUP("T5 pg_getpage swap-in (FIFO victim)");
   struct world *w = new_world(1, 4);           /* RAM holds one page */
   struct mm_struct *mm = w->p.mm;
   addr_t s;
   int fpn = -1;

   CHECK(liballoc(&w->p, 100, 1) == 0);         /* page 0 -> frame 0 */
   CHECK(libwrite(&w->p, 0x11, 1, 0) == 0);

   /* page 1 lives in swap frame s, holding 0x5A at byte 7 */
   CHECK(MEMPHY_get_freefp(&w->swp, &s) == 0);
   MEMPHY_write(&w->swp, s * PGSZ + 7, 0x5A);
   pte_set_swap(&w->p, 1, 0, s);
   enlist_pgn_node(&mm->fifo_pgn, 0);

   CHECK(pg_getpage(mm, 1, &fpn, &w->p) == 0);
   CHECK(fpn == 0);                             /* took the victim's frame */
   CHECK(ram_at(w, 7) == 0x5A);
   CHECK(PAGING_PAGE_PRESENT(mm->pgd[1]));
   CHECK(!PAGING_PAGE_PRESENT(mm->pgd[0]) && (mm->pgd[0] & PAGING_PTE_SWAPPED_MASK));
   CHECK(swp_at(w, PAGING_PTE_SWP(mm->pgd[0]) * PGSZ) == 0x11); /* victim saved */

   CHECK(pg_getpage(mm, 0, &fpn, &w->p) == 0);  /* page 1 is the victim now */
   CHECK(ram_at(w, (addr_t)fpn * PGSZ) == 0x11);
   CHECK(rd(w, 1, 0) == 0x11);

   /* page not in RAM and nothing to evict */
   w = new_world(1, 4);
   pte_set_swap(&w->p, 3, 0, 0);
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
   addr_t kf;
   int i;

   CHECK(libkmem_malloc(&w->p, 0, 0) == -1);
   CHECK(libkmem_malloc(&w->p, 8, PAGING_MAX_SYMTBL_SZ) == -1);

   /* end to end: kmalloc must map pages in the KERNEL page table */
   CHECK(liballoc(&w->p, 16, 1) == 0);
   for (i = 0; i < 4; i++)
      libwrite(&w->p, "abcd"[i], 1, i);
   CHECK(libkmem_malloc(&w->p, 64, 0) == 0);
   CHECK(kmm->symrgtbl[0].rg_start == 0 && kmm->symrgtbl[0].rg_end == 64);
   CHECK(PAGING_PAGE_PRESENT(kmm->pgd[0]));
   CHECK(libkmem_copy_from_user(&w->p, 1, 0, 0, 4) == 0);
   CHECK(__read_kernel_mem(&w->p, 0, 0, 2, &b) == 0 && b == 'c');

   /* copy logic alone: kernel region mapped by hand */
   w = new_world(4, 4);
   kmm = w->k.mm;
   CHECK(liballoc(&w->p, 16, 1) == 0);
   for (i = 0; i < 4; i++)
      libwrite(&w->p, "abcd"[i], 1, i);
   MEMPHY_get_freefp(&w->ram, &kf);
   pte_set_fpn(kmm, 0, kf, &w->p);
   kmm->mmap->vm_end = PGSZ;
   kmm->mmap->sbrk = 64;
   kmm->symrgtbl[0].rg_start = 0;
   kmm->symrgtbl[0].rg_end = 64;

   CHECK(libkmem_copy_from_user(&w->p, 1, 0, 0, 4) == 0);
   CHECK(__read_kernel_mem(&w->p, 0, 0, 0, &b) == 0 && b == 'a');
   CHECK(__read_kernel_mem(&w->p, 0, 0, 3, &b) == 0 && b == 'd');
   CHECK(liballoc(&w->p, 16, 2) == 0);
   CHECK(libkmem_copy_to_user(&w->p, 0, 2, 0, 4) == 0);
   CHECK(rd(w, 2, 0) == 'a' && rd(w, 2, 3) == 'd');
   CHECK(libkmem_copy_from_user(&w->p, 1, 0, 0, 20) == -1); /* past user region */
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

   dma_calls = dma_waits = dma_range_waits = 0;
   CHECK(libmem_dma_memcpy(&w->p, 1, 2, 0, 100) == 0);
   CHECK(dma_calls == 1);
   CHECK(dma_waits == 0 && dma_qn == 1);        /* returns at once, copy still queued */
   CHECK(rd(w, 1, 0) == 0);                     /* reading the source does not wait */
   CHECK(dma_range_waits == 0 && dma_qn == 1);
   for (ok = 1, i = 0; i < 100; i++)
      ok &= rd(w, 2, i) == (uint8_t)(i * 3);
   CHECK(ok);                                   /* reading the destination waited */
   CHECK(dma_range_waits == 1 && dma_qn == 0);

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
   GROUP("T9 free_pcb_memph (process exit)");
   struct world *w = new_world(4, 4);
   struct mm_struct *mm = w->p.mm;
   addr_t s;

   CHECK(free_pcb_memph(&w->p) == 0);           /* nothing mapped */
   CHECK(nfree(&w->ram) == 4 && nfree(&w->swp) == 4);

   CHECK(liballoc(&w->p, 5000, 1) == 0);        /* pages 0 and 1 in RAM */
   CHECK(nfree(&w->ram) == 2);

   /* move page 1 to swap by hand */
   MEMPHY_put_freefp(&w->ram, fpn_of(mm, 1));
   MEMPHY_get_freefp(&w->swp, &s);
   pte_set_swap(&w->p, 1, 0, s);
   CHECK(nfree(&w->ram) == 3 && nfree(&w->swp) == 3);

   CHECK(free_pcb_memph(&w->p) == 0);
   CHECK(nfree(&w->ram) == 4);                  /* each frame back exactly once */
   CHECK(nfree(&w->swp) == 4);
   CHECK(mm->pgd[0] == 0 && mm->pgd[1] == 0);
}

int main(void)
{
   setvbuf(stdout, NULL, _IONBF, 0);
   test_syscall_table();
   // test_sys_memmap();
   // test_alloc_free();
   // test_read_write();
   // test_swap();
   // test_fifo();
   // test_kernel_mem();
   // test_dma();
   // test_free_pcb_memph();

   printf("\n==== SUMMARY ====\n");
   printf("M4 tests: %d/%d checks passed\n", checks - failures, checks);
   return failures;
}
