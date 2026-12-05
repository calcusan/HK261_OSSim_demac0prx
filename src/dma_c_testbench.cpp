/*
 * Copyright (C) 2026 pdnguyen of HCMC University of Technology VNU-HCM
 *
 * demacOprx release
 * Source Code License Grant: The authors hereby grant to Licensee
 * personal permission to use and modify the Licensed Source Code
 * for the sole purpose of studying while attending the course CO2018.
 *
 * DMA C Testbench + DMA engine (co-processor service)
 *
 * Owner: M5.
 *
 * Build modes:
 *   DMA_MAIN=1 - ./dma_testbench : standalone, memory bank of 1 MiB
 *                  ./dma_testbench [src dst len]   one transfer + verify
 *                  ./dma_testbench --selftest      full self test
 *   DMA_MAIN=0 - linked into ./os : the bus is attached to the OS RAM
 *                (caller->krnl->mram) through MEMPHY_read/MEMPHY_write
 *
 * Asynchronous design
 *   CPU thread                         co-processor thread (os.c)
 *   ----------                         --------------------------
 *   libmem_dma_memcpy (M4)             dma_engine_run()
 *     do_dma() -> 0 / dma_submit()   ->    wait for a request (cond var)
 *     -> ticket, process continues       attach bus, set window
 *   ...                                  dpi_rtl_dma_copy() clocks RTL
 *   dma_wait / dma_wait_pid  <-------    dma_done_callback() = "IRQ"
 *                                        mark DONE, wake waiters, hook
 */

#ifndef DMA_MAIN
#define DMA_MAIN 0
#endif

#include "sysbus.h"
#include "dpi_rtl.h"
#include "dma.h"
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <cerrno>
#include <ctime>
#include <pthread.h>
#include <unistd.h>

extern "C" {
#include "common.h"
#include "os-mm.h"
#if DMA_MAIN == 0
#include "mm.h"           /* MEMPHY_read / MEMPHY_write (M2) */
#endif
}

/* ================================================================== */
/*  Request table                                                      */
/* ================================================================== */

struct dma_req {
    int state;                 /* enum dma_state */
    int gen;                   /* generation, part of the ticket */
    uint32_t pid;
    uint64_t src, dst, len;
    int result;
    bool collect_by_pid;
    unsigned long seq;         /* FIFO order */
    void *mram;                /* struct memphy_struct* or NULL = bank */
    uint64_t mem_size;
};

static struct dma_req g_req[DMA_MAX_REQUESTS];
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_work_cv = PTHREAD_COND_INITIALIZER;
static pthread_cond_t g_done_cv = PTHREAD_COND_INITIALIZER;
static int g_engine_running = 0;
static int g_stop = 0;
static unsigned long g_seq = 0;
static dma_done_handler_t g_handler = NULL;
static unsigned long g_cycle_delay_us = 0;   /* optional demo slowdown */

/* Statistics for the report */
static unsigned long g_stat_requests = 0;
static unsigned long g_stat_errors = 0;
static uint64_t g_stat_bytes = 0;
static uint64_t g_stat_cycles = 0;

static int make_ticket(int slot)
{
    return g_req[slot].gen * DMA_MAX_REQUESTS + slot;
}

/* Find the slot of a live ticket, or -1. Caller holds g_lock. */
static int ticket_slot(int ticket)
{
    if (ticket < 0)
        return -1;
    int slot = ticket % DMA_MAX_REQUESTS;
    int gen = ticket / DMA_MAX_REQUESTS;
    if (g_req[slot].state == DMA_ST_FREE || g_req[slot].gen != gen)
        return -1;
    return slot;
}

static void release_slot(int slot)
{
    g_req[slot].state = DMA_ST_FREE;
    g_req[slot].gen = (g_req[slot].gen % 1000000) + 1;
}

/* Successful fire-and-forget requests may be collected by PID or reused.
 * Explicit tickets and failure results remain available to their waiters. */
static int alloc_slot(void)
{
    int victim = -1;
    for (int i = 0; i < DMA_MAX_REQUESTS; i++) {
        if (g_req[i].state == DMA_ST_FREE)
            return i;
        if (g_req[i].state == DMA_ST_DONE && g_req[i].collect_by_pid &&
            (victim < 0 || g_req[i].seq < g_req[victim].seq))
            victim = i;
    }
    if (victim >= 0)
        release_slot(victim);
    return victim;
}

/* Oldest pending request, or -1. Caller holds g_lock. */
static int next_pending(void)
{
    int best = -1;
    for (int i = 0; i < DMA_MAX_REQUESTS; i++) {
        if (g_req[i].state == DMA_ST_PENDING &&
            (best < 0 || g_req[i].seq < g_req[best].seq))
            best = i;
    }
    return best;
}

/* ================================================================== */
/*  Bus back-end for the OS RAM (only in ./os)                         */
/* ================================================================== */

#if DMA_MAIN == 0
static int memphy_rd(void *ctx, uint64_t addr, uint8_t *val)
{
    BYTE b = 0;
    if (MEMPHY_read((struct memphy_struct *)ctx, (addr_t)addr, &b) != 0)
        return -1;
    *val = (uint8_t)b;
    return 0;
}

static int memphy_wr(void *ctx, uint64_t addr, uint8_t val)
{
    if (MEMPHY_write((struct memphy_struct *)ctx, (addr_t)addr, (BYTE)val) != 0)
        return -1;
    return 0;
}
#endif

/* Select the memory a request will use: OS RAM of the caller, or the
 * standalone memory bank. */
static int select_memory(struct pcb_t *caller, void **mram, uint64_t *size)
{
    *mram = NULL;
    *size = 0;
#if DMA_MAIN == 0
    if (caller != NULL && caller->krnl != NULL && caller->krnl->mram != NULL &&
        caller->krnl->mram->storage != NULL && caller->krnl->mram->maxsz > 0) {
        *mram = caller->krnl->mram;
        *size = (uint64_t)caller->krnl->mram->maxsz;
        return 0;
    }
#else
    (void)caller;
#endif
    if (memory_bank_is_available()) {
        *size = (uint64_t)memory_bank_get_size();
        return 0;
    }
    return -1;
}

/* Check a request before it is queued */
static int validate(uint64_t src, uint64_t dst, uint64_t len, uint64_t size)
{
    if (len == 0)
        return DMA_ERR_ARG;
    if (src > size || len > size - src)       /* src + len <= size, no overflow */
        return DMA_ERR_RANGE;
    if (dst > size || len > size - dst)
        return DMA_ERR_RANGE;
    if (src < dst + len && dst < src + len)    /* [src,src+len) meets [dst,dst+len) */
        return DMA_ERR_OVERLAP;
    return DMA_OK;
}

/* ================================================================== */
/*  One transfer on the RTL (runs on the thread that owns the RTL)     */
/* ================================================================== */

static int run_transfer(void *mram, uint64_t mem_size,
                        uint64_t src, uint64_t dst, uint64_t len,
                        uint64_t *chunks_out, uint64_t *cycles_out)
{
    uint64_t chunks = 0, cycles = 0;
    int rc = DMA_OK;

#if DMA_MAIN == 0
    if (mram != NULL)
        sysbus_attach(mram, mem_size, memphy_rd, memphy_wr);
    else
        sysbus_detach();
#else
    (void)mram;
    (void)mem_size;
    sysbus_detach();
#endif

    for (uint64_t off = 0; off < len; off += DMA_CHUNK_BYTES) {
        uint64_t n = len - off < DMA_CHUNK_BYTES ? len - off : DMA_CHUNK_BYTES;
        unsigned long irq_before = sysbus_done_count();

        sysbus_set_window(src + off, dst + off, n);
        int hw = dpi_rtl_dma_copy(src + off, dst + off, n);
        int irq = sysbus_done_count() > irq_before;
        int fault = sysbus_fault();
        uint64_t reached = sysbus_bytes_written();
        sysbus_clear_window();

        chunks++;
        cycles += dpi_rtl_last_cycles();

        if (hw != 0 || !irq || fault || reached != n) {
            printf("[DMA] chunk error at +%llu: hw=%d irq=%d fault=%d written=%llu/%llu\n",
                   (unsigned long long)off, hw, irq, fault,
                   (unsigned long long)reached, (unsigned long long)n);
            rc = DMA_ERR_HW;
            break;
        }

        if (g_cycle_delay_us > 0)
            usleep((useconds_t)(dpi_rtl_last_cycles() * g_cycle_delay_us));
    }

#if DMA_MAIN == 0
    sysbus_detach();
#endif
    if (chunks_out) *chunks_out = chunks;
    if (cycles_out) *cycles_out = cycles;
    return rc;
}

/* ================================================================== */
/*  Engine (co-processor thread)                                       */
/* ================================================================== */

extern "C" int dma_engine_init(void)
{
    const char *d = getenv("DMA_CYCLE_DELAY_US");
    if (d != NULL)
        g_cycle_delay_us = strtoul(d, NULL, 0);
    return rtl_dma_init_simulation();
}

extern "C" void dma_set_done_handler(dma_done_handler_t h)
{
    pthread_mutex_lock(&g_lock);
    g_handler = h;
    pthread_mutex_unlock(&g_lock);
}

extern "C" void dma_engine_stop(void)
{
    pthread_mutex_lock(&g_lock);
    g_stop = 1;
    pthread_cond_broadcast(&g_work_cv);
    pthread_mutex_unlock(&g_lock);
}

extern "C" void dma_engine_run(void)
{
    if (dma_engine_init() != 0) {
        printf("Cannot initialize RTL simulation\n");
        return;
    }
    sysbus_set_verbose(0);   /* the engine prints its own IRQ line */

    pthread_mutex_lock(&g_lock);
    g_engine_running = 1;
    pthread_cond_broadcast(&g_done_cv);
    printf("[DMA] co-processor engine started\n");
    fflush(stdout);

    for (;;) {
        int slot;
        while ((slot = next_pending()) < 0 && !g_stop)
            pthread_cond_wait(&g_work_cv, &g_lock);
        if (slot < 0)
            break;                       /* stop requested and queue empty */

        struct dma_req *r = &g_req[slot];
        r->state = DMA_ST_RUNNING;
        int ticket = make_ticket(slot);
        uint32_t pid = r->pid;
        void *mram = r->mram;
        uint64_t size = r->mem_size, src = r->src, dst = r->dst, len = r->len;
        pthread_mutex_unlock(&g_lock);

        printf("[DMA] ticket %d pid %u: start src=0x%llx dst=0x%llx len=%llu\n",
               ticket, pid, (unsigned long long)src, (unsigned long long)dst,
               (unsigned long long)len);
        fflush(stdout);

        uint64_t chunks = 0, cycles = 0;
        int rc = run_transfer(mram, size, src, dst, len, &chunks, &cycles);

        printf("[DMA] IRQ ticket %d pid %u: %s (%llu bytes, %llu chunk(s), %llu cycles)\n",
               ticket, pid, dma_strerror(rc), (unsigned long long)len,
               (unsigned long long)chunks, (unsigned long long)cycles);
        fflush(stdout);

        pthread_mutex_lock(&g_lock);
        r->state = (rc == DMA_OK) ? DMA_ST_DONE : DMA_ST_ERROR;
        r->result = rc;
        g_stat_requests++;
        if (rc != DMA_OK) g_stat_errors++;
        else g_stat_bytes += len;
        g_stat_cycles += cycles;
        dma_done_handler_t h = g_handler;
        pthread_cond_broadcast(&g_done_cv);
        pthread_mutex_unlock(&g_lock);

        if (h != NULL)
            h(ticket, pid, rc);          /* "interrupt handler" */

        pthread_mutex_lock(&g_lock);
    }

    g_engine_running = 0;
    pthread_cond_broadcast(&g_done_cv);
    printf("[DMA] co-processor engine stopped: %lu request(s), %lu error(s), %llu bytes, %llu cycles\n",
           g_stat_requests, g_stat_errors, (unsigned long long)g_stat_bytes,
           (unsigned long long)g_stat_cycles);
    fflush(stdout);
    pthread_mutex_unlock(&g_lock);

    rtl_dma_cleanup_simulation();
}

/* ================================================================== */
/*  Request API                                                        */
/* ================================================================== */

static int submit_request(struct pcb_t *caller, uint64_t source, uint64_t destination,
                          uint64_t length, bool collect_by_pid)
{
    void *mram;
    uint64_t size;

    if (caller == NULL || select_memory(caller, &mram, &size) != 0)
        return DMA_ERR_ARG;

    int v = validate(source, destination, length, size);
    if (v != DMA_OK)
        return v;

    pthread_mutex_lock(&g_lock);
    if (g_stop) {
        pthread_mutex_unlock(&g_lock);
        return DMA_ERR_NOENGINE;
    }
    int slot = alloc_slot();
    if (slot < 0) {
        pthread_mutex_unlock(&g_lock);
        return DMA_ERR_BUSY;
    }
    struct dma_req *r = &g_req[slot];
    if (r->gen == 0)
        r->gen = 1;
    r->state = DMA_ST_PENDING;
    r->pid = caller->pid;
    r->src = source;
    r->dst = destination;
    r->len = length;
    r->result = DMA_OK;
    r->collect_by_pid = collect_by_pid;
    r->seq = ++g_seq;
    r->mram = mram;
    r->mem_size = size;
    int ticket = make_ticket(slot);
    pthread_cond_signal(&g_work_cv);
    pthread_mutex_unlock(&g_lock);

    return ticket;
}

extern "C" int dma_submit(struct pcb_t *caller, uint64_t source, uint64_t destination, uint64_t length)
{
    return submit_request(caller, source, destination, length, false);
}

extern "C" int do_dma(struct pcb_t *caller, uint64_t source, uint64_t destination, uint64_t length)
{
    int t = submit_request(caller, source, destination, length, true);
    if (t < 0)
        return t;
    printf("[DMA] pid %u: request accepted as ticket %d (src=0x%llx dst=0x%llx len=%llu), CPU continues\n",
           caller->pid, t, (unsigned long long)source, (unsigned long long)destination,
           (unsigned long long)length);
    fflush(stdout);
    return 0;
}

extern "C" int dma_poll(int ticket)
{
    pthread_mutex_lock(&g_lock);
    int slot = ticket_slot(ticket);
    int st = slot < 0 ? DMA_ERR_TICKET : g_req[slot].state;
    pthread_mutex_unlock(&g_lock);
    return st;
}

static int unfinished(int slot)
{
    return g_req[slot].state == DMA_ST_PENDING || g_req[slot].state == DMA_ST_RUNNING;
}

static bool regions_overlap(uint64_t first, uint64_t first_len,
                            uint64_t second, uint64_t second_len)
{
    if (first <= second)
        return second - first < first_len;
    return first - second < second_len;
}

extern "C" int dma_frame_busy(struct memphy_struct *ram, uint64_t address, uint64_t length)
{
    if (ram == NULL || length == 0)
        return 0;

    int busy = 0;
    pthread_mutex_lock(&g_lock);
    for (int i = 0; i < DMA_MAX_REQUESTS; i++) {
        const struct dma_req &request = g_req[i];
        if (request.mram == ram && unfinished(i) &&
            (regions_overlap(address, length, request.src, request.len) ||
             regions_overlap(address, length, request.dst, request.len))) {
            busy = 1;
            break;
        }
    }
    pthread_mutex_unlock(&g_lock);
    return busy;
}

/* Wait on g_done_cv for up to 100 ms. Returns 1 if the engine looks
 * absent for ~5 s (so callers do not hang forever). Caller holds g_lock. */
static int wait_tick(int *idle_ticks)
{
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_nsec += 100 * 1000 * 1000;
    if (ts.tv_nsec >= 1000000000L) {
        ts.tv_sec += 1;
        ts.tv_nsec -= 1000000000L;
    }
    pthread_cond_timedwait(&g_done_cv, &g_lock, &ts);
    if (g_engine_running)
        *idle_ticks = 0;
    else if (++(*idle_ticks) >= 50)
        return 1;
    return 0;
}

/* A CPU access conflicts with a transfer when it touches the destination,
 * or writes the source. Caller holds g_lock. */
static bool access_conflicts(int i, const void *ram, uint64_t address,
                             uint64_t length, int is_write)
{
    const struct dma_req &r = g_req[i];
    if (r.mram != ram || !unfinished(i))
        return false;
    if (regions_overlap(address, length, r.dst, r.len))
        return true;
    return is_write && regions_overlap(address, length, r.src, r.len);
}

extern "C" int dma_wait_range(struct memphy_struct *ram, uint64_t address,
                              uint64_t length, int is_write)
{
    if (ram == NULL || length == 0)
        return DMA_OK;

    int idle = 0, announced = 0;
    pthread_mutex_lock(&g_lock);
    for (;;) {
        int busy = -1;
        for (int i = 0; i < DMA_MAX_REQUESTS && busy < 0; i++)
            if (access_conflicts(i, ram, address, length, is_write))
                busy = i;
        if (busy < 0)
            break;
        if (!announced) {
            printf("[DMA] CPU %s at 0x%llx waits: ticket %d (pid %u) is still copying there\n",
                   is_write ? "write" : "read", (unsigned long long)address,
                   make_ticket(busy), g_req[busy].pid);
            fflush(stdout);
            announced = 1;
        }
        if (wait_tick(&idle)) {
            pthread_mutex_unlock(&g_lock);
            return DMA_ERR_NOENGINE;
        }
    }
    pthread_mutex_unlock(&g_lock);
    return DMA_OK;
}

extern "C" int dma_wait(int ticket)
{
    int idle = 0;
    pthread_mutex_lock(&g_lock);
    int slot = ticket_slot(ticket);
    if (slot < 0) {
        pthread_mutex_unlock(&g_lock);
        return DMA_ERR_TICKET;
    }
    while (unfinished(slot)) {
        if (wait_tick(&idle)) {
            pthread_mutex_unlock(&g_lock);
            return DMA_ERR_NOENGINE;
        }
        if (ticket_slot(ticket) != slot) {
            pthread_mutex_unlock(&g_lock);
            return DMA_ERR_TICKET;
        }
    }
    int rc = g_req[slot].result;
    release_slot(slot);
    pthread_mutex_unlock(&g_lock);
    return rc;
}

extern "C" int dma_pending_pid(uint32_t pid)
{
    int n = 0;
    pthread_mutex_lock(&g_lock);
    for (int i = 0; i < DMA_MAX_REQUESTS; i++)
        if (g_req[i].pid == pid && unfinished(i))
            n++;
    pthread_mutex_unlock(&g_lock);
    return n;
}

extern "C" int dma_wait_pid(uint32_t pid)
{
    int idle = 0;
    int rc = DMA_OK;
    pthread_mutex_lock(&g_lock);
    for (;;) {
        int busy = 0;
        for (int i = 0; i < DMA_MAX_REQUESTS; i++)
            if (g_req[i].pid == pid && unfinished(i))
                busy = 1;
        if (!busy)
            break;
        if (wait_tick(&idle)) {
            pthread_mutex_unlock(&g_lock);
            return DMA_ERR_NOENGINE;
        }
    }
    for (int i = 0; i < DMA_MAX_REQUESTS; i++) {
        if (g_req[i].pid == pid &&
            (g_req[i].state == DMA_ST_DONE || g_req[i].state == DMA_ST_ERROR)) {
            if (rc == DMA_OK && g_req[i].result != DMA_OK)
                rc = g_req[i].result;
            release_slot(i);
        }
    }
    pthread_mutex_unlock(&g_lock);
    return rc;
}

extern "C" int dma_copy_sync(struct pcb_t *caller, uint64_t source, uint64_t destination, uint64_t length)
{
    int t = dma_submit(caller, source, destination, length);
    if (t < 0)
        return t;
    return dma_wait(t);
}

extern "C" const char *dma_strerror(int code)
{
    switch (code) {
    case DMA_OK:           return "OK";
    case DMA_ERR_ARG:      return "invalid argument";
    case DMA_ERR_RANGE:    return "address out of physical memory";
    case DMA_ERR_OVERLAP:  return "source and destination overlap";
    case DMA_ERR_BUSY:     return "request table full";
    case DMA_ERR_HW:       return "hardware error (no ch_done / bus fault)";
    case DMA_ERR_NOENGINE: return "co-processor engine not running";
    case DMA_ERR_TICKET:   return "unknown ticket";
    default:               return "unknown error";
    }
}

/* ================================================================== */
/*  Standalone ./dma_testbench                                         */
/* ================================================================== */

#if DMA_MAIN == 1

static uint8_t *bank(uint64_t off) { return (uint8_t *)memory_bank_get_ptr(off); }

static void print8(const char *name, uint64_t off)
{
    uint8_t *p = bank(off);
    printf("  %s[0..7] =", name);
    for (int i = 0; i < 8; i++)
        printf(" %02x", p ? p[i] : 0);
    printf("\n");
}

static void fill_pattern(uint64_t off, uint64_t len, uint8_t seed)
{
    uint8_t *p = bank(off);
    uint64_t period = (len <= 255) ? len : 255;
    for (uint64_t i = 0; i < len; i++)
        p[i] = (uint8_t)((i % period) + 1 + seed);
}

/* Index of first mismatch, or -1 */
static long long compare(uint64_t a, uint64_t b, uint64_t len)
{
    uint8_t *pa = bank(a), *pb = bank(b);
    for (uint64_t i = 0; i < len; i++)
        if (pa[i] != pb[i])
            return (long long)i;
    return -1;
}

/*
 * dpi_dma_copy - one synchronous transfer on the memory bank, with the
 * original Before/After printout plus a full-length verification.
 * The test pattern is written into the SOURCE only here (standalone).
 */
int dpi_dma_copy(uint64_t src_offset, uint64_t dst_offset, uint64_t length)
{
    int v = validate(src_offset, dst_offset, length, memory_bank_get_size());
    if (v != DMA_OK) {
        printf("dpi_dma_copy rejected: %s\n", dma_strerror(v));
        return 1;
    }

    printf("dma_testbench mode with dpi_dma_copy from memory bank\n");
    printf("dpi_dma_copy: src=%llu, dst=%llu, len=%llu\n",
           (unsigned long long)src_offset, (unsigned long long)dst_offset,
           (unsigned long long)length);

    fill_pattern(src_offset, length, 0);

    printf("Before copy:\n");
    print8("src", src_offset);
    print8("dst", dst_offset);

    printf("\nCalling RTL DMA...\n");
    uint64_t chunks = 0, cycles = 0;
    int rc = run_transfer(NULL, memory_bank_get_size(), src_offset, dst_offset,
                          length, &chunks, &cycles);

    printf("\nAfter copy:\n");
    print8("src", src_offset);
    print8("dst", dst_offset);

    long long bad = compare(src_offset, dst_offset, length);
    printf("RTL: %llu chunk(s), %llu clock cycles (%.2f cycles/byte)\n",
           (unsigned long long)chunks, (unsigned long long)cycles,
           (double)cycles / (double)length);
    if (rc == DMA_OK && bad < 0) {
        printf("DMA verify: PASS (%llu bytes match)\n", (unsigned long long)length);
        return 0;
    }
    printf("DMA verify: FAIL (rc=%s, first mismatch at %lld)\n", dma_strerror(rc), bad);
    return 1;
}

/* ------------------------- self test ------------------------------ */

static int g_pass = 0, g_fail = 0;

static void check(int ok, const char *name)
{
    printf("  [%s] %s\n", ok ? "PASS" : "FAIL", name);
    if (ok) g_pass++; else g_fail++;
}

static void *engine_thread(void *arg)
{
    (void)arg;
    dma_engine_run();
    return NULL;
}

static void on_done(int ticket, uint32_t pid, int status)
{
    printf("  handler: ticket %d pid %u -> %s\n", ticket, pid, dma_strerror(status));
}

static int run_selftest(void)
{
    struct pcb_t *p1 = (struct pcb_t *)calloc(1, sizeof(struct pcb_t));
    struct pcb_t *p2 = (struct pcb_t *)calloc(1, sizeof(struct pcb_t));
    p1->pid = 1;
    p2->pid = 2;
    uint64_t size = memory_bank_get_size();

    pthread_t eng;
    pthread_create(&eng, NULL, engine_thread, NULL);
    dma_set_done_handler(on_done);

    printf("\nT1 aligned copy 1024 bytes\n");
    fill_pattern(0x1000, 1024, 0);
    memset(bank(0x2000), 0, 1024);
    int t = dma_submit(p1, 0x1000, 0x2000, 1024);
    check(t >= 0 && dma_wait(t) == DMA_OK && compare(0x1000, 0x2000, 1024) < 0,
          "1024 bytes copied by RTL");

    printf("\nT2 length 6 (not a multiple of 4): no write past destination\n");
    fill_pattern(0x3000, 16, 0x10);
    memset(bank(0x4000), 0xAA, 16);
    t = dma_submit(p1, 0x3000, 0x4000, 6);
    int ok = t >= 0 && dma_wait(t) == DMA_OK && compare(0x3000, 0x4000, 6) < 0;
    for (int i = 6; i < 16; i++)
        if (bank(0x4000)[i] != 0xAA) ok = 0;
    check(ok, "6 bytes copied, guard bytes dst[6..15] untouched");

    printf("\nT3 invalid requests are rejected before reaching the RTL\n");
    check(dma_submit(p1, 0x1000, 0x2000, 0) == DMA_ERR_ARG, "length 0 -> DMA_ERR_ARG");
    check(dma_submit(p1, size - 2, 0x2000, 4) == DMA_ERR_RANGE, "source past end -> DMA_ERR_RANGE");
    check(dma_submit(p1, 0x1000, size - 1, 2) == DMA_ERR_RANGE, "destination past end -> DMA_ERR_RANGE");
    check(dma_submit(p1, UINT64_MAX - 1, 0x2000, 4) == DMA_ERR_RANGE, "address overflow -> DMA_ERR_RANGE");
    check(dma_submit(p1, 0x1000, 0x1002, 16) == DMA_ERR_OVERLAP, "overlap -> DMA_ERR_OVERLAP");
    check(dma_submit(NULL, 0x1000, 0x2000, 4) == DMA_ERR_ARG, "NULL caller -> DMA_ERR_ARG");

    printf("\nT4 long transfer 65536 bytes (split into %d-byte chunks)\n", DMA_CHUNK_BYTES);
    fill_pattern(0x10000, 65536, 0x20);
    t = dma_submit(p2, 0x10000, 0x30000, 65536);
    check(t >= 0 && dma_wait(t) == DMA_OK && compare(0x10000, 0x30000, 65536) < 0,
          "65536 bytes copied");

    printf("\nT5 asynchronous: CPU keeps working while the DMA copies\n");
    fill_pattern(0x50000, 8192, 0x30);
    fill_pattern(0x54000, 8192, 0x40);
    int a = dma_submit(p1, 0x50000, 0x60000, 8192);
    int b = dma_submit(p2, 0x54000, 0x64000, 8192);
    int c = dma_submit(p1, 0x50000, 0x68000, 4096);
    printf("  submitted tickets %d %d %d, dma_submit returned immediately\n", a, b, c);
    unsigned long work = 0;
    while (dma_pending_pid(1) + dma_pending_pid(2) > 0)
        work++;                                   /* "CPU" instructions */
    printf("  CPU loop ran %lu iterations while the DMA was busy\n", work);
    int w1 = dma_wait_pid(1), w2 = dma_wait_pid(2);
    check(a >= 0 && b >= 0 && c >= 0 && w1 == DMA_OK && w2 == DMA_OK &&
          compare(0x50000, 0x60000, 8192) < 0 && compare(0x54000, 0x64000, 8192) < 0 &&
          compare(0x50000, 0x68000, 4096) < 0,
          "3 queued requests of 2 pids completed, data correct");
    check(work > 0, "CPU made progress during the transfers");

    printf("\nT6 do_dma keeps the libmem convention: 0 = accepted, < 0 = rejected\n");
    fill_pattern(0x70000, 64, 0x50);
    int d_ok = do_dma(p1, 0x70000, 0x71000, 64);
    int d_bad = do_dma(p1, 0x70000, 0x70010, 64);
    check(d_ok == 0 && dma_wait_pid(1) == DMA_OK && compare(0x70000, 0x71000, 64) < 0,
          "do_dma returns 0 and the copy completes (dma_wait_pid)");
    check(d_bad == DMA_ERR_OVERLAP, "do_dma returns DMA_ERR_* on a bad request");

    printf("\nT7 ticket bookkeeping\n");
    check(dma_wait(a) == DMA_ERR_TICKET, "collected ticket cannot be waited twice");
    check(dma_poll(123456) == DMA_ERR_TICKET, "unknown ticket -> DMA_ERR_TICKET");

    dma_engine_stop();
    pthread_join(eng, NULL);
    free(p1);
    free(p2);

    printf("\nSELFTEST: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}

/* main function for independent standalone dma_testbench build
 * [Usage]: ./dma_testbench [source_offset] [destination_offset] [length]
 *          ./dma_testbench --selftest
 */
int main(int argc, char** argv) {
    // Default test parameters
    uint64_t source = 0x1000;
    uint64_t destination = 0x2000;
    uint64_t length = 512;
    int selftest = (argc >= 2 && strcmp(argv[1], "--selftest") == 0);

    if (!selftest && argc >= 4) {
        source = strtoull(argv[1], NULL, 0);
        destination = strtoull(argv[2], NULL, 0);
        length = strtoull(argv[3], NULL, 0);
    }

    /* Standalone system memory: one bank of 1 MiB */
    memory_bank_init(1024 * 1024);

    int result;
    if (selftest) {
        printf("Running dma_testbench self test\n");
        result = run_selftest();    /* the engine thread owns the RTL */
    } else {
        printf("Running dma_testbench source=0x%llx, destination=0x%llx, length=%llu\n",
               (unsigned long long)source, (unsigned long long)destination,
               (unsigned long long)length);
        if (rtl_dma_init_simulation() != 0) {
            printf("Cannot initialize RTL simulation\n");
            return 1;
        }
        result = dpi_dma_copy(source, destination, length);
        rtl_dma_cleanup_simulation();
    }

    memory_bank_cleanup();
    return result;
}
#endif
