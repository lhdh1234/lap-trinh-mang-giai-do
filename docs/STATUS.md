# Trạng thái dự án

## Hiện tại

- **Mới nhất — Guest Session & Simplified Player Entry:** đã cài đặt và kiểm thử, **chờ nghiệm thu** (mục ngay dưới). Không commit/push. Phase 3–8 vẫn **chưa được người dùng nghiệm thu**.
- **Phase:** 8 — Final Delivery: **đã chuẩn bị bàn giao, chờ nghiệm thu cuối** (mục "Phase 8" ngay dưới; nhánh `phase8-delivery`, chưa commit; chưa tạo tag `v1.0.0`, chưa push). Phase 7 lưu ở commit WIP `04c0581` (`checkpoint/phase7-unaccepted`). Phase 3–7 **chưa được người dùng nghiệm thu chính thức**.
- (trước đó) Phase 7 — Testing & Optimization: **đã chạy, chờ nghiệm thu** (mục "Phase 7" ngay dưới; nhánh `phase7-testing`, chưa commit). Phase 8 chưa bắt đầu. Phase 6 được lưu ở commit WIP `e56d6c1` (nhánh `checkpoint/phase6-unaccepted`, chưa nghiệm thu).
- (trước đó) Phase 6 — Multiplayer Synchronization: **đã cài đặt và kiểm thử, chờ nghiệm thu** (mục "Phase 6" ngay dưới; nhánh `phase6-multiplayer`, **chưa commit**). Phase 7 chưa bắt đầu. Phase 3/4/5 vẫn **chưa được nghiệm thu**; Sixel trên Windows Terminal thật **chưa kiểm tra**.
- (trước đó) Phase 5 — Castle & Combat: **đã cài đặt và kiểm thử, chờ nghiệm thu** (mục "Phase 5" ngay dưới). Phase 6 chưa bắt đầu. Phase 4 (Game Engine) vẫn chờ nghiệm thu như trước.
- **Checkpoint Git:** Phase 3 + Phase 4 (chưa nghiệm thu) được lưu ở commit `92c6005` trên nhánh `checkpoint/phase3-4-unaccepted`; nhánh làm việc hiện tại `phase5-castle-combat`. Mã Phase 5 **chưa commit** (chờ nghiệm thu).
- **Checkpoint Phase 3:** đã cài đặt và kiểm thử (mục "Phase 3" bên dưới) nhưng **chưa commit** vì còn một tiêu chí nghiệm thu chưa được xác nhận: **Sixel trên Windows Terminal thật** (người dùng chưa xác nhận). Khi có xác nhận: cập nhật mục này + `ROADMAP.md`, rồi commit `Complete Phase 3: Authentication, lobby and match handoff`. Mã Phase 3 và Phase 4 hiện cùng nằm trong working tree; khi tách commit cần chọn file/hunk cẩn thận (Phase 4 sửa chung `protocol.*`, `server.h`, `worker.c`, `match.c`, `client_model.*`, `ui.h`, `renderer.c`, `hires.c`, `ui_client.c`, `Makefile`).
- **Phase 2:** Network Core đã nghiệm thu, commit `7291aea`. **Phase 1:** Battlefield UI nghiệm thu, commit `105c2b5`.
- **Git:** mã Phase 3 và Phase 4 **chưa commit** (chờ nghiệm thu); `.vscode/` không được commit.
- **Client thật** (`make term`) chơi được vòng khai thác; `make ui-demo` vẫn là mock độc lập.

## Movement & Interaction Bug Fix (2026-12-08)
- **Nguyên nhân Q không mở câu hỏi:** server (`game_interact`, `castle_here`) và client (`current_location`) chỉ chấp nhận đứng **đúng một ô** (`gm_site_at`), trong khi sprite mỏ/lâu đài chiếm nhiều ô lưới và nhân vật còn được vẽ lệch sang cạnh địa điểm khi chồng lên sprite — người chơi thấy mình đã chạm địa điểm nhưng cách ô logic vài ô nên Q báo "hãy đứng đúng ô". Không phải lỗi toạ độ render: toạ độ logic của server, `locations[]` (UI) và vị trí vẽ khớp nhau (kiểm trong `test_game`), mọi ô trong bản đồ đi được.
- **Nguyên nhân lỗi di chuyển:** client chỉ cho một `MOVE_REQUEST` đang chờ và **bỏ** mọi phím nhấn trong lúc chờ; bước bị từ chối vì cooldown 25 ms của server cũng bị bỏ im lặng ⇒ giữ phím/nhấn nhanh mất bước.
- **Sửa:** (1) vùng tương tác `GE_INTERACT_RADIUS = 4` (Chebyshev) ở `game_config.h`, hàm dùng chung `gm_site_near`/`gm_site_nearest` ở `game_map.c`; server xác thực và client gợi ý bằng cùng hàm; địa điểm gần nhất thắng; áp dụng cho Q, Shop, xây/phá, tấn công (chính sách ghi ở `REQUIREMENTS.md`, không đổi giá/sản lượng/ATK/DEF). (2) Hàng đợi hướng: giữ hướng mới nhất, gửi khi bước trước đã được server xác nhận và đã đáp xuống ô đích, tôn trọng cooldown, thử lại hướng bị từ chối, hủy khi mở chat/quiz. (3) Q ngoài vùng: "Hãy đến gần một mỏ hoặc lâu đài để tương tác."; thông báo "Đã đến gần …". (4) `--debug` thêm dòng `backend | player | v | nearest | distance | interact | move | act`.
- **Tệp/hàm:** `game_config.h`, `game_map.c/.h` (`gm_site_near`, `gm_site_nearest`), `game.c` (`game_interact`, `castle_here`), `state.c` (`current_location`), `ui_client.c` (`game_update`, `key_battle`, `err_vi`), `renderer.c` (dòng debug), `ui.h` (`UIState.dbg`), `Makefile` (liên kết `game_map.c` cho `ui_demo` và `test-hires`), `tests/test_game.c` (`test_interaction_zone`), `tools/ui_interact_smoke.py`, `tools/ui_interact_sixel.py`. Không đổi renderer/đồ họa Sixel, Guest Session, Lobby, Network Core.
- **Kiểm thử bằng client thật:** `tools/ui_interact_smoke.py` (tmux + `--debug`, đọc `player=(x,y)` do server xác nhận, cooldown mặc định 25 ms): 4 hướng bằng WASD **và** phím mũi tên; tới đủ **9** địa điểm ở rìa vùng (khoảng cách 4); Q mở bảng chọn tài nguyên tại cả **6 mỏ**, mở câu đố cho cả 3 tài nguyên (Gỗ/Đá/Sắt) có đủ A–D, trả lời và báo kết quả; Q tại cả **3 lâu đài trung lập** mở câu đố chiếm thành; Q ngoài vùng báo gợi ý và không mở gì; phím di chuyển trong quiz và gõ `wasd` trong chat không làm nhân vật di chuyển; giữ phím (45 lần lặp) đi 42 ô ổn định, nhả phím không giật; resize giữ vị trí. `tools/ui_interact_sixel.py` (pty giả lập terminal Sixel): auto chọn Sixel, mỗi bước phát ảnh mới, Q ở khoảng cách 4 mở bảng, ở 5 thì chỉ báo gợi ý, đứng yên không phát ảnh. 87 kiểm tra tmux + 8 kiểm tra Sixel đều đạt.
- **Hồi quy:** `make all` sạch; `make test-all` EXIT=0 (network 165+379, names 48, lobby 229, game **7774** (thêm `test_interaction_zone`), combat 368+120, multiplayer 248, security 56, hires 49); `ui_smoke`, `ui_multiplayer_smoke` (PASS), `ui_game_smoke`, `ui_combat_smoke` (PASS), `ui_disconnect`, `stress-game` đạt.
- **Chưa kiểm tra/giới hạn:** Q tại lâu đài **đối phương có/không phòng thủ** và **của đội mình** chỉ được kiểm bằng `test_combat`/`test_combat_net`/`ui_combat_smoke` (engine + client thật), chưa có kịch bản tmux riêng mới trong script tương tác (cần hai người chơi và chiếm thành). Chất lượng ảnh Sixel và cảm giác giữ phím trên Windows Terminal thật **cần người dùng xác minh trực tiếp**.

## Graphics Regression & UI Bug Fix (2026-12-08)
- **Nguyên nhân gốc đồ họa "khối pixel lớn":** không phải regression mã. `sixel.c` không đổi từ commit Phase 1; `cq_term` gọi `backend_detect()` giống `ui_demo`. Các cửa sổ client mà phiên làm việc đã mở cho người dùng bị **ép `--renderer=halfblock`** (lệnh chạy của chính tôi), nên luôn vẽ Half Block. Chạy mặc định (`auto`) trên terminal báo DA1 có Sixel sẽ dùng Sixel.
- **Kiểm chứng backend thật (pty giả lập terminal trả lời DA1/16t, không phải ảnh tmux):** `auto` → `backend=sixel cell=10x20 DA1=sixel 16t=reported`; `sixel` → như trên; `halfblock` → half-block, 0 DCS; `auto` với terminal không có Sixel → half-block. Trong Battlefield thật (`cq_term` + server): vào trận phát 2 ảnh Sixel (DCS), 3 lần di chuyển phát 6 DCS (vẽ lại khi vị trí đổi), đứng yên 2 s phát 0, resize phát lại 2. Khóa vẽ lại đã băm cả vị trí người chơi, chủ/phòng thủ lâu đài (Phase 5/6) — không đổi.
- **Sửa:** `--renderer=half-block` (đúng như usage) trước đây rơi vào auto → giờ nhận; `--renderer=sixel` ép buộc mà không dùng được (không phải terminal / không đọc được thuộc tính) giờ **báo lỗi rõ và thoát mã 2**, không lùi âm thầm (`backend_detect()` trả `int`; `sixel.c/.h`, `ui_client.c`, `main.c`).
- **Leaderboard** (`renderer.c`): cột `Rank | Team | Castles | Gold | Iron | Stone | Wood`, độ rộng cột tính từ số chữ số lớn nhất và độ rộng panel (3 mức: tiêu đề đầy đủ / viết tắt `C G I S W` / panel rất hẹp 80x24); tiêu đề và giá trị dùng chung bảng độ rộng nên thẳng hàng; số lâu đài là cột riêng (không còn ghép `C0` vào tên đội); giữ màu từng đội. Kiểm tra bằng capture tmux ở 160x44, 120x36, 100x30, 80x24 (chỉ để kiểm căn cột, **không** là bằng chứng chất lượng Sixel).
- **Multiplayer display:** Battlefield chỉ vẽ người chơi `connected` từ snapshot (không ghost sau khi rời), người của mình có khung chọn vàng, người khác theo màu đội; Match Log hiện thêm `Players: N/9` (số người đang kết nối thật).
- **Kiểm thử:** build sạch `-Werror`; `test-hires` 49, `test-multiplayer` 248, `ui_smoke`, `ui_multiplayer_smoke` (PASS, 3 client, `Players: 3/9`), `ui_game_smoke`, `ui_combat_smoke` đều đạt. **Chưa kiểm tra trên Windows Terminal thật** — người dùng chạy `wsl` + `build/cq_term --port 5555` (không thêm `--renderer=`), thêm `--debug` để thấy dòng `backend=sixel`.

## Guest Session & Simplified Player Entry (2026-12-08)
- **Luồng mới:** Main Menu → gõ nickname → PLAY GAME → Lobby → phòng/đội/Ready → Battlefield. Client chỉ đổi màn hình khi server xác nhận (`GUEST_JOINED`); lỗi (`NAME_ALREADY_IN_USE`, `INVALID_INPUT`, `RATE_LIMITED`) giữ người chơi ở Main Menu. Nickname được giữ lại trong ô tên khi quay về menu.
- **Server:** Player ID do server cấp `(thế hệ Lobby << 20) | bộ đếm`; danh tính theo kết nối; một kết nối một phiên; nickname 3–20 ký tự Unicode (BMP, tiếng Việt), trim, không điều khiển/ANSI/bidi/zero-width, trùng không phân biệt hoa/thường bị từ chối (không tự thêm hậu tố). Giới hạn tạo phiên 40/phút/IP (`--join-limit`, `--join-window-ms`). Registry nickname liên tiến trình: Lobby giữ tên (kể cả ghost session của người đang ở trận), Supervisor giữ `MemberRec` và gửi `IPC_MEMBER_SYNC` cho Lobby mới; tên giải phóng khi ngắt kết nối/hết trận/Match Worker chết. Chi tiết: `LOBBY_DESIGN.md` §2.
- **Giao thức:** `CQ_VERSION` 1 → 2; `REGISTER/LOGIN/LOGOUT/AUTH_OK` → `GUEST_JOIN/GUEST_LEAVE/GUEST_JOINED` (type 8 để trống); mã lỗi `NO_SESSION`, `ALREADY_JOINED`, `NAME_ALREADY_IN_USE`. Framing/InBuf/OutQ/writev/backpressure/dedup không đổi.
- **Đã gỡ:** `accounts.c/.h`, `tests/test_accounts.c`, `tools/fetch_deps.sh`, SQLite, libsodium/Argon2id, các tham số `--db/--pwhash-fast/--auth-*/--register-limit`, màn hình Login/Register. File DB cũ (nếu có) **không bị xóa**, chỉ không còn được đọc. Dependency còn lại: `build-essential`, `libncurses-dev`, `libpng-dev` (+ `tmux` tùy chọn).
- **Sửa lỗi phát hiện khi làm:** bộ đệm 1024 byte của snapshot/bootstrap/room-state có thể không đủ cho 9 người với tên 60 byte (packer trả 0 ⇒ client bị ngắt "send queue overflow") → nâng lên 2048 (`match.c`, `lobby.c`). Test mới `try_name` từng trả sớm khi tên chưa được giải phóng (flake dưới ASan/TSan) → thêm `wait_name_free`. `test_protocol` mã hóa cứng version 1 → dùng `CQ_VERSION`.
- **Kiểm thử (WSL Ubuntu, GCC `-Werror`):** `make clean && make all` sạch. `test-network` 165+379 (thêm ca "client v1 → UNSUPPORTED_VERSION"), `test-names` 48 (chính sách tên/UTF-8), `test-lobby` 229 (thêm: join/leave, tên không hợp lệ, trùng/hoa-thường/trim, 6 kết nối cùng tên → đúng 1 thắng, giới hạn tạo phiên, tên được giữ trong trận, giữ qua Lobby bị kill -9, giải phóng khi Match Worker bị kill -9 + không zombie, không rò fd), `test-game` 6974+131, `test-combat` 368+120, `test-multiplayer` 248, `test-security` 56 (tên injection/điều khiển bị từ chối, ALREADY_JOINED), `test-hires` 49 — 0 lỗi. ASan: network/lobby/security/multiplayer/game/combat sạch; TSan: network/lobby/multiplayer sạch. `make stress-game`: 0 lỗi/mất lệnh/rớt kết nối/zombie. Smoke tmux (Half Block): `ui_smoke`, `ui_multiplayer_smoke` (PASS), `ui_game_smoke`, `ui_combat_smoke` (PASS), `ui_disconnect` — đều chạy với luồng nickname mới. Lưu ý: chạy hai bộ `make test-*` song song làm test_multiplayer rớt (tranh CPU/cổng) — chạy tuần tự thì sạch.
- **Giới hạn:** danh tính **không được xác minh** (ai cũng dùng được tên còn trống, có thể mạo danh người đã rời); **không TLS**; không reconnect vào trận đang chạy; giới hạn theo IP gom người dùng sau NAT; Sixel trên Windows Terminal thật **chưa kiểm tra** (smoke chỉ Half Block qua tmux). `--dev-user` (nút Test start) vẫn tắt mặc định.
- **Tài liệu đã cập nhật:** REQUIREMENTS (điểm 7: lịch sử Phase 3 + hiện hành), PROTOCOL, LOBBY_DESIGN §2–3, NETWORK_DESIGN, ARCHITECTURE, UI_DESIGN, MULTIPLAYER_DESIGN, ROADMAP, README, USER_GUIDE, TECHNICAL_OVERVIEW, PROJECT_REPORT, DEMO_GUIDE, DEFENSE_QA, TRACEABILITY. **Chưa dựng lại** `dist/conquest-v1.0.0-src.zip` (ZIP cũ còn chứa bản có mật khẩu).
- **Git:** không commit, không push; checkpoint WIP cũ giữ nguyên. Khi người dùng nghiệm thu: commit `Simplify player entry with guest sessions`.

## Phase 8 — Final Delivery (2026-12-08)
- **Tài liệu mới:** `USER_GUIDE.md`, `TECHNICAL_OVERVIEW.md` (kiến trúc, 12 kỹ thuật mạng + file/hàm, sơ đồ Mermaid), `PROJECT_REPORT.md` (không có thông tin sinh viên/giảng viên/trường — chưa được cung cấp), `DEMO_GUIDE.md`, `DEFENSE_QA.md` (30 câu), `TRACEABILITY.md`; README có mục hướng dẫn nhanh + troubleshooting.
- **Thay đổi mã:** không đổi mã server/client/UI/gameplay. Chỉ: xóa dòng debug trong `tests/net_harness.h`, thêm `make test-all`, `.gitignore` (`.vscode/`, `*.zip`, `/dist/`).
- **Kiểm thử cuối:** `make clean && make all` sạch (không warning, `-Werror`); `make test-all` EXIT=0 (network 163, lobby 130+35+204, game, combat 120, multiplayer 248, security 62, hires 49 — 0 lỗi); `tools/ui_multiplayer_smoke.sh` PASS ở cây nguồn và ở **bản giải nén từ ZIP** (sau `tools/fetch_deps.sh`); `build/ui_demo` build được. Không chạy lại sanitizer/stress vì mã sản phẩm không đổi từ Phase 6/7.
- **Source release:** `dist/conquest-v1.0.0-src.zip` (199 file: mã, header, Makefile, assets + ngân hàng 100 câu, tests, tools, tài liệu; không có `build/`, `data/`, `.deps/`, `.vscode/`, DB, log). Bản giải nén từ ZIP build và chạy smoke được. ZIP bị `.gitignore` bỏ qua (không commit).
- **Chưa đạt / cần xác nhận:** xem cuối `TRACEABILITY.md` — luật mở #1–#12 (chính sách demo), Sixel trên Windows Terminal thật, chưa chạy thật trận 4 giờ, không TLS, không reconnect, Phase 3–7 chưa nghiệm thu.

## Phase 7 — Testing & Optimization (2026-12-08)
- **Không có thay đổi mã server/client**: chỉ thêm `tests/test_security.c` + target `make test-security[-asan]`. Vì mã sản phẩm không đổi từ lúc chạy Phase 6, **tái sử dụng** bằng chứng Phase 6 (test-multiplayer/game/combat/lobby/network, ASan/TSan, test-hires, stress gameplay 9/45/99 client — không đo lại vì không có dấu hiệu nghẽn).
- **Bảo mật (mới, 62 check, 0 lỗi, cũng sạch với server ASan+UBSan):** magic/version/type sai và length 2 GiB → server đóng kết nối, không cấp phát; lệnh lobby/game khi chưa đăng nhập → lỗi hoặc đóng, không tác dụng; SQL injection (`' OR '1'='1`, `; DROP TABLE`) ở tên/mật khẩu/tên phòng: bảng còn nguyên, đăng nhập giả không thành công (tất cả truy vấn dùng prepared statement; `sqlite3_exec` chỉ chạy schema cố định); tên có ESC/xuống dòng/tab/bidi/rỗng bị từ chối, tên phòng có ESC/xuống dòng bị từ chối; chat ANSI/điều khiển bị từ chối (Phase 6); fuzz ~5000 frame ngẫu nhiên đủ 51 loại message ở 3 trạng thái (chưa đăng nhập / lobby / trong trận): server và Match Worker không crash, không zombie, trận của người khác chạy tới hết, SIGTERM thoát 0; phân quyền: mua/xây/phá/tấn công ngoài lâu đài, tham số ngoài miền, nhảy ra ngoài bản đồ, trả lời không có phiên, lệnh lobby trong trận → bị từ chối.
- **E2E gameplay:** `test_full_loop` (đăng nhập, phòng, đội, di chuyển, quiz, khai thác, Shop, kho, phòng thủ, tấn công, chiếm, vàng, xếp hạng) + `test-multiplayer` (chat, 9 người) + UI smoke `ui_combat_smoke.sh` (2 client) và `ui_multiplayer_smoke.sh` (3 client) đều PASS (chạy lại ngày này). Half Block đã kiểm; **Sixel chỉ qua test ảnh (`test-hires`), chưa kiểm tra trên Windows Terminal thật**.
- **Đối chiếu REQUIREMENTS:** các yêu cầu đã nêu đều có triển khai; luật mở (#1–#12) vẫn dùng chính sách demo đã ghi, **chưa được xác nhận**. Đồng "bằng" gỗ trong xếp hạng và reconnect vẫn mở.
- **Lỗi phát hiện ở Phase 7:** không có lỗi sản phẩm mới. Hạn chế đã biết: không có TLS (mật khẩu rõ trên mạng); `--register-limit` mặc định 20/IP/phút; số liệu hiệu năng chỉ loopback ≤ 99 client; chưa thử tải dài hạn nhiều giờ.

## Phase 6 — Multiplayer Synchronization (2026-12-08)
Thiết kế: [`MULTIPLAYER_DESIGN.md`](MULTIPLAYER_DESIGN.md). Giao thức: type 49–51 (`PROTOCOL.md`).
- **Đã làm:** phiên bản công khai `pub` + phát hiện thiếu/cũ + resync (1/s) + snapshot áp dụng nguyên tử; Team Chat (cùng đội, UTF-8, ≤200 byte, 5 tin/10 s, không ký tự điều khiển, lịch sử client 30, không lưu, đóng sau khi hết trận); popup quiz tự đóng khi lâu đài đổi; UI chat (Enter); `--register-limit` cho test tải; công cụ đo gameplay `make stress-game`.
- **Kiểm thử (WSL, 2026-12-08):** `make test-multiplayer` 248 check, 0 lỗi (cũng sạch dưới ASan+UBSan và với server TSan): chat đúng phạm vi đội/trận, 10 loại nội dung bị từ chối, rate limit, chat đóng sau hết trận; 9 người 3 đội đi đồng thời (p50 10 ms, p95 11 ms, p99 12 ms) với trạng thái công khai giống hệt trên 9 client, 0 lệch phiên bản; khai thác + chiếm lâu đài; resync sau khi cố ý làm hỏng mô hình client; ngắt kết nối giữa trận; kết quả cuối giống nhau, đúng một lần; hai/ba đội cùng đáp đúng một lâu đài qua pipeline: đúng một đội thắng; ~2500 lệnh dồn dập quanh hạn trận: không lệnh nào đổi trạng thái sau khi kết thúc; client không đọc socket không làm chậm 5 client còn lại (p95 ≤ 1 ms).
- **Hồi quy sau thay đổi:** `test-game` 131, `test-combat` 120, `test-lobby` 204, `test-network` 163 check, 0 lỗi. ASan `test-asan` 163, `test-combat-asan` 120, TSan `test-combat-tsan` 120 check, 0 lỗi; `test-hires` xem báo cáo cuối.
- **Stress gameplay** (`make stress-game`, loopback WSL, 12 s/mức, mỗi client ~10 lệnh/s, tick 1 s; số liệu một lần chạy, không phải cam kết):

| Client | Trận | Lệnh/s | Độ trễ lệnh p50/p95/p99 | Phát tán p50/p95/p99 | CPU server | RSS server | Lỗi/mất | Zombie |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 9 | 1 | 90 | 1/1/1 ms | 1/1/1 ms | 0,4% | 8 MiB | 0 | 0 |
| 45 | 5 | 450 | 1/1/2 ms | 1/1/2 ms | 1,2% | 15 MiB | 0 | 0 |
| 99 | 11 | 990 | 2/3/3 ms | 2/3/3 ms | 2,7% | 27 MiB | 0 | 0 |

  fd supervisor không đổi trước/sau tải (12→12, 21→21) và sau khi một nửa client rời đột ngột vẫn 0 zombie; tắt server thoát mã 0. Đây là loopback cùng máy, không đại diện mạng thật.
- **UI:** `tools/ui_multiplayer_smoke.sh` (3 client tmux Half Block, 2 đội): PASS — chat đến đồng đội, không đến đội khác, gõ `w/a/s/d` trong chat không di chuyển nhân vật, màn kết quả hiện. `make ui-demo` vẫn build độc lập. **Sixel chưa kiểm tra trên terminal thật.**
- **Giới hạn:** chưa reconnect; chat không lưu/không có kênh khác; số đo chỉ loopback, tối đa 99 client; server hiện không in số đo CPU/RSS tự động (công cụ đọc `/proc`).

## Phase 5 — Castle & Combat (2026-12-08)

Thiết kế: `COMBAT_DESIGN.md`. Giao thức: `PROTOCOL.md` ("Phase 5"). Chính sách demo: `REQUIREMENTS.md` ("Quyết định tạm thời Phase 5").

**Đã làm (5.1–5.10):** trạng thái lâu đài (chủ/DEF/phòng thủ/câu hỏi khó/version); quiz chiếm lâu đài (dùng lại 20 câu khó, câu mới khác câu vừa dùng, phiên bị hủy khi state đổi); vàng +5/lâu đài/tick; Item Catalog 7 vật phẩm (nguồn duy nhất, server gửi cho client); Shop nguyên tử; kho chung theo đội; xây/phá bỏ phòng thủ; vũ khí và tấn công (ATK >= DEF); bảng xếp hạng + `MATCH_FINISHED` có số lâu đài; UI thật: lâu đài theo chủ, tường phòng thủ (Sixel + Half Block), panel lâu đài, Shop, Kho, quiz lâu đài, Match Log, màn hình kết quả.

**Kiểm thử (WSL Ubuntu, GCC `-Werror`):**

| Lệnh | Kết quả |
| --- | --- |
| `make test-combat` | `test_combat` 368 + `test_combat_net` 120 (TCP thật, 3 người, 2 trận song song) — 0 lỗi |
| `make test-combat-asan` / `-tsan` | 368 + 120 / 120 — 0 lỗi, không cảnh báo |
| `make test-game` / `-asan` / `-tsan` (Phase 4, hồi quy) | 6974 + 131 / 6974 + 131 / 131 — 0 lỗi |
| `make test-lobby` / `-asan` / `-tsan` (Phase 3) | 130 + 35 + 204 — 0 lỗi |
| `make test-network` / `test-asan` / `test-tsan` (Phase 2) | 379 + 7 + 163 — 0 lỗi |
| `make test-hires` (ASan/UBSan, ảnh Sixel ngoài màn hình) | 49 — 0 lỗi; ảnh đổi theo chủ/loại phòng thủ |
| `tools/ui_combat_smoke.sh` (2 client tmux, Half Block) | chiếm C1/C2, Shop, Kho, xây, thấy tường ở client kia, bị chặn quiz, màn kết quả — PASSED |
| `make all`, `make ui-demo` | sạch, `ui-demo` vẫn mock độc lập |

**Lỗi tìm thấy khi làm Phase 5 và đã sửa:** (1) `netclient.c` đóng kết nối khi nhận type mới (danh sách type hợp lệ phía client) → thêm 6 type vào danh sách; (2) dòng sản lượng mỗi tick đè thông báo lỗi/kết quả ở Match Log → tách "dòng tick" khỏi "dòng sự kiện" (`event_log_n`); (3) test dùng `reply_req` trùng id: đã làm rõ khi kiểm tra `DUPLICATE`.

**Chưa xác nhận / giới hạn:** các điểm trong `REQUIREMENTS.md` "Quyết định tạm thời Phase 5" (kho chung đội, mua ở mọi lâu đài, ATK<DEF vẫn tiêu thụ vũ khí, chủ phá bỏ được, không chiếm khi còn DEF) và xếp hạng (#1) vẫn là điểm mở. **Sixel chưa được kiểm tra trên Windows Terminal thật**: chỉ kiểm khung ảnh ngoài màn hình và Half Block qua tmux. Panel hiển thị "+5/30s" theo chu kỳ chuẩn dù server chạy tick rút gọn khi test. Chat/reconnect chưa có (Phase 6). Smoke tmux phải brute-force đáp án quiz qua UI (không có cheat).

## Phase 4 — Review cuối (2026-12-08)

**Ngân hàng câu hỏi (đọc lại cả 100 câu, tự giải lại từng đáp án):** tất cả đáp án đúng; không có hai câu trùng ý; phương án nhiễu hợp lý; không lỗi chính tả. Chỉnh sau review:
1. Câu "chỉ đi lên mà không bao giờ đi xuống" có phương án nhiễu "Khói" (cũng có thể coi là đúng) → thay bằng "Thang máy".
2. Độ khó lệch: Fe/Ampe/2^10 đang ở nhóm *khó* còn các câu đố mẹo (Ông Tư, bắt tay, 3 mèo) ở nhóm *trung bình* → đổi chỗ ba cặp. Vẫn **40 dễ / 40 trung bình / 20 khó = 100**, đáp án A/B/C/D = 25 mỗi chữ; id được đánh lại bằng `tools/build_questions.py` (không ai dùng id cố định ngoài test, test vẫn đạt).
3. Lưu ý trung thực: người rà soát là chính tôi (tác giả), không phải người thứ hai; nên người dùng nên đọc lại file `assets/questions/questions.vi.txt`.

**Engine (đọc `game.c`, `match.c`, đối chiếu test):**
- Xác thực: danh tính từ kết nối; vị trí/ô đích, loại tài nguyên, phiên quiz đều kiểm tại server (`test_server_rejects_cheating`). Hai trận là hai tiến trình, không chia sẻ gì (`test_two_matches_in_parallel`).
- Phiên quiz một lần dùng; sai → câu bị thay nên không dò đáp án bằng cách thử lại. Đáp án/lời giải không có trong payload: thêm `test_quiz_payload_has_no_answer` (100 câu: độ dài `QUIZ_DATA` đúng bằng các trường khai báo, không byte thừa).
- Quyền không cấp trùng (`HAVE_RIGHT`, đồng đội trả lời sau → status 2). Quyền mới **không tính hồi tố**: `pay_tick` chỉ trả quyền có `since_ms <= tick_ms`, và `game_advance` luôn chạy trước khi cấp quyền nên mọi tick đã đến hạn được trả trước; tick đến muộn trả bù đúng từng tick (`test_right_timing_around_tick`, `test_yields_per_tick`).
- Không sinh sau deadline: tick `<= end_ms` mới được trả, `MATCH_FINISHED` một lần nhờ `finish_sent` (kiểm tra thực tế 1,2 s sau kết thúc).
- **Sửa một điểm yếu thiết kế phát hiện khi review:** `--move-cooldown-ms 0` trước đây chỉ có tác dụng khi kèm `--tick-ms`/`--match-ms` (0 bị dùng làm "mặc định"). Nay `ServerConfig` dùng -1 = mặc định, 0 là giá trị hợp lệ.
- Luật demo tập trung ở `game_config.h`; ngoại lệ có ghi chú: quy tắc xếp hạng (`gp_rank`) và vị trí xuất phát (`LB_MOCK_SPAWN_*` trong `lobby_config.h`).

**UI:** nghiệp vụ Phase 4 không dùng state mock (`UIState.game != NULL`; chỉ còn dùng tên/màu đội mock trong `teams[]` để vẽ, lâu đài luôn trung lập). Khóa vẽ lại Sixel gồm `gen` = băm vị trí/đội/kết nối + chế độ cửa sổ quiz + `real`, nên mọi thay đổi trong ảnh (người chơi đi/vào/ra, popup đổi cỡ) đều buộc gửi lại ảnh; số liệu/tài nguyên là văn bản ncurses nên không cần. **Chưa kiểm tra bằng Windows Terminal thật.** Yêu cầu review bị cắt ở mục 3 ("Kiểm tra việc invalidate…"); tôi hiểu là invalidate ảnh Sixel như trên.

Kết quả chạy lại sau review: `test-game` 6974 + 131, `test-game-asan` 6974 + 131, `test-game-tsan` 131, `test-lobby` 130 + 35 + 204, `make all` sạch — 0 lỗi.

## Phase 4 — Game Engine (2026-12-08)

Thiết kế: `GAME_ENGINE_DESIGN.md`; giao thức: `PROTOCOL.md`; UI: `UI_DESIGN.md`. Chính sách demo cho luật chưa xác nhận: `REQUIREMENTS.md` ("Quyết định tạm thời Phase 4"). Không làm: lâu đài, vàng, mua sắm, phòng thủ, combat, chat, reconnect (Phase 5/6).

| Mục | Trạng thái | Bằng chứng |
| --- | --- | --- |
| 4.1 Game State (người chơi, đội, tài nguyên, 6 mỏ, khung 3 lâu đài, quyền, version, chống tràn số) | Xong | `game.c`; `test_init_and_question_assignment`, `test_overflow_saturates` |
| 4.2 Bản đồ & di chuyển (tọa độ logic tách khỏi render, kiểm tra phía server, broadcast, WASD giữ nguyên) | Xong | `game_map.c`; `test_map`, `test_movement`, `test_server_rejects_cheating`, `test_move_cooldown…` |
| 4.3 Ngân hàng 100 câu (40/40/20, file ngoài mã, server giữ đáp án) | Xong | `assets/questions/questions.vi.txt`, `qbank.c`; `test_question_bank` |
| 4.4 Quiz (phiên gắn người/mỏ/loại/câu, một lần dùng, hủy khi di chuyển/ngắt) | Xong | `test_quiz_sessions`, `test_wrong_answers…`, `test_server_rejects_cheating`, `test_disconnect_in_the_middle_of_a_quiz` |
| 4.5 Quyền khai thác (không cấp trùng) | Xong | `test_rights_limit`, `test_mining_flow_and_finish` |
| 4.6 Sinh tài nguyên (tick CLOCK_MONOTONIC trong poll, tick muộn, đồng hồ giả) | Xong | `worker.c` `next_deadline`; `test_yields_per_tick`, `test_right_timing_around_tick` |
| 4.7 Đồng hồ 4 giờ, `MATCH_FINISHED` một lần, bảng xếp hạng | Xong (xếp hạng là quy tắc tạm thời) | `test_match_timer`, `test_ranking`, `test_mining_flow_and_finish` |
| Giao thức 12 type mới + 6 mã lỗi | Xong | `test_protocol_codecs`; `test_protocol` |
| 4.8 Tích hợp Battlefield (dữ liệu server thay mock; Shop/Inventory/Combat/Castle/Chat ghi "chưa triển khai") | Xong (Half Block kiểm tra bằng tmux; **Sixel chưa thử trên terminal thật**) | `ui_client.c`, `renderer.c`, `hires.c`; `tools/ui_game_smoke.sh` |
| 4.9 Kiểm thử | Xong | bảng dưới |

**Ngân hàng 100 câu:** đúng 100 dòng hợp lệ — 40 `easy`, 40 `medium`, 20 `hard`; đáp án đúng A/B/C/D = 25/25/25/25; 100 id và 100 câu khác nhau; UTF-8 hợp lệ; không có câu CNTT/mạng; câu do tôi soạn và đã rà từng đáp án một lượt (chưa có người ngoài thẩm định; nguồn nội dung vẫn là điểm mở 10).

**Kết quả kiểm thử thực tế** (WSL Ubuntu, GCC `-Wall -Wextra -Wpedantic -Werror`):

| Lệnh | Kết quả |
| --- | --- |
| `make test-game` | `test_game` **6974/6974** check (13 test đơn vị) + `test_match` **131/131** check (7 test tích hợp: snapshot + danh tính, vòng khai thác 2 client thật đến `MATCH_FINISHED`, từ chối gian lận, ngắt kết nối giữa quiz, hai trận song song, cooldown phía server, fd/zombie) — 0 lỗi |
| `make test-game-asan` (ASan + UBSan) | 6974 + **131** check (gồm test fd/zombie), 0 lỗi, không báo leak/UB; fd supervisor 10→10, lobby 9→9 |
| `make test-game-tsan` (server dưới TSan) | **131/131**, không cảnh báo ThreadSanitizer |
| Hồi quy Phase 3: `make test-lobby`, `test-lobby-asan`, `test-lobby-tsan` | 130 + 35 + 204 / 130 + 35 + 204 / 204, 0 lỗi |
| Hồi quy Phase 2: `make test-network`, `test-asan`, `test-tsan` | 379 + 7 + 163 / 379 + 7 + 163 / 7 + 163, 0 lỗi |
| `make all` | sạch (`ui-demo`, `server`, `client`, `stress`, `term`) |
| `make ui-demo` | header mock vẫn "Match #003 / Time 03:17:26 / Team: Team Red", leaderboard mock 45/95/280/620 (kiểm tra bằng tmux) |
| Stress `--mode echo` 20 vòng × 256 B | 10 / 50 / 100 client: 200/200, 1000/1000, 2000/2000 echo đúng, 0 lỗi (chỉ để hồi quy, không phải benchmark) |
| fd / zombie | 5 vòng mở trận → để dở quiz → ngắt hết: supervisor 10→10, lobby 9→9, 0 zombie sau mỗi vòng |
| `tools/ui_game_smoke.sh` (2 `cq_term` Half Block trong tmux, tick 2 s) | A đi tới M1, mở picker và câu hỏi tiếng Việt, trả sai ("Chưa đúng… không bị phạt"), thử tiếp tới khi đúng; panel mỏ hiện "đã có quyền"; gỗ đội A tăng +30/tick, **cả hai màn hình hiện cùng tổng** (690 → 750…); B mở popup Kho: tài nguyên thật + "Vật phẩm: chưa triển khai" |

**Lỗi tìm thấy nhờ test và đã sửa trong Phase 4:**
1. `test_game` treo vô hạn: vòng `walk_to` của chính test lặp mãi khi cooldown mặc định (25 ms) chặn bước đi trên game có đồng hồ giả — đã sửa test (thêm giới hạn vòng lặp và cooldown 0 cho game timer ngắn); engine không sai.
2. Lỗi biên dịch/`-Werror` (thiếu `<stdlib.h>`, `<stdio.h>`, include `game_map.h`, `lobby.c` thiếu trường `next_deadline` khi thêm hook, chuỗi `printf` bị xuống dòng thật khi sinh file bằng script) — đã sửa trước khi chạy.
3. Smoke script gửi phím chữ cái sau khi cửa sổ đã đóng nên A "đi" ngoài mỏ: đã đổi sang phím số trong script (không phải lỗi sản phẩm).

**Giới hạn đã biết / chưa làm:**
- **Sixel chưa được kiểm tra trên Windows Terminal thật** trong phiên này (tmux không có Sixel). Phần Sixel đã đổi: `hires.c` (vẽ hiệp sĩ người khác, lâu đài trung lập) và khóa "ảnh đã gửi" (`gen`); chỉ biên dịch và chạy qua logic chung, chưa xem bằng mắt. Half Block được xem qua tmux, nhưng ảnh chụp tmux không cho thấy sprite (chỉ thấy văn bản) nên vị trí/màu hiệp sĩ người khác chưa được xác nhận bằng mắt — dữ liệu vị trí đã được kiểm bằng test mô hình client.
- Chưa reconnect vào trận: ngắt kết nối giữ vị trí và quyền của đội nhưng người đó không quay lại được (Phase 6). Sau `MATCH_FINISHED` worker chạy tiếp tới khi hết người.
- Không có hình phạt/giới hạn lượt trả lời; không có chọn mỏ độc quyền (điểm mở 2).
- Xếp hạng là quy tắc tạm thời; điểm mở 1, 2, 8, 9, 10, 12 vẫn mở. Câu hỏi do tôi soạn, chưa có người thẩm định.
- Match Log của UI chỉ có 1 dòng (khung Phase 1); model giữ 8 dòng gần nhất.
- Popup quiz căn giữa toàn màn hình (như các popup Phase 1) nên che một phần panel bên phải.
- Không có test tự động cho `ui_client.c`/renderer ngoài hai script tmux; `client_model.c` được test tích hợp đầy đủ.

**Chạy:** `README.md` mục "Game Engine (Phase 4)" (demo 2 người từng bước, timing demo, cách test timer không chờ 4 giờ).

## Phase 3 — Authentication & Lobby (2026-12-07)

Thiết kế: `LOBBY_DESIGN.md`; thông điệp: `PROTOCOL.md`; UI: `UI_DESIGN.md`. Quyết định nghiệp vụ tạm thời (chưa xác nhận): `REQUIREMENTS.md` cuối file.

| Mục | Trạng thái | Bằng chứng |
| --- | --- | --- |
| 3.1 Xác thực (đăng ký/đăng nhập/đăng xuất, SQLite prepared, Argon2id, giới hạn thử, không log mật khẩu) | Xong | `accounts.c`; `test_accounts` (35), `test_register_login_logout`, `test_login_rate_limit`, `test_malformed_requests` |
| 3.2 Session phía server, chính sách đăng nhập trùng, thu hồi khi ngắt | Xong | `lobby.c`; `test_lobby_requires_login`, `…register_login_logout` |
| 3.3 Lobby, danh sách phòng đẩy từ server | Xong | `test_rooms_create_join_leave` (push, không poll) |
| 3.4 Phòng (tạo/vào/rời/xóa khi rỗng/chuyển chủ, kiểm tra tại server, không vượt sức chứa khi vào đồng thời) | Xong | `rooms.c` (130 check); `test_room_full…`, `test_concurrent_join…` (14 JOIN → đúng 9), `test_host_leaves…` |
| 3.5 Đội (tối đa 3, 3 đội demo, cấu hình tập trung, đổi đội xóa Ready) | Xong | `lobby_config.h`; `test_teams_limits_and_ready` (4 người tranh 1 chỗ → 1 thắng) |
| 3.6 Ready + Start (chỉ host, đúng một lần, điều kiện demo) | Xong | `test_start_requires_host_and_conditions` |
| 3.7 Chuyển giao phòng sang Match Worker (SCM_RIGHTS + byte còn lại + ACK + rollback) | Xong | `test_start_match_hands_room…`, `…two_matches…`, `…handoff_loses_and_duplicates_nothing`, `…start_failure_rolls…`, `…member_disconnects_during_start`, `…many_matches_do_not_leak…` |
| 3.8 Terminal UI nối mạng, không chặn | Xong (kiểm tra bằng tmux, 2 client thật) | `ui_client.c`; `tools/ui_smoke.sh`, `tools/ui_disconnect.sh` |
| 3.9 Kiểm thử | Xong | bảng dưới |

**Kết quả kiểm thử thực tế** (WSL Ubuntu, GCC `-Wall -Wextra -Wpedantic -Werror`):

| Lệnh | Kết quả |
| --- | --- |
| `make test-lobby` | `test_rooms` 130/130, `test_accounts` 35/35, `test_lobby` **204/204** (18 test tích hợp: xác thực, phòng, đội, start, chuyển giao, hai trận độc lập, kill -9 worker, lobby crash, shutdown có trận) — 0 lỗi; chạy 3 lần liên tiếp đều đạt |
| `make test-lobby-asan` (ASan + UBSan, server + client + test) | 130 + 35 + 204 check, 0 lỗi, không báo leak |
| `make test-lobby-tsan` (server dưới TSan) | 204/204, không cảnh báo |
| `make test-network` (hồi quy Phase 2, `--mode echo`) | 379 + 7 + 163 check, 0 lỗi |
| `make test-asan` / `make test-tsan` (hồi quy Phase 2) | 379 + 7 + 163 / 7 + 163, 0 lỗi |
| `make all` | build sạch: `ui-demo`, `server`, `client`, `stress`, `term` |
| Stress hồi quy `--mode echo`, 200 vòng × 256 B | 10 / 50 / 100 client: 2000/2000, 10000/10000, 20000/20000 echo đúng, 0 lỗi; p99 0,215 / 0,586 / 1,056 ms; RSS đỉnh 4,6 / 4,7 / 6,7 MB; server thoát mã 0 (một lần chạy mỗi mức, chỉ là chỉ dấu) |
| `tools/ui_smoke.sh` (2 `cq_term` thật trong tmux) | đăng ký → lobby → tạo/vào phòng → chọn đội → Ready → Start → cả hai vào Battlefield, header "Match #1 / Player / Team" đúng từng người |
| `tools/ui_disconnect.sh` | server vắng mặt: "Disconnected: connect failed: Connection refused"; kill -9 server khi đang ở lobby: về Main Menu với "Disconnected: server shutdown"; UI vẫn nhận phím |
| Đo fd (trong `test_lobby`) | sau 6 vòng tạo→bắt đầu→kết thúc trận: lobby 9→9, supervisor 10→10, không zombie; ca ngắt kết nối giữa lúc start: 9→9 và 10→10 |

**Lỗi tìm thấy nhờ test và đã sửa:**
1. *Crash Lobby Worker* (SIGSEGV) ở `JOIN_TEAM/LEAVE_TEAM/READY/NOT_READY`: `finish_room_cmd(…, rooms_x(…, &room), room)` — C không quy định thứ tự đánh giá đối số nên `room` được đọc trước khi hàm gán. Sửa bằng biến trung gian. (Lỗi đúng loại "client hợp lệ làm sập lobby"; được `test_teams…` và ASan bắt.)
2. *Rò bộ nhớ phía client trong test*: `cl_close` bỏ qua giải phóng khi kết nối đã bị server đóng; nay `nc_close` luôn chạy (idempotent).
3. Trong lúc viết lobby: dùng `room` sau khi phòng có thể đã bị xóa (`try_handoff`), ghost session khi ngắt giữa chuyển giao, và các lỗi biên dịch `-Werror` — đã sửa trước khi chạy test tích hợp.
4. Test đo fd ban đầu lấy mốc trước khi server "khởi động nguội" (một fd mở lười của SQLite/RNG) — đã sửa test bằng bước warm-up; dữ liệu vòng lặp cho thấy không có rò rỉ theo trận.

**Giới hạn đã biết / chưa làm** (chi tiết: `LOBBY_DESIGN.md` §9):
- **Không TLS** — mật khẩu đi dạng rõ; chỉ localhost/LAN, tài khoản thử.
- Lobby Worker là điểm đơn; sập thì phòng chưa vào trận mất (tài khoản còn). Đã kiểm thử phục hồi.
- Chưa reconnect vào trận; rời trận = đóng kết nối. Trận chưa có engine: Battlefield thật chỉ là bảng mock + danh tính do server cấp.
- Giới hạn tốc độ theo IP (NAT gom người dùng); danh sách phòng không phân trang.
- **Sixel chưa được thử lại bằng terminal thật trong phiên này** (tmux không hỗ trợ Sixel): đường vẽ Sixel chỉ đổi cách lưu khóa "ảnh đã gửi" (biến toàn cục để buộc vẽ lại khi quay lại Battlefield); Half Block được kiểm tra qua tmux. Cần xem tay `build/cq_term` trong Windows Terminal trước khi nghiệm thu.
- UI client chưa có test tự động ngoài hai script tmux; mô hình client (`client_model.c`) được test tích hợp đầy đủ.
- Điểm mở 6 (số đội) và 7 (tài khoản) vẫn mở; các giá trị demo chỉ là tạm thời.

**Chạy:** xem `README.md` mục "Authentication & Lobby (Phase 3)" (hướng dẫn demo nhiều người từng bước).

## Phase 2 — Network Core (2026-12-07)

Thiết kế và ánh xạ kỹ thuật → mã: `NETWORK_DESIGN.md`; giao thức: `PROTOCOL.md`.

| Mục | Trạng thái | Bằng chứng |
| --- | --- | --- |
| 2.1 TCP foundation | Xong | `cq_listen_tcp`, `cq_connect_start`; test `connect_failure…`, `single_client_basic` |
| 2.2 Protocol v1 | Xong | `protocol.c`; `test_protocol` (375 check) |
| 2.3 `poll` đa client, backpressure | Xong | `worker.c`; test `slow_client…`, `backpressure…` |
| 2.4 fork Match Worker, SIGCHLD, SCM_RIGHTS | Xong | `supervisor.c`, `ipc.c`; test `many_clients…`, `worker_crash…` |
| 2.5 pthread logger | Xong | `logger.c`; `test_logger` (7 check), chạy dưới TSan |
| 2.6 Advanced I/O | Xong (không dùng `readv`, lý do trong `NETWORK_DESIGN.md` §7) | `netbuf.c`, `netutil.c` |
| 2.7 Lifecycle/timeout/shutdown | Xong | test `graceful_shutdown`, `handshake_and_idle_timeouts`, `connection_churn…` |
| 2.8 Network client module + demo | Xong | `netclient.c`, `build/cq_client` |
| 2.9 Kiểm thử | Xong | bảng dưới |

**Kết quả kiểm thử thực tế** (WSL Ubuntu, GCC, `-Wall -Wextra -Wpedantic -Werror`, chạy lại sau review cuối ngày 2026-12-07):

| Lệnh | Kết quả |
| --- | --- |
| `make test-network` | protocol 379/379 check, logger 7/7, network 163/163 (11 test tích hợp) — 0 lỗi |
| `make test-asan` (ASan + UBSan + LSan cho cả supervisor và worker) | 379 + 7 + 163 check, 0 lỗi; với `ASAN_OPTIONS=log_path=…` mọi tiến trình server/worker không sinh file báo cáo nào |
| `make test-tsan` (logger và server dưới TSan) | 7 + 163 check, 0 lỗi, không cảnh báo |
| `make all` | build sạch (`ui-demo`, `server`, `client`, `stress`) |

Số liệu từ test tích hợp: zombie dài nhất tồn tại 7 ms trước khi được reap; client chậm bị làm ngập 8444 KB không đọc trong khi client khác vẫn có RTT tệ nhất 1 ms; 60/60 echo lớn trả về đúng thứ tự dưới backpressure; sau 360 kết nối số fd không đổi (supervisor 9→9, worker 8→8); SIGTERM và SIGINT đều làm server thoát mã 0.

**Stress thực tế** (`build/cq_stress`, localhost, 200 vòng ECHO 256 B mỗi client, một lần chạy mỗi mức, chạy lại sau các sửa review; `--per-worker 64`):

| Client | Kết nối OK / lỗi | ECHO đúng | Throughput | Latency p50 / p95 / p99 / max (ms) | Tiến trình server (đỉnh) | CPU server | RSS đỉnh |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 10 | 10/10, 0 lỗi | 2000/2000 | 112 606 echo/s | 0,038 / 0,165 / 0,215 / 0,669 | 2 | 0,01 s | 3,6 MB |
| 50 | 50/50, 0 lỗi | 10000/10000 | 145 294 echo/s | 0,153 / 0,597 / 1,239 / 2,397 | 2 | 0,05 s | 3,8 MB |
| 100 | 100/100, 0 lỗi | 20000/20000 | 189 059 echo/s | 0,206 / 0,724 / 1,449 / 2,026 | 3 | 0,10 s | 5,7 MB |

Server thoát mã 0 sau SIGTERM ở cả ba lần. Mỗi lần chạy chỉ ~0,02–0,11 s nên số đo là chỉ dấu, không phải benchmark ổn định (chạy trước review cho số hơi khác: 93 791 / 169 742 / 330 196 echo/s — dao động giữa các lần chạy là bình thường); **chưa chạy** mức trên 100 client hay chạy kéo dài.

**Lỗi đã gặp và sửa trong Phase 2 (trước review):** `match_id` bắt đầu từ 0 (nay từ 1); worker thừa kế fd client đang chuyển giao nên `close()` không gửi FIN (nay đóng trong con); race `delay_us` của logger (đọc dưới mutex); vài lỗi logic ở chính test (đã sửa test, không nới server).

**Giới hạn đã biết:** xem `NETWORK_DESIGN.md` §11 (IPv4, bộ đếm client có độ trễ, LSan không áp dụng cho worker thoát bằng `_exit`, chưa mã hóa/xác thực). Chưa có lobby, đăng nhập, luật chơi, reconnect hay chuyển client giữa worker. UI chưa nối với `netclient`.

**Chạy:** `make server client stress`; `build/cq_server --port 5555`; `build/cq_client --port 5555 --name alice`; `make test-network`. Hướng dẫn demo: `NETWORK_DESIGN.md` §10.

## Nghiệm thu Phase 2 (review cuối, 2026-12-07)

Review đọc toàn bộ `supervisor.c`, `worker.c`, `ipc.c`, `netbuf.c`, `logger.c`, `netutil.c` và đối chiếu với kết quả test.

**Sửa trong review** (đều chạy lại test liên quan):
1. *Race sau fork:* worker thừa kế `g_sig_wr` của supervisor (trỏ tới đầu ghi self-pipe mà con đã đóng); tín hiệu tới trước khi `worker_run` đặt lại sẽ ghi 1 byte vào fd bất kỳ mang số đó. Con nay đặt `g_sig_wr = -1` ngay sau fork. Cửa sổ chỉ vài micro giây, chưa tái hiện được trong test; sửa theo review mã.
2. *Backpressure resume:* `conn_flush` chỉ resume một lần; nếu lần resume làm hàng đợi đầy lại rồi flush hết ngay thì client không còn sự kiện poll để tiếp tục. Tính toán cho thấy chưa kích hoạt được với giao thức hiện tại (dữ liệu còn trong `InBuf` ≤ 64 KiB < ngưỡng HIGH 128 KiB), nên đây là hardening, không phải lỗi đã tái hiện; nay là vòng lặp.
3. *Đo leak của worker:* worker thoát bằng `_exit` nên LeakSanitizer bỏ qua. Bản build sanitizer nay dùng `exit`, và child giải phóng các bản sao heap của supervisor (nếu không LSan báo nhầm). Canary (cố ý rò 777 byte trong worker) được LSan bắt; bản thật không có báo cáo.
4. *Test mới:* `test_inbuf_fill_retries_on_eintr` (24 SIGALRM ngắt `read` đang chặn, frame vẫn nhận đúng).

**Đối chiếu tiêu chí**

| Tiêu chí | Kết quả | Bằng chứng |
| --- | --- | --- |
| Quyền sở hữu fd Supervisor/Worker | Đạt | Supervisor đóng bản sao sau `sendmsg`; con đóng listener, self-pipe, ctl của worker khác và client đang chuyển giao; test `connection_churn…` fd không đổi (9→9, 8→8) |
| SCM_RIGHTS an toàn | Đạt | Một fd mỗi gói SEQPACKET, `MSG_CMSG_CLOEXEC`, kiểm `cmsg_len`, đóng fd nếu gói sai kích thước; chưa kiểm `MSG_CTRUNC` (chỉ gửi đúng 1 fd) |
| Fork trước khi tạo thread | Đạt | Supervisor không tạo thread; logger tạo trong `worker_run` sau fork (đọc mã) |
| Thu hồi worker, không zombie | Đạt | `waitpid(-1, WNOHANG)` lặp; test: zombie dài nhất 7 ms; `ps` sau SIGKILL worker: 0 zombie |
| partial writev, frame phân mảnh/gộp | Đạt | `test_outq_partial_writev`, `test_fragmented_and_coalesced_frames` (từng byte, cắt giữa header/payload, 50 frame một `send`) |
| EINTR | Đạt một phần | Test thật cho `inbuf_fill`; `writev`/`sendmsg`/`accept4` chỉ qua đọc mã |
| EAGAIN, SIGPIPE | Đạt | test client chậm/backpressure; `test_outq_cap_and_epipe`; `SIGPIPE` bị bỏ qua + `MSG_NOSIGNAL` |
| Client chậm không chặn client khác | Đạt | client chậm 8444 KB chưa đọc, client khác RTT tệ nhất 1 ms |
| Log queue có giới hạn, shutdown an toàn | Đạt | ring 1024 dòng; 2000 lời gọi vào sink 20 ms/dòng hoàn thành 0 ms; join xả hết hàng đợi; TSan sạch |
| Không leak/race/fd leak | Đạt trong phạm vi test | ASan/UBSan/LSan (cả worker), TSan, đếm fd |
| ≥2 Match Worker độc lập | Đạt | test phân phối 4 worker; demo: 2 client ở `--per-worker 1` nhận `match=1` và `match=2` với `worker_pid` khác nhau |
| Một Worker chết không sập Supervisor/Worker khác | Đạt | `test_worker_crash_is_isolated`; chạy tay: SIGKILL worker 1, worker 2 và supervisor vẫn sống, client mới vẫn được phục vụ, client của worker bị giết nhận `[closed]` |
| Supervisor chết → worker | Quan sát thêm | `kill -9` supervisor: cả hai worker tự thoát (EOF trên control socket → shutdown), không còn tiến trình `cq_server` |
| Stress 10/50/100 | Đạt | bảng trên: 100% kết nối và ECHO đúng, 0 lỗi |
| Hồi quy Phase 1 | Đạt | mã `src/ui`, assets, header UI không đổi so với `105c2b5`; `make -B ui-demo` sạch; pty 160×48: Sixel (ảnh DCS, `backend=sixel`) và Half Block (`--renderer=halfblock`, 0 ảnh DCS) đều vẽ BATTLEFIELD + LEADERBOARD, nhận phím di chuyển và Enter (mở chat), ESC đóng popup rồi thoát mã 0 và khôi phục màn hình. Chưa chạy lại trên Windows Terminal thật vì Phase 2 không đụng tới UI |

**Giới hạn còn tồn tại:** xem `NETWORK_DESIGN.md` §11, cộng: mức tải >100 client và chạy dài chưa đo; stress chỉ ECHO 256 B; `EINTR` của `writev`/`sendmsg`/`accept4` chưa có test riêng; chưa mã hóa/xác thực; chưa lobby/reconnect/game.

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
