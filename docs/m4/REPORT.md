# M4 — System Calls, User/Kernel Separation and the Memory Library

Report section for M4 (branch `feature/m4-kernel-syscalls`, merged to `main` as PR #6 and PR #17).

**Scope.** This section covers the system-call path, the PID-based kernel interface, user/kernel memory separation, the
memory library used by the CPU (`ALLOC`, `FREE`, `READ`, `WRITE`, `KMALLOC`, `COPY_FROM_USER`, `COPY_TO_USER`,
`DMA_MEMCPY`), synchronization in that library, and the answers to the assignment questions on pages 9, 11 and 25.

**Files (M4).** `src/libmem.c`, `src/libstd.c`, `src/syscall.c`, `src/sys_mem.c`, `src/sys_listsyscall.c`,
`src/syscall.tbl`, `include/libmem.h`, `include/syscall.h`, `tests/m4/*`.

**Code under test.** All runs below use `main` at `7644675` (M1 PR #18 starts the DMA engine; M2, M3 and M5 work
merged) plus the asynchronous-DMA change in `libmem.c` that comes with this report (§1.4). Build: `make os` with
the default `include/os-cfg.h` (`MM_PAGING`, `MM64`, `MLQ_SCHED`, `IODUMP`, `PAGETBL_DUMP`).

---

## 1. Design

### 1.1 System-call path

```
 input/proc/<prog>:  syscall 17 2 0 300            (or ALLOC/READ/WRITE, which issue syscall 17 internally)
        |
        v
 cpu.c  run()  ── SYSCALL ──> libstd.c  libsyscall(proc, nr, a1, a2, a3)       USER SIDE
                                 | copies a1..a3 into struct sc_regs
                                 | passes proc->pid, never proc
 ================================|=============================================  boundary
                                 v                                               KERNEL SIDE
                       syscall.c  _syscall(krnl, pid, nr, &regs)
                                 | switch generated from src/syscall.tbl
                                 | (syscalltbl.sh -> src/syscalltbl.lst)
                  +--------------+---------------+
                  v                              v
     __sys_listsyscall(krnl,pid,regs)   __sys_memmap(krnl,pid,regs)   sys_mem.c
                                                 | caller = find_running_proc(krnl, pid)
                                                 | switch (regs->a1)
            +----------------+-------------------+----------------+----------------+
            v                v                   v                v                v
     SYSMEM_MAP_OP    SYSMEM_INC_OP        SYSMEM_SWP_OP     SYSMEM_IO_READ   SYSMEM_IO_WRITE
     vmap_pgd_memset  inc_vma_limit (M2)   __mm_swap_page    MEMPHY_read      MEMPHY_write (M2)
```

The system-call table is built from `src/syscall.tbl` at compile time:

| Nr | Name | Handler | Purpose |
|---:|---|---|---|
| 0 | `listsyscall` | `__sys_listsyscall` | print the table |
| 17 | `memmap` | `__sys_memmap` | memory operations selected by `a1` (table below) |

| `a1` (memop) | `a2` | `a3` | Kernel work | Used by |
|---|---|---|---|---|
| 1 `SYSMEM_MAP_OP` | start | count | `vmap_pgd_memset` | reserved |
| 2 `SYSMEM_INC_OP` | vma id | size | `inc_vma_limit`: grow the area and map pages | `__alloc` |
| 3 `SYSMEM_SWP_OP` | RAM frame | SWAP frame | `__mm_swap_page`: copy a victim frame out | `pg_getpage` |
| 4 `SYSMEM_IO_READ` | physical address | out: byte | `MEMPHY_read` | `pg_getval` |
| 5 `SYSMEM_IO_WRITE` | physical address | byte | `MEMPHY_write` | `pg_setval` |

The library goes through system call 17 for every privileged step: heap growth, swap-out, and every physical byte
read or written. It never calls `MEMPHY_*` or `inc_vma_limit` directly.

### 1.2 PID passing instead of PCB passing

The spec (§3.2, §3.3) forbids passing a PCB pointer across the user/kernel boundary. The interface enforces this in
three places:

1. **ABI.** Every handler has the signature `int __sys_xxx(struct krnl_t *, uint32_t pid, struct sc_regs *)`.
   The only identity a handler receives is a PID number. Arguments arrive by value in `sc_regs`.
2. **User stub.** `libsyscall()` copies `a1..a3` into a local `sc_regs` and calls `_syscall(caller->krnl, caller->pid, …)`.
   The memory library builds its own `sc_regs` the same way when it issues syscall 17 internally.
3. **Kernel lookup.** `__sys_memmap` turns the PID back into a PCB with `find_running_proc()`, which searches the
   kernel-held `krnl->running_list`. The starter code used a dummy PCB from `malloc`; that was removed.

```c
/* sys_mem.c */
struct pcb_t *caller = find_running_proc(krnl, pid);   /* kernel registry, not a user pointer */
if (caller == NULL && memop != SYSMEM_IO_READ && memop != SYSMEM_IO_WRITE)
   return -1;                                          /* unknown or finished PID is refused */
```

The handler acts only on a process the kernel itself lists as running. A PID that has finished, or was never
loaded, is rejected. Physical I/O (`IO_READ`/`IO_WRITE`) needs no process because it addresses `krnl->mram`
directly. Those two operations are therefore only issued by the library, after it has translated and
bounds-checked a virtual address.

### 1.3 User space and kernel space

| | User space | Kernel space |
|---|---|---|
| Address space | `proc->mm`, one per process, heap from VA 0 | `krnl->mm`, shared, heap at `PAGING64_KERNEL_HEAP_START` = `0x200000` |
| Region table | `proc->mm->symrgtbl[0..29]` | `krnl->mm->symrgtbl[0..29]` |
| Created by | `ALLOC` → `__alloc` | `KMALLOC` → `__kmalloc` |
| Reachable from a user instruction | `READ`/`WRITE` → `__read`/`__write` on `caller->mm` only | only through `COPY_FROM_USER`, `COPY_TO_USER`, `DMA_MEMCPY` |
| Lock | `mmvm_lock` | `kmm_lock` |

A user `READ`/`WRITE` names a region ID, which is looked up only in `caller->mm`. No user instruction can produce
a kernel address. The kernel is reached only through the copy routines, which check both sides:

* `libkmem_copy_from_user(src, dst, off, n)` reads user region `src` with `__read_user_mem` (same checks as
  `READ`) and writes kernel region `dst` with `__write_kernel_mem` (kernel table, `kmm_lock`, bounds check).
* `libkmem_copy_to_user` does the reverse.
* `libmem_dma_memcpy` resolves each region ID in the user table first, then the kernel table. It checks
  `offset + size` against both regions, translates every page to a MEMRAM physical address, and splits the
  copy at page boundaries. It then hands physical addresses to M5's `do_dma()`; the DMA engine never sees a
  virtual address.

`KMALLOC` takes a contiguous range at the kernel `sbrk`, as the spec asks ("simple continuous allocation", §2.2).

### 1.4 Memory library operations

| Instruction | Function | Behaviour |
|---|---|---|
| `alloc size rg` | `__alloc` | First fit in the area's free list; otherwise syscall 17 `INC_OP` grows `sbrk` (pages mapped by M2/M3). Rejects size 0, `rg >= 30`, and a missing VMA. |
| `free rg` | `__free` | Moves the region to the free list and merges it with adjacent free regions. Freeing an empty slot (never allocated or already freed) returns -1. |
| `read rg off` / `write v rg off` | `__read` / `__write` | Rejects an unknown region and `off >= region size`. `pg_getpage` brings the page in (swap-in uses FIFO `find_victim_page` and syscall `SWP_OP`), then syscall `IO_READ`/`IO_WRITE` on the physical address. |
| `kmalloc size rg` | `__kmalloc` | Contiguous kernel range at kernel `sbrk`, under `kmm_lock`. |
| `copy_from_user` / `copy_to_user` | see §1.3 | Byte-wise copy; every byte is checked on both sides. |
| `dma_memcpy` | `libmem_dma_memcpy` | Validates, translates, queues one descriptor per physical piece with M5's `do_dma()`, and **returns at once**: the CPU runs on while the co-processor copies. Only if a piece fails does it wait (`dma_wait_pid`) to collect the pieces already queued, then return -1. |
| (every byte access) | `pg_getval` / `pg_setval` | Before touching RAM, call `dma_wait_range()`: wait only if a transfer still owns that byte (reading or writing a DMA destination, or writing a DMA source). Unrelated bytes never wait. |
| process exit | `free_pcb_memph` | Walks the process's VMAs and returns each RAM or SWAP frame to its device. |

Every function returns 0 on success and -1 on failure. No path returns 0 without doing the work.

### 1.5 Locks

| Lock | Protects | Taken by |
|---|---|---|
| `mmvm_lock` (libmem.c) | user region tables, free lists, `sbrk` growth through syscall 17, page-in | `__alloc`, `__free`, `__read`, `__write`, `free_pcb_memph`, `libmem_dma_memcpy` |
| `kmm_lock` (libmem.c) | kernel `mm`: kernel `sbrk`, kernel region table | `__kmalloc`, `__read_kernel_mem`, `__write_kernel_mem`, `libmem_dma_memcpy` |
| MEMPHY lock (M2) | frame free lists and RAM bytes | inside `MEMPHY_*` |
| DMA table lock (M5) | DMA request table | inside `do_dma` / `dma_wait_pid` / `dma_wait_range` |

Lock order is `mmvm_lock` → `kmm_lock` → M2/M5 internal locks. Only `libmem_dma_memcpy` holds both of mine, and
it takes them in that order. The copy routines take one lock at a time (read side, release, write side), so they
cannot form a cycle. `dma_wait_range` is called inside `__read`/`__write`, so it can wait while `mmvm_lock` (or
`kmm_lock`) is held. That cannot deadlock, because the DMA engine thread never takes either lock, and it only
happens when the CPU touches bytes that a transfer is still copying. While it lasts, memory instructions on other
CPUs wait for the lock.

---

## 2. Results

### 2.1 Standalone tests (`tests/m4/test_m4.c`)

These tests use the real M4 code with M2's `mm-vm.c`/`mm-memphy.c`, a fake 4 KB page table and a fake DMA engine
(`do_dma` only queues; a wait performs the queued copies).
To run every group, uncomment all calls in `main()` and run `bash tests/m4/run_m4_tests.sh`.

| Group | What is checked | Result |
|---|---|---|
| T1 | table lists `0-sys_listsyscall`, `17-sys_memmap`; dispatch by number | pass |
| T2 | `sys_memmap`: INC grows the area, SWP copies a frame, IO read/write, bad PID and bad memop return -1 | pass |
| T3 | alloc/free bookkeeping, free-list reuse and merge, double free and bad IDs rejected | pass |
| T4 | write/read round trip, offset = size rejected, unknown region rejected | pass |
| T5 | swap-in through FIFO victim when RAM is full | pass |
| T6 | `find_victim_page` returns pages oldest first | pass |
| T7 | kmalloc + copy_from/to_user | copy logic passes; **3 end-to-end checks fail** in the test's fake page table (see §4, item 2) |
| T8 | dma_memcpy validation, page split, physical addresses passed to `do_dma`; returns before the copy is done, reading the source does not wait, reading the destination waits and sees the copied data | pass |
| T9 | `free_pcb_memph` returns every RAM/SWAP frame | pass |
| | **Total** | **112 / 115 pass** |

### 2.2 Syscall listing — `./os os_syscall_list` (program `sc1`: `syscall 0`)

```
	Loaded a process at input/proc/sc1, PID: 1 PRIO: 15
	CPU 0: Dispatched process  1
0-sys_listsyscall
17-sys_memmap
	CPU 0: Processed  1 has finished
```

### 2.3 Allocation state of the data segment — `./os os_1_singleCPU_mlq_paging`, process `m0s` (PID 2)

`m0s`: `alloc 300 0`, `alloc 100 1`, `free 0`, `alloc 100 2`, `write 102 1 20`, `write 1 2 1000`.

| Step | Instruction | Region table (VA ranges) | Free list | `sbrk` | Log |
|---|---|---|---|---:|---|
| 1 | `alloc 300 0` | rg0 = [0, 300) | empty | 300 | `Allocated region 0 with size 300, return status: 0` |
| 2 | `alloc 100 1` | rg0 = [0, 300), rg1 = [300, 400) | empty | 400 | `Allocated region 1 with size 100, return status: 0` |
| 3 | `free 0` | rg1 = [300, 400) | [0, 300) | 400 | `libfree:260` |
| 4 | `alloc 100 2` | rg1 = [300, 400), rg2 = [0, 100) | **[100, 300)** | 400 | `rg[100->300]`: reused from the free list, no syscall |
| 5 | `write 102 1 20` | VA 300 + 20 = 320, page 0 | | | `write region=1 offset=20 value=102` |
| 6 | `write 1 2 1000` | offset 1000 ≥ size 100 | | | **rejected** (returns -1; no write line, memory unchanged) |

(The free list prints `rg[0->0]` when empty: that is the zero-size placeholder node.)

Page 0 of PID 2 is `VA 0x0 -> PTE 0x80000000` (present, frame 0). In the same run, PID 7 runs `m1s`, which uses
the same virtual address 0, but its PTE is `0x80000001` (frame 1). The same VA maps to different physical frames,
so the two processes are isolated.

The M3 counters show the cost of one byte access: after the write in step 5,
`lookup_walks=2 lookup_entry_reads=10`. `pg_getpage` walks the 5-level table twice, once to test the present bit
and once to read the frame number. That is 10 page-table reads plus one data access for one byte.

### 2.4 Kernel memory and DMA — `./os os_2_singleCPU_mlq_paging`, processes `m2s` (PID 2 and PID 4)

`m2s`: `alloc 300 0`, `alloc 100 1`, `free 0`, `kmalloc 200 2`, `dma_memcpy 1 2 0 4`, `copy_from_user 1 4 0 3`,
`kmalloc 200 4`, `copy_to_user 3 4 0 3`, `free 2`, `free 1`, `free 3`.

The CPU does not print the result of the copy/DMA instructions, so the return values below were captured with
gdb breakpoints on the unmodified binary.

| PID | Instruction | Return | Why |
|---:|---|---:|---|
| 2 | `kmalloc 200 2` | 0 | kernel rg2 = [0x200000, +200) |
| 2 | `dma_memcpy 1 2 0 4` | 0 | translated and queued as `src=0x12c dst=0x1000 len=4` (physical). The RTL engine finishes it: `IRQ ticket 64 pid 2: OK (4 bytes, 1 chunk(s), 18 cycles)` |
| 2 | `copy_from_user 1 4 0 3` | **-1** | kernel region 4 does not exist yet (allocated by the next instruction). Correctly refused |
| 2 | `kmalloc 200 4` | 0 | kernel rg4 |
| 2 | `copy_to_user 3 4 0 3` | **-1** | kernel region 3 was never allocated. Refused |
| 2 | `free 2` | **-1** | user region 2 does not exist (2 is a *kernel* region). A user `free` cannot release kernel memory |
| 2 | `free 1` | 0 | |
| 2 | `free 3` | **-1** | never allocated |
| 4 | `dma_memcpy 1 2 0 4` | 0 | queued as `src=0x212c dst=0x1190`. PID 4's user page is frame 2, a different frame from PID 2. `IRQ ticket 128 pid 4: OK` |
| 4 | `copy_from_user 1 4 0 3` | 0 | kernel rg4 exists now (allocated by PID 2), so the copy goes through. See §4 item 3 |

The `[DMA]` lines are printed by M5's engine. They show that the DMA engine receives **physical** addresses
produced by the M4 translation: `0x12c` = frame 0 + VA 300 for user region 1, and `0x1000` = kernel frame 1. At exit
the engine reports `2 request(s), 0 error(s), 8 bytes, 36 cycles`.

### 2.5 Asynchronous DMA — `DMA_CYCLE_DELAY_US=500 ./os test_m5_async`

Program `test_m5_dma` (M5's test): `alloc 300 0`, `alloc 300 1`, `write 65 0 0`, `write 66 0 255`,
`dma_memcpy 0 1 0 256`, six `calc`, `read 1 0 0`, `read 1 255 0`. `DMA_CYCLE_DELAY_US` slows the RTL model so
the overlap is visible.

```
Time slot   5
[DMA] pid 1: request accepted as ticket 64 (src=0x0 dst=0x12c len=256), CPU continues
[DMA] ticket 64 pid 1: start src=0x0 dst=0x12c len=256
Time slot   6        <- CPU keeps executing calc while the co-processor copies
...
Time slot  12
[DMA] CPU read at 0x12c waits: ticket 64 (pid 1) is still copying there
[DMA] IRQ ticket 64 pid 1: OK (256 bytes, 1 chunk(s), 522 cycles)
read region=1 offset=0 value=65
Time slot  13
read region=1 offset=255 value=66
```

* `DMA_MEMCPY` returns in slot 5, and the process runs six more instructions (slots 6–12) while the copy runs.
* The first `READ` of the destination is the first access that conflicts with the transfer, so only it waits
  (`dma_wait_range`), until the completion interrupt.
* The values read back (65 at offset 0, 66 at offset 255) are the bytes written to the source, copied by the RTL
  model at physical addresses `0x0 → 0x12c`.

---

## 3. Answers to the assignment questions

### Q1 (p. 9) — Advantages and disadvantages of a unified system-call interface

*"…using the unified system call interface for manipulating different system components, i.e. read/write/free for
files, memory and I/O devices…"*

**Advantages**

* **Small, stable interface.** A few generic verbs (open/read/write/close, or our single `memmap` with sub-ops)
  cover many kinds of objects. Our simulator needs only two table entries. Adding a memory operation means
  adding a `case` in `__sys_memmap`, not a new syscall number. User programs and libraries keep working.
* **One entry point for protection.** Every request passes the same gate: dispatch through `_syscall`, PID lookup,
  argument validation. In our design, all physical memory access in the system goes through `SYSMEM_IO_READ`/
  `SYSMEM_IO_WRITE`, so one place decides what a user operation can reach.
* **Portability and composability.** A program written against read/write works on a file, a pipe, a terminal or a
  device without change (POSIX, "everything is a file"). Tools can be chained (redirection, pipes). The storage
  behind an object can change without the caller noticing. In our simulator a `READ` gives the same result
  whether the page is in RAM or must first be swapped in from SWAP.
* **Uniform error convention.** Every call returns status in the same way (here 0 / -1; in POSIX -1 + `errno`), so
  callers use one error-handling pattern.

**Disadvantages**

* **Performance.** Every operation pays for the generic layer: trap, dispatch, argument marshalling, object lookup,
  and the user/kernel switch. Fine-grained generic operations multiply that cost. Measured in our OS:
  * one user byte `READ`/`WRITE` = 1 system call + 2 page walks of 5 levels = 10 page-table reads + 1 data access;
  * `copy_from_user` of *n* bytes = 2*n* system calls.
  A specialised bulk path (DMA, `mmap`, `sendfile`, vectored or batched I/O such as `io_uring`) does the same
  work with one request. Real kernels add such fast paths precisely because the unified path is too slow for bulk
  data.
* **Lowest common denominator.** Devices and memory have operations that do not fit read/write/free: configure a
  DMA channel, swap a frame, set a page permission. They end up in a catch-all (`ioctl`; in our case the `a1`
  sub-op of `memmap`). There the meaning of `a2`/`a3` depends on the sub-op: `a3` is a byte in `IO_WRITE`, a size
  in `INC_OP`, and a frame number in `SWP_OP`. The compiler cannot type-check this, and every handler must
  validate its own arguments.
* **Harder error handling.** One error space must cover very different failures: no free frame, address outside
  RAM, unknown PID, DMA hardware fault, partial transfer, interrupted call. With a single code the caller cannot
  tell them apart. In our implementation every failure of `memmap` is `-1`. M5's DMA layer needs its own richer
  codes (`DMA_ERR_RANGE`, `DMA_ERR_HW`, `DMA_ERR_NOENGINE`, …) for the same reason. Generic callers must also
  handle partial results (short reads, `EAGAIN`, `EINTR`), which a specialised interface could rule out.
* **Larger attack surface behind one door.** A generic entry point is reachable for every object type, so one
  missing check exposes everything. Example: `IO_READ`/`IO_WRITE` accept any physical address, so they must only be
  issued by the library after translation (§1.2).

**Balance between portability and efficiency.** The unified interface is the right *default*: portable,
easy to secure and easy to extend. Efficiency comes from a few specialised fast paths next to it. Our design does
both: `READ`/`WRITE` for simple portable access, `DMA_MEMCPY` for bulk transfer to the co-processor with physical
addresses, and `KMALLOC` + copy routines for kernel buffers. The dispatch table stays data-driven (`syscall.tbl`),
so the interface can grow without changing existing callers.

### Q2 (p. 11) — When a system call runs too long, how does the OS detect and handle it?

**Detection in a real kernel**

* **The timer interrupt keeps running in kernel mode.** Each tick charges time to the current task (system
  time) and lets the scheduler see that the task has used its slice.
* **Watchdogs.** For example, Linux's soft-lockup detector reports a CPU that stayed in kernel code without
  scheduling for about 20 s ("BUG: soft lockup"). The NMI hard-lockup detector catches a CPU with interrupts
  disabled. The hung-task detector warns about a task in uninterruptible sleep for more than 120 s. The RCU stall
  detector catches CPUs that never reach a quiescent state.
* **Per-call timeouts** set by the caller (`poll`/`select`/`futex` timeouts, socket timeouts, timed waits).
* **Resource limits.** `RLIMIT_CPU` counts system time too, and sends `SIGXCPU`/`SIGKILL`.

**Handling**

* **Do not hold the CPU.** A preemptible kernel can preempt the call at a safe point, and long loops call
  `cond_resched()`. A call that waits for a device *sleeps* instead of spinning, so other processes run.
* **Make it interruptible.** A signal wakes a sleeping call, which returns `-EINTR` or is restarted
  (`SA_RESTART`). A *killable* sleep at least lets `SIGKILL` end the process.
* **Bound the wait.** A timeout returns `-ETIMEDOUT`/`-EAGAIN` to the caller instead of blocking forever.
* **Make the call asynchronous.** Start the work (DMA, async I/O, a work queue), return at once, and report
  completion with an interrupt or event.
* **Last resort.** The watchdog prints a stack trace, kills the task, or panics and reboots
  (`softlockup_panic`).

**In our Simple OS**

A system call runs inside `run()` on the CPU thread, as one instruction in one time slot. The timer only advances
when *every* CPU has called `next_slot()` (`timer.c`). A system call that takes too long therefore freezes the
clock for the whole machine, and a call that never returns hangs the simulator. We measured this on an earlier
build (`main` at `1ad9f85`), where the DMA engine thread was not started yet and `DMA_MEMCPY` still waited for
completion (`os_2_singleCPU_mlq_paging`, wall-clock timestamps added by a pipe):

```
   0.00s (+ 0.00s) [DMA] pid 2: request accepted as ticket 64 (src=0x12c dst=0x1000 len=4), CPU continues
   5.03s (+ 5.03s) Time slot  18
   5.03s (+ 0.00s) [DMA] pid 4: request accepted as ticket 65 (src=0x212c dst=0x1190 len=4), CPU continues
  10.06s (+ 5.03s) Time slot  47
```

How we handle it now:

1. **Bounded loops.** Every size is checked against the region length *before* the loop starts, so a copy or DMA
   request cannot loop past its region.
2. **Bounded waits.** Every DMA wait (`dma_wait_pid`, `dma_wait_range`) sleeps in 100 ms timed waits and gives up
   after about 5 s with no engine progress (`DMA_ERR_NOENGINE`). The instruction then fails with -1 instead of
   hanging. This is the 5.03 s gap above: the engine was not running, and each call was detected and ended by the
   timeout. With the engine running (current `main`) the same run takes 0.01 s.
3. **Do not wait at all if possible.** `DMA_MEMCPY` is now asynchronous (§2.5): it returns as soon as the request is
   queued, and a later instruction waits only if it touches bytes that are still being copied. The long operation
   runs on the co-processor instead of inside the system call.

What a full solution would add (it needs scheduler support from M1):

* a watchdog in the timer thread that records when each CPU started its slot, warns when a CPU has not called
  `next_slot()` within a limit, and marks the process;
* when an access must wait for DMA, put the process in a WAITING state on a wait queue and give the CPU to another
  process, and let the DMA completion callback (`dma_done_callback`, the "IRQ") move it back to the ready queue.
  Today the CPU thread itself sleeps in `dma_wait_range`.

### Q3 (p. 25) — What happens without synchronization? Example from the kernel memory operations

Several CPU threads run `run()` at the same time and share kernel state: the kernel `mm` (kernel `sbrk` and
kernel region table), MEMPHY frame lists, the running list used for PID lookup, and the DMA request table.

**Experiment.** `tests/m4/run_race_demo.sh` starts 4 CPU threads that call `libkmem_malloc(64)` at the same moment,
2000 times. It builds `libmem.c` twice: as is, and with its mutexes compiled out. Everything else is the real
code from `main`.

```
== libmem.c (lock)
2000 rounds x 4 CPUs x kmalloc(64): 0 rounds with overlapping kernel regions, 0 rounds with wrong kernel sbrk (expected vm_start + 256)
== libmem.c (nolock)
round 2: pid 1 kernel region [2097152,2097216) overlaps pid 4 [2097152,2097216)
round 3: pid 1 kernel region [2097152,2097216) overlaps pid 4 [2097152,2097216)
round 4: pid 1 kernel region [2097152,2097216) overlaps pid 2 [2097152,2097216)
2000 rounds x 4 CPUs x kmalloc(64): 1701 rounds with overlapping kernel regions, 1732 rounds with wrong kernel sbrk (expected vm_start + 256)
```

(The exact counts vary between runs; the locked build is always 0.)

**What goes wrong.** `__kmalloc` reads `old_sbrk`, grows the area, then records `[old_sbrk, old_sbrk + size)`.
Without `kmm_lock` this interleaving is possible:

```
CPU0: old = sbrk (0x200000)
CPU1: old = sbrk (0x200000)          <- reads before CPU0 updates
CPU0: sbrk = 0x200040, region = [0x200000, 0x200040)
CPU1: sbrk = 0x200040, region = [0x200000, 0x200040)   <- same bytes, one update lost
```

Consequences in the OS:

* **Two processes share one kernel buffer.** In about 85 % of rounds, two processes received the same kernel
  bytes. After `copy_from_user`, one process's data overwrites the other's, and `copy_to_user` returns another
  process's data. That breaks the user/kernel isolation the kernel is supposed to provide.
* **Lost updates.** The kernel `sbrk` ends lower than the memory actually handed out, so later allocations reuse
  memory that is still in use.
* **The same failure exists in user memory.** Without `mmvm_lock`, two CPUs can edit a free list at once: one
  node is unlinked twice, or freed while another CPU still walks it. The result is a lost region, a double
  allocation, or a crash on freed memory. Without M2's MEMPHY lock, the same free frame can be given to two pages.
* **DMA.** The co-processor writes RAM while CPUs keep running. Without coordination, a CPU could read a destination
  before the copy is done (stale data), or overwrite a source while it is being read (corrupt copy). This is why
  every byte access calls `dma_wait_range` first, and why `os.c` waits for a finished process's DMA
  (`dma_wait_pid`) before its memory is released.

**What we do.** Section 1.5: one lock per shared structure (`mmvm_lock`, `kmm_lock`, plus M2/M5's own locks). There
is a fixed lock order (`mmvm_lock` → `kmm_lock` → M2/M5), so there is no lock-order deadlock. A CPU waits for the
co-processor only when it touches bytes a transfer still owns.

### Q4 (p. 26, §3.3) — PID passing and allocation state

* PID passing: §1.2. Every handler receives `(krnl, pid, regs)` and looks the PID up in the kernel's running list.
  A finished or unknown PID gets -1.
* Allocation state of the data segment: §2.3 (user heap, free list reuse) and §2.4 (kernel heap).

---

## 4. Known limitations and open items

| # | Issue | Effect seen | Owner / fix |
|---|---|---|---|
| 1 | `pg_getpage` can pick a victim frame for swap-out while a DMA transfer still uses it | the swapped-out copy could miss bytes the engine has not written yet. Not seen in the test configs, which have enough RAM that the swap path does not run | M4: skip frames for which M5's `dma_frame_busy()` is true in `find_victim_page` |
| 2 | `vm_map_ram()` has no `mm` argument. On `main`, M3 routes any range inside the kernel heap (`0x200000…`) to `krnl->mm`, so kmalloc pages land in the kernel page table (the full-OS copy in §2.4 works). The fake page table in `tests/m4/test_m4.c` still maps every range into the caller's table, starting the kernel heap at 0 | standalone T7: 3/115 checks fail. Test-harness issue only, not the OS | M4: update the fake `vm_map_ram` in `test_m4.c` to follow M3's rule |
| 3 | The kernel region table is global: region IDs in `krnl->mm->symrgtbl` are shared by all processes | PID 4 copied into kernel region 4 allocated by PID 2 (§2.4); a second `kmalloc` with the same ID overwrites the entry | M4: key kernel regions by (PID, ID) or keep one kernel table per process |
| 4 | Unknown syscall numbers (`syscall 101` in `sc2`, `syscall 440` in `sc3`) go to `__sys_ni_syscall`, which returns 0 | an unsupported call looks successful | M4: return -1 from `__sys_ni_syscall` |
| 5 | `find_running_proc()` reads `running_list` without the scheduler's `queue_lock` (static in `sched.c`) | possible stale read while a CPU enqueues or purges | M1: export a locked lookup by PID from `sched.c` |
| 6 | `copy_from_user`/`copy_to_user` copy byte by byte and stop at the first bad byte | an over-long copy writes the valid prefix before failing | M4: check both full ranges first, then copy |
| 7 | `os_syscall`/`os_sc` configs have 2048 bytes of RAM, less than one 4 KB MM64 page | `alloc 100 1` in `sc2` fails with -1 | config/M2: document, or use a larger RAM in those configs |

---

## 5. How to reproduce

```bash
make clean && make os
./os os_syscall_list                       # §2.2
./os os_1_singleCPU_mlq_paging             # §2.3 (process m0s, PID 2)
./os os_2_singleCPU_mlq_paging             # §2.4
DMA_CYCLE_DELAY_US=500 ./os test_m5_async  # §2.5 asynchronous DMA
bash tests/m4/run_m4_tests.sh              # §2.1 (uncomment the groups in main() to run all)
bash tests/m4/run_race_demo.sh             # Q3 race experiment
```
