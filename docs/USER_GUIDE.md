# Hướng dẫn sử dụng Conquest

Các phím dưới đây lấy từ `src/client/ui_client.c`. Client thật là `build/cq_term`; `build/ui_demo` là bản mock ngoại tuyến.

## 1. Khởi động server
```sh
make server term
build/cq_server --port 5555                       # cấu hình CHÍNH THỨC: trận 4 giờ, tick 30 s
```
Mặc định server chỉ nghe `127.0.0.1`. Để máy khác trong LAN kết nối: `--bind 0.0.0.0` (và mở firewall cho port). Cấu hình **demo nhanh** (không phải luật chính thức): `--tick-ms 2000 --match-ms 1200000` (tick 2 s, trận 20 phút). Dừng server bằng Ctrl-C hoặc SIGTERM.

## 2. Khởi động client
```sh
build/cq_term --host 127.0.0.1 --port 5555 [--renderer=auto|sixel|halfblock] [--debug]
```
Mở mỗi người chơi một terminal. `auto` dùng Sixel nếu terminal hỗ trợ, nếu không dùng Half Block. Cần terminal UTF-8, tối thiểu khoảng 100×30 để hình đẹp.

## 3. Vào game bằng nickname
Main Menu: gõ **Player Name** (3–20 ký tự, có thể dùng tiếng Việt có dấu), `Enter` hoặc chọn **PLAY GAME** để vào Lobby; `↑/↓` chọn **Game Instructions**/**Quit**. Tên đang có người dùng bị từ chối (`NAME_ALREADY_IN_USE`) và bạn ở lại màn hình nhập tên. Không có mật khẩu: **tên chỉ là tên hiển thị, danh tính không được xác minh**, và chưa có TLS — chỉ dùng trên localhost/LAN tin cậy.

## 4. Phòng
Lobby: `C` tạo phòng (nhập tên, `Enter`), `↑/↓` chọn phòng + `Enter` tham gia, `R` làm mới, `L`/`Esc` đăng xuất.

## 5. Chọn đội
Trong phòng: `T` mở chọn đội; `1/2/3` vào đội tương ứng (tối đa 3 người/đội), `0` hoặc `X` rời đội, `Esc` quay lại.

## 6. Ready và bắt đầu
Trong phòng: `R` bật/tắt Ready; **chủ phòng** nhấn `Enter` (hoặc `G`) để bắt đầu khi đủ điều kiện (server sẽ báo lý do nếu chưa đủ). `L`/`Esc` rời phòng.

## 7. Di chuyển
Battlefield: `W A S D` hoặc phím mũi tên, mỗi phím một ô. Server quyết định ô có hợp lệ; nếu bị từ chối sẽ có thông báo ở Match Log.

## 8–9. Câu đố và khai thác
Đi tới **gần** mỏ **M1–M6** (trong 4 ô; địa điểm được làm nổi bật và thanh Match Log báo "Đã đến gần …"), nhấn `Q`, chọn loại tài nguyên `1` Gỗ / `2` Đá / `3` Sắt, rồi trả lời `A–D` (hoặc `1–4`). Đúng → đội nhận **quyền khai thác** loại đó ở mỏ đó; mỗi tick (30 s ở cấu hình chính thức) đội nhận +30 gỗ / +15 đá / +5 sắt cho mỗi quyền. Sai → không phạt, câu hỏi đổi. Di chuyển khi đang có câu đố sẽ hủy phiên.

## 10–11. Shop và Inventory
Đứng ở lâu đài (C1–C3): `F` mở Shop; `1–7` mua vật phẩm tương ứng; `+` đổi số lượng 1/5/10; `Esc` đóng. `B` mở/đóng Kho (kho **chung theo đội**): `1–7` chọn vật phẩm, `Enter` dùng ngay (xây nếu là công trình, tấn công nếu là vũ khí). Bảng giá lấy từ server (đúng 7 vật phẩm: Fence, Wood Wall, Stone Wall, Legend Wall, Ballista, Catapult, Cannon).

## 12. Chiếm lâu đài
Đứng ở lâu đài trung lập hoặc của đội khác **không còn phòng thủ**, nhấn `Q` và trả lời câu đố khó. Đúng → đổi chủ, câu hỏi thay đổi, đội chủ nhận +5 vàng mỗi tick.

## 13. Xây phòng thủ
Đứng ở lâu đài **của đội mình**, mở Kho (`B`), chọn công trình (`1–4`), nhấn `E` (hoặc `Enter`). Mỗi lâu đài chỉ một công trình; `X` phá bỏ công trình của mình (không hoàn lại).

## 14. Tấn công
Đứng ở lâu đài **đội khác đang có phòng thủ**, mở Kho, chọn vũ khí (`5–7`), nhấn `T` (hoặc `Enter`). Phá được khi ATK ≥ DEF. Vũ khí dùng một lần (kể cả khi không phá được — chính sách demo). Sau khi phá, đội tấn công cần trả lời câu đố để chiếm.

## 15. Chat đội
`Enter` mở **CHAT ĐỘI**: gõ (hỗ trợ tiếng Việt), `Enter` gửi, `Esc` đóng. Chỉ đồng đội thấy; tối đa 200 byte, 5 tin/10 s; khi cửa sổ đóng, tin mới hiện ở Match Log. Phím di chuyển không hoạt động khi đang gõ chat.

## 16. Bảng xếp hạng
Panel LEADERBOARD luôn hiện: lâu đài, vàng, sắt, đá, gỗ của cả 3 đội. `B` mở thông tin đội/kho. Xếp hạng: vàng → sắt → đá → gỗ (tiêu chí cuối còn chờ xác nhận), hòa hoàn toàn thì đội số nhỏ hơn.

## 17. Kết thúc và thoát
Hết giờ: popup **KẾT QUẢ TRẬN ĐẤU**. `Esc` rời trận (đóng kết nối). `Esc` giữa trận cũng rời trận.

## Bảng phím nhanh
| Màn hình | Phím |
| --- | --- |
| Menu | `↑↓/ws`, `Enter`, `Esc` thoát |
| Lobby | `C` tạo, `Enter` vào, `R` làm mới, `L` đăng xuất |
| Phòng | `T` đội, `R` Ready, `Enter`/`G` bắt đầu (host), `L` rời |
| Chọn đội | `1 2 3`, `0/X` rời đội |
| Battlefield | `WASD`/mũi tên đi, `Q` câu đố, `F` Shop, `B` Kho, `E` xây, `T` tấn công, `X` phá bỏ, `Enter` chat, `Esc` đóng/rời |
| Shop | `1–7` mua, `+` số lượng |
| Kho | `1–7` chọn, `Enter` dùng, `B` đóng |

## Lỗi kết nối và giới hạn
- Mất kết nối: client báo lỗi và quay về menu; **chưa có reconnect** — nhập lại nickname để vào lại Lobby (trận đang chạy không cho vào lại; tên được giữ cho đến khi kết nối cũ được giải phóng). Người rời giữa trận bị đánh dấu offline, kho/tài nguyên đội giữ nguyên, trận tiếp tục.
- Lệnh bị từ chối (sai vị trí, thiếu tài nguyên, trận kết thúc…) hiển thị tiếng Việt ở Match Log, kết nối không bị đóng.
- Server đóng kết nối nếu gửi dữ liệu sai giao thức hoặc đọc quá chậm.
- Giới hạn: không TLS, không xác thực; tạo phiên tối đa 40 lần/phút/IP; một phòng tối đa 9 người; Sixel chưa kiểm tra trên Windows Terminal thật.

**Gần địa điểm nào thì Q tương tác với địa điểm đó:** mỏ → bảng chọn tài nguyên rồi câu đố; lâu đài trung lập hoặc của đối phương không phòng thủ → câu đố chiếm thành; lâu đài đối phương còn phòng thủ → báo cần phá phòng thủ trước (`T`); lâu đài của đội mình → báo thuộc đội bạn. Ngoài vùng: "Hãy đến gần một mỏ hoặc lâu đài để tương tác." Giữ phím di chuyển liên tục được; khi đang chat hoặc trả lời câu đố, phím không di chuyển nhân vật. Chạy với `--debug` để thấy dòng chẩn đoán `backend=… | player=(x,y) | nearest=… | distance=… | interact=yes/no`.
