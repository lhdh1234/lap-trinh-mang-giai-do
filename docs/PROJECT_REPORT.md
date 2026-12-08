# Báo cáo bài tập lớn: Conquest

> Thông tin sinh viên/nhóm, giảng viên, trường: **chưa được cung cấp** — điền khi nộp. Mọi số liệu dưới đây là kết quả chạy thật ghi trong `STATUS.md`; không có ảnh chụp/số liệu giả.

## 1. Giới thiệu đề tài
Conquest là trò chơi chiến thuật nhiều người qua TCP chạy trên Linux Terminal. Ba đội (mỗi đội tối đa 3 người) khai thác tài nguyên bằng câu đố, chiếm lâu đài, xây phòng thủ và tấn công nhau. Server là nguồn xác thực duy nhất.

## 2. Mục tiêu và yêu cầu
Yêu cầu đề (xem `REQUIREMENTS.md`): 6 mỏ + 3 lâu đài; trận 4 giờ, tick 30 s (+30 gỗ, +15 đá, +5 sắt; +5 vàng/lâu đài); 100 câu đố vui; 7 vật phẩm (4 phòng thủ DEF 200/1000/3000/8000, 3 vũ khí ATK 1000/3000/8000, giá theo bảng); tấn công phá được khi ATK ≥ DEF, vũ khí dùng một lần; Terminal UI; Chat; xếp hạng. Mục tiêu học thuật: áp dụng TCP, fork, pthread, poll, non-blocking I/O, writev, SCM_RIGHTS, signal. Bảng truy vết: `TRACEABILITY.md`.

## 3. Phân tích nghiệp vụ
Luồng chơi: nhập nickname (Guest Session) → phòng → chọn đội → Ready/Start → di chuyển → quiz mỏ lấy quyền khai thác → tích tài nguyên mỗi tick → chiếm lâu đài (quiz khó, nhận vàng) → Shop/kho → xây phòng thủ → vũ khí phá phòng thủ → chiếm lại → hết giờ xếp hạng. **Các luật đề không nói rõ** được ghi là *chính sách demo* (12 điểm mở trong `REQUIREMENTS.md`): ví dụ quyền khai thác vĩnh viễn theo đội, kho chung theo đội, tấn công thất bại vẫn tiêu thụ vũ khí, chỉ chiếm khi hết phòng thủ, xếp hạng vàng→sắt→đá→gỗ. Chúng được đặt trong `game_config.h`/một hàm để đổi nhanh khi có xác nhận.

## 4. Thiết kế kiến trúc
Supervisor đơn luồng (accept, fork, relay IPC) → Lobby Worker (xác thực, phòng) → mỗi trận một Match Worker (vòng `poll` + Game Engine thuần). Mỗi worker có một luồng log nền. Sơ đồ và ánh xạ file/hàm: `TECHNICAL_OVERVIEW.md`. Ranh giới: `network` (`netbuf`, `netutil`, `worker`), `game logic` (`game.c`, `items.c`), `UI` (`src/ui`, `ui_client.c`) tách biệt; thông số luật tập trung ở `game_config.h`, `lobby_config.h`, `items.c`.

## 5. Thiết kế giao thức
Frame: header 12 byte big-endian (magic `0x4351`, version, type, `request_id`, length ≤ 64 KiB) + payload có codec riêng. 51 loại message: transport (1–7), auth/lobby (8–26), game (27–38), combat (39–48), multiplayer (49–51). Lỗi lệnh trả `CQ_ERROR` kèm `request_id`, không đóng kết nối; lỗi khung đóng kết nối. `request_id` tăng nghiêm ngặt trên mỗi kết nối chống replay. Đồng bộ bằng snapshot + delta có phiên bản công khai và resync theo yêu cầu. Chi tiết: `PROTOCOL.md`.

## 6. Các kỹ thuật lập trình mạng
Bảng 12 kỹ thuật (TCP, framing, non-blocking, poll, writev, fork, SCM_RIGHTS, IPC, pthread, mutex/condvar, signal, backpressure) với file/hàm: `TECHNICAL_OVERVIEW.md` §2.

## 7. Thiết kế Game Engine
`game.c` là mã thuần, nhận `now_ms` làm tham số (test bằng đồng hồ giả). Mọi lệnh nguyên tử: kiểm tra hết rồi mới đổi state. `game_advance` chạy trước mọi lệnh để trả tick đúng một lần. Quiz theo phiên gắn người chơi/mỏ/loại; đáp án đúng không bao giờ nằm trong payload. Lâu đài có `version`; phiên quiz cũ bị hủy khi lâu đài đổi. Chi tiết: `GAME_ENGINE_DESIGN.md`, `COMBAT_DESIGN.md`.

## 8. Thiết kế giao diện
ncursesw cho HUD/popup/nhập liệu; Battlefield vẽ bằng Sixel hoặc Half Block, chọn tự động hoặc `--renderer`. Màn hình: Main Menu, Login/Register, Lobby, Room/Teams, Instructions, Battlefield, Quiz, Shop, Kho, Chat, Kết quả. `make ui-demo` là bản mock ngoại tuyến. `UI_DESIGN.md`, `GRAPHICS_DESIGN.md`, `USER_GUIDE.md`.

## 9. Các chức năng đã triển khai
Toàn bộ vòng lặp: phiên khách (nickname duy nhất), phòng/đội, hand-off sang trận, di chuyển, quiz mỏ, tài nguyên theo tick, lâu đài + vàng, Shop 7 vật phẩm, kho đội, xây/phá bỏ phòng thủ, tấn công, chiếm lại, chat đội, bảng xếp hạng, kết quả cuối, xử lý ngắt kết nối. Chưa có: reconnect, TLS, chat ngoài đội.

## 10. Kiểm thử và đánh giá
Môi trường: WSL Ubuntu, GCC `-Wall -Wextra -Wpedantic -Werror`, loopback. Kết quả (0 lỗi): `test-network` 163; `test-lobby` rooms 130 + accounts 35 + integration 204; `test-game` 131 (+ engine unit); `test-combat` 120; `test-multiplayer` 248 (9 người, đồng thời, client chậm, quanh hạn trận); `test-security` 62; `test-hires` 49; ASan+UBSan và TSan cho các suite chính. Stress gameplay (không phải Echo), 12 s/mức, ~10 lệnh/client/s:

| Client | Trận | Độ trễ lệnh p50/p95/p99 | CPU server | RSS server |
| --- | --- | --- | --- | --- |
| 9 | 1 | 1/1/1 ms | 0,4% | 8 MiB |
| 45 | 5 | 1/1/2 ms | 1,2% | 15 MiB |
| 99 | 11 | 2/3/3 ms | 2,7% | 27 MiB |

Không lỗi, mất lệnh, rớt kết nối, zombie hay rò fd. UI: smoke test tmux Half Block (2 và 3 client). **Hạn chế đánh giá:** đo trên loopback; chưa chạy một trận 4 giờ thật; Sixel chưa kiểm tra trên Windows Terminal thật.

## 11. Bảo mật và xử lý lỗi
Không còn mật khẩu/CSDL (Guest Session); nickname được chuẩn hóa và kiểm tra tại server, trùng bị từ chối; giới hạn tạo phiên theo IP; danh tính do kết nối quyết định (không tin trường client); mọi payload được kiểm độ dài/miền trước khi dùng; tên/chat bị từ chối nếu có ký tự điều khiển/ANSI/bidi; hàng đợi gửi giới hạn; timeout handshake/idle/stall. Kiểm bằng fuzz ~5000 frame ngẫu nhiên, header giả, injection, phân quyền (`test-security`). Điểm yếu: không TLS và không xác thực danh tính (nickname chỉ là tên hiển thị).

## 12. Hạn chế và hướng phát triển
Không TLS; không reconnect; luật mở #1–#12 dùng chính sách demo; số đo chỉ trên loopback ≤ 99 client; Sixel chưa kiểm tra trên terminal thật; chat chỉ cùng đội và không lưu. Hướng phát triển: TLS, reconnect/phục hồi phiên, chat toàn trận, tinh chỉnh luật sau khi giảng viên xác nhận, đo trên mạng LAN thật.

## 13. Kết luận
Sản phẩm build và chạy theo README, có vòng lặp gameplay đầy đủ, kiến trúc nhiều tiến trình dùng đúng các kỹ thuật mạng của môn học và được kiểm thử tự động. Các điểm chưa được xác nhận được ghi rõ thay vì coi là hoàn thành.
