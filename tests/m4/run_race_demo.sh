#!/usr/bin/env bash
# tests/m4/run_race_demo.sh - shows why libmem.c needs kmm_lock (report §2.4 question)
# Runs 4 CPU threads that kmalloc() at the same moment, twice:
#   race_lock   : libmem.c as is
#   race_nolock : libmem.c with pthread_mutex_lock/unlock compiled out
# Needs the M2/M3 objects from `make os` (MM64 paging must work).

set -u
cd "$(dirname "$0")/../.." || exit 1
make -s os >/dev/null || exit 1

CF="-std=gnu11 -g -Iinclude -pthread"
OBJS="obj/mm-vm.o obj/mm64.o obj/mm.o obj/mm-memphy.o obj/libstd.o obj/syscall.o
      obj/sys_mem.o obj/sys_listsyscall.o obj/queue.o"

gcc $CF -c src/libmem.c -o obj/libmem_lock.o || exit 1
gcc $CF -include tests/m4/race_nolock.h -c src/libmem.c -o obj/libmem_nolock.o || exit 1

for v in lock nolock; do
  gcc $CF tests/m4/race_kmalloc.c obj/libmem_$v.o $OBJS -o obj/race_$v || exit 1
  echo "== libmem.c ($v)"
  ./obj/race_$v
done
