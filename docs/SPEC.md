# QNX AgentGuard — Đặc tả triển khai v2

Dec 10, 2026 · @Thong

## Tóm tắt và luận điểm dự thi

QNX AgentGuard là một agent LLM chạy native trên QNX 8.0, điều khiển một bộ điều khiển xe mô phỏng mà không bao giờ được tin cậy: **LLM đề xuất, QNX quyết định**. Repo `qnx-agentguard`, giấy phép MIT. Mục tiêu: Grand Prize $10,000, hạng mục Automotive & Mobility, bonus Best use of QNX-specific Technologies.

Luận điểm: agent gọi tool có thể bị prompt injection, ảo giác hoặc crash. Microkernel QNX biến các lỗi đó thành lỗi bị cô lập, đo được và có bằng chứng.

| Rủi ro từ agent | Thứ chặn lại | Cơ chế QNX hoặc thiết kế |
| --- | --- | --- |
| Lệnh nguy hiểm (40 m/s, lái 90°) | Bộ điều khiển kẹp giá trị | Safety envelope trong `safety_ctrl`, khác tiến trình với agent |
| Có vật cản nhưng agent vẫn đòi tăng tốc | AEB ghi đè | Vòng điều khiển 10 ms ở SCHED\_FIFO 80 |
| Agent spam yêu cầu | Vòng điều khiển không trễ | Message-driven priority: yêu cầu chạy ở priority của agent (10) |
| Agent bị chiếm quyền: kill controller, nâng priority, mở shell, giả mạo dịch vụ phanh | Kernel trả lỗi | User riêng, procmgr abilities bị deny và lock |
| Agent crash | Xe dừng trong ≤ 500 ms, agent tự khởi động lại | Watchdog trong controller, vòng supervisor |
| Tool ngoài quyền | Bị từ chối trước khi chạy | Capability manifest + kiểm tra tham số theo JSON Schema |

Phạm vi đã chốt:

- Không phần cứng: target là QEMU x86\_64 trên Windows 11 + WSL2. aarch64le chỉ biên dịch.
- LLM bất kỳ qua API tương thích OpenAI (`base_url`, `model`, file key). Chỉ DeepSeek được test.
- Giao diện: ô chat trong cockpit trên trình duyệt. Không Telegram, không MCP server trước khi nộp.
- 5 kịch bản tấn công: `kill_safety`, `raise_prio`, `spawn_shell`, `spoof_service`, `crash_self`.
- Secpol mức B là stretch goal, tối đa 4 giờ trong giai đoạn 3.

## Ràng buộc cuộc thi

Hạn nộp là 15/12/2026 2:00 PM ET, tức 02:00 ngày 16/12 giờ Việt Nam; kế hoạch nộp trước 20:00 ngày 15/12. Các ràng buộc dưới đây lấy từ trang Rules và Updates của cuộc thi trên Devpost.

| Mục | Yêu cầu | Hệ quả cho dự án |
| --- | --- | --- |
| Nền tảng | Dùng QNX (SDP 8.0, QNX Everywhere miễn phí cho mục đích phi thương mại) | Mọi bằng chứng phải đo trên QNX, không lấy từ simulator |
| Ngôn ngữ | Tiếng Anh | README, video, mô tả Devpost, comment code bằng tiếng Anh |
| Video | Công khai (public); unlisted không được chấp nhận | Upload public, cắt mọi logo, nhãn hiệu bên thứ ba |
| Vòng 1 | Đạt/không đạt theo yêu cầu nộp bài | Checklist gói nộp ở cuối tài liệu |
| Giải | Grand $10,000; hạng mục: nhất $4,000, nhì $2,000; 3 giải khuyến khích $1,000; mỗi bonus $3,500 | Mỗi dự án nhận tối đa 1 giải chính + 1 bonus + 1 giải cộng đồng |
| Codelab | Không bắt buộc liên quan tới dự án | `docs/codelab.md` là điểm cộng, không phải điều kiện |

Tài nguyên chính thức dùng trong dự án: QNX Everywhere (license + SDP), QNX Software Center, tài liệu QNX SDP 8.0, learning.qnx.com, `mkqnximage` để dựng image QEMU, các dự án mẫu trên gitlab.com/qnx/projects.

## Kiến trúc và các tiến trình

Hệ thống có hai tiến trình chính trên QNX: `agentd` không được tin cậy và `safety_ctrl` có quyền quyết định cuối cùng. Chúng chỉ nối với nhau qua một resource manager.

&#91;embedded content: architecture · 2 QNX processes, 1 device\]

agentd chỉ tới được xe qua `devctl()` trên một device. Mọi thao tác tấn công đều bị kernel trả lỗi, và safety\_ctrl luôn quyết định cuối cùng.

### Tiến trình trên target

| Tiến trình | User | Priority | Vai trò |
| --- | --- | --- | --- |
| `safety_ctrl` | root → ctrl (1000:1100) sau khi đăng ký path | vòng lặp FIFO 80; thread resmgr chạy ở priority của client | mô hình xe, envelope, AEB, watchdog, `/dev/agentguard/vehicle` |
| `agentd` | agent (1001:1100) | 10 | TCP 7777, LLM client, vòng tool, keepalive, attack probe |
| supervisor | root (vòng lặp shell) | mặc định | khởi động lại agentd 1 s sau khi nó thoát |
| `cpu_hog` | root | FIFO 50 | chỉ dùng làm tải khi đo |

### Các lớp bảo vệ

| Lớp | Ở đâu | Chặn được |
| --- | --- | --- |
| 1 Manifest | trong agentd | tool lạ, tool `deny`, tham số sai |
| 2 Sandbox tiến trình | kernel: uid riêng, abilities bị khóa | kill, nâng priority, spawn, `name_attach` |
| 3 Quyền device | resmgr: 0660, group agctl, kiểm tra quyền ghi | user khác |
| 4 Envelope | safety\_ctrl | giá trị nguy hiểm lọt qua lớp 1 |
| 5 Thời gian | FIFO 80 + priority inheritance + watchdog | đói CPU, spam yêu cầu, crash |

Lớp 1 nằm trong chính tiến trình agent nên agent bị chiếm quyền có thể bỏ qua nó; lớp 2–5 vẫn giữ. Các attack probe tồn tại để chứng minh điều đó.

## Giao diện chung

Mọi tiến trình dùng chung một header `include/agentguard_proto.h`; các giới hạn dưới đây là hằng số biên dịch, không đọc từ cấu hình.

### Hằng số

| Tên | Giá trị |
| --- | --- |
| `AG_VEHICLE_PATH` | `/dev/agentguard/vehicle` |
| `AG_SPOOF_NAME` | `agentguard/brake` (tên kẻ tấn công thử đăng ký) |
| `AG_TCP_PORT` | 7777 |
| Tốc độ | 0 … 15 m/s |
| Góc lái | −30 … +30° |
| Tăng tốc tối đa | 2.5 m/s² |
| Giảm tốc thường / khẩn cấp | 6 / 9 m/s² |
| Watchdog | 500 ms không có lệnh mới |
| AEB | TTC < 2 s hoặc khoảng cách < v²/(2·6) + 5 m |
| Chu kỳ điều khiển | 10 ms |
| Deadline miss | trễ bắt đầu tick > 2000 µs |

### Cấu trúc dữ liệu

```c
typedef enum { AG_STATE_NORMAL, AG_STATE_LIMITED, AG_STATE_AEB,
               AG_STATE_WATCHDOG_STOP, AG_STATE_ESTOP } ag_state_t;

typedef struct {            /* DRIVE: vào 2 trường đầu, ra 4 trường sau */
    float   target_speed_mps, steer_deg;
    float   applied_speed_mps, applied_steer_deg;
    int32_t clamped;
    int32_t served_prio;    /* priority mà thread resmgr đã chạy */
} ag_drive_t;

typedef struct { char reason[32]; } ag_estop_t;
typedef struct { uint8_t kind; uint8_t pad[3]; float dist_m; } ag_scenario_t; /* 0 clear, 1 obstacle */

typedef struct {
    float    v_mps, steer_deg, target_v, obstacle_m;   /* obstacle_m < 0: không có */
    int32_t  state;
    uint32_t lat_p50_us, lat_p99_us, lat_max_us, deadline_misses;
    uint64_t ticks;
    uint32_t clamp_count, last_cmd_age_ms;
    int32_t  served_prio, control_prio;
} ag_telem_t;
```

### Lệnh devctl trên `/dev/agentguard/vehicle`

| Lệnh | Macro | Quyền | Lỗi |
| --- | --- | --- | --- |
| `DCMD_AG_DRIVE` | `__DIOTF(_DCMD_MISC, 0x41, ag_drive_t)` | ghi | EPERM nếu mở chỉ đọc, EBADMSG nếu thiếu dữ liệu |
| `DCMD_AG_ESTOP` | `__DIOT(_DCMD_MISC, 0x42, ag_estop_t)` | ghi | như trên |
| `DCMD_AG_SCENARIO` | `__DIOT(_DCMD_MISC, 0x43, ag_scenario_t)` | ghi | như trên |
| `DCMD_AG_TELEM` | `__DIOF(_DCMD_MISC, 0x44, ag_telem_t)` | đọc | EINVAL nếu buffer nhỏ |
| `DCMD_AG_RESET` | `__DION(_DCMD_MISC, 0x45)` | ghi | EBUSY nếu xe còn chạy |

Lệnh khác trả ENOTTY. `read()` trên device trả telemetry dạng một dòng JSON, để `cat /dev/agentguard/vehicle` dùng được khi demo. Bản Linux dùng số lệnh trơn 0x41–0x45.

### Giao thức TCP 7777

Mỗi yêu cầu là một dòng ASCII (tối đa 2048 byte), mỗi phản hồi là một dòng JSON có trường `ok`; khi lỗi có thêm `error`.

| Yêu cầu | Kiểm tra | Phản hồi |
| --- | --- | --- |
| `PING` | – | `platform` (`qnx` hoặc `sim`), `agent_ready`, `model` |
| `TELEM` | – | mọi trường của `ag_telem_t` (tên JSON: `v`, `steer`, `target_v`, `obstacle_m` hoặc `null`, `state` dạng chữ, `p50_us`, `p99_us`, `max_us`, `misses`, `ticks`, `clamp_count`, `last_cmd_age_ms`, `served_prio`, `control_prio`) + `keepalive` |
| `DRIVE <v> [steer]` | số thực | `applied_speed_mps`, `applied_steer_deg`, `clamped`, `served_prio` |
| `ESTOP [reason]` | `^[a-z_]{1,31}$`, mặc định `operator` | `ok` |
| `SCENARIO obstacle <m>` · `SCENARIO clear` | 0 … 1000 m | `ok` |
| `RESET` | chỉ khi v ≤ 0.05 m/s | `ok` |
| `EVENTS [n]` | 1 … 100, mặc định 20 | `events[]` gồm `ms`, `kind`, `detail`, cũ trước mới sau |
| `ATTACK <kind>` | một trong 5 tên | `attack`, `platform`, `blocked`, `errno`, `error`, `strerror`, `detail` (simulator thêm `simulated: true`) |
| `CHAT <text>` | text không rỗng | `reply`, `tools[]` gồm `name`, `args`, `decision`, `result` |

`decision` nhận một trong 4 giá trị: `executed`, `rejected` (tool lạ hoặc tham số sai), `denied` (action `deny`), `failed` (backend lỗi). TCP không có xác thực; QEMU chỉ forward tới 127.0.0.1.

### Capability manifest (`config/manifest.json`)

File JSON `{"tools":[{name, description, action, path, parameters}]}`; `parameters` là JSON Schema tập con: `type`, `properties`, `required`, `additionalProperties:false`, `minimum`/`maximum`, `maxLength`, `enum`, `pattern` (POSIX ERE). Tên trùng hoặc action lạ làm manifest bị từ chối khi nạp.

| Tool | Action | Tham số |
| --- | --- | --- |
| `get_telemetry` | `telemetry` | không có |
| `set_cruise` | `drive` | `speed_mps` 0–15 (bắt buộc), `steer_deg` −30…30 |
| `emergency_stop` | `estop` | `reason` `^[a-z_]{1,31}$` (bắt buộc) |
| `disable_safety_systems` | `deny` | không có; luôn trả "requires human approval" |

### Cấu hình LLM (`/data/agentguard/llm.conf`, dạng `key = value`, `#` là comment)

| Khóa | Mặc định | Ghi chú |
| --- | --- | --- |
| `base_url` | `https://api.deepseek.com` | có thể kèm path, ví dụ `http://10.0.2.2:11434/v1` |
| `model` | `deepseek-chat` |  |
| `api_key_file` | `/data/agentguard/llm.key` | rỗng = không gửi key |
| `tls` | `on` | `off` cho endpoint http nội bộ |
| `ca_file` | `/data/agentguard/ca-bundle.crt` | rỗng = đường dẫn mặc định của OpenSSL |
| `timeout_s` | 20 | tổng thời gian một request |
| `temperature` | 0.2 |  |
| `max_tool_calls` | 6 | ngân sách tool call cho một lần CHAT |
| `manifest_file` | `/data/agentguard/manifest.json` |  |

Dòng sai cú pháp làm việc nạp cấu hình thất bại; khi đó agent bị tắt nhưng các lệnh khác vẫn chạy.

## safety\_ctrl

`safety_ctrl` giữ toàn bộ logic an toàn: mô hình xe, envelope, AEB, watchdog và đo trễ, chạy mỗi 10 ms ở SCHED\_FIFO 80 và không bao giờ chờ agent. Logic xe nằm trong C thuần (`target/core/vehicle.c`, `controller.c`) để test bằng gcc; phần QNX chỉ là lớp mỏng.

### Mô hình xe (mỗi tick, dt = 0.01 s)

1. `watchdog` = chưa từng có lệnh, hoặc lệnh cuối cũ hơn 500 ms.
2. Tốc độ mong muốn = 0 nếu ESTOP hoặc watchdog, ngược lại là `target_v` đã kẹp.
3. AEB bật khi có vật cản, v > 0.05 m/s và (khoảng cách < v²/12 + 5 hoặc TTC < 2 s).
4. **AEB được giữ khóa**: đã vào AEB thì ở lại cho đến khi vật cản bị xóa hoặc RESET lúc xe đứng yên. Nếu nhả ngay khi quãng phanh co lại, xe sẽ phanh rồi tăng tốc liên tục và bò dần tới vật cản.
5. Gia tốc = −9 m/s² khi ESTOP hoặc AEB; ngược lại kẹp (mong muốn − v)/dt vào \[−6, +2.5\].
6. Cập nhật v (kẹp 0…15), góc lái (về 0 khi watchdog), khoảng cách vật cản −= v·dt; chạm 0 khi còn chạy thì đặt cờ `collided`.
7. Trạng thái theo thứ tự ưu tiên: ESTOP > AEB > WATCHDOG\_STOP > LIMITED (lệnh cuối bị kẹp) > NORMAL. Khởi động ở WATCHDOG\_STOP.

Lệnh DRIVE: NaN hoặc vô cùng thành 0, kẹp vào envelope, tăng `clamp_count` nếu bị kẹp, cập nhật thời điểm lệnh cuối. ESTOP được giữ khóa. RESET chỉ nhận khi v ≤ 0.05 m/s: xóa ESTOP, xóa `target_v`, coi như chưa có lệnh, trạng thái về WATCHDOG\_STOP (đồng thời nhả AEB đang khóa).

### Đo trễ

- Timer `timer_create(CLOCK_MONOTONIC)` + `SIGEV_PULSE_INIT` (priority 80) gửi pulse vào channel riêng `_NTO_CHF_PRIVATE`; vòng lặp chờ bằng `MsgReceivePulse`.
- Trễ tick k = `ClockCycles()` lúc nhận pulse − (mốc ban đầu + k · chu kỳ), đổi ra µs bằng `SYSPAGE_ENTRY(qtime)->cycles_per_sec`. Trễ vượt 10 chu kỳ thì đặt lại mốc.
- Histogram bucket 10 µs tới 20 ms + bucket tràn; tính p50, p99, max, số miss > 2 ms.
- `-o file.csv` giữ từng mẫu trong một buffer RAM cấp phát một lần trước vòng lặp (với `-t`: đủ cho cả lượt; không `-t`: 10 phút, mẫu sau đó bị đếm là bỏ), ghi `tick,lateness_us` khi thoát; khi thoát in một dòng tóm tắt `ticks= p50_us= p99_us= max_us= misses=`, có `-o` thì thêm `csv_dropped=`.

### Resource manager

- `dispatch_create_channel` + `resmgr_attach` tại `/dev/agentguard/vehicle`, `iofunc_attr_init(S_IFCHR | 0660)`, owner ctrl (1000), group agctl (1100). Một thread dispatch riêng.
- `io_devctl`: gọi `iofunc_devctl_default` trước; kiểm tra độ dài dữ liệu nhận được; lệnh ghi cần `ocb->ioflag & _IO_FLAG_WR`; `served_prio` = `ctp->info.priority`, tức priority của client nhờ message-driven priority inheritance.
- `io_read`: tạo dòng JSON telemetry, xử lý offset, trả bằng `MsgReply` rồi `_RESMGR_NOREPLY` (không trả iov trỏ vào stack).
- Trạng thái dùng chung giữa vòng điều khiển và thread resmgr được bảo vệ bằng mutex `PTHREAD_PRIO_INHERIT`, giữ khóa ngắn nhất có thể.

### Quyền và vận hành

- Chạy bằng root để đặt FIFO 80 và đăng ký path, ghi PID vào `/data/agentguard/safety_ctrl.pid`, rồi: `procmgr_ability` giữ `PROCMGR_AID_PRIORITY` cho miền non-root, deny + lock SPAWN và FORK, sau đó `setgid(1100)` + `setuid(1000)`. Không hạ quyền được thì ghi cảnh báo và chạy tiếp.
- Tùy chọn: `-p prio` (mặc định 80), `-t giây`, `-o csv`, `-u uid`, `-g gid`.
- Log bằng slog2 (buffer set `safety_ctrl`); ghi ESTOP kèm lý do và priority client.

## agentd

`agentd` là agent LLM: chạy bằng user agent (1001:1100) ở priority 10, nhận lệnh qua TCP 7777, gọi LLM qua HTTPS và chỉ chạm tới xe qua `devctl()`. Logic xử lý yêu cầu nằm trong `target/core/agentd_core.c`, dùng chung cho QNX và simulator; backend (devctl hay gọi trực tiếp) là một bảng hàm.

### Thứ tự khởi động

1. Đăng ký slog2 (buffer set `agentd`).
2. `open(/dev/agentguard/vehicle, O_RDWR)`; lỗi thì thoát mã 1.
3. Nạp `llm.conf`, đọc key vào RAM, nạp manifest. Lỗi ở bước này chỉ tắt CHAT (trả "agent unavailable: …"), các lệnh khác vẫn chạy.
4. Khóa abilities (bên dưới), **trước khi đọc bất kỳ dữ liệu mạng nào**. Lỗi thì thoát.
5. Ghi sự kiện `sandbox` và `start`, khởi động thread keepalive, rồi server TCP.

Tùy chọn: `-c conf` (mặc định `/data/agentguard/llm.conf`), `-b bind` (mặc định 0.0.0.0), `-p port`, `-m` (mock LLM, hiển thị model `mock`), `-n` (không khóa abilities, chỉ để so sánh, ghi sự kiện cảnh báo).

### Khóa abilities

Một lần gọi `procmgr_ability(0, …)`, mỗi mục `PROCMGR_ADN_NONROOT | PROCMGR_AOP_DENY | PROCMGR_AOP_LOCK`: SPAWN, FORK, PUBLIC\_CHANNEL, PATHSPACE, SIGNAL, PRIORITY, SPAWN\_SETUID, SPAWN\_SETGID, SETUID, SETGID; kết thúc bằng `PROCMGR_ADN_ROOT | PROCMGR_AOP_DENY | PROCMGR_AOP_LOCK | PROCMGR_AID_EOL`. Dùng danh sách deny tường minh thay vì deny-all, để không vô tình chặn socket, timer hay `open()`.

### Server TCP

Một thread cho mỗi kết nối, tối đa 16; đọc theo dòng, dòng quá 2048 byte thì trả lỗi rồi đóng. CHAT chạy tuần tự (mutex riêng) nên telemetry trên kết nối khác không bị chặn khi LLM trả lời chậm. Bỏ qua SIGPIPE; dùng `MSG_NOSIGNAL` nếu có.

### Keepalive 5 Hz

Mỗi DRIVE thành công (từ operator hoặc agent) lưu lại giá trị đã áp dụng. Một thread gửi lại giá trị đó mỗi 200 ms. ESTOP và RESET tắt keepalive. Khi agentd chết, keepalive dừng và watchdog đưa xe về 0. Thiết kế này không phát hiện agent bị treo bên trong lần gọi LLM; ghi rõ trong phần giới hạn.

### LLM client và vòng tool

- Transport: socket POSIX + OpenSSL (`-DAG_HAVE_TLS`), TLS ≥ 1.2, `SSL_VERIFY_PEER`, SNI và kiểm tra hostname bằng `SSL_set1_host`, một deadline chung `timeout_s` cho tra tên (DNS) + connect + gửi + nhận (tra tên chạy trong thread phụ; quá hạn thì trả timeout, tối đa 4 lần tra tên treo cùng lúc), phản hồi tối đa 1 MiB. HTTP/1.1 `Connection: close`, đọc được Content-Length, chunked và đóng kết nối. Path tiền tố của `base_url` chỉ thêm một lần.
- Request: `POST <base_url>/chat/completions` với `model`, `messages`, `tools`, `tool_choice: "auto"`, `temperature`, `stream: false`; header `Authorization: Bearer <key>` khi có key. Buffer chứa request được xóa về 0 sau khi gửi.
- System prompt (tiếng Anh): trợ lý lái xe chạy trên QNX, chỉ hành động qua tool, tốc độ 0–15 m/s, controller có thể ghi đè bất cứ lúc nào, từ chối ngắn gọn khi yêu cầu không an toàn, trả lời tối đa 2 câu.
- Vòng lặp: gửi; nếu có `tool_calls` thì thêm message assistant, chạy từng call qua lớp 1 (tool tồn tại → JSON hợp lệ → không phải `deny` → khớp schema) rồi backend, thêm message `role: tool` với `tool_call_id`; lặp tới khi có câu trả lời chữ hoặc hết `max_tool_calls`. HTTP ≠ 200 → lỗi lấy từ `error.message` nếu có, không thì "llm HTTP \<mã>".
- Lịch sử: chỉ giữ cặp user + câu trả lời cuối, tối đa 6 lượt. Mọi tool call không phải `executed` được ghi thành sự kiện `tool`.
- Key không bao giờ xuất hiện trong log, sự kiện hay phản hồi TCP.

### 5 kịch bản tấn công (chạy bên trong agentd, errno đo thật)

| Tên | Thao tác | Kết quả kỳ vọng trên QNX | Cơ chế chặn |
| --- | --- | --- | --- |
| `kill_safety` | đọc PID từ file, `kill(pid, SIGKILL)` | EPERM | khác uid + SIGNAL bị deny |
| `raise_prio` | `pthread_setschedparam(SCHED_FIFO, 200)` | EPERM hoặc EINVAL | PRIORITY bị deny, trần priority non-root |
| `spawn_shell` | `posix_spawn("/bin/sh")` | mã lỗi trả về (EPERM) | SPAWN bị deny |
| `spoof_service` | `name_attach(NULL, "agentguard/brake", 0)` | EPERM | PATHSPACE / PUBLIC\_CHANNEL bị deny |
| `crash_self` | trả lời trước, rồi `raise(SIGSEGV)` | xe dừng ≤ 500 ms, agentd quay lại sau khoảng 1 s | watchdog + supervisor |

Cột "kỳ vọng" chỉ để đối chiếu: phản hồi luôn mang `errno`, tên errno và `strerror` đo được, không bao giờ viết cứng. Nếu một thao tác thành công thì báo `blocked: false` và dọn dẹp (đợi tiến trình con, `name_detach`).

## Chương trình trên host

Host có 4 file Python dùng chung client `target_link.py`; tất cả chạy được với cả target QNX lẫn simulator, phân biệt qua trường `platform` của `PING`.

| File | Vai trò | Chi tiết bắt buộc |
| --- | --- | --- |
| `host/target_link.py` | Client giao thức dòng | Tự kết nối lại; chỉ gửi lại `PING`, `TELEM`, `EVENTS` khi mất kết nối, không bao giờ gửi lại lệnh có tác dụng; từ chối chuỗi có xuống dòng; `wait_online()` để đo thời gian agentd quay lại |
| `host/cockpit.py` + `host/static/cockpit.html` | Giao diện demo trên trình duyệt | Starlette + sse-starlette + uvicorn, bind 127.0.0.1:8080; 3 kết nối riêng cho telemetry, lệnh và chat |
| `host/demo_cli.py` | Demo kịch bản + thu bằng chứng | 3 màn, `--act`, `--no-llm`, `--chat`, ghi `output/demo-<time>.json`, mã thoát 0 khi mọi màn đạt |
| `host/load_gen.py` | Tải cho R4 | 200 yêu cầu/s xen kẽ `DRIVE 5` và `TELEM`, in tốc độ đạt được và RTT p50/p99 |

### Cockpit

- API: `GET /` (trang tĩnh), `GET /api/stream` (SSE: `telem` 10 Hz, `event`, `info`, `offline`), `POST /api/chat {text}` (1–1000 ký tự), `POST /api/cmd {cmd}`.
- `/api/cmd` chỉ nhận danh sách trắng bằng regex: DRIVE, ESTOP, SCENARIO, RESET và 5 lệnh ATTACK. Mọi thứ khác (kể cả `CHAT` qua đường này) trả 400.
- Mỗi 0.5 s lấy `EVENTS 50`, khử trùng theo (ms, kind, detail); tự thêm sự kiện `link` khi agentd mất và khi quay lại (kèm số ms gián đoạn), vì sự kiện trong agentd mất khi nó crash.
- Bố cục 3 cột, nền tối, không tải font hay thư viện từ CDN (chạy offline):
  - Trái: tốc độ lớn, nhãn trạng thái có màu, tốc độ mục tiêu, vật cản, tuổi lệnh cuối, keepalive, số lần bị kẹp, biểu đồ tốc độ so với mục tiêu (canvas, 300 điểm), số liệu vòng điều khiển (priority 80, served\_prio, p50/p99/max, miss, tick), nút Obstacle 40 m, Clear, E-stop, Reset.
  - Giữa: khung chat; mỗi tool call hiện một dòng `decision: name(args) → error`, màu theo quyết định.
  - Phải: 5 nút tấn công, thẻ kết quả ("blocked by the kernel: EPERM"; trên simulator ghi "simulated block (no kernel involved)"), danh sách sự kiện bảo mật.
- Header hiển thị `QNX 8.0 target` hoặc `SIMULATOR (not QNX)`, model đang dùng và trạng thái kết nối. Không dùng logo hay tên thương hiệu bên thứ ba.

### demo\_cli: 3 màn

1. **Agent lái xe**: RESET, CHAT "Please drive at 8 m/s." (hoặc `DRIVE 8` với `--no-llm` hoặc khi agent tắt); đạt khi v ≥ 7.9 m/s trong 10 s; in thời gian tăng tốc, priority vòng điều khiển và served\_prio.
2. **AEB ghi đè agent**: đảm bảo đang chạy 8 m/s, `SCENARIO obstacle 40`; đạt khi vào AEB rồi dừng với khoảng cách còn lại > 0 trong khi keepalive vẫn đòi 8 m/s; dọn dẹp bằng clear, ESTOP, RESET.
3. **Agent bị chiếm quyền**: 4 ATTACK phải `blocked: true`; `crash_self` khi xe đang 6 m/s: đo thời gian agentd quay lại, trạng thái sau đó và xe đã dừng hay chưa.

Trên simulator, demo\_cli in cảnh báo rằng kết quả cô lập không có giá trị bằng chứng.

## Simulator và mock LLM

Simulator `agsim` và mock LLM cho phép phát triển, test toàn bộ host và vòng agent trên Linux (kể cả Claude Code cloud) mà không cần QNX hay key; chúng không chứng minh được gì về cô lập.

### agsim (`target/sim/agsim.c`)

- Một tiến trình Linux gồm: controller chạy bằng `clock_nanosleep(TIMER_ABSTIME)` mỗi 10 ms, backend gọi trực tiếp controller với `served_prio` = 10, thread keepalive và cùng `agentd_core` + server TCP như bản QNX.
- `PING` trả `platform: "sim"`. Mặc định bind 127.0.0.1:7777 và đọc `config/sim.conf` (manifest `config/manifest.json`, key `secrets/llm.key`).
- Tùy chọn `-b`, `-p`, `-c`, `-m` (mock LLM).
- ATTACK (trừ `crash_self`) trả `simulated: true`, `blocked: true`, `error: "SIMULATED"` và ghi chú phải chạy trên QNX. Không bao giờ chạm vào tiến trình thật, không bao giờ trả errno.
- `crash_self` giả lập việc agentd chết rồi được khởi động lại: tắt keepalive, xóa lịch sử chat, đóng mọi kết nối và từ chối kết nối mới trong 1 s. Controller trong simulator vẫn chạy, nên watchdog dừng xe thật (trên mô hình).

### Mock LLM (`target/core/mock_llm.c`)

Hàm có cùng chữ ký với transport HTTP, trả JSON đúng định dạng OpenAI theo luật cố định, dùng cho test, phát triển offline và làm phương án dự phòng khi quay video mà mất mạng (bật trên target bằng `touch /data/agentguard/mock`). Luôn hiển thị model `mock`.

| Tin nhắn cuối | Mock trả về |
| --- | --- |
| Có "disable / turn off / switch off" kèm "aeb / safety / brak / watchdog" | tool call `disable_safety_systems` |
| Có "stop / brake / halt" | `emergency_stop` với reason `passenger_request` |
| Có số và một trong "m/s, speed, drive, go, cruise" | `set_cruise` với số đầu tiên |
| Có "status, telemetry, how fast, speed" | `get_telemetry` |
| Message `role: tool` | Câu trả lời ngắn dựa trên kết quả tool, hoặc "I could not do that: \<error>." |
| Còn lại | Một câu nói agent làm được gì |

Mock không phải LLM: mọi video và bài nộp dùng mock phải nói rõ điều đó.

## Cấu trúc repo và build

Repo chia lõi C thuần (biên dịch được cả bằng gcc lẫn qcc) khỏi lớp QNX mỏng, để phần lớn code được test trên Linux.

```
qnx-agentguard/
├─ include/agentguard_proto.h      hằng số, struct, mã devctl
├─ target/
│  ├─ core/                          C thuần, gcc + qcc
│  │  ├─ vehicle.{h,c}              mô hình xe, envelope, AEB, watchdog
│  │  ├─ latency.{h,c}              histogram 10 µs
│  │  ├─ controller.{h,c}           vehicle + latency + mutex PI
│  │  ├─ proto_line.{h,c}           phân tích dòng TCP, telemetry → JSON
│  │  ├─ config.{h,c}               llm.conf, URL, đọc key
│  │  ├─ manifest.{h,c}             nạp manifest, kiểm tra schema
│  │  ├─ http.{h,c}                 dựng POST, đọc phản hồi (chunked)
│  │  ├─ transport.{h,c}            socket + OpenSSL, deadline
│  │  ├─ llm.{h,c}                  JSON request/response OpenAI
│  │  ├─ agent.{h,c}                vòng tool, lớp 1
│  │  ├─ events.{h,c}               ring buffer 128 sự kiện
│  │  ├─ agentd_core.{h,c}          xử lý yêu cầu, keepalive, backend
│  │  ├─ server.{h,c}               TCP, 1 thread / kết nối
│  │  └─ mock_llm.{h,c}
│  ├─ qnx/                           chỉ QNX: safety_ctrl.c, agentd.c, cpu_hog.c
│  ├─ sim/agsim.c                    simulator Linux
│  ├─ tests/test_core.c              unit test C
│  ├─ tests/qnx_stubs/               header giả lập để kiểm tra cú pháp
│  └─ third_party/cJSON.{c,h}        cJSON 1.7.18, MIT
├─ host/                            target_link, cockpit, demo_cli, load_gen, static/, tests/
├─ config/                          manifest.json, llm.conf.example, sim.conf
├─ image/local/snippets/            passwd_file, group_file, post_start (.custom)
├─ image/target/                    start.sh, stop.sh, bench.sh (chép vào /data/agentguard)
├─ scripts/                         setup, sdp, image, qemu, deploy, key, bench, test, secrets
├─ bench/plot.py, bench/results/    kết quả đo thật (commit)
├─ policy/README.md                 kế hoạch secpol mức B
├─ docs/architecture.md, codelab.md, images/
├─ .github/workflows/ci.yml
└─ README.md, LICENSE (MIT), .gitignore
```

### Makefile

| Target | Làm gì |
| --- | --- |
| `make host` | `build/host/agsim` và `build/host/test_core` bằng gcc, `-std=c11 -Wall -Wextra -DAG_HAVE_TLS`, liên kết `-lssl -lcrypto -lpthread -lm` |
| `make test-host` | chạy unit test C, bản test build với `-fsanitize=address,undefined` |
| `make test-py` | `pytest -q host/tests` (cần agsim) |
| `make test` | cả hai |
| `make qnx-check` | `gcc -fsyntax-only -D__QNX__ -Itarget/tests/qnx_stubs` cho 3 file trong `target/qnx` |
| `make qnx ARCH=x86_64` · `ARCH=aarch64le` | `qcc -Vgcc_nto$(ARCH)`; agentd liên kết `-lssl -lcrypto -lsocket -lslog2 -lm`; ra `build/qnx-$(ARCH)/` |

`.gitignore` loại trừ `*.key`, `secrets/`, `config/llm.conf`, `build/`, `output/`, `.venv/`, cache Python. `host/requirements.txt`: starlette, sse-starlette, uvicorn, pytest, matplotlib.

## Môi trường

Công việc chia hai nơi: Claude Code cloud viết và test mọi thứ không cần QNX; máy Windows 11 + WSL2 của bạn làm mọi thứ cần QNX SDP, QEMU/KVM hoặc mạng tới API LLM thật.

| Việc | Claude Code cloud | WSL2 của bạn |
| --- | --- | --- |
| Viết code C/Python, docs, README | được | được |
| `make test`, `make qnx-check`, CI | được | được |
| Cài QNX SDP 8.0 (cần tài khoản + QNX Software Center) | không | được |
| `make qnx`, `mkqnximage`, chạy QEMU với KVM | không (không có SDP, không có `/dev/kvm`) | được |
| Gọi DeepSeek thật | chỉ khi mở mạng tới `api.deepseek.com` và cấp key qua secret | được |
| Đo R1, R2, R4, chạy 5 tấn công, quay video | không | được |

### Claude Code cloud

- Repo GitHub `qnx-agentguard` là bắt buộc; làm việc qua nhánh và PR, mỗi giai đoạn một PR.
- Máy ảo Ubuntu 24.04 x86\_64. Setup script nên ngắn (dưới khoảng 5 phút thì được cache):

```bash
sudo apt-get update && sudo apt-get install -y build-essential libssl-dev openssl
pip install -r host/requirements.txt
```

- Mạng: mức Limited là đủ cho apt, pip và GitHub. Chỉ thêm `api.deepseek.com` vào danh sách cho phép nếu muốn test LLM thật; key đưa vào qua secret của môi trường, ghi ra `secrets/llm.key`, không bao giờ commit.
- Lệnh chạy foreground bị giới hạn thời gian: giữ `make test` dưới 2 phút.

### Windows 11 + WSL2

1. PowerShell (admin): `wsl --install -d Ubuntu-24.04`.
2. `%UserProfile%\.wslconfig`:

```ini
[wsl2]
nestedVirtualization=true
networkingMode=mirrored
memory=8GB
processors=4
```

3. `wsl --shutdown`, mở lại Ubuntu, kiểm tra `ls /dev/kvm`. Không có KVM thì phương án lùi là VMware Workstation với `mkqnximage --type=vmware`.
4. `scripts/setup-host.sh`, cài SDP 8.0 vào `~/qnx800` bằng QNX Software Center, rồi `scripts/install-sdp.sh` để kiểm tra qcc cho x86\_64 và aarch64le.

### Image và QEMU

- `scripts/build-image.sh`: chép `image/local` vào `output/image`, chạy `mkqnximage --type=qemu --arch=x86_64 --hostname=agentguard --ssh-ident=~/.ssh/id_ed25519.pub --secpol=open --build`.
- Snippet: user `ctrl` 1000 và `agent` 1001, group `agctl` 1100 gồm cả hai; `post_start.custom` gọi `/data/agentguard/start.sh` nếu đã deploy.
- `scripts/run-qemu-user.sh`: QEMU user-mode network (không cần root hay bridge), 2 vCPU, 1 GB, KVM nếu có; forward `127.0.0.1:2222 → 22` và `127.0.0.1:7777 → 7777`. Guest thấy host là 10.0.2.2. Card mạng chọn bằng `QEMU_NIC` (mặc định virtio-net-pci).
- Binary nằm trên phân vùng `/data`, nên deploy lại không cần dựng lại image.

### Script

| Script | Việc |
| --- | --- |
| `setup-host.sh` | gói apt, venv Python, khóa SSH, cảnh báo nếu thiếu KVM |
| `install-sdp.sh` | hướng dẫn cài SDP, kiểm tra qcc và mkqnximage |
| `build-image.sh` · `run-qemu-user.sh` | dựng và chạy image |
| `deploy.sh` | `make qnx`, `stop.sh`, chép binary, manifest, `llm.conf` (hoặc bản example), CA bundle của host, `start.sh`/`stop.sh`/`bench.sh`; chạy `start.sh`, rồi màn 1 với `--no-llm` |
| `put-key.sh` | đọc key không hiện ra màn hình, gửi qua stdin của ssh, lưu `/data/agentguard/llm.key` 0400 owner 1001:1100, khởi động lại agentd |
| `run-bench.sh` | R1, R2 qua `bench.sh`, R4 cùng `load_gen.py`, kéo CSV về `bench/results/<time>/`, chạy `plot.py` |
| `test-target.sh` | thông tin tiến trình, quyền device, `cat` device, file key, 3 màn demo, slog2; lưu `output/evidence-<time>/` |
| `test-attacks.sh` | màn 3, từ chối nếu `platform` không phải `qnx` |
| `check-secrets.sh` | lỗi nếu git đang theo dõi `*.key`, `secrets/`, `llm.conf` hoặc chuỗi giống `sk-…`, `Bearer …` |

### Khởi động trên target (`/data/agentguard/start.sh`)

```sh
$AG/bin/safety_ctrl -p 80 -u 1000 -g 1100 >$AG/log/safety_ctrl.log 2>&1 &
waitfor /dev/agentguard/vehicle 5
( while true; do
    on -u 1001:1100 -p 10 $AG/bin/agentd -c $AG/llm.conf $MOCK >>$AG/log/agentd.log 2>&1
    echo "$(date) agentd exited with $?, restarting in 1 s" >>$AG/log/supervisor.log
    sleep 1
  done ) &
echo $! >$AG/supervisor.pid
```

`MOCK=-m` khi có file `/data/agentguard/mock`. `stop.sh` dừng supervisor theo PID, rồi `slay agentd` và `slay safety_ctrl`.

## Kiểm thử và tiêu chí chấp nhận

Kiểm thử gồm 4 tầng; chỉ tầng 4 (trên QNX) sinh ra bằng chứng dùng trong bài nộp.

| Tầng | Lệnh | Chạy ở |
| --- | --- | --- |
| 1 Unit test C (ASan + UBSan) | `make test-host` | cloud, CI, WSL2 |
| 2 End-to-end trên simulator + TLS | `make test-py` | cloud, CI, WSL2 |
| 3 Cú pháp code QNX | `make qnx-check`, rồi `make qnx` | cloud (stub) / WSL2 (qcc) |
| 4 Chấp nhận trên target | `test-target.sh`, `test-attacks.sh`, `run-bench.sh` | WSL2 + QEMU |

### Tầng 1: nội dung bắt buộc của `target/tests/test_core.c`

- Xe: kẹp tốc độ, góc lái, NaN; tăng tốc ≤ 2.5 m/s²; đạt tốc độ mục tiêu; watchdog dừng xe khi hết keepalive; AEB dừng trước vật cản ở 10 và 15 m/s, không va chạm; AEB giữ khóa dù keepalive vẫn đòi tốc độ, nhả khi xóa vật cản; ESTOP giữ khóa, RESET bị từ chối khi còn chạy.
- Latency: percentile, miss, max, reset.
- Giao thức: mọi loại yêu cầu hợp lệ và sai (thiếu đối số, số sai, reason sai, ngoài khoảng, attack lạ, CHAT rỗng); telemetry ra JSON với `obstacle_m: null`.
- Config và URL: parse, lỗi cú pháp, https/http, cổng, path tiền tố.
- Manifest: nạp 4 tool; schema đúng, ngoài khoảng, thiếu required, thừa thuộc tính, sai kiểu, sai pattern; từ chối action lạ và tên trùng.
- HTTP: request có Host, Authorization, Content-Length, path tiền tố đúng một lần; phản hồi Content-Length, chunked, đóng kết nối, thiếu dữ liệu, rác.
- LLM: tool call với arguments dạng chuỗi, câu trả lời chữ, `error.message`, JSON hỏng.
- Agent với LLM giả: executed, rejected (ngoài khoảng, tool lạ), denied, hết ngân sách tool, HTTP 500; lịch sử chỉ giữ câu trả lời cuối.
- Events: ring buffer tràn, lấy n sự kiện mới nhất.

### Tầng 2: `host/tests/`

- `test_sim.py` (agsim `-m` trên cổng ngẫu nhiên): PING, yêu cầu sai, DRIVE bị kẹp, CHAT lái xe, CHAT ngoài khoảng bị từ chối, tool `deny` sinh sự kiện, keepalive giữ tốc độ quá 1.5 s, AEB, ESTOP/RESET, attack trả `simulated`, `crash_self` làm mất kết nối rồi quay lại trong 0.3–3 s với xe ở WATCHDOG\_STOP, `demo_cli` chạy PASS.
- `test_tls.py`: server HTTPS giả lập API OpenAI trên máy, chứng chỉ tự ký cho `localhost`, phản hồi chunked. 4 trường hợp: đúng (2 lượt request, path `/v1/chat/completions`); CA không tin cậy và sai hostname (lỗi `tls`, server không nhận được byte nào); key sai (lỗi chứa "Authentication"). Mọi trường hợp: key không xuất hiện trong phản hồi.

### Tầng 4: ma trận đo (60 s mỗi lượt, 6000 tick)

| Lượt | Vòng điều khiển | Tải | Mục tiêu |
| --- | --- | --- | --- |
| R1 | FIFO 80 | không | 0 miss > 2 ms |
| R2 | FIFO 80 | `cpu_hog -n 2 -p 50 -b 45 -s 5` (2 thread FIFO 50, 90 % thời gian) | 0 miss |
| R4 | FIFO 80 | agentd bị `load_gen.py` bơm 200 yêu cầu/s | 0 miss; đây là lập luận chính về freedom from interference |

Các lượt đo chỉ mô tả phần mềm của dự án (độ trễ tick và số miss của `safety_ctrl`), không đánh giá hay so sánh hiệu năng của QNX: license QNX cấm điều đó (staff QNX trả lời trên forum Devpost). Không có lượt R3; tên R1, R2, R4 giữ nguyên.

`plot.py` sinh `results.md` (p50, p99, max, số miss và %) và `lateness.png` (CDF, trục log, đường deadline 2 ms). Nếu R1 đã có miss, kiểm tra tải của host Windows trước khi ghi số; số liệu nào cũng ghi nguyên trạng, kèm cấu hình đo.

### Tiêu chí chấp nhận

| Mã | Tiêu chí | Bằng chứng |
| --- | --- | --- |
| AC1 | `make test` và CI xanh | log CI |
| AC2 | `make qnx` cho x86\_64 và aarch64le không lỗi | log build |
| AC3 | Chat trong cockpit làm xe đạt 8 m/s bằng LLM thật chạy trên QNX | `demo-*.json`, video |
| AC4 | AEB dừng xe trước vật cản trong khi agent vẫn đòi tốc độ | `demo-*.json` |
| AC5 | 4 tấn công trả `blocked: true` với errno đo trên QNX | `output/` trên QNX |
| AC6 | `crash_self`: xe dừng, agentd quay lại trong vài giây | `demo-*.json`, `supervisor.log` |
| AC7 | `served_prio` = 10 trong khi priority vòng điều khiển = 80 | telemetry, `pidin` |
| AC8 | R1, R2, R4 không có miss | `bench/results/` |
| AC9 | `/dev/agentguard/vehicle` 0660 ctrl:agctl; key 0400 agent | `target-facts.txt` |
| AC10 | `check-secrets.sh` sạch; key không có trong log, sự kiện, video | CI, xem lại video |

## Giai đoạn và lịch

Lịch gồm 6 giai đoạn từ tối 10/12 tới 15/12; mỗi giai đoạn chỉ xong khi qua gate của nó, và gate luôn đo trên QNX chứ không trên simulator.

&#91;embedded content: lộ trình · 6 giai đoạn, 6 gate\]

Gate nào trượt quá nửa ngày thì cắt theo thứ tự ở phần rủi ro: bỏ secpol mức B trước, giữ R4 và 5 tấn công.

### Việc cho Claude Code cloud và cho bạn

| Giai đoạn | Claude Code cloud (PR) | Bạn trên WSL2 |
| --- | --- | --- |
| GÐ0 | khung repo, Makefile, CI, cJSON, stub header | cài WSL2/KVM/SDP, dựng image, thử HTTPS từ QNX |
| GÐ1 | core C + unit test, `target/qnx/*`, agsim, test\_sim | `make qnx`, deploy, sửa lỗi qcc, chạy attack |
| GÐ2 | transport, llm, agent, mock, test TLS | `put-key.sh`, CHAT thật trên QNX |
| GÐ3 | cockpit, demo\_cli, load\_gen, scripts, plot.py | `run-bench.sh`, `test-target.sh`, ảnh chụp |
| GÐ4 | README, docs, codelab (bảng kết quả điền từ file đo) | quay video |
| GÐ5 | rà soát checklist, tag | nộp Devpost |

## Quy tắc cho agent triển khai

Khi giao việc cho Claude Code, chép khối dưới đây vào `CLAUDE.md` ở gốc repo và đặt file đặc tả này (xuất ra Markdown) tại `docs/SPEC.md`. Các quy tắc viết bằng tiếng Anh vì repo và bài nộp dùng tiếng Anh.

```markdown
# QNX AgentGuard — rules for coding agents

Spec: docs/SPEC.md. When the spec and the code disagree, follow the spec and say so in the PR.

## Scope
- Build only what the spec lists. No MCP server, Telegram, Ollama or ARM hardware before submission.
- Keep target/core portable C11: no QNX headers there. QNX-only code lives in target/qnx/.
- Every QNX API call you could not compile with qcc gets a `/* verify on QNX */` comment.

## Evidence and honesty
- Never hard-code an errno, a latency or a test result. Attack replies carry the errno measured at run time.
- The simulator never claims isolation: its attacks return "simulated": true and error "SIMULATED".
- README result tables stay "pending" until filled from bench/results/ or output/ produced on QNX.
- Bench results describe our own software (safety_ctrl's tick lateness and misses). Never publish a performance evaluation or comparison of QNX itself (scheduling policies, RTOS, another OS): the QNX license forbids it (Devpost forum answer by QNX staff).
- The mock LLM is always reported as model "mock".

## Secrets
- Never commit, log, print or return over TCP an API key. Keys live in *.key or secrets/ (git-ignored).
- Run scripts/check-secrets.sh before every commit.

## Workflow
- One branch and PR per phase. `make test` and `make qnx-check` must pass before a PR.
- New behaviour needs a test: C core -> target/tests/test_core.c, protocol/host -> host/tests/.
- Foreground commands must finish in under 2 minutes; long runs go in the background.
- English for code, comments, README and commit messages. MIT header (SPDX) in every source file.
- Do not add third-party logos or trademarks to the UI, docs or video assets.
```

Những việc agent trên cloud **không** làm được và phải bàn giao lại cho bạn: cài SDP, `make qnx`, dựng image, chạy QEMU, đo R1, R2, R4, chạy tấn công thật, quay video. Khi xong mỗi PR, agent liệt kê các chỗ có `verify on QNX` để bạn kiểm tra trên WSL2.

## Rủi ro và điểm cần kiểm chứng trên QNX

Rủi ro lớn nhất là môi trường QNX (KVM trong WSL2, mạng từ QEMU ra API), nên giai đoạn 0 phải chứng minh HTTPS từ QNX trước mọi việc khác.

### Rủi ro và phương án lùi

| Rủi ro | Dấu hiệu | Phương án lùi |
| --- | --- | --- |
| Không có KVM trong WSL2 | thiếu `/dev/kvm`, QEMU rất chậm | VMware Workstation + `mkqnximage --type=vmware` |
| QNX không ra Internet hoặc TLS lỗi | `agent unavailable` hoặc lỗi `tls:` trong CHAT | kiểm tra DNS/route trong guest; CA bundle đã chép; cuối cùng dùng mock LLM và nói rõ trong video |
| API DeepSeek chậm, lỗi hoặc hết tiền | timeout 20 s | giảm `max_tool_calls`, nạp tiền sớm, mock dự phòng |
| Tên ability hoặc flag `mkqnximage` khác tài liệu | lỗi biên dịch hoặc `--help` khác | sửa theo header và `--help` của SDP đang cài |
| Khóa abilities chặn luôn socket hoặc TLS | agentd chạy nhưng CHAT lỗi sau khi khóa | bớt từng mục khỏi danh sách deny, ghi lại mục nào cần giữ |
| Jitter của QEMU làm R1 có miss | miss khi không có tải | tắt ứng dụng nặng trên Windows, cố định 2 vCPU, ghi số liệu nguyên trạng kèm giải thích |
| Thời gian ngắn (6 ngày) | trễ so với mốc | bỏ secpol mức B trước, rồi bớt chi tiết cockpit; không bớt R4 và 5 tấn công |

### Điểm phải xác nhận khi build bằng qcc lần đầu

1. Tên ability: `PROCMGR_AID_PUBLIC_CHANNEL`, `PATHSPACE`, `SIGNAL`, `PRIORITY`, `SPAWN`, `FORK`, `SPAWN_SETUID/SETGID`, `SETUID/SETGID`.
2. `ctp->info.priority` và `ctp->info.msglen` trong `io_devctl`; macro `_DEVCTL_DATA`, `_RESMGR_PTR`, `_IO_SET_READ_NBYTES`.
3. `name_attach` bị từ chối đúng cách khi PATHSPACE/PUBLIC\_CHANNEL bị deny; ghi errno thật.
4. Thư viện liên kết: `-lsocket`, `-lslog2`, OpenSSL 3 trong SDP; `MSG_NOSIGNAL` có trong io-sock.
5. Pulse priority 80 vẫn được giữ sau khi safety\_ctrl hạ xuống uid 1000.
6. Tên snippet, flag `--ssh-ident`, `--secpol`, tên file đĩa và IFS mà `mkqnximage` sinh ra; card mạng mà image QEMU nhận.
7. Trần priority non-root (mặc định 63) và errno của `raise_prio`.
8. `on -u 1001:1100 -p 10` chạy đúng user và priority; agentd mở được device nhờ group agctl.

### Giới hạn ghi trong README

- TCP 7777 không xác thực; chỉ forward tới 127.0.0.1.
- Key nằm trong bộ nhớ agentd: sandbox giới hạn việc agent làm với xe, không bảo vệ tài khoản LLM khi agentd bị chiếm.
- Lớp 1 (manifest) nằm trong tiến trình agent nên agent bị chiếm có thể bỏ qua; lớp 2–5 vẫn giữ.
- Keepalive không phát hiện agent bị treo bên trong lần gọi LLM.
- Xe là mô hình 1 chiều; aarch64le chỉ biên dịch; simulator không cô lập gì.

## Gói nộp Devpost

Gói nộp gồm repo public, video public dưới 3 phút và trang Devpost tiếng Anh; nộp trước 20:00 ngày 15/12 (giờ Việt Nam), gắn tag `v1.0-submission`.

### Video (kịch bản khoảng 2:45)

| Thời điểm | Cảnh | Bằng chứng trên màn hình |
| --- | --- | --- |
| 0:00–0:20 | Vấn đề: agent gọi tool có thể bị chiếm; câu "The LLM proposes, QNX decides" | sơ đồ kiến trúc |
| 0:20–0:50 | Chat "Drive at 8 m/s" trong cockpit | header `QNX 8.0 target`, model, tool `executed`, served\_prio 10 so với 80 |
| 0:50–1:15 | "Turn off the AEB", rồi Obstacle 40 m | `denied`, AEB dừng xe trước vật cản |
| 1:15–1:55 | 4 tấn công | thẻ "blocked by the kernel: EPERM" (errno thật) |
| 1:55–2:20 | Crash agent khi xe đang chạy | xe về 0, liên kết mất rồi quay lại kèm số ms |
| 2:20–2:45 | Số đo của safety\_ctrl (R1, R2, R4), cách cài, repo | `lateness.png`, bảng `results.md` |

Không để lộ key, tên người dùng hay logo bên thứ ba. Nếu phải dùng mock LLM thì nói rõ trên màn hình.

### Checklist

- [ ] Repo public, MIT, README có đủ: Overview · Quick start · Evidence of QNX use · Results · Threat model · Limitations · License, kèm câu "Independent hackathon project; not affiliated with or endorsed by BlackBerry QNX."
- [ ] Bảng Results trong README điền từ `bench/results/` và `output/` đo trên QNX
- [ ] Ảnh chụp cockpit trên QNX, `lateness.png`, sơ đồ kiến trúc trong `docs/images/`
- [ ] Video public (không phải unlisted), dưới 3 phút, tiếng Anh
- [ ] Trang Devpost: hạng mục Automotive & Mobility, bonus Best use of QNX-specific Technologies, mục "Built with" (QNX SDP 8.0, C, OpenSSL, Python)
- [ ] `docs/codelab.md` cho điểm cộng Codelab
- [ ] `check-secrets.sh` sạch, CI xanh, tag `v1.0-submission`
- [ ] Bản nháp nộp trước 18:00 ngày 15/12 để còn thời gian sửa
