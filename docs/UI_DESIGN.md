# Thiết kế TUI

## Nguyên tắc

- Linux Terminal, C và `ncursesw`; bố cục Battlefield co giãn theo terminal, hỗ trợ Unicode và có fallback ký tự ASCII.
- Màu dịu trên nền tối; tên hoặc nhãn đi kèm màu để không phụ thuộc riêng vào màu sắc.
- Phase 1 chỉ là UI mock. Sau này UI sẽ nhận state và gửi intent qua lớp network; client không tự xác thực luật chơi.

## Phạm vi Phase 1

Chỉ triển khai Battlefield chạy được cùng các popup mock cần để thử giao diện: Quiz, Inventory, Shop và Chat. Main Menu, Login, Lobby, Team Selection, Instructions và Match Result vẫn là thiết kế tương lai, không thuộc prototype Battlefield hiện tại.

## Battlefield

- Header trên cùng có tên Conquest, mã trận, thời gian và đội. Không có thanh menu điều hướng trên đầu.
- Map nằm bên trái, khoảng 68–70% chiều rộng khi terminal đủ rộng. Nó có đúng sáu mỏ M1–M6, ba lâu đài C1–C3, đường đá, cây thông, núi, cỏ, đá và hiệp sĩ người chơi.
- Castle, knight, mine và địa hình là PNG RGBA Pixel Art tự tạo. Dùng chung sprite castle và đổi cờ/áo choàng theo màu đội. Backend chính Sixel ghép sprite vào framebuffer RGB theo pixel thật (sprite giữ pixel gốc, chỉ phóng hệ số nguyên) và gửi một ảnh Sixel; fallback Half Block vẽ qua ncursesw bằng `▀` (mỗi ô một pixel ngang, hai nửa pixel dọc, blit 1:1 theo LOD). Kích thước lâu đài chỉ bị giới hạn khi vùng sprite thật sự gần mỏ cả theo chiều ngang lẫn chiều dọc; player token được vẽ cạnh địa điểm khi hai sprite có nguy cơ chồng lên nhau.
- Sixel: nền `#08181C`, palette chính xác của ảnh; cảnh vật không đè đường lát/site/mép ảnh. Half Block: map dùng palette 27 màu ghi vào ô xterm 16–42 (khôi phục khi thoát), fallback 256 màu gần nhất; nền xanh đen `#061216`. Sprite vẽ theo nhiều kích thước gốc và blit 1:1, không scale. Chi tiết: `GRAPHICS_DESIGN.md`.
- Nhãn địa điểm dùng badge một dòng `[ M1 ]`/`[ C1 ]`, giúp không đè lên sprite khi map co ở terminal 80×24. Nhãn đang focus chuyển vàng và đậm; player có bốn góc sáng dịu làm điểm chọn. Kích thước sprite giảm theo map; ở 160×48 dùng chi tiết đầy đủ hơn. Mock player bắt đầu trên đường giữa bản đồ tại `(32,16)`.
- Leaderboard luôn ở góc trên bên phải map. Terminal hẹp dùng các cột rút gọn để vẫn thấy thứ hạng và tài nguyên.
- Panel Castle/Mine chỉ hiện khi người chơi đứng chính xác tại địa điểm. Panel lâu đài hiển thị chủ, DEF, vật phẩm và phím F mở Shop; panel mỏ có phím Q mở Quiz.
- Inventory mở/đóng bằng B, Chat mở bằng Enter và đóng/gửi bằng Enter hoặc đóng bằng Esc. Nhập chat không chặn vòng render. Popup dùng chung một khung, và Shop/Quiz chỉ mở đúng ngữ cảnh.
- Match Log là thanh ngang phía dưới map; taskbar cuối màn hình chứa phím điều khiển. Không lặp menu ở phần trên.

## Đánh giá renderer terminal

- **ncursesw Half Block + PNG + libpng:** fallback khi terminal không có Sixel. Cảnh nằm trong virtual screen nên resize, xóa và vẽ lại cùng chu kỳ với các panel.
- **True RGB qua `init_extended_color`:** đã thử trên ncurses. API này sửa các slot màu palette của phiên terminal; ứng dụng không dùng để tránh để lại palette bị đổi sau khi thoát.
- **256 Colors:** được dùng cho UI và Pixel Art, với fallback xuống bảng màu nhỏ hơn.
- **Chafa:** tiện xem ảnh trong terminal nhưng sinh một luồng ký tự ANSI riêng; không cung cấp pixel canvas để ghép các node và nhân vật động cùng ncurses.
- **Sixel (backend chính, 2026-12-07):** Windows Terminal 1.25.3131.0 đã kiểm chứng bằng ảnh chụp cửa sổ thật. Bộ mã hóa tự viết, vẽ ngay sau `refresh()`; popup bị loại khỏi ảnh và tô NBSP để terminal xóa ảnh dưới các ô; chỉ gửi lại khi trạng thái hiển thị đổi. Phát hiện bằng DA1 + `CSI 16 t`; `--renderer=sixel|halfblock` để ép. Ghi chú gốc về hạn chế ([ghi chú Microsoft Terminal 1.22](https://github.com/microsoft/terminal/discussions/17809)).
- **Kitty Graphics:** không dùng trong môi trường hiện tại. Windows Terminal hỗ trợ Kitty Keyboard Protocol, đây là giao thức bàn phím khác với Kitty Graphics; yêu cầu hỗ trợ đồ họa vẫn có trên tracker Microsoft Terminal ([issue đồ họa](https://github.com/microsoft/terminal/issues/8389)).
- Chất lượng phụ thuộc font và tỷ lệ ô terminal. 80×24 ưu tiên thấy đủ các địa điểm; 160×48 gần tỷ lệ tham chiếu hơn.

## Màn hình còn lại (thiết kế, chưa triển khai)

- **Main Menu/Login/Lobby/Team Selection:** form/list có focus rõ và lỗi nhập liệu nằm tại vùng thao tác.
- **Instructions:** hướng dẫn điều khiển và quy tắc đã được xác nhận trước khi vào trận.
- **Quiz:** câu hỏi, lựa chọn, trạng thái gửi và phản hồi server; không tự xác định kết quả.
- **Inventory/Shop:** mở theo ngữ cảnh, nêu giá và phản hồi server; không ghim shop cố định.
- **Chat:** panel bật bằng Enter, gửi/đóng rõ ràng và không che bản đồ vĩnh viễn.
- **Match Result:** xếp hạng theo thứ tự luật cuối cùng được xác nhận.

## Điều khiển mock

WASD hoặc phím mũi tên di chuyển; `Q` mở Quiz khi đang ở mỏ; `F` mở Shop khi đang ở lâu đài; `B` mở Inventory; `Enter` mở Chat, gửi khi đang nhập; `Esc` đóng popup hoặc thoát Battlefield khi popup đã đóng. Các thao tác chỉ đổi UI/mock state, không quyết định nghiệp vụ game.
