# M2 STATUS: Virtual Memory Area + Physical RAM/SWAP

- Owner: M2 / Nguyễn Đức Phi Long / 2452689
- Branch: `feature/m2-vm-physical`
- Files owned: `src/mm-vm.c`, `src/mm-memphy.c`, `tests/m2/**`, `docs/m2/**`

## 1. Progress

| Item | File | State |
|---|---|---|
| `MEMPHY_format`, `init_memphy` (zero-size / sub-page / overflow safe) | mm-memphy.c | done, unit-tested |
| `MEMPHY_get_freefp`, `MEMPHY_put_freefp` (no double free) | mm-memphy.c | done, unit-tested |
| `MEMPHY_read/write` bounds checks, `seq_*` flag fix | mm-memphy.c | done, unit-tested |
| `MEMPHY_dump` (summary + at most 256 non-zero bytes) | mm-memphy.c | done |
| `get_vma_by_num` | mm-vm.c | done, unit-tested |
| `get_vm_area_node_at_brk` | mm-vm.c | done, unit-tested |
| `validate_overlap_vm_area` (+ internal per-mm helper) | mm-vm.c | done, unit-tested |
| `inc_vma_limit_mm` (process or kernel mm) and `inc_vma_limit` wrapper | mm-vm.c | done, unit-tested |
| `__mm_swap_page` (returns the copy result, NULL-safe) | mm-vm.c | done, unit-tested |
| Integration run on the real build (small RAM configs) | - | pending (section 3) |

## 2. Contract for other members

### Physical memory (`mm-memphy.c`)
- A device is one `struct memphy_struct`. Size 0 means "deactivated": it is valid,
  has no frames, every alloc/read/write on it just returns -1.
- `init_memphy` returns -1 (and leaves the device empty and safe) when the size is
  smaller than one page (2048 B RAM with 4 KB pages), larger than `INT_MAX`, or malloc fails.
- `MEMPHY_get_freefp(mp,&fpn)`: 0 + frame number, or -1 when no frame is left.
  The frame moves from `free_fp_list` to `used_fp_list`.
- `MEMPHY_put_freefp(mp,fpn)`: 0, or -1 if `fpn` is not currently allocated from this
  device (double free / never allocated / out of range). **Callers should check the result.**
- `MEMPHY_read/write(mp,addr,...)`: -1 when `addr >= maxsz` or the device has no storage.
- Frame lists, byte reads and writes, and the sequential cursor share one internal mutex.
- Open issue for M3: `memphy_struct.maxsz` is `int` (in `os-mm.h`), so devices over 2 GiB
  are rejected. The configs use 256 MiB, so this is fine for now.

### Virtual memory areas (`mm-vm.c`)
- Address ranges are half-open `[start, end)`; touching ranges do not overlap.
  `mm-vm.c` has its own overlap check and does not depend on the `OVERLAP` macro in `mm.h`.
- `vm_start..vm_end` is mapped (page granular); `vm_start..sbrk` is handed out (byte granular).
- `inc_vma_limit_mm(caller, mm, vmaid, inc_sz)`: `sbrk` moves by exactly `inc_sz`; pages are
  mapped only when the new break passes `vm_end`. M3's `vm_map_ram` maps user pages and
  `vm_map_kernel` maps kernel pages. `vm_end`/`sbrk` change
  only after the mapping succeeded. Returns 0, or -1 with the area unchanged.
  `inc_sz == 0` is a successful no-op (returns 0).
- The overlap check runs against the `mm` being grown (process or kernel).
- `inc_vma_limit(caller, vmaid, inc_sz)` = `inc_vma_limit_mm(caller, caller->mm, ...)`.
- It is called by `__alloc` while `mmvm_lock` is held, so `mm-vm.c` takes no lock of its own.

## 3. Tests

### Test ID: P1 - mm-memphy standalone
- Owner: M2 / Nguyễn Đức Phi Long / 2452689
- Commit tested: e0be9ff
- Environment: Windows 10/11, MSYS2 UCRT64, GCC 14.1.0
- Command: `gcc -std=gnu11 -Wall -Iinclude -pthread tests/m2/test_memphy.c src/mm-memphy.c -o test_memphy.exe && test_memphy.exe`
- Expected: 60 checks, 0 failed (frames unique, 4th alloc fails, double free rejected,
  bounds at `maxsz`/`maxsz+1` rejected, 0-byte / 2048-byte / 1-frame devices safe,
  4 threads x 20000 get/put keep the lists consistent)
- Observed: 60 checks, 0 failed -> PASS
- Result: [x] PASS [ ] FAIL

### Test ID: P2 - mm-vm standalone
- Owner: M2 / Nguyễn Đức Phi Long / 2452689
- Commit tested: e0be9ff
- Environment: Windows 10/11, MSYS2 UCRT64, GCC 14.1.0
- Command: `gcc -std=gnu11 -Wall -Iinclude -pthread tests/m2/test_mmvm.c src/mm-vm.c -o test_mmvm.exe && test_mmvm.exe`
- Expected: 70 checks, 0 failed (the user and kernel page mappers and swap copy are stubbed)
- Observed: 70 checks, 0 failed -> PASS
- Result: [x] PASS [ ] FAIL

### Test ID: T3-integration - small RAM configs
- Owner: M2 / Nguyễn Đức Phi Long / 2452689
- Commit tested: f3f22e9
- Environment: Ubuntu 26.04.1 LTS (VMware VM), GCC 15.2.0, Verilator 5.032
- Command (repo root, after `make`): `timeout 30 ./os os_1_mlq_paging_small_4K; echo $?` and the same with `os_1_mlq_paging_small_1K`
- Expected: exit code is not 124 (hang) or 139 (crash). For `_small_1K` stderr shows
  `init_memphy: size 2048 is smaller than one page (4096 bytes), no frame available`.
  Processes that cannot get memory fail cleanly.- Expected:
- Observed: `exit=0` from `os_1_mlq_paging_small_4K`; and `exit=1` from `os_1_mlq_paging_small_1K`
- Result: [x] PASS [ ] FAIL [ ] BLOCKED

## 4. Environment notes
- Unit tests: Windows 10/11, MSYS2 UCRT64, GCC 14.1.0 (native build is enough for P1/P2).
- Full build and `./os`: WSL2 Ubuntu (needs `make`, `g++`, `verilator`).
