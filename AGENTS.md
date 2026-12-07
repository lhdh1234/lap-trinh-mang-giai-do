# Hướng dẫn làm việc với repository

Đọc [CLAUDE.md](CLAUDE.md) và các tài liệu chung trong `docs/` trước khi thay đổi dự án. Phạm vi, luật chơi và các điểm cần xác nhận nằm trong `docs/REQUIREMENTS.md`; kiến trúc, giao thức, UI và tiêu chí từng phase lần lượt ở `docs/ARCHITECTURE.md`, `docs/PROTOCOL.md`, `docs/UI_DESIGN.md`, `docs/ROADMAP.md`.

Trạng thái hiện tại và các quyết định đã chốt được ghi tại `docs/STATUS.md`. Chỉ thực hiện phase được giao; không tự chuyển phase hoặc tự quyết các điểm nghiệp vụ đang mở. Cập nhật trạng thái và tài liệu liên quan sau mỗi phase. Tách network, game logic và UI; luật và thông số dùng chung phải có một nguồn cấu hình duy nhất.

## Quy tắc ngôn ngữ

Từ Phase 3 trở đi, toàn bộ báo cáo tiến độ, kết quả kiểm thử, giải thích kỹ thuật và hướng dẫn chạy project phải viết bằng **tiếng Việt**. Giữ nguyên tên hàm, thuật ngữ kỹ thuật, tên file và identifier bằng tiếng Anh khi cần.
