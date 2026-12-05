# STATUS — M5 (DMA co-processor)

Cập nhật: 05/12/2026.

## Đã bàn giao

- [x] API `do_dma` (0 = đã nhận, khớp `libmem.c` trên `main`) / `dma_submit` (ticket) / `dma_wait` / `dma_wait_pid` / `dma_poll` + mã lỗi (`include/dma.h`)
- [x] Engine bất đồng bộ cho thread co-processor (`dma_engine_run` / `dma_engine_stop`)
- [x] Bus nối chip với RAM thật của OS (`krnl->mram`, qua `MEMPHY_read/write`)
- [x] Chặn ghi tràn đuôi khi độ dài không chia hết cho 4; kiểm tra biên, chồng lấn, độ dài 0
- [x] Tự cắt transfer dài thành khúc 4096 byte
- [x] `./dma_testbench` kiểm tra đủ toàn bộ độ dài (không chỉ 8 byte đầu); có thêm `--selftest`
- [x] Pattern test chỉ ghi ở chế độ standalone, không ghi đè dữ liệu người dùng trong `./os`
- [x] `dma_wait_range()`: CPU chạy tiếp sau `dma_memcpy`, chỉ chờ khi chạm byte DMA đang chép (patch `libmem.c` gửi M4)
- [x] Chương trình demo `input/test_m5_async`, `input/test_m5_async_2cpu`
- [x] Contract + đoạn tích hợp cho M1/M4, yêu cầu cho M2/M3 (`docs/m5/API_CONTRACT.md`)

## Kết quả test

| ID | Test | Chip giả lập (máy phát triển) | Chip thật Verilator |
| --- | --- | --- | --- |
| D1 | `./dma_testbench 0x1000 0x2000 1024` | PASS | **PASS** (Verilator 5.020, `main` f3f22e9, 05/12) |
| D1b | Độ dài 6 byte | PASS | **PASS** (05/12) |
| D1c | 65536 byte, 16 khúc | PASS | **PASS** (05/12) |
| D1d | Ngoài biên bị từ chối | PASS | **PASS** (05/12) |
| S1 | `--selftest`: 15 kiểm tra (dữ liệu, đuôi, lỗi, async 2 pid, quy ước `do_dma`, ticket) | 15/15 PASS | **PASS** (05/12) |
| H1 | RAM `MEMPHY` thật của M2 (bản trên `main`, commit `8196887`), 4 thread CPU × 3 transfer, gửi trước khi engine chạy | PASS | **PASS** (05/12): 13 lần chép, 18064 byte, 36258 chu kỳ, 0 lỗi |
| — | ThreadSanitizer cho H1 (3 lần) và S1 | 0 race | — |
| — | Đối chứng: tắt chặn ghi tràn → S1/T2 phải FAIL | FAIL như mong đợi | — |
| H4 | `dma_wait_range`: chỉ chờ khi đọc đích / ghi nguồn đang chép | 6/6 PASS | _chưa chạy_ |
| A1 | `DMA_CYCLE_DELAY_US=500 ./os test_m5_async` (cần patch M1 + M4): DMA nhận ở slot 5, CPU chạy 6 lệnh `calc` (slot 6–11), `read` vùng đích chờ tới IRQ rồi đọc đúng 65/66 | PASS | _chưa chạy_ |
| — | Mọi config có sẵn: kết quả trước/sau bản sửa giống hệt; ThreadSanitizer trên toàn `./os` (4 config × 2 lần): 0 cảnh báo | PASS | — |
| D2 | `./os os_2_singleCPU_mlq_paging` | PASS trên `main` + patch M1/M4 | chờ M1 áp patch |
| D3 | `./os os_2_mlq_paging` | PASS trên `main` + patch M1/M4 | chờ M1 áp patch |

| W1 | Waveform `logs/m5_d1_1024.vcd` (GTKWave) | — | **PASS** (05/12): `state` = 2 suốt lúc chép, +4 byte mỗi 8 chu kỳ, `ch_done` lên ở 1024 byte, `irq` = 0 suốt quá trình |

Số liệu chip thật (Verilator 5.020): 1500 byte = 3010 chu kỳ, khoảng **2 chu kỳ/byte** (8 chu kỳ cho mỗi lượt 4 byte). Số chu kỳ khi chạy chip giả lập không dùng cho báo cáo.

## Phát hiện từ model RTL sinh sẵn

- Tên chân khác Bảng 3 của PDF: `desc_valid`, `desc_ready`, `desc_data_0..3`, `ch_bytes_transferred`.
- `intr_en` và `error_reg` bị gán 0 khi bắt đầu, nên `irq` và `ch_error` luôn bằng 0. Hoàn tất được báo bằng lời gọi DPI `dma_done_callback()`.
- Chip chép 32 bit mỗi lượt; lượt cuối ghi đủ 4 byte dù độ dài lẻ (đã xử lý ở bus).

## Lỗi đã sửa: segfault khi `./os` thoát (05/12)

- Triệu chứng: `./os <cfg>` trả `rc=139` lúc kết thúc, kể cả cấu hình không có DMA. `./dma_testbench` và harness thì không bị.
- gdb: `VerilatedVcdC::close` → `VerilatedVcd::bufferFlush` → `VerilatedVcdFile::write` → **`write()` của `src/cpu.c:67`** với `proc=0x3` (chính là số file descriptor).
- Nguyên nhân: `cpu.c` có hàm toàn cục tên `read`/`write` (lệnh READ/WRITE của CPU ảo), trùng tên hàm POSIX. Verilator gọi `::write(fd, buf, len)` để ghi file `.vcd`, và trình liên kết nối lời gọi đó vào `write` của `cpu.c`. `dma_testbench` không liên kết `cpu.c` nên không lộ lỗi.
- Sửa (chỉ trong `src/dpi_rtl.cpp`): truyền cho `VerilatedVcdC` một lớp file riêng (`VcdRawFile`) ghi bằng `syscall(SYS_write, ...)`, nên không bị hàm nào của OS che. Không phải sửa file của người khác.
- Kiểm chứng: dựng lại lỗi bằng chip giả lập (cùng backtrace); sau khi sửa thì 12 cấu hình trong `input/` đều `rc=0`, ASan/UBSan sạch, selftest 15/15, harness PASS, `rtl_trace.vcd` được ghi đủ.
- Gợi ý cho M1 (không bắt buộc): đổi `read`/`write` trong `cpu.c` thành `static` để tránh bẫy tương tự với thư viện khác.

## Đang chờ người khác

- M1: áp `gui_M1/m1_os_dma.patch` vào `os.c` (contract §5). Chưa có thì DMA không chạy trong `./os`.
- M4: áp `gui_M4/m4_libmem_async.patch` vào `libmem.c` (contract §6) cho điểm bất đồng bộ.
- M2: không cần làm thêm.
