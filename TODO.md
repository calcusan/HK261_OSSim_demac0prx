# TODO — ĐỒ ÁN HỆ ĐIỀU HÀNH ĐƠN GIẢN (CO2018 / demacOprx)

> **Tài liệu điều phối công việc cho nhóm 5 thành viên**
> **Nguồn chính:** `hk261_ossim_demacOprx.pdf` (17/10/2026, 33 trang) và starter ZIP `hk261_ossim_demacOprx.zip` (bản cung cấp trong cuộc trao đổi này).
> **Ngày lập:** 09/11/2026. **Trạng thái:** kế hoạch triển khai; chưa xác nhận toàn bộ chương trình chạy đúng.
> **Nguyên tắc bắt buộc:** **MỘT FILE — MỘT CHỦ SỞ HỮU**. Không có hai thành viên đồng thời chỉnh sửa cùng một file mã nguồn/header. Module được tích hợp bằng hàm, header, hợp đồng API và Git pull request.

**Cách dùng tài liệu**

- Điền bảng thông tin nhóm ở §0 trước khi triển khai. Mỗi người chỉ chỉnh sửa các file thuộc quyền sở hữu của mình trong bảng §4.
- Dùng ô `[ ]` để theo dõi TODO. **M1 là người duy nhất trực tiếp cập nhật `TODO.md`**; thành viên khác báo cáo qua Git issues/PR hoặc file nhật ký riêng (ví dụ `docs/m3/STATUS.md`). Điều này bảo đảm cả file tài liệu cũng không bị xung đột chỉnh sửa.
- Đọc §2–§3 để hiểu kiến trúc; §5 để thống nhất API; §6 để cài môi trường; §7–§11 là nhiệm vụ cụ thể; §12–§14 là quy trình kiểm thử, tích hợp, báo cáo.
- Các dòng ghi **[ĐÃ CÓ]** là cấu trúc/hàm đã tồn tại trong starter, **[TODO TRONG SOURCE]** là phần chưa hoàn thiện thực sự, **[ĐỀ XUẤT]** là thiết kế nhóm cần thống nhất (không được nhầm với yêu cầu/hàm đã có sẵn).
- Có thể xem các sơ đồ `mermaid` trực tiếp trên GitHub/GitLab hoặc trình xem Markdown có hỗ trợ Mermaid.

---

## 0. THÔNG TIN NHÓM — PHẢI ĐIỀN

| Mục | Thông tin |
|---|---|
| Lớp / mã học phần | `CO2018 / __________________` |
| Nhóm số | `__________` |
| Tên Git repository **riêng tư/được phép sử dụng** | `__________________` |
| Giảng viên / trợ giảng | `__________________` |
| Hạn nộp được LMS xác nhận | `____/____/______  ____:____` |
| Ngày demo / hình thức demo được xác nhận | `__________________` |
| Ubuntu VM / phiên bản OS chuẩn | `__________________` |
| GCC / G++ / Verilator chuẩn | `__________________` |
| Người giữ bản tích hợp cuối | `M1 / __________________` |
| Người tổng hợp báo cáo | `M1 / __________________` |
| Ngày đóng băng API | `____/____/______` |
| Ngày khóa mã nguồn | `____/____/______` |

| Mã | Họ và tên | MSSV | Git username | Liên hệ | Phần việc | Xác nhận |
|---|---|---|---|---|---|---|
| **M1** | `________________` | `________` | `________` | `________` | Scheduler / CPU / OS startup / Makefile / tổng hợp | `[ ]` |
| **M2** | `________________` | `________` | `________` | `________` | Virtual memory area / physical RAM–SWAP | `[ ]` |
| **M3** | `________________` | `________` | `________` | `________` | Paging 64-bit / MMU / page table | `[ ]` |
| **M4** | `________________` | `________` | `________` | `________` | Memory library / system call / user–kernel | `[ ]` |
| **M5** | `________________` | `________` | `________` | `________` | DMA / Verilator / system bus | `[ ]` |

**Các điểm bắt buộc xác nhận với giảng viên**

- [ ] Page replacement có bắt buộc trong học kỳ này không? PDF §3.2 ghi **phụ thuộc giảng viên**.
- [ ] Cần sử dụng chính xác VM/toolchain nào; Verilator phiên bản nào tương thích với mã `Vdma_top*` được phát sẵn?
- [ ] Có bổ sung RTL/SystemVerilog của DMA hay dùng nguyên model Verilator đã sinh? ZIP hiện tại **không có RTL gốc**.
- [ ] Có bắt buộc thêm syscall 101/440 hoặc đó chỉ là ví dụ/kiểm thử tùy chọn? `src/syscall.tbl` hiện chỉ có **0 và 17**.
- [ ] Có điều chỉnh định dạng input để thêm `KERNEL_BASE_ADDR` không? PDF trang 21 mô tả dòng này, nhưng parser `src/os.c` hiện **không đọc trường đó**.
- [ ] Repository nội bộ GitHub/GitLab có được phép theo giấy phép học phần không? Không tự ý public starter code.
- [ ] Thời gian/hình thức nộp và demo: tài liệu PDF này **không tự cung cấp hạn giờ nộp cụ thể**; đối chiếu LMS.

---

## 1. MỤC TIÊU, PHẠM VI VÀ TIÊU CHÍ CHẤM

### 1.1. Chương trình cuối là gì?

Một mô phỏng OS viết bằng C/C++ chạy trên Ubuntu. Host Linux thực thi nhiều `pthread` để **giả lập CPU, loader, bộ đồng hồ và co-processor**. Process trong mô phỏng là PCB và chuỗi lệnh trong `input/proc/*`, **không phải** process Linux tách biệt. OS lựa chọn process, chạy từng lệnh, quản lý bộ nhớ ảo/vật lý, dùng system call để chuyển tiếp thao tác đặc quyền, và kết nối DMA RTL bằng Verilator.

**Sản phẩm thực thi:**

1. `./os <tên_config>`: toàn hệ điều hành mô phỏng; build bằng `make os` hoặc `make all`.
2. `./dma_testbench [src_offset dst_offset length]`: test DMA riêng; build bằng `make dma`.
3. Log/test evidence, Gantt chart, sơ đồ dịch địa chỉ 64-bit, thống kê truy cập bộ nhớ/page-table, báo cáo cuối.

### 1.2. Nội dung bắt buộc theo PDF

| Hạng mục | PDF | Tính chất |
|---|---:|---|
| MLQ scheduler: queue, get/put/add process, round-robin theo time slice và ưu tiên | §2.1, tr. 12–13 | Bắt buộc |
| Paging-based memory, cấp phát/thu hồi, user/kernel riêng biệt | §2.2, §3.2, tr. 13–21, 26 | Bắt buộc |
| Multi-level paging địa chỉ 64-bit, 5 cấp | §2.2.2, §3.2, tr. 16–17, 26 | Bắt buộc |
| System call và bảo vệ kernel; truyền PID, không chuyển PCB trực tiếp qua ranh giới | §1.6, §3.3 | Bắt buộc theo luồng chức năng |
| DMA co-processor: bất đồng bộ, CPU/bus memory addressing; **model phần cứng chạy bằng Verilator** | §2.3, §3.2 | Bắt buộc |
| Synchronization cho tài nguyên dùng chung | §2.4, tr. 24–25 | Bắt buộc |
| Page replacement | §3.2, tr. 26 | Quyết định bởi giảng viên |
| Thiết kế GPU riêng / CUDA/OpenVINO | §3.2, tr. 26 | Không bắt buộc, không có điểm cộng |
| Báo cáo và trả lời câu hỏi lý thuyết | §3.2–3.3 | Bắt buộc |

### 1.3. Điểm theo PDF trang 27

- **Demo 7/10:** Scheduling **2**; MMU & user/kernel spaces **2**; co-processor **3** (async **1**, bus addressing **2**).
- **Báo cáo 3/10**.
- Phải chứng minh hoạt động theo lý thuyết; output có thể khác thứ tự vì nhiều CPU/loader chạy đồng thời. **Không ép `diff` toàn bộ output phải giống tuyệt đối.**

### 1.4. Definition of Done (DoD) cấp dự án

- [ ] Build sạch bằng `make clean && make os && make dma` trên môi trường chuẩn.
- [ ] `./os` không deadlock và chấm dứt đúng trên workload hợp lệ.
- [ ] Scheduler thực thi MLQ và bảo vệ các queue trong chế độ nhiều CPU.
- [ ] Memory allocation/reuse/read/write đúng, truy cập trái phép hoặc ngoài biên trả lỗi.
- [ ] Có bằng chứng dịch địa chỉ 64-bit qua đúng **PGD → P4D → PUD → PMD → PT → offset**.
- [ ] Kernel/user memory được phân biệt và bảo vệ; syscall lookup tiến hành bằng PID.
- [ ] DMA qua **RTL thực**, đúng dữ liệu đích, có thông báo hoàn thành/lỗi và tương tác bất đồng bộ được kiểm chứng.
- [ ] Không có hai thành viên chỉnh sửa cùng một source/header; mọi thay đổi đi qua file owner.
- [ ] Có log và expected/invariants cho cả test thông thường lẫn test lỗi.
- [ ] Hoàn thành mọi câu hỏi PDF, Gantt, sơ đồ paging, thống kê và báo cáo; nộp ZIP theo quy định.

---

## 2. KIẾN TRÚC HỆ THỐNG VÀ CÁC TẦNG

### 2.1. Phân tầng từ host đến phần mềm mô phỏng

```mermaid
flowchart TD
  H["Host Ubuntu: gcc, g++, pthreads, Verilator"]
  HW["Mô phỏng hardware: timer / CPU threads / RAM-SWAP / DMA RTL"]
  OS["Kernel mô phỏng: scheduler / MMU / syscall / synchronization"]
  PR["PCB + program từ input/proc/*"]
  OUT["stdout + log kiểm thử + báo cáo"]
  H --> HW
  HW <--> OS
  OS <--> PR
  PR --> OUT
  OS --> OUT
```

**Lưu ý:** `pthread` là thread thực trên Ubuntu; PCB/CPU/process là thực thể của simulator. Nhiều CPU của file config tương ứng nhiều luồng chạy `cpu_routine()`, **không đòi hỏi máy vật lý phải có đúng số lõi đó**.

### 2.2. Sơ đồ phân quyền 5 thành viên

```mermaid
flowchart TB
  INPUT["input/<config> + input/proc/<program>"]
  M1["M1: os.c / loader.c / queue.c / sched.c / cpu.c / timer.c"]
  M4["M4: libmem.c / libstd.c / syscall.c / sys_mem.c"]
  M2["M2: mm-vm.c / mm-memphy.c"]
  M3["M3: mm64.c / mm.c"]
  M5["M5: dma_c_testbench.cpp / dpi_rtl.cpp / sysbus.c"]
  OUT["./os → terminal/log → kiểm chứng"]
  INPUT --> M1
  M1 -->|"lệnh ALLOC/READ/WRITE/KMALLOC/SYSCALL/DMA"| M4
  M4 -->|"vùng nhớ, frame, RAM/SWAP"| M2
  M4 -->|"page mapping / PTE"| M3
  M3 -->|"cấp frame / truy xuất MEMPHY"| M2
  M4 -->|"DMA request"| M5
  M5 -->|"bus / physical memory API đã thống nhất"| M2
  M5 -->|"mapping/permission do kernel xác nhận"| M3
  M1 --> OUT
  M4 --> OUT
  M5 --> OUT
```

Các mũi tên thể hiện **phụ thuộc logic / lời gọi API cần đạt được**, không khẳng định mọi đường đi đã được cài đặt trong starter. Trong code gốc, nhiều bước vẫn là `TODO` hoặc return giả.

### 2.3. Luồng tổng quát: một file input chạy qua những source nào?

```mermaid
flowchart TD
 A["Terminal: ./os os_1_singleCPU_mlq_paging"]
 B["src/os.c: main() → read_config()"]
 C["init_memphy() / init_scheduler() / start_timer()"]
 D["os.c: ld_routine() → loader.c: load()"]
 E["PCB mới + code_seg_t + pid / prio / mm"]
 F["sched.c: add_proc() → queue.c: enqueue()"]
 G["os.c: cpu_routine() → sched.c: get_proc()"]
 H["cpu.c: run() đọc instruction theo pc"]
 I{"opcode?"}
 J["CALC: CPU"]
 K["ALLOC/FREE/READ/WRITE: libmem.c"]
 L["SYSCALL: libstd.c → syscall.c → sys_mem.c"]
 M["KMALLOC/COPY/DMA: libmem.c → MMU / DMA"]
 N["os.c: ghi log, requeue hoặc finish"]
 O["stdout → logs/*.log, so với invariants / output/*"]
 A --> B --> C --> D --> E --> F --> G --> H --> I
 I --> J --> N
 I --> K --> N
 I --> L --> N
 I --> M --> N
 N -->|"chưa hết time slice / process chưa xong"| G
 N -->|"kết thúc"| O
```

**Thứ tự ở mức chạy thật:** `os.c` khởi tạo timer, RAM/SWAP, scheduler rồi tạo các thread loader, CPU và co-processor. Loader chạy cạnh CPU; các lệnh `Loaded`, `Dispatched` và `Time slot` có thể xen kẽ. Process chạy **mỗi lệnh một bước mô phỏng**, giảm `time_left` theo time slice; hết slice thì `put_proc()` và gọi `get_proc()`.

### 2.4. Khái niệm và cấu trúc quan trọng

| Cấu trúc | Ý nghĩa | Khai báo |
|---|---|---|
| `pcb_t` | PID, priority, program/code, registers, program counter, `mm`, pointer kernel | `include/common.h` |
| `krnl_t` | Hàng đợi, RAM/SWAP, kernel memory/page-table | `include/common.h` |
| `queue_t` | Mảng `pcb_t*` giới hạn `MAX_QUEUE_SIZE=50` | `include/queue.h` |
| `mm_struct` | Cấu trúc mapping, danh sách VMA, symbolic regions, page tables | `include/os-mm.h` |
| `vm_area_struct` | Vùng địa chỉ ảo và `sbrk` | `include/os-mm.h` |
| `vm_rg_struct` | Dải nhớ `[rg_start, rg_end)` dùng cho region/biến | `include/os-mm.h` |
| `memphy_struct` | Storage vật lý, kích thước, free/used frame list | `include/os-mm.h` |
| `sc_regs` | Tham số `a1..a6` cho syscall | `include/syscall.h` |
| `Vdma_top` | Model DMA RTL được sinh từ Verilator | `include/Vdma_top*`, `src/Vdma_top*` |

**Tách biệt hai mô hình priority:** `pcb_t.priority` là ưu tiên khai báo trong file chương trình; khi `MLQ_SCHED` bật, **`pcb_t.prio`** từ dòng config chạy (live priority) được dùng chọn queue. Giá trị càng nhỏ càng ưu tiên cao, giới hạn hợp lệ dự kiến `0..139`.

### 2.5. Kiến trúc memory cần đạt được

```mermaid
flowchart TB
  INST["Instruction ALLOC / READ / WRITE / FREE"]
  LIB["M4: libmem.c — region ID, kiểm tra quyền và biên"]
  VM["M2: mm-vm.c — VMA / sbrk / free regions"]
  SYSCALL["M4: _syscall(..., PID, 17, ...) → __sys_memmap"]
  PT["M3: mm64.c — 5-level page tables / PTE"]
  PHY["M2: mm-memphy.c — free frames, RAM, SWAP"]
  BYTES["physical byte storage"]
  INST --> LIB
  LIB --> VM
  LIB --> SYSCALL
  SYSCALL --> VM
  SYSCALL --> PT
  PT <--> PHY
  LIB --> PT
  PHY --> BYTES
```

Trên cấu hình hiện tại `MM64=1`: mỗi page **4096 B**, offset **12 bit**; các chỉ số PGD/P4D/PUD/PMD/PT mỗi cấp **9 bit** (bit 56..12). Địa chỉ cần được kiểm tra tính canonical và chế độ user/kernel trước khi thao tác vật lý. PDF nói rõ kernel mapping phải giống nhau giữa mọi process; user mapping phải được cô lập theo process.

### 2.6. Luồng ALLOC/FREE và READ/WRITE dự kiến

```mermaid
flowchart TD
 A["CPU: alloc SIZE RGID"] --> B["M4: liballoc → __alloc"]
 B --> C{"M2: có free region đủ?"}
 C -->|Có| D["Tái sử dụng free region; cập nhật symrgtbl"]
 C -->|Không| E["M4: syscall 17 / SYSMEM_INC_OP"]
 E --> F["M2: inc_vma_limit + sbrk"]
 F --> G["M3: map page trong 5-level page table"]
 G --> H["M2: lấy physical frame từ RAM"]
 H --> D
 D --> I["Địa chỉ / region được cấp phát"]
 J["CPU: free RGID"] --> K["M4: libfree → __free"]
 K --> L["Thêm vùng rảnh vào free list và vô hiệu region ID"]
```

```mermaid
flowchart TD
 A["CPU: read/write DATA, RGID, OFFSET"] --> B["M4: kiểm tra region, offset, user/kernel"]
 B --> C{"Hợp lệ?"}
 C -->|Không| X["Trả lỗi; không truy cập bộ nhớ"]
 C -->|Có| D["M3: tra PTE theo virtual address"]
 D --> E{"Page resident trong RAM?"}
 E -->|Có| F["Tính PA = frame * PAGE_SIZE + offset"]
 E -->|Không| G["Nếu yêu cầu: page fault / swap-in; nếu không: lỗi"]
 G --> F
 F --> H["M2: MEMPHY_read / MEMPHY_write"]
 H --> I["Trả value / success; lưu log"]
```

**Thực trạng khác với sơ đồ mục tiêu:** `libmem.c` hiện còn `TODO` ở `pg_getval`, `pg_setval`, swapping, kernel access; `mm64.c` chưa xây đúng page-table đa cấp, và `mm-memphy.c` chưa hoàn tất lấy frame rảnh. Vì vậy không được tự coi các sơ đồ trên là luồng đã chạy được.

---

## 3. CẤU TRÚC REPOSITORY, INPUT/OUTPUT VÀ LUỒNG THỰC THI

### 3.1. Cây thư mục

```text
hk261_ossim_demacOprx/
├── Makefile                      # M1 quản lý build
├── README.md                     # M1 quản lý hướng dẫn
├── LICENSE                       # Đọc, không sửa
├── TODO.md                       # Tài liệu này; M1 cập nhật
├── include/                      # Header: xem §4 về owner
│   ├── common.h, cpu.h, queue.h, sched.h, ...
│   ├── mm.h, mm64.h, os-mm.h, ...
│   ├── dma.h, dpi_rtl.h, sysbus.h, ...
│   └── Vdma_top*                  # Generated/READ-ONLY
├── src/
│   ├── os.c, cpu.c, loader.c, queue.c, sched.c, timer.c
│   ├── mm-vm.c, mm-memphy.c, mm64.c, mm.c
│   ├── libmem.c, libstd.c, syscall.c, sys_mem.c, sys_listsyscall.c
│   ├── syscall.tbl, syscalltbl.sh
│   ├── sysbus.c, dpi_rtl.cpp, dma_c_testbench.cpp
│   ├── mem.c, paging.c           # Legacy/không phải path chính ở MM64
│   └── Vdma_top*                  # Generated/READ-ONLY
├── input/
│   ├── os_1_singleCPU_mlq_paging, os_2_mlq_paging, ...
│   ├── sched, sched_0, sched_1   # Config legacy
│   └── proc/                     # p0s, p1s, m0s, m1s, m2s, s0..s4, sc1..sc3
├── output/                       # Reference traces từ đề, READ-ONLY
├── tests/                        # [ĐỀ XUẤT] test riêng theo member
│   ├── m1/, m2/, m3/, m4/, m5/
│   └── integration/
├── docs/                         # [ĐỀ XUẤT] tài liệu và evidence riêng
│   ├── m1/, m2/, m3/, m4/, m5/
│   └── report/
└── logs/                         # [ĐỀ XUẤT] log local, không commit
```

`tests/`, `docs/`, `logs/` là **thư mục đề xuất để tự tạo**, không có trong ZIP gốc. Đừng đổi tên `src/`, `include/`, `input/`, `output/` hay các file phát sẵn nếu chưa có lý do kỹ thuật và đồng ý của M1.

### 3.2. Lệnh chạy từ project root — không dùng `bash` với executable

```bash
# đứng tại thư mục chứa Makefile, src, include, input, output
pwd
ls Makefile src include input output

make os                  # hoặc make all
./os os_syscall_list     # ĐÚNG: chỉ truyền tên config
./os os_1_singleCPU_mlq_paging
./os os_1_mlq_paging

make dma
./dma_testbench
./dma_testbench 0x1000 0x2000 1024
```

**Cực kỳ quan trọng:** `src/os.c:main()` tự nối tiền tố `input/` vào argv và `read_config()` tự nối `input/proc/` vào tên chương trình. Bởi vậy chạy `./os os_syscall_list`, **không chạy** `./os input/os_syscall_list` (sẽ thành `input/input/os_syscall_list`). Tất cả lệnh chạy cần thực hiện từ thư mục root, trừ khi code path đã được sửa rõ ràng.

### 3.3. Format config (khi `MM_PAGING=1`, `MM_FIXED_MEMSZ` đang tắt)

```text
<TIME_SLICE> <N_CPU> <N_PROCESS>
<RAM_SIZE_BYTES> <SWAP0_BYTES> <SWAP1_BYTES> <SWAP2_BYTES> <SWAP3_BYTES>
<ARRIVAL_T0> <PROGRAM_NAME_0> <LIVE_PRIORITY_0>
<ARRIVAL_T1> <PROGRAM_NAME_1> <LIVE_PRIORITY_1>
...
```

**Ví dụ nguyên văn** `input/os_syscall_list` (không có dòng chú thích `#` trong file):

```text
2 1 1
2048 16777216 0 0 0
1 sc1 15
```

- `2`: time slice mô phỏng; `1`: số simulated CPU; `1`: số process.
- `2048`: RAM 2048 byte; `16777216`: SWAP0 16 MiB; ba SWAP còn lại tắt.
- Process `sc1` từ `input/proc/sc1`, đến ở thời điểm mô phỏng 1, live priority 15.
- `TIME_SLICE`/arrival time là **slot mô phỏng**, không phải cam kết về số giây thời gian thực.

**[CẢNH BÁO TƯƠNG THÍCH]** Các file `input/sched`, `input/sched_0`, `input/sched_1`, `input/os_1_singleCPU_mlq` **không có dòng RAM/SWAP** nên **không dùng trực tiếp** với cấu hình hiện tại (`MM_FIXED_MEMSZ` đang comment). Muốn thử scheduler độc lập: tạo **bản sao config** trong `input/test_m1_*` và bổ sung dòng size hợp lệ, hoặc kiểm thử bằng harness của M1; không sửa file mẫu phát sẵn. Tránh bật/tắt macro cấu hình toàn nhóm chỉ để chạy một test, vì sẽ làm thay đổi ABI/build của người khác.

**[CẢNH BÁO TÀI LIỆU]** PDF trang 21 có ví dụ thêm dòng `KERNEL_BASE_ADDR`; `read_config()` trong ZIP hiện **không đọc dòng này**. Không tự chèn vào file input chuẩn nếu chưa cập nhật parser bởi M1.

### 3.4. Format chương trình process

```text
<DEFAULT_PRIORITY> <N_INSTRUCTIONS>
<instruction_0>
<instruction_1>
...
```

Các lệnh đã được `loader.c:get_opcode()` nhận diện: `calc`, `alloc`, `free`, `read`, `write`, `kmalloc`, `copy_from_user`, `copy_to_user`, `dma_memcpy`, `syscall`. Một vài minh họa theo input thật:

```text
# input/proc/sc1
20 1
syscall 0
```

```text
# input/proc/m0s
1 6
alloc 300 0
alloc 100 1
free 0
alloc 100 2
write 102 1 20
write 1 2 1000
```

- Trong chế độ paging, các trường `[reg]` của `alloc/free/read/write` hiện được thư viện `libmem.c` xử lý giống **region ID / chỉ số bảng ký hiệu** ở nhiều hàm. Không tự giả định mọi toán hạng là *địa chỉ RAM thực* hoặc là thanh ghi CPU; phải đối chiếu `cpu.c` và `libmem.c`.
- `PAGING_MAX_SYMTBL_SZ = 30` trong source, nhưng `pcb_t.regs` chỉ có 10 phần tử. Đây là hai cấu trúc khác nhau; M1/M4 phải thống nhất semantics của `read` và `write`, đặc biệt input `p0s` dùng toán hạng `20` và code `cpu.c` truyền `&ins.arg_2` vào `libread()` thay vì ghi vào `proc->regs[]`.
- `loader.c` chưa validate đủ độ dài/loại toán hạng; test malformed input là case âm, không dùng làm điều kiện build đầu tiên.

### 3.5. Output xuất hiện ở đâu?

- `./os ...` và `./dma_testbench ...` in **stdout/stderr ra terminal**. Chúng không tự ghi đè vào `output/*.output`.
- `output/*.output` trong ZIP là **reference logs**; giữ nguyên, không coi là kết quả build vừa chạy.
- Khi chạy kiểm thử, chuyển hướng ra `logs/`:

```bash
mkdir -p logs
# timeout là biện pháp an toàn nếu starter còn deadlock; exit code 124 = hết giờ
set -o pipefail
timeout 30s ./os os_syscall_list > logs/m4_syscall_list.log 2>&1
status=$?
echo "exit_code=$status"
head -40 logs/m4_syscall_list.log

# chỉ khi DMA đã build và kiểm soát địa chỉ hợp lệ
timeout 30s ./dma_testbench 0x1000 0x2000 1024 > logs/m5_dma_standalone.log 2>&1
```

- Không so sánh từng dòng giữa log thực tế và reference khi có scheduler nhiều CPU. Nên kiểm tra invariant, dữ liệu trước/sau, số process hoàn tất, trạng thái page/frame, lỗi, và tương ứng Gantt.
- Traces địa chỉ pointer kiểu `0x...` có thể thay đổi giữa các lần chạy vì ASLR; không coi thay đổi pointer là sai.

### 3.6. Bảng đường đi input → source → output cho từng nhóm test

| Config được phát sẵn | Process chính | Thao tác nổi bật | Source quan trọng trên đường chạy | Evidence cần đọc |
|---|---|---|---|---|
| `os_syscall_list` | `sc1` | `syscall 0` | `os.c → loader.c → sched.c → cpu.c → libstd.c → syscall.c → sys_listsyscall.c` | Danh sách syscall 0,17; process hoàn tất |
| `os_syscall` | `sc2` | alloc/write và `syscall 101` | `os.c → cpu.c → libmem.c`, sau đó `libstd.c → syscall.c` | **101 chưa có trong bảng syscall**; không tự coi handler 101 hoạt động |
| `os_sc` | `sc3` | `syscall 440` | `cpu.c → libstd.c → syscall.c` | **440 chưa đăng ký**; test này chưa chứng minh custom syscall |
| `os_1_singleCPU_mlq_paging` | `s3, m0s, s4, s2, p1s, s0, m1s, s1` | 1 CPU, MLQ, alloc/free/write | M1 `os/queue/sched/cpu`; M4 `libmem`; M2/M3 memory | Dispatch timeline + memory vùng dữ liệu |
| `os_1_mlq_paging` | `p1s,m0s,p0s,s0,s3,m1s,s2,s1` | 4 CPU, MLQ+memory | M1 + M2/M3/M4 | Tất cả process được xử lý; không chạy đồng thời cùng một PCB |
| `os_1_mlq_paging_small_1K` | `p0s,m0s,s1,p1s,...` | RAM 2048 byte (tên file chỉ là nhãn) | M2 free frame; M3 paging; M4 libmem | Không OOB/segfault, tình trạng thiếu frame rõ ràng |
| `os_1_mlq_paging_small_4K` | `p0s,m0s,s3,...` | RAM 4096 byte | M2/M3/M4 | Khác biệt cung cấp frame và swap khi thiếu RAM |
| `os_2_singleCPU_mlq_paging` | `s3,m2s,s2,m2s,s1` | KMALLOC, DMA, copy user/kernel | M1 → M4 → M3/M2/M5 | Dữ liệu chuyển đúng, completion, quyền |
| `os_2_mlq_paging` | `m2s,s0,s3,m2s,s2,s1` | 4 CPU + DMA/memory | Cả 5 thành viên | Async + race condition + bus mapping |
| `os_0_mlq_paging` | `p0s,p1s` | 2 CPU, basic workload | M1/M2/M3/M4 | Độc lập và kết hợp |
| `sched`, `sched_0`, `sched_1`, `os_1_singleCPU_mlq` | `s*/p*` | Scheduler legacy | M1 | **Chỉ chạy sau khi convert format hoặc đổi mode một cách kiểm soát** |

**Không nhầm:** Tên file `_small_1K` có dòng RAM là **2048**, `_small_4K` là **4096**. Luôn lấy kích thước thực từ nội dung config, không đoán theo tên.

---

## 4. QUY TẮC “ONE FILE — ONE OWNER” VÀ BẢNG PHÂN QUYỀN

**Không có trường hợp hai thành viên cùng chỉnh sửa một file.** Ai muốn thay đổi file không thuộc quyền mình: mở Issue/PR mô tả interface mong muốn; **chủ sở hữu** thực hiện thay đổi trong file đó. Người khác có thể đọc/compile/link/gọi hàm nhưng không push patch sửa file người khác. Khi thật sự cần bàn giao quyền sở hữu phải cập nhật bảng này **trước khi làm**, tránh chồng chéo.

### 4.1. File được sửa (exclusive ownership)

| Chủ sở hữu | **Nguồn (`src/`)** | **Header (`include/`)** | File hỗ trợ |
|---|---|---|---|
| **M1** | `os.c`, `cpu.c`, `loader.c`, `queue.c`, `sched.c`, `timer.c` | `cpu.h`, `loader.h`, `queue.h`, `sched.h`, `timer.h`, `os-cfg.h` | `Makefile`, `README.md`, `TODO.md` |
| **M2** | `mm-vm.c`, `mm-memphy.c` | `mem.h` (chỉ bảo trì legacy khi thực sự cần), **header mới do M2 tạo nếu cần**, ví dụ `mm-physical-api.h` | `tests/m2/**`, `docs/m2/**`, `input/test_m2_*` |
| **M3** | `mm64.c`, `mm.c` | `mm.h`, `mm64.h`, `os-mm.h`, `bitops.h` | `tests/m3/**`, `docs/m3/**`, `input/test_m3_*` |
| **M4** | `libmem.c`, `libstd.c`, `sys_mem.c`, `syscall.c`, `sys_listsyscall.c`, **`syscall.tbl`, `syscalltbl.sh`** | `common.h`, `libmem.h`, `syscall.h` | `tests/m4/**`, `docs/m4/**`, `input/test_m4_*` |
| **M5** | `dma_c_testbench.cpp`, `dpi_rtl.cpp`, `sysbus.c` | `dma.h`, `dpi_rtl.h`, `sysbus.h` | `tests/m5/**`, `docs/m5/**`, `input/test_m5_*` |

**Điều chỉnh quan trọng so với bảng thảo luận sơ bộ:** `syscall.tbl` và `syscalltbl.sh` **nằm trong `src/`**, không nằm ở `include/`; bảng này dùng **đường dẫn đúng trong ZIP**. `os-cfg.h` thuộc M1 vì M1 kiểm soát toàn bộ build; M4 sở hữu `common.h` để quản lý cấu trúc kernel và PCB chung.

### 4.2. File không ai được sửa trừ khi có quyết định thống nhất

- `src/Vdma_top*`, `include/Vdma_top*`, `src/Vdma_top.mk`, `src/Vdma_top_classes.mk`: C++ model **được Verilator sinh sẵn**. Không tự sửa trực tiếp; M5 báo M1 khi cần điều chỉnh cách link.
- `src/mem.c`, `src/paging.c`: module cũ/legacy, không thuộc đường xử lý memory chính của `MM64`; **để nguyên**. Lưu ý `mem.c` vẫn có trong `OS_OBJ` và **vẫn được biên dịch**, còn `paging.c` không nằm trong `OS_OBJ` mặc định. Không tự xóa vì tưởng chúng hoàn toàn không được build.
- `LICENSE`: không sửa; phải tuân thủ điều kiện học tập.
- `input/*` và `input/proc/*` **do giảng viên cung cấp**: giữ nguyên. Test mới đặt `input/test_mX_*` / `input/proc/test_mX_*`; người tạo có quyền sở hữu riêng theo prefix.
- `output/*.output`: chỉ đọc; không sửa hoặc ghi kết quả test đè lên đây.
- `obj/`, `os`, `dma_testbench`, `rtl_trace.vcd`, `logs/`, `*.o`: **sản phẩm build/runtime**, không commit.
- Trong các file mới, giữ prefix hoặc thư mục của chủ sở hữu; `tests/integration/` do M1 quản lý.

### 4.3. Quy trình khi cần sửa file của người khác

1. Thành viên X mở Issue: **Tôi cần gì?** (function, tham số, kiểu dữ liệu, bảo vệ dữ liệu, lỗi, test gọi minh họa).
2. Owner Y xác nhận API và nơi khai báo (header Y sở hữu), đặc biệt với `common.h`/`os-mm.h` phải xin phản hồi các consumer.
3. Y sửa **file của Y**, commit và đăng PR; X **không** cherry-pick sửa cùng file.
4. Sau khi Y merge API ổn định, X rebase/update và thực hiện phần call trong file của X.
5. Chạy test boundary trước, rồi mới integration test. Nếu đổi API phá ABI, phát hành issue và cập nhật §5 + báo cả nhóm.

**Ngoại lệ duy nhất:** Việc **đọc, review hoặc đề xuất patch** không phải chỉnh sửa file; quyền merge vẫn thuộc owner. Tuyệt đối không tự tạo bản copy thay thế các core file như `libmem_m5.c` chỉ để né đồng bộ rồi sinh duplicate symbol.

## 5. HỢP ĐỒNG GIAO TIẾP API — PHẢI CHỐT TRƯỚC KHI CODE CHÍNH

> Mọi member có thể *gọi* function từ file member khác. **Không chỉnh sửa implementation/header của member khác.** Các API dưới đây gồm API hiện có và mục **[ĐỀ XUẤT]**; tên gợi ý có thể thay đổi trước lúc khóa API, nhưng không được thay tùy tiện sau khi khóa.

### 5.1. Bảng giao tiếp liên module

| API / nội dung | Bên cung cấp, file sở hữu | Bên sử dụng | Hợp đồng phải thống nhất |
|---|---|---|---|
| `get_proc()`, `put_proc()`, `add_proc()` | **M1**, `sched.c` + `sched.h` | M1 `os.c`; M4 nếu cần thống kê | PCB không bị đồng thời phát cho 2 CPU; rõ trạng thái READY/RUNNING/FINISHED; lock queue ở một chỗ |
| `get_vma_by_num(mm,vmaid)` | **M2**, `mm-vm.c`; prototype hiện đặt trong `mm.h`/`libmem.h` | M3, M4 | Trả `NULL` khi không tồn tại; `mm` hợp lệ; không dereference `NULL` |
| `inc_vma_limit()` | **M2**, `mm-vm.c` | M4 qua `__alloc`, M3 qua mapping | VMA id, alignment, giới hạn, cập nhật `sbrk`, fail thì rollback |
| `get_free_vmrg_area()` | **M4**, `libmem.c` (hàm đã nằm ở cuối file này) | M4 `__alloc` | Tìm vùng rảnh, kiểm tra size và trả range hợp lệ; phối hợp cấu trúc VMA của M2 |
| `MEMPHY_get_freefp()`, `MEMPHY_put_freefp()` | **M2**, `mm-memphy.c` | M3, M4 | Frame number (`addr_t`), ownership, free/used list, không cấp cùng frame cho 2 owner |
| `MEMPHY_read()`/`MEMPHY_write()` | **M2**, `mm-memphy.c` | M4 syscall, M5 bus adapter | Input là **physical byte offset**, không phải virtual address; check biên và value; đồng bộ khi dùng chung |
| `pte_get_entry()`, `pte_set_fpn()`, `pte_set_swap()` | **M3**, `mm64.c`; khai báo `mm.h` | M4 memory library | PTE là **giá trị**, không phải địa chỉ pointer giả; `present/swapped` phải có nghĩa nhất quán |
| `init_mm()`, `vm_map_ram()`, `vmap_page_range()` | **M3**, `mm64.c` | M1 loader, M2/M4 VM | Phân biệt mapping **per process** và kernel dùng chung; allocate page table lười nếu cần |
| `liballoc`, `libfree`, `libread`, `libwrite` | **M4**, `libmem.c` + `libmem.h` | M1 `cpu.c` | Semantics region ID, offset, return code, nơi lưu giá trị READ |
| `_syscall(krnl,pid,nr,regs)` | **M4**, `syscall.c` | M4 `libstd.c`/`libmem.c` | Truyền **PID**, không truyền PCB từ userspace sang syscall; validate caller |
| `do_dma(caller,source,destination,length)` | **M5**, `dma_c_testbench.cpp` + `dma.h` | M4 `libmem.c` | Chỉ nhận địa chỉ **đã được validate/translate theo contract**, size, trạng thái async, lỗi rõ ràng |
| `rtl_dma_init_simulation()` và cleanup | **M5**, `dpi_rtl.cpp` + `dpi_rtl.h` | M1 `os.c` | Thời điểm init/cleanup, tránh race giữa CPU và DMA thread, C ABI |
| Bus callback, `memory_bank_get_ptr()` | **M5**, `sysbus.c` + `sysbus.h` | DMA RTL qua DPI | Chế độ standalone ≠ RAM của OS; cần đường đọc/ghi OS-mapped được bảo vệ |

### 5.2. Các quyết định cần ghi vào Issue `API-CONTRACT` (M1 điều phối)

- [ ] **Kích thước page:** sử dụng 4096 byte khi `MM64` bật (`PAGING64_PAGESZ`). Không lấy nhầm `PAGING_PAGESZ=256` trong code legacy.
- [ ] **Kiểu địa chỉ:** dùng `addr_t`/`uint64_t` ở đường 64-bit. Không thu nhỏ virtual address vào `int`, đặc biệt trong `pg_getval()`, `pg_setval()` hoặc DMA bridge.
- [ ] **Phân biệt địa chỉ:** region ID ≠ process register ≠ virtual address ≠ physical address ≠ DMA bus offset. Phải ghi chú đơn vị và không gian địa chỉ trong mỗi prototype.
- [ ] **Quyền bộ nhớ:** mã user được đọc/ghi user range; kernel range chỉ qua API phù hợp; copy giữa hai space phải kiểm tra cả hai đầu.
- [ ] **Vị trí `mm`:** page table user thuộc mỗi process (`caller->mm`); kernel mapping dùng `krnl_t`, dùng chung. Đề PDF không cho syscall handler nhận PCB userspace trực tiếp.
- [ ] **Kết quả hàm:** ví dụ `0 = thành công`, `-1 = lỗi`; làm rõ ngoại lệ có sẵn (một số hàm trả `addr_t`/`-3000` sentinel). Không tự coi mọi giá trị 0 là lỗi.
- [ ] **Vòng đời PCB:** lúc tạo PID, add registry, schedule, unload, finish; khi nào được giải phóng; lookup PID phải tránh dangling pointer.
- [ ] **Locking:** ai khóa queue, vùng nhớ, page table, frame list, DMA; thứ tự khóa nếu cần 2 lock; tuyệt đối không lock lồng gây deadlock (đặc biệt M4→syscall→M2/M3).
- [ ] **DMA async:** submission trả gì? trạng thái PENDING/DONE/ERROR? CPU có block hay không? Ai báo completion? Ai xử lý `ch_done`, `ch_error`, `IRQ`? Ai sở hữu transfer context?
- [ ] **Physical RAM bus mapping:** DMA nhận **bus/physical address đã kiểm tra**, không được chuyển thẳng virtual region ID cho RTL; đa page không liên tiếp phải tách thành các đoạn hoặc implement scheme đã thống nhất.
- [ ] **Trang thiếu RAM:** quyết định policy nếu page replacement *không* bắt buộc: trả lỗi rõ ràng; nếu bắt buộc: swap strategy, victim, rollback. Không vòng lặp vô hạn.
- [ ] **Định dạng log chung:** tag `[M1/SCHED]`, `[M2/MEMPHY]`, `[M3/PT]`, `[M4/SYSCALL]`, `[M5/DMA]` (đề xuất) để lọc log, nhưng không xóa trace cần thiết của bài.

### 5.3. Ví dụ API cần thống nhất (KHÔNG phải function có sẵn)

```c
/* [ĐỀ XUẤT] nếu muốn tách phần translation khỏi libmem.c.
   M3 khai báo trong header M3 quản lý, M3 implement trong mm64.c. */
int mm_translate_user(/* process mm context, addr_t virtual_addr,
                        addr_t *physical_addr, access flags */);

/* [ĐỀ XUẤT] M1 khai báo/implement cơ chế tra PID từ registry.
   M4 syscall handler chỉ dùng PID + kernel-owned lookup. */
/* kernel_process_lookup(pid) -> kernel-controlled reference hoặc lỗi */

/* [ĐỀ XUẤT] M5 khai báo bridge bus; bên giữ physical RAM API
   (M2) xác nhận cách read/write, ownership và lock. */
/* dma_bus_read(addr, ...) / dma_bus_write(addr, ...) */
```

Đây là **mẫu hợp đồng**, không copy nguyên xi vào project để build. Các prototype hoàn chỉnh phải do owner viết dựa trên các struct hiện có, sau khi nhóm thống nhất. Tránh thêm API không cần thiết khi interface starter đã phù hợp.

### 5.4. Ma trận bàn giao giữa các member

| Thứ tự | Bên bàn giao | Bên nhận | Output tối thiểu |
|---:|---|---|---|
| 1 | M1 | Tất cả | VM/tool versions, `Makefile`, một workflow build và format input chuẩn |
| 2 | M2 | M3 | `MEMPHY_get_freefp/put_freefp/read/write`, test 1 frame và hết RAM |
| 3 | M3 | M4 | 5-level mapping/PTE helper, test VA→PA và PTE miss |
| 4 | M2 | M4 | VMA allocator, `sbrk`, region reuse, boundaries |
| 5 | M1 + M4 | M4 (kernel) | Process registry/lifecycle theo PID, không dangling pointer |
| 6 | M2 + M3 + M4 | M5 | Kênh bus đọc/ghi RAM đã được xác nhận mapping + quyền truy cập |
| 7 | M5 | M1 + M4 | DMA init, submit, completion/interrupt/error callback |
| 8 | Tất cả | M1 | PR + log test + ghi chú build + report section + giới hạn còn lại |

---

## 6. MÔI TRƯỜNG, BUILD, CHẠY VÀ GIT

### 6.1. Bộ công cụ

| Công cụ | Dùng để làm gì | Ai cần |
|---|---|---|
| Ubuntu VM của học phần (ưu tiên) | Môi trường chuẩn cho demo | Cả 5 |
| `gcc` + `g++` | C (`gnu11`) + C++ (`gnu++14`) | Cả 5 |
| `make` | Biên dịch/liên kết theo `Makefile` | Cả 5 |
| `pthread` | Host threads, mutex, timing | M1, M4, M5; nên hiểu cho tất cả |
| `verilator` + C++ runtime headers | Chạy model DMA `Vdma_top` | Cả 5 để build toàn OS, M5 đặc biệt cần |
| `git` | Branch và PR | Cả 5 |
| `gdb`, `valgrind` (nếu có) | Debug crash, memory/leak/thread | Cả 5 |
| `gtkwave` (nếu có) | Xem `rtl_trace.vcd` | M5 |
| Python/Matplotlib (tùy chọn) | Phân tích Gantt, test evidence, thống kê | M1/M3, không cần cho build chính |

Trên Ubuntu thông thường:

```bash
sudo apt update
sudo apt install build-essential make git gdb verilator
# optional
sudo apt install valgrind gtkwave

gcc --version
g++ --version
make --version
git --version
verilator --version
ls /usr/share/verilator/include/verilated.h
```

**Vấn đề đã gặp khi thử trên môi trường phân tích:** build full OS bị chặn ở `fatal error: verilated.h: No such file or directory`, do máy đó **không có header Verilator trong đường dẫn cần thiết**. Đây là vấn đề *toolchain*, chưa chứng minh project gốc build sai. Dùng VM học phần trước khi sửa generated code. Generated Verilator code có thể không tương thích mọi version; M5/M1 xác minh.

### 6.2. Các build targets có thật trong `Makefile`

```bash
make clean          # xóa obj, os, dma_testbench, traces .vcd
make os             # build full simulator; dùng linker g++
make all            # alias mặc định tới os
make dma            # build DMA standalone: ./dma_testbench
```

- Full OS link từ `OS_OBJ` (C phần kernel + `Vdma_top` C++ model + user DMA bridge).
- `dma_c_testbench.cpp` được build **hai chế độ khác nhau**: `DMA_MAIN=0` cho `./os`; `DMA_MAIN=1` cho `./dma_testbench`.
- `src/syscall.tbl` được xử lý bằng `src/syscalltbl.sh` thành `src/syscalltbl.lst` cho `syscall.c` (target `syscalltbl.lst` trong Makefile). Không chỉnh tay `.lst` để thêm syscall.
- Các target `make sched` và `make mem` **tồn tại nhưng không phải unit test đáng tin**: rules có object/link phụ thuộc cũ hoặc không nhất quán. Dùng `make os`/`make dma` hoặc test harness riêng, và chỉ sửa Makefile qua M1.
- Nếu cần chỉ định đường Verilator:

```bash
make os VERILATOR_ROOT=/duong/dan/chua/include/verilated.h
# Ví dụ thông thường: /usr/share/verilator
```

**Đừng tự thay `VERILATOR_ROOT` chung** nếu mỗi máy có toolchain khác nhau rồi commit sự thay đổi vào `Makefile` mà không thống nhất.

### 6.3. Baseline command chuẩn — copy một block

```bash
cd /path/to/hk261_ossim_demacOprx
pwd
ls Makefile src include input output

mkdir -p logs
make clean
make os > logs/build_os.log 2>&1
build_os_rc=$?
echo "OS build exit: $build_os_rc"
if [ "$build_os_rc" -eq 0 ]; then
  timeout 30s ./os os_syscall_list > logs/os_syscall_list.log 2>&1
  echo "OS test exit: $?"
  tail -30 logs/os_syscall_list.log
fi

make dma > logs/build_dma.log 2>&1
build_dma_rc=$?
echo "DMA build exit: $build_dma_rc"
if [ "$build_dma_rc" -eq 0 ]; then
  timeout 30s ./dma_testbench 0x1000 0x2000 1024 > logs/dma_standalone.log 2>&1
  echo "DMA test exit: $?"
  tail -30 logs/dma_standalone.log
fi
```

**Lưu ý:** `timeout` trả mã **124** nếu hết thời gian. Với bản starter chưa sửa, việc compile thành công cũng chưa chứng minh run thành công: nhiều function chỉ có TODO và trả giá trị giả; `sched.c:get_mlq_proc()` hiện thiếu `pthread_mutex_unlock()`.

### 6.4. Git workflow không đụng file nhau

```bash
# Trưởng nhóm tạo repo riêng tư/được phép sử dụng từ starter gốc,
# trước hết cần xác nhận quyền sử dụng qua LICENSE/giảng viên.

# Thành viên M3, ví dụ:
git clone <REPO_URL>
cd hk261_ossim_demacOprx
git switch -c feature/m3-paging

# Chỉ sửa file do M3 sở hữu; ví dụ sau khi code:
git add src/mm64.c src/mm.c include/mm.h include/mm64.h include/os-mm.h include/bitops.h
git commit -m "Implement 64-bit page table mapping"
git push -u origin feature/m3-paging

# Trước khi mở PR, tự kiểm tra có đụng file người khác không:
git diff --name-only origin/main...HEAD
```

Branches đề xuất:

```text
main                           # chỉ chứa code đã kiểm tra
feature/m1-scheduler-os
feature/m2-vm-physical
feature/m3-paging64
feature/m4-kernel-syscalls
feature/m5-dma
```

**Quy tắc PR:** Không merge trực tiếp vào `main` nếu chưa build và test phụ thuộc; PR chỉ sửa file owner; API/ABI thay đổi phải nêu rõ cho consumer. M1 điều phối thứ tự merge theo §12, không tự sửa source người khác.

### 6.5. `.gitignore` khuyến nghị — M1 sở hữu file này nếu tạo

```gitignore
/obj/
/os
/dma_testbench
/mem
/sched
/*.vcd
/logs/
*.o
*.out
*.core
```

**Không ignore `src/Vdma_top*` hoặc `include/Vdma_top*` vì đây là mã model cung cấp trong starter và cần để build.** Không bỏ `src/syscall.tbl`/`src/syscalltbl.sh` ra khỏi Git. `src/syscalltbl.lst` là file sinh khi build; nhóm cần quyết định ignore nếu không được starter track.

---

## 7. M1 — SCHEDULER, CPU, LOADER, OS BOOT, BUILD, TỔNG HỢP

> **Tên M1:** `______________________` — **MSSV:** `____________` — **Branch:** `feature/m1-scheduler-os`
> **Phụ trách:** bảo đảm `./os` khởi chạy, load process, dispatch đúng MLQ, time slice, đa CPU; quản lý Makefile, config, cuối cùng ghép nhánh và tổng hợp report.

### 7.1. File sở hữu (chỉ M1 sửa)

- `src/os.c`, `src/cpu.c`, `src/loader.c`, `src/queue.c`, `src/sched.c`, `src/timer.c`.
- `include/os-cfg.h`, `include/cpu.h`, `include/loader.h`, `include/queue.h`, `include/sched.h`, `include/timer.h`.
- `Makefile`, `README.md`, `TODO.md`, `.gitignore` (nếu tạo), `tests/m1/**`, `tests/integration/**`, `docs/m1/**`, `input/test_m1_*`, `input/proc/test_m1_*`.

### 7.2. M1 phải hiểu luồng nào?

```mermaid
flowchart LR
 I["input/<config>"] --> O["os.c: read_config / main"]
 O --> T["timer.c: attach/start/next_slot"]
 O --> L["os.c: ld_routine"]
 L --> LO["loader.c: load(input/proc/*)"]
 LO --> Q["sched.c: add_proc"]
 Q --> EQ["queue.c: enqueue"]
 O --> CR["os.c: cpu_routine"]
 CR --> GP["sched.c: get_proc / put_proc"]
 GP --> RUN["cpu.c: run"]
 RUN --> X["stdout / log process timeline"]
```

### 7.3. TODO chi tiết

- [x] Kiểm tra `read_config()` theo mode hiện tại: nhận đúng time slice, nCPU, số process, RAM/SWAP, arrival time, priority; lỗi input dễ hiểu.
- [x] `queue.c:enqueue()` thêm PCB vào queue, bảo vệ overflow `MAX_QUEUE_SIZE=50`; không mất pointer.
- [x] `queue.c:dequeue()` lấy phần tử hợp lệ (trong từng queue MLQ là xử lý thứ tự theo policy), dịch phần tử/giảm size đúng.
- [x] `queue.c:purgequeue()` xóa đúng PCB được yêu cầu (dùng khi kết thúc/registry nếu cần), kiểm thử không tồn tại.
- [x] `sched.c:init_scheduler()` khởi tạo các queue `MAX_PRIO=140` và slot ban đầu `140 - priority`.
- [x] `sched.c:get_mlq_proc()` implement stateful traversal theo chính sách quota trong PDF §2.1: ưu tiên nhỏ hơn có nhiều slot hơn; không cứ lấy priority nhỏ nhất vĩnh viễn.
- [x] **Sửa lỗi chết chương trình:** `get_mlq_proc()` có `pthread_mutex_lock(&queue_lock)` nhưng không unlock trước return (starter).
- [x] `sched.c:add_mlq_proc()` và `put_mlq_proc()` đưa PCB đúng queue, giữ trạng thái running/ready nhất quán.
- [x] Tránh *same PCB* bị 2 CPU chạy cùng lúc; bảo vệ queue/running list khi đa CPU; xử lý process kết thúc và `free(proc)` an toàn.
- [x] `sched.c:queue_empty()` trả đúng khi không còn process sẵn sàng; kiểm tra điều kiện `done`/còn loader và CPU đang bận.
- [x] `os.c:cpu_routine()` không chờ vô hạn khi `get_proc()==NULL` và loader đã `done`; xử lý `time_left` đúng sau requeue.
- [x] `loader.c:load()` cấp PID/PCB an toàn, parse đủ lệnh, không dùng dữ liệu chưa khởi tạo, validate priority và số instruction.
- [ ] Thống nhất với M4: lệnh `READ` sẽ ghi vào đâu? `cpu.c` hiện truyền `&ins.arg_2`, có thể không đúng ý nghĩa destination register; owner M1 sửa sau khi M4 chốt semantics.
- [ ] Thống nhất với M4: cơ chế registry theo PID và giải phóng PCB; M1 sở hữu `os.c` và vòng đời process, M4 sở hữu struct chung trong `common.h` và syscall handler.
- [ ] Thống nhất với M5: `os.c:co_processor()` chỉ gọi API khởi tạo/callback được M5 cung cấp; không để DMA thread chưa join/cleanup tại shutdown.
- [ ] `Makefile`: build `make os`, `make dma`; link cùng được, không sinh duplicate `main` từ DMA.
- [ ] Duy trì `README.md`, `.gitignore`, bảng kiểm thử integration và nhật ký Gantt.

### 7.4. Đầu vào / đầu ra module

**Input:** `time_slot`, `num_cpus`, `arrival`, `proc path`, `prio`; các PCB từ `loader.c`.
**Output:** PCB lấy ra từ `get_proc()`, chuyển READY→RUNNING→READY/FINISHED, trace `Loaded`, `Dispatched`, `Put process`, `finished`, `CPU stopped` và tiến độ slot.
**Consumer:** M4 nhận lệnh được `cpu.c:run()` gọi; M2/M3 dùng loader tạo `mm`.

### 7.5. Test của M1

**T1. Kiểm thử queue nhỏ, độc lập:** `tests/m1/test_queue.c` dùng vài PCB giả để gọi `enqueue/dequeue/purgequeue`. Expected: FIFO trong cùng priority queue, `size` không âm, không vượt 50, xóa đúng pointer. Có thể build riêng bằng GCC + `src/queue.c`; harness không cần toàn bộ DMA nếu chỉ dùng queue.

**T1b. MLQ quota:** `tests/m1/test_sched.c` xác minh priority 0 nhận đúng 140 lượt quota rồi priority 1 được dispatch. Build cùng `src/sched.c` và `src/queue.c` với pthread.

**T2. MLQ 1 CPU với config có memory line:** tạo `input/test_m1_sched_single` dựa trên `sched_0` và thêm dòng RAM/SWAP. Ví dụ *test mới tự tạo*:

```text
2 1 4
1048576 16777216 0 0 0
0 s0 4
1 s0 4
4 s1 0
5 s0 0
```

Chạy:

```bash
make os
mkdir -p logs
timeout 30s ./os test_m1_sched_single > logs/m1_sched_single.log 2>&1
grep -E 'Loaded|Dispatched|Put process|finished|CPU .*stopped' logs/m1_sched_single.log
```

Expected: 4 process được nạp và hoàn tất, không deadlock, CPU không có 2 process active cùng slot, timeline hợp lý theo time-slice/quota; vẽ Gantt từ log. **Đây là expected goal, không phải output đã kiểm chứng của starter.**

**T3. MLQ nhiều CPU:** `./os os_1_mlq_paging` (4 CPU), nhưng chỉ sau khi M2/M3/M4 đủ ổn định. Expected: không mất/nhân đôi PCB; mọi process kết thúc hoặc lỗi có giải thích; run nhiều lần để phát hiện race.

**T4. Scheduler-only quá trình dài:** `p1s` toàn `calc`, kiểm tra chính xác số instruction/time slices không phụ thuộc memory; tạo input riêng nếu cần.

### 7.6. Bàn giao / báo cáo M1

- [ ] Log T1/T2/T3, bảng PID–priority–arrival–CPU–slice–completion.
- [ ] Gantt diagram theo thời gian mô phỏng (không dùng thời gian thực của Ubuntu).
- [ ] Mô tả policy slot `140 - prio`, các invariant của queue và cơ chế khóa.
- [ ] `make clean && make os && make dma` thành công trên môi trường chuẩn.
- [ ] Hoàn thành việc merge và trích log cho demo toàn hệ thống.

---

## 8. M2 — VIRTUAL MEMORY AREA VÀ PHYSICAL RAM/SWAP

> **Tên M2:** `______________________` — **MSSV:** `____________` — **Branch:** `feature/m2-vm-physical`
> **Phụ trách:** VMA/sbrk, tính hợp lệ vùng nhớ, RAM/SWAP backing store, frame free list, biên truy cập.

### 8.1. File sở hữu

- `src/mm-vm.c`, `src/mm-memphy.c`.
- `include/mem.h` **chỉ khi cần bảo trì legacy** (không sửa `src/mem.c` nếu mode MM64); header riêng do M2 tạo khi cần (`include/mm-physical-api.h` chẳng hạn).
- `tests/m2/**`, `docs/m2/**`, `input/test_m2_*` và `input/proc/test_m2_*`.
- `include/mm.h`, `include/os-mm.h` **do M3 sở hữu**: nếu cần thêm prototype/field phải gửi issue cho M3, không tự sửa.

### 8.2. Luồng M2

```mermaid
flowchart TD
 A["M4: __alloc / M3: vm_map_ram"]
 B["M2 mm-vm.c: get_vma_by_num / inc_vma_limit"]
 C["M3: yêu cầu cấp frame"]
 D["mm-memphy.c: MEMPHY_get_freefp"]
 E["framephy_struct: free_fp_list / used_fp_list"]
 F["MEMPHY_read / MEMPHY_write"]
 G["RAM/SWAP storage[]"]
 A --> B --> C --> D --> E
 D --> F --> G
```

### 8.3. TODO chi tiết

- [ ] `get_vma_by_num()` xử lý danh sách VMA an toàn; kiểm tra `mm`/`mmap`/`vm_next`, không dereference NULL khi id không tồn tại.
- [ ] `get_vm_area_node_at_brk()` hiện trả `newrg` **chưa khởi tạo**; cấp phát region mới, tính giới hạn/alignment và trả pointer hợp lệ hoặc NULL.
- [ ] `validate_overlap_vm_area()` kiểm tra **vùng dự định mở rộng**, không chỉ so các vùng hiện có; từ chối chồng lấn/overflow/invalid range.
- [ ] `inc_vma_limit()` hoàn thành tăng giới hạn VMA/sbrk; quy ước alignment với M3; lỗi phải giữ nguyên trạng thái trước đó.
- [ ] `MEMPHY_format()` tạo danh sách frame hoàn chỉnh, set `fp_next=NULL` và các field ownership; an toàn khi `numfp<=0`.
- [ ] `MEMPHY_get_freefp()` lấy **frame number** thật vào `*retfpn`, cập nhật head của free list, không bỏ mất danh sách, không cấp trùng frame.
- [ ] `MEMPHY_put_freefp()` đưa frame hợp lệ về free list, không duplicate, clear state đúng; thống nhất sở hữu frame (`owner`) với M3.
- [ ] `MEMPHY_read()`/`write()` kiểm tra `mp`, `storage`, `addr < maxsz`; không truy cập quá biên. Chú ý `maxsz` hiện là `int`, kích thước config là `addr_t` 64-bit; thống nhất xử lý size vượt `INT_MAX`.
- [ ] Kiểm tra logic `rdmflg`: hiện `MEMPHY_seq_read/write()` từ chối `!rdmflg` trong nhánh dùng serial — có dấu hiệu đảo điều kiện, cần xác nhận và sửa trong file M2.
- [ ] `init_memphy()` kiểm tra `malloc`, zero-size SWAP, phép nhân/size overflow, lỗi cấp phát, khởi tạo list và trả trạng thái lỗi đúng; các SWAP kích thước 0 trong input phải không làm hỏng toàn OS.
- [ ] `MEMPHY_dump()` triển khai nếu dùng cho evidence, tránh dump 16MB/256MB không cần thiết; chỉ in cửa sổ liên quan.
- [ ] Phối hợp **M3** kiểm thử `__swap_cp_page()` (hàm này nằm trong `src/mm64.c`, **M3 sở hữu**); M2 chịu trách nhiệm bảo đảm `MEMPHY_read/write` hỗ trợ truyền dữ liệu RAM/SWAP đúng biên.
- [ ] Phân tích concurrency trên list frame và byte storage; đồng bộ với M3/M4 để không vừa free vừa DMA đang copy.

### 8.4. Test M2 độc lập

**T1. Frame allocator:** harness `tests/m2/test_memphy.c` khởi tạo `MEMPHY` kích thước `3*4096` với MM64; yêu cầu 3 frame, kiểm tra 3 FPN khác nhau, lần thứ tư trả lỗi, trả lại một frame rồi xin lại, `free_fp_list` không mất node/double free. **Không đòi hỏi MMU/page tables**.

**T2. Byte memory:** ghi/đọc đầu, giữa, cuối vùng hợp lệ; kiểm tra địa chỉ `maxsz` và `maxsz+1` bị từ chối, không segfault.

**T3. Config memory nhỏ (sau tích hợp):**

```bash
make os
timeout 30s ./os os_1_mlq_paging_small_1K > logs/m2_small_1k.log 2>&1
timeout 30s ./os os_1_mlq_paging_small_4K > logs/m2_small_4k.log 2>&1
```

**Chú ý:** mẫu `_small_1K` thực tế RAM=2048B, **nhỏ hơn 1 page 4096B** trong MM64; với page 4KB, kỳ vọng hệ thống **báo lỗi cấu hình/không đủ frame** rõ ràng hoặc xử lý hợp lý theo thiết kế, **không bắt buộc test này thành công**. Mẫu `_small_4K` có đúng 1 frame 4KB, rất dễ hết RAM. Điều quan trọng là không crash, không vòng lặp vô hạn, không truy cập ngoài vùng nhớ. PDF không bắt buộc phải swap thành công mọi trường hợp quá thiếu frame.

### 8.5. Bàn giao M2

- [ ] Mô tả format VMA, sbrk, free-region, free-frame, used-frame, điều kiện hết RAM.
- [ ] Test `MEMPHY_*` chạy độc lập (nếu target Cần thêm build target thì nhờ M1).
- [ ] API frame/byte memory hoàn chỉnh cho M3 và bus adapter M5.
- [ ] Log RAM 2048/4096, phân tích lỗi và kết quả kiểm tra bounds.
- [ ] Diễn giải cơ chế RAM/SWAP và tại sao free region không đồng nghĩa lập tức trả toàn bộ physical page.

---

## 9. M3 — 64-BIT PAGING / MMU / PTE / PAGE TABLE

> **Tên M3:** `______________________` — **MSSV:** `____________` — **Branch:** `feature/m3-paging64`
> **Phụ trách:** kiến trúc PGD/P4D/PUD/PMD/PT, ánh xạ page→frame, dịch VA→PA, phân trang kernel/user, thống kê size/access.

### 9.1. File sở hữu

- `src/mm64.c`, `src/mm.c` (32-bit path, chủ yếu giữ tương thích), `include/mm.h`, `include/mm64.h`, `include/os-mm.h`, `include/bitops.h`.
- `tests/m3/**`, `docs/m3/**`, `input/test_m3_*`, `input/proc/test_m3_*`.
- `src/mm-vm.c`, `src/mm-memphy.c` do M2 sở hữu; `libmem.c` do M4 sở hữu. M3 chỉ gọi các API của họ.

### 9.2. Sơ đồ dịch địa chỉ

```mermaid
flowchart LR
 VA["64-bit VA hợp lệ (57-bit effective)"]
 PGD["PGD bits 56..48"]
 P4D["P4D bits 47..39"]
 PUD["PUD bits 38..30"]
 PMD["PMD bits 29..21"]
 PT["PT bits 20..12"]
 FPN["PTE -> physical frame"]
 PA["PA = FPN * 4096 + offset(11..0)"]
 VA --> PGD --> P4D --> PUD --> PMD --> PT --> FPN --> PA
```

**Lưu ý của source:** `PAGING64_PAGESZ=4096`, các index mỗi cấp 9 bit. `PAGING64_MAX_PGN` trong starter được định nghĩa từ `BIT_ULL(21)` (một giới hạn mô phỏng nhỏ), **không có nghĩa cấp sẵn tất cả page tables cho không gian 57-bit**. Nếu cần không gian lớn, nên cấp sparse/demand page-table như PDF trang 17 khuyến nghị. M3 phải quyết định cách quản lý con trỏ/entry phù hợp độ rộng địa chỉ, báo rõ hạn chế giả lập.

### 9.3. TODO chi tiết

- [ ] `get_pd_from_address()` và `get_pd_from_pagenum()` đúng cho 5 cấp, có test địa chỉ biên và canonical address; kiểm tra các bit 63..57 theo quy tắc canonical. Lưu ý `mm64.h` có macro `PAGING64_ADDR_OFFST` đang tham chiếu một vài tên macro `PAGING_ADDR_*` legacy; kiểm tra trước sử dụng.
- [ ] `init_mm()` tạo/zero page-table root thực, tạo `vm_area_struct vma0`, set `vm_next`, `vm_mm`, `mm->mmap`, `symrgtbl`, `fifo_pgn`, `kcpooltbl` đúng; hiện thiếu khởi tạo và có thể dẫn đến uninitialized pointer.
- [ ] `pte_get_entry()` trả **giá trị PTE tại địa chỉ index**; starter cấp con trỏ dummy rồi return **địa chỉ của biến con trỏ cục bộ** (`&pte`) ép sang số, hoàn toàn không phải PTE hợp lệ.
- [ ] `pte_set_fpn()`, `pte_set_swap()`, `pte_set_entry()` tìm đúng PTE tương ứng qua 5 cấp, tạo node nếu policy cho phép, set bit present/swapped/dirty/FPN/swap offset đúng. Không viết vào vùng `malloc` dummy bị mất pointer.
- [ ] `vmap_pgd_memset()` ánh xạ/khởi tạo page table trong phạm vi hợp lệ; không memset nhầm page table của process khác.
- [ ] `alloc_pages_range()` xin đủ frame từ M2 (có rollback nếu xin được vài frame rồi thiếu), không dùng `addr_t` unsigned để trộn sentinel số âm mơ hồ.
- [ ] `vmap_page_range()` ánh xạ danh sách frame vào VA range, cập nhật `ret_rg` và ownership. Check alignment, overflow, page count.
- [ ] `vm_map_ram()` điều phối frame + mapping; xử lý khi RAM không đủ, không hứa swap trừ khi đã implement; lời chú thích starter cảnh báo vòng lặp vô hạn nếu xin quá nhiều frame.
- [ ] Phân biệt `caller->mm` cho userspace và `krnl_t`/kernel mapping cho kernel; phần nào được share giữa process phải nhất quán. Không cho user sửa PTE kernel.
- [ ] `__swap_cp_page()` trong `mm64.c` copy đúng dữ liệu frame RAM↔SWAP qua API M2, validate size/thiết lập page size; starter dùng 4096 ở cả nhánh `#ifdef/#else`, cần kiểm tra.
- [ ] `print_pgtbl()` log thực sự các entry cần kiểm tra; tránh in dump của không gian địa chỉ cực lớn.
- [ ] Khớp PTE flags với `include/mm.h` và thuyết minh *32-bit PTE metadata* của PDF trang 18; nếu dùng 64-bit entry, phải bảo đảm flags/mask vẫn có ý nghĩa rõ.
- [ ] Cung cấp translation API an toàn cho M4/M5, tránh để bus DMA đọc thẳng virtual address.
- [ ] Đo **số lần truy cập bộ nhớ trong page walk** (đề bắt buộc báo cáo) và **bytes cấp cho các page-table levels**; giải thích sparse/demand vs cấp phát sẵn.

### 9.4. Test M3 độc lập và tích hợp

**T1. Address splitting (harness):** lấy ví dụ trong PDF tr. 17 `0x39ffe1d9c9000`, so sánh các chỉ số: PGD=`0x03`, P4D=`0x13f`, PUD=`0x1f8`, PMD=`0x0ec`, PT=`0x1c9`; offset=`0x000`. Đây là ví dụ **theo PDF**; harness tự kiểm tra bit shifts/masks trước khi kiểm tra mapping.

**T2. PTE lifecycle (harness):** map 2 VA pages sang 2 frame khác nhau, đọc lại PTE, kiểm tra `present`, đọc hai byte ở đầu/cuối trang, invalid/unmapped page trả lỗi, không tạo page ngầm khi chỉ đọc nếu policy không cho.

**T3. Multi-process isolation:** hai PCB có cùng virtual address nhưng mapping đến các frame khác, ghi A không làm thay đổi giá trị của B. Kernel mapping (nếu hiện thực dùng chung) xuất hiện nhất quán giữa các process.

**T4. Page boundary:** thử VA `0xFFF`, `0x1000`, `0x1001`; kiểm tra offset, boundary, cross-page và translate sang physical byte offset. Mỗi syscall/DMA copy xuyên trang phải được validate từng đoạn.

**T5. Full OS (sau M2/M4):**

```bash
make os
timeout 30s ./os os_1_singleCPU_mlq_paging > logs/m3_paging_single.log 2>&1
```

Expected: page table được tạo thật, ALLOC/WRITE/READ không dereference pointer dummy; xuất log mapping, PTE và thống kê truy cập; nếu test input có thao tác không hợp lệ thì báo lỗi đúng, không silently succeed.

### 9.5. Bàn giao M3

- [ ] Ví dụ dịch một địa chỉ 57-bit đầy đủ các index, PTE/FPN/offset.
- [ ] Bảng số node từng level, tổng dung lượng page tables đã cấp (bytes), số lần truy cập bộ nhớ cho một lookup/thống kê run.
- [ ] API translate/map cho M4 và tiêu chuẩn bus addressing cho M5.
- [ ] Test isolated virtual address, test PTE present/swapped, test canonical invalid.
- [ ] Sơ đồ multi-level paging và giải thích trade-off của paging nhiều cấp.

---

## 10. M4 — LIBMEM, USER/KERNEL, SYSTEM CALL, MEMORY INTEGRATION

> **Tên M4:** `______________________` — **MSSV:** `____________` — **Branch:** `feature/m4-kernel-syscalls`
> **Phụ trách:** lời gọi cấp phát/truy xuất bộ nhớ cho process, phân cách user/kernel, syscall dispatcher/handler, phối hợp kết quả giữa M1/M2/M3/M5. **Chỉ M4 sửa `libmem.c`.**

### 10.1. File sở hữu

- `src/libmem.c`, `src/libstd.c`, `src/sys_mem.c`, `src/syscall.c`, `src/sys_listsyscall.c`, `src/syscall.tbl`, `src/syscalltbl.sh`.
- `include/common.h`, `include/libmem.h`, `include/syscall.h`.
- `tests/m4/**`, `docs/m4/**`, `input/test_m4_*`, `input/proc/test_m4_*`.
- `src/os.c` thuộc M1; nếu M4 cần PID registry hoặc kernel init sửa `os.c`, M4 gửi yêu cầu chức năng cho M1.

### 10.2. Luồng thao tác và đường syscall

```mermaid
flowchart TD
 CPU["M1 cpu.c: run()"]
 LIB["M4 libmem.c: liballoc/libread/libwrite/libkmem... "]
 USER["M4 libstd.c: libsyscall(PID,...) hoặc libmem.c gọi _syscall"]
 TAB["M4 syscall.c: _syscall() + src/syscall.tbl"]
 HAND["M4 sys_mem.c: __sys_memmap(krnl,pid,regs)"]
 REG["Registry: lookup PID bằng kernel-held reference — M1/M4"]
 PT["M3: paging map/translate"]
 VMA["M2: VMA + MEMPHY"]
 CPU --> LIB
 LIB --> USER
 USER --> TAB --> HAND --> REG
 HAND --> PT
 HAND --> VMA
 LIB --> PT
 PT --> VMA
```

**Existing actual syscall table** (`src/syscall.tbl`):

```text
0    listsyscall    sys_listsyscall
17   memmap         sys_memmap
```

`syscall.tbl` → `syscalltbl.sh` → `src/syscalltbl.lst` (generated) → switch dispatch `_syscall()` → `__sys_*`. Syscall 101 và 440 **chưa có**; không lấy sample có sẵn để khẳng định custom handler đã chạy.

### 10.3. TODO chi tiết: user memory

- [ ] `liballoc()`/`__alloc()` nhận size/rgid hợp lệ, 0 hoặc negative/overflow xử lý đúng, kết nối M2 VMA và M3 page mapping. Không giả định syscall 17 tăng thành công khi handler chỉ return 0.
- [ ] `get_symrg_byid()` đang check `rgid > PAGING_MAX_SYMTBL_SZ`, trong khi chỉ số `0..PAGING_MAX_SYMTBL_SZ-1`; sửa lỗi **off-by-one**.
- [ ] `get_free_vmrg_area()` (được định nghĩa ở cuối **`libmem.c`**, thuộc M4) tìm vùng trống, kiểm tra khả năng tái sử dụng phù hợp với VMA do M2 quản lý.
- [ ] `__free()`/`libfree()` đưa region về free list đúng, không double-free, không free region đang được DMA sử dụng.
- [ ] `__read()` và `__write()` xác nhận region ID, offset, memory permission; kiểm tra `offset < region_length`. **Starter dùng lẫn `caller->mm` và `caller->krnl->mm`**, có nguy cơ phá process isolation.
- [ ] `pg_getpage()` xử lý PTE present/not-present; liên kết M3, M2, syscall swap nếu cần. Không dùng nhầm `PAGING_PGN` và `PAGING_PAGESZ` 32-bit trong mode MM64.
- [ ] `pg_getval()`/`pg_setval()` tính đúng page number, offset, physical address và gọi `MEMPHY_read/write` qua kernel API; source hiện để `TODO` ở phần đọc/ghi byte thực.
- [ ] `libread()`/`libwrite()` thống nhất với M1 về semantics destination: đọc vào process register hay biến instruction? **Không để kết quả chỉ được ghi vào `ins.arg_2` local mà người dùng kỳ vọng `proc->regs[]`.**
- [ ] Tất cả hàm trả đúng trạng thái success/failure; không `return 0` giả khi chưa đọc/ghi dữ liệu.
- [ ] `find_victim_page()`, FIFO/swapping ở phần cuối `libmem.c`: chỉ implement theo yêu cầu được giảng viên xác nhận; nếu không bắt buộc vẫn phải xử lý thiếu RAM an toàn.

### 10.4. TODO chi tiết: kernel memory và copy

- [ ] `libkmem_malloc()`/`__kmalloc()` triển khai vùng kernel allocator **cấp phát vật lý liên tục** theo PDF; không coi user region là kernel memory.
- [ ] `__read_user_mem()`, `__write_user_mem()` chỉ nhận user range hợp lệ; check process/region/range.
- [ ] `__read_kernel_mem()`, `__write_kernel_mem()` chỉ truy cập kernel range trong ngữ cảnh đặc quyền; không cho user direct-call tùy ý.
- [ ] `libkmem_copy_from_user()`/`libkmem_copy_to_user()` truyền đúng chiều dữ liệu, kiểm tra **cả 2 buffer** và length, không đọc/ghi một phần trước khi xác minh nếu policy yêu cầu nguyên tử.
- [ ] `libmem_dma_memcpy()` validate 2 vùng nguồn/đích, length/offset, page boundaries, quyền truy cập; chuẩn hóa physical/bus addresses rồi gọi `do_dma()` của M5; chờ/nhận completion theo API đã khóa.
- [ ] `libmem.c` có `mmvm_lock`, `kmm_lock`: thiết kế lock hierarchy với M2/M3/M5; tránh deadlock do syscall gọi lại VM khi mutex đang giữ.

### 10.5. TODO chi tiết: syscall và bảo vệ PCB

- [ ] `sys_mem.c:__sys_memmap()` **bỏ PCB dummy** được tạo bằng `malloc` hiện tại; resolve caller bằng **PID do kernel registry quản lý**, không chuyển pointer PCB userspace trực tiếp qua boundary.
- [ ] `__sys_memmap()` kiểm tra `memop`, tham số, quyền, PTE/frame validity, propagate lỗi `MEMPHY_*`, `inc_vma_limit`, `vmap_pgd_memset`, `__mm_swap_page`.
- [ ] `libstd.c:libsyscall()` truyền đúng a1..a3 và giá trị trả về; nếu handler cần hơn 3 args, thống nhất ABI trước; không lộ kernel pointer cho user.
- [ ] `syscall.c` giữ bảng syscall thống nhất với `syscall.tbl`; syscall không biết phải báo unsupported/error rõ, **không return 0 gây hiểu nhầm là thành công**.
- [ ] Kiểm tra rằng `src/syscalltbl.lst` được Makefile tạo trước `syscall.c` compile; test list phải in tên syscall thật.
- [ ] Nếu giảng viên yêu cầu custom syscall 101 hoặc 440: M4 đăng ký unique index, handler riêng trong file M4 sở hữu, nhờ M1 cập nhật Makefile nếu có thêm `.c` mới.
- [ ] Phối hợp M1 về `include/common.h`: struct kernel registry và PCB lifetime, tránh giữ con trỏ đến PCB đã `free`.

### 10.6. Test M4

**T1. Syscall list chuẩn (chạy sớm nếu môi trường và M1 scheduler đã ổn):**

```bash
make os
timeout 30s ./os os_syscall_list > logs/m4_list.log 2>&1
grep -E 'sys_listsyscall|sys_memmap|CPU .*stopped' logs/m4_list.log
```

Expected: ít nhất bảng có `0-sys_listsyscall`, `17-sys_memmap`; không giả định format tự đổi khi thêm syscall. File `input/proc/sc1` là `syscall 0`.

**T2. Memory alloc/write — test file `os_syscall` / `sc2`:** `sc2` thực hiện `alloc 100 1`, `write 80 1 0`, `write 48 1 1`, `write -1 1 2`, `syscall 101 1`. Đây là **test pha trộn**; 101 không có trong bảng nên **chỉ xác nhận được phần alloc/write nếu có log/readback riêng**. Không xem dòng kết thúc process là bằng chứng syscall 101 đúng.

**T3. User/kernel test tích hợp:** dùng `input/os_2_singleCPU_mlq_paging` (chạy `m2s`: `kmalloc`, `dma_memcpy`, `copy_from_user`, `copy_to_user`) **sau khi M2/M3/M5 sẵn sàng**. Cần kiểm tra chính xác dữ liệu trước/sau và cả trường hợp truy cập bị cấm. `m2s` hiện chứa `free 3` dù không thấy lệnh `alloc  ... 3` trực tiếp; cần phân tích semantics trước khi mặc định cả test là positive.

**T4. Negative tests tự tạo:** free vùng chưa cấp, offset vượt vùng, copy với source/dst không hợp lệ, user read vào kernel; expected **lỗi có kiểm soát, không segmentation fault và không thay đổi vùng đích**.

**T5. PID lookup:** 2 process đang hoạt động; request syscall từ PID A không được xử lý bằng PCB của PID B; sau khi process A kết thúc, lookup A trả invalid, không còn dangling pointer.

### 10.7. Bàn giao M4

- [ ] Bảng syscall thật, cách arg được copy, sơ đồ PID-lookup bảo vệ kernel.
- [ ] Demo vùng user bị từ chối truy cập kernel, còn `copy_from_user`/`copy_to_user` hợp lệ thành công.
- [ ] Log ALLOC/FREE/READ/WRITE với data assert; error codes có ý nghĩa.
- [ ] Bridge `libmem_dma_memcpy → do_dma` cho M5, không duplicate implementation.
- [ ] Viết phần báo cáo user/kernel isolation, syscall design, synchronization, ưu/nhược điểm syscall thống nhất.

---

## 11. M5 — DMA CO-PROCESSOR, VERILATOR, SYSTEM BUS

> **Tên M5:** `______________________` — **MSSV:** `____________` — **Branch:** `feature/m5-dma`
> **Phụ trách:** DMA RTL model đã cung cấp, testbench riêng, C/C++ bridge, bus address mapping của OS, async/completion/IRQ/error.

### 11.1. File sở hữu

- `src/dma_c_testbench.cpp`, `src/dpi_rtl.cpp`, `src/sysbus.c`.
- `include/dma.h`, `include/dpi_rtl.h`, `include/sysbus.h`.
- `tests/m5/**`, `docs/m5/**`, `input/test_m5_*`, `input/proc/test_m5_*`.
- `src/Vdma_top*` và `include/Vdma_top*` là generated model **read-only**, không thuộc file cần tự viết. `src/os.c` do M1 sở hữu, `src/libmem.c` do M4 sở hữu.

### 11.2. Sơ đồ standalone DMA vs DMA trong OS

```mermaid
flowchart TD
 A["Standalone: ./dma_testbench src dst len"]
 B["M5: dma_c_testbench.cpp, DMA_MAIN=1"]
 C["M5: sysbus.c — memory_bank 1 MiB riêng"]
 D["M5: dpi_rtl.cpp — Verilated Vdma_top"]
 E["DPI callbacks: read/write memory bank"]
 F["Log Before/After + rtl_trace.vcd"]
 A --> B --> C
 B --> D --> E --> C
 B --> F

 G["Full OS: input/proc/m2s -> cpu.c"]
 H["M4: libmem_dma_memcpy"]
 I["M3/M2/M4: validate + VA->PA + user/kernel rights"]
 J["M5: do_dma -> RTL / bus adapters"]
 K["RAM thực của simulator: krnl_t / memphy"]
 L["Completion/error -> OS / process"]
 G --> H --> I --> J --> K
 J --> L
```

**Chức năng standalone khác full OS:** `memory_bank_init(1024*1024)` chỉ phục vụ testbench riêng. Ở full OS, `sysbus.c` phải dùng bridge đến memory của simulator (sau khi M2/M3/M4 thống nhất), không được tiếp tục coi bank testbench là RAM của process.

### 11.3. TODO chi tiết

- [ ] Cài/chốt Verilator tương thích model `Vdma_top` đã sinh; không tự thay RTL/generate mới nếu chưa được phép.
- [ ] Giữ build mode `DMA_MAIN=1` (standalone) và `DMA_MAIN=0` (embedded vào `os`); `do_dma()` phải export đúng `extern "C"` để linker C gọi được.
- [ ] `dpi_rtl.cpp:rtl_dma_init_simulation()` khởi tạo model, reset, trace; `rtl_dma_cleanup_simulation()` giải phóng đúng khi shutdown.
- [ ] `dpi_rtl_dma_copy()` gửi descriptor source/destination/length, clock simulation, quan sát `ch_done`, `ch_error`, giới hạn cycles, timeout; báo lỗi đúng.
- [ ] `src/sysbus.c` hiện `memory_bank_get_ptr()` chỉ check `offset >= size`, còn `dpi_bank_read32_legacy()`/`write32_legacy()` đọc/ghi 4 byte; phải check **offset + 4 <= size**, NULL, overflow, alignment/endianness theo contract.
- [ ] `dma_c_testbench.cpp:dpi_dma_copy()` hiện **ghi pattern vào source buffer mỗi lần copy**; giữ pattern preparation **chỉ cho standalone test**, không được ghi đè dữ liệu người dùng ở full OS.
- [ ] Xử lý `src == NULL`/`dst == NULL`, length 0/too large, vùng tràn RAM, copy xuyên nhiều page, nguồn và đích overlap theo policy đã thống nhất.
- [ ] Khi standalone, dữ liệu `dst[i] == src[i]` phải đúng **sau DMA RTL**, không dùng `memcpy()` CPU để giả hoàn thành.
- [ ] `sysbus.c` hiện callback `dma_done_callback()` chỉ `printf("DMA completed")`; cần cơ chế đồng bộ/callback signal phù hợp với M1/M4 để OS nhận kết quả **asynchronous**, không chỉ in log.
- [ ] Phân biệt **CPU access thông qua MMU** và **co-processor access tới memory qua bus**; chuẩn hóa mapping nguồn/đích, privilege check qua M4 và physical RAM API qua M2/M3.
- [ ] Thread safety: `top`, `context`, `tracer` là biến static dùng chung; không gọi nhiều DMA operation đồng thời làm hỏng RTL state, phải có queue/lock/serialization phù hợp.
- [ ] Tạo evidence IRQ/completion/bus read-write; nếu cần dùng `rtl_trace.vcd` và GTKWave với `ch_done`, `ch_error`, `clk`, `rst_n`, `desc_valid`, `ch_enable`.
- [ ] M1 sửa `os.c:co_processor()` để tích hợp worker/callback; M4 sửa `libmem.c` gọi API của M5. **M5 không trực tiếp sửa `os.c` hoặc `libmem.c`.**

### 11.4. Test M5

**T1. Standalone mặc định:**

```bash
make dma
timeout 30s ./dma_testbench > logs/m5_dma_default.log 2>&1
```

**T2. Standalone truyền tham số:**

```bash
timeout 30s ./dma_testbench 0x1000 0x2000 1024 > logs/m5_dma_1024.log 2>&1
```

**Expected:** `src` và `dst` trong bank testbench hợp lệ; dữ liệu 1024 byte copy đúng; `ch_done` được assert; error/exit code thành công. Đọc log before/after và nếu cần `.vcd`. Không tuyên bố **async OS đạt** chỉ bằng test standalone.

**T3. Negative DMA standalone (tự thêm harness):** source hoặc destination gần cuối 1MiB nhưng length vượt biên; size 0; khoảng địa chỉ giao nhau; expected mã lỗi, không crash, không ghi ngoài bank.

**T4. Tích hợp OS một CPU:**

```bash
make os
timeout 30s ./os os_2_singleCPU_mlq_paging > logs/m5_dma_os_1cpu.log 2>&1
```

**T5. Tích hợp OS bốn CPU:**

```bash
timeout 30s ./os os_2_mlq_paging > logs/m5_dma_os_4cpu.log 2>&1
```

**Expected:** `m2s` sinh request DMA qua `libmem_dma_memcpy`, `do_dma`, bridge bus, actual memory; log có transfer accepted/finished/error, dữ liệu đích khớp nguồn, không race/corrupt. Đây là bài thử cần M1–M4 hoàn thiện, không thể nghiệm thu riêng M5 nếu thiếu interfaces.

### 11.5. Bàn giao M5

- [ ] Standalone DMA log và/hoặc waveform chứng minh RTL hoạt động.
- [ ] Bảng register/signal liên quan descriptor và callback, số cycles, trạng thái DONE/ERROR.
- [ ] Interface C ABI, bus read/write, cách xử lý length và page boundary.
- [ ] Test end-to-end dùng RAM hệ mô phỏng **không dùng memory bank giả**.
- [ ] Phân tích rõ asynchronous khác synchronous: CPU không phải tự copy từng byte, completion được thông báo sau khi DMA xong.
- [ ] Report giải thích 3 điểm co-processor: async 1 điểm, CPU→MMU addressing 1 điểm, DMA→bus memory 1 điểm.

## 12. PHƯƠNG ÁN KIỂM THỬ TỔNG HỢP: INPUT → SRC → OUTPUT → PASS/FAIL

> **Mục đích:** khi giảng viên hỏi “test này chạy qua hàm nào?”, mỗi thành viên phải giải thích được đường đi, thay vì chỉ đưa screenshot terminal. Mọi test cần lưu: file input, lệnh chạy, môi trường, source route, log, expected invariant và kết luận PASS/FAIL/BLOCKED.

### 12.1. Một test chạy thật theo thứ tự nào? Ví dụ `os_syscall_list`

```mermaid
sequenceDiagram
  participant U as Terminal
  participant O as M1: os.c
  participant L as M1: loader.c
  participant S as M1: sched.c/queue.c
  participant C as M1: cpu.c
  participant X as M4: libstd.c/syscall.c
  participant H as M4: sys_listsyscall.c
  U->>O: ./os os_syscall_list
  O->>O: read_config(input/os_syscall_list)
  O->>S: init_scheduler()
  O->>L: ld_routine() gọi load(input/proc/sc1)
  L-->>O: PCB(pid=1, code=[syscall 0])
  O->>S: add_proc(PCB)
  O->>S: cpu_routine()->get_proc()
  S-->>O: PCB được chọn
  O->>C: run(PCB)
  C->>X: libsyscall(PCB,0,...)
  X->>X: _syscall(krnl, pid, 0, regs)
  X->>H: __sys_listsyscall(...)
  H-->>U: 0-sys_listsyscall, 17-sys_memmap
  C-->>O: instruction completed
  O-->>U: Process finished / CPU stopped
```

**Đầu vào thực tế:** `input/os_syscall_list` trỏ tới `input/proc/sc1`.
**Đầu ra đối chiếu:** `output/os_syscall_list.output` là mẫu **thông tin**; log mới lưu `logs/t12_syscall_list.log`.

```bash
make os
timeout 30s ./os os_syscall_list > logs/t12_syscall_list.log 2>&1
cat logs/t12_syscall_list.log
```

**Pass khi:** chương trình được build, có danh sách syscall chính xác (0 và 17 theo bảng hiện tại), process hoàn tất và CPU dừng; không timeout/segfault. **Fail/Blocked khi:** scheduler vẫn không hoạt động, missing Verilator header, hoặc syscall không được dispatch. Nêu cụ thể nguyên nhân, không tự đánh dấu pass.

### 12.2. Ví dụ workload memory `m0s`

`input/proc/m0s`:

```text
1 6
alloc 300 0
alloc 100 1
free 0
alloc 100 2
write 102 1 20
write 1 2 1000
```

**Luồng logic:** `os.c` đọc config → `loader.c` load `m0s` → `sched.c` dispatch → `cpu.c:run()` thấy ALLOC/FREE/WRITE → `libmem.c` xử lý region/offset → `mm-vm.c` xử lý VMA → `mm64.c` ánh xạ page → `mm-memphy.c` quản lý frame/byte RAM → trả status → CPU requeue/finish → log. Trường hợp `write 1 2 1000` có offset 1000 lớn hơn vùng alloc 100 byte: **đây là case cần kiểm tra lỗi bounds**, không được viết bừa vượt region.

**Ví dụ config để chỉ chạy m0s** (test mới M4 sở hữu: `input/test_m4_m0_only`):

```text
2 1 1
1048576 16777216 0 0 0
0 m0s 10
```

```bash
make os
timeout 30s ./os test_m4_m0_only > logs/t12_m0_only.log 2>&1
```

**Quan sát:** lần `alloc 100 2` sau `free 0` có thể tái dùng khoảng trống ở vùng 300 byte; `write` ra ngoài region phải báo lỗi có kiểm soát. Không bắt buộc địa chỉ VMA phải cố định nếu allocator dùng policy khác, nhưng không được overlap vùng đang sống.

### 12.3. Ví dụ DMA `m2s`

`input/proc/m2s` có lệnh:

```text
kmalloc 200 2
dma_memcpy 1 2 0 4
copy_from_user 1 4 0 3
kmalloc 200 4
copy_to_user 3 4 0 3
```

**Luồng mục tiêu:**

```mermaid
sequenceDiagram
  participant C as M1 cpu.c
  participant L as M4 libmem.c
  participant MM as M3 mm64.c
  participant RAM as M2 mm-memphy.c
  participant D as M5 do_dma / RTL
  C->>L: DMA_MEMCPY(source_region,dst_region,off,size)
  L->>MM: kiểm tra VA->physical frame(s)
  MM->>RAM: kiểm tra frame backing
  RAM-->>MM: physical mapping
  MM-->>L: translated spans + access status
  L->>D: submit DMA với bus address hợp lệ
  D->>RAM: đọc source và ghi destination qua bus callbacks
  D-->>L: completion/error event
  L-->>C: status / signal theo API thống nhất
```

**Đặc điểm:** trong starter, đường từ `libmem_dma_memcpy()` sang `do_dma()` đang comment/`TODO`, `dpi_dma_copy()` dùng memory bank testbench hoặc NULL trong full OS; **chưa hoàn chỉnh**. Bởi vậy thấy dòng `CPU stopped` không đủ chứng minh DMA/permission đúng.

```bash
make os
timeout 30s ./os os_2_singleCPU_mlq_paging > logs/t12_dma_os.log 2>&1
```

**Pass khi:** trước transfer nguồn chứa dữ liệu đã biết; sau transfer đích đúng từng byte; source không bị pattern testbench ghi đè; báo hoàn tất đúng; thao tác copy qua user/kernel hợp lệ và invalid case bị từ chối; không hỏng dữ liệu process khác.

### 12.4. Ma trận test nhóm — thứ tự chạy và điều kiện nghiệm thu

| ID | Loại | Ai sở hữu test | Input/cách chạy | Tiêu chí PASS chính | Phụ thuộc |
|---|---|---|---|---|---|
| B0 | Build smoke | M1 | `make clean && make os && make dma` | 2 executable được link; không thiếu header/lib | Verilator |
| S1 | Queue unit | M1 | `tests/m1/test_queue.c` | FIFO, size, purge, overflow | M1 |
| S2 | Scheduler 1 CPU | M1 | `./os test_m1_sched_single` | no deadlock; Gantt hợp time slice | M1, environment |
| S3 | Scheduler 4 CPU | M1 | `./os os_1_mlq_paging` | không dispatch trùng PCB, eventually finish | M1–M4 |
| P1 | Physical frames | M2 | `tests/m2/test_memphy.c` | all frames unique, exhaustion, reuse | M2 |
| P2 | RAM bounds | M2 | M2 test harness | OOB trả lỗi, không segfault | M2 |
| P3 | RAM nhỏ | M2 | `./os os_1_mlq_paging_small_1K` | fail gracefully nếu RAM < 4096, không hang | M1–M4 |
| T1 | 5-level split | M3 | `tests/m3/test_addr64.c` | index và offset đúng, canonical check | M3 |
| T2 | PTE mapping | M3 | M3 test harness | mapped/unmapped, 2 process isolation | M2+M3 |
| T3 | Page table stats | M3 | `./os os_1_singleCPU_mlq_paging` | thống kê dung lượng/truy cập có diễn giải | M1–M4 |
| K1 | Syscall list | M4 | `./os os_syscall_list` | syscall 0,17 liệt kê đúng | M1/M4 |
| K2 | Memory values | M4 | `./os test_m4_m0_only` | alloc/free/read/write đúng, OOB bị từ chối | M1–M4 |
| K3 | Kernel protection | M4 | M4 test chương trình tự tạo | user trực tiếp kernel bị lỗi, copy API hợp lệ | M1–M4 |
| D1 | DMA standalone | M5 | `./dma_testbench 0x1000 0x2000 1024` | RTL copies đúng; exit success | M5/Verilator |
| D2 | DMA OS 1 CPU | M5 | `./os os_2_singleCPU_mlq_paging` | dữ liệu thật + completion | M1–M5 |
| D3 | DMA OS 4 CPU | M5 | `./os os_2_mlq_paging` | no corruption/race, completion | M1–M5 |
| I1 | End-to-end | M1 | toàn bộ input phù hợp MM64 | không crash/deadlock; kết quả giải thích được | All |
| I2 | Stress/repeated | M1 | chạy nhiều lần các config 4 CPU | không có lỗi ngẫu nhiên/treo | All |

**Mẫu kết quả kiểm thử cần ghi trong `docs/mX/STATUS.md`:**

```markdown
### Test ID: D2 — DMA OS 1 CPU
- Owner: M5 / Họ tên / MSSV
- Commit tested: <SHA>
- Environment: Ubuntu <ver>, GCC <ver>, Verilator <ver>
- Command: timeout 30s ./os os_2_singleCPU_mlq_paging
- Input: input/os_2_singleCPU_mlq_paging + input/proc/m2s
- Call path: cpu.run -> libmem_dma_memcpy -> do_dma -> DPI -> MEMPHY
- Expected: destination == source, ch_done/event, valid access
- Observed: <tóm tắt kết quả thật>
- Evidence: docs/m5/evidence/... (không giả định có sẵn)
- Result: [ ] PASS [ ] FAIL [ ] BLOCKED
- Blocker/issue URL: <...>
```

### 12.5. Lưu log đúng cách, không ghi đè reference output

```bash
mkdir -p logs

# Lưu cả stdout và stderr
timeout 30s ./os os_1_singleCPU_mlq_paging > logs/single.log 2>&1
rc=$?
echo "rc=$rc"

# Tìm các dòng quan trọng
grep -E 'Loaded|Dispatched|Put process|finished|CPU .*stopped' logs/single.log

# Lưu bản có cả địa chỉ/trace để điều tra
grep -Ei 'alloc|free|swap|pte|page|DMA|error|invalid' logs/single.log
```

Đừng dùng `grep` đơn lẻ để quyết định PASS: grep trả 1 nếu không match, trong khi chương trình có thể vẫn chạy đúng nhưng thiếu log. Kết luận pass phải dựa trên **assertion/giá trị** hoặc review evidence.

### 12.6. Công cụ debug và lỗi thường gặp

| Triệu chứng | Nguyên nhân có thể | Owner kiểm tra trước |
|---|---|---|
| `verilated.h: No such file or directory` | Thiếu Verilator dev headers / sai `VERILATOR_ROOT` | M5 + M1 toolchain |
| `pthread_mutex_lock` đứng vĩnh viễn | `get_mlq_proc` không unlock / lock order sai | M1, phối hợp M4 |
| `Cannot find configure file at input/input/...` | Truyền cả `input/` cho `./os` | Người chạy test |
| Parse sai `sched` hoặc crash | Config legacy thiếu dòng RAM/SWAP | M1 |
| Segmentation fault từ `init_mm()` | page-table/VMA chưa init, PTE dummy, NULL ptr | M3 |
| Allocation trả 0 nhưng memory không có | Hàm TODO trả success giả / syscall 17 fail ignored | M4 + M2/M3 |
| READ/WRITE của process A ảnh hưởng B | Dùng `krnl->mm` thay vì per-process `caller->mm` | M4 + M3 |
| Frame bị cấp trùng / free list hỏng | `MEMPHY_get_freefp` chưa cập nhật list | M2 |
| DMA standalone chạy, OS DMA không có dữ liệu | Bus bank riêng chưa kết nối OS RAM | M5 + M2/M3/M4 |
| DMA copy hỏng nguồn | `dpi_dma_copy` ghi test pattern vào source trong OS mode | M5 |
| `syscall 440` chạy không in gì | 440 không có trong `src/syscall.tbl` | M4 |
| Kích thước RAM 2048 không tạo được frame 4096 | Config nhỏ hơn 1 page của MM64 | M2/M3; báo lỗi đúng |
| Hệ điều hành không dừng sau load xong | Sai điều kiện `done`, queue tracking, CPU loop | M1 |

### 12.7. Cách dựng Gantt chart từ log

Tạo bảng phân tích từ các dòng `Time slot`, `Dispatched process`, `Put process`, `finished`:

| Slot bắt đầu | Slot kết thúc | CPU | PID | Live priority | Lý do rời CPU |
|---:|---:|---:|---:|---:|---|
| `__` | `__` | `0` | `__` | `__` | slice hết / process finish |
| `__` | `__` | `1` | `__` | `__` | slice hết / process finish |

Vẽ trục X là **slot mô phỏng**, mỗi CPU một hàng; gắn PID và priority. Dùng log thực tế, **không chế tác một Gantt cố định** từ ví dụ vì loader/scheduler concurrent có thể đổi thứ tự. M1 giải thích tại sao mỗi priority được phân quota `MAX_PRIO-prio` và tại sao multi-CPU có nhiều timeline hợp lệ.

---

## 13. LỘ TRÌNH TÍCH HỢP — AI PHẢI XONG TRƯỚC AI?

### 13.1. Dependency graph

```mermaid
flowchart TD
 Z["G0: Môi trường / Makefile / format config — M1"]
 A["G1: Chốt hợp đồng API — tất cả"]
 S["M1: Scheduler/CPU/loader"]
 V["M2: VMA + MEMPHY"]
 P["M3: 64-bit page tables"]
 K["M4: libmem + syscalls + protection"]
 D["M5: standalone DMA"]
 D2["M5: DMA bus kết nối OS"]
 I["Full integration: 1 CPU → 4 CPU"]
 R["Report / demo / submission"]
 Z --> A
 A --> S
 A --> V
 A --> P
 A --> K
 A --> D
 V --> P
 V --> K
 P --> K
 P --> D2
 V --> D2
 K --> D2
 S --> I
 K --> I
 D --> D2
 D2 --> I
 I --> R
```

Đây là **dependency của checkpoint chạy được**, không yêu cầu M3/M4/M5 đợi M2 hoàn thiện toàn bộ mới bắt đầu code. Có thể phát triển song song bằng stub/mock **trong test riêng**, nhưng không merge stub “return success giả” vào `main`.

### 13.2. Các cổng nghiệm thu (milestones)

**G0 — Baseline / environment**

- [ ] M1 xác định VM và toolchain chuẩn; mỗi người ghi version trong status riêng.
- [ ] Source unmodified được bảo toàn trên commit/tag `starter-original`.
- [ ] Chạy `make os`, `make dma` để xác định compile issues. Nếu không build, log nguyên lỗi và đánh dấu **BLOCKED**, không tùy tiện sửa generated RTL.
- [ ] M1 tạo `.gitignore`, folder tests/docs theo quyền sở hữu.

**G1 — Interface freeze**

- [ ] M1 gửi định nghĩa process lifecycle và function callbacks CPU/DMA.
- [ ] M2 gửi contract physical storage, VMA/region.
- [ ] M3 gửi page table semantics / translate API.
- [ ] M4 gửi syscall ABI, protection, memory library semantics.
- [ ] M5 gửi DMA command/address/completion contract.
- [ ] Tất cả ký xác nhận `API-CONTRACT` trước khi sửa field lớn trong `common.h`/`os-mm.h`.

**G2 — Module unit tests**

- [ ] M1 queue/scheduler test isolated PASS.
- [ ] M2 frame allocator/bounds PASS.
- [ ] M3 address split/PTE mapping PASS.
- [ ] M4 syscall 0/17, valid/invalid memory paths PASS (theo mức phụ thuộc có sẵn).
- [ ] M5 standalone DMA pass RTL/data test.

**G3 — Integration 1 CPU**

- [ ] `os_syscall_list` PASS.
- [ ] Scheduler basic 1 CPU PASS, Gantt có thể đọc.
- [ ] Một workload `alloc → write → read → free` hợp lệ PASS với dữ liệu assert thực.
- [ ] Kernel-space test có cả **valid copy** và **invalid direct access**.

**G4 — DMA + concurrency**

- [ ] `os_2_singleCPU_mlq_paging`: dữ liệu DMA hợp lệ, callback và CPU lifecycle đúng.
- [ ] `os_1_mlq_paging`: nhiều CPU, no duplicate PCB, no race.
- [ ] `os_2_mlq_paging`: DMA + memory + nhiều CPU, không deadlock.
- [ ] Các test thiếu RAM hoặc request invalid phải fail gracefully.

**G5 — Hoàn thiện**

- [ ] Không còn TODO bắt buộc hoặc return giả ở execution path cần demo.
- [ ] Report đáp ứng toàn bộ câu hỏi PDF và đủ thống kê/bằng chứng.
- [ ] Chạy toàn bộ regression tests sau **lần merge cuối**, không chỉ sau merge riêng lẻ.
- [ ] `git status` sạch, file thuộc quyền sở hữu đúng, source có thể build lại từ clean state.
- [ ] Đóng gói theo §14, kiểm tra ZIP trước khi submit.

### 13.3. Quy trình merge không đụng file nhau

1. **M1** chốt trạng thái sạch của `main`, lưu tag starter; tất cả branch từ cùng commit.
2. **M2** merge API frame/VMA cơ bản khi unit PASS, để M3/M4 có phụ thuộc ổn định.
3. **M3** merge API dịch địa chỉ và page-table mapping, không sửa file của M2.
4. **M4** merge đường alloc/read/write/syscalls/protection sau khi tiêu thụ M2/M3 APIs.
5. **M5** merge DMA standalone trước; DMA-OS integration sau khi có bus contract M2/M3/M4 và M1 callback.
6. **M1** merge scheduler, startup/DMA worker, chạy regression; nếu thất bại, mở issue cho owner thay vì tự sửa file owner.

**Thứ tự trên nói về “API có thể ghép và test được”, không cấm các thành viên code các phần độc lập song song.** M1 có thể merge scheduler sớm; dependency thực phải được theo dõi bằng milestone test.

### 13.4. Checklist cho mọi Pull Request

- [ ] `git diff --name-only origin/main...HEAD` chỉ có file owner.
- [ ] Không chứa `.o`, binary, `.vcd`, VM image, log lớn, file reference output bị ghi đè.
- [ ] `make os` / `make dma` hoặc unit harness phù hợp được chạy; nếu BLOCKED ghi rõ.
- [ ] Test command + observed output + expected condition đính kèm PR.
- [ ] Nếu đổi header/API, liệt kê consumer bị ảnh hưởng; owner khác xác nhận trước merge.
- [ ] Không thêm `return 0` vô điều kiện để che lỗi; không commit stub được coi là hoàn thành.
- [ ] Không sửa generated `Vdma_top*`, trừ khi có quyết định/phê duyệt rõ.
- [ ] Báo cáo địa chỉ VA/PA/offset, page size, mode và return codes sử dụng.
- [ ] Chỉ đánh dấu task DONE khi đã có test và evidence.

---

## 14. BÁO CÁO, DEMO, ĐÓNG GÓI VÀ NỘP BÀI

### 14.1. Phân bổ báo cáo (mỗi người viết phần của mình)

| Người viết | Mục phải nộp cho người tổng hợp M1 |
|---|---|
| **M1** | Mô hình simulation (loader/CPU/timer), MLQ priority/quota, queue lock, **Gantt chart** 1 CPU và nhiều CPU, quy trình build/test |
| **M2** | Sơ đồ VMA/sbrk/free list, region allocation/free, RAM/SWAP, frame allocator, kết quả với RAM thiếu và giải thích |
| **M3** | 5-level page translation, ví dụ chỉ số và physical address, isolation, **số memory accesses**, **page-table storage size**, giải thích thiết kế sparse/demand |
| **M4** | User/kernel protection, syscalls, PID registry, kmalloc/copy, lỗi truy cập, đồng bộ memory, kết quả alloc/read/write |
| **M5** | Cấu trúc DMA RTL/Verilator, bus interface, async/completion/IRQ, waveform hoặc log, chứng minh dữ liệu copy đúng trong OS |

**M1 không phải người viết thay 4 thành viên khác.** M1 chỉ tổng hợp, chỉnh bố cục, kiểm tra thiếu evidence và đồng nhất thuật ngữ.

### 14.2. Bộ câu hỏi trong PDF cần trả lời

| Vị trí PDF | Câu hỏi/nội dung cần phân tích | Người chính |
|---|---|---|
| Trang 9, §1.6.2 | Ưu/nhược điểm unified syscall interface cho file/memory/I/O: thiết kế, hiệu năng, lỗi, portable/efficient | M4 |
| Trang 11, §1.6.3 | Syscall chạy quá lâu OS phát hiện/xử lý thế nào? | M1 + M4 |
| Trang 13, §2.1 | Lợi ích các chính sách MLQ và lựa chọn priority/slots | M1 |
| Trang 15–17, §2.2.2 | Lợi ích hybrid segmentation+paging | M2 + M3 |
| Trang 18, §2.2.3 | Lợi ích mở rộng phân trang N cấp | M3 |
| Trang 19, §2.2.4 | Ưu/nhược điểm paging và contiguous allocation | M2 + M3 |
| Trang 25, §2.4 | Nếu không đồng bộ thì chuyện gì xảy ra? Ví dụ bằng output OS | M1 + M4 + M5 |
| Trang 26, §3.3 | Gantt, memory allocation state, PID-based syscall, multi-level address translation | M1/M2/M3/M4 |

**Bắt buộc:** Báo cáo số lần truy cập memory và kích thước lưu trữ multi-level page tables theo PDF §3.2 trang 26; không chỉ nêu công thức mà cần số liệu từ các test cụ thể nếu có thể lấy được. Phần DMA phải chứng minh hardware model chứ không chỉ nói `memcpy()`.

### 14.3. Phác thảo báo cáo cuối

```text
1. Thông tin nhóm / phân công và môi trường
2. Tóm tắt hệ OS mô phỏng và kiến trúc tổng quát
3. Build, cấu hình, cách chạy, bộ test
4. Scheduler (MLQ, queue, mutex, Gantt, kết quả)
5. Virtual memory / RAM-SWAP (allocator, frame, kết quả)
6. MMU và 64-bit paging (translation, page walk, statistics)
7. System calls và user/kernel separation
8. DMA co-processor (Verilator, async, bus address, evidence)
9. Synchronization / integration / lỗi và cách giải quyết
10. Câu hỏi lý thuyết từ đề
11. Tổng kết và phân chia đóng góp
Phụ lục: commit, log mẫu, hình minh họa, test commands
```

### 14.4. Demo nên thực hiện theo thứ tự

1. Giới thiệu cấu trúc thư mục và lệnh `make clean && make os && make dma`.
2. Show `os_syscall_list` để chứng minh loader/CPU/scheduler/syscall nền tảng.
3. Show scheduler 1 CPU và Gantt; sau đó MLQ 4 CPU.
4. Show `alloc/free/write/read`, VMA free list, RAM/frame/PTE; minh họa lỗi out-of-bounds.
5. Show dịch địa chỉ 5 cấp và thống kê tables/accesses.
6. Show `kmalloc`, `copy_from_user`/`copy_to_user`, user direct kernel access bị cấm.
7. Show DMA standalone dùng RTL, rồi DMA integrated với full OS, waveform/completion/data.
8. Show một trường hợp nhiều CPU và DMA đồng thời; nêu lock, bounded test và tính không quyết định của log.

### 14.5. Đóng gói bài nộp

Theo PDF §3.3–3.4: đặt báo cáo vào thư mục source, nén **toàn bộ source directory** thành một ZIP theo mẫu `assignment_STUDENTID.zip` (thay STUDENTID theo yêu cầu lớp/LMS), nộp lên LMS.

**Checklist trước khi nén:**

- [ ] `Makefile`, `README.md`, `src/`, `include/`, `input/`, `output/`, report hiện diện.
- [ ] Các file model DMA generated cần để build vẫn hiện diện.
- [ ] Không chứa `.git/` nếu không yêu cầu, binary lỗi thời, `obj/`, `*.vcd` quá lớn, log tạm hoặc credential.
- [ ] README nêu version tool và lệnh build/run đúng từ root.
- [ ] File report là phiên bản cuối và có danh sách 5 thành viên/MSSV.
- [ ] Trên máy/VM sạch: giải nén thử, build và chạy lại các demo case quan trọng.
- [ ] Tên ZIP và deadline được đối chiếu LMS trước khi nộp.

Lệnh tham khảo (M1 thực hiện khi đã có bản cuối):

```bash
# chạy từ THƯ MỤC CHA của hk261_ossim_demacOprx
# thay MSSV theo yêu cầu thật của lớp; xem nội dung trước khi upload
zip -r assignment_STUDENTID.zip hk261_ossim_demacOprx \
    -x '*/.git/*' '*/obj/*' '*/logs/*' '*/os' '*/dma_testbench' '*.vcd'
unzip -l assignment_STUDENTID.zip | head -80
```

**License:** mã nguồn thuộc bản quyền tác giả/giảng viên; license cho phép cá nhân dùng/sửa phục vụ học tập CO2018. Không chia sẻ repository ở chế độ public nếu chưa được cho phép.

---

## 15. NHỮNG ĐIỂM BẤT NHẤT / CHƯA HOÀN THIỆN PHẢI THEO DÕI

> Đây là **điểm đọc trực tiếp từ starter/PDF**, không có nghĩa đã chạy và xác nhận lỗi trong mọi nhánh. Ưu tiên kiểm tra trước khi bàn giao để tránh giao nhầm nguyên nhân cho thành viên.

| ID | Vấn đề quan sát từ source/PDF | Hậu quả tiềm năng | Owner |
|---|---|---|---|
| R01 | `sched.c:get_mlq_proc()` lock không unlock, `queue.c` còn TODO | Deadlock/không dispatch | M1 |
| R02 | `include/sched.h` đang dùng include guard `QUEUE_H`, trùng guard với `include/queue.h` | Khai báo `sched.h` có thể bị skip theo thứ tự include | M1 |
| R03 | `loader.c` cấp `pcb_t` bằng `malloc` và nhiều field chưa được khởi tạo rõ trước sử dụng | Undefined behavior | M1/M4 phối hợp |
| R04 | `os.c:read_config()` khác format PDF `KERNEL_BASE_ADDR` | Parse sai nếu dùng input theo PDF nguyên văn | M1 |
| R05 | Config `sched*`/`os_1_singleCPU_mlq` thiếu dòng RAM/SWAP trong mode hiện hành | Test không chạy trực tiếp | M1 |
| R06 | `os.c` init SWAP 0-size và dùng pointer casting cho danh sách SWAP; lỗi trả về có thể chưa xử lý | RAM/SWAP invalid | M1/M2/M4 |
| R07 | `mm-vm.c:get_vm_area_node_at_brk()` có `newrg` uninitialized | Invalid pointer/segfault | M2 |
| R08 | `mm-memphy.c:MEMPHY_get_freefp()` chưa điền FPN và sửa free list | Không có frame hợp lệ | M2 |
| R09 | `mm-memphy.c` read/write thiếu kiểm tra biên; nhánh serial access có dấu hiệu logic ngược | Truy cập OOB / sai mode | M2 |
| R10 | `mm64.c:init_mm()` chưa init root/mmap đầy đủ | Crash hoặc dữ liệu sai | M3 |
| R11 | `mm64.c:pte_get_entry()` trả địa chỉ con trỏ cục bộ/dummy, nhiều PTE setters `malloc` dummy | PTE không phản ánh mapping thật | M3 |
| R12 | `mm64.c:init_pte()` bác FPN=0 khi present; frame 0 có thể hợp lệ | Không sử dụng được frame đầu | M3 |
| R13 | `libmem.c` dùng nhiều macro 32-bit trong mode MM64 và có `int addr` | Truncate/mapping sai | M4/M3 |
| R14 | `libmem.c:get_symrg_byid()` cho phép index == size | Out-of-bounds symbol table | M4 |
| R15 | `__read()` dùng `caller->mm` lấy region còn `__write()` dùng `caller->krnl->mm` | Phá cách ly process | M4/M3 |
| R16 | `cpu.c` truyền `&ins.arg_2` vào `libread()`; destination không rõ có là process register không | READ không thấy kết quả ở nơi dự kiến | M1/M4 |
| R17 | `sys_mem.c` dùng PCB dummy, không lookup PID thật | Không đúng yêu cầu user/kernel | M4 + M1 registry |
| R18 | `syscall.tbl` chỉ có 0,17; `sc2` gọi 101, `sc3` gọi 440 | Test sample chưa chứng minh custom call | M4 |
| R19 | `libmem.c` nhiều `TODO`, return success giả ở kmalloc/copy/DMA | Báo pass nhưng không thao tác | M4 |
| R20 | `dma_c_testbench.cpp` ghi test pattern vào source cho cả đường gọi `dpi_dma_copy()` | Dữ liệu người dùng bị overwrite | M5 |
| R21 | `sysbus.c` chỉ có standalone memory bank, callback read/write32 có khả năng OOB | DMA OS bus chưa nối thật | M5 |
| R22 | `os.c:co_processor()`/DMA callback async chưa đầy đủ; thread không được join ở shutdown | Không có completion thật / lifecycle lỗi | M1/M5 |
| R23 | `PAGING64_MAX_PGN` mô phỏng giới hạn nhỏ, 57-bit đa cấp cần cấp bảng hợp lý | Phình bộ nhớ nếu cấp full space | M3 |
| R24 | PDF tr. 14 có `mode_bit` trong region, nhưng `vm_rg_struct` trong ZIP hiện không có field đó | Policy bảo vệ cần được thiết kế dựa trên cấu trúc source thật | M3/M4 |
| R25 | `mem.c` legacy vẫn có trong `OS_OBJ`, còn `paging.c` không có | Có thể gây nhầm về module đang chạy | M1 |

**Quy trình với vấn đề Rxx:** mở issue có ID, owner và test tái hiện. Đừng chỉ sửa để hết warning mà làm mất logic của đề. Có những test input cố tình hoặc vô tình chứa hành vi không hợp lệ; nhiệm vụ là phát hiện và xử lý có kiểm soát.

---

## 16. BẢNG TIẾN ĐỘ VÀ BIÊN BẢN NGHIỆM THU CUỐI

### 16.1. Tracking cho mỗi thành viên (M1 cập nhật từ evidence)

| Thành viên | G0 môi trường | G1 API | Unit test | Integration | Report/evidence | Đã review PR | Ghi chú |
|---|---|---|---|---|---|---|---|
| M1 | [ ] | [ ] | [ ] | [ ] | [ ] | [ ] | `________` |
| M2 | [ ] | [ ] | [ ] | [ ] | [ ] | [ ] | `________` |
| M3 | [ ] | [ ] | [ ] | [ ] | [ ] | [ ] | `________` |
| M4 | [ ] | [ ] | [ ] | [ ] | [ ] | [ ] | `________` |
| M5 | [ ] | [ ] | [ ] | [ ] | [ ] | [ ] | `________` |

### 16.2. Mẫu buổi họp integration (ghi sau mỗi buổi)

```markdown
## Integration meeting — YYYY-MM-DD
- Thành viên tham gia: M1..., M2..., M3..., M4..., M5...
- Main commit: <SHA>
- PR vừa merge: <link>
- API đã chốt/thay đổi: <signature + owner>
- Unit tests PASS: <ID>
- Tests FAIL/BLOCKED: <ID + issue>
- File conflicts: không có / <giải thích>
- Những vấn đề cần owner X xử lý: <issue>
- Checkpoint tiếp theo: <G0/G1/G2/G3/G4/G5>
```

### 16.3. Câu hỏi demo — mỗi người phải trả lời được

**M1:** Process được load ở đâu, PID/priority lấy từ đâu? MLQ khác round-robin thông thường thế nào? Vì sao cần mutex khi có nhiều CPU? Time slice có tương đương giây thật không? Khi nào CPU dừng?

**M2:** VM area và region khác gì? `sbrk` và free list có vai trò gì? Page/frame khác gì? Vì sao RAM 2048 byte không chứa một page MM64 4096 byte? SWAP khác RAM ở khả năng truy cập như thế nào?

**M3:** Tại sao dùng 5-level page table? Cách lấy chỉ số từng cấp từ 64-bit VA? Cách tính PA? Tại sao có thể hai process dùng cùng VA mà khác PA? Vì sao cần lazy/sparse page tables và thống kê access/size?

**M4:** Tại sao user không được đọc trực tiếp kernel? System call 17 chạy qua file nào? Vì sao handler nhận PID thay vì PCB? `kmalloc`, `copy_from_user`, `copy_to_user` khác `alloc` như thế nào? `libmem.c` gọi M2/M3 ở đâu?

**M5:** DMA khác CPU copy ra sao? `DMA_MAIN=1` và `DMA_MAIN=0` khác gì? Vì sao standalone bank chưa đủ làm full OS? `ch_done`, `ch_error`, IRQ nói lên điều gì? Địa chỉ bus phải translate hay không? Async được chứng minh bằng evidence nào?

### 16.4. Checklist cuối cùng cho trưởng nhóm

- [ ] Mỗi chức năng có owner và file duy nhất; không có PR nào sửa file ngoài ownership.
- [ ] Tất cả 5 thành viên có tên, MSSV, branch, evidence và phần report.
- [ ] Còn thiếu test nào? Kiểm tra B0/S1–S3/P1–P3/T1–T3/K1–K3/D1–D3/I1–I2.
- [ ] Mọi test PASS có log/assert thật; các test FAIL/BLOCKED được giải thích, không xóa dấu vết.
- [ ] Rebuild từ source sạch trên đúng môi trường nộp và chạy lại test demo.
- [ ] Không vi phạm quyền tác giả hoặc yêu cầu không public mã nguồn.
- [ ] Báo cáo có Gantt, trạng thái cấp phát, 5-level paging, PID/privilege, memory stats, DMA waveform/data, câu trả lời PDF.
- [ ] Tên `assignment_STUDENTID.zip`, deadline và LMS submission đã được xác nhận.

---

## 17. TÀI LIỆU GỐC ĐỂ TRA LẠI

- **PDF 33 trang:** *Assignment — Simple Operating System*, HCMC University of Technology, 17/10/2026.
  - Trang 3–11: kiến trúc, source, PCB/process, input, system call.
  - Trang 12–13: MLQ scheduler, queue, `get_proc()`.
  - Trang 13–21: VMA, segment/region, page table, 64-bit mapping, RAM/SWAP.
  - Trang 21–24: co-processor, DMA, bus signal.
  - Trang 24–25: synchronization và tích hợp.
  - Trang 26–27: yêu cầu, report, grading, ethics.
  - Trang 29–33: các ví dụ layout Linux/macOS/NT và DMA prototype.
- **Starter ZIP:** `hk261_ossim_demacOprx.zip`; source of truth cho **tên hàm, layout, Makefile, API hiện có, file input**. Đọc nội dung source nếu hướng dẫn trong PDF khác bản phát cho học kỳ này.
- **Reference logs:** `output/*.output` trong ZIP, chỉ là mẫu, nhất là ở hệ thống có scheduling concurrent.

> **Ghi chú kết thúc:** Tài liệu này là **TODO/kế hoạch kỹ thuật**, không phải tuyên bố đã hoàn thành đồ án. Các sơ đồ “mục tiêu” và test “Expected” phải được đối chiếu bằng log/code sau khi từng member implement. Nếu có điểm chưa thể xác minh từ tài liệu/ZIP, phải đánh dấu cần hỏi giảng viên hoặc kiểm chứng bằng build/test, không suy đoán thành yêu cầu chính thức.
