# Conquest — yêu cầu và nghiệp vụ

## Mục tiêu

Conquest là trò chơi chiến thuật nhiều người chơi qua TCP, chạy trên Linux Terminal. Client dùng C và `ncursesw`; server là nguồn xác thực duy nhất cho người chơi, tài nguyên, chiếm đóng, chiến đấu và kết quả. Dự án phục vụ bài tập lớn Lập trình mạng, dùng C, GCC và Makefile.

## Yêu cầu đã nêu

- Mỗi đội tối đa 3 người. Một bản đồ có đúng 6 bãi khai thác (M1–M6) và 3 lâu đài (C1–C3).
- Thời lượng mặc định là 4 giờ; chu kỳ phát tài nguyên là 30 giây.
- Mỗi bãi khai thác có ba câu hỏi, lần lượt gắn với gỗ, đá, sắt. Trả lời đúng câu hỏi cho đội nhận mỗi chu kỳ: 30 gỗ, 15 đá, 5 sắt tương ứng.
- Mỗi lâu đài có một câu hỏi khó hơn. Đội muốn chiếm lâu đài phải trả lời đúng; câu hỏi đổi sau mỗi lần chiếm thành công. Đội đang chiếm giữ nhận 5 vàng mỗi chu kỳ.
- Mỗi lâu đài chỉ trang bị một vật phẩm phòng thủ. Muốn thay vật phẩm phải hủy vật phẩm đang trang bị.
- Tấn công lâu đài có phòng thủ cần vũ khí có ATK lớn hơn hoặc bằng DEF. Vũ khí chỉ dùng một lần.
- Người chơi có thể xem tài nguyên đội khác và sức phòng thủ lâu đài.
- Bảng xếp hạng cuối trận sắp theo vàng, sắt, đá, rồi tiêu chí thứ tư chưa thống nhất (gỗ hay đồng; xem mục cần xác nhận).
- TUI có Main Menu, Login, Lobby, Team Selection, Instructions, Battlefield, Quiz, Inventory, Shop, Chat và Match Result. Header có tên game, mã trận, thời gian còn lại, tên đội; bản đồ chiếm phần lớn màn hình; bảng xếp hạng ở góc trên bên phải; nhật ký ở dưới và taskbar phím chức năng ở đáy.
- Chi tiết lâu đài chỉ hiện khi người chơi tới lâu đài đó; cửa hàng theo ngữ cảnh lâu đài. Thông tin đội/tài nguyên ẩn mặc định, mở bằng biểu tượng túi hoặc B. Chat ẩn mặc định, mở bằng Enter. Không có menu điều hướng phía trên hay menu thao tác/kho/cửa hàng luôn mở. Hướng dẫn điều khiển xuất hiện trước trận.
- Phong cách cổ đại tối giản, nền tối, màu dịu, Unicode/ASCII; chạy trong Terminal Linux bằng `ncursesw`.

## Thông số vật phẩm đã cho

| Phòng thủ | DEF | Gỗ | Đá | Sắt |
| --- | ---: | ---: | ---: | ---: |
| Fence | 200 | 200 | 50 | 0 |
| Wood wall | 1000 | 1000 | 100 | 100 |
| Stone wall | 3000 | 200 | 1000 | 200 |
| Legend wall | 8000 | 1000 | 2000 | 1000 |

| Vũ khí | ATK | Gỗ | Đá | Sắt |
| --- | ---: | ---: | ---: | ---: |
| Ballista | 1000 | 1500 | 0 | 200 |
| Catapult | 3000 | 400 | 1500 | 300 |
| Cannon | 8000 | 500 | 2500 | 1800 |

## Cần xác nhận trước khi triển khai luật liên quan

Không tự chọn phương án. Ghi nhận câu trả lời tại đây và cập nhật tài liệu liên quan.

1. **Xếp hạng:** tiêu chí cuối là gỗ như phần mô tả hay đồng như đề gốc? Nếu bằng toàn bộ tiêu chí thì xử lý hòa ra sao?
2. **Bãi khai thác:** đội chiếm/kiểm soát bãi bằng cách nào? Một bãi thuộc tối đa một đội hay nhiều đội cùng khai thác? Thành viên đội cần trả lời đúng từng câu hỏi một lần, mỗi chu kỳ, hay chỉ cần mở khóa vĩnh viễn? Câu hỏi có giới hạn thời gian/lượt và có đổi không?
3. **Lâu đài và giao tranh:** điều kiện chiếm khi lâu đài đang có chủ; vũ khí tiêu thụ khi tấn công thất bại hay chỉ khi hợp lệ; một lần tấn công có chiếm ngay lâu đài nếu ATK đủ DEF hay còn bước nào khác? Xử lý tấn công đồng thời thế nào?
4. **Phòng thủ:** vật phẩm có thể bị phá/hủy bởi đòn ATK đạt DEF hay chỉ bị gỡ khi chủ động thay? Chi phí hủy/thay thế (nếu có) là gì?
5. **Mua sắm và sở hữu:** vũ khí được chế tạo/mua ở đâu, có tồn kho/giới hạn số lượng không, và được mang theo hay gắn vào đội/người chơi? Ai có quyền xây dựng/tài trợ phòng thủ lâu đài?
6. **Người chơi/đội:** mỗi trận có bao nhiêu đội và người chơi tối thiểu/tối đa? Người chơi được đổi đội sau khi vào trận không? Tên đội và mã trận do ai tạo?
7. **Đăng nhập:** tài khoản được tạo/quản lý thế nào; thông tin lưu ở đâu; có yêu cầu mật khẩu hay chỉ tên người chơi?
8. **Bản đồ/di chuyển:** kích thước, địa hình/va chạm, tốc độ và bước di chuyển, người chơi có thể điều khiển nhân vật cùng đội ra sao? Hình minh họa địa hình hiện chưa có tọa độ/quy tắc cụ thể.
9. **Nhịp trận:** đồng hồ 4 giờ tính từ lúc nào; chu kỳ 30 giây tính từ đầu trận hay từ thời điểm sở hữu/đáp án đúng; có phát bù chu kỳ khi trạng thái đổi đúng ranh giới không? Mất kết nối và tái kết nối được xử lý thế nào?
10. **Câu hỏi:** nguồn/ngôn ngữ/ngân hàng câu hỏi, số phương án, cách chọn đáp án, cách đảm bảo độ khó của câu hỏi lâu đài, và ai chịu trách nhiệm cung cấp nội dung?
11. **Chat và quan sát:** chat toàn trận hay theo đội; có giới hạn độ dài/tốc độ không? Quan sát tài nguyên đối thủ có bao gồm vàng và vật phẩm không? Sức phòng thủ hiển thị là tên/DEF hay thêm thông tin khác?
12. **Kết thúc trận:** hết giờ là điều kiện kết thúc duy nhất hay có điều kiện khác? Có cho phép đầu hàng/rời trận? Kết quả hòa và đội không còn người chơi được tính thế nào?

## Ngoài phạm vi Phase 0

Chưa triển khai mã game, network, giao diện tương tác, lưu trữ tài khoản hay bộ câu hỏi. Chưa bổ sung luật ngoài các thông tin đã nêu.

## Quyết định tạm thời Phase 3 (chưa được xác nhận — không đóng điểm mở)

Các lựa chọn dưới đây chỉ để demo Lobby chạy được; được định nghĩa tập trung ở `include/conquest/lobby_config.h` và có thể đổi mà không sửa logic. **Điểm 6 và 7 ở trên vẫn mở.**

- **Điểm 6 (số đội/người):** demo dùng `LB_TEAMS = 3` (Red/Blue/Purple theo mock UI), tối đa 3 người/đội (yêu cầu đã nêu), phòng tối đa 9. Đổi đội trước khi bắt đầu được; sau khi bắt đầu thì không. Điều kiện bắt đầu demo: ≥ 2 đội có người, mọi thành viên có đội và Ready (kể cả chủ phòng). Đội không cần đầy.
- **Điểm 7 (vào game):** *lịch sử Phase 3:* tài khoản username + mật khẩu (SQLite, Argon2id). **Hiện hành (yêu cầu "Simplify Player Entry & Guest Session"):** người chơi chỉ nhập **nickname**; không mật khẩu, không đăng ký/đăng nhập, không CSDL. Server cấp Player ID và phiên theo kết nối. Nickname 3–20 ký tự Unicode (BMP, hỗ trợ tiếng Việt), đã trim, không ký tự điều khiển/ANSI/bidi/zero-width; không phân biệt hoa/thường; trùng → `NAME_ALREADY_IN_USE` (không tự thêm hậu tố). Tên được giữ khi sang Match Worker và tự giải phóng khi ngắt kết nối/hết trận/Match Worker chết. **Giới hạn đã biết:** danh tính không được xác minh; không TLS (chỉ localhost/LAN).
- Tên phòng do người tạo đặt; mã trận do server cấp (tăng dần). Đây chỉ là mã hiển thị, không phải luật.

## Quyết định tạm thời Phase 4 (chưa được xác nhận — không đóng điểm mở)

Chỉ để demo Game Engine chạy được; tập trung ở `include/conquest/game_config.h` (thông số) và `src/server/game.c` (một hàm cho mỗi quy tắc), đổi được mà không đổi kiến trúc. Thiết kế: `GAME_ENGINE_DESIGN.md`.

**Luật đã xác nhận (không phải tạm thời):** trận 4 giờ; chu kỳ 30 giây; sản lượng 30 gỗ / 15 đá / 5 sắt; 6 mỏ, 3 lâu đài; mỏ chỉ dùng gỗ/đá/sắt; đáp án đúng mới được khai thác.

| Điểm mở | Phần đã quyết định *tạm thời* để chạy demo | Còn mở |
| --- | --- | --- |
| 1 Xếp hạng | `gp_rank`: vàng → sắt → đá → gỗ, hòa thì theo số đội. **Không** đồng nhất đồng với gỗ, không thêm tài nguyên. | Tiêu chí cuối và xử lý hòa |
| 2 Bãi khai thác / quyền | Quyền là boolean theo (đội, mỏ, loại), cấp khi một thành viên trả lời đúng, **vĩnh viễn** (không mất khi rời/ngắt kết nối), thuộc đội (không cộng dồn theo người). Nhiều đội cùng khai thác một mỏ được. Một đội giữ tối đa 18 quyền (6×3, thực tế không giới hạn). Câu hỏi cố định theo (mỏ, loại): gỗ = dễ, đá/sắt = trung bình. Trả lời sai: không phạt, thử lại ngay, câu đổi sang câu khác cùng độ khó. Không giới hạn thời gian/lượt trả lời; phiên bị hủy khi di chuyển/ngắt kết nối. | Chiếm bãi, độc quyền, mất quyền, giới hạn lượt/thời gian |
| 8 Bản đồ / di chuyển | Di chuyển theo ô lưới 4 hướng, 1 ô/bước, trong x 2..62, y 3..29, không va chạm địa hình; cooldown 25 ms/bước; mọi người xuất phát tại (32,16). | Địa hình/va chạm, tốc độ thật, điều khiển nhân vật cùng đội |
| 9 Nhịp trận | Đồng hồ 4 giờ tính từ lúc Match Worker bắt đầu trận; tick chung của trận tại k×30 s; quyền cấp sau tick nào được trả từ tick kế (không phát bù chu kỳ đã qua); tick muộn do worker bị chặn vẫn được trả đủ, không trùng. Ngắt kết nối: giữ vị trí, đội vẫn giữ quyền và vẫn nhận tài nguyên; không có reconnect (Phase 6). | Chu kỳ tính từ lúc sở hữu hay từ đầu trận, chính sách reconnect |
| 10 Câu hỏi | Ngân hàng 100 câu đố vui tiếng Việt (40 dễ / 40 trung bình / 20 khó cho Phase 5), 4 phương án, trong file `assets/questions/questions.vi.txt`; không có câu CNTT/mạng; câu do tôi soạn (chưa có nguồn do người dùng chỉ định). | Nguồn/chủ sở hữu nội dung, độ khó lâu đài |
| 12 Kết thúc trận | Hết giờ là điều kiện duy nhất; sau đó mọi lệnh đổi trạng thái bị từ chối; worker chạy tiếp cho tới khi hết người. | Đầu hàng, hòa, đội hết người |
| Tài nguyên ban đầu | Cả ba đội bắt đầu từ 0 mọi loại (UI mock từng hiện số khác, chỉ là dữ liệu mẫu). | Có quà khởi đầu không |

Các điểm 3, 4, 5, 6 (ngoài phần Phase 3), 7, 11 không đổi so với trên và **chưa được dùng** trong Phase 4 (thuộc Phase 5/6).

## Quyết định tạm thời Phase 5 (chưa được xác nhận — không đóng điểm mở)

Chỉ để demo Castle & Combat chạy được; tập trung ở `game_config.h` (thông số) và `src/server/game.c` (mỗi quy tắc một hàm). Thiết kế: `COMBAT_DESIGN.md`.

**Luật đã xác nhận được triển khai đúng như đặc tả:** bảng giá/DEF/ATK của 7 vật phẩm (`items.c`); +5 vàng mỗi lâu đài mỗi chu kỳ 30 s; vũ khí dùng một lần; phá được phòng thủ khi ATK >= DEF; chiếm lâu đài bằng câu đố khó và câu hỏi đổi sau khi chiếm.

| Điểm | Chính sách demo | Còn mở |
| --- | --- | --- |
| Sở hữu kho | Kho **dùng chung cả đội**; chỉ đội đó nhận `INVENTORY_STATE`; tối đa 9999/loại; mua 1–99/lần | kho theo người hay theo đội |
| Nơi mua | Chỉ khi đứng ở một lâu đài (bất kỳ) | có cần ở lâu đài của mình không |
| Phòng thủ | Một công trình/lâu đài, chỉ đội chủ xây tại lâu đài từ kho; không ghi đè/cộng dồn/nâng cấp; chủ được **phá bỏ** (không hoàn lại); không HP/sửa chữa | phá bỏ/thay thế có hoàn lại không |
| Tấn công | Phải đứng ở lâu đài đối phương đang có phòng thủ; ATK < DEF **vẫn tiêu thụ** vũ khí và không giảm DEF; yêu cầu không hợp lệ không tiêu thụ | ATK < DEF có tiêu thụ không; có giảm một phần không |
| Chiếm | Chỉ khi DEF = 0; phá tường không tự chiếm; chủ cũ giữ lâu đài và vàng tới khi bị chiếm; sai đáp án cũng thay câu; không giới hạn lượt | có chiếm thẳng khi phá không; cooldown/giới hạn thử |
| Vàng | Không hồi tố; tick muộn trả bù; vàng chưa dùng để mua | công dụng của vàng ngoài xếp hạng |
| Xếp hạng (#1) | vàng → sắt → đá → gỗ; hòa hoàn toàn: đội số nhỏ hơn; không điểm tổng | **vẫn mở**: "đồng" so với gỗ, tiêu chí hòa |
| Chống lặp | `request_id` lệnh game phải tăng nghiêm ngặt trên một kết nối | — |

Điểm 3, 4, 5, 11: chat đã có chính sách demo ở mục Phase 6 bên dưới; reconnect vẫn chưa làm.

## Quyết định tạm thời Phase 6 (chưa được xác nhận — không đóng điểm mở)
| Mục | Chính sách demo | Điểm còn mở |
| --- | --- | --- |
| Phạm vi chat | chỉ cùng đội, cùng trận; không kênh toàn trận/riêng | có cần chat toàn trận/lobby không |
| Giới hạn chat | UTF-8, ≤200 byte, không ký tự điều khiển, 5 tin/10 s/người, lịch sử client 30 tin, server không lưu | các con số |
| Sau khi hết trận | chat đóng (`GAME_OVER`) | có cho chat ở màn kết quả không |
| Ngắt kết nối | người chơi đánh dấu offline, trận tiếp tục, kho/tài nguyên đội giữ nguyên; **không reconnect** | có cần reconnect/phục hồi phiên |
| Đồng bộ | phiên bản công khai + resync theo yêu cầu (1/s) | — |

## Chính sách vùng tương tác (Movement & Interaction Bug Fix, 2026-12-08)
Đề bài chỉ nói người chơi "đến/đứng ở" mỏ hoặc lâu đài; việc bắt buộc đứng **đúng một ô** của bản đồ logic là cách cài đặt demo của Phase 4, không phải luật đã xác nhận. Vì sprite địa điểm chiếm nhiều ô lưới (lâu đài ≈ 13×7, mỏ ≈ 8×4 ô) nên người chơi thấy mình "đã chạm" địa điểm nhưng server vẫn từ chối Q. **Chính sách demo mới:** tương tác được khi khoảng cách Chebyshev từ người chơi tới địa điểm ≤ `GE_INTERACT_RADIUS` (= 4 ô, một nơi cấu hình ở `game_config.h`); nhiều địa điểm trong tầm thì chọn địa điểm **gần nhất** (hòa → chỉ số nhỏ hơn). Áp dụng nhất quán cho Q (câu đố mỏ/lâu đài), Shop, xây/phá bỏ phòng thủ và tấn công. Không tương tác từ xa. Server xác thực bằng `gm_site_near`, client gợi ý bằng đúng hàm đó. Không đổi giá, sản lượng, ATK/DEF hay luật chiếm/phá. Muốn quay lại luật cũ: đặt `GE_INTERACT_RADIUS 0`.
