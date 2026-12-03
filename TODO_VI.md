# TODO M3 · triển khai MM64 và tích hợp

| Thông tin | Giá trị |
| --- | --- |
| Cập nhật | 03-12-2026 (Asia/Saigon) |
| Nhánh và phiên bản gốc | `main` · `81686337c033604ced425800bbb566a22d840b5a` |
| Trạng thái | Giai đoạn 1 · M3 đã qua kiểm thử độc lập · build OS còn vướng phụ thuộc Verilator |
| Phạm vi | `src/mm64.c`, `include/mm.h`, `include/mm64.h`, `include/os-mm.h` và bốn ca `tests/m3/` |
| Tài liệu liên quan | [Bản tiếng Anh](../context_EN/TODO.md) · [Bàn giao M3](m3/codex_context/09_SESSION_HANDOFF.md) · [Hợp đồng tích hợp Giai đoạn 0](m3/codex_context/06_API_DEPENDENCIES_AND_INTEGRATION_RISKS.md) |

## Phần M3 đã triển khai

| Thành phần | Hành vi hiện tại và giới hạn |
| --- | --- |
| Cấu hình và hình học | `os-mm.h` nạp `os-cfg.h` trước khi chọn `addr_t` và layout `mm_struct`, kể cả khi được include đầu tiên như trong `sys_mem.c`. MM64 dùng `uint64_t`, trang 4096 byte, offset bit 11–0 và năm chỉ số 9 bit. `get_pd_from_address()` tách bit. `get_pd_from_pagenum()` kiểm tra tràn khi chuyển PGN thành địa chỉ byte. Walk PTE và ánh xạ dải yêu cầu VA canonical 57 bit, với bit 63–57 lặp bit 56. PGN ở đường walk là `VA >> 12` trên VA đã canonical. [Kiểu địa chỉ](../include/os-mm.h#L14) · [Mask offset](../include/mm64.h#L56) · [Tách chỉ số](../src/mm64.c#L69) · [Kiểm tra canonical](../src/mm64.c#L103) · [Walk](../src/mm64.c#L156) |
| Root và bảng thưa | `init_mm()` nhận vùng lưu trữ do bên gọi cấp, chấp nhận `caller == NULL` cho kernel và tạo PGD rỗng 512 mục cùng VMA0. Lỗi cấp phát để lại `mm` rỗng. Walk chỉ đọc không cấp phát. Setter chỉ gắn nhánh mới khi đã cấp và nối đủ các bảng còn thiếu. Bốn trường con trỏ cấp dưới của `mm_struct` được khởi tạo `NULL`. Các liên kết của cây xuất phát từ `mm->pgd`. [Kiểu bảng](../include/os-mm.h#L101) · [Cấp nhánh](../src/mm64.c#L119) · [Khởi tạo](../src/mm64.c#L532) |
| PTE | `pte_get_entry()` đọc giá trị qua `mm` chỉ định và trả `0` khi thiếu mục hoặc đầu vào không hợp lệ. `pte_set_entry()` ghi giá trị thô, trả `-1` khi walk hoặc cấp phát thất bại. Ghi `0` xóa mục và tránh cấp nhánh mới. PTE RAM đặt present, chấp nhận FPN 0–8191 và có thể đặt dirty qua `init_pte()`. `pte_set_fpn()` cài PTE RAM sạch. PTE swap đặt swapped, xóa present và dirty, kiểm tra swap type 5 bit và offset 21 bit. `pte_set_swap()` chọn `caller->mm`. [Định dạng](../include/mm.h#L23) · [Mã hóa](../src/mm64.c#L25) · [Các API PTE](../src/mm64.c#L195) |
| Khoảng và frame mượn | `INCLUDE()` và `OVERLAP()` dùng khoảng byte nửa mở `[start,end)`. `vmap_page_range()` ánh xạ dải căn trang vào `caller->mm` bằng các frame bên gọi cấp, từ chối PTE đã tồn tại và duy trì quyền sở hữu danh sách ở bên gọi. Thành công điền `rg_start/rg_end`. Khi thiếu frame, gặp trang đã map hoặc lỗi cấp nhánh, hàm hoàn tác PTE và bảng mới của lần gọi, giữ nguyên đầu ra vùng. Các helper danh sách kiểm tra đối số và lỗi cấp phát. [Kiểm tra khoảng](../include/mm.h#L103) · [Ánh xạ dải](../src/mm64.c#L292) · [Helper danh sách](../src/mm64.c#L599) |
| Cấp frame và chọn không gian | `alloc_pages_range()` dùng `MEMPHY_get_freefp()` và chuyển danh sách frame cho bên gọi khi thành công. `vm_map_ram()` chọn `caller->mm` và `vm_map_kernel()` chọn `caller->krnl->mm`. Hai đường kiểm tra ranh giới trước khi xin frame và trả `(addr_t)-1` khi lỗi. Hoàn tác gọi `MEMPHY_put_freefp()`. Node bị từ chối nằm ở `mm->pending_ram_frames` và được thử trả lại trước lần cấp tiếp theo của `mm` đó. Provider RAM thật và thu hồi lúc kết thúc tiến trình chờ tích hợp. [Trả frame](../src/mm64.c#L361) · [Cấp frame](../src/mm64.c#L377) · [Chọn root](../src/mm64.c#L475) · [Frame chờ trả](../include/os-mm.h#L125) |
| Sao chép trang | `__swap_cp_page()` kiểm tra thiết bị và FPN, đọc nguyên trang 4 KiB vào bộ đệm rồi mới ghi. Lỗi đọc giữ nguyên trang đích. Lỗi ghi trả `-1` và có thể để trang đích đã thay đổi một phần. Đường swap tích hợp vẫn cần quyết định cách giữ bản hợp lệ và thời điểm đổi PTE. [Sao chép trang](../src/mm64.c#L500) |
| Dump và MAP_OP | `print_pgtbl()` chỉ đọc cây thưa đã cấp, lọc theo các trang giao khoảng byte `[start,end)`, in VA canonical và PTE thô theo thứ tự tăng dần. Cặp `(0, (addr_t)-1)` in toàn bộ kể cả trang cuối. `vmap_pgd_memset()` trả `-1` trong khi `SYSMEM_MAP_OP` chưa có hợp đồng tác vụ. Handler hiện vẫn bỏ qua kết quả này. [Dump](../src/mm64.c#L705) · [MAP_OP ở M3](../src/mm64.c#L262) · [Handler](../src/sys_mem.c#L49) |

## Kiểm thử đã chạy

**Môi trường** — Ubuntu trong WSL, GCC 13.3.0. Cả bốn ca đạt ở bản `-Wall -Wextra -Werror` và bản thêm AddressSanitizer và UndefinedBehaviorSanitizer. Hai ca khởi tạo và ánh xạ dùng GNU ld `--wrap=malloc,--wrap=free` để ép lỗi cấp phát và kiểm tra hoàn tác. Các ca chạy độc lập, dùng bộ giả lập MEMPHY khi cần.

| Ca | Kết quả | Phần đã quan sát |
| --- | --- | --- |
| `test_ranges` | Đạt cả hai bản | Khoảng tách rời, chạm biên, rỗng, bao chứa và đầu mút đảo ngược. [Nguồn](../tests/m3/test_ranges.c#L7) |
| `test_walk_to_pte` | Đạt cả hai bản | Hình học 4 KiB và năm cấp, giới hạn PGN, địa chỉ cao, địa chỉ không canonical, thiếu liên kết, ô rỗng và tra cứu qua root chỉ định không cấp phát. [Nguồn](../tests/m3/test_walk_to_pte.c#L36) |
| `test_init_mm` | Đạt cả hai bản | Root riêng của tiến trình và kernel, lỗi cấp PGD/VMA, ghi/xóa PTE, giữ các bit cao, frame 0 và biên 13 bit, lỗi cấp từng bảng con, dải vượt biên PT và hoàn tác. [Nguồn](../tests/m3/test_init_mm.c#L342) |
| `test_m3_mapping` | Đạt cả hai bản | Cấp frame, hoàn tác, thử trả frame chờ, chọn user/kernel root, từ chối VA sai canonical trước khi cấp frame, mã hóa swap, lỗi I/O sao chép, dump và helper danh sách. [Nguồn](../tests/m3/test_m3_mapping.c#L572) |

Chạy lại từ thư mục gốc của kho trong Bash trên WSL. Các tệp thực thi nằm trong thư mục tạm.

```bash
set -e
m3_out=$(mktemp -d)
m3_flags=(-std=gnu11 -Iinclude -Wall -Wextra -Werror -g)
for m3_variant in strict sanitized; do
  m3_extra=()
  if [[ "$m3_variant" == sanitized ]]; then
    m3_extra=(-fsanitize=address,undefined -fno-omit-frame-pointer -no-pie)
  fi
  gcc "${m3_flags[@]}" "${m3_extra[@]}" tests/m3/test_ranges.c \
    -o "$m3_out/test_ranges"
  gcc "${m3_flags[@]}" "${m3_extra[@]}" tests/m3/test_walk_to_pte.c \
    -o "$m3_out/test_walk_to_pte"
  gcc "${m3_flags[@]}" "${m3_extra[@]}" src/mm64.c tests/m3/test_init_mm.c \
    -Wl,--wrap=malloc,--wrap=free -o "$m3_out/test_init_mm"
  gcc "${m3_flags[@]}" "${m3_extra[@]}" src/mm64.c tests/m3/test_m3_mapping.c \
    -Wl,--wrap=malloc,--wrap=free -o "$m3_out/test_m3_mapping"
  "$m3_out/test_ranges"
  "$m3_out/test_walk_to_pte"
  "$m3_out/test_init_mm"
  "$m3_out/test_m3_mapping"
done
```

**Build toàn bộ OS đã thử** — `make -j1 os` chạy trong bản sao tạm chuẩn hóa LF trên WSL. Bước sinh syscall hoàn tất, các đối tượng C của OS đến `src/sys_listsyscall.c` đã biên dịch. Lệnh dừng với mã 2 khi biên dịch `src/Vdma_top.cpp` do thiếu `verilated.h`. `which verilator` trả mã 1. Chưa liên kết được `os` hay chạy runtime hoặc fixture OS. Đích `dma`, testbench và chế độ legacy 32-bit chưa được kiểm thử. [Sinh bảng syscall](../Makefile#L102) · [Build OS](../Makefile#L109) · [Header Verilator](../include/Vdma_top.h#L11)

## Việc còn lại theo người phụ trách

### M1 · build, lập lịch và vòng đời

- [ ] Chuẩn bị WSL/Linux có GNU make, GCC/G++, pthread, công cụ shell POSIX và SDK Verilator phù hợp snapshot. Kiểm tra `$(VERILATOR_ROOT)/include` có `verilated.h`, `vltstd/svdpi.h` và bốn nguồn `verilated.cpp`, `verilated_dpi.cpp`, `verilated_vcd_c.cpp`, `verilated_threads.cpp`. Chạy lại `make -j1 os` trong bản sao LF tính cả thay đổi M3. Đích `syscalltbl.lst` ghi vào `src/syscalltbl.lst`, nên dùng build tuần tự cho đến khi có phụ thuộc trực tiếp cho `syscall.o`. [Cờ build](../Makefile#L25) · [Runtime](../Makefile#L59) · [Rule syscall](../Makefile#L102)
- [ ] Hoàn thành hàng đợi và `get_mlq_proc()`, nhả mutex trên mọi đường, xử lý `done` khi CPU rỗng và xác minh từng tiến trình cấu hình được dispatch rồi kết thúc. Xử lý mặc định toán hạng syscall và trạng thái lỗi từ `run()`. [Hàng đợi](../src/queue.c#L12) · [MLQ](../src/sched.c#L59) · [CPU](../src/os.c#L64) · [Loader](../src/loader.c#L100)
- [ ] Kiểm tra kết quả `init_mm()` trước khi enqueue. Phối hợp chọn kernel root chính thức, xử lý các trường root trùng, gọi teardown và bảo đảm PCB còn sống trong lúc syscall giữ tham chiếu. [Root lúc boot](../src/os.c#L148) · [Khởi tạo tiến trình](../src/os.c#L176) · [Kết thúc PCB](../src/os.c#L80)

### M2 · VMA và MEMPHY

- [ ] Hoàn thiện `MEMPHY_get_freefp()` để ghi FPN và cập nhật head trước khi giải phóng node. Xử lý thiết bị 0 hoặc 1 frame, giới hạn byte và hợp đồng lỗi của `MEMPHY_put_freefp()`. Kiểm chứng frame đã trả có thể cấp lại đúng một lần. Với trang 4 KiB, cấu hình `small_1K` thực tế có 2048 B và không đủ một frame, còn `small_4K` có đúng một frame. [Format](../src/mm-memphy.c#L126) · [Cấp frame](../src/mm-memphy.c#L154) · [Trả frame](../src/mm-memphy.c#L186) · [2048 B](../input/os_1_mlq_paging_small_1K#L2) · [4096 B](../input/os_1_mlq_paging_small_4K#L2)
- [ ] Nối `inc_vma_limit()` với `vm_map_ram()`, kiểm tra phạm vi VMA đề xuất, căn trang, chỉ cập nhật `vm_end`/`sbrk` khi map thành công và chuyển lỗi lên M4. Chuyển tiếp lỗi I/O từ `__mm_swap_page()`. [Swap từ VMA](../src/mm-vm.c#L49) · [Kiểm tra chồng lấn](../src/mm-vm.c#L89) · [Mở rộng VMA](../src/mm-vm.c#L131)

### M3 · bảng trang và hợp đồng

- [ ] Chốt teardown theo cây thưa, tuổi thọ root kernel, cách thu hồi frame đã map và `pending_ram_frames` trước khi hủy `mm`. Thống nhất thứ tự lock cho vòng đời PCB, cây trang và thiết bị trước khi thử nhiều CPU. [Khởi tạo root](../src/mm64.c#L532) · [Frame chờ](../src/mm64.c#L361) · [Kết thúc PCB](../src/os.c#L80)
- [ ] Chốt và kiểm chứng miền user/kernel, PGN canonical, chiều rộng FPN, chu trình resident ↔ swapped và ý nghĩa `SYSMEM_MAP_OP` trước khi nối hệ thống. Đối chiếu chữ ký dự phòng 32-bit và yêu cầu học phần trước khi lên kế hoạch kiểm tra chế độ đó. [Format PTE](../include/mm.h#L23) · [Canonical](../src/mm64.c#L103) · [MAP_OP](../src/mm64.c#L262) · [Nhánh 32-bit](../src/mm.c#L20)

### M4 · syscall, libmem và quyền truy cập

- [ ] Phối hợp M1 tra PID thành PCB sống trong `__sys_memmap()`, kiểm tra quyền, chọn root và chuyển lỗi `MAP/INC/SWP/I/O`. Bảo đảm `liballoc` chỉ đổi bảng vùng sau khi tăng VMA thành công. Xử lý trạng thái `-1` hiện tại của MAP_OP cho đến khi có hợp đồng thống nhất. [Handler](../src/sys_mem.c#L25) · [Liballoc](../src/libmem.c#L70)
- [ ] Dùng kiểu đủ rộng cho VA/PGN/FPN, tính số trang theo MM64, kiểm tra ID và offset, nối I/O byte và hoàn thành copy user/kernel. Thay dọn frame kiểu mảng PGD phẳng trước khi dùng teardown thật. Kiểm tra thao tác đọc/ghi `p0s` với vùng hợp lệ và từ chối ID 2, 3 chưa cấp. Kiểm tra phép ghi offset 1000 ngoài vùng 100 byte trong `m0s`. [Đọc/ghi](../src/libmem.c#L220) · [Dọn frame cũ](../src/libmem.c#L579) · [p0s](../input/proc/p0s#L6) · [m0s](../input/proc/m0s#L5)

### M5 · DMA và Verilator

- [ ] Khi có SDK phù hợp, build `make -j1 dma`, chạy testbench độc lập và kiểm chứng byte đích trong memory bank. Nối đường OS tới MEMRAM qua các đoạn vật lý đã dịch và giữ frame đến khi DMA kết thúc. Chuyển trạng thái hoàn tất hoặc lỗi tới M1/M4. Kiểm tra lại fixture `m2s` vì dùng vùng 4 trước `kmalloc` tương ứng và tham chiếu vùng 3 chưa cấp. [Build DMA](../Makefile#L94) · [Cầu nối DMA](../src/dma_c_testbench.cpp#L55) · [Callback](../src/sysbus.c#L149) · [m2s](../input/proc/m2s#L5)

Khi các điều kiện hoàn tất, chạy lại build OS, kiểm tra dispatch đơn CPU, fixture RAM đủ và thiếu, hai PCB dùng cùng VA với hai frame khác nhau và cùng kernel root, rồi mới thử nhiều CPU và DMA. `./os os_syscall_list` chỉ dùng làm smoke test dispatcher sau khi xử lý toán hạng còn thiếu ở `sc1`. `./os os_1_singleCPU_mlq_paging` và các ca RAM nhỏ cần kiểm tra giá trị byte, PTE và frame. Trace tham chiếu phục vụ đối chiếu hành vi. [Ma trận tích hợp](m3/codex_context/05_INPUT_PROC_OUTPUT_TEST_MATRIX.md) · [sc1](../input/proc/sc1#L2)

## Câu hỏi cần nhóm chốt

1. **M1 + M3 + M4** — `os.mm->pgd` là root kernel chính thức hay vẫn duy trì `os.krnl_pgd` làm alias? Ai khởi tạo và hủy kernel root, ai hủy cây user trước `free(proc)`, và syscall giữ PCB sống bằng cách nào khi CPU khác đang kết thúc tiến trình? [Khởi động](../src/os.c#L149) · [Kết thúc](../src/os.c#L80) · [Cấu trúc kernel](../include/common.h#L131)
2. **M1 + M2 + M3** — Khi `MEMPHY_put_freefp()` liên tục thất bại và `mm` không còn yêu cầu cấp frame nào, ai thu hồi `pending_ram_frames`? Lúc teardown, có chuyển danh sách lỗi sang owner thiết bị không, và lock nào bảo đảm mỗi frame thuộc đúng một danh sách? [Thử trả frame](../src/mm64.c#L361) · [MEMPHY](../src/mm-memphy.c#L154)
3. **M2 + M3 + M4** — Có giữ FPN 13 bit, tức 8192 frame hoặc 32 MiB địa chỉ RAM có thể mã hóa, hay mở định dạng PTE? `os_0_mlq_paging` khai báo 256 MiB. M2 giới hạn FPN ở biên nào và có phân biệt lỗi thiếu frame với lỗi provider không? [FPN](../include/mm.h#L37) · [Cấu hình 256 MiB](../input/os_0_mlq_paging#L2)
4. **M2 + M3 + M4** — Các tầng nhận VA canonical 57 bit và `PGN = VA >> 12` thống nhất không? Miền VA user/kernel cụ thể ra sao, ai kiểm tra quyền, và caller phân biệt đầu vào sai với mục chưa map ở tầng nào nếu `pte_get_entry()` trả `0`? [Canonical](../src/mm64.c#L103) · [Getter](../src/mm64.c#L228) · [Lookup từ libmem](../src/libmem.c#L220)
5. **M2 + M3 + M4** — Ai giữ frame nguồn và đích trong từng bước swap, ai bỏ frame đích bị ghi dở, khi nào cập nhật PTE và FIFO, và thứ tự lock nào bảo vệ lookup lẫn teardown khi nhiều CPU chạy? [Sao chép trang](../src/mm64.c#L500) · [Đường fault](../src/libmem.c#L220)
6. **M1 + M2 + M3 + M4** — `SYSMEM_MAP_OP` ánh xạ dải vào frame thực, khởi tạo metadata, hay cần loại khỏi dispatcher? API syscall nào báo lỗi? Ở nhánh INC, ai commit `sbrk`, `vm_end`, bảng vùng và địa chỉ trả về sau khi mapping thành công? [MAP_OP hiện tại](../src/mm64.c#L262) · [Dispatcher](../src/sys_mem.c#L49) · [Cấp vùng](../src/libmem.c#L89)
7. **M1 + M4 + M5** — Mỗi opcode copy/DMA nhận cặp ID vùng nào, offset áp cho nguồn hay đích, và M5 nhận một dải vật lý hay nhiều descriptor? Ai giữ frame trong lúc DMA và báo kết quả cho CPU mô phỏng, kể cả khi có `FREE`? [Wrapper](../src/libmem.c#L460) · [M5 DMA](../src/dma_c_testbench.cpp#L136) · [m2s](../input/proc/m2s#L5)
