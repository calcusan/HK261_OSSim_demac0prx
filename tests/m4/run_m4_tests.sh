#!/usr/bin/env bash
# tests/m4/run_m4_tests.sh - M4 standalone tests (libmem + syscalls)
# Builds the real M4 files + M2 memphy/mm-vm with a fake M3 page table and fake do_dma.
# Exit code = number of failed checks.

set -u
cd "$(dirname "$0")/../.." || exit 1
mkdir -p obj

src/syscalltbl.sh src/syscall.tbl src/syscalltbl.lst || exit 1
gcc -std=gnu11 -g -Iinclude -pthread tests/m4/test_m4.c \
    src/libmem.c src/libstd.c src/syscall.c src/sys_mem.c src/sys_listsyscall.c \
    src/mm-vm.c src/mm-memphy.c src/sched.c src/queue.c -o obj/test_m4 || exit 1
./obj/test_m4
