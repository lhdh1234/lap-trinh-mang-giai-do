# Thiết kế Network Core (Phase 2)

Tài liệu mô tả đúng những gì đã được cài đặt và kiểm thử trong Phase 2. Giao thức: xem `PROTOCOL.md`; kiến trúc tổng thể: `ARCHITECTURE.md`. Phase 2 **chưa** có phiên người chơi (guest session), lobby hay luật chơi: worker chỉ là một "mock match" trả lời HELLO/PING/ECHO.

## 1. Thành phần và file

| Module | File | Vai trò |
| --- | --- | --- |
| Cấu hình chung | `include/conquest/net_config.h` | Mọi giới hạn (frame, buffer, timeout, số worker) ở một chỗ |
| Giao thức | `include/conquest/protocol.h`, `src/common/protocol.c` | Mã hóa/giải mã header, kiểm tra payload; dùng chung server và client |
| Buffer mạng | `include/conquest/netbuf.h`, `src/common/netbuf.c` | `InBuf` (nhận, cắt frame) và `OutQ` (hàng đợi gửi, `writev`) |
| Tiện ích socket | `include/conquest/netutil.h`, `src/common/netutil.c` | listen/connect, `O_NONBLOCK`, self-pipe, `SIGPIPE` |
| IPC | `include/conquest/ipc.h`, `src/server/ipc.c` | Kênh điều khiển supervisor↔worker, truyền fd bằng `SCM_RIGHTS` |
| Main Server | `src/server/supervisor.c`, `src/server/main.c` | Listener, fork worker, chuyển giao client, reap |
| Match Worker | `src/server/worker.c` | Vòng `poll`, trạng thái kết nối, timeout, backpressure |
| Logger | `include/conquest/logger.h`, `src/server/logger.c` | Thread ghi log bất đồng bộ |
| Client network | `include/conquest/netclient.h`, `src/client/netclient.c` | Module không chặn để tích hợp vào game client |
| Demo | `src/client/demo_main.c` → `build/cq_client` | Network demo trong Terminal, không phụ thuộc UI |
| Kiểm thử | `tests/test_protocol.c`, `test_logger.c`, `test_network.c`, `stress.c` | Xem mục 9 |

Bố cục thư mục khác sơ đồ dự kiến trong `ARCHITECTURE.md` (`common/`, `server/`, `client/` ở gốc): dự án giữ `include/conquest/` + `src/<module>/` đã dùng từ Phase 1 (`src/ui`) để không di chuyển mã đã nghiệm thu. Ranh giới network / protocol / UI vẫn tách biệt: `src/ui` không include header network và ngược lại.

## 2. Luồng kết nối Client–Server

```text
client                         supervisor (main server)                    worker (match N)
  │ connect() ───────────────────▶ accept4()  (non-blocking listener)
  │                               chọn worker còn chỗ (hoặc fork mới)
  │                               sendmsg(SCM_RIGHTS, fd) ─────────────────▶ recvmsg(): nhận fd
  │                               close(fd)  (supervisor bỏ bản sao)          thêm Conn vào poll()
  │ HELLO(name) ───────────────────────────────────────────────────────────▶ kiểm tra → WELCOME
  │ ◀──────────────────────────────────────────── WELCOME(session, match_id, worker_pid)
  │ PING / ECHO ◀──────────────────────────────────────────────────────────▶ PONG / ECHO
  │ DISCONNECT (hoặc đóng socket) ─────────────────────────────────────────▶ đóng Conn
  │                               ◀─── IPC_CLIENT_LEFT ───────────────────── báo supervisor giảm số client
```

Quyết định quan trọng: **supervisor không bao giờ đọc dữ liệu client**. Nó chỉ accept, chọn worker rồi chuyển fd. Handshake (HELLO/WELCOME) do worker xử lý. Vì vậy một socket client chỉ có đúng một tiến trình đọc/ghi, và supervisor không bị chặn bởi client chậm hay gửi HELLO lỗi. (Sơ đồ gốc ghi supervisor "validate initial connection"; việc validate nằm ở worker để giữ đúng nguyên tắc này.)

Chính sách chọn worker (`pick_and_send`): *fill-first* — worker `RUNNING` đầu tiên còn chỗ (`clients < per_worker`); nếu không có thì `fork` worker mới (tối đa `max_workers`); hết chỗ thì gửi `ERROR SERVER_FULL` rồi đóng. Tổng số client bị giới hạn bởi `max_clients`.

## 3. Vòng đời Main Server và Match Worker

**Main Server (`supervisor_run`)** — đơn luồng, một vòng `poll()`:
1. `cq_listen_tcp` (socket → `SO_REUSEADDR` → bind → listen → `O_NONBLOCK`), in `LISTENING <port>` ra stdout.
2. `poll` trên: self-pipe tín hiệu, listener, và control socket của từng worker (timeout 500 ms).
3. Khi listener sẵn sàng: `accept_clients` (accept4 tới khi `EAGAIN`; có fd dự phòng `/dev/null` để xử lý `EMFILE` mà không quay vòng vô hạn).
4. Khi control socket có dữ liệu: `IPC_CLIENT_LEFT` giảm bộ đếm; worker rỗng quá `worker_idle_ms` được đánh dấu `STOPPING` rồi nhận `IPC_STOP` (đánh dấu trước, gửi sau ⇒ không thể có `ASSIGN` chen vào giữa).
5. `SIGCHLD` ghi một byte vào self-pipe; vòng lặp gọi `reap_children` = `waitpid(-1, WNOHANG)` lặp tới hết ⇒ không zombie. Worker bị `SIGKILL` chỉ làm mất client của nó: slot được giải phóng, server tiếp tục nhận kết nối và fork worker mới.
6. `SIGINT/SIGTERM` → `begin_shutdown`: đóng listener, gửi `IPC_STOP` + `SIGTERM` cho worker, chờ tối đa `shutdown_ms` rồi `SIGKILL` kẻ còn lại, `waitpid` hết, thoát mã 0.

**Match Worker (`worker_run`)** — chạy trong tiến trình con của `fork()`:
1. Con đặt `g_sig_wr = -1` ngay đầu (handler thừa kế của cha không được ghi vào số fd mà con sắp đóng/tái dùng), rồi đóng mọi fd không thuộc về nó: listener, self-pipe của cha, control socket của worker khác, và **socket client đang chuyển giao** (đã được accept trước `fork` nên con thừa kế một bản sao; phải đóng, nếu không `close()` của worker không bao giờ gửi FIN — lỗi này đã được test bắt được).
2. Cài lại handler (`SIGINT/SIGTERM` → self-pipe, `SIGCHLD` mặc định, `SIGPIPE` bỏ qua).
3. Sau fork mới tạo logger thread.
4. Vòng `poll`: self-pipe, control socket, các client. Thoát khi `stopping` và hết client.
5. Shutdown: gửi `DISCONNECT("server shutdown")` cho mọi client, đợi flush tối đa `shutdown_ms`, `logger_stop`, giải phóng buffer, đóng fd, exit 0.

**Fork và pthread:** supervisor luôn đơn luồng, `fork()` chỉ gọi từ supervisor; thread logger chỉ tồn tại trong worker, tạo sau fork. Không có tình huống fork trong tiến trình đa luồng (không thừa kế mutex đang bị giữ).

## 4. Chuyển giao socket (SCM_RIGHTS)

- Mỗi worker có một `socketpair(AF_UNIX, SOCK_SEQPACKET)`: mỗi bản ghi 8 byte `{type, session}` là một datagram nguyên vẹn (không cần framing riêng); `IPC_ASSIGN` gửi kèm fd bằng ancillary data `SCM_RIGHTS` (`ipc_send`/`ipc_recv`, `src/server/ipc.c`).
- Gửi: `sendmsg(MSG_NOSIGNAL)`; nhận: `recvmsg(MSG_CMSG_CLOEXEC)`. Supervisor `close(cfd)` ngay sau khi `sendmsg` thành công, nên chỉ worker còn giữ socket.
- Control socket là non-blocking ở cả hai phía; nếu hàng đợi của worker đầy (`EAGAIN`) client bị từ chối thay vì làm treo supervisor. Worker giữ danh sách `CLIENT_LEFT` chưa gửi được và đăng ký `POLLOUT` cho control socket khi cần.
- Giới hạn: số client của mỗi worker do supervisor đếm (tăng khi chuyển giao, giảm khi nhận `CLIENT_LEFT`), không phải trạng thái thật theo thời gian thực; nếu worker chết đột ngột, bộ đếm của nó bị hủy cùng slot. Không có chuyển client giữa các worker hay reconnect giữ phiên (ngoài Phase 2).

## 5. Poll phục vụ nhiều client

Trong `worker_run` mỗi vòng lặp dựng lại mảng `pollfd`: `[0]` self-pipe, `[1]` control socket, `[2..]` các client.
- `POLLIN` chỉ khi client **không** bị `paused` (backpressure) và không `closing`.
- `POLLOUT` **chỉ** khi hàng đợi gửi của client không rỗng. Thường `process_frames` → `conn_flush` đã ghi xong ngay (ghi lạc quan), nên `POLLOUT` hiếm khi cần.
- `POLLERR|POLLNVAL` → đóng; `POLLHUP` không kèm `POLLIN` → đóng; `POLLHUP|POLLIN` vẫn đọc cho tới EOF.
- Mỗi client có `InBuf` (đúng một frame tối đa: 12 + 64 KiB) và `OutQ` (tối đa `CQ_SENDQ_MAX` = 512 KiB) riêng ⇒ bộ nhớ mỗi kết nối bị chặn.
- Chống chặn lẫn nhau: mọi socket non-blocking; mỗi lần `POLLIN` chỉ một `read`; ghi tới khi `EAGAIN`.
- **Backpressure:** khi `OutQ` ≥ `CQ_SENDQ_HIGH` (128 KiB) client bị `paused` (ngừng đọc, các frame đã nhận nằm yên trong `InBuf`); khi flush đưa `OutQ` ≤ `CQ_SENDQ_LOW` (32 KiB) thì resume và xử lý nốt frame đang chờ (`conn_flush`). TCP tự dồn áp lực về phía client gửi.
- **Client chậm:** có dữ liệu chờ gửi nhưng không ghi thêm được byte nào trong `stall_ms` ⇒ bị đóng (`slow client dropped`). Test: client gửi 9 MB không đọc, client khác trên cùng worker có RTT tệ nhất 1 ms.
- **Timeout:** handshake (`handshake_ms`), im lặng quá `idle_ms` ⇒ `ERROR TIMEOUT` rồi đóng. Vòng `poll` có timeout 500 ms để quét timeout (không busy-wait).

## 6. pthread: logging bất đồng bộ (`src/server/logger.c`)

- Hàng đợi vòng cố định `CQ_LOG_QUEUE_LEN` (1024) dòng × 256 byte, bảo vệ bằng `pthread_mutex_t`; `pthread_cond_t not_empty` đánh thức consumer (`pthread_cond_wait` trong vòng `while`, không polling).
- Producer (`logger_log`): định dạng dòng **ngoài** mutex, khóa chỉ để chèn vào ring, rồi `pthread_cond_signal`.
- Consumer: lấy tối đa 32 dòng dưới mutex, **nhả mutex rồi mới** `fputs/fflush` (file I/O ngoài vùng khóa).
- Chính sách đầy: dòng `DEBUG/INFO` bị bỏ (đếm `dropped`); `WARN/ERROR` ghi đè dòng cũ nhất ⇒ producer không bao giờ chờ. Khi `logger_stop` báo số dòng đã mất.
- Dừng: đặt cờ `stopping`, signal, `pthread_join` (consumer xả hết hàng đợi trước khi thoát), rồi `destroy` mutex/cond và free.
- Thread chỉ nhận chuỗi; không đụng vào `Conn`/trạng thái worker. Toàn bộ kết nối nằm trong luồng chính của worker.
- Test: `tests/test_logger.c` (4 producer × 2000 dòng không mất dòng nào; 2000 lời gọi vào sink 20 ms/dòng hoàn thành trong vài ms; shutdown xả hàng đợi), chạy được dưới ThreadSanitizer (`make test-tsan`).

## 7. Advanced I/O: kỹ thuật, vị trí, mục đích

| Kỹ thuật | File / hàm | Giải quyết vấn đề |
| --- | --- | --- |
| Non-blocking socket (`fcntl`/`O_NONBLOCK`, `accept4(SOCK_NONBLOCK)`, `connect` không chặn) | `cq_set_nonblock`, `cq_listen_tcp`, `cq_connect_start` (`netutil.c`) | Một client chậm không chặn vòng `poll`; client không làm đứng UI |
| `writev` (header + payload không copy gộp) | `outq_flush` (`netbuf.c`) | Một syscall cho nhiều frame/2 vùng đệm; `OutMsg` giữ header 12 byte và payload riêng |
| Partial vectored write | `outq_flush` + `outq_advance` | `writev` có thể ghi giữa header hoặc giữa payload; offset `sent` mỗi message tiếp tục đúng byte (test `test_outq_partial_writev` với `SO_SNDBUF` 2 KiB) |
| Partial read / frame cắt dòng | `inbuf_fill`, `inbuf_next`, `inbuf_pop` | TCP là luồng byte: frame bị chia nhỏ hoặc gộp được ghép bằng header-trước, rồi chờ đủ payload |
| `EINTR`, `EAGAIN`/`EWOULDBLOCK` | `inbuf_fill`, `outq_flush`, `ipc_send/ipc_recv`, `accept_clients` | Thử lại khi bị tín hiệu cắt; dừng khi hết dữ liệu. `EAGAIN` được test (client chậm, backpressure). `EINTR` được test cho `inbuf_fill` (`test_inbuf_fill_retries_on_eintr`: 24 SIGALRM ngắt `read`, vẫn nhận đúng frame); với `writev`/`sendmsg`/`accept4` chỉ xác nhận bằng đọc mã (cùng mẫu `if (errno == EINTR) continue`) |
| `SIGPIPE` | `cq_ignore_sigpipe`; `MSG_NOSIGNAL` trong `ipc_send` | Ghi vào socket đã đóng trả `EPIPE` thay vì giết tiến trình (test `test_outq_cap_and_epipe`) |
| Self-pipe + signal handler tối thiểu | `on_signal`, `cq_selfpipe_create` | Handler chỉ `write` một byte (async-signal-safe); mọi xử lý SIGINT/SIGTERM/SIGCHLD diễn ra trong vòng `poll` |
| Giới hạn bộ nhớ và backpressure | `CQ_SENDQ_*`, `process_frames`, `conn_flush` (`worker.c`) | Bộ nhớ mỗi kết nối bị chặn; chặn client gửi nhanh – đọc chậm |
| IPC non-blocking trong event loop | `ipc_send/ipc_recv`, `left_flush` | Control socket nằm trong `poll`, không chặn worker/supervisor |
| `TCP_NODELAY` | `cq_connect_start`, `conn_add` | Frame nhỏ không bị Nagle làm trễ |

**Không dùng:** `readv` — `InBuf` là một vùng liên tục đọc bằng `read`, không có hai vùng đệm tách rời để gom; thêm `readv` chỉ để có tên kỹ thuật sẽ là trang trí. `sendfile`, `epoll`, `select`: không có chức năng cần dùng.

## 8. Ánh xạ kiến thức môn học → mã

| Chủ đề | Vị trí | Cách chứng minh khi bảo vệ |
| --- | --- | --- |
| TCP socket (socket/setsockopt/bind/listen/accept/connect) | `cq_listen_tcp`, `accept_clients`, `cq_connect_start` | `strace -f -e trace=socket,setsockopt,bind,listen,accept4 build/cq_server` |
| Byte order, framing | `protocol.c`, `cq_put_u32/cq_get_u32` | `xxd` của một frame (xem mục 10) |
| `fork`, quản lý tiến trình | `spawn_worker`, `reap_children` | `ps --forest -o pid,ppid,stat,cmd`, kill một worker |
| Signal | `on_signal`, `begin_shutdown`, `cq_ignore_sigpipe` | `kill -TERM <server>`, `kill -9 <worker>` |
| IPC (Unix domain socket, SCM_RIGHTS) | `ipc_send`, `ipc_recv` | `strace -f -e trace=sendmsg,recvmsg` |
| I/O multiplexing `poll` | `supervisor_run`, `worker_run` | `strace -f -e trace=poll,ppoll`; 100 client trong 1 thread |
| Pthread, mutex, condvar | `logger.c` | `test_logger` + `make test-tsan` |
| Non-blocking + advanced I/O | mục 7 | Test `slow_client`, `backpressure`, `outq_partial_writev` |
| Vòng đời, shutdown, zombie | mục 3 | Test `graceful_shutdown`, `many_clients…reaped`, `worker_crash` |

## 9. Kiểm thử

| Lệnh | Nội dung |
| --- | --- |
| `make test-protocol` | Header big-endian, `EINTR` khi đọc, từng cách cắt cụt, magic/version/type/oversize, kiểm tra payload, phân mảnh 1 byte/lần, gộp nhiều frame, frame cắt dở, EOF giữa frame, `writev` từng phần, trần `OutQ`, `EPIPE` |
| `make test-logger` | Thứ tự, nhiều producer, chính sách đầy, sink chậm, shutdown |
| `make test-network` | Chạy cả hai bộ trên + test tích hợp với `cq_server` thật (mục 10 liệt kê) |
| `make test-asan` | Toàn bộ bộ trên dưới AddressSanitizer + UBSan |
| `make test-tsan` | Logger và toàn bộ server dưới ThreadSanitizer |
| `build/cq_stress` | Tải 10/50/100 client (tham số `--clients`), latency, CPU, RSS (kết quả thực: `STATUS.md`) |

Test tích hợp (`tests/test_network.c`, mỗi test tự khởi động và dừng server): kết nối thất bại; một client (PING/ECHO rỗng/ECHO 64 KiB); frame phân mảnh từng byte, cắt giữa header/payload, 50 frame trong một `send`; 13 loại đầu vào lỗi + ngắt giữa frame + 60 kết nối rác (client "chứng" cùng worker không bị ảnh hưởng); 16 client trên 4 worker với phân phối đúng, SERVER_FULL, worker rỗng bị dừng và reap; client chậm; backpressure 3,6 MB mỗi chiều; 360 kết nối rồi so số fd; kill -9 một worker; SIGTERM/SIGINT; timeout handshake/idle.

## 10. Hướng dẫn demo

Build: `make server client stress`. Mở nhiều Terminal (hoặc tmux) từ thư mục gốc của repo:

```sh
# T1: server, 2 client mỗi worker để dễ thấy việc tạo worker
build/cq_server --port 5555 --per-worker 2 --worker-idle-ms 5000 --log-dir build/logs
# T2: cây tiến trình (supervisor + worker) và fd
watch -n1 'ps --forest -o pid,ppid,stat,cmd -C cq_server'
# T3, T4, T5: client
build/cq_client --port 5555 --name alice     # gõ: ping | echo xin chao | quit
```

1. **TCP + protocol:** `ping`/`echo` trong `cq_client`; `WELCOME` in `session`, `match`, `worker_pid`. Xem byte thật: `python3 -c "import socket,struct;s=socket.create_connection(('127.0.0.1',5555));s.send(bytes.fromhex('4351010100000001')+struct.pack('>I',3)+b'bob');print(s.recv(64).hex())"` (magic `4351`, version `01`, type `02`=WELCOME, request_id, độ dài `0000000c`).
2. **Nhiều client + fork:** mở 5 `cq_client`: `match=1` cho hai client đầu, `match=2`, `match=3`...; `ps --forest` hiện từng worker là con của server. `ls -l /proc/<worker_pid>/fd` cho thấy chỉ vài fd.
3. **Chuyển giao socket:** `strace -f -p <server_pid> -e trace=sendmsg,accept4` và `strace -p <worker_pid> -e trace=recvmsg` (thấy `SCM_RIGHTS`).
4. **Poll:** `strace -p <worker_pid> -e trace=poll` khi 3 client đang gửi ECHO: một thread phục vụ tất cả.
5. **Zombie/SIGCHLD:** thoát hết client, 5 s sau worker tự dừng; `ps` không còn `Z`. `kill -9 <worker_pid>`: client của nó thấy `[closed]`, worker khác và server vẫn chạy.
6. **Pthread log:** `cat build/logs/match-1.log` (có luồng ghi log riêng: `ps -L -p <worker_pid>` thấy 2 thread); `make test-logger` cho thấy 2000 lời gọi log vào sink chậm vẫn trả về tức thì.
7. **Backpressure/non-blocking:** `build/test_network slow` và `build/test_network backpressure` (lọc theo tên).
8. **Graceful shutdown:** `Ctrl-C` ở T1 (hoặc `kill -TERM`): client in `[BYE] server: server shutdown`, tiến trình thoát mã 0, `ps` sạch.
9. **Tải:** `build/cq_stress --port 5555 --clients 100 --rounds 200 --server-pid <server_pid>`.

## 11. Giới hạn đã biết

- Chỉ IPv4 và địa chỉ IP số (không phân giải tên miền).
- Worker rỗng bị dừng sau `worker_idle_ms` rồi tạo lại khi cần; match không được giữ trạng thái giữa các worker (chưa có game).
- Bộ đếm client của supervisor có độ trễ so với thực tế một vòng IPC; trong đợt kết nối dồn dập supervisor có thể mở thêm worker trước khi nhận `CLIENT_LEFT` (kiểm thử `invalid_input` đã gặp và vô hại).
- Bản thường thoát worker bằng `_exit`; bản build với sanitizer (`__SANITIZE_ADDRESS__`) dùng `exit` để LeakSanitizer cũng kiểm worker. Child giải phóng các bản sao heap của supervisor (`pfds`, `who`, `slots`) trước khi chạy, nếu không LSan báo nhầm chúng là leak của worker. Đã chứng minh bằng canary: cố ý rò 777 byte trong worker thì LSan bắt được, và bản thật không có báo cáo nào.
- Worker bị SIGKILL/crash không chạy LSan (hiển nhiên); đường dọn dẹp của nó chỉ được kiểm qua việc supervisor release slot và không còn zombie.
- Chưa có mã hóa/xác thực (TCP trong môi trường lab).

## 12. Phase 3: mở rộng IPC và chuyển giao phòng

Đầy đủ ở `LOBBY_DESIGN.md` §6; tóm tắt phần mạng:

- **Kênh điều khiển** supervisor↔worker vẫn là `AF_UNIX/SOCK_SEQPACKET` nhưng mỗi bản ghi nay có header 12 byte (`type, session, len`) + khối dữ liệu (≤ `IPC_DATA_MAX`) + tối đa **một** fd (SCM_RIGHTS). Bản ghi sai kích thước bị loại và fd đính kèm được đóng (không rò fd). Không mang dữ liệu game.
- **Vai trò worker** (`WR_ECHO`, `WR_LOBBY`, `WR_MATCH`) chạy trên cùng lõi `worker.c`, nên framing/backpressure/timeout/logger không đổi.
- **Một tiến trình đọc socket tại một thời điểm:** thành viên bị `frozen` (ngừng POLLIN) từ khi START được chấp nhận; chỉ sau khi Match Worker gửi ACK Lobby mới đóng bản sao fd. Các byte đã đọc nhưng chưa xử lý đi theo fd (`leftover`) và được nạp vào `InBuf` của Match Worker trước khi nó đọc socket → không mất/không lặp dữ liệu.
- **fork an toàn:** chỉ supervisor fork (chưa có luồng nào); worker con tạo luồng logger *sau* fork. Match Worker không thừa kế fd của client khác (đóng trong con).
- **Hồi phục:** `MATCH_FAIL{FORK|BUSY|INIT|DIED}` → rollback phòng về WAITING; Match Worker chết sau chuyển giao → kernel đóng fd, client thấy EOF, supervisor gửi `MATCH_ENDED`; Lobby chết → supervisor khởi động lại cho client kế tiếp.
- **Kiểm thử:** `tests/test_lobby.c` (§ trạng thái ở `STATUS.md`): fd supervisor 10→10, lobby 9→9 sau 6 vòng tạo/kết thúc trận; không zombie.


## Phase 6: đồng bộ gameplay
Dùng nguyên vòng `poll`, `OutQ` và timeout Phase 2. Thêm: phiên bản công khai cho delta, resync theo yêu cầu (1/s/người), chat đội mã hóa một lần/gửi nhiều lần chỉ tới cùng đội, giới hạn 5 tin/10 s. Client chậm vẫn chỉ bị đóng riêng kết nối của nó (không làm chậm trận). Đo gameplay bằng `make stress-game` (tách khỏi Echo). Thêm tham số server `--register-limit N` để test tải đăng ký nhiều tài khoản từ một IP (mặc định vẫn `LB_REGISTER_LIMIT` = 20/cửa sổ).

## Guest Session và IPC nickname (thay cho xác thực mật khẩu)

Không đổi framing/`InBuf`/`OutQ`/`writev`/backpressure/dedup `request_id`; chỉ thay nội dung message (`GUEST_JOIN`/`GUEST_LEAVE`/`GUEST_JOINED`) và nâng `CQ_VERSION` lên 2 (client v1 nhận `UNSUPPORTED_VERSION`). Danh tính lấy từ kết nối, không từ trường client. Giữa các tiến trình có thêm một loại IPC trên control socket (`SOCK_SEQPACKET`): `IPC_MEMBER_SYNC {user_id, match_id, name}` do Supervisor gửi cho Lobby Worker mới để dựng lại "ghost session" của người đang ở trận; Supervisor giữ `MemberRec` (ghi khi `IPC_HANDOFF`, xóa khi `IPC_CLIENT_LEFT`, quét khi `waitpid` thu hồi Match Worker). Chi tiết: `LOBBY_DESIGN.md` §2.
