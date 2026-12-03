# M3 implementation and integration TODO

**3 December 2026 · `main` · base `81686337c033604ced425800bbb566a22d840b5a`**

The M3 paging implementation and its isolated tests are in the working tree. Live integration still depends on the loader, physical frame allocator, VMAs, syscalls, and the Verilator build. The Phase 0 documents describe the starter revision. This file records the current behavior. [Earlier handoff](m3/codex_context/09_SESSION_HANDOFF.md)

## Completed M3 work

| Area | Implemented behavior |
| --- | --- |
| Address geometry | Fixed `PAGING64_ADDR_OFFST` to extract bits 11–0. `get_pd_from_address()` extracts the five indices and rejects missing output pointers. `get_pd_from_pagenum()` also checks that the page number fits before shifting. The walker and range mappers require canonical 57-bit byte addresses. Bits 63–57 repeat bit 56. The page-number convention is the unsigned canonical VA shifted right by 12. The index helpers still extract fields independently of that policy. [Masks](../include/mm64.h#L43), [Index and address checks](../src/mm64.c#L69) |
| Range comparisons | `OVERLAP` and `INCLUDE` use half-open ranges `[start, end)`. `OVERLAP` requires nonempty ranges. `INCLUDE(a_start, a_end, b_start, b_end)` checks whether A contains B and allows an empty B at either endpoint. Both reject reversed endpoints. [Range checks](../include/mm.h#L100) |
| Address-space initialization | `init_mm()` accepts fresh `mm` storage and an optional PCB. It creates a zeroed 512-entry PGD and an empty VMA0 linked to the owning `mm`. List heads, region metadata, and lower-level roots start empty. If either allocation fails, it releases anything already allocated. `os-mm.h` loads the configuration before selecting `addr_t` and the struct layout. [Initializer](../src/mm64.c#L532), [Shared types](../include/os-mm.h#L11) |
| Five-level walk and raw PTE access | `walk_to_pte()` uses the selected `mm` and follows PGD → P4D → PUD → PMD → PT. `pte_get_entry()` reads the complete stored PTE or returns zero when lookup fails or there is no slot. `pte_set_entry()` reuses existing tables and attaches a new branch only after allocating every missing table. A zero write clears the leaf without allocating tables or returning a physical frame. [Walker](../src/mm64.c#L156), [PTE access](../src/mm64.c#L228) |
| Resident and swapped PTEs | `init_pte()` encodes an empty, resident, or swapped entry. Resident entries use present and optional dirty bits and accept FPNs `0..8191`. Swapped entries use the swapped bit with present clear, a 5-bit device field, and a 21-bit slot field. Before using a swapped PTE, the integrating layer must verify the device and slot. `pte_set_fpn()` and `pte_set_swap()` store the encoded value through `pte_set_entry()`. [Codec](../src/mm64.c#L25), [Setters](../src/mm64.c#L195) |
| Map a supplied frame list | `vmap_page_range()` uses a positive page count and an aligned byte start, and maps into `caller->mm`. The caller owns the list. The function rejects occupied PTEs, short lists, unencodable frames, and invalid ranges. Failure undoes that call’s PTE writes and frees the tables it created. Success fills `ret_rg->rg_start` and `ret_rg->rg_end`, preserving the caller’s VMA ID and next link. [Range mapper](../src/mm64.c#L352) |
| RAM acquisition and root choice | `alloc_pages_range()` acquires frames in order through `MEMPHY_get_freefp()`. `vm_map_ram()` selects the process root and `vm_map_kernel()` selects `caller->krnl->mm`. Both require the mapped range to fit in the proposed VMA range `[astart, aend)` and return `0` on success or `(addr_t)-1` on failure. The direct allocator returns the frame list to its caller on success. The two map functions free their temporary frame nodes after committing the PTEs. A failed `MEMPHY_put_freefp()` leaves a node on `mm->pending_ram_frames`, and the next allocation retries pending returns against the same RAM device before acquiring more frames. [RAM allocation](../src/mm64.c#L430), [Root selection](../src/mm64.c#L475) |
| Swap I/O | `__swap_cp_page()` checks that source and destination each hold a full 4 KiB frame. It reads the whole source into a buffer before writing. It propagates I/O errors. If a write fails partway through, the caller must keep that destination unpublished. The copy helper leaves PTE and frame ownership transitions to its caller. [Swap copy](../src/mm64.c#L500) |
| Diagnostics and list helpers | `print_pgtbl()` visits only allocated branches and prints nonzero entries as canonical page VAs and raw PTEs. It accepts a half-open byte range and the existing full-dump call `(0, (addr_t)-1)`. Region and page-number helpers now handle invalid arguments and allocation failure. [List helpers](../src/mm64.c#L599), [Dump](../src/mm64.c#L741) |

## Verification on the current working tree

All four suites passed with GCC 13.3.0 on Ubuntu in WSL, both with `-Wall -Wextra -Werror` and with AddressSanitizer plus UndefinedBehaviorSanitizer. The last run included canonical-address rejection before frame acquisition and rejection of noncanonical PTE lookups. [Tests](../tests/m3/)

| Suite | Coverage |
| --- | --- |
| `test_ranges` | Adjacent, overlapping, contained, empty, and reversed ranges, high endpoints, and single argument evaluation. |
| `test_walk_to_pte` | 4096-byte page boundaries, all five indices, overflow, missing links, root selection, and 64-bit PTE readback. |
| `test_init_mm` | Initialization and injected allocation failures, write/readback, branch reuse, zero clearing, FPN limits, dirty encoding, and range rollback across a PT boundary. |
| `test_m3_mapping` | Mock frame acquisition, rejection before allocation, partial rollback, retry of failed releases, separate process and kernel roots, swap encoding/copy failures, sparse dumps, list helpers, and MM64 include order. |

Build the isolated tests from the repository root in WSL. The two tests that link `src/mm64.c` separately wrap `malloc` and `free` to inject allocation failures. The walker test includes the implementation to inspect the private walker.

```sh
out=$(mktemp -d)
gcc -std=gnu11 -Iinclude -Wall -Wextra -Werror -g tests/m3/test_ranges.c -o "$out/test_ranges"
gcc -std=gnu11 -Iinclude -Wall -Wextra -Werror -g tests/m3/test_walk_to_pte.c -o "$out/test_walk_to_pte"
for name in test_init_mm test_m3_mapping; do
  gcc -std=gnu11 -Iinclude -Wall -Wextra -Werror -g src/mm64.c "tests/m3/$name.c" \
    -Wl,--wrap=malloc,--wrap=free -o "$out/$name" || exit 1
done
for name in test_ranges test_walk_to_pte test_init_mm test_m3_mapping; do
  "$out/$name" || exit 1
done
```

For the sanitizer check, add `-fsanitize=address,undefined -fno-omit-frame-pointer -no-pie` to each build command.

`make -j1 os` in an LF scratch copy compiled the C simulator sources through `src/sys_listsyscall.c`. It exited with status `2` when the first generated RTL C++ file could not include `verilated.h`. The Verilator executable probe also failed. Full simulator runtime fixtures remain unrun. [Build rules](../Makefile#L101)

## Remaining integration TODO

- [ ] **M1** Handle `init_mm()` failure, publish one authoritative kernel root, and wire process and kernel teardown after the scheduler can run the smoke fixtures.
- [ ] **M2** Complete the physical frame provider. In this checkout `MEMPHY_get_freefp()` can return success without setting the FPN or unlinking the head. `MEMPHY_put_freefp()` allocates a node without checking failure. Confirm frame ownership before using the live mapper. [Frame provider](../src/mm-memphy.c#L154)
- [ ] **M2/M3/M4** Connect VMA growth to `vm_map_ram()` using byte endpoints and a page count. Compare proposed bounds in `validate_overlap_vm_area()`. Commit `sbrk`, `vm_end`, and the region ID only after the mapping result has reached the allocation path. [VMA validator](../src/mm-vm.c#L89), [M4 allocation](../src/libmem.c#L70)
- [ ] **M1/M3/M4** Replace the flat MM64 cleanup with a sparse teardown that releases each mapped frame or swap slot once, drains pending RAM releases, and frees the user tables at the right point. The existing M4 cleanup indexes `pgd` as a flat array. [Current cleanup](../src/libmem.c#L579)
- [ ] **M3/M4** Agree on the behavior of the reserved `SYSMEM_MAP_OP`, then implement it and propagate errors through the handler. `vmap_pgd_memset()` currently returns `-1` for this pending operation. [M3 entry](../src/mm64.c#L262), [Syscall switch](../src/sys_mem.c#L49)
- [ ] **M2/M3/M4** Connect swap selection and commit with I/O errors handled. Ensure the live caller holds both frames during copying and handles a failed release. The existing M2 wrapper discards the page-copy result. [Swap wrapper](../src/mm-vm.c#L49)
- [ ] **M1/M2/M3/M4/M5** Provide the Verilator SDK, build in a POSIX checkout, and verify single-CPU mapping, multi-CPU behavior, and data readback. After CPU paging works, verify the actual DMA destination bytes and completion path. [Fixture matrix](m3/codex_context/05_INPUT_PROC_OUTPUT_TEST_MATRIX.md)

## Questions to answer together

1. **M1/M3/M4 — Root and lifetime.** Is `krnl->mm->pgd` the sole kernel root? How should the loader retire or alias the separate `krnl_pgd` allocation, and who tears down user tables before a PCB is freed? [Loader](../src/os.c#L149)
2. **M2/M3/M4 — Range growth.** Can we standardize on byte-granular `sbrk`, page-aligned `vm_end`, and `inc_sz` in bytes? Who checks the new bounds and who propagates the error before the caller publishes `symrgtbl`? What should `SYSMEM_MAP_OP` mean for an existing mapping?
3. **M2/M3/M4 — Frame release and retry.** Does a failed `MEMPHY_put_freefp()` guarantee the frame is still checked out from the same device? Who retries or drains `pending_ram_frames` if the owning `mm` never allocates again? Which lock protects the PTE, frame list, and `mm` lifetime through the whole operation?
4. **M2/M3/M4 — Frame and address limits.** Is FPN 0 available on every device? Are we limiting usable RAM to the current 13-bit FPN field, or extending the encoding for the 256 MiB fixtures? Can every 64-bit caller pass the canonical VA shifted right by 12 without narrowing or stripping its upper bits? [Physical fields](../include/mm.h#L35), [Fixture example](../input/os_1_mlq_paging#L1-L2)
5. **M2/M3/M4 — Swap commit.** Who owns the victim/FIFO list, the old and new frames, and the active swap device? At which point after a successful copy should the PTE switch, and where is a failed frame release tracked if the PTE has already changed?
6. **M1/M4/M5 — Authorization and DMA.** Which live PCB and which root does each user/kernel syscall select? Who holds mappings and frames while DMA is in flight, and how is completion reported before the frames can be freed?
