# Kịch bản demo bảo vệ (10–15 phút)

## Chuẩn bị (trước giờ bảo vệ)
```sh
make all
rm -f data/conquest.db                           # (tùy chọn) bắt đầu với DB trống
# Server DEMO NHANH - KHÔNG phải cấu hình chính thức (chính thức: không có 2 tham số này = tick 30 s, trận 4 giờ)
build/cq_server --port 5555 --tick-ms 2000 --match-ms 1200000 --log-dir build/logs
```
Mở 4 terminal client (hai đội, mỗi đội 2 người): `build/cq_term --port 5555 --renderer=halfblock` (dùng `--renderer=sixel` nếu terminal hỗ trợ; Sixel của máy demo chưa được kiểm tra trong repo — thử trước). Một terminal thứ sáu để chạy `ps/ss/strace`. Với tick 2 s: +30 gỗ/+15 đá/+5 sắt mỗi 2 s cho mỗi quyền; ước tính (chưa đo bằng đồng hồ) Fence (200 gỗ, 50 đá) cần vài chục giây, Ballista (1500 gỗ, 200 sắt) cần khoảng 2–4 phút nếu đội có 2–3 quyền gỗ. Hãy tập dượt một lần trước khi bảo vệ và chỉnh `--tick-ms` (1000–3000) cho vừa thời gian. Smoke test `tools/ui_combat_smoke.sh` đã chạy được toàn bộ vòng này với tick 1000 ms.

## Kịch bản
| Phút | Việc | Nói gì |
| --- | --- | --- |
| 0–2 | Giới thiệu đề tài, sơ đồ `TECHNICAL_OVERVIEW.md` §1 | Client–Server, server authoritative, Supervisor/Lobby/Match Worker |
| 2–3 | Khởi động server (lệnh trên); ở terminal phụ `pstree -p $(pgrep -o cq_server)` | Supervisor đơn luồng + Lobby Worker (fork) |
| 3–5 | 4 client gõ nickname + PLAY GAME, người 1 `C` tạo phòng, người khác `Enter` vào, `T`→`1`/`2` chọn đội, `R` Ready, host `Enter` | Guest Session + Lobby ở Lobby Worker; `pstree` lại: **xuất hiện Match Worker** (fork khi Start) |
| 5–6 | Cho thấy `ss -tnp \| grep 5555` và `ls /proc/<match_pid>/fd` | Socket người chơi nay thuộc Match Worker: **SCM_RIGHTS** |
| 6–8 | Đội 1 đi tới M1, `Q`→`1` Gỗ, trả lời; `Q`→`2` Đá. Quan sát tài nguyên tăng ở **mọi** client | Quiz → quyền khai thác → tick; đồng bộ `RESOURCE_UPDATED` |
| 8–9 | Đội 1 vào C1, `Q` trả lời câu khó để chiếm; nhìn Leaderboard/vàng trên cả hai đội | Chiếm lâu đài, +5 vàng/tick, câu hỏi đổi |
| 9–10 | Đội 1 `F` mua Fence, `B`→`1`→`E` xây; đội 2 thấy `DEF 200` ở C1 | Shop/Kho/Xây; server trừ tiền (client không tự trừ) |
| 10–12 | Đội 2 khai thác đủ Ballista (`F`, `5`), tới C1, `B`→`5`→`T` tấn công; rồi `Q` chiếm C1 | ATK 1000 ≥ DEF 200; vũ khí dùng một lần; chiếm lại |
| 12 | Chat: `Enter` gõ tin trong đội 1; đội 2 không thấy | Chat theo đội, server gán danh tính |
| 12–13 | Tắt đột ngột một client (đóng terminal) | Người đó thành offline, trận không sập; `pstree` vẫn còn Match Worker |
| 13–14 | (Chạy sẵn tab khác hoặc đợi hết `--match-ms` nhỏ) kết quả cuối | Xếp hạng vàng→sắt→đá→gỗ |
| 14–15 | Hỏi đáp; `make test-all` đã chạy trước, mở `STATUS.md` | Kết quả test, hạn chế |

Để xem **kết quả cuối** mà không chờ 20 phút, chạy trận thứ hai ở server khác: `build/cq_server --port 5556 --tick-ms 1000 --match-ms 90000` (90 s).

## Chứng minh kỹ thuật (terminal phụ)
```sh
SUP=$(pgrep -o cq_server)
pstree -p $SUP                          # fork: Supervisor -> Lobby Worker, Match Worker; mỗi trận một tiến trình
ps -o pid,ppid,stat,cmd --ppid $SUP     # không có trạng thái Z (zombie) sau khi trận kết thúc/ client rời
ls /proc/$SUP/task | wc -l              # Supervisor: 1 luồng
ls /proc/<pid_worker>/task              # worker: 2 luồng (chính + logging thread, pthread)
ss -tnp | grep 5555                     # kết nối TCP; sau Start, socket thuộc pid của Match Worker
sudo strace -f -p $SUP -e trace=poll,accept4,fork,clone,sendmsg,recvmsg,writev 2>&1 | head -40
```
- **poll / accept4 / fork:** hiện trong strace Supervisor khi có client mới / bấm Start.
- **sendmsg/recvmsg + SCM_RIGHTS:** strace cho thấy `sendmsg(... SCM_RIGHTS ...)` ở Lobby/Supervisor và `recvmsg(... SCM_RIGHTS ...)` ở Match Worker lúc Start.
- **writev:** `strace -f -p <pid_match_worker> -e trace=writev` khi các client di chuyển.
- **Nhiều Match Worker độc lập:** tạo phòng thứ hai với 2 client khác và Start; `pstree` có hai Match Worker; di chuyển ở trận này không xuất hiện ở trận kia. `kill -9 <pid một Match Worker>` chỉ làm trận đó kết thúc (test: `test_worker_crash_is_isolated`).
- **Disconnect không sập trận:** đóng một client; các client còn lại vẫn nhận cập nhật, người đó hiện offline.
- **Graceful shutdown:** Ctrl-C server → log "stopped cleanly", `pgrep cq_server` rỗng.
- (`strace`/`sudo` có thể không có trong môi trường demo; nếu vậy dùng `pstree`, `ss`, `/proc`.)

## Khi gặp sự cố
Xem mục Troubleshooting trong README. Không có lệnh cheat; muốn nhanh hơn phải giảm `--tick-ms`/`--match-ms` khi khởi động server.
