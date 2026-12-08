# Requirements Traceability (Phase 8.1)

Nguồn yêu cầu: `REQUIREMENTS.md` (mục "Yêu cầu đã nêu", bảng vật phẩm) và danh mục kiểm tra Phase 8. **Chính thức** = nêu trong đề; **Demo** = chính sách tạm thời chưa được xác nhận (xem `REQUIREMENTS.md`, các mục "Quyết định tạm thời"). Trạng thái: ✔ có triển khai + bằng chứng tự động; ◐ có triển khai nhưng một phần dựa trên chính sách demo hoặc bằng chứng không tự động; ✘ chưa đạt.

| Mã | Yêu cầu | Triển khai | Bằng chứng | TT | Ghi chú / hạn chế |
| --- | --- | --- | --- | --- | --- |
| R1 | Phiên người chơi (Guest Session, nickname) | `lobby.c`, `lobby_proto.c` (`lb_normalize_name`), `supervisor.c` (`MemberRec`) | `test-lobby` (names 48 + integration 229), `test-security` | ◐ | Cách vào game là chính sách demo (#7); **danh tính không được xác minh**, không TLS. |
| R2 | Phòng, chia đội, tối đa 3 người/đội, Ready, Start | `rooms.c`, `lobby.c`, `lobby_config.h` (`LB_TEAM_SIZE`=3) | `test-lobby` (rooms 130 check) | ◐ | Số đội = 3, số người tối đa 9: chính sách demo (#6). |
| R3 | Bàn giao cả phòng sang Match Worker | `supervisor.c`, `ipc.c`, `lobby.c`, `match.c` | `test-lobby` (hand-off, rò fd/zombie) | ✔ | |
| R4 | 6 mỏ M1–M6, 3 lâu đài C1–C3 | `game_map.c` (`GM_MINES`, `GM_CASTLES`) | `test-game` | ✔ | Kích thước/địa hình bản đồ là chính sách demo (#8). |
| R5 | Ngân hàng đúng 100 câu đố vui tiếng Việt | `assets/questions/questions.vi.txt` (sinh bởi `tools/build_questions.py`), `qbank.c` | `test-game` (nạp + kiểm đủ 100, đáp án không lộ trong payload) | ◐ | Nội dung do dự án soạn (#10), chưa được giảng viên duyệt. |
| R6 | Khai thác gỗ/đá/sắt bằng quiz | `game.c` (`game_interact`/`game_answer`) | `test-game`, `test-combat` full loop | ✔ | |
| R7 | Tick 30 s: +30 gỗ, +15 đá, +5 sắt cho đội có quyền | `game.c` (`game_advance`), `game_config.h` | `test-game` (tick, tick muộn, biên) | ◐ | Quyền vĩnh viễn trong trận, thuộc đội: chính sách demo (#2). |
| R8 | Shop + Inventory | `items.c` (nguồn duy nhất), `game.c` (`game_buy`), `match.c`, UI Shop/Kho | `test-combat`, `test-combat-net` (mua đồng thời) | ◐ | Kho dùng chung theo đội, mua chỉ tại lâu đài: demo (#5). |
| R9 | Đúng 7 vật phẩm, giá/chỉ số theo đề | `items.c` | `test-combat` (so khớp bảng), `COMBAT_DESIGN.md` §2 | ✔ | |
| R10 | Xây phòng thủ, mỗi lâu đài một vật phẩm; thay phải hủy cái cũ | `game.c` (`game_build`, `game_remove_defense`) | `test-combat` | ✔ | Phá bỏ không hoàn tiền: demo (#4). |
| R11 | Tấn công: phá được khi ATK ≥ DEF; vũ khí dùng một lần | `game.c` (`game_attack`) | `test-combat` | ◐ | Tấn công thất bại vẫn tiêu thụ vũ khí; không đổi chủ ngay: demo (#3). |
| R12 | Chiếm lâu đài bằng câu hỏi khó, đổi câu khi đổi chủ | `game.c` (castle quiz) | `test-combat`, `test-multiplayer` (hai đội đáp đồng thời) | ◐ | Chỉ chiếm khi không còn phòng thủ: demo (#3). |
| R13 | +5 vàng/30 s mỗi lâu đài | `game.c` (`pay_tick`) | `test-combat` | ✔ | Không hồi tố (demo). |
| R14 | Xem tài nguyên đội khác, DEF lâu đài | snapshot + `RESOURCE_UPDATED`, `CASTLE_STATE_UPDATED` | `test-multiplayer` | ◐ | Kho vật phẩm đội khác ẩn (demo, #11). |
| R15 | Đồng bộ multiplayer | `match.c` (`Match.pub`), `client_model.c` | `test-multiplayer` (9 người), TSan | ✔ | |
| R16 | Chat | `match.c` (`do_chat`) | `test-multiplayer`, `ui_multiplayer_smoke.sh` | ◐ | Chỉ cùng đội, 5 tin/10 s, không lưu: demo (#11). |
| R17 | Trận 4 giờ | `game_config.h` `GE_MATCH_MS` (mặc định) | `test-game` (đồng hồ giả, biên cuối trận) | ◐ | Chưa chạy thật 4 giờ liên tục; kiểm bằng đồng hồ giả/tăng tốc. Kết thúc chỉ do hết giờ (#12). |
| R18 | Leaderboard + kết quả cuối | `gp_rank`, `MATCH_FINISHED`, popup kết quả | `test-game`, `test-combat`, smoke UI | ◐ | Tiêu chí thứ 4 (gỗ vs đồng) **vẫn mở** (#1). |
| R19 | TCP, framing, partial I/O | `protocol.c`, `netbuf.c`, `netutil.c` | `test-network` 163 | ✔ | |
| R20 | `fork`, `pthread`, `poll`, non-blocking, `writev`, `SCM_RIGHTS`, signal | `supervisor.c`, `worker.c`, `logger.c`, `netbuf.c`, `ipc.c` | `test-network`, `test-lobby`, ASan/TSan | ✔ | Mục 6 của `TECHNICAL_OVERVIEW.md`. |
| R21 | Backpressure / client chậm | `OutQ`, `--stall-ms` | `test-network`, `test-multiplayer` | ✔ | |
| R22 | Giao diện Terminal (Main Menu, Login, Lobby, Teams, Instructions, Battlefield, Quiz, Inventory, Shop, Chat, Result) | `src/ui/*`, `src/client/ui_client.c` | smoke tmux (Half Block), `test-hires` | ◐ | Sixel **chưa kiểm tra trên Windows Terminal thật** trong các phase này; README Phase 1 ghi nhận một lần kiểm do bên khác thực hiện, không có bằng chứng lưu trong repo. |
| R23 | Bảo mật đầu vào | `protocol.c` (`cq_payload_valid`), validate ở lobby/match | `test-security` 62 | ✔ | Không TLS. |
| R24 | Ổn định: fd, zombie, shutdown | `supervisor.c` (self-pipe + `waitpid`), tests fd | `test-game`, `test-lobby`, `stress-game` | ✔ | |
| R25 | Build/chạy theo README | `Makefile`, `README.md` | `make clean && make all` sạch (Phase 8) | ✔ | |

**Chưa đạt / chưa xác nhận:** (a) tiêu chí xếp hạng thứ 4 và các luật mở #1–#12 dùng chính sách demo; (b) Sixel trên Windows Terminal thật; (c) chưa chạy thật một trận 4 giờ; (d) chưa có TLS; (e) chưa có reconnect; (f) Phase 3–7 chưa được người dùng nghiệm thu chính thức.
