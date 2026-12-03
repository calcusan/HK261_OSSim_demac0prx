# STATUS — M5 (DMA co-processor)

Cập nhật: 02/12/2026.

## Đã bàn giao

- [x] API `do_dma` (0 = đã nhận, khớp `libmem.c` trên `main`) / `dma_submit` (ticket) / `dma_wait` / `dma_wait_pid` / `dma_poll` + mã lỗi (`include/dma.h`)
- [x] Engine bất đồng bộ cho thread co-processor (`dma_engine_run` / `dma_engine_stop`)
- [x] Bus nối chip với RAM thật của OS (`krnl->mram`, qua `MEMPHY_read/write`)
- [x] Chặn ghi tràn đuôi khi độ dài không chia hết cho 4; kiểm tra biên, chồng lấn, độ dài 0
- [x] Tự cắt transfer dài thành khúc 4096 byte
- [x] `./dma_testbench` kiểm tra đủ toàn bộ độ dài (không chỉ 8 byte đầu); có thêm `--selftest`
- [x] Pattern test chỉ ghi ở chế độ standalone, không ghi đè dữ liệu người dùng trong `./os`
- [x] Contract + đoạn tích hợp cho M1/M4, yêu cầu cho M2/M3 (`docs/m5/API_CONTRACT.md`)

## Kết quả test

| ID | Test | Chip giả lập (máy phát triển) | Chip thật Verilator |
| --- | --- | --- | --- |
| D1 | `./dma_testbench 0x1000 0x2000 1024` | PASS | _chưa chạy — `tests/m5/run_m5_tests.sh`_ |
| D1b | Độ dài 6 byte | PASS | _chưa chạy_ |
| D1c | 65536 byte, 16 khúc | PASS | _chưa chạy_ |
| D1d | Ngoài biên bị từ chối | PASS | _chưa chạy_ |
| S1 | `--selftest`: 15 kiểm tra (dữ liệu, đuôi, lỗi, async 2 pid, quy ước `do_dma`, ticket) | 15/15 PASS | _chưa chạy_ |
| H1 | RAM `MEMPHY` thật của M2 (bản trên `main`, commit `8196887`), 4 thread CPU × 3 transfer, gửi trước khi engine chạy | PASS | _chưa chạy_ |
| — | ThreadSanitizer cho H1 (3 lần) và S1 | 0 race | — |
| — | Đối chứng: tắt chặn ghi tràn → S1/T2 phải FAIL | FAIL như mong đợi | — |
| D2 | `./os os_2_singleCPU_mlq_paging` | chờ M1 + M4 tích hợp | chờ |
| D3 | `./os os_2_mlq_paging` | chờ M1 + M4 tích hợp | chờ |

Số chu kỳ in ra khi chạy với chip giả lập **không** phải số đo của chip thật; không dùng số đó cho báo cáo.

## Phát hiện từ model RTL sinh sẵn

- Tên chân khác Bảng 3 của PDF: `desc_valid`, `desc_ready`, `desc_data_0..3`, `ch_bytes_transferred`.
- `intr_en` và `error_reg` bị gán 0 khi bắt đầu, nên `irq` và `ch_error` luôn bằng 0. Hoàn tất được báo bằng lời gọi DPI `dma_done_callback()`.
- Chip chép 32 bit mỗi lượt; lượt cuối ghi đủ 4 byte dù độ dài lẻ (đã xử lý ở bus).

## Đang chờ người khác

- M1: dán đoạn mẫu vào `os.c` (§5 của contract).
- M4: `libmem_dma_memcpy()` đã xong trên `main`; còn `dma_wait_pid` trong `__free()` và chốt kích thước trang với M2/M3 (§6).
- M2: đã có kiểm tra biên trong `MEMPHY_read/write` (commit `8196887`); đọc/ghi byte chưa khóa (§7).
