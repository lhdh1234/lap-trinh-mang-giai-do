# Thiết kế Phase 6: Multiplayer Synchronization

Phạm vi: đồng bộ nhiều client trong một trận (snapshot + delta), thứ tự/phiên bản sự kiện, resync, chat đội, vòng đời kết nối, đo hiệu năng gameplay, UI nhiều người. **Không đổi luật chơi, không thêm framework mạng/UDP, không có luồng riêng theo người chơi, không có lệnh cheat trong giao thức.** Mọi cơ chế dùng lại hạ tầng Phase 2–5 (framing v1, poll loop, Match Worker một luồng, `request_id`).

## 1. Kiến trúc thực tế
Supervisor → Lobby Worker → (SCM_RIGHTS) → Match Worker (1 tiến trình/trận, 1 vòng `poll`). Toàn bộ lệnh của mọi người trong một trận chạy **tuần tự trong một vòng lặp** nên không có race giữa hai người; thứ tự đến server quyết định. `game_advance(now)` luôn chạy trước mỗi lệnh. Server là nguồn sự thật duy nhất; client giữ bản sao chỉ-đọc (`client_model.c`).

## 2. Snapshot + delta
- **Snapshot** (`GAME_SNAPSHOT`): người chơi (vị trí, đội, kết nối), tài nguyên 3 đội, quyền mỏ, 3 lâu đài, thời gian, phiên bản công khai. **Không chứa** mật khẩu, đáp án đúng, câu hỏi/phiên quiz, kho của đội khác. Kho (`INVENTORY_STATE`) chỉ gửi cho đúng đội.
- **Delta**: `PLAYER_MOVED`, `RESOURCE_UPDATED`, `MINING_RIGHT_UPDATED`, `CASTLE_STATE_UPDATED`, `MATCH_FINISHED` (công khai, broadcast); `INVENTORY_STATE`, `QUIZ_*`, kết quả lệnh, `CHAT_MESSAGE` (riêng tư/theo phạm vi).
- Snapshot gửi lúc vào trận và khi client xin resync; client áp dụng **nguyên tử** (thay toàn bộ state trong một bước, không có trạng thái nửa vời).

## 3. Phiên bản và thứ tự sự kiện
Trước Phase 6: không có số thứ tự; client tin TCP giữ thứ tự và không phát hiện được mất đồng bộ do lỗi logic.
Sau Phase 6:
- `Match.pub` là **bộ đếm phiên bản công khai**, tăng đúng 1 cho mỗi sự kiện công khai phát broadcast. Snapshot, `TIME_SYNC`, `MOVE_RESULT` mang giá trị hiện tại nhưng không tăng nó.
- Sự kiện **riêng tư không mang phiên bản công khai** (kho, quiz, chat, kết quả lệnh) nên người nhận khác nhau không bao giờ thấy "lỗ hổng giả".
- Client (`take_pub`): `v <= pub` → sự kiện cũ, bỏ (`ver_stale++`); `v > pub+1` → thiếu sự kiện (`ver_gaps++`, đặt `need_resync`), vẫn áp dụng; snapshot cũ hơn `pub` bị bỏ. `cl_service` tự gửi `STATE_RESYNC_REQUEST`, giới hạn tối thiểu `GE_RESYNC_MIN_MS`+100 ms.
- Resync: server trả `GAME_SNAPSHOT` (cùng `request_id`, đúng phiên bản hiện tại) + `INVENTORY_STATE` của đội người xin; tối đa 1 lần/giây/người (`RATE_LIMITED`).

## 4. Đồng thời và bất biến
Mọi lệnh nguyên tử, tuần tự: kiểm hết rồi mới đổi. Bất biến được test: không tài nguyên/kho âm hay tràn (`GE_RES_MAX`), không nhân đôi vật phẩm/quyền, mỗi lâu đài đúng một chủ, quiz cũ trả `STALE`/`NO_QUIZ` khi lâu đài đã đổi. Hai đội cùng trả lời đúng quiz một lâu đài: đúng một đội thắng (test TCP có pipeline). Chống gửi lặp: `request_id` tăng nghiêm ngặt theo kết nối (`DUPLICATE`), chỉ nhớ **một số** nên bộ nhớ chống lặp bị chặn (O(1)/kết nối).

## 5. Di chuyển, tài nguyên, chiến đấu
Di chuyển: server kiểm tra ô/khoảng cách/cooldown rồi broadcast `PLAYER_MOVED`; client không tự dự đoán vị trí (không rollback), nên không có "giật ngược". Tài nguyên/lâu đài/quyền mỏ đi qua delta công khai có phiên bản. Popup client **đóng/cập nhật khi state đổi**: quiz chiếm lâu đài tự đóng khi `CASTLE_STATE_UPDATED` cho đúng lâu đài đó; thao tác sau đó nhận lỗi rõ ràng, không treo.

## 6. Team Chat
`CHAT_SEND` (u8 độ dài + UTF-8) → `CHAT_MESSAGE` (team, user_id, giây từ đầu trận, tên, nội dung). Chính sách:
- **Chỉ gửi cho thành viên cùng đội trong cùng trận** (mặc định, không có kênh toàn trận). Danh tính (tên/đội) do **server** gán từ kết nối, không tin client.
- Nội dung: UTF-8 hợp lệ (từ chối overlong/surrogate/ngoài U+10FFFF), không rỗng/chỉ khoảng trắng, **không ký tự điều khiển** (C0, DEL, C1, bidi override/isolate, zero-width điều khiển) → không thể chèn ANSI/escape; tối đa `GE_CHAT_MAX_BYTES` = 200 byte. Sai → `INVALID_INPUT`, kết nối vẫn mở.
- Chống spam: cửa sổ trượt `GE_CHAT_BURST` = 5 tin / `GE_CHAT_WINDOW_MS` = 10 s mỗi người (`RATE_LIMITED`). Người gửi nhận bản đã chuẩn hóa làm ack (cùng `request_id`).
- Lịch sử: client giữ vòng `GE_CHAT_HISTORY` = 30 tin; server **không lưu** (không persistence). Người vào sau/resync không nhận lịch sử.
- Sau khi trận kết thúc chat bị đóng (`GAME_OVER`) — chính sách demo, ghi ở REQUIREMENTS.

## 7. Vòng đời kết nối
Không làm reconnect phức tạp. Ngắt kết nối giữa trận: người chơi đánh dấu `connected=0` (broadcast), hủy phiên quiz, kho/tài nguyên thuộc đội nên còn nguyên, trận tiếp tục. Heartbeat (`PING/PONG`, `--idle-ms`) và timeout chậm (`--stall-ms`, hàng đợi gửi tràn) giữ nguyên từ Phase 2: client chậm chỉ bị đóng chính kết nối của nó. Dọn dẹp: fd và zombie được test (kết quả ở STATUS).

## 8. Hiệu năng gameplay
Công cụ riêng `tests/stress_game.c` (`make stress-game`, tách khỏi `cq_stress` Echo): nhiều trận 3×3 song song, mỗi client ~10 lệnh di chuyển/giây; đo độ trễ lệnh (gửi → `MOVE_RESULT`), độ trễ phát tán (gửi → người cùng trận thấy vị trí), CPU/RAM/I/O của toàn bộ tiến trình server, fd, zombie sau churn. Số liệu và giới hạn: `STATUS.md`. Đây là đo trên loopback cùng máy (WSL), không phản ánh độ trễ mạng thật.

## 9. UI
`Enter` mở cửa sổ **CHAT ĐỘI** trên Battlefield; khi mở, mọi phím là chữ (không di chuyển nhân vật), `Enter` gửi, `Esc` đóng, gõ được tiếng Việt, xóa lùi theo ký tự. Khi cửa sổ đóng, tin mới hiện ở Match Log (`[Chat] tên: nội dung`). Phím/renderer cũ và `make ui-demo` (mock) giữ nguyên.

## 10. Giới hạn
Chưa reconnect/phục hồi phiên; chưa chat riêng/toàn trận; chat không lưu; Sixel trên Windows Terminal thật chưa kiểm tra; số đo hiệu năng chỉ trên loopback; số client lớn nhất đã đo là 99 (11 trận).

## Ghi chú Guest Session

Người chơi vào trận bằng nickname (Guest Session). Nickname và Player ID do server cấp được chuyển nguyên vẹn sang Match Worker cùng fd (`SCM_RIGHTS`); trong trận không có đường nào để client đổi tên/ID/đội. Không có reconnect vào trận đang chạy: sau khi mất kết nối người chơi nhập lại nickname (tên được giữ đến khi kết nối cũ được giải phóng).
