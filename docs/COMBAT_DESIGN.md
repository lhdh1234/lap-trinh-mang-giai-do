# Thiết kế Phase 5: Castle & Combat

Phạm vi: lâu đài, quiz chiếm lâu đài, vàng, Shop, kho, phòng thủ, vũ khí, tấn công, bảng xếp hạng và kết quả trận. Engine thuần ở `src/server/game.c`; lớp mạng ở `src/server/match.c`; dữ liệu vật phẩm ở `include/conquest/items.h` + `src/common/items.c` (nguồn duy nhất); thông số chính sách ở `game_config.h`. Giao thức: `PROTOCOL.md` (type 39–48). **Luật chơi chỉ nằm ở server; client chỉ gửi ý định.**

## 1. Luật đã xác nhận và chính sách demo

| Mục | Đã xác nhận (REQUIREMENTS) | Chính sách demo tạm thời (đổi được ở `game_config.h`/một hàm) |
| --- | --- | --- |
| Item Catalog | 4 công trình DEF 200/1000/3000/8000, 3 vũ khí ATK 1000/3000/8000, giá gỗ/đá/sắt như bảng dưới | — |
| Vàng | mỗi lâu đài đang chiếm +5 vàng/chu kỳ 30 s cho đội chủ | không hồi tố; trả bù từng tick khi tick muộn |
| Phá phòng thủ | phá được khi ATK >= DEF; vũ khí dùng một lần | không giảm DEF từng phần; tấn công hợp lệ nhưng ATK < DEF **vẫn tiêu thụ** vũ khí (`GE_WEAPON_SPENT_ON_FAIL`); yêu cầu không hợp lệ không tiêu thụ gì |
| Chiếm lâu đài | trả lời câu đố khó đúng; câu hỏi đổi sau khi chiếm | chỉ chiếm được khi **không còn phòng thủ**; phá tường không tự chiếm; chủ cũ giữ lâu đài và vàng đến khi bị chiếm; câu mới khác câu vừa dùng; trả lời sai cũng thay câu |
| Kho | — | **kho dùng chung theo đội**; tối đa 9999 mỗi loại; mua 1–99 mỗi lần |
| Shop | — | chỉ mua khi đứng ở một lâu đài (`GE_SHOP_AT_CASTLE`); không bán/hoàn tiền/nâng cấp; chỉ trả bằng gỗ/đá/sắt (vàng chưa dùng để mua) |
| Phòng thủ | một công trình mỗi lâu đài | chỉ đội chủ xây, tại lâu đài, từ kho; không ghi đè/cộng dồn/nâng cấp; chủ được **phá bỏ** công trình của mình (không hoàn lại); không có HP/sửa chữa |
| Xếp hạng | (điểm mở #1 vẫn mở) | vàng → sắt → đá → gỗ, hòa hoàn toàn thì đội số nhỏ hơn; không tính điểm tổng, không đồng nhất đồng với gỗ |

## 2. Item Catalog (`items.c`)

| Id | Tên | Loại | DEF/ATK | Gỗ | Đá | Sắt |
| --- | --- | --- | --- | --- | --- | --- |
| 0 | Fence | công trình | DEF 200 | 200 | 50 | 0 |
| 1 | Wood Wall | công trình | DEF 1000 | 1000 | 100 | 100 |
| 2 | Stone Wall | công trình | DEF 3000 | 200 | 1000 | 200 |
| 3 | Legend Wall | công trình | DEF 8000 | 1000 | 2000 | 1000 |
| 4 | Ballista | vũ khí | ATK 1000 | 1500 | 0 | 200 |
| 5 | Catapult | vũ khí | ATK 3000 | 400 | 1500 | 300 |
| 6 | Cannon | vũ khí | ATK 8000 | 500 | 2500 | 1800 |

Server gửi bảng này một lần (`ITEM_CATALOG`) sau snapshot; client dựng Shop/Kho **từ bảng nhận được**, không có bản sao riêng. Giá/ATK/DEF dùng khi xử lý luôn lấy từ `item_catalog`, không từ payload.

## 3. Trạng thái lâu đài (`GameCastle`)

`owner` (-1 trung lập, 0..2), `item` (-1 không có), `def` (0 khi không có công trình), `question` (câu hỏi khó hiện hành), `version` (tăng mỗi lần đổi chủ/phòng thủ), `qgen`, `captured_ms`. Ban đầu: trung lập, DEF 0. Mỗi lâu đài có đúng một chủ. Snapshot mang cả ba lâu đài; thay đổi sau đó đi qua `CASTLE_STATE_UPDATED` (broadcast, chỉ khi đổi) nên không có snapshot lớn gửi lặp.

## 4. Quiz chiếm lâu đài

`game_interact` khi người chơi ở trong vùng tương tác của lâu đài (`gm_site_near`, xem `REQUIREMENTS.md`): kiểm tra vị trí (không chiếm từ xa), `owner != đội mình`, `def == 0`; cấp phiên (`QUIZ_DATA`, `mine = 6..8`). `game_answer` chấm theo câu hỏi **đã cấp** (`quiz_qid`) và kiểm tra lại điều kiện (`version`, chủ, `def`) tại thời điểm trả lời → `STALE` nếu đã đổi. Đúng và còn hợp lệ → đổi chủ, thay câu mới khác câu vừa dùng, `castle_changed` (tăng version, **hủy mọi phiên quiz đang mở của lâu đài đó**). Hai đội cùng trả lời đúng: server xử lý tuần tự, đội đến trước thắng, đội kia nhận `NO_QUIZ`. Đáp án đúng/lời giải không bao giờ có trong payload (test kiểm tra độ dài chính xác).

## 5. Vàng và tick

`pay_tick` (trong `game_advance`, luôn chạy trước mọi lệnh): mỗi lâu đài có chủ **và** `captured_ms <= tick_ms` cộng `GE_YIELD_GOLD` cho chủ. Chiếm sau mốc tick thì không được trả tick đó (không hồi tố); tick muộn trả bù đúng từng tick; sau `end_ms` không tick nào được trả. 1/2/3 lâu đài = +5/+10/+15. Vàng đi qua `RESOURCE_UPDATED` (chỉ số 3).

## 6. Shop, kho, xây, phá bỏ, tấn công (mỗi lệnh là một giao dịch nguyên tử)

Mọi hàm kiểm tra **hết** rồi mới thay đổi: lỗi → state không đổi (test so sánh nguyên trạng). Thứ tự kiểm tra: người chơi → trận còn chạy → id/số lượng → vị trí → quyền sở hữu/phòng thủ → kho/quỹ. Quỹ tính bằng số nguyên 64-bit nên `giá × số lượng` không tràn. Hai thành viên cùng đội mua đồng thời: tuần tự trong vòng lặp của Match Worker nên không bao giờ chi vượt quỹ (kiểm ở cả unit test và TCP).

**Tấn công** (`game_attack`): phải đứng ở lâu đài của đội khác đang có phòng thủ (lâu đài trung lập/không phòng thủ → `NO_DEFENSE`), có vũ khí trong kho. `destroyed = ATK >= DEF`; vũ khí bị trừ khi phá được hoặc theo chính sách demo khi không phá được; phá được → `item=-1, def=0` (không đổi chủ). Chủ xây lại sau khi bị phá → quiz bị chặn lại (`DEFENDED`).

## 7. Kết thúc trận và kết quả

Hết `end_ms`: trả các tick còn hợp lệ, đặt `GS_FINISHED`, hủy mọi phiên quiz, từ chối mọi lệnh (`GAME_OVER`). `MATCH_FINISHED` (đóng vai MATCH_RESULT) gửi **đúng một lần** với từng đội: `team, castles, gỗ, đá, sắt, vàng` đã xếp hạng bằng `gp_rank` (cùng hàm với bảng xếp hạng trong trận). Client hiện màn hình kết quả.

## 8. Chống gửi lặp và xử lý tranh chấp

- `request_id` của lệnh game phải **tăng nghiêm ngặt** theo từng kết nối; id thấp hơn/bằng id đã xử lý → `DUPLICATE`, không xử lý lần hai (chặn replay một yêu cầu mua/tấn công).
- Mọi lệnh chạy tuần tự trong một luồng của Match Worker → không race giữa hai người; thứ tự đến server quyết định. Vũ khí cuối: một người thành công, người kia nhận lỗi (không nhân đôi). Ngắt kết nối hủy phiên quiz, không tạo hay nhân đôi vật phẩm; kho thuộc đội nên còn nguyên.
- Không có lệnh cheat trong giao thức production. Test tích hợp tăng tốc bằng tham số server `--tick-ms/--match-ms/--move-cooldown-ms` và khai thác thật.

## 9. UI (client thật)

Lâu đài tô cờ/mái theo chủ (trung lập xám), tường phòng thủ vẽ trước cổng (màu/độ dày theo loại) ở cả Sixel (`hires.c`) và Half Block (`renderer.c`); nhãn `C1 Đội 2 DEF 1000`. Panel lâu đài liệt kê hành động hợp lệ; Shop (phím `F`, `1–7` mua, `+` đổi số lượng 1/5/10), Kho (phím `B`, `1–7` chọn, `Enter` dùng), `E` xây, `X` phá bỏ, `T` tấn công, `Q` quiz chiếm. Không có trừ tiền cục bộ. Khóa vẽ lại Sixel (`gen`) băm cả chủ/phòng thủ nên ảnh luôn khớp state. Kiểm tra: `tests/test_hires_castle.c` (ảnh đổi khi chủ/phòng thủ đổi, ASan/UBSan, không phải test trên terminal thật) và `tools/ui_combat_smoke.sh` (hai client tmux Half Block). **Sixel trên Windows Terminal thật chưa được kiểm tra.**

## 10. Giới hạn đã biết

Chuỗi "+5/30s" ở panel luôn dùng chu kỳ chuẩn 30 s dù server chạy `--tick-ms` rút gọn. Chat vẫn chưa triển khai (Phase 6). Chưa có reconnect. Panel lâu đài/Match Log chỉ hiện một dòng sự kiện mới nhất; lịch sử có giới hạn (8 dòng) nằm trong client model.
