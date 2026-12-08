# Roadmap và tiêu chí nghiệm thu

Các tiêu chí dưới đây là cổng nghiệm thu đề xuất. Phase 0 không triển khai phase tiếp theo. Mỗi phase cần cập nhật `STATUS.md` và giữ các phần đã nghiệm thu hoạt động.

| Phase | Phạm vi | Tiêu chí nghiệm thu |
| --- | --- | --- |
| 0 — Project Foundation | Phân tích, điểm mở, kiến trúc/giao thức/UI, cấu trúc, roadmap, trạng thái | Bộ tài liệu thống nhất; điểm chưa rõ được ghi rõ; không có mã game/network. |
| 1 — Terminal UI Prototype | Khung ncursesw, luồng màn hình, battlefield mẫu và điều khiển giả lập | Build trên Linux/GCC; đủ màn hình yêu cầu; đúng bố cục/ẩn hiện; resize và terminal nhỏ được xử lý; chưa cần server thật. |
| 2 — Network Core | TCP client/server, framing, codec, poll, nonblocking buffers, lifecycle fork/thread theo kiến trúc | Hai tiến trình trao đổi được nhiều frame phân mảnh/gộp; lỗi/đóng kết nối/backpressure được xử lý; server chạy ổn định nhiều client thử nghiệm. |
| 3 — Authentication & Lobby | Cơ chế tài khoản đã chốt (nay thay bằng Guest Session, xem STATUS), session, lobby, đội/chỗ ngồi | Luồng login/lobby/team hoạt động client-server; quyền và giới hạn đội được kiểm tra tại server; lỗi nhập liệu/đăng nhập được báo rõ. |
| 4 — Game Engine | Trạng thái trận, bản đồ, thời gian, chu kỳ, mỏ/câu hỏi/tài nguyên | Luật đã xác nhận chạy nhất quán; client không thể sửa state; chu kỳ/deadline và điều kiện biên có kiểm tra tự động. |
| 5 — Castle & Combat System | Chiếm lâu đài, đổi câu hỏi, vật phẩm phòng thủ, vũ khí/chi phí/đánh | Chi phí, quyền, DEF/ATK, tiêu thụ một lần và thay phòng thủ được xác thực server theo luật đã chốt. |
| 6 — Multiplayer Synchronization | Snapshot/event/chat, đồng bộ và reconnect theo chính sách | Nhiều client nhận cùng kết quả có thứ tự hợp lý; phạm vi dữ liệu đúng quyền; disconnect không làm hỏng trận. |
| 7 — Testing & Optimization | Kiểm thử tích hợp, tải, lỗi, race/resource, tối ưu | Kịch bản nghiệm thu tái lập; lỗi nghiêm trọng đã xử lý; giới hạn tài nguyên và hành vi khi tải được ghi nhận. |
| 8 — Final Delivery | Makefile hoàn chỉnh, hướng dẫn build/run, demo, tài liệu nộp | Build sạch trên Linux theo hướng dẫn; demo end-to-end; yêu cầu đã xác nhận có traceability; trạng thái cuối và giới hạn được công bố. |

**Tiến độ:** Phase 0, 1, 2 hoàn thành (Phase 2: review cuối trong `STATUS.md`). **Phase 3 đã cài đặt và kiểm thử** (chưa commit: chờ xác nhận Sixel trên Windows Terminal thật). **Phase 4 đã cài đặt và kiểm thử, chờ nghiệm thu** (`GAME_ENGINE_DESIGN.md`, `STATUS.md`); các luật còn mở dùng chính sách demo ghi trong `REQUIREMENTS.md`. **Phase 5 (Castle & Combat) đã cài đặt và kiểm thử, chờ nghiệm thu** (`COMBAT_DESIGN.md`, `STATUS.md`); chưa commit. **Phase 6 (Multiplayer Synchronization) đã cài đặt và kiểm thử, chờ nghiệm thu** (`MULTIPLAYER_DESIGN.md`, `STATUS.md`); chưa commit; reconnect chưa làm (theo chính sách demo). **Phase 8 (Final Delivery) đã chuẩn bị bàn giao (tài liệu, ZIP, smoke), chờ nghiệm thu cuối; chưa tag/publish.** Phase 7 (Testing & Optimization) đã chạy: thêm test bảo mật, không phát hiện lỗi sản phẩm mới; chờ nghiệm thu.** Phase 8 chưa bắt đầu.

**Điều kiện phụ thuộc:** Phase 3 cần chốt tài khoản và quy tắc lobby. Phase 4–5 cần giải quyết nghiệp vụ mỏ, tấn công, phòng thủ, mua sắm, thời gian và câu hỏi. Xếp hạng phải được xác nhận trước khi nghiệm thu Phase 4/8. Không dùng tiêu chí này để tự diễn giải luật.

**Guest Session & Simplified Player Entry (sau Phase 8):** đã cài đặt và kiểm thử, **chờ nghiệm thu** — thay đăng ký/đăng nhập/mật khẩu bằng nickname (xem `STATUS.md`, mục "Guest Session & Simplified Player Entry"). Phase 3 vẫn giữ làm lịch sử.
