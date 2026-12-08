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

- **Main Menu (nickname)/Lobby/Team Selection:** form/list có focus rõ và lỗi nhập liệu nằm tại vùng thao tác.
- **Instructions:** hướng dẫn điều khiển và quy tắc đã được xác nhận trước khi vào trận.
- **Quiz:** câu hỏi, lựa chọn, trạng thái gửi và phản hồi server; không tự xác định kết quả.
- **Inventory/Shop:** mở theo ngữ cảnh, nêu giá và phản hồi server; không ghim shop cố định.
- **Chat:** panel bật bằng Enter, gửi/đóng rõ ràng và không che bản đồ vĩnh viễn.
- **Match Result:** xếp hạng theo thứ tự luật cuối cùng được xác nhận.

## Điều khiển mock

WASD hoặc phím mũi tên di chuyển; `Q` mở Quiz khi đang ở mỏ; `F` mở Shop khi đang ở lâu đài; `B` mở Inventory; `Enter` mở Chat, gửi khi đang nhập; `Esc` đóng popup hoặc thoát Battlefield khi popup đã đóng. Các thao tác chỉ đổi UI/mock state, không quyết định nghiệp vụ game.

## Phase 3: client thật nối server (`ui_client.c`)

`make term` → `build/cq_term [--host IPv4] [--port N] [--renderer=…] [--debug]`. **`make ui-demo` giữ nguyên là bản mock độc lập, không dùng mạng**; hai chương trình phân biệt rõ: thanh đầu của client thật có chữ `REAL CLIENT server <host>:<port>` và `User: <tên>`, còn demo giữ header mock ("Match #003").

**Màn hình:** Main Menu (ô Player Name, PLAY GAME, Game Instructions, Quit, tranh lâu đài ASCII, trạng thái kết nối/lỗi; không còn Login/Register/mật khẩu), Lobby (bảng phòng thật: ID, tên, chủ phòng, người/sức chứa, Waiting / In Game; server đẩy cập nhật), Create Room, Waiting Room (thành viên, đội, Ready, dấu `*` chủ phòng; chỉ **chủ phòng** thấy `[Enter] START MATCH`), Team Selection (đội, số chỗ n/3, tên thành viên), Game Instructions, Battlefield.

**Phím:** mũi tên/Enter/Esc; Menu `W/S`; Lobby `C` tạo, `R` làm mới, `Esc/L` đăng xuất; Phòng `T` đội, `R` Ready, `Enter` start, `L/Esc` rời; Đội `1–3` vào, `0/X` bỏ đội; Battlefield như mock, `Esc` rời trận (đóng kết nối, về Menu).

**Không chặn:** vòng lặp `poll` stdin + socket (50 ms); `connect` non-blocking; mỗi yêu cầu có hạn chót `REQ_TIMEOUT_MS` = 10 s ("The server did not answer in time"); PING giữ kết nối mỗi 15 s (server idle timeout 60 s); server đóng/chết → về Main Menu với thông báo `Disconnected: …`, không treo. Trạng thái "đang kết nối / đang đăng nhập …" hiện ở dòng trạng thái; lỗi màu đỏ, thành công màu xanh.

**Battlefield thật:** vào khi nhận `MATCH_STARTED` + `MATCH_BOOTSTRAP`; header hiển thị **Match #id, Player, Team do server cung cấp**; vị trí bắt đầu lấy từ bootstrap. Bảng xếp hạng/lâu đài/mỏ vẫn là dữ liệu mock (chưa có engine, Phase 4); dòng nhật ký nêu rõ. Sprite và renderer (Sixel/Half Block) **không đổi** ngoài: header có thể nhận chuỗi do server cấp (`UIState.real`), thêm `ui_init_colors`/`ui_reset_graphics` để các màn hình khác dùng chung màu và buộc vẽ lại ảnh Sixel khi quay lại Battlefield.

## Phase 4: Battlefield dùng dữ liệu server

`UIState.game` (kiểu `UIGame`, `ui.h`) trỏ tới bản dữ liệu mà `ui_client.c` dựng từ `client_model` mỗi khung hình; **NULL trong `make ui-demo`** nên bản mock không đổi (header vẫn "Match #003"). Renderer chỉ đọc `UIGame`, không có luật.

- **Hiển thị thật:** vị trí mọi người chơi (hiệp sĩ mang màu đội, người khác vẽ cạnh mỏ nếu trùng ô); header Match #id / Player / Team và đồng hồ còn lại HH:MM:SS; Leaderboard 3 đội (G I S W thật, thứ tự `gp_rank`); panel mỏ có 3 dòng `[1] Gỗ / [2] Đá / [3] Sắt` kèm sản lượng và "đã có quyền / chưa có quyền" của đội mình; Match Log một dòng (sự kiện server mới nhất, đến mỏ, kết quả trả lời, kết thúc); lâu đài luôn trung lập.
- **Quiz:** `Q` khi đứng ở mỏ → cửa sổ chọn loại (`1/2/3`) → `INTERACT_REQUEST` → cửa sổ câu hỏi tiếng Việt (UTF-8, tự xuống dòng theo code point, 4 phương án A–D) → `A–D` hoặc `1–4` → kết quả ghi vào Match Log. `Esc` đóng; khi cửa sổ mở thì không di chuyển được.
- **Chưa triển khai (không đổi state, popup ghi rõ):** Shop (`F` chỉ mở ở lâu đài), Inventory (`B`: chỉ hiện tài nguyên đội thật, "Vật phẩm: chưa triển khai"), Chat (`Enter`), chiếm lâu đài/vàng/phòng thủ/combat (panel lâu đài ghi "chưa triển khai (Phase 5)").
- **Không chặn:** mỗi lần chỉ một `MOVE_REQUEST` và một yêu cầu quiz chờ phản hồi (hạn chót 3 s / 5 s); bước bị server từ chối (tường, cooldown) im lặng, các lỗi khác hiện ở Match Log bằng tiếng Việt.
- **Đồ họa:** sprite/layout/phím giữ nguyên Phase 1; Sixel và Half Block cùng đọc `UIGame` (`hires.c` và `renderer.c`); khóa "ảnh Sixel đã gửi" gồm `gen` (băm vị trí/đội/kết nối + trạng thái cửa sổ). Đường Sixel chưa được thử trên Windows Terminal thật trong Phase 4 (xem `STATUS.md`).

## Phase 5: Castle & Combat trên client thật

- **Bản đồ:** cờ/mái lâu đài theo chủ (đỏ/xanh/tím, trung lập xám); tường phòng thủ vẽ trước cổng, màu và độ dày theo loại (Fence < Wood < Stone < Legend), cả Sixel (`hires.c`) và Half Block (`renderer.c`); nhãn `C1 Đội 2 DEF 1000`; vị trí người chơi do server báo. Khóa Sixel `gen` băm chủ/phòng thủ nên ảnh không cũ.
- **Panel lâu đài** (khi đứng ở C1–C3): chủ, DEF + loại, vàng/chu kỳ, và *chỉ* các hành động hợp lệ: `[F]` Shop, `[B]` Kho, `[E]` xây (đội chủ chưa có phòng thủ), `[X]` phá bỏ (đội chủ có phòng thủ), `[T]` tấn công (lâu đài địch có phòng thủ), `[Q]` quiz chiếm (không còn phòng thủ).
- **Shop** (`F`, chỉ ở lâu đài): 7 vật phẩm với tên/loại/giá/DEF-ATK/số lượng đang có/đủ-thiếu theo tài nguyên đội; `1–7` mua, `+` đổi 1/5/10. Tất cả từ `ITEM_CATALOG` của server; không trừ tiền cục bộ (số liệu cập nhật khi server phản hồi).
- **Kho** (`B`): số lượng thật của đội; `1–7` chọn, `Enter` dùng theo ngữ cảnh (công trình → xây, vũ khí → tấn công). **Quiz lâu đài** dùng lại cửa sổ quiz (câu khó, UTF-8). **Match Log:** thông báo kết quả/lỗi bằng tiếng Việt; dòng sản lượng mỗi tick không đè thông báo; lịch sử 8 dòng trong client model.
- **Kết quả trận:** cửa sổ "KẾT QUẢ TRẬN ĐẤU" với hạng, số lâu đài, vàng/sắt/đá/gỗ; `Esc` rời trận.


## Phase 6: UI nhiều người
`Enter` trên Battlefield mở **CHAT ĐỘI** (popup trung tâm, 8 dòng gần nhất, ô nhập UTF-8; mọi phím là chữ nên không di chuyển nhân vật; `Enter` gửi, `Esc` đóng). Tin mới khi popup đóng hiện ở Match Log. Popup quiz chiếm lâu đài tự đóng khi lâu đài đổi trạng thái. Thông báo `RATE_LIMITED`/`INVALID_INPUT` hiển thị tiếng Việt. Smoke test: `tools/ui_multiplayer_smoke.sh` (3 client tmux Half Block; Sixel không được kiểm tra).

## Chọn renderer (cq_term và ui_demo dùng chung `backend_detect()`)
`--renderer=auto` (mặc định): hỏi terminal bằng DA1/XTWINOPS, dùng Sixel nếu báo hỗ trợ, nếu không dùng Half Block. `--renderer=halfblock` (hoặc `half-block`) ép Half Block. `--renderer=sixel` ép Sixel; nếu không dùng được thì thoát mã 2 với lý do, không lùi âm thầm. `--debug` in `backend=… cell=… DA1=…` ở dòng cuối màn hình. Không dùng `--renderer=halfblock` khi muốn xem đồ họa Sixel.

## Di chuyển, vùng tương tác và --debug
Bản đồ logic duy nhất: `src/common/game_map.c` (`gm_sites`, `gm_site_near`, `GE_INTERACT_RADIUS`); `locations[]` của UI trùng toạ độ (kiểm trong `test_game`). `current_location()` của UI gọi đúng `gm_site_near` nên Contextual Panel, nhãn nổi bật và phím Q dùng cùng quy tắc với server; ra khỏi vùng panel tự về trạng thái thường. Di chuyển: một `MOVE_REQUEST` đang chờ tại một thời điểm; phím nhấn trong lúc chờ chỉ giữ **hướng mới nhất** và được gửi ngay khi bước trước đã được server xác nhận (đã đáp xuống ô đích) và hết cooldown — giữ phím không mất bước vì cooldown, nhả phím không còn bước tồn đọng, chat/quiz hủy hàng đợi. `--debug` thêm dòng cuối: `backend=sixel | player=(12,8) | v=<phiên bản> | nearest=C1 | distance=1 | interact=yes | move=ok(12,8) | act=quiz-data`.
