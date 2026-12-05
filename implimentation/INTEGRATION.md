# Tích hợp OSSim

5 tháng 12 năm 2026 · Worktree M3 · Cấu hình `MLQ_SCHED`, `MM_PAGING`, `MM64`

## Snapshot và quyết định tích hợp

`origin/main` ở `e0be9ff`, có cùng tree với `b2ecc5b`, snapshot dùng để ghép với M3 `6c2f70f`. Chỉ M2 có cập nhật mới. Worktree M2 đã fast-forward thêm hai commit và đang sạch. M1, M4 và M5 đã khớp remote. Hai commit mới của M2 chưa nằm trong `origin/main`.

| Thư mục | Commit | Kết quả cập nhật |
| --- | --- | --- |
| M1 | `d84c1f5` | Đã khớp remote |
| M2 | `cc0e01c` | Fast-forward từ `8196887` qua `a893a68`. Thay đổi `src/mm-vm.c` và tài liệu M2, thêm test VMA. Code `mm-memphy.c` giữ nguyên giữa hai commit. |
| M4 | `b2ecc5b` | Đã khớp remote |
| M5 | `c9d54d3` | Đã khớp remote |

**Giữ `src/mm-vm.c` của worktree tích hợp.** M2 mới sửa lookup VMA khớp ID chính xác, kiểm tra overlap trên chính `mm` đang tăng, tách `sbrk` theo byte khỏi `vm_end` theo trang, chỉ công bố giới hạn mới khi map thành công và trả lại kết quả của `__swap_cp_page()`. Bản tích hợp đã có các hành vi cần thiết này. M2 vẫn gọi `vm_map_ram()` khi tăng kernel MM. Hàm đó map vào `caller->mm`, nên nếu thay nguyên file sẽ làm hỏng `KMALLOC`. Bản tích hợp dùng `vm_map_kernel()` cho kernel và `vm_map_ram()` cho user. Preview merge giữa `origin/main` và M2 cũng báo conflict trong `src/mm-vm.c`. [VMA M2](../../OSSim-M2/src/mm-vm.c#L216), [status M2](../../OSSim-M2/docs/m2/STATUS.md), [mapper tích hợp](../src/mm-vm.c#L153), [hai mapper M3](../src/mm64.c#L550)

Kiểm tra trong thư mục tạm với GCC. M2 qua **60/60 MEMPHY** và **70/70 VMA**. Test VMA của M2 stub `vm_map_ram()`, nên kiểm tra được metadata của VMA nhưng không kiểm tra cây PTE thực. Harness tích hợp qua **132/132**. Khi thay riêng file VMA của M2, cùng harness báo `KMALLOC` trả `-1`, không có PTE kernel và assert dừng ở ca hai PID. Đây là lỗi tương thích mapper. [Stub M2](../../OSSim-M2/tests/m2/test_mmvm.c#L36), [ca kernel trên MM64 thật](../tests/m4/test_m4.c#L315)

## Đã giải quyết

| Phần | Trạng thái trong bản tích hợp |
| --- | --- |
| **M1 · MLQ, loader và shutdown** | CPU rảnh đi qua kiểm tra hoàn thành loader. Parser nhận syscall 1–4 operand. Scheduler công bố PCB theo CPU chạy, gỡ PCB trước khi thu hồi và kiểm tra PID ngay ở dispatcher. [Loader](../src/loader.c#L174), [scheduler](../src/sched.c#L154), [dispatcher](../src/syscall.c#L40) |
| **M2/M3 · VMA, MEMPHY và MM64** | Frame 4 KiB, cây 5 tầng, 512 entry mỗi bảng và PGN kiểu `addr_t`. VMA user/kernel tăng vào đúng cây. Kiểm tra overlap theo khoảng nửa mở và truyền lỗi copy SWAP. Bản tích hợp đồng bộ byte I/O của CPU và DMA. [VMA](../src/mm-vm.c#L111), [MEMPHY](../src/mm-memphy.c#L66), [dịch PGN](../src/libmem.c#L416) |
| **M1/M3/M4 · Root kernel, PID và thoát tiến trình** | `os.mm->pgd` sở hữu cây kernel dùng chung. `os.krnl_pgd` là alias. Kernel region ID nằm riêng trong PCB từng PID. `KMALLOC`, COPY và DMA tra ID của tiến trình gọi. Khi PID thoát, OS chờ DMA rồi đưa khoảng byte kernel vào free list và hủy user MM. Kernel MM thu hồi backing của heap khi tắt OS. [PCB](../include/common.h#L118), [cấp và trả vùng](../src/libmem.c#L634), [thoát tiến trình](../src/os.c#L74), [hủy bảng trang](../src/mm64.c#L719) |
| **M4/M5 · DMA và bus** | Worker chạy RTL Verilator thật. CPU dịch VA sang địa chỉ byte vật lý, chia request tại biên trang, DMA ghi vào RAM của simulator và OS dừng worker trước khi giải phóng thiết bị. Hai fixture giảng viên chạy `m2s` hai lần, mỗi fixture đã có bốn `KMALLOC` và hai DMA thành công sau khi tách kernel ID theo PID. [Fixture một CPU](../input/os_2_singleCPU_mlq_paging#L4), [fixture nhiều CPU](../input/os_2_mlq_paging#L3), [DMA tích hợp](../src/libmem.c#L766) |

## Chưa giải quyết trong phạm vi core

| Ưu tiên | Vấn đề còn lại | Phạm vi tối thiểu |
| --- | --- | --- |
| **M4/M5 · Async ở CPU mô phỏng** | Engine M5 nhận request bất đồng bộ, nhưng opcode `DMA_MEMCPY` gọi `dma_wait_pid()` trước khi trở về CPU. Đề `3.2` yêu cầu tương tác bất đồng bộ và `3.4` dành điểm riêng cho phần này. | Dùng lại engine M5. Demo phải cho thấy CPU mô phỏng chạy việc khác trong lúc transfer chưa hoàn tất, đồng thời giữ việc chờ ở nơi cần dữ liệu hay thu hồi vùng. [Đường wait hiện tại](../src/libmem.c#L813), [vòng lặp CPU](../src/os.c#L138) |
| **M1/M4 · FREE và operand fixture** | `m2s` gọi `free 2` sau `KMALLOC` kernel ID 2, nhưng opcode hiện chỉ gọi đường FREE user. Fixture còn COPY tới kernel ID 4 trước khi cấp và COPY từ kernel ID 3 chưa cấp. Hai tiến trình cùng ID đã hoạt động. Các lỗi này tách biệt với cấp phát trùng ID. | Chốt cách FREE phân giải handle kernel của PID. Giữ fixture gốc làm bằng chứng cho các lệnh báo lỗi, và xác nhận với giảng viên nếu cần dùng chuỗi COPY mẫu này làm ca thành công. [Fixture m2s](../input/proc/m2s#L5), [dispatch FREE](../src/cpu.c#L109) |
| **M3/M4 · Liên tục vật lý của KMALLOC** | Đề trang 6 yêu cầu liên tục vật lý. Các vùng 200 byte trong fixture hiện tại nằm trong một trang. Với vùng nhiều trang, mapper kernel có thể lấy các frame rời nhau. DMA chia request theo trang nên vẫn có thể chuyển đúng byte, nhưng điều đó chưa chứng minh `KMALLOC` bảo đảm liên tục vật lý. | Giữ VMA 0 và một kernel heap. Nếu chấm `KMALLOC` đối với vùng qua trang, chỉ bổ sung cơ chế lấy dãy frame liên tục cho kernel allocation. [Cấp từng frame](../src/mm64.c#L451), [KMALLOC](../src/libmem.c#L634) |
| **M1/M4 · READ và memmap** | READ paging hiện in trace và chưa lưu byte vào thanh ghi đích như đề trang 6. `p0s` dùng đích 20 dù PCB có 10 thanh ghi. Handler công khai syscall 17 chỉ nhận INC, trong khi manual trang 9 còn liệt kê MAP, SWAP và I/O. Các fixture syscall dùng 2048 byte RAM nên bị từ chối ở boot MM64. | Chốt cách xử lý thanh ghi đích không hợp lệ trong fixture. Xác nhận các op syscall 17 dùng trong demo và giữ kiểm tra PID/phân quyền. ID 101/440 ở các ví dụ hiện không có handler riêng. [READ](../src/cpu.c#L116), [fixture p0s](../input/proc/p0s#L8), [memmap](../src/sys_mem.c#L23), [bảng syscall](../src/syscall.tbl#L15) |
| **M3 · Số liệu báo cáo** | Đề `3.2` yêu cầu thống kê số lần truy cập bộ nhớ và dung lượng bảng trang nhiều tầng. Dump hiện in địa chỉ/PTE và chưa tổng hợp các số liệu này. | Thêm hoặc thu thập hai số liệu cho demo core. Báo cáo cần giải thích chi phí của bảng thưa, minh họa dịch địa chỉ và có Gantt cho MLQ. [Dump hiện tại](../src/mm64.c#L889) |

**Giới hạn core.** Đề `3.2` để giảng viên quyết định có yêu cầu page replacement hay không. Hiện mapper trả lỗi có kiểm soát khi hết frame, còn page-in xử lý PTE đã swap. Giữ giới hạn 8192 frame (32 MiB RAM ở 4 KiB) theo PTE FPN 13 bit của đề. Bản tích hợp báo khi cấu hình yêu cầu lớn hơn. Khác biệt `inc_sz == 0` giữa M2 và bản tích hợp chưa ảnh hưởng ALLOC/KMALLOC của fixture core. [VMA M2](../../OSSim-M2/src/mm-vm.c#L229), [VMA tích hợp](../src/mm-vm.c#L118), [giới hạn RAM](../src/os.c#L323)

## Deadlock và bằng chứng kiểm tra

- **Chưa tái hiện deadlock trong các fixture core đã chạy.** DMA hiện chờ hoàn tất và có thể làm chậm tick mô phỏng. Scheduler và libmem nhả khóa trước khi chờ, worker chạy độc lập. Lỗi `KMALLOC` khi thay VMA của M2 là lỗi chọn sai cây PTE và dừng bởi assert trong harness.
- **Đợt rà soát M2:** M2 MEMPHY 60/60, M2 VMA 70/70 và harness tích hợp 132/132. Thử thay VMA chỉ thực hiện trong thư mục tạm. Worktree tích hợp giữ mapper hiện tại.
- **Lần chạy RTL trước đó:** Hai fixture DMA của giảng viên đều hoàn tất bốn `KMALLOC` và hai DMA. Ca hai PID cùng ID 2 đọc lại đúng byte riêng `65` và `66` với DMA thật. Verilator 5.020, bộ M5 RTL và hai lượt OS dưới ASan/UBSan đã chạy qua ở các phiên xác minh trước. [Suite M4](../tests/m4/test_m4.c), [suite RTL M5](../tests/m5/run_m5_tests.sh)
