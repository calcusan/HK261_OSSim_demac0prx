# M2 STATUS: Virtual Memory Area + Physical RAM/SWAP

- Owner: M2 / <name> / <MSSV>
- Branch: `feature/m2-vm-physical`
- Files owned: `src/mm-vm.c`, `src/mm-memphy.c`, `tests/m2/**`, `docs/m2/**`

## 1. Progress

| Item | File | State |
|---|---|---|
| `MEMPHY_format`, `init_memphy` (zero-size / sub-page / overflow safe) | mm-memphy.c | done, unit-tested |
| `MEMPHY_get_freefp`, `MEMPHY_put_freefp` (no double free) | mm-memphy.c | done, unit-tested |
| `MEMPHY_read/write` bounds checks, `seq_*` flag fix | mm-memphy.c | done, unit-tested |
| `MEMPHY_dump` (summary + at most 256 non-zero bytes) | mm-memphy.c | done |
| `get_vma_by_num` | mm-vm.c | TODO |
| `get_vm_area_node_at_brk` | mm-vm.c | TODO |
| `validate_overlap_vm_area` | mm-vm.c | TODO (needs `OVERLAP` macro from M3) |
| `inc_vma_limit` | mm-vm.c | TODO (needs `vm_map_ram` from M3) |

## 2. Contract for other members (frame / byte API)

- A device is one `struct memphy_struct`. Size 0 means "deactivated": it is valid,
  has no frames, every alloc/read/write on it just returns -1.
- `init_memphy` returns -1 (and leaves the device empty and safe) when the size is
  smaller than one page (2048 B RAM with 4 KB pages), larger than `INT_MAX`, or malloc fails.
- `MEMPHY_get_freefp(mp,&fpn)`: 0 + frame number, or -1 when no frame is left.
  The frame moves from `free_fp_list` to `used_fp_list`.
- `MEMPHY_put_freefp(mp,fpn)`: 0, or -1 if `fpn` is not currently allocated from this
  device (double free / never allocated / out of range). **Callers should check the result.**
- `MEMPHY_read/write(mp,addr,...)`: -1 when `addr >= maxsz` or the device has no storage.
- Free-list operations are protected by one internal mutex. Byte read/write are not locked.
- Open issue for M3: `memphy_struct.maxsz` is `int` (in `os-mm.h`), so devices over 2 GiB
  are rejected. The configs use 256 MiB, so this is fine for now.

## 3. Tests

### Test ID: P1/T2/T3 - mm-memphy standalone
- Owner: M2 / <name> / <MSSV>
- Commit tested: <SHA>
- Environment: <Ubuntu ver>, GCC <ver>
- Command:
  `gcc -std=gnu11 -Wall -Iinclude -pthread tests/m2/test_memphy.c src/mm-memphy.c -o /tmp/test_memphy && /tmp/test_memphy`
- Expected: 60 checks, 0 failed (frames unique, 4th alloc fails, double free rejected,
  bounds at `maxsz`/`maxsz+1` rejected, 0-byte / 2048-byte / 1-frame devices safe,
  4 threads x 20000 get/put keep the lists consistent)
- Observed: <paste the last line of the output>
- Result: [ ] PASS [ ] FAIL [ ] BLOCKED

### Test ID: T3-integration - small RAM configs (after M1 merges a working `make os`)
- Command: `timeout 30s ./os os_1_mlq_paging_small_1K` and `..._small_4K`
- Expected: no crash, no hang, no out-of-range access. A clear "no frame" message is acceptable.
- Result: [ ] PASS [ ] FAIL [ ] BLOCKED

## 4. Environment notes
- Toolchain: <fill in> (Windows users: build and test inside WSL2 Ubuntu, not native Windows)

## 5. Dependencies / issues to open
- [ ] M3: implement `OVERLAP`/`INCLUDE` in `mm.h` (currently `(0)`), needed by `validate_overlap_vm_area`
- [ ] M3: agree alignment rule for `inc_vma_limit` (`PAGING64_PAGE_ALIGNSZ`) and the `vm_map_ram` contract
- [ ] M3/M4: swap and free paths must handle `MEMPHY_put_freefp` returning -1
- [ ] M1: `os.c` declares `mswp[]` uninitialized; `init_memphy` now zeroes it, but `os.c` should check the return value
