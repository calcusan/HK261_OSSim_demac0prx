/*
 * tests/m5/test_dma_os.c - M5 integration harness (owner: M5)
 *
 * Exercises the DMA engine exactly as ./os will use it, but without the
 * scheduler/paging of M1-M4:
 *   - RAM is a real struct memphy_struct built by init_memphy() (M2)
 *   - PCBs share one struct krnl_t whose mram is that RAM (like os.c)
 *   - the co-processor thread runs dma_engine_run() (like os.c should)
 *   - several "CPU" threads submit DMA with PHYSICAL addresses and keep
 *     working while the transfers run, then wait and verify the bytes
 *     through MEMPHY_read.
 * Build/run: tests/m5/run_m5_tests.sh
 */

#include "common.h"
#include "mm.h"
#include "dma.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define RAM_SIZE   (1024 * 1024)
#define NCPU       4
#define PER_CPU    3
#define XFER_LEN   1500          /* not a multiple of 4 on purpose */

static struct memphy_struct mram;
static struct krnl_t krnl;
static int g_fail = 0;

static void check(int ok, const char *name)
{
    printf("  [%s] %s\n", ok ? "PASS" : "FAIL", name);
    if (!ok) g_fail++;
}

static uint8_t rd(uint64_t a)
{
    BYTE b = 0;
    MEMPHY_read(&mram, (addr_t)a, &b);
    return (uint8_t)b;
}

static void wr(uint64_t a, uint8_t v)
{
    MEMPHY_write(&mram, (addr_t)a, (BYTE)v);
}

static void *engine(void *arg)
{
    (void)arg;
    dma_engine_run();
    return NULL;
}

struct cpu_arg { int id; struct pcb_t pcb; int ok; unsigned long work; };

/* One simulated CPU: its process owns a 64 KiB physical window */
static void *cpu(void *p)
{
    struct cpu_arg *a = (struct cpu_arg *)p;
    uint64_t base = 0x20000 + (uint64_t)a->id * 0x10000;
    int tickets[PER_CPU];

    for (int k = 0; k < PER_CPU; k++) {
        uint64_t src = base + (uint64_t)k * 0x2000;
        uint64_t dst = src + 0x1000;
        for (int i = 0; i < XFER_LEN; i++)
            wr(src + i, (uint8_t)(a->id * 31 + k * 7 + i));
        for (int i = 0; i < XFER_LEN + 8; i++)
            wr(dst + i, 0xEE);                      /* guard pattern */
        tickets[k] = dma_submit(&a->pcb, src, dst, XFER_LEN);
        printf("\tCPU %d: pid %u submitted DMA ticket %d, continues running\n",
               a->id, a->pcb.pid, tickets[k]);
    }

    while (dma_pending_pid(a->pcb.pid) > 0)
        a->work++;                                   /* other instructions */

    a->ok = (dma_wait_pid(a->pcb.pid) == DMA_OK);
    for (int k = 0; k < PER_CPU && a->ok; k++) {
        uint64_t src = base + (uint64_t)k * 0x2000, dst = src + 0x1000;
        if (tickets[k] < 0) a->ok = 0;
        for (int i = 0; i < XFER_LEN && a->ok; i++)
            if (rd(dst + i) != rd(src + i)) a->ok = 0;
        for (int i = XFER_LEN; i < XFER_LEN + 8 && a->ok; i++)
            if (rd(dst + i) != 0xEE) a->ok = 0;      /* no tail overwrite */
    }
    return NULL;
}

int main(void)
{
    init_memphy(&mram, RAM_SIZE, 1);
    krnl.mram = &mram;

    printf("H1 request submitted BEFORE the co-processor thread exists\n");
    struct pcb_t early;
    memset(&early, 0, sizeof(early));
    early.pid = 99;
    early.krnl = &krnl;
    for (int i = 0; i < 64; i++) wr(0x1000 + i, (uint8_t)(0xA0 + i));
    int t_early = dma_submit(&early, 0x1000, 0x2000, 64);

    pthread_t eng;
    pthread_create(&eng, NULL, engine, NULL);   /* os.c starts it after the CPUs */

    int ok = dma_wait(t_early) == DMA_OK;
    for (int i = 0; i < 64; i++) if (rd(0x2000 + i) != (uint8_t)(0xA0 + i)) ok = 0;
    check(ok, "queued request served once the engine starts");

    printf("\nH2 %d CPU threads x %d transfers of %d bytes on OS RAM\n", NCPU, PER_CPU, XFER_LEN);
    pthread_t th[NCPU];
    struct cpu_arg args[NCPU];
    for (int c = 0; c < NCPU; c++) {
        memset(&args[c], 0, sizeof(args[c]));
        args[c].id = c;
        args[c].pcb.pid = (uint32_t)(c + 1);
        args[c].pcb.krnl = &krnl;
        pthread_create(&th[c], NULL, cpu, &args[c]);
    }
    for (int c = 0; c < NCPU; c++) pthread_join(th[c], NULL);
    for (int c = 0; c < NCPU; c++) {
        char name[96];
        snprintf(name, sizeof(name), "CPU %d: data correct, no tail overwrite, worked %lu iterations meanwhile",
                 c, args[c].work);
        check(args[c].ok, name);
    }

    printf("\nH3 limits of the OS RAM (%d bytes)\n", RAM_SIZE);
    check(dma_submit(&early, RAM_SIZE - 4, 0x0, 8) == DMA_ERR_RANGE, "source past end of RAM -> DMA_ERR_RANGE");
    check(dma_submit(&early, 0x0, RAM_SIZE, 1) == DMA_ERR_RANGE, "destination at RAM size -> DMA_ERR_RANGE");
    struct pcb_t nomem;
    memset(&nomem, 0, sizeof(nomem));
    check(dma_submit(&nomem, 0x0, 0x100, 4) == DMA_ERR_ARG, "process without krnl->mram -> DMA_ERR_ARG");

    printf("\nH4 dma_wait_range: the CPU waits only for bytes a transfer still owns\n");
    for (int i = 0; i < 65536; i++) wr(0x80000 + i, (uint8_t)(i * 13 + 7));
    int tk = dma_submit(&early, 0x80000, 0x90000, 65536);
    check(tk >= 0 && dma_wait_range(&mram, 0x70000, 64, 1) == DMA_OK,
          "write to an unrelated range returns at once");
    check(dma_wait_range(&mram, 0x80000, 16, 0) == DMA_OK,
          "read of the source range is allowed during the copy");
    check(dma_wait_range(&mram, 0x9FFF0, 16, 0) == DMA_OK && dma_poll(tk) == DMA_ST_DONE,
          "read of the destination returns only after the copy is done");
    ok = 1;
    for (int i = 0; i < 65536; i++) if (rd(0x90000 + i) != (uint8_t)(i * 13 + 7)) ok = 0;
    check(ok, "destination holds the copied bytes");
    int tk2 = dma_submit(&early, 0x80000, 0xA0000, 65536);
    check(tk2 >= 0 && dma_wait_range(&mram, 0x80010, 1, 1) == DMA_OK && dma_poll(tk2) == DMA_ST_DONE,
          "write to the source returns only after the copy is done");
    check(dma_wait(tk) == DMA_OK && dma_wait(tk2) == DMA_OK, "both tickets finished OK");

    dma_engine_stop();
    pthread_join(eng, NULL);

    printf("\nHARNESS: %s (%d failure(s))\n", g_fail ? "FAIL" : "PASS", g_fail);
    return g_fail ? 1 : 0;
}
