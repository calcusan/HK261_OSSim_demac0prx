# API-CONTRACT — M5 (DMA co-processor)

> Owner: **M5**. Phiên bản: 1.1 (02/12/2026) — `do_dma()` trả 0 khi đã nhận yêu cầu, khớp với `libmem.c` đang có trên `main`.
> Các thành viên khác **chỉ gọi** API dưới đây, không sửa file của M5. Cần đổi gì thì mở issue cho M5.

## 0. Tóm tắt cho người bận

- **M4:** `libmem_dma_memcpy()` trên `main` **dùng được ngay, không cần sửa**: `do_dma()` trả 0 khi đã nhận yêu cầu (chạy bất đồng bộ), số âm khi lỗi. Chỉ cần thêm `dma_wait_pid(caller->pid)` ở đầu `__free()`, và thống nhất kích thước trang (xem §6).
- **M1:** trong `os.c`, thân `co_processor()` chỉ cần gọi `dma_engine_run();`. Sau khi join các CPU và loader, gọi `dma_engine_stop(); pthread_join(*dma, NULL);`. Trước `free(proc)` của process đã xong, gọi `dma_wait_pid(proc->pid);`. **`Makefile` không cần sửa.**
- **M2:** `MEMPHY_read`/`MEMPHY_write` sẽ được thread DMA gọi song song với thread CPU, nên cần kiểm tra `addr < maxsz` và có khóa.
- **M3:** DMA **không đi qua MMU**. Hàm dịch địa chỉ phải trả về địa chỉ byte vật lý `fpn * 4096 + offset`.

## 1. File M5 đã thay đổi

| File | Nội dung |
| --- | --- |
| `include/dma.h` | API công khai: `do_dma`, `dma_wait`, `dma_wait_pid`, `dma_poll`, `dma_engine_*`, mã lỗi |
| `src/dma_c_testbench.cpp` | Engine bất đồng bộ (hàng đợi + thread co-processor), `do_dma()`, bản standalone `./dma_testbench` + `--selftest` |
| `src/dpi_rtl.cpp`, `include/dpi_rtl.h` | Điều khiển chip RTL thật (Verilator): reset, descriptor, clock tới `ch_done`; khóa RTL; đếm chu kỳ |
| `src/sysbus.c`, `include/sysbus.h` | System bus: memory bank (standalone) hoặc **RAM thật của OS**; chặn ghi tràn đuôi; kiểm tra biên |
| `tests/m5/test_dma_os.c`, `tests/m5/run_m5_tests.sh` | Test chế độ OS (RAM `MEMPHY` thật, 4 thread CPU) và script chạy toàn bộ test M5 |

Tên file và tên hàm cũ đều được giữ, nên `Makefile` hiện tại build được ngay (`make dma`, `make os`).

## 2. Cách hoạt động

```
CPU thread (cpu.c → libmem.c, M4)          co-processor thread (os.c → dma_engine_run, M5)
---------------------------------          ------------------------------------------------
dma_memcpy instruction
  validate + translate VA→PA (M3/M4)
  do_dma(caller, src_pa, dst_pa, n) == 0 →  queue (FIFO) ─┐
  returns at once, process keeps running                    │ wake up (cond var)
...                                                       ▼
                                           attach bus to krnl->mram, set write window
                                           dpi_rtl_dma_copy(): clock the real RTL
                                             RTL → dpi_bank_read32/write32 → MEMPHY_read/write
                                             RTL ch_done ↑ → dma_done_callback()   (= interrupt)
dma_wait_pid(pid) (or dma_wait(ticket)) ← mark DONE/ERROR, wake waiters, call handler
```

- **Bất đồng bộ:** `do_dma()` / `dma_submit()` chỉ xếp yêu cầu vào hàng đợi rồi trả về. Thread co-processor mới là nơi chạy chip.
- **Bus addressing:** chip chỉ thấy **địa chỉ bus = địa chỉ byte vật lý** trong `krnl->mram`. Nó không biết gì về địa chỉ ảo hay bảng trang.
- **Ngắt:** trong model sinh sẵn, `intr_en` bị gán 0 nên chân `irq` luôn bằng 0, và `ch_error` cũng luôn bằng 0. Tín hiệu hoàn tất là lời gọi DPI `dma_done_callback()` ở cạnh lên của `ch_done`. Engine coi đó là ngắt, rồi mới đánh dấu ticket xong.
- **Không giữ PCB:** engine chỉ lưu `pid` và con trỏ `mram`. PCB bị giải phóng sau đó cũng không gây con trỏ treo.

## 3. API

```c
#include "dma.h"

/* Lifecycle – M1 */
int  dma_engine_init(void);                  /* init RTL (idempotent)              */
void dma_engine_run(void);                   /* thân thread co_processor          */
void dma_engine_stop(void);                  /* xin dừng; xong hàng đợi rồi thoát  */
void dma_set_done_handler(dma_done_handler_t h);   /* tùy chọn: hook khi xong      */

/* Requests – M4 */
int do_dma(struct pcb_t *caller, uint64_t src_pa, uint64_t dst_pa, uint64_t len);
                     /* 0 = đã nhận (chạy bất đồng bộ), DMA_ERR_* < 0; KHÔNG chặn  */
int dma_submit(struct pcb_t *caller, uint64_t src_pa, uint64_t dst_pa, uint64_t len);
                     /* giống do_dma nhưng trả ticket >= 0 để dma_wait/dma_poll    */
int dma_poll(int ticket);            /* DMA_ST_PENDING/RUNNING/DONE/ERROR          */
int dma_wait(int ticket);            /* chặn tới khi xong; DMA_OK hoặc DMA_ERR_*   */
int dma_wait_pid(uint32_t pid);      /* chặn tới khi mọi yêu cầu của pid xong      */
int dma_pending_pid(uint32_t pid);   /* số yêu cầu chưa xong                       */
int dma_copy_sync(struct pcb_t *caller, uint64_t src_pa, uint64_t dst_pa, uint64_t len);
const char *dma_strerror(int code);
```

| Mã | Giá trị | Khi nào |
| --- | --- | --- |
| `DMA_OK` | 0 | Thành công |
| `DMA_ERR_ARG` | -1 | `caller` NULL, `len == 0`, process không có `krnl->mram` |
| `DMA_ERR_RANGE` | -2 | `[src, src+len)` hoặc `[dst, dst+len)` vượt kích thước RAM vật lý |
| `DMA_ERR_OVERLAP` | -3 | Vùng nguồn và vùng đích chồng nhau |
| `DMA_ERR_BUSY` | -4 | Hết chỗ trong bảng yêu cầu (64 yêu cầu chưa thu hồi) |
| `DMA_ERR_HW` | -5 | Chip không lên `ch_done` (timeout), hoặc bus ghi lỗi |
| `DMA_ERR_NOENGINE` | -6 | Thread co-processor không chạy (chờ quá khoảng 5 giây) |
| `DMA_ERR_TICKET` | -7 | Ticket không tồn tại hoặc đã thu hồi rồi |

## 4. Quy tắc địa chỉ và độ dài

1. `src_pa`, `dst_pa` là **địa chỉ byte vật lý** trong `caller->krnl->mram`, tức `fpn * PAGING64_PAGESZ + offset`. **Không** truyền số region hay địa chỉ ảo.
2. Mỗi lần gọi `do_dma` / `dma_submit` phải là một đoạn **liên tục về vật lý**. Vùng ảo trải qua nhiều frame thì M4 cắt theo biên trang: mỗi mảnh một lần gọi. Vùng `kmalloc` liên tục vật lý nên chỉ cần một lần gọi.
3. Độ dài không bị giới hạn bởi chip: engine tự cắt thành các khúc `DMA_CHUNK_BYTES = 4096` byte.
4. Độ dài lẻ (không chia hết cho 4) vẫn an toàn: bus bỏ những byte chip ghi lố ra ngoài `[dst, dst+len)`.

## 5. Việc của M1 (`src/os.c`) — đoạn mẫu để M1 dán vào file của mình

```c
#include "dma.h"

static void * co_processor(void *arg) {
    (void)arg;
    dma_engine_run();      /* init RTL, serve DMA requests until dma_engine_stop() */
    return NULL;
}
```

Trong `main()`, sau khi join xong các CPU và loader:

```c
	for (i = 0; i < num_cpus; i++) {
		pthread_join(cpu[i], NULL);
	}
	pthread_join(ld, NULL);

	dma_engine_stop();          /* finish queued transfers, cleanup RTL, close rtl_trace.vcd */
	pthread_join(*dma, NULL);

	/* Stop timer */
	stop_timer();
```

Trong `cpu_routine()`, khi process đã chạy xong:

```c
		}else if (proc->pc == proc->code->size) {
			/* The porcess has finish it job */
			printf("\tCPU %d: Processed %2d has finished\n", id ,proc->pid);
			dma_wait_pid(proc->pid);     /* no DMA may still target its memory */
			free(proc);
```

- Thread co-processor có thể được tạo **sau** các CPU (thứ tự hiện tại trong `os.c`). Yêu cầu gửi sớm sẽ nằm chờ trong hàng đợi; điều này đã được test (H1).
- Muốn **thấy rõ** tính bất đồng bộ khi demo, chạy chip chậm lại: `DMA_CYCLE_DELAY_US=200 ./os os_2_singleCPU_mlq_paging`. Mỗi chu kỳ clock của chip sẽ ngủ 200 µs, nên log của CPU và `[DMA]` xen kẽ nhau. Không đặt biến này thì DMA chạy hết tốc độ.

## 6. Việc của M4 (`src/libmem.c`)

`libmem_dma_memcpy()` trên `main` (commit `2a7bc32`) đã làm đúng phần việc phía CPU: tìm region (user hoặc kmalloc), kiểm tra biên, cắt theo trang, dịch sang địa chỉ vật lý, rồi gọi `do_dma()` và coi `!= 0` là lỗi. Với contract 1.1, `do_dma()` trả 0 khi nhận yêu cầu, nên **code đó chạy được ngay và tự trở thành bất đồng bộ**. Có thể xóa dòng chú thích "shortcut: waits for each do_dma to return".

Còn hai việc:

1. **Chờ DMA trước khi giải phóng** — thêm vào đầu `__free()` (hoặc `libfree()`):

   ```c
   #include "dma.h"
   ...
   dma_wait_pid(caller->pid);   /* no transfer may still use this region */
   ```

   Đừng gọi dòng này khi đang giữ `mmvm_lock` hay `kmm_lock`. Nếu `__free()` khóa ngay ở đầu, đặt dòng này **trước** `pthread_mutex_lock`.

2. **Kích thước trang phải khớp với M2/M3.** `dma_phys()` tính `fpn * PAGING_PAGESZ + PAGING_OFFST(va)` với `PAGING_PAGESZ = 256` (macro 32-bit). Trong khi đó `init_memphy()` của M2, khi bật `MM64`, chia RAM thành frame **4096 byte**. Nếu `fpn` lấy từ danh sách frame của M2 mà nhân với 256, địa chỉ vật lý sẽ sai và DMA chép nhầm chỗ, **không báo lỗi gì**. Nhóm cần chốt một kích thước trang (đề xuất: `PAGING64_PAGESZ = 4096` khi `MM64`), rồi M3/M4 dùng chung bộ macro đó trong `pg_getpage`, `dma_phys` và phần paging.

## 7. Việc của M2 (`src/mm-memphy.c`)

- Thread DMA gọi `MEMPHY_read(mram, addr, &b)` và `MEMPHY_write(mram, addr, b)` **từng byte**, với `addr` là offset vật lý trong `storage`. Các lời gọi này chạy song song với thread CPU.
- Cần có: kiểm tra `addr < mp->maxsz`, và một mutex trong `memphy_struct` hoặc trong module để bảo vệ `storage`. Bus của M5 đã tự kiểm tra `addr < maxsz` trước khi gọi, nhưng CPU vẫn cần lớp bảo vệ này.
- Hàm trả 0 khi thành công, -1 khi lỗi (M5 dựa vào quy ước này).

## 8. Việc của M3 (`src/mm64.c`)

- DMA dùng địa chỉ vật lý, **không** đi qua bảng trang. Hàm dịch địa chỉ (`pg_getpage` hoặc API riêng của M3) phải trả về FPN đúng, để M4 tính được `PA = fpn * 4096 + offset`.
- Trang phải đang nằm trong RAM (present) lúc gửi yêu cầu DMA. Nếu trang ở SWAP, M4/M3 phải swap-in trước rồi mới gọi `do_dma`.

## 9. Khóa và thứ tự khóa (để tránh deadlock)

| Khóa | Chủ | Ai giữ | Ghi chú |
| --- | --- | --- | --- |
| `g_lock` (bảng yêu cầu) | M5 | `do_dma`, `dma_wait*`, engine | Giữ rất ngắn; **không bao giờ** giữ khi chạy chip hoặc khi gọi `MEMPHY_*` |
| `rtl_lock` | M5 | `dpi_rtl_dma_copy` | Chỉ một transfer được clock chip tại một thời điểm |
| khóa MEMPHY (M2 thêm) | M2 | CPU, thread DMA | Thread DMA lấy và nhả cho mỗi byte |

**Quy tắc duy nhất:** không gọi `dma_wait()` / `dma_wait_pid()` trong lúc đang giữ bất kỳ khóa nào khác, như `mmvm_lock`, `queue_lock` hay khóa MEMPHY. `do_dma()` thì không chặn, nên gọi trong lúc giữ `mmvm_lock` vẫn an toàn.

## 10. Log dùng làm bằng chứng

```
[DMA] co-processor engine started
[DMA] pid 1: request accepted as ticket 64 (src=0x... dst=0x... len=4), CPU continues
[DMA] ticket 64 pid 1: start src=0x... dst=0x... len=4
[DMA] IRQ ticket 64 pid 1: OK (4 bytes, 1 chunk(s), N cycles)   ← chip báo ch_done
[DMA] co-processor engine stopped: R request(s), E error(s), B bytes, C cycles
```

Waveform: `rtl_trace.vcd` (mở bằng `gtkwave`). Các tín hiệu nên xem: `clk`, `rst_n`, `desc_valid`, `ch_enable`, `state`, `ch_bytes_transferred`, `ch_done`, `irq`.
