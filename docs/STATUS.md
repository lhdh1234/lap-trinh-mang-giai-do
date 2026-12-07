# Trạng thái dự án

## Hiện tại

- **Phase:** 0 — Project Foundation
- **Trạng thái:** Hoàn tất tài liệu nền tảng; chưa bắt đầu Phase 1.
- **Mã nguồn game/network:** Chưa có và không thuộc phạm vi Phase 0.
- **Repository lúc bắt đầu:** trống.

## Kết quả Phase 0

- Phân tích yêu cầu và liệt kê nghiệp vụ chưa rõ: `REQUIREMENTS.md`.
- Đề xuất kiến trúc client/server cùng vai trò `fork`, `pthread`, `poll` và Advanced I/O: `ARCHITECTURE.md`.
- Đề xuất framing TCP và nhóm message: `PROTOCOL.md`.
- Luồng màn hình, bố cục battlefield và tương tác: `UI_DESIGN.md`.
- Phạm vi và tiêu chí nghiệm thu từng phase: `ROADMAP.md`.
- Hướng dẫn tác nhân dùng chung: `../AGENTS.md`, `../CLAUDE.md`.

## Quyết định đã ghi nhận

- Client dùng C/ncursesw trên Linux; TCP Client–Server.
- Server có thẩm quyền đối với toàn bộ trạng thái game.
- Mỗi tiến trình match worker sở hữu state của trận; vòng lặp poll là nơi duy nhất cập nhật state. Pthread đề xuất cho log I/O nền, fork cho cô lập vòng đời trận.
- Định dạng frame và message trong `PROTOCOL.md` là đề xuất, cần rà soát trước khi đóng triển khai.

## Còn mở / việc tiếp theo

Các câu hỏi luật và sản phẩm nằm trong mục “Cần xác nhận” của `REQUIREMENTS.md`. Không tự chốt chúng khi bắt đầu phase liên quan. Bước tiếp theo theo roadmap là Phase 1 khi được yêu cầu; trước các phase phụ thuộc cần xác nhận nghiệp vụ tương ứng.
