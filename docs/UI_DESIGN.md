# Thiết kế TUI

## Nguyên tắc

- Linux Terminal, C và `ncursesw`; bố cục co giãn theo kích thước terminal, hỗ trợ Unicode khi locale/font cho phép và có ASCII fallback cho ký tự trang trí.
- Nền tối, màu dịu, tương phản đủ đọc; màu không phải tín hiệu duy nhất (kèm ký hiệu/văn bản). Có xử lý terminal quá nhỏ bằng thông báo yêu cầu phóng to.
- TUI chỉ hiển thị state từ server. Lệnh người dùng đi qua controller/network; không tự quyết kết quả luật.

## Màn hình và luồng dự kiến

`Main Menu → Login → Lobby → Team Selection → Instructions → Battlefield`; các màn hình ngữ cảnh gồm `Quiz`, `Inventory`, `Shop`, `Chat`; kết thúc tới `Match Result`. Luồng chính xác của lobby và xác thực phụ thuộc các câu hỏi mở trong `REQUIREMENTS.md`.

## Battlefield

- Header: Conquest, mã trận, thời gian còn lại, tên đội.
- Bản đồ là vùng trung tâm/lớn nhất, thể hiện M1–M6, C1–C3, đường đi, cây/núi và người chơi. Ký hiệu ổn định (ví dụ M1, C1, `@`) vẫn phân biệt được khi không có màu.
- Bảng xếp hạng luôn nằm góc trên bên phải trong giới hạn diện tích; bố cục hẹp có thể dùng panel gọn nhưng vẫn hiển thị thứ hạng.
- Panel thông tin lâu đài chỉ hiện khi người chơi tới lâu đài đó. Shop chỉ xuất hiện theo ngữ cảnh lâu đài.
- Tài nguyên/đội ẩn mặc định; B hoặc biểu tượng túi mở panel tạm thời. Chat ẩn mặc định; Enter mở vùng chat. Phím đóng/quay lại thống nhất và được nhắc ở taskbar.
- Nhật ký sự kiện là dải thông báo phía dưới bản đồ; taskbar phím chức năng là hàng cuối. Không dùng menu điều hướng trên cùng và không ghim menu thao tác/kho/shop.
- Hướng dẫn điều khiển được trình bày trước khi vào trận.

## Các màn hình còn lại

- **Main Menu/Login/Lobby/Team Selection:** thao tác dạng form/list có focus rõ, lỗi nhập liệu được trình bày ngay tại vùng thao tác.
- **Instructions:** tóm tắt điều khiển và quy tắc đã được xác nhận; nội dung không khẳng định luật còn mở.
- **Quiz:** câu hỏi, lựa chọn, trạng thái gửi và phản hồi server; không tiết lộ đáp án trước khi server trả kết quả.
- **Inventory/Shop:** mở theo thao tác/ngữ cảnh, nêu giá và xác nhận kết quả server; không hiện shop toàn cục cố định.
- **Chat:** panel bật bằng Enter, nhập/gửi/đóng rõ ràng; vùng nhận không che vĩnh viễn bản đồ.
- **Match Result:** bảng xếp hạng cuối trận theo thứ tự đã được xác nhận.

## Điều hướng

Phím di chuyển/đóng/xác nhận và hành vi focus cần được kiểm tra trên terminal thực. B là túi; Enter mở chat theo yêu cầu. Cách gửi chat khi Enter đồng thời mở panel cần phân biệt theo focus (Enter mở khi đang ở Battlefield, Enter gửi trong ô nhập chat). Bộ phím di chuyển nhân vật, tương tác, dùng vũ khí và đóng panel là quyết định cần xác nhận/thiết kế ở Phase 1.
