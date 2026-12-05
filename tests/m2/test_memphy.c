/*
 * M2 standalone tests for src/mm-memphy.c  (no MMU / page table needed)
 *
 * Build & run from the repository root:
 *   gcc -std=gnu11 -Wall -Iinclude -pthread tests/m2/test_memphy.c \
 *       src/mm-memphy.c -o /tmp/test_memphy && /tmp/test_memphy
 */
#include "mm.h"
#include "mm64.h"
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef MM64
#define PGSZ PAGING64_PAGESZ
#else
#define PGSZ PAGING_PAGESZ
#endif

static int failures = 0;
static int checks = 0;

#define CHECK(cond)                                                       \
   do {                                                                   \
      checks++;                                                           \
      if (!(cond)) {                                                      \
         failures++;                                                      \
         printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);         \
      }                                                                   \
   } while (0)

static int list_len(struct framephy_struct *l)
{
   int n = 0;
   while (l) { n++; l = l->fp_next; }
   return n;
}

/* T1: frame allocator */
static void t1_frames(void)
{
   struct memphy_struct m;
   addr_t f[4];
   int i, j;

   printf("T1 frame allocator\n");
   CHECK(init_memphy(&m, 3 * PGSZ, 1) == 0);
   CHECK(list_len(m.free_fp_list) == 3);

   for (i = 0; i < 3; i++)
      CHECK(MEMPHY_get_freefp(&m, &f[i]) == 0);
   for (i = 0; i < 3; i++) {
      CHECK(f[i] < 3);
      for (j = i + 1; j < 3; j++)
         CHECK(f[i] != f[j]);
   }
   CHECK(MEMPHY_get_freefp(&m, &f[3]) == -1);     /* 4th must fail */
   CHECK(list_len(m.free_fp_list) == 0);
   CHECK(list_len(m.used_fp_list) == 3);

   CHECK(MEMPHY_put_freefp(&m, f[1]) == 0);       /* give one back */
   CHECK(MEMPHY_put_freefp(&m, f[1]) == -1);      /* double free   */
   CHECK(MEMPHY_put_freefp(&m, 99) == -1);        /* out of range  */
   CHECK(MEMPHY_get_freefp(&m, &f[3]) == 0);
   CHECK(f[3] == f[1]);                           /* got it again  */
   CHECK(list_len(m.free_fp_list) + list_len(m.used_fp_list) == 3);

   CHECK(MEMPHY_get_freefp(NULL, &f[0]) == -1);
   CHECK(MEMPHY_get_freefp(&m, NULL) == -1);
   CHECK(MEMPHY_put_freefp(NULL, 0) == -1);
}

/* T2: byte memory + bounds */
static void t2_bytes(void)
{
   struct memphy_struct m;
   BYTE v = 0;
   addr_t last = 2 * PGSZ - 1;

   printf("T2 byte memory\n");
   CHECK(init_memphy(&m, 2 * PGSZ, 1) == 0);

   CHECK(MEMPHY_write(&m, 0, 11) == 0);
   CHECK(MEMPHY_write(&m, PGSZ, 22) == 0);
   CHECK(MEMPHY_write(&m, last, 33) == 0);
   CHECK(MEMPHY_read(&m, 0, &v) == 0 && v == 11);
   CHECK(MEMPHY_read(&m, PGSZ, &v) == 0 && v == 22);
   CHECK(MEMPHY_read(&m, last, &v) == 0 && v == 33);

   CHECK(MEMPHY_read(&m, 2 * PGSZ, &v) == -1);        /* maxsz   */
   CHECK(MEMPHY_read(&m, 2 * PGSZ + 1, &v) == -1);    /* maxsz+1 */
   CHECK(MEMPHY_write(&m, 2 * PGSZ, 1) == -1);
   CHECK(MEMPHY_write(&m, 2 * PGSZ + 1, 1) == -1);
   CHECK(MEMPHY_read(NULL, 0, &v) == -1);
   CHECK(MEMPHY_write(NULL, 0, 1) == -1);
   CHECK(MEMPHY_read(&m, 0, NULL) == -1);
}

/* T3: edge configurations must never crash */
static void t3_config(void)
{
   struct memphy_struct m;
   addr_t fpn;
   BYTE v;

   printf("T3 configurations\n");

   /* garbage in the struct, like the uninitialized mswp[] array in os.c */
   memset(&m, 0xAB, sizeof(m));
   CHECK(init_memphy(&m, 0, 1) == 0);                 /* deactivated swap */
   CHECK(MEMPHY_get_freefp(&m, &fpn) == -1);
   CHECK(MEMPHY_read(&m, 0, &v) == -1);
   CHECK(MEMPHY_write(&m, 0, 1) == -1);
   CHECK(MEMPHY_put_freefp(&m, 0) == -1);

   memset(&m, 0xAB, sizeof(m));
   CHECK(init_memphy(&m, 2048, 1) == -1);             /* < 1 page (1K cfg) */
   CHECK(MEMPHY_get_freefp(&m, &fpn) == -1);
   CHECK(MEMPHY_read(&m, 0, &v) == -1);

   memset(&m, 0xAB, sizeof(m));
   CHECK(init_memphy(&m, PGSZ, 1) == 0);              /* exactly 1 frame  */
   CHECK(MEMPHY_get_freefp(&m, &fpn) == 0 && fpn == 0);
   CHECK(MEMPHY_get_freefp(&m, &fpn) == -1);          /* exhausted        */

#ifdef MM64
   memset(&m, 0xAB, sizeof(m));
   CHECK(init_memphy(&m, (addr_t)INT_MAX + 1ULL, 1) == -1);
   CHECK(MEMPHY_get_freefp(&m, &fpn) == -1);
#endif

   /* sequential device (rdmflg == 0) must work after the flag fix */
   CHECK(init_memphy(&m, PGSZ, 0) == 0);
   CHECK(MEMPHY_write(&m, 5, 77) == 0);
   v = 0;
   CHECK(MEMPHY_read(&m, 5, &v) == 0 && v == 77);
   CHECK(MEMPHY_read(&m, PGSZ, &v) == -1);

   /* dump must not crash, and must stay short */
   CHECK(MEMPHY_dump(&m) == 0);
}

/* T4: concurrent get/put keeps the lists consistent */
#define NTHR 4
#define LOOPS 20000
static struct memphy_struct shared;

static void *worker(void *arg)
{
   int i;
   addr_t fpn;
   (void)arg;
   for (i = 0; i < LOOPS; i++) {
      if (MEMPHY_get_freefp(&shared, &fpn) == 0)
         MEMPHY_put_freefp(&shared, fpn);
   }
   return NULL;
}

static void t4_threads(void)
{
   pthread_t t[NTHR];
   int i;

   printf("T4 concurrency\n");
   CHECK(init_memphy(&shared, 16 * PGSZ, 1) == 0);
   for (i = 0; i < NTHR; i++)
      pthread_create(&t[i], NULL, worker, NULL);
   for (i = 0; i < NTHR; i++)
      pthread_join(t[i], NULL);
   CHECK(list_len(shared.free_fp_list) == 16);
   CHECK(list_len(shared.used_fp_list) == 0);
}

/* T5: big device (16 MB) initialises quickly and fully */
static void t5_big(void)
{
   struct memphy_struct m;
   printf("T5 16MB device\n");
   CHECK(init_memphy(&m, 16u * 1024 * 1024, 1) == 0);
   CHECK(list_len(m.free_fp_list) == 16 * 1024 * 1024 / PGSZ);
}

int main(void)
{
   t1_frames();
   t2_bytes();
   t3_config();
   t4_threads();
   t5_big();
   printf("\n%d checks, %d failed -> %s\n", checks, failures,
          failures ? "FAIL" : "PASS");
   return failures ? 1 : 0;
}
