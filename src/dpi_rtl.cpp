/*
 * Copyright (C) 2026 pdnguyen of HCMC University of Technology VNU-HCM
 *
 * demacOprx release
 * Source Code License Grant: The authors hereby grant to Licensee
 * personal permission to use and modify the Licensed Source Code
 * for the sole purpose of studying while attending the course CO2018.
 *
 * DPI RTL C++ interface to  DMA RTL
 *
 * Owner: M5.
 * This file is the "device driver" level: it drives the pins of the
 * Verilated dma_top model (reset, descriptor, enable) and clocks it until
 * ch_done. It does not know about processes; the engine in
 * dma_c_testbench.cpp calls it from the co-processor thread.
 *
 * Pins of the generated model (include/Vdma_top.h):
 *   in : clk, rst_n, ch_enable, ch_pause, desc_valid,
 *        desc_data_0 (src), desc_data_1 (dst), desc_data_2 (len), desc_data_3
 *   out: ch_done, ch_error, irq, desc_ready, state[1:0], ch_bytes_transferred
 * Inside the model intr_en and error_reg are forced to 0, so irq and
 * ch_error stay 0; completion is reported by the DPI call
 * dma_done_callback() on the rising edge of ch_done.
 */

#include <verilated.h>
#include <verilated_vcd_c.h>
#include "Vdma_top.h"
#include "sysbus.h"
#include "dpi_rtl.h"
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#include <sys/syscall.h>

/*
 * Waveform file that talks to the kernel directly.
 *
 * Why: src/cpu.c defines global functions named read() and write() (the
 * READ/WRITE instructions of the simulated CPU). In ./os they are linked
 * into the same program, so the unqualified ::write(fd, buf, len) inside
 * Verilator's default VerilatedVcdFile::write (verilated_vcd_c.cpp) jumps
 * into cpu.c's write(proc, data, ...) with proc = fd = 3 -> SIGSEGV when
 * the trace buffer is flushed (always at tracer->close(), and also during
 * long runs when the buffer fills). ./dma_testbench does not link cpu.c,
 * so it never showed the problem.
 * Verilator lets us pass our own file object to VerilatedVcdC, so the fix
 * stays in this file: syscall(SYS_*) cannot be overridden by any symbol
 * of the OS.
 */
class VcdRawFile final : public VerilatedVcdFile {
    int m_fd = -1;
public:
    bool open(const std::string& name) override {
        m_fd = (int)::syscall(SYS_openat, AT_FDCWD, name.c_str(),
                              O_CREAT | O_WRONLY | O_TRUNC | O_CLOEXEC, 0666);
        return m_fd >= 0;
    }
    void close() override {
        if (m_fd >= 0) ::syscall(SYS_close, m_fd);
        m_fd = -1;
    }
    ssize_t write(const char* bufp, ssize_t len) override {
        if (m_fd < 0) return len;  /* not open: drop the data quietly */
        return (ssize_t)::syscall(SYS_write, m_fd, bufp, (size_t)len);
    }
};

// DMA RTL simulation structures
static Vdma_top* top = nullptr;
static VerilatedContext* context = nullptr;
static VerilatedVcdC* tracer = nullptr;
static VcdRawFile* trace_file = nullptr;  /* owned here, outlives tracer */

static bool is_tracing = false;
static uint64_t sim_time = 0;

/* One RTL instance: only one transfer may clock it at a time */
static std::mutex rtl_lock;
static uint64_t last_cycles = 0;
static uint64_t total_cycles = 0;

/* Half-cycle budget: the model moves 4 bytes in about 8 clock cycles
 * (16 half cycles). Allow 8 half cycles per byte plus a margin, and never
 * less than the original 100000. */
static uint64_t cycle_budget(uint64_t length)
{
    uint64_t budget = 8 * length + 1000;
    return budget < 100000 ? 100000 : budget;
}

/* Toggle the clock once, evaluate and dump the waveform */
static void half_cycle(void)
{
    top->clk ^= 1;
    top->eval();
    if (is_tracing) {
        tracer->dump(sim_time);
        sim_time += 10;
    }
    if (top->clk)
        total_cycles++;
}

/**
 * rtl_dma_init_simulation - Initialize the RTL simulation for DMA
 */
extern "C" int rtl_dma_init_simulation(void) {
    std::lock_guard<std::mutex> guard(rtl_lock);

    if (top) return 0;
    if (context) return 0;

    context = new VerilatedContext;
    const char* args[] = {"dma_top"};
    context->commandArgs(1, args);
    top = new Vdma_top(context, "dma_top");

    trace_file = new VcdRawFile;
    tracer = new VerilatedVcdC(trace_file);
    context->traceEverOn(true);
    top->trace(tracer, 99);
    tracer->open("rtl_trace.vcd");
    is_tracing = true;
    sim_time = 0;
    total_cycles = 0;

    printf("Initialized dma_rtl simulation\n");
    return 0;
}

/**
 * rtl_dma_cleanup_simulation - Cleanup the RTL simulation for DMA
 */
extern "C" void rtl_dma_cleanup_simulation(void) {
    std::lock_guard<std::mutex> guard(rtl_lock);

    if (tracer) {
        tracer->close();
        delete tracer;
        tracer = nullptr;
    }
    delete trace_file;  /* only after the tracer that writes through it */
    trace_file = nullptr;
    if (top) {
        top->final();
        delete top;
        top = nullptr;
    }
    if (context) {
        delete context;
        context = nullptr;
    }
    is_tracing = false;
    sim_time = 0;
    printf("Clean up dma_rtl simulation\n");
}

/**
 * dpi_rtl_dma_copy - Execute one DMA descriptor on the Verilator RTL
 * source: source bus address (physical byte offset)
 * destination: destination bus address (physical byte offset)
 * length: number of bytes to copy (<= 32-bit, the model keeps 32 bits)
 * Return: 0 when ch_done was reached, -1 otherwise.
 * Blocking: it clocks the model until done, so call it from the
 * co-processor thread, never from a CPU thread in ./os.
 */
extern "C" int dpi_rtl_dma_copy(uint64_t source, uint64_t destination, uint64_t length) {
    std::lock_guard<std::mutex> guard(rtl_lock);

    if (!top) {
        printf("Cannot perform DMA copy: RTL simulation not initialized\n");
        return -1;
    }
    if (length == 0 || length > 0xFFFFFFFFULL) {
        printf("Cannot perform DMA copy: invalid length %llu\n",
               (unsigned long long)length);
        return -1;
    }

    uint64_t start_cycles = total_cycles;

    // Reset: same clock sequence as the original testbench
    top->clk = 0;
    top->rst_n = 0;
    top->desc_valid = 0;
    top->ch_enable = 0;
    top->ch_pause = 0;
    top->eval();
    half_cycle();          // rising edge with rst_n = 0: reset

    top->rst_n = 1;
    half_cycle();          // falling edge
    half_cycle();          // rising edge, clk ends at 1 as before

    // Set descriptor
    top->desc_valid = 1;
    top->desc_data_0 = source;
    top->desc_data_1 = destination;
    top->desc_data_2 = length;
    top->desc_data_3 = 0;

    top->ch_enable = 1;
    top->ch_pause = 0;

    // Run simulation until the channel reports done
    uint64_t cycle = 0;
    uint64_t max_cycles = cycle_budget(length);

    while (cycle < max_cycles && !top->ch_done) {
        half_cycle();
        cycle++;
    }

    int done = top->ch_done;

    // Keep clocking 2 more half cycles so the model sees ch_done and
    // calls dma_done_callback() on the edge.
    half_cycle();
    half_cycle();

    top->desc_valid = 0;
    top->ch_enable = 0;
    top->ch_pause = 0;
    half_cycle();
    half_cycle();

    last_cycles = total_cycles - start_cycles;

    if (!done) {
        printf("RTL DMA timeout: len=%llu after %llu half cycles, transferred=%u\n",
               (unsigned long long)length, (unsigned long long)cycle,
               (unsigned)top->ch_bytes_transferred);
        return -1;
    }

    return 0;
}


/**
 * dpi_rtl_dma_is_available - Check if RTL DMA is available
 */
extern "C" int dpi_rtl_dma_is_available(void) {
    return top != nullptr;
}

extern "C" uint64_t dpi_rtl_last_cycles(void) {
    return last_cycles;
}

extern "C" uint64_t dpi_rtl_total_cycles(void) {
    return total_cycles;
}
