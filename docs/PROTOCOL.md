# Giao thức TCP

## Phase 2: giao thức v1 đã cài đặt

Mã nguồn: `include/conquest/protocol.h`, `src/common/protocol.c`; mọi hằng số ở `include/conquest/net_config.h`. Đây là lớp truyền tải; message phiên khách/lobby/game xem các mục Phase 3+ bên dưới (các message ở bảng "dự kiến" bên dưới vẫn là thiết kế, chưa cài).

**Header cố định 12 byte, big-endian, không gửi struct C:**

| Offset | Kích thước | Trường |
| --- | --- | --- |
| 0 | u16 | `magic` = `0x4351` ("CQ") |
| 2 | u8 | `version` = 1 |
| 3 | u8 | `type` |
| 4 | u32 | `request_id` (phản hồi lặp lại ID của yêu cầu; 0 cho tin server chủ động) |
| 8 | u32 | `payload_length`, tối đa 65536 |

**Message v1**

| Type | Tên | Hướng | Payload |
| --- | --- | --- | --- |
| 1 | `HELLO` | C→S | Tên UTF-8 1–32 byte, không ký tự điều khiển. Chỉ hợp lệ một lần, là frame đầu tiên |
| 2 | `WELCOME` | S→C | 12 byte: u32 `session`, u32 `match_id`, u32 `worker_pid` |
| 3 | `PING` | C→S | Đúng 8 byte token tùy ý (client dùng để đo RTT) |
| 4 | `PONG` | S→C | Đúng 8 byte token của PING, cùng `request_id` |
| 5 | `ECHO` | C↔S | 0–65536 byte tùy ý; server trả đúng nội dung |
| 6 | `ERROR` | S→C | u16 mã lỗi + văn bản UTF-8 ngắn (≤ `CQ_ERROR_TEXT_MAX`) |
| 7 | `DISCONNECT` | C↔S | Lý do UTF-8 tùy chọn (ngắn, `CQ_DISCONNECT_MAX`); sau đó đóng kết nối |

**Mã lỗi:** 1 `BAD_FRAME`, 2 `UNSUPPORTED_VERSION`, 3 `BAD_TYPE`, 4 `TOO_LARGE`, 5 `BAD_PAYLOAD`, 6 `BAD_STATE` (ví dụ PING trước HELLO, HELLO hai lần), 7 `TIMEOUT`, 8 `SERVER_FULL`, 9 `SLOW_CLIENT`, 10 `SHUTDOWN`.

**Quy tắc kiểm tra (nhận):** header được kiểm tra sớm: sai `magic` bị loại sau 1–2 byte đầu, `payload_length` vượt giới hạn bị loại ngay mà không chờ payload; `version`/`type` lạ bị loại; payload được kiểm tra theo từng type (`cq_payload_valid`). Lỗi giao thức → server gửi `ERROR` (nếu còn gửi được) rồi đóng kết nối, vì luồng byte không còn đồng bộ. Client gửi `WELCOME`/`ERROR` hoặc type sai trạng thái → `BAD_STATE`.

**Luồng:** `connect` → `HELLO` → `WELCOME` → `PING`/`ECHO`... → `DISCONNECT` hoặc đóng socket. Xem `NETWORK_DESIGN.md` cho phần phân phối client sang worker, timeout, backpressure.

**Chưa có / chưa quyết:** nén, mã hóa, thương lượng phiên bản (server từ chối version khác 1), tiếp tục phiên sau reconnect.

---

# Thiết kế các message tương lai (bản Phase 0)

## Quy tắc truyền tải

- TCP là luồng byte; không giả định một `recv` tương ứng một message. Dùng frame có độ dài để phân ranh giới.
- Các số nguyên trên mạng dùng thứ tự byte network (big-endian). Không gửi trực tiếp struct C vì padding, ABI và endian khác nhau.
- Đề xuất header cố định 12 byte: `magic` 2 byte, `version` 1 byte, `type` 1 byte, `request_id` 4 byte, `payload_length` 4 byte; sau đó là payload. Giới hạn payload đề xuất 64 KiB, cần là hằng số cấu hình/kiểm tra chung.
- Payload giai đoạn đầu là JSON UTF-8 để dễ kiểm tra thủ công trong bài tập; cần parser C an toàn có giới hạn độ sâu/kích thước, kiểm tra trường bắt buộc và từ chối dữ liệu sai. Không dùng JSON làm căn cứ tin cậy cho luật. Nếu nhóm chọn codec nhị phân, phải cập nhật tài liệu trước triển khai.
- Client và server giữ buffer đọc/ghi riêng; xử lý frame phân mảnh/gộp, partial write, backpressure và ngắt kết nối. Không chặn toàn bộ vòng lặp khi một client chậm.

## Luồng kết nối

`CONNECT/HELLO` → `HELLO_ACK`/`ERROR` → xác thực và lobby → `JOIN_MATCH` → snapshot ban đầu → intents và sự kiện. TCP giữ thứ tự trên một kết nối. Server là người phát trạng thái chính; client không gửi lệnh “đặt tài nguyên thành N”, mà gửi hành động có tham số.

## Các loại message dự kiến

| Hướng | Type | Mục đích |
| --- | --- | --- |
| C→S | `HELLO` | Phiên bản client và capabilities |
| S→C | `HELLO_ACK` | Phiên bản được chọn, session và trạng thái kết nối |
| C→S | `GUEST_JOIN` | Nickname mong muốn (thay cho AUTH_REQUEST; không mật khẩu) |
| C→S | `LOBBY_ACTION` | Tạo/chọn/join đội hoặc trận (các luật còn mở) |
| C→S | `GAME_ACTION` | Move, answer, inspect, build, destroy, attack |
| C→S | `CHAT_SEND` | Nội dung chat |
| C→S | `STATE_REQUEST` | Yêu cầu snapshot/quan sát hợp lệ |
| S→C | `STATE_SNAPSHOT` | Trạng thái cần render cho phiên đó |
| S→C | `GAME_EVENT` | Sự kiện như chiếm lâu đài, thay tài nguyên, thông báo |
| S→C | `CHAT_EVENT` | Tin nhắn được server phân phối |
| S→C | `ERROR` | Mã lỗi ổn định và thông điệp ngắn |
| S→C | `MATCH_RESULT` | Kết quả cuối trận và thứ hạng |
| C↔S | `PING` / `PONG` | Liveness/RTT tùy nhu cầu triển khai |

Tên trên là đề xuất thiết kế, không phải API đã đóng. Chi tiết payload sẽ được chốt khi các luật liên quan được xác nhận.

## Xác thực và lỗi

- `request_id` tương quan phản hồi với yêu cầu; sự kiện server chủ động dùng ID 0.
- Server kiểm tra loại message hợp lệ ở trạng thái hiện tại, giới hạn chuỗi, enum, số lượng phần tử và quyền của session. Lặp yêu cầu có thể bị từ chối hoặc xử lý idempotent theo loại; quy tắc retry cần chốt.
- Dùng mã lỗi ổn định (ví dụ `BAD_FRAME`, `UNSUPPORTED_VERSION`, `UNAUTHENTICATED`, `FORBIDDEN`, `INVALID_ACTION`, `RATE_LIMITED`, `SERVER_ERROR`); chi tiết không được làm lộ dữ liệu nhạy cảm.
- Không nhúng mật khẩu thật trong log. Bảo vệ truyền thông/xác thực phụ thuộc môi trường triển khai và cần quyết định trước khi dùng ngoài máy tin cậy; mặc định đồ án là TCP trong môi trường lab.

## Chưa xác định

Cơ chế tài khoản, session/reconnect, lệnh lobby, visibility theo đội, schema câu hỏi, giới hạn chat, nhịp snapshot, mã hóa/trust boundary, và chính sách tương thích phiên bản. Chốt trong phase tương ứng trước khi đóng schema.

---

# Phase 3: thông điệp Guest Session / lobby / phòng / trận (đã cài đặt)

Cùng header 12 byte, cùng framing, `InBuf`, `OutQ` và `writev` như Phase 2; **không có giao thức thứ hai**. Payload nhị phân big-endian; `str` = u8 độ dài + byte (không NUL). Bố cục chính xác: chú thích đầu `include/conquest/lobby_proto.h`; kiểm tra kích thước tối thiểu theo type: `cq_payload_valid` trong `src/common/protocol.c`.

| Type | Tên | Hướng | Payload | Phản hồi |
| --- | --- | --- | --- | --- |
| 8 | *(dành riêng, từng là REGISTER)* | — | không dùng; server coi là type không hợp lệ | — |
| 9 | `GUEST_JOIN` | C→S | str nickname (thô, server chuẩn hóa) | `GUEST_JOINED` hoặc `ERROR` |
| 10 | `GUEST_LEAVE` | C→S | rỗng | `OK` (giải phóng nickname) |
| 11 | `GUEST_JOINED` | S→C | u32 player_id, str nickname đã chuẩn hóa | — |
| 12 | `OK` | S→C | u8 type của yêu cầu thành công | — |
| 13 | `LIST_ROOMS` | C→S | rỗng | `ROOM_LIST` |
| 14 | `ROOM_LIST` | S→C | u16 n, n×{u32 id, u8 state, u8 players, u8 cap, str name, str host} | server **đẩy** khi đổi (id 0) |
| 15 | `CREATE_ROOM` | C→S | str name | `ROOM_STATE` |
| 16 | `JOIN_ROOM` | C→S | u32 room_id | `ROOM_STATE` |
| 17 | `LEAVE_ROOM` | C→S | rỗng | `OK` |
| 18 | `ROOM_STATE` | S→C | u32 id, u8 state, u8 cap, u32 host_user, u32 match_id, str name, u8 n, n×{u32 user_id, u8 team, u8 ready, str name} | là phản hồi cho người gây ra, đẩy (id 0) cho người khác |
| 19 | `JOIN_TEAM` | C→S | u8 team (1..3) | `ROOM_STATE` |
| 20 | `LEAVE_TEAM` | C→S | rỗng | `ROOM_STATE` |
| 21 / 22 | `READY` / `NOT_READY` | C→S | rỗng | `ROOM_STATE` |
| 23 | `START_MATCH` | C→S | rỗng | `OK`, sau đó `MATCH_STARTED` |
| 24 | `MATCH_STARTED` | S→C | u32 match_id, u32 room_id, u32 worker_pid, u32 user_id, u8 team, str username | từ Match Worker |
| 25 | `MATCH_BOOTSTRAP` | S→C | u32 match_id, u8 n, n×{u32 user_id, u8 team, u8 x, u8 y, str name} | snapshot giả (không có engine) |
| 26 | `SERVER_EVENT` | S→C | u8 code (1 HOST_CHANGED, 2 START_FAILED, 3 KICKED, 4 INFO), str text | thông báo |

**Mã lỗi mới (11–30):** 11 `NO_SESSION`, 12 `ALREADY_JOINED`, 13 *(dành riêng, từng là AUTH_FAILED)*, 14 `NAME_ALREADY_IN_USE`, 15 `INVALID_INPUT`, 16 `RATE_LIMITED`, 17 *(dành riêng, từng là ALREADY_LOGGED_IN)*, 18 `ROOM_NOT_FOUND`, 19 `ROOM_FULL`, 20 `ROOM_IN_GAME`, 21 `ALREADY_IN_ROOM`, 22 `NOT_IN_ROOM`, 23 `NOT_HOST`, 24 `TEAM_FULL`, 25 `INVALID_TEAM`, 26 `START_CONDITION`, 27 `NEED_TEAM`, 28 `ROOM_LIMIT`, 29 `MATCH_FAILED`, 30 `INTERNAL`.

**Hai loại lỗi:** *lỗi lệnh* (mã 11–30 và `BAD_STATE` trong trận) mang `request_id` của yêu cầu và **không đóng kết nối**; *lỗi giao thức* (`BAD_FRAME`, `BAD_PAYLOAD`, type chỉ của server…) vẫn gửi `ERROR` rồi đóng như Phase 2.

**Luồng điển hình:** `HELLO`→`WELCOME`→`GUEST_JOIN`→`GUEST_JOINED`(+`ROOM_LIST` đẩy)→`CREATE_ROOM`→`ROOM_STATE`→`JOIN_TEAM`→`READY`→`START_MATCH`→`OK`→(chuyển giao fd)→`MATCH_STARTED`→`MATCH_BOOTSTRAP`→`PING`/`PONG`. Sau `MATCH_STARTED` cùng một kết nối TCP, `session` giữ nguyên, nhưng `WELCOME.worker_pid` ban đầu là của Lobby (danh tính trận lấy từ `MATCH_STARTED`).

**Phiên bản giao thức:** `CQ_VERSION = 2` (v1 là bản mật khẩu). Header mang version; khác version → `ERROR UNSUPPORTED_VERSION` rồi đóng kết nối.

**Hạn chế:** không xác thực, không TLS; nickname không được xác minh. Xem `LOBBY_DESIGN.md` §2.

---

# Phase 4: thông điệp Game Engine (đã cài đặt)

Cùng header/framing v1, không có giao thức thứ hai. Bố cục byte chính xác: chú thích đầu `include/conquest/game_proto.h`; kích thước hợp lệ theo type: `cq_payload_valid` (`src/common/protocol.c`). Chỉ gửi **sau** `MATCH_STARTED`/`MATCH_BOOTSTRAP`, từ Match Worker. `version` là bộ đếm thay đổi của trận.

| Type | Tên | Hướng | Payload | Phản hồi / ghi chú |
| --- | --- | --- | --- | --- |
| 27 | `GAME_SNAPSHOT` | S→C | u32 version, u8 state, u32 remaining_ms, u32 next_tick_ms, u32 ticks, 3×4×u32 tài nguyên, 3×u32 bitmask quyền (bit = mỏ×3 + loại), u8 n, n×{u32 user, u8 team, u8 x, u8 y, u8 connected, str name} | gửi một lần ngay sau `MATCH_BOOTSTRAP` |
| 28 | `MOVE_REQUEST` | C→S | u8 x, u8 y (ô đích) | `MOVE_RESULT` hoặc `ERROR` |
| 29 | `MOVE_RESULT` | S→C | u32 version, u8 x, u8 y | trả lời riêng |
| 30 | `PLAYER_MOVED` | S→C | u32 version, u32 user, u8 x, u8 y, u8 connected | broadcast, **gồm cả người vừa đi**; `connected=0` khi ngắt |
| 31 | `INTERACT_REQUEST` | C→S | u8 res (0 gỗ, 1 đá, 2 sắt) | `QUIZ_DATA` hoặc `ERROR` (đây là "QUIZ_REQUEST" của đặc tả) |
| 32 | `QUIZ_DATA` | S→C | u32 session, u8 mine, u8 res, u16 question_id, str câu hỏi, 4×str phương án | **không có đáp án, không có lời giải** |
| 33 | `QUIZ_ANSWER` | C→S | u32 session, u8 choice (0..3) | `QUIZ_RESULT` hoặc `ERROR` |
| 34 | `QUIZ_RESULT` | S→C | u32 session, u8 correct, u8 status (0 không đổi, 1 đã cấp quyền, 2 đội đã có quyền), u8 mine, u8 res | trả lời riêng; không tiết lộ đáp án đúng khi sai |
| 35 | `MINING_RIGHT_UPDATED` | S→C | u32 version, u8 team (0..2), u8 mine, u8 res, u8 active | broadcast |
| 36 | `RESOURCE_UPDATED` | S→C | u32 version, u32 tick_no, 3×4×u32 (đội × gỗ, đá, sắt, vàng) | broadcast mỗi tick có thay đổi |
| 37 | `MATCH_TIME_SYNC` | S→C | u32 version, u8 state, u32 remaining_ms, u32 next_tick_ms | mỗi 5 s |
| 38 | `MATCH_FINISHED` | S→C | u32 version, u32 ticks, u8 n, n×{u8 team, 4×u32 tài nguyên} theo hạng | **đúng một lần** |

**Mã lỗi mới (31–36), đều là lỗi lệnh, mang `request_id`, không đóng kết nối:** 31 `GAME_OVER`, 32 `BAD_MOVE` (cũng dùng cho cooldown), 33 `NO_MINE`, 34 `NO_QUIZ`, 35 `HAVE_RIGHT`, 36 `RIGHT_LIMIT`. Ánh xạ khác: ngoài trận / không phải người chơi → `BAD_STATE`; loại tài nguyên hoặc lựa chọn sai → `INVALID_INPUT`. Lệnh lobby trong trận vẫn trả `BAD_STATE`.

**Không tin client:** `user_id`, đội, tài nguyên, quyền và vị trí hiện tại **không có** trong bất kỳ request nào; server dùng danh tính của kết nối.

**Luồng:** `MATCH_STARTED` → `MATCH_BOOTSTRAP` → `GAME_SNAPSHOT` → (`MOVE_REQUEST`→`MOVE_RESULT` + `PLAYER_MOVED`) … `INTERACT_REQUEST`→`QUIZ_DATA`→`QUIZ_ANSWER`→`QUIZ_RESULT` (+`MINING_RIGHT_UPDATED`) … `RESOURCE_UPDATED` mỗi tick … `MATCH_TIME_SYNC` … `MATCH_FINISHED`.

# Phase 5: thông điệp Castle & Combat (đã cài đặt)

Cùng framing v1, không có giao thức thứ hai. Bố cục byte: chú thích đầu `game_proto.h`; kích thước: `cq_payload_valid`. Chi tiết luật: `COMBAT_DESIGN.md`. Danh tính/đội luôn lấy từ kết nối, **không có trong payload**. Mọi request game (type 28, 31, 33, 40, 43, 45, 46) phải có `request_id` tăng nghiêm ngặt trên kết nối; trùng/thấp hơn → `DUPLICATE` (không xử lý).

| Type | Tên | Hướng | Payload | Ghi chú |
| --- | --- | --- | --- | --- |
| 39 | `ITEM_CATALOG` | S→C | u8 n, n×{u8 id, u8 kind (0 công trình, 1 vũ khí), u32 power, 3×u32 cost (gỗ, đá, sắt), str name} | một lần sau snapshot; nguồn giá/ATK/DEF cho client |
| 40 | `SHOP_BUY_REQUEST` | C→S | u8 item, u16 qty (1..99) | `SHOP_BUY_RESULT` hoặc `ERROR` |
| 41 | `SHOP_BUY_RESULT` | S→C | u8 item, u16 qty, u32 new_count | trả lời riêng; tài nguyên mới đi qua `RESOURCE_UPDATED`, kho qua `INVENTORY_STATE` |
| 42 | `INVENTORY_STATE` | S→C | u8 n, n×u32 count | **chỉ gửi cho đội sở hữu kho** (khi bắt đầu và mỗi lần đổi) |
| 43 | `DEFENSE_BUILD_REQUEST` | C→S | u8 item (0..3) | `DEFENSE_BUILD_RESULT` hoặc `ERROR` |
| 44 | `DEFENSE_BUILD_RESULT` | S→C | u8 castle, u8 item (0xFF = đã phá bỏ), u32 def | trả lời cho cả xây và phá bỏ |
| 45 | `DEFENSE_REMOVE_REQUEST` | C→S | rỗng | phá bỏ công trình của đội mình; không hoàn lại |
| 46 | `ATTACK_REQUEST` | C→S | u8 weapon (4..6) | `ATTACK_RESULT` hoặc `ERROR` |
| 47 | `ATTACK_RESULT` | S→C | u8 castle, u8 weapon, u8 destroyed, u32 atk, u32 def_before | |
| 48 | `CASTLE_STATE_UPDATED` | S→C | u32 version, u8 castle, u8 owner (0 trung lập, 1..3), u8 item (0xFF không), u32 def, u32 castle_version, u8 reason (0 xây, 1 phá bỏ, 2 bị phá, 3 bị chiếm) | broadcast, chỉ khi đổi |


**Quiz lâu đài** dùng lại `INTERACT_REQUEST`/`QUIZ_DATA`/`QUIZ_ANSWER`/`QUIZ_RESULT`: khi đứng ở lâu đài, `INTERACT_REQUEST` mở câu khó; `QUIZ_DATA.mine = 6..8` (C1..C3), `res = 0`; `QUIZ_RESULT.status = 3` nghĩa là đã chiếm lâu đài. **Vàng** dùng `RESOURCE_UPDATED` (chỉ số 3). **MATCH_RESULT = `MATCH_FINISHED`**, mỗi dòng nay là `u8 team, u8 castles, 4×u32 tài nguyên`. `GAME_SNAPSHOT` thêm 3×{u8 owner, u8 item, u32 def, u32 castle_version} ở cuối.

**Mã lỗi mới (37–46), lỗi lệnh có `request_id`, không đóng kết nối:** `NO_CASTLE` (không đứng ở lâu đài), `OWN_CASTLE`, `DEFENDED` (còn phòng thủ nên không quiz chiếm), `NO_DEFENSE`, `NO_ITEM` (kho thiếu), `FUNDS` (quỹ thiếu), `HAS_DEFENSE`, `NOT_OWNER`, `INV_FULL`, `DUPLICATE`. Id/số lượng sai → `INVALID_INPUT`; phiên quiz lâu đài hết hiệu lực (state đổi) → `NO_QUIZ`.


# Phase 6: đồng bộ nhiều người (đã cài đặt)

| Type | Tên | Hướng | Payload |
| --- | --- | --- | --- |
| 49 | `CHAT_SEND` | C→S | `str text` (u8 độ dài + UTF-8, 1..200 byte) |
| 50 | `CHAT_MESSAGE` | S→C | `u8 team, u32 user_id, u32 giây_từ_đầu_trận, str name, str text` |
| 51 | `STATE_RESYNC_REQUEST` | C→S | rỗng; server trả `GAME_SNAPSHOT` + `INVENTORY_STATE` cùng `request_id` |

**Phiên bản công khai.** Mỗi sự kiện công khai broadcast (`PLAYER_MOVED`, `RESOURCE_UPDATED`, `MINING_RIGHT_UPDATED`, `CASTLE_STATE_UPDATED`, `MATCH_FINISHED`) mang phiên bản `pub` tăng đúng 1; `GAME_SNAPSHOT`, `TIME_SYNC`, `MOVE_RESULT` mang `pub` hiện tại. Sự kiện riêng tư (`INVENTORY_STATE`, `QUIZ_*`, `CHAT_MESSAGE`, kết quả lệnh) **không** mang `pub`. Client: `v<=pub` bỏ; `v>pub+1` = thiếu sự kiện → xin resync; snapshot áp dụng nguyên tử. Chi tiết: `MULTIPLAYER_DESIGN.md` §3.

**Chat.** Chỉ gửi cho cùng đội/cùng trận; server gán danh tính; lỗi: `INVALID_INPUT` (UTF-8/điều khiển/rỗng/quá dài), `RATE_LIMITED` (5 tin/10 s), `GAME_OVER` (trận đã kết thúc). Người gửi nhận lại `CHAT_MESSAGE` với `request_id` của mình làm ack. `STATE_RESYNC_REQUEST` tối đa 1 lần/giây/người (`RATE_LIMITED`).
