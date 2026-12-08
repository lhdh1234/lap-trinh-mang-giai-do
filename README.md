# Conquest

## Hướng dẫn nhanh (bản bàn giao Phase 8)

**Môi trường:** Linux hoặc WSL Ubuntu, GCC (C11), `make`; terminal UTF-8 256 màu (≥ 100×30). Windows: chạy trong WSL.

**Cài dependency** (thực tế dùng): `build-essential`, `libncurses-dev` (ncursesw), `libpng-dev` (nạp sprite), tùy chọn `tmux` (smoke test UI), `strace`/`psmisc` (demo). Từ bản Guest Session **không còn** cần SQLite/libsodium.
```sh
sudo apt update
sudo apt install build-essential libncurses-dev libpng-dev tmux
```
Không còn bước tải dependency ngoài: `tools/fetch_deps.sh` đã bị gỡ cùng SQLite/libsodium.

**Build:** `make clean && make all` → `build/cq_server`, `build/cq_term` (client thật), `build/ui_demo` (UI mock ngoại tuyến), `build/cq_client`, `build/cq_stress`.

**Chạy server** (cấu hình **chính thức**: trận 4 giờ, tick 30 s):
```sh
build/cq_server --port 5555                 # chỉ nghe 127.0.0.1
build/cq_server --port 5555 --bind 0.0.0.0  # cho máy khác trong LAN (mở firewall port này)
```
**Demo nhanh** (rút gọn thời gian, *không phải* luật chính thức): `build/cq_server --port 5555 --tick-ms 2000 --match-ms 1200000`.

**Chạy client** (mỗi người chơi một terminal; máy khác dùng IP của server):
```sh
build/cq_term --host 127.0.0.1 --port 5555 [--renderer=auto|sixel|halfblock] [--debug]
```
`auto` dùng Sixel nếu terminal hỗ trợ, nếu không dùng Half Block (`--renderer=halfblock` để ép). **Offline UI demo:** `build/ui_demo` (chạy từ thư mục gốc để nạp `assets/sprites`).

**Test:** `make test-all` (network, lobby, game, combat, multiplayer, security, hires; vài phút); sanitizer: `make test-asan test-combat-asan test-multiplayer-asan test-security-asan`, TSan: `make test-tsan test-combat-tsan test-multiplayer-tsan`; tải gameplay: `make stress-game`; UI smoke (cần tmux): `tools/ui_combat_smoke.sh`, `tools/ui_multiplayer_smoke.sh`.

**Troubleshooting**
- Không còn lỗi `sodium.h`/`sqlite3.h`: server không dùng hai thư viện này nữa.
- Client báo không kết nối: kiểm tra server đang chạy, đúng `--port`, và `--bind 0.0.0.0` nếu khác máy; `ss -tlnp | grep 5555`.
- `bind: Address already in use`: đổi `--port` hoặc dừng server cũ.
- "too many attempts": giới hạn tạo phiên guest 40 lần/phút/IP — chờ hoặc khởi động server với `--join-limit N`.
- Hình Battlefield lỗi/chậm: thử `--renderer=halfblock`; terminal nhỏ hơn 100×30 sẽ thu gọn bố cục.
- Reset tài khoản: xóa `data/conquest.db`.
- Chưa có TLS: chỉ dùng tài khoản thử trên localhost/LAN tin cậy.

**Tài liệu:** [`docs/USER_GUIDE.md`](docs/USER_GUIDE.md) (cách chơi, phím), [`docs/TECHNICAL_OVERVIEW.md`](docs/TECHNICAL_OVERVIEW.md) (kiến trúc + kỹ thuật mạng), [`docs/DEMO_GUIDE.md`](docs/DEMO_GUIDE.md), [`docs/DEFENSE_QA.md`](docs/DEFENSE_QA.md), [`docs/PROJECT_REPORT.md`](docs/PROJECT_REPORT.md), [`docs/TRACEABILITY.md`](docs/TRACEABILITY.md), [`docs/STATUS.md`](docs/STATUS.md) (trạng thái và kết quả test). Phần dưới là ghi chú chi tiết theo từng phase (tiếng Anh/Việt).

---

- **Phase 1** — runnable ncursesw Battlefield UI mock (`make ui-demo`); mock data only.
- **Phase 2** — network core: TCP server with fork-based Match Workers, framed protocol, `poll`, async logger, and a demo client (see [Network core](#network-core-phase-2)).
- **Phase 3** — accounts, lobby, rooms, teams, Ready/Start and the hand-off of a whole room to one Match Worker, with a real networked Terminal UI (`make term`). See [Authentication & Lobby](#authentication--lobby-phase-3) for the step-by-step multi-player demo.

## Build and run (WSL Ubuntu)

Install the build dependencies once:

```sh
sudo apt update
sudo apt install build-essential libncurses-dev libpng-dev
```

From the project root:

```sh
make ui-demo
./build/ui_demo
```

The program loads its PNGs from `assets/sprites`, so launch it from the repository root. In Windows Terminal, the equivalent WSL command is:

```powershell
wsl.exe -d Ubuntu -- bash -lc "cd /mnt/c/Users/OS/Downloads/ltm && ./build/ui_demo"
```

For a different checkout location, change the `cd` path. A UTF-8 locale and a 256-color terminal give the best result. The renderer falls back to the terminal's available colors and ASCII pixel marks when needed.

## Graphics backends

The Battlefield is drawn with **Sixel** (a real RGB pixel framebuffer, one image) when the terminal reports Sixel support (Windows Terminal ≥1.22; verified on 1.25.3131.0). Otherwise it falls back to ncursesw **Half Block**. ncurses still owns the HUD, panels, popups and input.

```sh
make ui-demo
./build/ui_demo --debug                    # auto-detect; shows backend, cell size, framebuffer, sprite sizes
./build/ui_demo --renderer=sixel --debug   # force Sixel
./build/ui_demo --renderer=halfblock       # force the fallback
```

Windows Terminal one-liner (Sixel, with debug line):

```powershell
wsl.exe -d Ubuntu -- bash -lc "cd /mnt/c/Users/OS/Downloads/ltm && make ui-demo && ./build/ui_demo --debug"
```

No `libsixel-dev` is needed (the encoder is in `src/ui/sixel.c`). If a Vietnamese Telex input method is active, `ww/aa/dd` are rewritten before reaching the app; use arrow keys or switch to English input.

Test helpers: `tools/sixel_probe.py COLS ROWS` (pty, saves the Sixel stream; decode with `sixel2png`) and `tools/pty_drive.py FLAG "2:UUUUUUU,5:E,8:X"` (runs the app inside the real terminal it is launched from and injects keys). Windows Terminal screenshots: `build/screenshots/wt-sixel-*.png`.

## Controls

- `W A S D` or arrow keys: move
- `Q`: open the mine quiz while at a mine
- `F`: open the defense shop while at a castle
- `B`: open or close inventory
- `Enter`: open chat; press Enter again to send the mock message
- `Esc`: close the active popup, or exit the demo

## Pixel Art

The app reads original RGBA sprites from `assets/sprites/`. To regenerate them, install Pillow and run:

```sh
sudo apt install python3-pil
python3 tools/generate_assets.py
```

Sprites are authored at several native sizes (`castle-0-26.png`, ...). The renderer picks the largest size that fits the board and draws it 1:1 on a pixel canvas, then outputs it with ncursesw Half Block characters (fallback backend); nothing is scaled. The Sixel backend uses the same sprites, enlarged only by integer factors. The 27-colour palette is written into xterm slots 16–42 and restored on exit (set `CONQUEST_NO_PALETTE=1` to use nearest 256 colours instead). Details and rejected backends (Sixel, Kitty, Chafa): [`docs/GRAPHICS_DESIGN.md`](docs/GRAPHICS_DESIGN.md). The screenshots in `build/` are decoded from colored tmux captures of the running UI; they are visual checks, not static backgrounds used by the app.

Current preview captures:

- Wide pseudo-terminal: [`build/conquest-wide-preview.png`](build/conquest-wide-preview.png)
- Castle context panel: [`build/conquest-c1-context-preview.png`](build/conquest-c1-context-preview.png)
- 100×30 pseudo-terminal: [`build/conquest-100x30-preview.png`](build/conquest-100x30-preview.png)
- Compact 80×24 pseudo-terminal: [`build/conquest-80x24-preview.png`](build/conquest-80x24-preview.png)

## Multiplayer (Phase 6)
```sh
make test-multiplayer              # 9 người / 3 đội, chat đội, phiên bản + resync, ngắt kết nối, lệnh quanh hạn trận, client chậm
make test-multiplayer-asan         # cùng bộ test dưới ASan + UBSan
make stress-game                   # đo gameplay 9/45/99 client (STRESS_CLIENTS="9 45", STRESS_SECONDS=12)
tools/ui_multiplayer_smoke.sh      # 3 client terminal thật (tmux, Half Block)
```
Demo 3 đội × 9 người: chạy server `build/cq_server --port 5555 --tick-ms 30000 --match-ms 1800000`; mở 9 terminal `build/cq_term --host <ip> --port 5555`; mỗi người gõ nickname ở Main Menu rồi **PLAY GAME**; người 1 tạo phòng, 8 người còn lại vào; mỗi đội 3 người chọn đội (T), tất cả Ready (R), chủ phòng Enter để bắt đầu. Trong trận, **Enter** mở chat đội (chỉ đồng đội thấy). Chi tiết: [`docs/MULTIPLAYER_DESIGN.md`](docs/MULTIPLAYER_DESIGN.md).

## Network core (Phase 2)

Linux/WSL only (POSIX sockets, `poll`, `fork`, `pthread`). The Phase 2 echo server needs nothing beyond `build-essential`; the server no longer links SQLite or libsodium (guest sessions replaced accounts). `build/cq_server --mode echo` is the exact Phase 2 behaviour.

```sh
make server client stress          # build/cq_server, build/cq_client, build/cq_stress
build/cq_server --port 5555 --per-worker 2 --log-dir build/logs
build/cq_client --port 5555 --name alice    # commands: ping | echo <text> | quit
make test-network                  # protocol + logger unit tests and server integration tests
make test-asan                     # same under AddressSanitizer + UBSan
make test-tsan                     # logger and server under ThreadSanitizer
build/cq_stress --port 5555 --clients 100 --rounds 200 --server-pid <pid>
```

Server options: `--bind --port --max-clients --max-workers --per-worker --handshake-ms --idle-ms --stall-ms --worker-idle-ms --shutdown-ms --log-dir`. Stop with Ctrl-C or SIGTERM (graceful). Protocol: [`docs/PROTOCOL.md`](docs/PROTOCOL.md); design, technique-to-code map and demo guide: [`docs/NETWORK_DESIGN.md`](docs/NETWORK_DESIGN.md); measured results: [`docs/STATUS.md`](docs/STATUS.md).

## Authentication & Lobby (Phase 3)

**Security limit, read first:** there is **no TLS and no authentication**. A nickname is only a display name chosen by the player; identity is not verified and anyone may use any free name. Use localhost or a trusted LAN only.

### Dependencies

```sh
sudo apt install build-essential libncurses-dev libpng-dev tmux
```

No third-party downloads are needed any more (SQLite/libsodium and `tools/fetch_deps.sh` were removed together with the password system).

### Build

```sh
make all            # ui-demo (mock only), server, client (Phase 2 CLI), stress, term (real client)
make server term    # just what the demo needs
```

`build/ui_demo` is still the offline mock. `build/cq_term` is the real client. The account database defaults to `data/conquest.db` (created on demand, ignored by Git, delete it to reset all accounts).

### Multi-player demo (3 terminals, one machine)

```sh
# Terminal 1 - server (lobby mode is the default)
build/cq_server --port 5555 --log-dir build/logs

# Terminals 2 and 3 - two players (run from the repo root so sprites load)
build/cq_term --port 5555
build/cq_term --port 5555
```

1. **Enter a nickname** (Main Menu → type the Player Name, 3-20 characters, Vietnamese accents allowed → **PLAY GAME**). The server creates a guest session and opens the Lobby. On the second terminal use another name; a name already in use is refused (`NAME_ALREADY_IN_USE`).
2. Terminal 2: **C** to create a room (e.g. "Iron Keep"). Terminal 3 sees it appear in the Lobby without refreshing; select it and press **Enter**.
3. Both: **T**, then **1/2/3** to pick a team (max 3 per team; Red/Blue/Purple). The 2 players must end up in different teams (a match needs 2+ teams).
4. Both: **R** to become Ready (the host too). Changing team clears Ready.
5. Host only sees `[Enter] START MATCH`. Press it: both clients jump to the Battlefield, whose header shows the server-given **Match #id, Player and Team**. In another shell `pstree -p <server pid>` shows one Match Worker holding both connections.
6. **Esc** leaves the match (closes the connection). When everyone has left, the Match Worker exits.

Useful extras: `--host 192.168.x.y` for LAN play; a third terminal in the same room tests "full team" (4th player in a team is refused) and host migration (host presses L). `--renderer=halfblock` forces the fallback backend. Kill the server while a client is open: the client returns to the Main Menu with a `Disconnected` notice (it never hangs).

Scripted check of the same flow with two real clients in tmux: `tools/ui_smoke.sh`; disconnect behaviour: `tools/ui_disconnect.sh`.

### Tests

```sh
make test-lobby        # room/team logic (130 checks), accounts (35), lobby + hand-off integration (204)
make test-lobby-asan   # same under ASan + UBSan
make test-lobby-tsan   # server under TSan, integration tests against it
make test-network      # Phase 2 regression (uses --mode echo)
```

Design: [`docs/LOBBY_DESIGN.md`](docs/LOBBY_DESIGN.md); messages: [`docs/PROTOCOL.md`](docs/PROTOCOL.md); UI: [`docs/UI_DESIGN.md`](docs/UI_DESIGN.md); results and limits: [`docs/STATUS.md`](docs/STATUS.md). Phase 3 has no game engine: the Battlefield after a match start is the mock board plus the server-provided identity.

## Game Engine (Phase 4)

Server-authoritative mining game on top of the lobby: walk to a mine, answer a (Vietnamese) quiz question, your **team** gains the mining right and is paid every 30 seconds (+30 wood / +15 stone / +5 iron per right). The match lasts 4 hours. Not in this phase (shown as "chưa triển khai"): castles, gold, shop, defence, combat, chat. Design: [`docs/GAME_ENGINE_DESIGN.md`](docs/GAME_ENGINE_DESIGN.md); messages: [`docs/PROTOCOL.md`](docs/PROTOCOL.md); provisional rules: [`docs/REQUIREMENTS.md`](docs/REQUIREMENTS.md) ("Quyết định tạm thời Phase 4").

```sh
make server term
build/cq_server --port 5555 --log-dir build/logs                 # real timing: 30 s tick, 4 h match
build/cq_server --port 5555 --tick-ms 5000 --match-ms 300000    # demo timing: 5 s tick, 5 min match
```

Server options added in Phase 4: `--questions FILE` (default `assets/questions/questions.vi.txt`; the server refuses to start if the bank is not exactly 40 easy + 40 medium + 20 hard valid questions), `--tick-ms`, `--match-ms`, `--move-cooldown-ms`.

### Two-player mining demo

1. Start the server (demo timing above) and two clients: `build/cq_term --port 5555` in two terminals. Register two accounts, create/join a room, pick **different** teams, both press `R`, host presses `Enter`.
2. Both Battlefields show the other player's knight (team colour) and the server clock in the header. Player A: walk with `WASD`/arrows to a mine (e.g. M1 at the top-left), the side panel lists `[1] Wood [2] Stone [3] Iron`.
3. Press `Q`, then `1`: a wood question appears. Answer with `A`-`D` (or `1`-`4`). A wrong answer costs nothing and the next `Q` gives another question. A correct one prints "Đúng! Đội N được khai thác …" and the panel shows "đã có quyền".
4. On **both** screens the Leaderboard wood column of A's team grows by 30 at every tick, and the Match Log prints `Đội 1: +30 gỗ`. Player B can mine a different mine/resource for its own team.
5. When the clock reaches 00:00:00 the Match Log says the match is over, the rank is shown, and moves/answers are refused. `Esc` leaves.

Scripted version with two real clients in tmux (Half Block): `tools/ui_game_smoke.sh`.

### How the timer is tested without waiting 4 hours

Unit tests drive the engine with a fake clock (`tests/test_game.c`: a full 4-hour match, late ticks, ticks exactly at the boundaries). Integration tests start the real server with `--tick-ms 400 --match-ms 6000` and two real TCP clients (`tests/test_match.c`).

```sh
make test-game         # test_game (unit: map, bank, state, move, quiz, mining, tick, timer, codecs) + test_match (2 real clients)
make test-game-asan    # same under ASan + UBSan
make test-game-tsan    # server under TSan
```

## Castle & Combat (Phase 5)

Chiếm lâu đài bằng câu đố khó, thu vàng, mua vật phẩm, xây phòng thủ, tấn công. Thiết kế: [`docs/COMBAT_DESIGN.md`](docs/COMBAT_DESIGN.md); giao thức: [`docs/PROTOCOL.md`](docs/PROTOCOL.md); luật chưa xác nhận (chính sách demo): [`docs/REQUIREMENTS.md`](docs/REQUIREMENTS.md).

| Vật phẩm | DEF/ATK | Gỗ | Đá | Sắt |
| --- | --- | --- | --- | --- |
| Fence | DEF 200 | 200 | 50 | 0 |
| Wood Wall | DEF 1000 | 1000 | 100 | 100 |
| Stone Wall | DEF 3000 | 200 | 1000 | 200 |
| Legend Wall | DEF 8000 | 1000 | 2000 | 1000 |
| Ballista | ATK 1000 | 1500 | 0 | 200 |
| Catapult | ATK 3000 | 400 | 1500 | 300 |
| Cannon | ATK 8000 | 500 | 2500 | 1800 |

**Luật:** mỗi lâu đài đang chiếm cho chủ +5 vàng mỗi 30 s. Phá phòng thủ khi **ATK >= DEF**; vũ khí dùng một lần (demo: tấn công hợp lệ nhưng ATK < DEF vẫn tiêu thụ vũ khí). Phá tường **không** tự chiếm: sau đó phải trả lời câu đố khó. Kho dùng chung cả đội (chính sách demo). Xếp hạng: vàng → sắt → đá → gỗ (điểm mở #1 chưa xác nhận).

**Chạy:** `make server term`, rồi `build/cq_server --port 5555 --tick-ms 2000 --match-ms 900000` và hai terminal `build/cq_term --port 5555` (hai đội khác nhau). Phím trong lâu đài: `Q` câu đố chiếm, `F` Shop (`1–7` mua, `+` đổi số lượng), `B` Kho (`1–7` chọn, `Enter` dùng), `E` xây, `X` phá bỏ, `T` tấn công, `Esc` đóng/rời.

**Demo vòng đầy đủ nhanh:** (1) Đội A và B cùng đi tới M1, khai thác gỗ + đá (A) / gỗ + sắt (B); (2) A đi tới C1, `Q`, trả lời đúng để chiếm; B chiếm C2 — vàng +5 mỗi tick; (3) khi đủ tài nguyên, A đứng ở C1: `F`, `1` mua Fence; `B`, `1`, `Enter` xây (DEF 200 hiện trên cả hai màn hình); (4) B chờ đủ 1500 gỗ + 200 sắt, ở lâu đài của B: `F`, `5` mua Ballista; đi tới C1: `Q` bị chặn ("còn phòng thủ"); `B`, `5`, `Enter` tấn công → phá; (5) `Q` trả lời câu khó → B chiếm C1; hết giờ → màn hình kết quả.

```sh
make test-combat         # unit (catalog, castle, gold, shop, defence, combat matrix, result) + 2-3 client TCP thật
make test-combat-asan    # cùng bộ test dưới ASan + UBSan
make test-combat-tsan    # server dưới TSan
make test-hires          # ảnh Sixel ngoài màn hình đổi theo chủ/phòng thủ (không phải test terminal thật)
tools/ui_combat_smoke.sh # hai client tmux (Half Block)
```
