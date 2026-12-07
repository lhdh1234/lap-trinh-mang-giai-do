# Conquest

- **Phase 1** — runnable ncursesw Battlefield UI mock (`make ui-demo`); mock data only.
- **Phase 2** — network core: TCP server with fork-based Match Workers, framed protocol, `poll`, async logger, and a demo client (see [Network core](#network-core-phase-2)). The UI is not yet connected to it.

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

## Network core (Phase 2)

Linux/WSL only (POSIX sockets, `poll`, `fork`, `pthread`). No extra libraries beyond `build-essential`.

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
