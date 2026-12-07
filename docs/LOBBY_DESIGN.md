# Thiết kế Phase 3 — Xác thực, Lobby, Phòng, Đội và chuyển giao sang Match Worker

Mã nguồn: `src/server/{lobby,match,rooms,accounts}.c`, `src/server/{supervisor,worker,ipc}.c`, `src/common/lobby_proto.c`, `src/client/client_model.c`, `src/client/ui_client.c`. Mọi hằng số: `include/conquest/lobby_config.h`.

## 1. Kiến trúc thực tế

```
                 ┌──────────────── supervisor (1 tiến trình, accept, SIGCHLD, KHÔNG đọc dữ liệu client) ───────────────┐
 client ──TCP──► │ accept → gán session id → SCM_RIGHTS → Lobby Worker      (chuyển tiếp HANDOFF fd, không đọc fd)       │
                 │ fork (khi có MATCH_REQ) → Match Worker N ◄── HANDOFF/HANDOFF_DONE từ Lobby, ACK trả về Lobby          │
                 └────────────────────────────────────────────────────────────────────────────────────────────────────┘
   Lobby Worker  : MỘT tiến trình, đơn luồng, poll() — sở hữu tài khoản (SQLite), session, phòng, đội, Ready.
   Match Worker  : một tiến trình cho mỗi trận — nhận cả phòng, gửi MATCH_STARTED + MATCH_BOOTSTRAP, giữ kết nối.
   Echo Worker   : chế độ `--mode echo` của Phase 2, giữ nguyên để hồi quy.
```

Lobby và Match dùng chung lõi vòng lặp `worker.c` (`WorkerOps` có hook `on_open/on_frame/on_close/on_ctl/on_tick`), nên framing, `InBuf`/`OutQ`, `writev`, backpressure, timeout và logger là **cùng một cài đặt** với Phase 2; không có giao thức thứ hai.

**Vì sao một Lobby Worker đơn luồng:** mọi lệnh phòng/đội được áp dụng tuần tự và nguyên tử. 12 client cùng JOIN vào phòng 9 chỗ cho đúng 9 thành công + 3 `ROOM_FULL` mà không cần khóa; không có race giữa kiểm tra "còn chỗ" và "thêm". Đánh đổi: lobby là một điểm duy nhất (một lobby sập thì mọi phòng chưa vào trận mất — xem §9) và chịu giới hạn của một lõi CPU; chấp nhận được cho quy mô bài tập (`--per-worker`).

## 2. Xác thực (3.1)

- **Lưu trữ:** SQLite (`data/conquest.db`, mặc định `LB_DEFAULT_DB`), bảng `users(id, username UNIQUE COLLATE NOCASE, pwhash, created)`. Mọi truy vấn là *prepared statement* (không nối chuỗi SQL). DB và thư mục `data/` nằm trong `.gitignore`.
- **Mật khẩu:** libsodium `crypto_pwhash_str` (Argon2id, chuỗi đã có salt và tham số). Mức mặc định là `INTERACTIVE`; `--pwhash-fast` (ops=1, mem=8 MiB) **chỉ cho test**. Mật khẩu không bao giờ được ghi log, không được lưu dạng rõ, bộ đệm được xóa sau khi dùng.
- **Chống dò tên:** tên không tồn tại vẫn chạy một lần verify với *dummy hash* để thời gian gần như bằng sai mật khẩu; cả hai trả cùng một thông điệp `AUTH_FAILED` ("Wrong username or password").
- **Kiểm tra nhập liệu (server):** username 3–20 ký tự `[A-Za-z0-9_]`, mật khẩu 6–64 byte in được, tên phòng 1–32 byte không ký tự điều khiển và không toàn khoảng trắng. Tên trùng không phân biệt hoa/thường → `USERNAME_TAKEN`. Độ dài khai báo sai trong payload → `INVALID_INPUT` (lệnh không hợp lệ, **không** ngắt kết nối); payload ngắn hơn kích thước tối thiểu của loại message → `BAD_PAYLOAD` (lỗi giao thức, đóng kết nối).
- **Giới hạn thử đăng nhập:** theo IP nguồn (bảng 128 ô): quá `LB_AUTH_FAIL_LIMIT` (5) lần sai trong `LB_AUTH_WINDOW_MS` (60 s) → chặn `LB_AUTH_BLOCK_MS` (30 s), mọi LOGIN (kể cả đúng mật khẩu) nhận `RATE_LIMITED`. REGISTER giới hạn `LB_REGISTER_LIMIT` (20) lần/cửa sổ/IP. Có thể chỉnh khi test bằng `--auth-fail-limit/--auth-window-ms/--auth-block-ms`.
- **Giới hạn bảo mật đã biết (bắt buộc đọc):** **chưa có TLS**. Mật khẩu đi qua TCP dạng rõ; không được tuyên bố mã hóa đường truyền. Chỉ dùng tài khoản thử trên localhost/LAN tin cậy. Bảng giới hạn theo IP đứng sau NAT sẽ gom nhiều người dùng vào một IP.

## 3. Session phía server (3.2)

`Session{sid, user_id, name, conn, in_match}` thuộc Lobby Worker. `user_id` chỉ được gán từ bản ghi DB sau khi xác thực; **không có message nào mang user id do client khai**. Trạng thái online/phòng/đội/Ready suy ra từ bảng session + phòng (một nguồn duy nhất, không lưu trùng).

- Một kết nối = tối đa một phiên đăng nhập (`ALREADY_AUTHENTICATED` nếu LOGIN/REGISTER lần nữa).
- **Chính sách đăng nhập trùng (tạm thời, ghi ở REQUIREMENTS):** *người đăng nhập trước giữ phiên*; đăng nhập thứ hai cùng tài khoản nhận `ALREADY_LOGGED_IN`. Lý do: không có cơ chế chứng minh "phiên cũ đã chết" ngoài TCP timeout; đá phiên cũ cho phép kẻ biết mật khẩu cắt người đang chơi.
- Chưa đăng nhập: chỉ HELLO/PING/ECHO/REGISTER/LOGIN được phép; các lệnh lobby nhận `NOT_AUTHENTICATED` (không đóng kết nối).
- LOGOUT hoặc ngắt kết nối (kể cả đột ngột/RST/timeout): session bị thu hồi, thành viên bị rút khỏi phòng, chủ phòng được chuyển, phòng rỗng bị xóa, danh sách phòng được đẩy lại. Không có "người chơi ma".

## 4. Lobby và phòng (3.3, 3.4)

- **Danh sách phòng** (`ROOM_LIST`): `id, tên, chủ phòng, số người/sức chứa, Waiting|Starting|In Game`. Server **đẩy** khi có thay đổi (cờ `dirty` gộp nhiều thay đổi thành một lần gửi cuối vòng lặp); client không poll. `LIST_ROOMS` chỉ để làm mới thủ công.
- Phòng chứa tối đa `LB_ROOM_CAP` = `LB_TEAMS × LB_TEAM_SIZE` = 9 người; tối đa `LB_MAX_ROOMS` = 64 phòng. Id phòng tăng dần, không dùng lại trong một lần chạy server.
- Lệnh: `CREATE_ROOM` (người tạo là chủ phòng, vào phòng ngay), `JOIN_ROOM(id)`, `LEAVE_ROOM`. Lỗi có mã riêng: `ROOM_NOT_FOUND`, `ROOM_FULL`, `ROOM_IN_GAME`, `ALREADY_IN_ROOM` (mỗi người một phòng), `NOT_IN_ROOM`, `ROOM_LIMIT`.
- Chủ phòng rời/mất kết nối → thành viên vào phòng sớm nhất làm chủ mới và mọi người nhận `SERVER_EVENT(HOST_CHANGED)`. Phòng rỗng bị xóa.
- Mọi thay đổi gửi `ROOM_STATE` (toàn bộ thành viên) cho tất cả người trong phòng; người gây ra nhận nó làm phản hồi (cùng `request_id`).

## 5. Đội, Ready, Start (3.5, 3.6)

**Quyết định tạm thời (chưa được xác nhận — `REQUIREMENTS.md` điểm 6 vẫn mở):** `LB_TEAMS = 3` (Red/Blue/Purple, theo mock UI). Chỉ sửa ở `lobby_config.h`; UI/server/test đều đọc từ đó.

- `JOIN_TEAM(t)`: t∈1..`LB_TEAMS` (`INVALID_TEAM` nếu khác), đội đủ 3 → `TEAM_FULL`. Đổi đội **xóa Ready**. Rời đội (`LEAVE_TEAM`) cũng xóa Ready và trả chỗ ngay. Không đổi đội sau khi bắt đầu (`BAD_STATE`). 4 người tranh đội còn 1 chỗ: đúng 1 thắng (kiểm thử).
- `READY`/`NOT_READY`: cần đã có đội (`NEED_TEAM`).
- `START_MATCH` — chỉ chủ phòng (`NOT_HOST`); chỉ một lần (phòng chuyển khỏi `WAITING` nên lần hai nhận `BAD_STATE`). **Điều kiện demo (tạm thời):** ≥ `LB_MIN_TEAMS_TO_START` (2) đội có người; mọi thành viên đã chọn đội; **mọi thành viên Ready, kể cả chủ phòng**; không đội nào quá 3. Đội không cần đầy. Vi phạm → `START_CONDITION` kèm thông điệp nêu điều kiện thiếu.

## 6. Chuyển giao phòng sang Match Worker (3.7) — **thiết kế đã chọn**

**Phương án đã chọn: Lobby giữ socket cho đến khi Match Worker sẵn sàng, rồi chuyển *descriptor* bằng `SCM_RIGHTS` qua supervisor; dữ liệu đã đọc nhưng chưa xử lý đi kèm.** Supervisor chỉ chuyển tiếp mà không đọc fd client.

Các phương án đã loại: (a) *Match Worker kết nối lại bằng token* — thêm một vòng kết nối, client phải chủ động, và có cửa sổ mất phản hồi/chiếm chỗ; (b) *Lobby proxy dữ liệu trận* — Lobby thành nút cổ chai và mọi frame trận đi qua hai tiến trình, trái mục tiêu worker độc lập; (c) *fork Match Worker từ Lobby* — Lobby có luồng logger (cấm fork từ tiến trình đa luồng) và thừa kế mọi fd của phòng khác.

**Máy trạng thái (`Room.phase`: WAITING → STARTING → IN_GAME; pha chuyển giao PH_REQ → PH_DRAIN → PH_SENT → PH_DONE):**

1. `START_MATCH` hợp lệ → phòng `STARTING`, mọi thành viên bị **đóng băng** (`frozen`: ngừng *đọc* socket — một tiến trình đọc tại một thời điểm), Lobby gửi `MATCH_REQ{room_id}` cho supervisor.
2. Supervisor `fork` Match Worker (supervisor chưa tạo luồng nào nên fork an toàn), worker khởi tạo rồi gửi `WORKER_READY`; supervisor trả `MATCH_READY{room, match_id, pid}` cho Lobby. Nếu không còn slot (`BUSY`), fork lỗi (`FORK`), worker không READY trong `LB_MATCH_INIT_MS` (`INIT`, supervisor `SIGKILL`) hoặc chết (`DIED`) → `MATCH_FAIL` → **rollback** (bước 6).
3. **Drain:** Lobby chờ hàng đợi gửi (`OutQ`) của từng thành viên rỗng (tối đa `LB_HANDOFF_DRAIN_MS`); thành viên không xả kịp bị cắt. Nhờ vậy không mất phản hồi đang chờ gửi.
4. Mỗi thành viên: `HANDOFF` = 1 fd (SCM_RIGHTS) + `{match_id, user_id, team, name}` + **các byte đã đọc nhưng chưa xử lý** (phần `InBuf` còn lại, ví dụ nửa frame hoặc request pipeline). Sau đó `HANDOFF_DONE{count}`. Supervisor chuyển tiếp từng bản ghi nguyên vẹn (SOCK_SEQPACKET giữ ranh giới + thứ tự).
5. Match Worker nhận N fd, nạp byte còn lại vào `InBuf` *trước khi* đọc socket, gửi `MATCH_STARTED` (theo từng người: user, đội, match id, worker pid) rồi `MATCH_BOOTSTRAP` (danh sách người chơi, tọa độ spawn giả `LB_MOCK_SPAWN_*`), sau đó mới gỡ đóng băng và xử lý các request đã đệm. Rồi gửi `HANDOFF_ACK`. Lobby nhận ACK mới **đóng bản sao fd** và đặt phòng `IN_GAME` (nếu ACK không về sau `LB_HANDOFF_ACK_MS`, Lobby ghi cảnh báo và vẫn tiếp tục như IN_GAME vì fd đã sang worker). Trước ACK, Lobby không đóng fd nên lỗi giữa chừng vẫn còn đường lui.
6. **Rollback (trước điểm không quay lại):** phòng về `WAITING`, Ready của mọi người bị xóa, mọi thành viên nhận `SERVER_EVENT(START_FAILED)`, đóng băng được gỡ; phòng dùng tiếp được.

**Lỗi trong lúc chuyển giao:** thành viên ngắt kết nối khi `STARTING` (trước HANDOFF): bị rút khỏi phòng, trận vẫn bắt đầu với những người còn lại (test `member_disconnects_during_start`: không ghost, không rò fd). Sau điểm không quay lại, nếu Match Worker chết thì kernel đóng các fd và client thấy kết nối đóng; supervisor gửi `MATCH_ENDED` để Lobby xóa phòng và giải phóng tài khoản. Thành viên rời trận → `CLIENT_LEFT` → `MEMBER_LEFT` → Lobby gỡ session; hết người → Match Worker thoát và bị reap (không zombie, không rò fd — đo trong test).

**Bất biến được kiểm thử:** mọi thành viên cùng `match_id`/`worker_pid`; `user_id`/`username`/`team` đúng từng người; không mất/không lặp PONG khi chuyển giao giữa luồng 400 PING pipeline; frame bị cắt đôi qua lúc chuyển giao vẫn ghép đúng; hai trận độc lập; `kill -9` Match Worker A không ảnh hưởng B và Lobby.

## 7. Phạm vi Match Worker ở Phase 3

Chỉ bootstrap + snapshot giả (vị trí spawn cố định). **Không có game engine, tài nguyên, tính giờ hay luật** (Phase 4). Trong trận, lệnh lobby nhận `BAD_STATE` (không đóng kết nối); PING/ECHO vẫn hoạt động; Match Worker tự thoát khi hết người, hoặc sau `LB_MATCH_BOOT_MS` nếu hand-off không bao giờ đến.

## 8. Client (3.8)

`client_model.c` là mô hình thuần (không ncurses) phản chiếu thông điệp server: đăng nhập, danh sách phòng, phòng hiện tại, danh tính trận. UI (`ui_client.c`) và test tích hợp dùng **cùng** module này. UI chi tiết ở `UI_DESIGN.md`. Client không quyết định luật nào; mọi thứ hiển thị đến từ server.

## 9. Giới hạn và rủi ro đã biết

- Không TLS; mật khẩu rõ trên đường truyền (xem §2).
- Lobby Worker là điểm đơn: nếu bị `kill -9`, mọi client lobby bị ngắt, phòng chưa vào trận **mất** (chỉ bộ nhớ). Supervisor khởi động lại Lobby cho client kế tiếp; tài khoản vẫn còn (SQLite). Trận đang chạy không bị ảnh hưởng. Đã kiểm thử.
- Danh sách phòng không phân trang (≤ 64 phòng, vừa một khung).
- Không reconnect vào trận; rời trận = đóng kết nối.
- Giới hạn tốc độ theo IP, bảng 128 ô, đủ cho demo.
- Sixel/Half Block: giữ nguyên renderer; Battlefield thật chỉ khác phần header (do server cung cấp).
