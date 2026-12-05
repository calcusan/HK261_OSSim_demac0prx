/*
 * Copyright (C) 2026 pdnguyen of HCMC University of Technology VNU-HCM
 *
 * demacOprx release
 * Source Code License Grant: The authors hereby grant to Licensee
 * personal permission to use and modify the Licensed Source Code
 * for the sole purpose of studying while attending the course CO2018.
 *
 * DMA Interface Header
 *
 * Owner: M5 (DMA co-processor). Other members only CALL these functions.
 * Contract: docs/m5/API_CONTRACT.md
 *
 * Model
 *   - CPU side (M4 libmem) submits a request with do_dma()/dma_submit()
 *     and returns IMMEDIATELY (asynchronous). The CPU keeps running.
 *   - The co-processor thread (os.c:co_processor -> dma_engine_run) takes
 *     requests from a FIFO queue and drives the real DMA RTL (Verilator).
 *   - The RTL touches memory only through the system bus (sysbus.c), with
 *     PHYSICAL byte addresses inside the OS RAM (krnl->mram).
 *   - When the RTL raises ch_done, it calls dma_done_callback() (DPI).
 *     That is our "interrupt": the engine marks the ticket DONE, prints a
 *     log line and calls the optional handler set by dma_set_done_handler.
 */

#ifndef __DMA_H__
#define __DMA_H__

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Forward declaration */
struct pcb_t;
struct memphy_struct;

/* ---------- Return codes (negative = error) ---------- */
#define DMA_OK            0
#define DMA_ERR_ARG      (-1) /* NULL caller, length 0, no memory bound      */
#define DMA_ERR_RANGE    (-2) /* [addr, addr+len) not inside physical RAM     */
#define DMA_ERR_OVERLAP  (-3) /* source and destination ranges overlap        */
#define DMA_ERR_BUSY     (-4) /* request table full                           */
#define DMA_ERR_HW       (-5) /* RTL timeout / no ch_done / bus fault         */
#define DMA_ERR_NOENGINE (-6) /* engine thread is not running (wait timeout)  */
#define DMA_ERR_TICKET   (-7) /* unknown or already collected ticket          */

/* ---------- Request states (returned by dma_poll) ---------- */
enum dma_state {
    DMA_ST_FREE = 0,
    DMA_ST_PENDING,   /* queued, waiting for the co-processor  */
    DMA_ST_RUNNING,   /* RTL is copying                         */
    DMA_ST_DONE,      /* finished, data is in destination       */
    DMA_ST_ERROR      /* finished with an error                 */
};

/* ---------- Limits ---------- */
#define DMA_MAX_REQUESTS 64     /* outstanding tickets in the system       */
#define DMA_CHUNK_BYTES  4096   /* engine splits long transfers (1 page)   */

/* Optional "interrupt handler": called by the co-processor thread after a
 * request completes. status is DMA_OK or a DMA_ERR_* code.
 * Keep it short: it runs on the DMA thread, no DMA lock is held. */
typedef void (*dma_done_handler_t)(int ticket, uint32_t pid, int status);

/* ===== Lifecycle (called by M1 in os.c) ===== */

/* Initialise the Verilator RTL model. Idempotent. 0 on success. */
int  dma_engine_init(void);

/* Body of the co-processor thread: init RTL, then serve requests until
 * dma_engine_stop() is called AND the queue is empty; then clean up the
 * RTL model (closes rtl_trace.vcd). */
void dma_engine_run(void);

/* Ask the co-processor thread to finish remaining requests and return.
 * Call it after all CPU threads were joined, then pthread_join() the
 * co-processor thread. */
void dma_engine_stop(void);

/* Optional completion hook (e.g. M1 wakes a waiting process). */
void dma_set_done_handler(dma_done_handler_t h);

/* ===== Requests (called by M4 in libmem.c) ===== */

/*
 * dma_submit - submit an ASYNCHRONOUS copy and return immediately.
 * caller:      process that asked for the copy (only caller->pid and
 *              caller->krnl->mram are used; the PCB is not kept)
 * source:      PHYSICAL byte address in RAM (already translated by MMU)
 * destination: PHYSICAL byte address in RAM
 * length:      number of bytes (> 0)
 * Both ranges must be physically contiguous. A virtual range that spans
 * several non-contiguous frames must be split by the caller (one request
 * per contiguous piece).
 * Return: ticket >= 0, or a DMA_ERR_* code (< 0).
 */
int dma_submit(struct pcb_t *caller, uint64_t source, uint64_t destination, uint64_t length);

/*
 * do_dma - same as dma_submit, but returns 0 when the request was
 * ACCEPTED (it still runs asynchronously on the co-processor) and a
 * DMA_ERR_* code (< 0) when it was rejected. This keeps the "0 = OK"
 * convention used by libmem.c. Completion: dma_wait_pid(pid).
 */
int do_dma(struct pcb_t *caller, uint64_t source, uint64_t destination, uint64_t length);

/* Current state of a ticket (enum dma_state), or DMA_ERR_TICKET. Non-blocking. */
int dma_poll(int ticket);

/* Block until the ticket finishes; returns DMA_OK or DMA_ERR_*.
 * The ticket is released (collected) afterwards. */
int dma_wait(int ticket);

/* Block until every request of this pid has finished, and collect them.
 * Returns DMA_OK, or the first error seen. Call before freeing a region
 * used by DMA and before a finished process is freed. */
int dma_wait_pid(uint32_t pid);

/* Number of not-yet-finished requests of this pid. Non-blocking. */
int dma_pending_pid(uint32_t pid);

/* Whether a RAM byte range overlaps any pending or running transfer. */
int dma_frame_busy(struct memphy_struct *ram, uint64_t address, uint64_t length);

/*
 * dma_wait_range - keep the CPU running until it touches memory that a
 * transfer still owns. Blocks only while a pending/running transfer on
 * `ram` conflicts with a CPU access to [address, address+length):
 *   - any access (read or write) to a DESTINATION range, or
 *   - a write (is_write != 0) to a SOURCE range.
 * Reading a source range, or any unrelated byte, never waits.
 * Return: DMA_OK, or DMA_ERR_NOENGINE if the engine is not running.
 * Do not hold DMA-internal locks when calling; holding mmvm_lock/kmm_lock
 * is safe (the engine never takes them).
 */
int dma_wait_range(struct memphy_struct *ram, uint64_t address, uint64_t length, int is_write);

/* Synchronous helper = dma_submit + dma_wait. */
int dma_copy_sync(struct pcb_t *caller, uint64_t source, uint64_t destination, uint64_t length);

/* Human readable error/status text. */
const char *dma_strerror(int code);

#ifdef __cplusplus
}
#endif

#endif /* __DMA_H__ */
