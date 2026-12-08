# Câu hỏi bảo vệ và trả lời (bám theo mã nguồn)

**1. Tại sao dùng TCP?** Game cần lệnh/kết quả tin cậy và đúng thứ tự (mua, tấn công, chiếm lâu đài); mất hoặc đảo thứ tự gói sẽ sai trạng thái. Tải thấp (vài chục frame/giây/client) nên chi phí TCP chấp nhận được; `TCP_NODELAY` giảm trễ cho frame nhỏ (`worker.c`, `netutil.c`). UDP sẽ phải tự cài tin cậy.

**2. Tại sao dùng fork?** Mỗi trận là một tiến trình (`supervisor.c`): cô lập lỗi (crash một trận không ảnh hưởng trận khác — `test_worker_crash_is_isolated`), không chia sẻ bộ nhớ nên không race giữa các trận, và dễ giới hạn tài nguyên.

**3. Tại sao poll thay vì thread cho mỗi client?** Một Match Worker phục vụ ≤ 9 người bằng một vòng `poll` (`worker.c`); lệnh xử lý tuần tự nên không cần khóa quanh state game, hết race. Stress 99 client chỉ dùng CPU 2,7%. Thread-per-client thêm stack, khóa và deadlock mà không có lợi với tải này.

**4. Pthread dùng ở đâu?** Chỉ ở logging thread (`logger.c`, `pthread_create`), tạo sau fork trong mỗi worker; Supervisor đơn luồng để `fork` an toàn.

**5. Mutex/condvar dùng làm gì?** Bảo vệ hàng đợi vòng log: producer đẩy dòng log + `pthread_cond_signal`; consumer `pthread_cond_wait(&not_empty)`, lấy lô 32 dòng và ghi file ngoài mutex. Đầy hàng đợi: bỏ DEBUG/INFO, ghi đè WARN/ERROR; producer không bao giờ bị chặn bởi đĩa. TSan sạch.

**6. SCM_RIGHTS hoạt động thế nào?** `ipc_send_data` (`ipc.c`) gắn fd vào `cmsghdr` (`SOL_SOCKET/SCM_RIGHTS`) của `sendmsg` qua Unix socketpair; kernel tạo một fd mới tương ứng trong tiến trình nhận (`recvmsg`). Nhờ đó cả phòng đang kết nối được chuyển sang Match Worker mới mà client không bị ngắt; các byte đã đọc dở được gửi kèm (`leftover`).

**7. Tại sao không truyền thẳng struct C?** Khác padding, kích thước kiểu, endianness giữa máy; và struct không kiểm tra được độ dài/giá trị. Dự án dùng codec tường minh big-endian (`game_proto.c`, `lobby_proto.c`) và `cq_payload_valid` kiểm tra từng loại trước khi dùng.

**8. Xử lý partial read/write thế nào?** Đọc: `InBuf` (`netbuf.c`) cộng dồn byte; `cq_header_decode` trả `NEED_MORE` tới khi đủ 12 byte + payload; nhiều frame trong một lần đọc hoặc một frame chia nhiều lần đều đúng (`test-network`). Ghi: `OutQ` giữ `sent` của từng message; `EAGAIN` → đợi `POLLOUT` rồi tiếp tục.

**9. writev có lợi gì?** `outq_flush` gộp header+payload của nhiều message vào một syscall (tới `CQ_WRITEV_MAX` iovec), giảm syscall và số segment nhỏ, không cần sao chép vào một buffer lớn.

**10. Tránh zombie bằng cách nào?** SIGCHLD → self-pipe → vòng `poll` gọi `reap_children`: `waitpid(-1, WNOHANG)` trong vòng lặp tới hết (`supervisor.c`). Test đếm zombie sau khi trận kết thúc/crash (`test-game`, `test-lobby`, `stress-game`: 0 zombie).

**11. Nhiều người mua cùng lúc?** Mọi lệnh của một trận chạy tuần tự trong một vòng lặp; `game_buy` kiểm hết rồi mới trừ (nguyên tử), quỹ là số nguyên 64-bit nên không tràn. Test: hai người cùng đội mua đồng thời không chi vượt quỹ (`test_concurrent_buys_same_team`).

**12. Tránh cộng trùng tài nguyên?** Mỗi tick có chỉ số; `game_advance` chạy trước mọi lệnh và trả đúng các tick chưa trả (tick muộn trả bù từng tick, sau hết giờ không trả). `request_id` tăng nghiêm ngặt chống replay lệnh (`DUPLICATE`).

**13. Đồng bộ các client?** Snapshot khi vào trận/resync + delta công khai có số phiên bản `pub`; client bỏ sự kiện cũ, phát hiện thiếu và xin snapshot (≤ 1/s), áp snapshot nguyên tử (`client_model.c`, `match.c`). Test 9 người: trạng thái công khai giống hệt trên mọi client.

**14. Tại sao server phải authoritative?** Client không đáng tin: nếu client tự trừ tiền/di chuyển/chấm câu đố thì có thể gian lận. Client chỉ gửi ý định; server kiểm tra vị trí, quyền, kho, DEF/ATK. Đáp án đúng không bao giờ nằm trong payload (có test độ dài chính xác).

**15. Giới hạn hiện tại?** Không TLS và **không xác thực danh tính** (nickname chỉ là tên hiển thị, ai cũng dùng được tên còn trống), không reconnect, chat chỉ trong đội và không lưu, các luật mở dùng chính sách demo, đo hiệu năng chỉ loopback ≤ 99 client, chưa chạy thật 4 giờ, Sixel chưa kiểm tra trên Windows Terminal thật.

**16. Client chậm xử lý ra sao?** `OutQ` giới hạn + `--stall-ms`: kết nối đó bị đóng, trận và người khác không ảnh hưởng (`test_slow_client_does_not_block_match`: p95 ≤ 1 ms cho client khác).

**17. Frame lỗi/độc hại?** Magic/version/type/length sai bị từ chối ngay ở header, không cấp phát theo length khai báo; payload sai dạng → lỗi lệnh; fuzz 5000 frame không crash (`test-security`).

**18. SQL injection?** Không còn cơ sở dữ liệu SQL (đã gỡ SQLite); nickname chỉ nằm trong bộ nhớ và bị chặn dấu nháy/chấm phẩy/ký tự điều khiển/ANSI/bidi. Test `test-names`, `test-security` với `' OR '1'='1`, `; DROP TABLE`.

**19. Nickname/phiên được quản lý thế nào?** Guest Session: server cấp Player ID, nickname duy nhất không phân biệt hoa/thường giữ ở Lobby Worker; Supervisor lưu `MemberRec` để Lobby mới biết các tên đang ở trong trận (`IPC_MEMBER_SYNC`); tên được giải phóng khi ngắt kết nối, hết trận hoặc Match Worker chết.

**20. Ngắt kết nối giữa trận?** Người chơi chuyển offline (`PLAYER_MOVED connected=0`), phiên quiz bị hủy, kho/tài nguyên thuộc đội nên còn nguyên, trận tiếp tục. Chưa có reconnect.

**21. Hai đội cùng chiếm một lâu đài?** Tuần tự: đội đến trước đổi chủ, `version` tăng và hủy phiên quiz đang mở; đội sau nhận `NO_QUIZ` (`test_castle_quiz_race_over_tcp`).

**22. Chống chèn ký tự điều khiển/ANSI?** `gp_chat_text_ok` và validate tên: từ chối C0/DEL/C1/bidi, UTF-8 sai; client không in thẳng dữ liệu thô.

**23. Server tắt êm thế nào?** SIGTERM/SIGINT → `on_signal` → Supervisor báo `IPC_STOP`, đợi worker thoát, join logger; thoát mã 0 (`test_graceful_shutdown`, `test_shutdown_with_running_match`).

**24. Lobby Worker chết thì sao?** Supervisor khởi động lại cho client kế tiếp; phòng/phiên chưa vào trận mất (`test_lobby_crash_is_recoverable`); trận đang chạy không ảnh hưởng.

**25. Tại sao tách Supervisor khỏi việc đọc socket?** Chỉ một tiến trình đọc mỗi socket tại một thời điểm → không race đọc giữa cha/con; Supervisor chỉ `accept4` và chuyển fd.

**26. `poll` biết lúc nào chạy tick?** `WorkerOps.next_deadline` trả mốc tick/hạn trận gần nhất; timeout của `poll` = khoảng còn lại; không sleep/busy-wait.

**27. Giới hạn kích thước?** Payload ≤ 64 KiB, chat ≤ 200 byte, hàng đợi gửi có trần, số worker/client có trần (`--max-workers/--max-clients`).

**28. Sixel vs Half Block?** Sixel gửi ảnh RGB (đẹp hơn) khi terminal hỗ trợ; Half Block dùng ký tự ▀ với màu nền/chữ. Tự phát hiện hoặc `--renderer`. Logic UI/ncurses như nhau.

**29. Đo hiệu năng thế nào?** `make stress-game` (tests/stress_game.c): nhiều trận 3×3 song song, ~10 lệnh/client/s, đo p50/p95/p99, CPU/RSS/fd/zombie từ `/proc`. Kết quả 99 client: p99 3 ms, CPU 2,7%, RSS 27 MiB (loopback).

**30. Thông số chính thức vs demo?** Chính thức: trận 4 giờ, tick 30 s (mặc định khi không truyền tham số). Demo: `--tick-ms`, `--match-ms` chỉ rút gọn thời gian, không đổi luật; không có cheat command trong giao thức.
