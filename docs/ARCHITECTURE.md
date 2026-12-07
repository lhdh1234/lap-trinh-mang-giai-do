# Kiến trúc đề xuất

## Nguyên tắc

- Server nắm quyền quyết định. Client chỉ gửi ý định và hiển thị snapshot/sự kiện do server trả về; mọi chi phí, quyền sở hữu, câu trả lời và kết quả đều được kiểm tra ở server.
- Chia ranh giới rõ: `client/ui` (ncursesw và điều khiển), `client/net` (TCP và codec), `server/net` (kết nối/protocol), `server/game` (nghiệp vụ), `common` (kiểu dữ liệu, codec và cấu hình luật dùng chung), `tests` (kiểm tra từng phase).
- Dùng một cấu hình luật chung cho chu kỳ, thời lượng, số mỏ/lâu đài, sản lượng, vật phẩm; tránh định nghĩa trùng ở UI và game logic. Server dùng các giá trị đó để xác thực.
- Mọi thay đổi trạng thái trận được tuần tự hóa trong một vòng lặp sự kiện của tiến trình trận. Không để nhiều luồng cùng sửa trạng thái game.

## Hiện trạng Phase 2 (đã cài đặt)

Lớp network đã chạy được, chưa có game logic. Chi tiết: `NETWORK_DESIGN.md`, `PROTOCOL.md`.

- **Bố cục thực tế:** `include/conquest/*.h`, `src/common/` (protocol, netbuf, netutil), `src/server/` (main, supervisor, worker, ipc, logger), `src/client/` (netclient + demo CLI), `src/ui/` (Phase 1), `tests/`. Khác sơ đồ dự kiến bên dưới ở tên thư mục, không khác ranh giới: `src/ui` không dùng header network.
- **Tiến trình:** supervisor đơn luồng (accept → chọn worker → chuyển fd bằng `SCM_RIGHTS` → `close`), worker là tiến trình con `fork`, mỗi worker một vòng `poll` cho nhiều client và một thread logger. Supervisor không đọc dữ liệu client; handshake do worker xử lý.
- **Khác biệt so với thiết kế Phase 0:** supervisor *không* tự validate kết nối đầu (để một socket chỉ có một tiến trình đọc); `readv` chưa dùng vì không có hai vùng đệm cần gom, chỉ `writev` được dùng.
- Worker hiện là "mock match" trả lời HELLO/PING/ECHO; trạng thái trận và luật chơi thuộc Phase 4+.

## Cấu trúc thư mục dự kiến

```text
.
├── AGENTS.md
├── CLAUDE.md
├── Makefile
├── include/conquest/       # Header public nội bộ
├── common/                 # Codec, kiểu dữ liệu, cấu hình luật
├── client/
│   ├── main.c
│   ├── net/                # TCP client và framing
│   └── ui/                 # ncursesw, màn hình, input
├── server/
│   ├── main.c              # Supervisor/listener
│   ├── net/                # Accept, poll, codec phía server
│   └── game/               # State và luật authoritative
├── tests/                  # Kiểm tra theo phase
├── docs/                   # Đặc tả, kiến trúc, trạng thái
└── build/                  # Sản phẩm build (không commit)
```

Đây là bố cục mục tiêu, chưa tạo trong Phase 0 ngoài `docs/` và hai hướng dẫn gốc. Có thể điều chỉnh khi triển khai nếu giữ được ranh giới thành phần.

## Sơ đồ thành phần

```text
┌──────────────────── Linux Terminal ────────────────────┐
│ Client: ncursesw UI ── client controller ── TCP codec  │
└──────────────────────────────┬─────────────────────────┘
                               │ TCP, framed messages
┌──────────────────────────────▼─────────────────────────┐
│ Server supervisor (accept, lifecycle, reap children)   │
│     └── fork: match worker (authoritative game state)   │
│           ├── poll loop + nonblocking TCP sockets       │
│           ├── game rules / timer events                  │
│           └── pthread logger → bounded queue             │
└────────────────────────────────────────────────────────┘
```

## Processes, threads, I/O

- **`fork`:** server supervisor accepts/validates initial connection and assigns it to a match worker; each worker process owns one match's state and clients. Process boundary isolates match lifetimes and makes `fork` serve lifecycle/concurrency rather than decorative use. Supervisor reaps workers (`SIGCHLD`/`waitpid`) and tracks assignments. Shared mutable game state is not shared between processes. Cross-match account coordination/persistence is deferred until authentication/storage requirements are confirmed.
- **`pthread`:** one bounded asynchronous log-writer thread per worker drains a synchronized queue. It handles disk logging so a slow filesystem does not stall authoritative game logic; queue capacity and overflow policy must be documented/implemented (recommended: drop low-priority diagnostic entries, preserve game state and never block indefinitely). The worker's main thread alone mutates match state. If durable logs are not required, revisit this thread's scope rather than adding threads to mutate gameplay.
- **I/O multiplexing:** `poll` in each worker watches all client sockets and the logger/timer notification descriptor, supporting many clients without one thread per socket. Supervisor uses `poll` for listening/control descriptors.
- **Advanced I/O:** nonblocking TCP sockets, incremental frame parsing, queued partial writes, and `readv`/`writev` where useful for header/payload buffers. Handle `EINTR`, `EAGAIN`/`EWOULDBLOCK`, peer close and backpressure. Avoid signal-driven socket I/O; signal handlers only notify lifecycle events safely. Timer notifications wake the poll loop; game state updates happen in its owner thread.

## State ownership and flow

1. Client UI emits an intent (join, move, answer, build, attack, chat, inspect).
2. Client network layer encodes a versioned frame and writes it over TCP.
3. Worker decodes and validates framing, session, permissions, ranges, phase and costs.
4. Game logic applies a valid intent atomically, schedules resource/timer changes, and emits an event or state update.
5. Worker serializes updates to relevant clients; client renders them without authoritative local mutation.

Server-side state conceptually includes match phase/deadline, teams/members/resources, player positions, mining-site progress, castle owner/defense/question generation, weapon availability, and connected session mapping. Exact schemas are deferred to implementation phases and open rules.

## Errors and lifecycle

Malformed frames or unsupported versions receive a protocol error when safe to reply, then close if the stream cannot be recovered. Disconnect removes transport presence but does not silently transfer ownership or change resources; reconnection policy is an open requirement. Worker termination must close client sockets and report completion to supervisor. Signal handlers should set flags or write to a self-pipe, not perform game logic or complex I/O.

## Hiện trạng Phase 3 (đã cài đặt): Authentication & Lobby

Chi tiết: `LOBBY_DESIGN.md`. Ranh giới được giữ nguyên:

- **Network:** `worker.c` (lõi poll/framing dùng chung), `supervisor.c`, `ipc.c`. Không biết luật.
- **Logic lobby (không phải luật chơi):** `rooms.c` (phòng/đội/Ready, thuần, không I/O), `accounts.c` (SQLite + Argon2id), `lobby.c` (session, lệnh, máy trạng thái bắt đầu trận), `match.c` (bootstrap).
- **Client:** `client_model.c` (mô hình thuần, dùng chung UI và test) → `ui_client.c` (màn hình + bàn phím) → renderer Phase 1 (không đổi trừ hai dòng header). UI không chứa luật.
- Server có hai chế độ: `--mode lobby` (mặc định) và `--mode echo` (Phase 2, để hồi quy). Tiến trình: 1 supervisor, 1 Lobby Worker, N Match Worker.
- Mọi thông số (đội, sức chứa, giới hạn nhập, timeout chuyển giao) ở `lobby_config.h`.

## Hiện trạng Phase 4 (đã cài đặt): Game Engine

Chi tiết: `GAME_ENGINE_DESIGN.md`. Ranh giới:

- **Luật chơi chỉ ở server:** `game.c` (engine thuần, không I/O, thời gian là tham số), `qbank.c` (nạp ngân hàng câu hỏi), `game_config.h` (mọi thông số). `match.c` là lớp dán mạng↔engine: lấy danh tính từ kết nối, gọi `game_advance` trước mỗi lệnh, phát broadcast.
- **Mã dùng chung hai phía:** `game_map.c` (tọa độ logic của 9 địa điểm, kiểm tra bước đi hợp lệ — dùng cho server và để UI không phải ghi cứng), `game_proto.c` (codec payload + `gp_rank`), `wire.h` (hàm đọc/ghi big-endian tách từ `lobby_proto.c`).
- **Client:** `client_model.c` mở rộng để phản chiếu snapshot/delta (không luật) → `ui_client.c` đổi phím thành yêu cầu (`MOVE_REQUEST`, `INTERACT_REQUEST`, `QUIZ_ANSWER`) và chuyển dữ liệu server thành `UIGame` → renderer chỉ vẽ `UIGame`. `UIState.game == NULL` trong `make ui-demo` nên bản mock không đổi.
- **Thời gian:** `WorkerOps.next_deadline` đưa hạn kế tiếp vào poll timeout của lõi Phase 2 (không thread, không sleep).
- **State ownership:** một `Game` cho một Match Worker; server là nguồn sự thật duy nhất; client chỉ gửi *ý định* (ô đích, lựa chọn), server kiểm tra tất cả.

## Hiện trạng Phase 5 (đã cài đặt): Castle & Combat

Chi tiết: `COMBAT_DESIGN.md`. Ranh giới giữ nguyên: **luật** ở `game.c` + `items.c`/`game_config.h`; **mạng** ở `match.c` (lấy danh tính từ kết nối, chống lặp `request_id`, gửi `INVENTORY_STATE` chỉ cho đúng đội, broadcast `CASTLE_STATE_UPDATED`); **UI** (`client_model.c` → `ui_client.c` → `UIGame` → `renderer.c`/`hires.c`) chỉ phản chiếu dữ liệu server. Danh mục vật phẩm có một nguồn (`items.c`), server gửi cho client. Không có state mock trong client thật; `make ui-demo` vẫn là bản mock độc lập (`UIState.game == NULL`).


## Hiện trạng Phase 6 (đã cài đặt): Multiplayer Synchronization
Không thêm tiến trình/luồng/framework mạng. Trong Match Worker: `Match.pub` (phiên bản công khai), `do_chat`, `do_resync`, `Member` có cửa sổ chat và mốc resync. Client model: `take_pub`, nhận snapshot nguyên tử, vòng chat 30 tin, `cl_service` tự resync. UI: cửa sổ chat đội. Chi tiết: `MULTIPLAYER_DESIGN.md`.
