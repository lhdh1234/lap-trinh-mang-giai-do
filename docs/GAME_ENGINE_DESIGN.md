# Game Engine (Phase 4)

Trạng thái: đã cài đặt và kiểm thử, chờ nghiệm thu (xem `STATUS.md`). Phạm vi: trạng thái trận, bản đồ + di chuyển, ngân hàng 100 câu, quiz, quyền khai thác, sinh tài nguyên, đồng hồ 4 giờ, bảng xếp hạng tạm thời. **Không có** lâu đài/vàng/mua sắm/tấn công/phòng thủ (Phase 5) và không có chat (Phase 6).

## 1. Vị trí trong kiến trúc

```
client (ui_client.c) ──TCP v1──► Match Worker (worker.c: poll loop)
   │ client_model.c                 ├─ match.c   : lớp mạng↔engine (xác thực danh tính, broadcast)
   │ (bản sao, không luật)          └─ game.c    : engine thuần (không I/O, không đọc đồng hồ)
                                        └─ qbank.c : nạp assets/questions/questions.vi.txt
```

- **Mỗi Match Worker giữ một `Game` riêng** (struct trong `Match`, cấp phát cùng worker) — hai trận chạy song song không chia sẻ gì (kiểm bằng `test_two_matches_in_parallel`).
- `game.c` nhận `now_ms` làm tham số: engine **không gọi đồng hồ**. Match Worker truyền `cq_now_ms()` (CLOCK_MONOTONIC); test đơn vị truyền đồng hồ giả (`test_game.c`), nên kiểm tra được cả trận 4 giờ trong mili giây.
- Không thread, không `sleep`, không busy-wait: tiến độ thời gian đi qua chính vòng `poll` của worker (§3).
- Ranh giới giữ nguyên: network (`worker.c`, `protocol.c`) không biết luật; `game.c` không biết socket; UI/`client_model.c` chỉ phản chiếu dữ liệu server. Mọi thông số ở **`include/conquest/game_config.h`** (luật đã xác nhận tách khỏi chính sách demo).

## 2. Game State (`game.h`)

`Game`: `match_id`, `state` (`GS_RUNNING`/`GS_FINISHED`), `start_ms`/`end_ms`/`next_tick_ms`, `version` (tăng với **mỗi** thay đổi; snapshot và mọi cập nhật mang version), người chơi (`user_id`, tên, đội, `x,y`, `connected`, `last_move_ms`, phiên quiz), tài nguyên `res[đội][gỗ,đá,sắt,vàng]`, quyền `right[đội][mỏ][loại]`, câu hỏi hiện hành `mine_q[mỏ][loại]`, 3 `GameCastle` (chỉ khung dữ liệu cho Phase 5, chưa có logic).

- Danh tính (`user_id`, đội) lấy từ **kết nối** (Lobby chuyển giao, lưu trong `Conn.app`) — không bao giờ từ payload client. Payload `MOVE_REQUEST` chỉ chứa ô đích; `QUIZ_ANSWER` chỉ chứa phiên + lựa chọn.
- Tài nguyên **bão hòa** ở `GE_RES_MAX` = 999 999 999 (cộng bằng `add_sat`), không tràn `uint32_t`. Test: `test_overflow_saturates`.
- Sau `GS_FINISHED` mọi lệnh đổi trạng thái trả `GE_E_FINISHED` (→ `CQ_E_GAME_OVER`); `version` và tài nguyên không đổi nữa.

## 3. Timer trong vòng poll

`worker.c` tính `poll_ms = min(500, deadline - now)` với `deadline = ops->next_deadline(w)`; `match_next_deadline` trả `min(next_tick, end_ms, lần sync giờ kế)`. Mọi lần thức dậy (do socket hoặc do hết timeout) và **mọi lệnh client** đều gọi `game_advance(now)` trước khi xử lý. Hệ quả:

- **Tick muộn (worker bị chặn/nghẽn):** `game_advance` trả bù đúng từng tick đã lỡ, theo thứ tự, mỗi tick một lần (`GameAdv.ticks`); không bao giờ cộng hai lần một tick (`next_tick_ms` tiến theo bội số `tick_ms` từ lúc bắt đầu, không phải từ lúc xử lý).
- **Ranh giới:** tick đúng bằng `end_ms` vẫn được trả; không tick nào sau `end_ms`. `MATCH_FINISHED` gửi **đúng một lần** (`finish_sent`); `test_mining_flow_and_finish` đợi thêm 1,2 s sau kết thúc, tài nguyên và `finished_n` không đổi.
- Lệnh đến đúng lúc trước tick được xử lý theo thứ tự thời gian: quyền cấp *trước* tick thì tick đó trả; cấp *sau* thì tính từ tick kế (`test_right_timing_around_tick`).

## 4. Bản đồ và di chuyển

- Tọa độ logic là ô lưới (x 2..62, y 3..29), cùng bảng `gm_sites[9]` (M1–M6, C1–C3) mà UI Phase 1 dùng; render suy ra từ đây (`raw_x/raw_y`), không có tọa độ pixel trong engine.
- `game_move` kiểm tra: người chơi thuộc trận; trận đang chạy; đích trong biên; **đúng 1 ô theo 4 hướng** (không chéo, không nhảy, không đứng yên); cooldown (`GE_MOVE_COOLDOWN_MS` = 25 ms/bước, chống gửi hàng loạt). Hợp lệ → cập nhật vị trí, hủy phiên quiz đang mở, `version++`, broadcast `PLAYER_MOVED` cho **mọi** người (kể cả người đi, để một nguồn sự thật).
- Đứng "tại mỏ" = tọa độ trùng ô của mỏ (`gm_site_at`). Phím WASD/mũi tên và sprite hiệp sĩ giữ nguyên Phase 1.

## 5. Ngân hàng 100 câu (`assets/questions/questions.vi.txt`)

- Dữ liệu trong file UTF-8, **không** hardcode trong C. Định dạng một dòng: `id|category|difficulty|question|A|B|C|D|answer|explanation` (`#` là chú thích). Sinh từ `tools/build_questions.py` (có danh sách nguồn dễ đọc/sửa); server nạp bằng `qbank_load`.
- Đúng **100** câu: 40 `easy` (gỗ), 40 `medium` (đá/sắt), 20 `hard` (dành cho lâu đài, Phase 5, chưa dùng). Đáp án đúng chia đều A/B/C/D = 25 mỗi chữ. Câu đố vui đời thường (địa lý, tự nhiên, lịch sử phổ thông, toán nhẹ…), **không có** câu CNTT/mạng.
- `qbank_load` kiểm: đủ 10 trường, UTF-8 hợp lệ, id duy nhất, 4 phương án khác nhau, câu hỏi duy nhất, `answer` ∈ A–D, độ khó hợp lệ; `qbank_check_counts` kiểm 40/40/20. Lỗi → server **không khởi động** (mã 2) và nêu dòng lỗi.
- Server giữ `correct` và `explanation`; `QUIZ_DATA` chỉ có `question_id`, câu hỏi, 4 phương án (`gp_pack_quiz` không có chỗ chứa đáp án). Client không nhận explanation (có trong file để dùng sau).
- Chọn câu: mỗi trận gán sẵn câu cho mỗi (mỏ, loại) — **không trùng trong cùng một trận**, ưu tiên câu ít được dùng nhất, hòa thì ngẫu nhiên theo seed (`cq_now_ms ^ pid ^ match_id`).

## 6. Quiz (`game_interact` → `game_answer`)

1. Client đứng ở mỏ, gửi `INTERACT_REQUEST(res)` (`res` ∈ {0 gỗ, 1 đá, 2 sắt}).
2. Server kiểm: trận chạy, có người chơi, đứng ở mỏ (`NO_MINE`), loại hợp lệ, đội chưa có quyền này ở mỏ này (`HAVE_RIGHT`), chưa quá giới hạn quyền (`RIGHT_LIMIT`). Hợp lệ → tạo **phiên** (id tăng dần) gắn *người chơi, mỏ, loại, question id*; trả `QUIZ_DATA`. Mỗi người chỉ có một phiên mở; mở mới thay phiên cũ.
3. Client gửi `QUIZ_ANSWER(session, choice)`. Server kiểm phiên thuộc đúng người này (`NO_QUIZ` nếu không có/của người khác/đã dùng); `choice` ∈ 0..3, `choice` ngoài 0..3 bị từ chối (`INVALID_INPUT`) mà không đóng phiên; hợp lệ thì phiên bị tiêu thụ rồi mới **chấm** → không trả lời lặp lại được.
4. Đúng → cấp quyền cho **đội** (`MINING_RIGHT_UPDATED` broadcast, `QUIZ_RESULT.status` 1; nếu đội đã có quyền do đồng đội trả lời trước thì status 2, không cấp lại). Sai → `QUIZ_RESULT.status` 0, không phạt; câu hỏi của (mỏ, loại) được **đổi sang câu khác cùng độ khó** (đáp án không thể bị dò bằng cách thử lần lượt trên cùng một câu), thử lại ngay.
5. Phiên bị hủy khi người chơi **di chuyển hoặc ngắt kết nối**; sau đó trả lời phiên cũ → `NO_QUIZ`. Ngắt kết nối không cấp gì, không phạt, vị trí cuối được giữ (`PLAYER_MOVED connected=0`).

## 7. Quyền khai thác và sinh tài nguyên

- Quyền = `right[đội][mỏ][loại]` (boolean, kèm `since_ms`). **Vĩnh viễn trong trận** (không mất khi rời/ngắt kết nối) và thuộc đội, không thuộc cá nhân; thành viên cùng đội không cộng dồn.
- Mỗi tick (30 s, chung toàn trận): với mỗi quyền *đã có tại thời điểm tick* (`since_ms <= tick_ms`): gỗ +30, đá +15, sắt +5 cho đội đó. Không có quyền thì không có tài nguyên. Nhiều đội cùng khai thác một mỏ được (mỗi đội nhận đủ).
- Mỗi tick có tài nguyên đổi → broadcast `RESOURCE_UPDATED` (toàn bộ 3 đội, 4 loại) kèm version, số tick.
- Vàng chỉ có chỗ trong cấu trúc (sinh từ lâu đài: Phase 5), luôn 0 trong Phase 4. **Không** đồng nhất đồng với gỗ, **không** thêm tài nguyên mới.

## 8. Đồng hồ trận và xếp hạng

- `GE_MATCH_MS` = 4 giờ kể từ lúc Match Worker bắt đầu trận (sau khi nhận đủ người từ Lobby). Hết giờ → `GS_FINISHED`, `MATCH_FINISHED{version, ticks, 3 × (đội, tài nguyên)}` theo thứ hạng, một lần duy nhất. Worker vẫn chạy cho tới khi mọi người rời (để client xem kết quả).
- `MATCH_TIME_SYNC` mỗi `GE_TIME_SYNC_MS` (5 s) mang `remaining_ms` và thời gian tới tick kế; client tự đếm giữa hai lần sync (`cl_remaining_ms`), nên đồng hồ trên màn hình không phụ thuộc tốc độ gửi.
- **Xếp hạng TẠM THỜI** (`gp_rank`, một hàm dùng chung cho server và client): vàng → sắt → đá → gỗ; hòa thì theo số đội. Đây **không phải luật đã xác nhận** — điểm mở 1 vẫn mở (đề gốc nói tiêu chí cuối là "gỗ" nhưng cũng có chỗ viết "đồng"); chỉ đổi mảng `keys` trong `gp_rank` khi có quyết định.

## 9. Đồng bộ (không giao thức thứ hai)

Cùng header/framing v1. Bảng message và payload: `PROTOCOL.md` ("Phase 4"). Nguyên tắc:

- Sau khi nhận trận, mỗi client nhận `MATCH_STARTED`, `MATCH_BOOTSTRAP` rồi **`GAME_SNAPSHOT`** (vị trí, tài nguyên, quyền, giờ, version) *trước khi* kết nối được mở lại cho lệnh (còn "frozen" tới lúc đó) — client không bao giờ thấy delta trước snapshot.
- Sau đó là các cập nhật gia tăng có version (`PLAYER_MOVED`, `MINING_RIGHT_UPDATED`, `RESOURCE_UPDATED`). Phản hồi riêng (`MOVE_RESULT`, `QUIZ_DATA`, `QUIZ_RESULT`) mang `request_id`; lỗi lệnh (`ERROR` + `request_id`) **không đóng kết nối**.
- Backpressure/giới hạn gửi dùng nguyên `OutQ` Phase 2 (client chậm bị đóng khi hàng đợi vượt trần, không ảnh hưởng client khác).
- Match Log phía client dựng từ chênh lệch `RESOURCE_UPDATED` và sự kiện quyền (không gửi sự kiện mỗi tick).

## 10. Quyết định tạm thời Phase 4 (chưa xác nhận)

Chi tiết và liên kết với điểm mở: `REQUIREMENTS.md` "Quyết định tạm thời Phase 4". Tất cả ở `game_config.h` hoặc một hàm duy nhất, đổi được không sửa kiến trúc.

## 11. Cách demo và cách test thời gian

- **Demo nhiều người thật:** `README.md` mục "Game Engine (Phase 4)". Để không đợi 30 giây/4 giờ, server nhận `--tick-ms N --match-ms N --move-cooldown-ms N` (mặc định 30000 / 4 giờ / 25).
- **Test không đợi 4 giờ:** (1) `test_game.c` dùng đồng hồ giả — tua 4 giờ, tick muộn, tick tại ranh giới; (2) `test_match.c` chạy server thật với `--tick-ms 400 --match-ms 6000` và hai client TCP thật đi tới mỏ, trả lời, thấy tài nguyên tăng ở cả hai và kết thúc đúng một lần.
- Chạy: `make test-game`, `make test-game-asan`, `make test-game-tsan`.

## 12. Mở rộng Phase 5 (Castle & Combat)

Chi tiết: `COMBAT_DESIGN.md`. Engine thêm `GameCastle` (chủ, phòng thủ, câu hỏi khó, version), `Game.inv[team][item]` (kho chung đội), `game_buy/game_build/game_remove_defense/game_attack`; `game_interact/game_answer` rẽ sang nhánh lâu đài khi người chơi đứng ở C1–C3. `castle_changed` tăng version và hủy mọi phiên quiz của lâu đài đó, nên phiên cũ không thể chiếm lâu đài sau khi chủ/phòng thủ đổi. `pay_tick` cộng vàng cho chủ lâu đài (không hồi tố). Mọi lệnh là giao dịch nguyên tử trong luồng đơn của Match Worker; lỗi không đổi state. Test engine: `tests/test_combat.c` (đồng hồ giả); TCP: `tests/test_combat_net.c`.


## 13. Phase 6 (đồng bộ nhiều người)
Engine `game.c` không đổi luật. Lớp mạng thêm phiên bản công khai, chat và resync (`MULTIPLAYER_DESIGN.md`). Bất biến (không âm/tràn, một chủ lâu đài, không nhân đôi) được test qua TCP với 9 người và lệnh dồn dập quanh hạn trận; sau khi trận kết thúc trạng thái đóng băng và `MATCH_FINISHED` gửi đúng một lần.
