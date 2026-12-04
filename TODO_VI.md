# TODO M3 · triển khai MM64 và tích hợp

| Thông tin | Giá trị |
| --- | --- |
| Cập nhật | 04-12-2026 (Asia/Saigon) |
| Nhánh và phiên bản gốc | `M3-VMM-MLP-MMU-implimentation` · mã bài tập `8168633` · working tree dựa trên `4aaf9e5` |
| Trạng thái | Giai đoạn 1 · M3 đã qua kiểm thử độc lập · build OS còn vướng phụ thuộc Verilator |
| Phạm vi | `src/mm64.c`, `include/mm.h`, `include/mm64.h`, `include/os-mm.h` và bốn ca `tests/m3/` |
| Tài liệu liên quan | [Bản tiếng Anh](TODO_EN.md) |

## Phần M3 đã triển khai

| Thành phần | Hành vi hiện tại và giới hạn |
| --- | --- |
| Cấu hình và hình học | `os-mm.h` nạp `os-cfg.h` trước khi chọn `addr_t` và layout `mm_struct`, kể cả khi được include đầu tiên như trong `sys_mem.c`. MM64 dùng `uint64_t`, trang 4096 byte, offset bit 11–0 và năm chỉ số 9 bit. `get_pd_from_address()` tách bit. `get_pd_from_pagenum()` kiểm tra tràn khi chuyển PGN thành địa chỉ byte. Walk PTE và ánh xạ dải yêu cầu VA canonical 57 bit, với bit 63–57 lặp bit 56. PGN ở đường walk là `VA >> 12` trên VA đã canonical. [Kiểu địa chỉ](../include/os-mm.h#L14) · [Mask offset](../include/mm64.h#L56) · [Tách chỉ số](../src/mm64.c#L69) · [Kiểm tra canonical](../src/mm64.c#L103) · [Walk](../src/mm64.c#L156) |
| Root và bảng thưa | `init_mm()` tạo PGD rỗng 512 mục, VMA0 và node vùng trống độ dài 0 theo mã bài tập. Hàm giải phóng các phần đã cấp nếu có lỗi. Cấu trúc `mm_struct` giữ nguyên như bản gốc. Walk chỉ đọc không cấp phát, còn setter chỉ gắn nhánh mới khi đã cấp đủ các bảng. [Kiểu bảng](include/os-mm.h#L101) · [Khởi tạo](src/mm64.c#L569) |
| PTE | `pte_get_entry()` đọc PTE qua `mm` chỉ định và trả `0` khi thiếu mục hoặc đầu vào sai. `pte_set_entry()` ghi giá trị thô. Ghi `0` xóa mục mà không cấp nhánh mới. `init_pte()` giữ hành vi của mã bài tập khi `pre == 0`, tức giữ nguyên PTE. Khi được yêu cầu mã hóa, PTE RAM hỗ trợ FPN 0–8191 và cờ dirty. PTE swap đặt swapped, xóa present và kiểm tra độ rộng các trường. [Định dạng](include/mm.h#L23) · [Mã hóa](src/mm64.c#L25) |
| Khoảng và frame mượn | `INCLUDE()` và `OVERLAP()` dùng khoảng byte nửa mở `[start,end)`. `vmap_page_range()` ánh xạ dải căn trang vào `caller->mm` bằng các frame bên gọi cấp, từ chối PTE đã tồn tại và duy trì quyền sở hữu danh sách ở bên gọi. Thành công điền `rg_start/rg_end`. Khi thiếu frame, gặp trang đã map hoặc lỗi cấp nhánh, hàm hoàn tác PTE và bảng mới của lần gọi, giữ nguyên đầu ra vùng. Các helper danh sách kiểm tra đối số và lỗi cấp phát. [Kiểm tra khoảng](../include/mm.h#L103) · [Ánh xạ dải](../src/mm64.c#L292) · [Helper danh sách](../src/mm64.c#L599) |
| Cấp frame và chọn không gian | `vm_map_ram()` gọi `alloc_pages_range()` rồi `vmap_page_range()` theo luồng gốc. `vm_map_kernel()` chọn `caller->krnl->mm`. Cả hai kiểm tra dải trước khi cấp frame, trả `0` khi thành công và `(addr_t)-1` khi lỗi. Hàm cấp frame giữ mã `(addr_t)-3000` của bài tập khi hết frame và hoàn tác thành công. Khi hoàn tác, M3 thử trả từng frame bằng `MEMPHY_put_freefp()` rồi giải phóng danh sách tạm. MEMPHY quản lý các frame mà nó chưa trả được. [Cấp frame](src/mm64.c#L403) · [Ánh xạ RAM](src/mm64.c#L495) |
| Sao chép trang | `__swap_cp_page()` kiểm tra giới hạn hai frame rồi đọc và ghi từng byte theo vòng lặp gốc. Hàm trả `-1` ngay khi đọc hoặc ghi lỗi. Bên gọi phải giữ trang đích ngoài bảng trang nếu mới sao chép được một phần. [Sao chép trang](src/mm64.c#L540) |
| Dump và MAP_OP | `print_pgtbl()` chỉ đọc cây thưa đã cấp, lọc theo các trang giao khoảng byte `[start,end)`, in VA canonical và PTE thô theo thứ tự tăng dần. Cặp `(0, (addr_t)-1)` in toàn bộ kể cả trang cuối. `vmap_pgd_memset()` trả `-1` trong khi `SYSMEM_MAP_OP` chưa có hợp đồng tác vụ. Handler hiện vẫn bỏ qua kết quả này. [Dump](../src/mm64.c#L705) · [MAP_OP ở M3](../src/mm64.c#L262) · [Handler](../src/sys_mem.c#L49) |

## Kiểm thử đã chạy

**Môi trường** — Ubuntu trong WSL và GCC. Cả bốn ca độc lập đạt ở bản `-Wall -Wextra -Werror` và bản thêm AddressSanitizer và UndefinedBehaviorSanitizer. Một ca riêng ghép M3 với MEMPHY trên worktree M2. Yêu cầu hai trang trên thiết bị một frame đã hoàn tác đúng, rồi yêu cầu một trang map thành công vào frame 0.

| Ca | Kết quả | Phần đã quan sát |
| --- | --- | --- |
| `test_ranges` | Đạt cả hai bản | Khoảng tách rời, chạm biên, rỗng, bao chứa và đầu mút đảo ngược. [Nguồn](../tests/m3/test_ranges.c#L7) |
| `test_walk_to_pte` | Đạt cả hai bản | Hình học 4 KiB và năm cấp, giới hạn PGN, địa chỉ cao, địa chỉ không canonical, thiếu liên kết, ô rỗng và tra cứu qua root chỉ định không cấp phát. [Nguồn](../tests/m3/test_walk_to_pte.c#L36) |
| `test_init_mm` | Đạt cả hai bản | Root riêng của tiến trình và kernel, lỗi cấp VMA, PGD hoặc node vùng đầu tiên, ghi/xóa PTE, biên FPN và hoàn tác qua biên PT. [Nguồn](tests/m3/test_init_mm.c#L350) |
| `test_m3_mapping` | Đạt cả hai bản | Cấp frame, hết frame, lỗi trả frame, hoàn tác, chọn user/kernel root, mã hóa swap, lỗi I/O sao chép, dump và helper danh sách. [Nguồn](tests/m3/test_m3_mapping.c#L567) |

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

- [ ] Chốt teardown theo cây thưa, tuổi thọ root kernel và cách thu hồi frame đã map trước khi hủy `mm`. Phối hợp M2 xử lý frame trả lỗi. Thống nhất thứ tự lock cho vòng đời PCB, cây trang và thiết bị trước khi thử nhiều CPU. [Khởi tạo root](src/mm64.c#L569) · [Kết thúc PCB](src/os.c#L80)
- [ ] Chốt và kiểm chứng miền user/kernel, PGN canonical, chiều rộng FPN, chu trình resident ↔ swapped và ý nghĩa `SYSMEM_MAP_OP` trước khi nối hệ thống. Đối chiếu chữ ký dự phòng 32-bit và yêu cầu học phần trước khi lên kế hoạch kiểm tra chế độ đó. [Format PTE](../include/mm.h#L23) · [Canonical](../src/mm64.c#L103) · [MAP_OP](../src/mm64.c#L262) · [Nhánh 32-bit](../src/mm.c#L20)

### M4 · syscall, libmem và quyền truy cập

- [ ] Phối hợp M1 tra PID thành PCB sống trong `__sys_memmap()`, kiểm tra quyền, chọn root và chuyển lỗi `MAP/INC/SWP/I/O`. Bảo đảm `liballoc` chỉ đổi bảng vùng sau khi tăng VMA thành công. Xử lý trạng thái `-1` hiện tại của MAP_OP cho đến khi có hợp đồng thống nhất. [Handler](../src/sys_mem.c#L25) · [Liballoc](../src/libmem.c#L70)
- [ ] Dùng kiểu đủ rộng cho VA/PGN/FPN, tính số trang theo MM64, kiểm tra ID và offset, nối I/O byte và hoàn thành copy user/kernel. Thay dọn frame kiểu mảng PGD phẳng trước khi dùng teardown thật. Kiểm tra thao tác đọc/ghi `p0s` với vùng hợp lệ và từ chối ID 2, 3 chưa cấp. Kiểm tra phép ghi offset 1000 ngoài vùng 100 byte trong `m0s`. [Đọc/ghi](../src/libmem.c#L220) · [Dọn frame cũ](../src/libmem.c#L579) · [p0s](../input/proc/p0s#L6) · [m0s](../input/proc/m0s#L5)

### M5 · DMA và Verilator

- [ ] Khi có SDK phù hợp, build `make -j1 dma`, chạy testbench độc lập và kiểm chứng byte đích trong memory bank. Nối đường OS tới MEMRAM qua các đoạn vật lý đã dịch và giữ frame đến khi DMA kết thúc. Chuyển trạng thái hoàn tất hoặc lỗi tới M1/M4. Kiểm tra lại fixture `m2s` vì dùng vùng 4 trước `kmalloc` tương ứng và tham chiếu vùng 3 chưa cấp. [Build DMA](../Makefile#L94) · [Cầu nối DMA](../src/dma_c_testbench.cpp#L55) · [Callback](../src/sysbus.c#L149) · [m2s](../input/proc/m2s#L5)

Khi các điều kiện hoàn tất, chạy lại build OS, kiểm tra dispatch đơn CPU, fixture RAM đủ và thiếu, hai PCB dùng cùng VA với hai frame khác nhau và cùng kernel root, rồi mới thử nhiều CPU và DMA. `./os os_syscall_list` chỉ dùng làm smoke test dispatcher sau khi xử lý toán hạng còn thiếu ở `sc1`. `./os os_1_singleCPU_mlq_paging` và các ca RAM nhỏ cần kiểm tra giá trị byte, PTE và frame. Trace tham chiếu phục vụ đối chiếu hành vi. [Ma trận tích hợp](m3/codex_context/05_INPUT_PROC_OUTPUT_TEST_MATRIX.md) · [sc1](../input/proc/sc1#L2)

## Câu hỏi cần nhóm chốt khi tích hợp

1. **M1/M3/M4 — Root kernel và vòng đời PCB**

   Code khởi động gọi `init_mm(os.mm, NULL)`, và M3 ánh xạ trang kernel qua `krnl->mm->pgd`. Code khởi động vẫn cấp phát riêng `os.krnl_pgd`. [Ánh xạ kernel](src/mm64.c#L484) · [Khởi động](src/os.c#L149)

   Trong MM64, bỏ trường `os.krnl_pgd` hay giữ nó làm alias? Ai hủy cây bảng trang user trước `free(proc)` và cây kernel khi OS tắt? Syscall giữ PCB còn hiệu lực bằng cách nào nếu CPU khác đang kết thúc tiến trình? [Kết thúc tiến trình](src/os.c#L80) · [Xử lý syscall](src/sys_mem.c#L25)

2. **M1/M2/M3 — Frame chờ trả**

   M3 thử trả từng frame khi hoàn tác và báo lỗi nếu có lần trả thất bại. Bản M2 theo dõi các frame đã cấp trên danh sách used của thiết bị. [Hoàn tác trong M3](src/mm64.c#L380)

   Bên gọi xử lý thế nào khi MEMPHY từ chối trả frame? Ai kiểm tra hoặc thu hồi frame đó khi teardown, và lock nào bảo vệ quyền sở hữu trong lúc xử lý? [Trả frame trong MEMPHY](src/mm-memphy.c#L186)

3. **M2/M3/M4 — Giới hạn frame vật lý**

   PTE hiện mã hóa FPN `0–8191`, tương ứng 32 MiB RAM với frame 4 KiB. Cấu hình 256 MiB cần FPN 16 bit để dùng hết số frame. [Định dạng PTE](include/mm.h#L37) · [Cấu hình 256 MiB](input/os_0_mlq_paging#L2)

   M2 giới hạn RAM dùng được ở 8192 frame, hay M3 mở rộng trường FPN và M4 cập nhật phần giải mã? Bên cấp frame có cần phân biệt hết frame với các lỗi cấp phát khác không? [Cấp frame trong MEMPHY](src/mm-memphy.c#L154)

4. **M2/M3/M4 — Kiểm tra địa chỉ ảo và quyền truy cập**

   M3 dùng VA canonical 57 bit và `PGN = VA >> 12`. `pte_get_entry()` trả `0` cho cả đầu vào sai lẫn trang chưa map. [Địa chỉ canonical](src/mm64.c#L103) · [Tra PTE](src/mm64.c#L228)

   Dải VA nào dành cho user và kernel? Tầng nào kiểm tra địa chỉ, chọn root và xác thực quyền trước khi tra PTE? Các bên gọi MM64 đã truyền đủ độ rộng `addr_t` cho VA và PGN trên đường này chưa? [Bên gọi tra PTE](src/libmem.c#L220)

5. **M2/M3/M4 — Quyền sở hữu frame và cập nhật khi swap**

   Hàm sao chép của M3 báo lỗi I/O. Wrapper swap hiện bỏ qua kết quả đó. [Sao chép trang](src/mm64.c#L500) · [Wrapper swap](src/mm-vm.c#L49)

   Ai chọn thiết bị và slot swap, giữ cả hai frame trong lúc sao chép và thu hồi frame đích nếu ghi dở? Ai cập nhật PTE và FIFO sau khi sao chép thành công? Thứ tự lock nào bảo vệ các bước đó khi có tra cứu hoặc teardown đồng thời? [Xử lý page fault](src/libmem.c#L220)

6. **M1/M2/M3/M4 — Mở rộng VMA và `SYSMEM_MAP_OP`**

   `OVERLAP()` dùng khoảng nửa mở. `vm_map_ram()` map dải trang từ VA đã căn trang, với số trang dương và toàn bộ dải nằm trong `[astart, aend)`. Khi thành công, hàm trả `0` và điền `ret_rg`. Khi lỗi, hàm trả `(addr_t)-1` và giữ nguyên `ret_rg`. [Kiểm tra khoảng](include/mm.h#L110) · [Ánh xạ RAM](src/mm64.c#L441)

   Nhóm có chốt `sbrk` và `inc_sz` theo byte, còn `vm_end` là cận cuối vùng đã map và được căn trang không? Luồng đề xuất là `inc_vma_limit()` kiểm tra cận mới và cập nhật VMA sau khi map, syscall chuyển tiếp kết quả, rồi `__alloc()` ghi bảng vùng và trả địa chỉ khi thành công. `SYSMEM_MAP_OP` nên thực hiện ánh xạ, khởi tạo metadata hay trả lỗi thao tác chưa được hỗ trợ? [Kiểm tra và mở rộng VMA](src/mm-vm.c#L89) · [Điều phối syscall](src/sys_mem.c#L49) · [Cấp vùng](src/libmem.c#L103)

7. **M1/M4/M5 — Hợp đồng copy và DMA**

   Testbench M5 nhận một địa chỉ nguồn, một địa chỉ đích và một độ dài mỗi lần gọi. Các wrapper copy và DMA phía OS vẫn là stub. [Wrapper phía OS](src/libmem.c#L467) · [Hàm DMA của M5](src/dma_c_testbench.cpp#L136)

   Mỗi opcode nhận ID vùng nào và offset áp cho đầu nào? Nếu dải địa chỉ trải qua nhiều frame vật lý không liền nhau, M4 tách thành nhiều lần gọi hay M5 nhận danh sách descriptor? Ai giữ frame nếu có `FREE` trong lúc DMA, và ai báo thành công hoặc lỗi về CPU mô phỏng? [Lệnh mẫu](input/proc/m2s#L5)
