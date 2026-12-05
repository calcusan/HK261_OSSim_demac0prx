/*
 * Copyright (C) 2026 pdnguyen of HCMC University of Technology VNU-HCM
 *
 * demacOprx release
 * Source Code License Grant: The authors hereby grant to Licensee
 * personal permission to use and modify the Licensed Source Code
 * for the sole purpose of studying while attending the course CO2018.
 *
 * system bus - path between the DMA RTL and memory
 *
 * Owner: M5.
 * The RTL calls dpi_bank_read32_legacy / dpi_bank_write32_legacy (DPI
 * imports) with a 64-bit bus address. Here they are served byte by byte
 * (endianness independent, as advised by the assignment) from either the
 * standalone memory bank or the attached OS RAM.
 *
 * Thread model: only the thread that is clocking the RTL calls into the
 * bus (the co-processor thread in ./os, the main thread in
 * ./dma_testbench). The engine serialises transfers, so the globals below
 * need no lock.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include "sysbus.h"

// Memory bank structure
typedef struct {
    uint8_t* data;
    size_t size;
    int initialized;
} memory_bank_t_struct;

// Array of memory banks
static memory_bank_t_struct g_banks[MAX_MEMORY_BANKS] = {{0}};
static int g_bank_count = 0;

/* Attached back-end (OS RAM). ctx == NULL means "use bank 0". */
static void *g_ctx = NULL;
static uint64_t g_ctx_size = 0;
static sysbus_read8_fn g_rd = NULL;
static sysbus_write8_fn g_wr = NULL;

/* Transfer window */
static int g_win_on = 0;
static uint64_t g_win_dst = 0;
static uint64_t g_win_len = 0;
static int g_win_fault = 0;
static uint64_t g_win_written = 0;

static unsigned long g_done_count = 0;
static int g_verbose = 1;

// Initialize a memory bank with given size in bytes
memory_bank_t memory_bank_init(size_t size_bytes) {
    // Find first free slot
    int free_slot = -1;
    for (int i = 0; i < MAX_MEMORY_BANKS; i++) {
        if (!g_banks[i].initialized) {
            free_slot = i;
            break;
        }
    }

    if (free_slot == -1) {
        printf("Maximum number of memory banks (%d) reached\n", MAX_MEMORY_BANKS);
        return MEMORY_BANK_INVALID;
    }

    if (size_bytes == 0) {
        printf("Invalid bank size: 0\n");
        return MEMORY_BANK_INVALID;
    }

    uint8_t* data = (uint8_t*)malloc(size_bytes);
    if (!data) {
        printf("Failed to allocate memory bank of %zu bytes\n", size_bytes);
        return MEMORY_BANK_INVALID;
    }

    memset(data, 0, size_bytes);
    g_banks[free_slot].data = data;
    g_banks[free_slot].size = size_bytes;
    g_banks[free_slot].initialized = 1;
    g_bank_count++;

    printf("Memory bank [%d] initialized: %zu bytes at address %p\n", free_slot, size_bytes, (void*)data);
    return free_slot;
}

// Cleanup memory bank
void memory_bank_cleanup(void) {
    for (int i = 0; i < MAX_MEMORY_BANKS; i++) {
        if (g_banks[i].initialized) {
            if (g_banks[i].data) {
                free(g_banks[i].data);
                g_banks[i].data = NULL;
            }
            g_banks[i].size = 0;
            g_banks[i].initialized = 0;
            g_bank_count--;
            printf("Memory bank [%d] cleaned up\n", i);
        }
    }
}

int memory_bank_is_available(void) {
    // Check if at least one memory bank is initialized
    for (int i = 0; i < MAX_MEMORY_BANKS; i++) {
        if (g_banks[i].initialized) {
            return 1;
        }
    }
    return 0;
}

// Get pointer to locate data at offset (bank 0 only)
void* memory_bank_get_ptr(uint64_t offset) {
    if (!g_banks[0].initialized || g_banks[0].data == NULL)
        return NULL;
    if (offset >= g_banks[0].size)
        return NULL;

    return g_banks[0].data + offset;
}

// Get bank size in bytes
size_t memory_bank_get_size(void) {
    return g_banks[0].initialized ? g_banks[0].size : 0;
}

/* ---------- Back-end selection ---------- */

void sysbus_attach(void *ctx, uint64_t size, sysbus_read8_fn rd, sysbus_write8_fn wr)
{
    g_ctx = ctx;
    g_ctx_size = size;
    g_rd = rd;
    g_wr = wr;
}

void sysbus_detach(void)
{
    g_ctx = NULL;
    g_ctx_size = 0;
    g_rd = NULL;
    g_wr = NULL;
}

uint64_t sysbus_size(void)
{
    if (g_ctx != NULL)
        return g_ctx_size;
    return (uint64_t)memory_bank_get_size();
}

int sysbus_read8(uint64_t addr, uint8_t *val)
{
    if (val == NULL || addr >= sysbus_size())
        return -1;

    if (g_ctx != NULL)
        return g_rd ? g_rd(g_ctx, addr, val) : -1;

    *val = g_banks[0].data[addr];
    return 0;
}

int sysbus_write8(uint64_t addr, uint8_t val)
{
    if (addr >= sysbus_size())
        return -1;

    if (g_ctx != NULL)
        return g_wr ? g_wr(g_ctx, addr, val) : -1;

    g_banks[0].data[addr] = val;
    return 0;
}

/* ---------- Transfer window ---------- */

void sysbus_set_window(uint64_t src, uint64_t dst, uint64_t len)
{
    (void)src; /* reads are harmless: only bounded by the memory size */
    g_win_on = 1;
    g_win_dst = dst;
    g_win_len = len;
    g_win_fault = 0;
    g_win_written = 0;
}

void sysbus_clear_window(void)
{
    g_win_on = 0;
}

int sysbus_fault(void)
{
    return g_win_fault;
}

uint64_t sysbus_bytes_written(void)
{
    return g_win_written;
}

unsigned long sysbus_done_count(void)
{
    return g_done_count;
}

void sysbus_set_verbose(int on)
{
    g_verbose = on;
}

static int in_write_window(uint64_t addr)
{
    if (!g_win_on)
        return 1;           /* no window: plain bus access */
    return addr >= g_win_dst && addr - g_win_dst < g_win_len;
}

#ifdef __cplusplus
extern "C" {
#endif

/**
 * DPI Callback: Called from RTL when DMA read access
 * Reads 4 bytes, little-endian. A byte outside the memory reads as 0
 * (the RTL may read up to 3 bytes past the source on the last word).
 */
int dpi_bank_read32_legacy(long long offset) {
    uint32_t word = 0;
    uint64_t base = (uint64_t)offset;

    for (int i = 0; i < 4; i++) {
        uint8_t b = 0;
        if (sysbus_read8(base + (uint64_t)i, &b) != 0)
            b = 0;
        word |= ((uint32_t)b) << (8 * i);
    }

    return (int)word;
}

/**
 * DPI Callback: Called from RTL when DMA write access
 * Writes 4 bytes, little-endian, but only the bytes inside the transfer
 * window. The RTL repeats the same write while its write strobe is held,
 * which is harmless. g_win_written records how far into the window the
 * writes reached, so after a good transfer it equals the length.
 */
int dpi_bank_write32_legacy(long long offset, int value) {
    uint32_t word = (uint32_t)value;
    uint64_t base = (uint64_t)offset;
    int rc = 0;

    for (int i = 0; i < 4; i++) {
        uint64_t addr = base + (uint64_t)i;
        if (!in_write_window(addr))
            continue;   /* tail bytes beyond the destination: drop */
        if (sysbus_write8(addr, (uint8_t)(word >> (8 * i))) != 0) {
            g_win_fault = 1;
            rc = -1;
        } else if (g_win_on && addr - g_win_dst + 1 > g_win_written) {
            g_win_written = addr - g_win_dst + 1;
        }
    }

    return rc;
}


/**
 * DPI Callback: Called from RTL when DMA transfer completes
 * (rising edge of ch_done). The RTL's IRQ line is never enabled
 * (intr_en = 0 inside the model), so this callback is the completion
 * interrupt of the co-processor.
 */
void dma_done_callback(void)
{
    g_done_count++;
    if (g_verbose) {
        printf("DMA completed\n");
        fflush(stdout);   // keep ordering vs. printf_IMPORTANT output
    }
}

#ifdef __cplusplus
}
#endif
