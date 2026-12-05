/*
 * M2 standalone tests for src/mm-vm.c. The page mappers and swap copy
 * are stubbed, so no page table is needed.
 *
 * Build & run from the repository root:
 *   gcc -std=gnu11 -Wall -Iinclude -pthread tests/m2/test_mmvm.c \
 *       src/mm-vm.c -o test_mmvm && ./test_mmvm
 */
#include "mm.h"
#include "mm64.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PG 4096

static int failures = 0, checks = 0;
#define CHECK(cond)                                                       \
   do {                                                                   \
      checks++;                                                           \
      if (!(cond)) {                                                      \
         failures++;                                                      \
         printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);         \
      }                                                                   \
   } while (0)

struct vm_rg_struct *get_vm_area_node_at_brk(struct pcb_t *caller, int vmaid, addr_t alignedsz);
int __mm_swap_page(struct pcb_t *caller, addr_t vicfpn, addr_t swpfpn);
int inc_vma_limit_mm(struct pcb_t *caller, struct mm_struct *mm, int vmaid, addr_t inc_sz);

/* ---- stubs for M3's functions ---- */
static int map_calls, map_fail;
static struct mm_struct *mapped_mm;
static addr_t m_astart, m_aend, m_mapstart;
static int m_pages;

static addr_t map_pages(struct mm_struct *mm, addr_t astart, addr_t aend,
                        addr_t mapstart, int incpgnum, struct vm_rg_struct *ret_rg)
{
   mapped_mm = mm;
   map_calls++;
   m_astart = astart; m_aend = aend; m_mapstart = mapstart; m_pages = incpgnum;
   if (map_fail) return (addr_t)-1;
   /* M3's documented preconditions */
   if (mapstart % PG != 0 || incpgnum <= 0 || mapstart < astart ||
       mapstart + (addr_t)incpgnum * PG > aend)
      return (addr_t)-1;
   ret_rg->rg_start = mapstart;
   ret_rg->rg_end = mapstart + (addr_t)incpgnum * PG;
   return 0;
}

addr_t vm_map_ram(struct pcb_t *caller, addr_t astart, addr_t aend,
                  addr_t mapstart, int incpgnum, struct vm_rg_struct *ret_rg)
{
   return map_pages(caller->mm, astart, aend, mapstart, incpgnum, ret_rg);
}

addr_t vm_map_kernel(struct pcb_t *caller, addr_t astart, addr_t aend,
                     addr_t mapstart, int incpgnum, struct vm_rg_struct *ret_rg)
{
   return map_pages(caller->krnl->mm, astart, aend, mapstart, incpgnum, ret_rg);
}

static int swap_calls;
static addr_t s_src, s_dst;
static struct memphy_struct *s_mpsrc, *s_mpdst;
int __swap_cp_page(struct memphy_struct *mpsrc, addr_t srcfpn,
                   struct memphy_struct *mpdst, addr_t dstfpn)
{
   swap_calls++;
   s_mpsrc = mpsrc; s_mpdst = mpdst; s_src = srcfpn; s_dst = dstfpn;
   return 0;
}

/* ---- helpers ---- */
static struct vm_area_struct *mk_vma(struct mm_struct *mm, unsigned long id,
                                     addr_t start, addr_t end)
{
   struct vm_area_struct *v = calloc(1, sizeof(*v));
   struct vm_area_struct **pp = &mm->mmap;
   v->vm_id = id; v->vm_start = start; v->vm_end = end; v->sbrk = start;
   v->vm_mm = mm;
   while (*pp) pp = &(*pp)->vm_next;
   *pp = v;
   return v;
}

static struct pcb_t *mk_proc(void)
{
   struct pcb_t *p = calloc(1, sizeof(*p));
   p->mm = calloc(1, sizeof(*p->mm));
   p->krnl = calloc(1, sizeof(*p->krnl));
   return p;
}

static void t1_get_vma(void)
{
   struct pcb_t *p = mk_proc();
   struct vm_area_struct *a, *b, *c;
   printf("T1 get_vma_by_num\n");
   CHECK(get_vma_by_num(p->mm, 0) == NULL);           /* empty list */
   CHECK(get_vma_by_num(NULL, 0) == NULL);
   a = mk_vma(p->mm, 0, 0, 0);
   b = mk_vma(p->mm, 1, 8192, 12288);
   c = mk_vma(p->mm, 3, 20000, 24000);
   CHECK(get_vma_by_num(p->mm, 0) == a);
   CHECK(get_vma_by_num(p->mm, 1) == b);
   CHECK(get_vma_by_num(p->mm, 3) == c);
   CHECK(get_vma_by_num(p->mm, 2) == NULL);           /* gap in ids */
   CHECK(get_vma_by_num(p->mm, 5) == NULL);           /* past the end */
   CHECK(get_vma_by_num(p->mm, -1) == NULL);
}

static void t2_overlap(void)
{
   struct pcb_t *p = mk_proc();
   printf("T2 validate_overlap_vm_area\n");
   mk_vma(p->mm, 0, 0, PG);
   mk_vma(p->mm, 1, 2 * PG, 3 * PG);
   mk_vma(p->mm, 2, 5000, 5000);                      /* empty area */

   CHECK(validate_overlap_vm_area(p, 0, 0, 2 * PG) == 0);       /* touching */
   CHECK(validate_overlap_vm_area(p, 0, 0, 2 * PG + 1) == -1);  /* 1 byte in */
   CHECK(validate_overlap_vm_area(p, 0, 0, PG) == 0);           /* itself */
   CHECK(validate_overlap_vm_area(p, 0, 0, 4 * PG) == -1);      /* swallows 1 */
   CHECK(validate_overlap_vm_area(p, 1, PG, 2 * PG) == 0);      /* gap fits */
   CHECK(validate_overlap_vm_area(p, 1, PG - 1, 3 * PG) == -1); /* hits area 0 */
   CHECK(validate_overlap_vm_area(p, 0, 100, 100) == -1);       /* empty plan */
   CHECK(validate_overlap_vm_area(p, 0, 200, 100) == -1);       /* reversed */
   CHECK(validate_overlap_vm_area(p, 9, 0, PG) == -1);          /* bad vmaid */
   CHECK(validate_overlap_vm_area(NULL, 0, 0, PG) == -1);
}

static void t3_inc(void)
{
   struct pcb_t *p = mk_proc();
   struct vm_area_struct *v0 = mk_vma(p->mm, 0, 0, 0);
   struct vm_area_struct *v1 = mk_vma(p->mm, 1, 4 * PG, 5 * PG);
   printf("T3 inc_vma_limit\n");

   map_calls = 0;
   CHECK(inc_vma_limit(p, 0, 100) == 0);               /* first alloc */
   CHECK(map_calls == 1 && m_astart == 0 && m_aend == PG &&
         m_mapstart == 0 && m_pages == 1);
   CHECK(v0->vm_end == PG && v0->sbrk == 100);

   CHECK(inc_vma_limit(p, 0, 200) == 0);               /* fits mapped space */
   CHECK(map_calls == 1);                              /* no new mapping */
   CHECK(v0->vm_end == PG && v0->sbrk == 300);

   CHECK(inc_vma_limit(p, 0, 4000) == 0);              /* crosses a page */
   CHECK(map_calls == 2 && m_mapstart == PG && m_pages == 1 &&
         m_aend == 2 * PG);
   CHECK(v0->vm_end == 2 * PG && v0->sbrk == 4300);

   CHECK(inc_vma_limit(p, 0, 3892) == 0);              /* sbrk lands on page end */
   CHECK(map_calls == 2 && v0->sbrk == 2 * PG && v0->vm_end == 2 * PG);

   CHECK(inc_vma_limit(p, 0, 1) == 0);                 /* 1 byte over */
   CHECK(map_calls == 3 && m_pages == 1 && v0->vm_end == 3 * PG &&
         v0->sbrk == 2 * PG + 1);

   /* growing to exactly the start of area 1 is allowed (touching) */
   CHECK(inc_vma_limit(p, 0, PG - 1) == 0);
   CHECK(v0->vm_end == 3 * PG);
   CHECK(inc_vma_limit(p, 0, PG) == 0);                /* new_end = 4*PG */
   CHECK(v0->vm_end == 4 * PG);

   /* one more byte would enter area 1 -> rejected, nothing changes, no mapping */
   map_calls = 0;
   {
      addr_t before_sbrk = v0->sbrk, before_end = v0->vm_end;
      CHECK(inc_vma_limit(p, 0, 1) == -1);
      CHECK(inc_vma_limit(p, 0, PG) == -1);
      CHECK(v0->sbrk == before_sbrk && v0->vm_end == before_end);
      CHECK(map_calls == 0);
   }
   (void)v1;
}

static void t4_errors(void)
{
   struct pcb_t *p = mk_proc();
   struct vm_area_struct *v = mk_vma(p->mm, 0, 0, 0);
   printf("T4 error paths\n");

   map_calls = 0; map_fail = 1;                        /* no frames left */
   CHECK(inc_vma_limit(p, 0, 100) == -1);
   CHECK(v->sbrk == 0 && v->vm_end == 0);              /* unchanged */
   map_fail = 0;

   CHECK(inc_vma_limit(p, 0, 0) == 0);                 /* nothing to do */
   CHECK(v->sbrk == 0 && v->vm_end == 0);
   CHECK(inc_vma_limit(p, 7, 100) == -1);              /* bad vmaid */
   CHECK(inc_vma_limit(NULL, 0, 100) == -1);
   CHECK(inc_vma_limit(p, 0, (addr_t)-1) == -1);       /* overflow */
   CHECK(inc_vma_limit(p, 0, (addr_t)1 << 60) == -1);  /* beyond address space */
   CHECK(v->sbrk == 0 && v->vm_end == 0);
}

static void t5_node_swap(void)
{
   struct pcb_t *p = mk_proc();
   struct vm_area_struct *v = mk_vma(p->mm, 0, 0, 0);
   struct vm_rg_struct *r;
   struct memphy_struct ram, swp;
   printf("T5 get_vm_area_node_at_brk / __mm_swap_page\n");

   v->sbrk = 300;
   r = get_vm_area_node_at_brk(p, 0, PG);
   CHECK(r != NULL && r->rg_start == 300 && r->rg_end == 300 + PG);
   free(r);
   CHECK(get_vm_area_node_at_brk(p, 4, PG) == NULL);
   CHECK(get_vm_area_node_at_brk(p, 0, 0) == NULL);
   CHECK(get_vm_area_node_at_brk(NULL, 0, PG) == NULL);

   CHECK(__mm_swap_page(p, 1, 2) == -1);               /* krnl has no mram yet */
   p->krnl->mram = &ram;
   p->krnl->active_mswp = &swp;
   swap_calls = 0;
   CHECK(__mm_swap_page(p, 11, 22) == 0);
   CHECK(swap_calls == 1 && s_mpsrc == &ram && s_mpdst == &swp &&
         s_src == 11 && s_dst == 22);
   CHECK(__mm_swap_page(NULL, 1, 2) == -1);
}

static void t6_inc_mm(void)
{
   struct pcb_t *p = mk_proc();
   struct vm_area_struct *pv = mk_vma(p->mm, 0, 0, 0);
   struct mm_struct *km = calloc(1, sizeof(*km));          /* "kernel" mm */
   struct vm_area_struct *kv = mk_vma(km, 0, 0, 0);
   printf("T6 inc_vma_limit_mm (process vs kernel mm)\n");
   p->krnl->mm = km;

   map_calls = 0;
   CHECK(inc_vma_limit_mm(p, km, 0, 100) == 0);        /* grows km, not p->mm */
   CHECK(kv->sbrk == 100 && kv->vm_end == PG && map_calls == 1 && mapped_mm == km);
   CHECK(pv->sbrk == 0 && pv->vm_end == 0);

   CHECK(inc_vma_limit_mm(p, p->mm, 0, 50) == 0);      /* same as wrapper */
   CHECK(pv->sbrk == 50 && pv->vm_end == PG && mapped_mm == p->mm);

   /* overlap is checked against the mm that is being grown */
   mk_vma(km, 1, 2 * PG, 3 * PG);
   CHECK(inc_vma_limit_mm(p, km, 0, PG) == 0);         /* [0,2PG) touches */
   CHECK(kv->vm_end == 2 * PG);
   map_calls = 0;
   CHECK(inc_vma_limit_mm(p, km, 0, PG) == -1);        /* would enter area 1 */
   CHECK(map_calls == 0 && kv->vm_end == 2 * PG);

   CHECK(inc_vma_limit_mm(p, NULL, 0, 10) == -1);
   CHECK(inc_vma_limit_mm(NULL, km, 0, 10) == -1);
   CHECK(inc_vma_limit_mm(p, km, 9, 10) == -1);        /* vmaid not in km */

   p->mm = NULL;                                       /* wrapper, no mm */
   CHECK(inc_vma_limit(p, 0, 10) == -1);
   CHECK(validate_overlap_vm_area(p, 0, 0, PG) == -1);
}

int main(void)
{
   t1_get_vma();
   t2_overlap();
   t3_inc();
   t4_errors();
   t5_node_swap();
   t6_inc_mm();
   printf("\n%d checks, %d failed -> %s\n", checks, failures,
          failures ? "FAIL" : "PASS");
   return failures ? 1 : 0;
}
