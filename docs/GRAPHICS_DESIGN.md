# Thiết kế đồ họa Battlefield (Phase 1)

## Backend chính: Sixel (cập nhật 2026-12-07)

Windows Terminal 1.25 hiển thị Sixel và trả lời được DA1 (thuộc tính 4) và `CSI 16 t`. Vì vậy Battlefield được vẽ bằng ảnh pixel thật:

1. `backend_detect()` (trước `initscr`) gửi `ESC[c ESC[16t`, đọc thuộc tính Sixel và cỡ ô. Không phản hồi cỡ ô thì dùng 10×20, đúng lưới Sixel của WT.
2. `render_ui()` để ncurses vẽ khung, HUD, panel, popup; vùng trong của Battlefield là các ô trống.
3. `hires_render()` ghép framebuffer RGB (`W = cột × cell_w`, `H = hàng × cell_h`, cắt về bội số 6): nền, đường lát, bóng, cảnh vật, sprite, người chơi, nhãn. Sprite giữ pixel gốc, chỉ phóng bằng **hệ số nguyên** `P = clamp((W+150)/330, 1, 4)`; chọn LOD lớn nhất không làm lâu đài đè mỏ.
4. `sixel_present()` mã hóa DCS Sixel (`P2=1` nền trong suốt, palette chính xác ≤255 màu, RLE) và ghi tại góc ô của Battlefield. Vùng popup được loại khỏi ảnh; popup tô NBSP để WT xóa ảnh dưới các ô đó.
5. Cache: khóa băm gồm kích thước, vị trí người chơi, trạng thái popup và hình chữ nhật Battlefield; không đổi thì không gửi lại.

Phụ thuộc: không cần `libsixel-dev` (bộ mã hóa tự viết, ~100 dòng). `libsixel-bin` chỉ để giải mã ngoại tuyến (`sixel2png`). Chẩn đoán: `./build/ui_demo --debug`. Ép backend: `--renderer=sixel|halfblock` hoặc `CONQUEST_RENDERER`.

### Giới hạn của Sixel trong Windows Terminal

- Ảnh không nằm trong virtual screen của ncurses: WT chỉ xóa ảnh ở ô mà ncurses thực sự ghi. Mọi vùng cần che (popup) phải ghi lại từng ô.
- 1 pixel Sixel = 1 DIP; WT phóng theo DPI (≈1,2× ở máy kiểm thử).
- Nhận diện bằng DA1: tmux 3.x cũng tự báo Sixel nên có thể chọn Sixel trong tmux; dùng `--renderer=halfblock` nếu terminal ngoài không hiển thị được.

## Backend fallback: Half Block

ncursesw + Unicode Half Block (`▀`, fg = pixel trên, bg = pixel dưới) trên một `PixelCanvas` indexed 27 màu. Palette được ghi lại thành màu RGB chính xác vào các ô xterm 16–42 (`init_extended_color`, OSC 4) khi terminal cho phép; khi thoát gửi `ESC ] 104 BEL` để khôi phục. Nếu không thể (`can_change_color()` sai, hoặc đặt `CONQUEST_NO_PALETTE=1`) renderer dùng màu xterm 256 gần nhất; nếu `wcwidth(▀)!=1` dùng ký tự ASCII `#`/`.`.

### Backend đã thử

| Backend | Kết quả |
| --- | --- |
| Sixel (`img2sixel`, đánh giá cũ) | Ban đầu không chọn vì luồng Sixel nằm ngoài virtual screen của ncurses. Đã đảo ngược: tự mã hóa, vẽ sau `refresh()`, che popup bằng vùng loại trừ + NBSP, cache theo khóa; kiểm chứng trên WT 1.25 thật. **Nay là backend chính.** |
| Kitty Graphics | Windows Terminal không hỗ trợ. Không chọn. |
| Chafa | Xuất ANSI riêng, không cho phép ghép node/nhân vật/popup trên cùng canvas. Dùng để đối chiếu. |
| Half Block + TrueColor (`xterm-direct`) | Ubuntu WSL mặc định không có terminfo `xterm-direct`; cần `ncurses-term`. Không dùng. |
| **Half Block + palette ghi lại (256)** | **Chọn.** Màu chính xác, nền xanh đen `#061216`, một canvas duy nhất. |
| Half Block + 256 nearest | Fallback. Nền bị ánh xạ về xám `#121212`. |

## Nguyên nhân bản cũ bị vỡ hạt

1. Sprite 48×40 bị nearest-neighbor thu còn ~21 px rộng (lâu đài), 5×7 px (hiệp sĩ): mất chi tiết do aliasing.
2. Nền map `#061216` bị ánh xạ về xám 256 màu.
3. Kích thước lâu đài bị giới hạn toàn cục bởi cặp C2↔M3 nên cả ba lâu đài co về 6–14 px.
4. Viền OUTLINE `#182025` gần trùng màu nền nên thân tháp hẹp trông như khối đen.

## Giải pháp

- Sprite vẽ ở nhiều kích thước gốc (LOD) bằng `tools/generate_assets.py`, đặt tên `<kind>-<variant>-<width>.png`. Renderer chỉ chọn LOD lớn nhất vừa khung (`sprite_pick`) và blit 1:1, không scale.
- Lâu đài/mỏ: `fit_sites()` chọn LOD lớn nhất để không lâu đài nào đè mỏ nào (tất cả lâu đài cùng cỡ cho cân đối).
- Khối đá viền xám `STONE_DARK`; mái, cờ, khiên, áo choàng dùng màu đội và đổi theo chủ lâu đài (đỏ/xanh/tím/trung lập).
- Cảnh vật (cây, núi, cỏ, đá) tự giảm theo `iw` (≥90 đầy đủ, ≥55 chỉ cây, nhỏ hơn thì bỏ) và bị bỏ qua nếu chạm bounding box của một địa điểm.
- Thứ tự vẽ: nền → đường → cảnh vật → địa điểm → hiệp sĩ + khung góc.
- Ở <100 cột, leaderboard hẹp lại còn 30 cột để bản đồ rộng hơn.

## Kiểm chứng

Xem `docs/STATUS.md`. Ảnh tham chiếu: `build/conquest-*-preview.png` (dựng từ ANSI capture của tmux, đã áp palette ứng dụng). Hình trên Windows Terminal thật phụ thuộc font/tỷ lệ ô và cần người dùng nghiệm thu.
