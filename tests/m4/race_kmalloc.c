/* Race demo: NCPU threads call libkmem_malloc() on the shared kernel mm
 * at the same moment. Built twice: with libmem.c as is, and with its
 * mutexes compiled out (see run_race_demo.sh). Reports kernel regions that
 * overlap and a kernel sbrk that lost an update. */
#include "common.h"
#include "os-mm.h"
#include "mm.h"
#include "libmem.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>

/* The demo never uses DMA: stub the M5 entry points libmem.c links against */
int do_dma(struct pcb_t *c, uint64_t s, uint64_t d, uint64_t l) { (void)c; (void)s; (void)d; (void)l; return -1; }
int dma_wait_pid(uint32_t pid) { (void)pid; return 0; }
int dma_wait_range(struct memphy_struct *r, uint64_t a, uint64_t l, int w) { (void)r; (void)a; (void)l; (void)w; return 0; }

#define NCPU 4
#define ROUNDS 2000
#define KSZ 64

static struct krnl_t os;
static struct memphy_struct ram, swp;
static struct memphy_struct *swps[1] = { &swp };
static struct pcb_t procs[NCPU];
static pthread_barrier_t bar;
static int rgid_base;

static void *cpu(void *arg)
{
   struct pcb_t *p = arg;
   pthread_barrier_wait(&bar);
   libkmem_malloc(p, KSZ, rgid_base + (p->pid - 1));
   return NULL;
}

int main(void)
{
   int overl = 0, rounds = 0, badsbrk = 0, r, i, j;
   int saved = dup(1);
   int devnull = open("/dev/null", O_WRONLY);

   init_memphy(&ram, 64 * 1024 * 1024, 0);
   init_memphy(&swp, 1024 * 1024, 0);
   os.mram = &ram; os.mswp = swps; os.active_mswp = &swp;
   for (i = 0; i < NCPU; i++) {
      procs[i].pid = i + 1;
      procs[i].krnl = &os;
      procs[i].mm = malloc(sizeof(struct mm_struct));
      init_mm(procs[i].mm, &procs[i]);
   }

   for (r = 0; r < ROUNDS; r++) {
      pthread_t t[NCPU];
      os.mm = malloc(sizeof(struct mm_struct));   /* fresh kernel mm per round */
      init_mm(os.mm, NULL);
      rgid_base = 0;
      pthread_barrier_init(&bar, NULL, NCPU);
      dup2(devnull, 1);                           /* hide IODUMP output */
      for (i = 0; i < NCPU; i++) pthread_create(&t[i], NULL, cpu, &procs[i]);
      for (i = 0; i < NCPU; i++) pthread_join(t[i], NULL);
      fflush(stdout); dup2(saved, 1);
      pthread_barrier_destroy(&bar);

      int bad = 0;
      for (i = 0; i < NCPU; i++)
         for (j = i + 1; j < NCPU; j++) {
            struct vm_rg_struct *a = &os.mm->symrgtbl[i], *b = &os.mm->symrgtbl[j];
            if (a->rg_start < b->rg_end && b->rg_start < a->rg_end) {
               if (overl < 3)
                  printf("round %d: pid %d kernel region [%lu,%lu) overlaps pid %d [%lu,%lu)\n",
                         r, i + 1, (unsigned long)a->rg_start, (unsigned long)a->rg_end,
                         j + 1, (unsigned long)b->rg_start, (unsigned long)b->rg_end);
               bad = 1;
            }
         }
      fflush(stdout);
      overl += bad;
      if (os.mm->mmap->sbrk != os.mm->mmap->vm_start + NCPU * KSZ) badsbrk++;
      rounds++;
   }
   printf("%d rounds x %d CPUs x kmalloc(%d): %d rounds with overlapping kernel regions, %d rounds with wrong kernel sbrk (expected vm_start + %d)\n",
          rounds, NCPU, KSZ, overl, badsbrk, NCPU * KSZ);
   return 0;
}
