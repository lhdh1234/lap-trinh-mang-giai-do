# Tổng quan kỹ thuật (tài liệu bảo vệ)

Tài liệu tổng hợp; chi tiết ở `ARCHITECTURE.md`, `NETWORK_DESIGN.md`, `PROTOCOL.md`, `LOBBY_DESIGN.md`, `GAME_ENGINE_DESIGN.md`, `COMBAT_DESIGN.md`, `MULTIPLAYER_DESIGN.md`. Tên file/hàm lấy từ mã nguồn thực tế.

## 1. Kiến trúc hệ thống
```mermaid
flowchart LR
  subgraph Client["Máy người chơi (cq_term)"]
    UI["Terminal UI<br/>ncursesw + Sixel/Half Block<br/>ui_client.c, renderer.c, hires.c"]
    CM["Client model (chỉ đọc state)<br/>client_model.c"]
    NC["netclient.c<br/>TCP non-blocking"]
    UI --> CM --> NC
  end
  subgraph Server["Máy server (cq_server)"]
    SUP["Supervisor (1 luồng)<br/>accept4 + poll + fork<br/>supervisor.c"]
    LOB["Lobby Worker<br/>guest session, phòng, đội<br/>lobby.c (registry nickname)"]
    M1["Match Worker #1<br/>match.c + game.c"]
    M2["Match Worker #2 ..."]
    LOG["Logging thread (pthread)<br/>logger.c"]
    SUP -- "fork + socketpair" --> LOB
    SUP -- "fork + socketpair" --> M1
    SUP -- "fork + socketpair" --> M2
    LOB -. "IPC_HANDOFF (SCM_RIGHTS)" .-> SUP -. "chuyển fd" .-> M1
    LOB --- LOG
    M1 --- LOG
  end
  NC <== "TCP, frame 12-byte header" ==> SUP
```
- **Client–Server, server authoritative:** client chỉ gửi ý định (`MOVE_REQUEST`, `SHOP_BUY_REQUEST`, …); luật chơi chỉ có trong `game.c`. Client giữ bản sao chỉ-đọc, không tự trừ tiền hay tự di chuyển.
- **Supervisor** nhận kết nối (`accept4`), không bao giờ đọc dữ liệu client, chỉ chuyển fd. **Lobby Worker** xử lý phiên khách (nickname)/phòng/đội. Khi chủ phòng Start, Supervisor `fork` một **Match Worker** riêng và chuyển các socket của cả phòng sang. **Game Engine** (`game.c`) là mã thuần: nhận thời gian `now_ms` làm tham số nên test được bằng đồng hồ giả. **Logging thread** ghi log nền trong mỗi tiến trình worker. **Nickname** chỉ nằm trong bộ nhớ (Lobby Worker + bản ghi `MemberRec` của Supervisor); không có CSDL.
- **Terminal UI:** ncursesw vẽ HUD/panel/popup/nhập liệu; Battlefield vẽ bằng Sixel (ảnh RGB) hoặc Half Block (ký tự ▀▄) tùy terminal.

## 2. Các kỹ thuật lập trình mạng
| Kỹ thuật | File / hàm | Cách hoạt động và lý do | Kiểm chứng |
| --- | --- | --- | --- |
| **TCP socket** | `netutil.c` (`cq_listen`…, `SO_REUSEADDR`, `TCP_NODELAY`), `supervisor.c` (`accept4`), `netclient.c` | Kết nối tin cậy, có thứ tự; đủ cho lệnh game + trạng thái. `TCP_NODELAY` tránh Nagle làm trễ frame nhỏ. | `ss -tnp`; `test-network` |
| **Protocol framing** | `protocol.c` (`cq_header_decode`, `cq_payload_valid`), `netbuf.c` (`InBuf`) | TCP là byte stream nên mỗi message có header 12 byte big-endian (magic 0x4351, version, type, request_id, length ≤ 64 KiB). Decoder cộng dồn byte tới khi đủ frame, từ chối magic/version/type/length sai ngay. Không gửi thẳng C struct (padding/endianness khác nhau); mỗi payload có codec tường minh (`game_proto.c`, `lobby_proto.c`). | `test-protocol`, `test-network` (frame phân mảnh/gộp), fuzz trong `test-security` |
| **Non-blocking I/O** | `netutil.c` (`O_NONBLOCK`, `SOCK_NONBLOCK`), `worker.c` | Mọi socket non-blocking; đọc/ghi một phần (EAGAIN) được lưu lại và tiếp tục ở vòng `poll` sau → một client chậm không chặn event loop. | `test-network`, `test_slow_client_does_not_block_match` |
| **poll** | `supervisor.c` (vòng `poll(s.pfds…, 500)`), `worker.c` (`poll(pfds…, poll_ms)`) | Một tiến trình phục vụ nhiều kết nối bằng một luồng; timeout của `poll` lấy từ `next_deadline` (tick, hạn trận, idle) nên không cần sleep/busy-wait. Không cần thread-per-client, tránh khóa và tiêu tốn stack. | `stress-game` (99 client, CPU 2,7%) |
| **writev** | `netbuf.c` `outq_flush` | Gộp header + payload của nhiều message trong `OutQ` thành một syscall `writev`, giảm syscall và số segment nhỏ; ghi dở được nhớ (`sent`) để tiếp tục. | `strace -e writev` |
| **fork** | `supervisor.c` (`fork()` quanh dòng 120) | Mỗi trận là một tiến trình: lỗi/crash một trận không kéo sập trận khác; hai trận không chia sẻ bộ nhớ nên không race. Supervisor đơn luồng nên `fork` an toàn. | `ps/pstree`; `test_worker_crash_is_isolated`, `test_two_matches_isolated` |
| **SCM_RIGHTS** | `ipc.c` (`ipc_send_data` dùng `sendmsg`, `ipc_recv` dùng `recvmsg`), `supervisor.c` (relay `IPC_HANDOFF`) | Lobby Worker đang giữ socket của người chơi; để chuyển cả phòng vào Match Worker mới mà không đóng kết nối, fd được gửi qua Unix socketpair (`SOCK_SEQPACKET`) dưới dạng ancillary data; kernel nhân bản fd sang tiến trình nhận. Kèm theo là các byte đã đọc dở (`leftover`) để không mất frame. | `test-lobby` (hand-off, rò fd); `strace -e sendmsg,recvmsg` |
| **IPC** | `ipc.h` (`IpcType`: `IPC_ASSIGN`, `IPC_MATCH_REQ`, `IPC_HANDOFF`, `IPC_MATCH_ENDED`…) | Giao thức nội bộ Supervisor ↔ Worker trên socketpair: điều phối vòng đời trận, báo client rời, báo thất bại fork. | `test-lobby` |
| **pthread** | `logger.c` (`pthread_create`, `consumer`) | Chỉ một luồng ghi log nền, tạo **sau fork** (`worker.c`) nên Supervisor đơn luồng. Luồng log không chạm state game/mạng; producer không bao giờ chờ I/O file. | `ps -L`/`ls /proc/<pid>/task`; `test-logger`, TSan |
| **Mutex / Condition Variable** | `logger.c` (`pthread_mutex_lock`, `pthread_cond_wait(&not_empty)`, `pthread_cond_signal`) | Hàng đợi vòng giới hạn: producer khóa mutex ngắn để đẩy dòng log và signal; consumer ngủ trên condvar, lấy theo lô 32 rồi ghi file **ngoài mutex**. Đầy hàng đợi: bỏ DEBUG/INFO, ghi đè WARN/ERROR cũ nhất, đếm số bị bỏ. | `test-logger`, `test-tsan` |
| **Signal handling** | `supervisor.c` (`sigaction`, `on_signal`, self-pipe, `reap_children`) | SIGINT/SIGTERM → tắt êm (báo worker dừng, join); SIGCHLD → ghi vào self-pipe, vòng `poll` gọi `waitpid(-1, WNOHANG)` trong vòng lặp để thu mọi tiến trình con (không zombie); `SIGPIPE`/`MSG_NOSIGNAL` bỏ qua. | `test_graceful_shutdown`, đếm zombie trong `test-game`, `stress-game` |
| **Backpressure** | `netbuf.c` (`OutQ` giới hạn), `worker.c` (`--stall-ms`) | Mỗi kết nối có hàng đợi gửi giới hạn; client đọc chậm làm hàng đợi đầy hoặc quá hạn stall → chỉ **kết nối đó** bị đóng, trận tiếp tục. | `test_slow_client_does_not_block_match` (p95 ≤ 1 ms cho client khác) |

## 3. Sơ đồ luồng
### 3.1 Client–Server và Guest Session / Lobby
```mermaid
sequenceDiagram
  participant C as Client
  participant S as Supervisor
  participant L as Lobby Worker
  C->>S: TCP connect
  S->>L: IPC_ASSIGN (fd qua SCM_RIGHTS)
  C->>L: HELLO / GUEST_JOIN
  L-->>C: GUEST_JOINED
  C->>L: CREATE_ROOM / JOIN_ROOM / JOIN_TEAM / READY
  L-->>C: ROOM_STATE (broadcast trong phòng)
```
### 3.2 Chuyển socket sang Match Worker
```mermaid
sequenceDiagram
  participant L as Lobby
  participant S as Supervisor
  participant M as Match Worker (mới)
  L->>S: IPC_MATCH_REQ{room}
  S->>M: fork() + socketpair
  M-->>S: IPC_WORKER_READY
  S-->>L: IPC_MATCH_READY
  loop mỗi thành viên
    L->>S: IPC_HANDOFF (fd + leftover bytes)
    S->>M: IPC_HANDOFF (sendmsg/SCM_RIGHTS)
  end
  L->>S: IPC_HANDOFF_DONE
  S->>M: IPC_HANDOFF_DONE
  M-->>S: IPC_HANDOFF_ACK
  S-->>L: ack → gửi MATCH_STARTED cho client
```
### 3.3 Xử lý command trong Match Worker và đồng bộ state
```mermaid
sequenceDiagram
  participant A as Client A
  participant M as Match Worker (poll loop)
  participant G as game.c
  participant B as Client B (cùng trận)
  A->>M: MOVE_REQUEST(request_id)
  M->>M: validate frame, request_id tăng, danh tính theo kết nối
  M->>G: game_advance(now) rồi game_move(...)
  G-->>M: kết quả nguyên tử (hoặc lỗi, state không đổi)
  M-->>A: MOVE_RESULT(request_id, pub)
  M-->>A: PLAYER_MOVED(pub+1) 
  M-->>B: PLAYER_MOVED(pub+1)
  Note over B: v==pub+1 áp dụng; v>pub+1 → xin STATE_RESYNC_REQUEST
```
Mọi lệnh của mọi người trong trận chạy **tuần tự trong một vòng `poll`** nên hai người mua cùng lúc không thể cùng tiêu một khoản; `game_advance` luôn chạy trước lệnh nên tick tài nguyên chỉ được trả đúng một lần (mỗi tick có chỉ số duy nhất, tick muộn trả bù từng tick).
### 3.4 Combat
```mermaid
flowchart TD
  A[ATTACK_REQUEST weapon] --> B{trận đang chạy?}
  B -- không --> E[GAME_OVER]
  B -- có --> C{đứng ở lâu đài đội khác?}
  C -- không --> E2[lỗi lệnh, state không đổi]
  C -- có --> D{lâu đài có phòng thủ và kho có vũ khí?}
  D -- không --> E3[NO_DEFENSE hoặc thiếu vũ khí]
  D -- có --> F[trừ 1 vũ khí khỏi kho đội]
  F --> G{ATK >= DEF?}
  G -- có --> H[xóa phòng thủ, CASTLE_STATE_UPDATED]
  G -- không --> I[phòng thủ còn nguyên, báo thất bại]
  H --> J[đội tấn công trả lời câu đố khó để chiếm]
```

## 4. Đồng bộ Game State
Snapshot đầy đủ khi vào trận hoặc resync; sau đó delta công khai mang số phiên bản `pub` (tăng 1/sự kiện); sự kiện riêng tư (kho, quiz, chat) không mang `pub`. Client phát hiện thiếu sự kiện và xin snapshot (tối đa 1/s). Chi tiết: `MULTIPLAYER_DESIGN.md` §3.

## 5. Bằng chứng kiểm thử (đã chạy thật)
`test-network` 163; `test-lobby` 130+35+204; `test-game` 131; `test-combat` 120; `test-multiplayer` 248; `test-security` 62; `test-hires` 49; ASan/UBSan và TSan cho các suite chính; stress gameplay 9/45/99 client (p99 ≤ 3 ms loopback). Xem `STATUS.md`.
