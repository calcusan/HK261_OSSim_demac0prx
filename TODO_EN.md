# M3 implementation and integration TODO

**4 December 2026 · `M3-VMM-MLP-MMU-implimentation` · starter `8168633` · working tree based on `4aaf9e5`**

The M3 implementation keeps the starter's public function signatures, `mm_struct` layout, and RAM mapping sequence. Small helpers support table traversal and rollback. Live integration still depends on the loader, physical frame allocator, VMAs, syscalls, and the Verilator build.

## Completed M3 work

| Area | Implemented behavior |
| --- | --- |
| Address geometry | Fixed `PAGING64_ADDR_OFFST` to extract bits 11–0. `get_pd_from_address()` extracts the five indices and rejects missing output pointers. `get_pd_from_pagenum()` also checks that the page number fits before shifting. The walker and range mappers require canonical 57-bit byte addresses. Bits 63–57 repeat bit 56. The page-number convention is the unsigned canonical VA shifted right by 12. The index helpers still extract fields independently of that policy. [Masks](../include/mm64.h#L43), [Index and address checks](../src/mm64.c#L69) |
| Range comparisons | `OVERLAP` and `INCLUDE` use half-open ranges `[start, end)`. `OVERLAP` requires nonempty ranges. `INCLUDE(a_start, a_end, b_start, b_end)` checks whether A contains B and allows an empty B at either endpoint. Both reject reversed endpoints. [Range checks](../include/mm.h#L100) |
| Address-space initialization | `init_mm()` accepts fresh `mm` storage and an optional PCB. It creates a zeroed 512-entry PGD and puts the starter's zero-length free-region node on VMA0. It frees any partial allocations on failure. `os-mm.h` loads the configuration before selecting `addr_t` and the struct layout. [Initializer](src/mm64.c#L569) · [Shared types](include/os-mm.h#L11) |
| Five-level walk and raw PTE access | `walk_to_pte()` uses the selected `mm` and follows PGD → P4D → PUD → PMD → PT. `pte_get_entry()` reads the complete stored PTE or returns zero when lookup fails or there is no slot. `pte_set_entry()` reuses existing tables and attaches a new branch only after allocating every missing table. A zero write clears the leaf without allocating tables or returning a physical frame. [Walker](../src/mm64.c#L156), [PTE access](../src/mm64.c#L228) |
| Resident and swapped PTEs | `init_pte()` keeps the starter's no-op when `pre == 0`. When enabled, it encodes a resident or swapped entry. Resident entries use present and optional dirty bits and accept FPNs `0..8191`. Swapped entries use the swapped bit with present clear, a 5-bit device field, and a 21-bit slot field. `pte_set_fpn()` and `pte_set_swap()` store the encoded value through `pte_set_entry()`. [Codec](src/mm64.c#L25) |
| Map a supplied frame list | `vmap_page_range()` uses a positive page count and an aligned byte start, and maps into `caller->mm`. The caller owns the list. The function rejects occupied PTEs, short lists, unencodable frames, and invalid ranges. Failure undoes that call’s PTE writes and frees the tables it created. Success fills `ret_rg->rg_start` and `ret_rg->rg_end`, preserving the caller’s VMA ID and next link. [Range mapper](../src/mm64.c#L352) |
| RAM acquisition and root choice | `vm_map_ram()` calls `alloc_pages_range()` and then `vmap_page_range()`, as in the starter. `vm_map_kernel()` selects `caller->krnl->mm`. Both validate the range before allocating, return `0` on success, and return `(addr_t)-1` on failure. The direct allocator uses the starter's `(addr_t)-3000` for frame exhaustion when rollback succeeds. Rollback tries to return each acquired frame through `MEMPHY_put_freefp()` and frees the temporary list. MEMPHY retains responsibility for frames it cannot return. [Frame allocation](src/mm64.c#L403) · [RAM mapping](src/mm64.c#L495) |
| Swap I/O | `__swap_cp_page()` validates both frame bounds and follows the starter's loop, reading and writing one byte at a time. It returns `-1` on the first I/O error. The caller must keep a partially written destination unpublished. [Swap copy](src/mm64.c#L540) |
| Diagnostics and list helpers | `print_pgtbl()` visits only allocated branches and prints nonzero entries as canonical page VAs and raw PTEs. It accepts a half-open byte range and the existing full-dump call `(0, (addr_t)-1)`. Region and page-number helpers now handle invalid arguments and allocation failure. [List helpers](../src/mm64.c#L599), [Dump](../src/mm64.c#L741) |

## Verification on the current working tree

All four isolated suites passed with GCC on Ubuntu in WSL, both with `-Wall -Wextra -Werror` and with AddressSanitizer plus UndefinedBehaviorSanitizer. A separate smoke test linked M3 against the M2 worktree's MEMPHY implementation. A two-page request on a one-frame device rolled back, and a subsequent one-page request mapped frame 0 successfully. [Tests](tests/m3/)

| Suite | Coverage |
| --- | --- |
| `test_ranges` | Adjacent, overlapping, contained, empty, and reversed ranges, high endpoints, and single argument evaluation. |
| `test_walk_to_pte` | 4096-byte page boundaries, all five indices, overflow, missing links, root selection, and 64-bit PTE readback. |
| `test_init_mm` | Initialization and injected allocation failures, write/readback, branch reuse, zero clearing, FPN limits, dirty encoding, and range rollback across a PT boundary. |
| `test_m3_mapping` | Mock frame acquisition, exhaustion and release failures, partial rollback, separate process and kernel roots, swap encoding and copy failures, sparse dumps, list helpers, and MM64 include order. |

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
- [ ] **M1/M3/M4** Replace the flat MM64 cleanup with a sparse teardown that releases each mapped frame or swap slot once and frees the user tables at the right point. Coordinate any failed frame recovery with M2. The existing M4 cleanup indexes `pgd` as a flat array. [Current cleanup](src/libmem.c#L579)
- [ ] **M3/M4** Agree on the behavior of the reserved `SYSMEM_MAP_OP`, then implement it and propagate errors through the handler. `vmap_pgd_memset()` currently returns `-1` for this pending operation. [M3 entry](../src/mm64.c#L262), [Syscall switch](../src/sys_mem.c#L49)
- [ ] **M2/M3/M4** Connect swap selection and commit with I/O errors handled. Ensure the live caller holds both frames during copying and handles a failed release. The existing M2 wrapper discards the page-copy result. [Swap wrapper](../src/mm-vm.c#L49)
- [ ] **M1/M2/M3/M4/M5** Provide the Verilator SDK, build in a POSIX checkout, and verify single-CPU mapping, multi-CPU behavior, and data readback. After CPU paging works, verify the actual DMA destination bytes and completion path. [Fixture matrix](m3/codex_context/05_INPUT_PROC_OUTPUT_TEST_MATRIX.md)

## Questions for integration

1. **M1/M3/M4 — Kernel root and PCB lifetime**

   Boot code calls `init_mm(os.mm, NULL)`, and M3 maps kernel pages through `krnl->mm->pgd`. Boot code still allocates `os.krnl_pgd` separately. [Kernel mapping](src/mm64.c#L484) · [Boot code](src/os.c#L149)

   Should MM64 drop the separate `os.krnl_pgd` field or keep it as an alias? Who tears down the user tables before `free(proc)` and the kernel tables at shutdown? How does a syscall retain a live PCB while another CPU may be exiting the process? [Process exit](src/os.c#L80) · [Syscall handler](src/sys_mem.c#L25)

2. **M1/M2/M3 — Frames pending release**

   M3 attempts each frame return during rollback and reports failure if a return fails. The M2 worktree tracks checked-out frames on the device's used list. [M3 rollback](src/mm64.c#L380)

   What should the caller do when the integrated MEMPHY rejects a frame return? Who investigates or recovers that frame during teardown, and which lock protects ownership while that happens? [MEMPHY release](src/mm-memphy.c#L186)

3. **M2/M3/M4 — Physical frame limit**

   The current PTE supports FPNs `0–8191`, giving 32 MiB of addressable RAM with 4 KiB frames. The 256 MiB configuration needs 16 FPN bits to use every frame. [PTE format](include/mm.h#L37) · [256 MiB configuration](input/os_0_mlq_paging#L2)

   Should M2 cap the usable RAM frames at 8192, or should M3 widen the FPN field and M4 update its decoding? Does the allocator need to distinguish exhausted frames from other provider failures? [MEMPHY allocation](src/mm-memphy.c#L154)

4. **M2/M3/M4 — Virtual address validation and access**

   M3 uses canonical 57-bit virtual addresses and `PGN = VA >> 12`. `pte_get_entry()` returns `0` for both invalid input and an unmapped page. [Canonical addresses](src/mm64.c#L103) · [PTE lookup](src/mm64.c#L228)

   Which VA ranges belong to user and kernel space, and which layer validates the address, selects the root, and checks permissions before lookup? Can all MM64 callers pass the full `addr_t` VA and PGN through that path? [Lookup caller](src/libmem.c#L220)

5. **M2/M3/M4 — Swap ownership and commit**

   The M3 copy helper reports I/O failure. The current swap wrapper discards its result. [Page copy](src/mm64.c#L500) · [Swap wrapper](src/mm-vm.c#L49)

   Who selects the swap device and slot, keeps both frames reserved through the copy, and releases a partially written destination if it fails? Who updates the PTE and FIFO after a successful copy, and which lock order protects these operations from concurrent lookup or teardown? [Page-fault path](src/libmem.c#L220)

6. **M1/M2/M3/M4 — VMA growth and `SYSMEM_MAP_OP`**

   `OVERLAP()` uses half-open ranges. `vm_map_ram()` maps a positive page count from a page-aligned VA within `[astart, aend)`. It returns `0` and fills `ret_rg` on success. On failure it returns `(addr_t)-1` and leaves `ret_rg` unchanged. [Range checks](include/mm.h#L110) · [RAM mapping](src/mm64.c#L441)

   Can we agree on byte-granular `sbrk` and `inc_sz`, with `vm_end` as the page-aligned end of the mapped area? The proposed flow has `inc_vma_limit()` validate the proposed bounds and commit the VMA after mapping, the syscall forward its status, and `__alloc()` publish the region and return its address after success. Should `SYSMEM_MAP_OP` request actual mapping, initialize metadata, or report an unsupported operation? [VMA validation and growth](src/mm-vm.c#L89) · [Syscall dispatch](src/sys_mem.c#L49) · [Region allocation](src/libmem.c#L103)

7. **M1/M4/M5 — Copy and DMA contract**

   The M5 testbench accepts one source, destination, and length per call. The OS copy and DMA wrappers are still stubs. [OS wrappers](src/libmem.c#L467) · [M5 entry point](src/dma_c_testbench.cpp#L136)

   Which region IDs and offset does each opcode accept? If a range spans noncontiguous physical frames, should M4 split it into multiple calls or should M5 accept descriptors? Who keeps the frames reserved if `FREE` runs during DMA, and who reports success or failure back to the simulated CPU? [Example instructions](input/proc/m2s#L5)
