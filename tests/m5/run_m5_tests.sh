#!/usr/bin/env bash
# tests/m5/run_m5_tests.sh - M5 (DMA) test suite on the REAL Verilator RTL
#
# Usage (from anywhere):
#   tests/m5/run_m5_tests.sh                      # Verilator in /usr/share/verilator
#   tests/m5/run_m5_tests.sh /usr/local/share/verilator
#
# Logs go to logs/m5_*.log, waveforms to logs/m5_*.vcd.
# Exit code 0 only if every test passed.

set -u
cd "$(dirname "$0")/../.." || exit 1

VR="${1:-${VERILATOR_ROOT:-/usr/share/verilator}}"
mkdir -p logs obj
fails=0

step() { printf '\n==== %s ====\n' "$*"; }

if [ ! -f "$VR/include/verilated.h" ]; then
    echo "verilated.h not found under $VR/include - pass the right VERILATOR_ROOT"
    exit 1
fi

step "B0 build ./dma_testbench (make dma)"
if ! make dma VERILATOR_ROOT="$VR" > logs/m5_build_dma.log 2>&1; then
    echo "make dma FAILED - last lines of logs/m5_build_dma.log:"
    tail -20 logs/m5_build_dma.log
    exit 1
fi
echo "OK"

step "D1 standalone copy 1024 bytes"
./dma_testbench 0x1000 0x2000 1024 > logs/m5_d1_1024.log 2>&1
rc=$?
cat logs/m5_d1_1024.log
cp -f rtl_trace.vcd logs/m5_d1_1024.vcd 2>/dev/null
grep -q "DMA verify: PASS" logs/m5_d1_1024.log && [ $rc -eq 0 ] || { echo ">> D1 FAIL"; fails=$((fails+1)); }

step "D1b standalone copy 6 bytes (length not a multiple of 4)"
./dma_testbench 0x1000 0x2000 6 > logs/m5_d1_6.log 2>&1
rc=$?
tail -4 logs/m5_d1_6.log
grep -q "DMA verify: PASS" logs/m5_d1_6.log && [ $rc -eq 0 ] || { echo ">> D1b FAIL"; fails=$((fails+1)); }

step "D1c standalone copy 65536 bytes (chunked)"
./dma_testbench 0x0 0x40000 65536 > logs/m5_d1_64k.log 2>&1
rc=$?
tail -4 logs/m5_d1_64k.log
grep -q "DMA verify: PASS" logs/m5_d1_64k.log && [ $rc -eq 0 ] || { echo ">> D1c FAIL"; fails=$((fails+1)); }

step "D1d out-of-range request is rejected"
./dma_testbench 0xFFFF0 0x0 64 > logs/m5_d1_range.log 2>&1
rc=$?
tail -3 logs/m5_d1_range.log
grep -q "rejected" logs/m5_d1_range.log && [ $rc -ne 0 ] || { echo ">> D1d FAIL"; fails=$((fails+1)); }

step "S1 self test (engine thread, async, errors)"
./dma_testbench --selftest > logs/m5_selftest.log 2>&1
rc=$?
cat logs/m5_selftest.log
cp -f rtl_trace.vcd logs/m5_selftest.vcd 2>/dev/null
[ $rc -eq 0 ] || { echo ">> S1 FAIL"; fails=$((fails+1)); }

step "H1 OS-mode harness (real MEMPHY RAM of M2, 4 CPU threads)"
CXXI="-iquote include -I$VR/include -I$VR/include/vltstd"
if g++ -std=gnu++14 -g -c $CXXI -DDEBUG_ENABLED=1 -DDMA_MAIN=0 src/dma_c_testbench.cpp -o obj/m5_dma_os.o \
   && gcc -std=gnu11 -g -c -Iinclude src/mm-memphy.c -o obj/m5_mm-memphy.o \
   && gcc -std=gnu11 -g -c -Iinclude tests/m5/test_dma_os.c -o obj/m5_test_dma_os.o \
   && g++ -g obj/Vdma_top*.o obj/verilated*.o obj/dpi_rtl.o obj/sysbus.o \
          obj/m5_dma_os.o obj/m5_mm-memphy.o obj/m5_test_dma_os.o \
          -o obj/m5_test_dma_os -lpthread > logs/m5_build_harness.log 2>&1; then
    ./obj/m5_test_dma_os > logs/m5_os_harness.log 2>&1
    rc=$?
    cat logs/m5_os_harness.log
    cp -f rtl_trace.vcd logs/m5_os_harness.vcd 2>/dev/null
    [ $rc -eq 0 ] || { echo ">> H1 FAIL"; fails=$((fails+1)); }
else
    echo ">> H1 BUILD FAIL - see logs/m5_build_harness.log"
    fails=$((fails+1))
fi

step "SUMMARY"
if [ $fails -eq 0 ]; then
    echo "M5 tests: ALL PASS"
else
    echo "M5 tests: $fails group(s) FAILED - send logs/m5_*.log"
fi
exit $fails
