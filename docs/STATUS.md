# Trạng thái dự án

## Hiện tại

- **Phase:** 2 — Network Core (đang triển khai; xem mục "Phase 2" bên dưới). Phase 1 đã được người dùng nghiệm thu giao diện và có Git checkpoint.
- **Phase 1:** Battlefield Terminal UI Prototype.
- **Trạng thái:** Đã có renderer **Sixel pixel thật** (framebuffer RGB → Sixel) làm backend chính, Half Block giữ làm fallback. Đã kiểm chứng bằng ảnh chụp cửa sổ Windows Terminal 1.25 thật (xem mục "Final Graphics Refinement" bên dưới). Chờ người dùng nghiệm thu giao diện.
- **Mã nguồn game/network:** Chưa có. UI dùng mock data, không kết nối server.
- **Git:** Phase 0 checkpoint là `f2d9d2f`. Phase 1 chưa commit theo yêu cầu.

## Phase 0

Đã phân tích yêu cầu, ghi các luật còn mở và đề xuất kiến trúc Client–Server, giao thức, UI và roadmap trong `docs/`. `AGENTS.md` và `CLAUDE.md` cùng tham chiếu tài liệu chung.

## Phase 1 đã triển khai

- Battlefield TUI giữ các module `renderer`, `components`, `input`, `state` và `mock_data`; module `graphics` bổ sung nạp PNG, canvas pixel, scale, clipping, recolor theo đội và vẽ bằng ncursesw Half Block.
- Sprite Pixel Art tự tạo ở `assets/sprites/`: lâu đài 3 tháp, hiệp sĩ, mỏ, cây thông, núi, cỏ và đá. `tools/generate_assets.py` tạo lại sprite; `tools/ansi_capture_to_png.py` đổi ANSI capture của pseudo-terminal thành ảnh xem trước.
- Bản đồ có đúng 6 mỏ, 3 lâu đài, đường đá dạng ô rời, địa hình, nhãn địa điểm và hiệp sĩ người chơi. Tọa độ các địa điểm và bước di chuyển giữ nguyên; mock player bắt đầu ở nút giao trung tâm `(32,16)`.
- Đã sửa phép chọn kích thước lâu đài: trước đây chỉ xét khoảng cách ngang tới mọi mỏ, làm C2/C3 co còn 6×5 pixel dù mỏ gần nhất cách xa theo chiều dọc. Renderer nay giới hạn kích thước theo khoảng cách hai chiều; ba lâu đài rõ hơn ở 160×48. Khi player tới node, renderer đặt sprite cạnh node và chỉ vẽ dấu chọn ở bốn góc.
- Leaderboard luôn nằm bên phải. Panel địa điểm chỉ hiện khi người chơi đứng đúng tọa độ địa điểm. B, Enter, Q và F mở Inventory, Chat, Quiz và Shop theo ngữ cảnh. Shop dùng F để không trùng S đi xuống.
- (Đã được thay bằng Sixel làm backend chính, xem "Final Graphics Refinement".) Half Block dùng Unicode làm fallback; palette 27 màu được ghi vào ô xterm 16–42 và khôi phục khi thoát (fallback: màu 256 gần nhất, rồi ASCII). Nền map `#061216`. Đây là UI mock, không phải game/network.

## Final Graphics Refinement (2026-12-07)

**Nguyên nhân còn thấy khối pixel lớn**
- `make ui-demo` đang **lỗi biên dịch** (`-Werror`: `"\x1b7"` bị đọc thành hex `0x1b7`; chuỗi kết thúc `"\x1b\\x1b"` sai; `snprintf` có thể cắt). `build/ui_demo` còn lại là bản Half Block cũ, nên mọi chỉnh sửa Sixel trước đó chưa từng chạy.
- Half Block chỉ có 1 pixel nghệ thuật cho mỗi cột ô × nửa dòng ô: ở 160×48 canvas bản đồ là 101×70 pixel, một pixel ≈ 10×10 px màn hình. Sprite tinh chỉnh thế nào cũng thành khối lớn; đây là giới hạn của backend, không phải của asset.

**Giải pháp và backend**
- Backend chạy mặc định: **`sixel`** (tự phát hiện bằng DA1 có thuộc tính 4 và `CSI 16 t` lấy cỡ ô; `--renderer=halfblock|sixel` hoặc `CONQUEST_RENDERER` để ép). Không phát hiện được thì dùng `halfblock`.
- `hires.c` ghép Battlefield vào framebuffer RGB theo pixel thật (nền, đường lát cobblestone, bóng, sprite với hệ số nguyên ×1–×4, nhãn bitmap); `sixel.c` mã hóa Sixel (palette chính xác ≤255 màu, RLE, nền trong suốt) và ghi tại ô của Battlefield. ncurses vẫn giữ HUD, panel, popup, input.
- Mã hóa Sixel tự viết trong dự án: **không cần `libsixel-dev`**. `libsixel-bin` (đã cài) chỉ dùng để giải mã ngoại tuyến khi kiểm thử.
- Cache: ảnh chỉ gửi lại khi vị trí người chơi, popup, kích thước hoặc vùng Battlefield đổi (khung hình đo được 7–18 ms).
- Sửa lỗi build; sửa popup không đục dưới Sixel (ô trống–sang–trống không được ncurses ghi nên WT giữ ảnh cũ → nay popup tô NBSP để buộc ghi); cây/núi/cỏ không còn đè lên đường lát hoặc bị cắt ở mép ảnh.
- `--debug` hiển thị `backend=… cell=… DA1=… 16t=… frame=…ms fb=… scale=… castle=… mine=… knight=…`.
- Công cụ kiểm thử mới: `tools/sixel_probe.py` (pty giả lập Sixel, lưu luồng DCS để giải mã ngoại tuyến), `tools/pty_drive.py` (chạy ui_demo **bên trong terminal thật** và chèn phím theo lịch).

**Số đo thực**
| Môi trường | Framebuffer | Scale | Castle / Mine / Knight (sprite gốc) |
| --- | --- | --- | --- |
| WT 1500×850 | 740×396 | ×2 | 56×48 / 32×27 / 16×20 |
| WT 1700×900 | 850×438 | ×3 | 38×33 / 24×20 / 13×16 |
| pty 160×48 (cell 10×20) | 1010×696 | ×3 | 56×48 / 32×27 / 16×20 |
- Windows Terminal 1.25.3131.0 trả lời DA1 có Sixel và `CSI 16 t` = 10×20 (đơn vị DIP). Ảnh Sixel được WT phóng theo DPI (≈1,2× trên máy này), nên pixel nghệ thuật không luôn là số nguyên tuyệt đối trên màn hình.

**Đã kiểm chứng trên Windows Terminal thật** (ảnh chụp cửa sổ bằng `PrintWindow`, không phải ANSI/tmux): hiển thị Sixel, di chuyển tới C1 và M1 (panel Castle/Mine đúng), popup Shop/Quiz/Chat đục và đóng sạch không để lại ảnh cũ, resize 1000×640 (thông báo "too small", ảnh cũ bị xóa) và 1500/1700 px (vẽ lại đúng tỷ lệ), Esc thoát exit code 0. Ảnh: `build/screenshots/wt-sixel-*.png`.
**Đã kiểm chứng bằng pty/tmux (không dùng làm bằng chứng hiển thị):** luồng Sixel giải mã đúng kích thước ở 160×48/100×30/80×24, không có byte thừa; fallback Half Block (`--renderer=halfblock`): đi tới C1, mở/đóng Chat, thoát rc=0.
**Chưa kiểm chứng:** bàn phím chữ (WASD, Q, F, B) trên Windows Terminal thật. Bộ gõ tiếng Việt Telex trên máy này biến `ww`/`aa`/`dd` thành `ư`/`â`/`đ`, nên test tự động dùng mũi tên/Enter và chữ qua pty; hãy chuyển bộ gõ sang tiếng Anh hoặc dùng mũi tên khi thử. Các thay đổi hình ảnh cần người dùng đối chiếu với ảnh tham chiếu (tôi không có ảnh tham chiếu trong repo).

**Giới hạn còn lại**
- Popup vẫn căn giữa toàn màn hình nên có thể che mép panel bên phải (bố cục popup cũ, giữ nguyên theo yêu cầu).
- Cửa sổ nhỏ chọn LOD nhỏ hơn (castle 38×33 ở 850 px) → bớt chi tiết; 80×24 vẫn là giới hạn cứng.
- Không hỗ trợ Sixel (terminal khác, SSH không chuyển tiếp…) rơi về Half Block, chất lượng như cũ.
- Phase 1 **chưa commit**; chưa sang Phase 2 cho tới khi người dùng xác nhận giao diện.

## Bàn giao Codex → Claude (2026-12-07)

- **Codex đã làm (giữ nguyên):** module `graphics`/`renderer`/`components`/`input`/`state`/`mock_data`, tích hợp ncursesw Half Block, luồng input/popup, tool `ansi_capture_to_png.py`, tài liệu Phase 1. Chưa commit (đúng yêu cầu).
- **Claude đã làm tiếp:** tìm nguyên nhân vỡ hạt (xem `GRAPHICS_DESIGN.md`), viết lại `tools/generate_assets.py` sinh sprite theo nhiều kích thước gốc, `graphics.c` (SpriteSet/LOD, `sprite_pick`, ghi lại palette 27 ô và khôi phục khi thoát), viết lại `board()` trong `renderer.c` (không scale sprite, `fit_sites`, cảnh vật theo mật độ), bắt SIGINT/SIGTERM để thoát sạch, cập nhật converter capture áp palette ứng dụng.
- **Không đổi:** UI/UX, phím, tọa độ địa điểm, mock data, Makefile.

### Kiểm thử sau sửa (WSL Ubuntu, tmux, TERM=xterm-256color, UTF-8)

- `make ui-demo` pass với `-Wall -Wextra -Wpedantic -Werror`.
- Đi tới đủ M1–M6, C1–C3: panel đúng loại, notice đúng; Q mở Quiz ở mỏ, F mở Shop ở lâu đài; B mở Inventory; Enter nhập và gửi chat; Leaderboard luôn hiển thị.
- Resize 160×48 → 100×30 → 80×24 → 160×48: tiến trình tiếp tục vẽ, đủ BATTLEFIELD và LEADERBOARD.
- Thoát bằng Esc, rc=0; pty xác nhận chương trình gửi OSC 4 khi chạy và `ESC ] 104` + rmcup khi thoát; với `CONQUEST_NO_PALETTE=1` fallback 256 màu chạy không lỗi.
- Ảnh: `build/conquest-wide-preview.png`, `conquest-100x30-preview.png`, `conquest-80x24-preview.png`, `conquest-c1-context-preview.png`, `conquest-m1-quiz-preview.png`.

### Còn lại

- Người dùng xem trên Windows Terminal thật (font/tỷ lệ ô có thể khác ảnh tmux) và xác nhận thẩm mỹ.
- 80×24: bản đồ chỉ ~44×22 pixel; dùng LOD nhỏ nhất, nhãn có thể chạm sprite. Đây là giới hạn độ phân giải, không phải lỗi scale.
- Sau khi người dùng xác nhận: commit Phase 1, rồi mới sang Phase 2. Chưa commit.

## Kiểm thử Phase 1 (bản Codex, trước khi sửa renderer)

- WSL Ubuntu 26.04, GCC, ncursesw, libpng; `make ui-demo` thành công với `-Wall -Wextra -Wpedantic -Werror`.
- Chạy trong tmux pseudo-terminal ở 160×48, 100×30 và 80×24. Resize qua ba kích cỡ không làm dừng tiến trình; ở 80×24 bản đồ được scale gọn và cả 9 nhãn vẫn thấy được. Ảnh rộng, panel C1 và bản gọn được tạo lại từ phiên chạy cuối.
- Di chuyển lần lượt tới M1–M6 và C1–C3; panel hiển thị đúng loại địa điểm, mã, chủ sở hữu/phòng thủ tại lâu đài, thao tác quiz tại mỏ.
- Ở bản build cuối, đã đi qua cả M1–M6 và C1–C3 trong pseudo-terminal, kiểm tra thông báo đến điểm; panel C1/M1 hiển thị đúng ngữ cảnh. Đã mở Shop ở C1, Quiz ở M1, Inventory bằng B và Chat bằng Enter; chat nhập không chặn vòng render, Enter gửi mock text, Esc đóng popup.
- Đã thoát bằng Esc khi không còn popup; tiến trình kết thúc qua `endwin()` và pseudo-terminal hoạt động tiếp. Đặt thời gian nhận ESC là 60 ms (`set_escdelay(60)`) để ESC đóng popup nhanh nhưng vẫn nhận chuỗi phím mũi tên.
- Chạy với `LC_ALL=C` xác nhận fallback ASCII (`#`/`.`) khi `wcwidth(▀)` không hợp lệ. Đã test phím mũi tên và WASD; các tọa độ di chuyển và tương tác không đổi.
- Ảnh capture UI rộng: `../build/conquest-wide-preview.png`; panel C1: `../build/conquest-c1-context-preview.png`; resize nhỏ: `../build/conquest-80x24-preview.png`. Đây là ảnh dựng từ ANSI màu của UI chạy thật trong tmux, không phải ảnh tĩnh thay giao diện.

## Lựa chọn renderer và giới hạn

> Cập nhật 2026-12-07: các đoạn bên dưới ghi lại quyết định cũ (Half Block). Hiện Sixel là backend chính; xem "Final Graphics Refinement" và `GRAPHICS_DESIGN.md`.

- Windows Terminal 1.25.3131.0 + WSL Ubuntu có 256 màu; `ncursesw` wide-character và `wcwidth()` nhận `▀` là một ô. Đã thử `init_extended_color`; API này đổi slot palette dùng chung của terminal, nên app dùng ánh xạ 256 màu để không để lại thay đổi màu sau khi thoát.
- Đã thử Chafa 1.18.1 xuất ANSI symbols và `img2sixel` 1.10.5 mã hóa sprite. Windows Terminal hỗ trợ Sixel, nhưng luồng Sixel nằm ngoài virtual screen của ncurses; app giữ Half Block để map, nhân vật, refresh và resize nằm cùng một canvas. Kitty Graphics khác với Kitty Keyboard Protocol và không được tích hợp trong phiên bản terminal đang dùng.
- Hình phụ thuộc font, tỷ lệ ô và số màu của terminal; 80×24 phải scale sprite nhỏ hơn mức tham chiếu 160×48. Windows Terminal thật có thể khác ảnh tmux capture.
- Chưa hoàn tất Phase 1 cho tới khi người dùng xem và xác nhận. Không chuyển Phase 2 hoặc commit khi chưa có xác nhận.
