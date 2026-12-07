# Giao thức TCP

## Phase 2: giao thức v1 đã cài đặt

Mã nguồn: `include/conquest/protocol.h`, `src/common/protocol.c`; mọi hằng số ở `include/conquest/net_config.h`. Đây là lớp truyền tải; chưa có message đăng nhập/lobby/game (các message ở bảng "dự kiến" bên dưới vẫn là thiết kế, chưa cài).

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
| C→S | `AUTH_REQUEST` | Thông tin đăng nhập theo cơ chế sẽ xác nhận |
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
