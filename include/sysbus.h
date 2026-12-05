/*
 * Copyright (C) 2026 pdnguyen of HCMC University of Technology VNU-HCM
 *
 * demacOprx release
 * Source Code License Grant: The authors hereby grant to Licensee
 * personal permission to use and modify the Licensed Source Code
 * for the sole purpose of studying while attending the course CO2018.
 *
 * system bus protoype header file
 *
 * Owner: M5. The system bus is the only path the DMA RTL uses to reach
 * memory. Two back-ends:
 *   1. memory bank  - private 1 MiB buffer, only for ./dma_testbench
 *   2. attached RAM - the OS physical RAM (struct memphy_struct), reached
 *                     through byte read/write functions given by M5's
 *                     engine (they call M2's MEMPHY_read / MEMPHY_write)
 * Addresses on the bus are PHYSICAL byte offsets inside the back-end.
 */

#ifndef SYSTEM_BUS_H
#define SYSTEM_BUS_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// Maximum number of memory banks supported
#define MAX_MEMORY_BANKS 8

// Memory bank handle type
typedef int memory_bank_t;

// Invalid memory bank handle
#define MEMORY_BANK_INVALID (-1)

// Initialize a memory bank with given size in bytes
memory_bank_t memory_bank_init(size_t size_bytes);

// Cleanup all memory banks
void memory_bank_cleanup(void);

// Get pointer to locate data at offset (NULL if out of bank 0)
void* memory_bank_get_ptr(uint64_t offset);

// Get bank size in bytes
size_t memory_bank_get_size(void);

// Check if memory bank is initialized
int memory_bank_is_available(void);

/* ---------- Attached back-end (OS RAM) ---------- */

/* Byte accessors of a back-end: return 0 on success, -1 on error */
typedef int (*sysbus_read8_fn)(void *ctx, uint64_t addr, uint8_t *val);
typedef int (*sysbus_write8_fn)(void *ctx, uint64_t addr, uint8_t val);

/* Route the bus to an external memory of `size` bytes. */
void sysbus_attach(void *ctx, uint64_t size, sysbus_read8_fn rd, sysbus_write8_fn wr);

/* Route the bus back to the memory bank (standalone). */
void sysbus_detach(void);

/* Size of the memory currently on the bus (attached RAM or bank 0). */
uint64_t sysbus_size(void);

/* Byte access through the current back-end (used by the engine/tests). */
int sysbus_read8(uint64_t addr, uint8_t *val);
int sysbus_write8(uint64_t addr, uint8_t val);

/*
 * Transfer window. The RTL moves 32-bit words, so for a length that is not
 * a multiple of 4 its last write covers up to 3 bytes past the destination.
 * While a window is set, bus writes outside [dst, dst+len) are dropped and
 * reads outside the memory return 0, so a transfer never touches bytes it
 * does not own.
 */
void sysbus_set_window(uint64_t src, uint64_t dst, uint64_t len);
void sysbus_clear_window(void);

/* Status of the last window: 1 if a byte inside the window failed. */
int sysbus_fault(void);

/* How far writes reached inside the window (== len after a full copy). */
uint64_t sysbus_bytes_written(void);

/* Number of DMA completion callbacks (ch_done rising edges) seen. */
unsigned long sysbus_done_count(void);

/* Print "DMA completed" in dma_done_callback (1, default) or stay quiet (0). */
void sysbus_set_verbose(int on);

// DPI Callback: Called from RTL when DMA read access
int dpi_bank_read32_legacy(long long offset);

// DPI Callback: Called from RTL when DMA write access
int dpi_bank_write32_legacy(long long offset, int value);

// DPI Callback: Called from RTL when DMA transfer completes
void dma_done_callback(void);
#ifdef __cplusplus
}
#endif

#endif // SYSTEM_BUS_H
