#!/usr/bin/env python3
"""Real-client regression for movement + Q interaction (needs tmux). Run from the project root:
    python3 tools/ui_interact_smoke.py [halfblock|auto]
Drives build/cq_term through tmux with --debug and steers by the `player=(x,y)` debug line, so it checks the
server-confirmed position the client really shows. Covers: 4 directions (WASD and arrow keys), all 9 sites,
Q at the edge of the interaction zone, Q out of range, key-hold bursts, chat/quiz not moving the player, resize.
tmux shows Half Block output: this is a logic/input check, NOT evidence of Sixel quality."""
import os, re, subprocess, sys, time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RENDERER = sys.argv[1] if len(sys.argv) > 1 else 'halfblock'
PORT = 5900 + os.getpid() % 90
SESS = 'cqi%d' % os.getpid()
R = 4   # GE_INTERACT_RADIUS (checked against the header below)
SITES = [('M1', 12, 6), ('M2', 52, 6), ('M3', 7, 12), ('M4', 57, 12), ('M5', 7, 25), ('M6', 57, 25),
         ('C1', 32, 9), ('C2', 18, 19), ('C3', 46, 19)]
fails = []

def check(cond, msg):
    print(('  ok   ' if cond else '  FAIL ') + msg)
    if not cond:
        fails.append(msg)

def tmux(*a):
    return subprocess.run(['tmux'] + list(a), capture_output=True, text=True).stdout
def keys(*k): tmux('send-keys', '-t', SESS, *k)
def lit(s): tmux('send-keys', '-t', SESS, '-l', s)
def screen(): return tmux('capture-pane', '-p', '-t', SESS)
def pos():
    for _ in range(8):
        m = re.search(r'player=\((\d+),(\d+)\)', screen())
        if m: return (int(m.group(1)), int(m.group(2)))
        time.sleep(0.05)
    open(os.path.join(ROOT, 'build', 'interact-lastscreen.txt'), 'w', encoding='utf-8').write(screen())   # diagnostics
    return None
def wait_for(pred, sec=2.0):
    end = time.time() + sec
    while time.time() < end:
        if pred(): return True
        time.sleep(0.03)
    return pred()
def step(key, want):
    keys(key)
    return wait_for(lambda: pos() == want, 1.5)

hdr = open(os.path.join(ROOT, 'include/conquest/game_config.h'), encoding='utf-8').read()
m = re.search(r'#define GE_INTERACT_RADIUS\s+(\d+)', hdr)
check(m and int(m.group(1)) == R, 'GE_INTERACT_RADIUS in game_config.h is %s (test assumes %d)' % (m.group(1) if m else '?', R))

srv = subprocess.Popen([ROOT + '/build/cq_server', '--port', str(PORT), '--dev-user', 'lhdh', '--tick-ms', '2000', '--match-ms', '300000'],
                       cwd=ROOT, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)   # default move cooldown (25 ms): the real rule
time.sleep(0.8)
tmux('new-session', '-d', '-s', SESS, '-x', '140', '-y', '42', 'cd %s && build/cq_term --port %d --renderer=%s --debug' % (ROOT, PORT, RENDERER))
try:
    time.sleep(1.2)
    lit('lhdh'); keys('Enter'); time.sleep(1.0)
    keys('c'); time.sleep(0.3); lit('Solo'); keys('Enter'); time.sleep(0.8)
    keys('t'); time.sleep(0.3); keys('1'); time.sleep(0.3); keys('Escape'); time.sleep(0.3)
    keys('f'); time.sleep(2.0)
    p = pos()
    check(p == (32, 16), 'match started at the spawn tile, debug shows player=%s' % (p,))

    # --- four directions, WASD and arrows: each key moves exactly one tile the right way
    for name, key, d in (('W', 'w', (0, -1)), ('S', 's', (0, 1)), ('A', 'a', (-1, 0)), ('D', 'd', (1, 0)),
                         ('Up', 'Up', (0, -1)), ('Down', 'Down', (0, 1)), ('Left', 'Left', (-1, 0)), ('Right', 'Right', (1, 0))):
        p0 = pos()
        want = (p0[0] + d[0], p0[1] + d[1])
        check(step(key, want), 'key %-5s moves %s -> %s' % (name, p0, want))
        time.sleep(0.06)
        step({'w': 's', 's': 'w', 'a': 'd', 'd': 'a', 'Up': 'Down', 'Down': 'Up', 'Left': 'Right', 'Right': 'Left'}[key], p0)
        time.sleep(0.06)

    def goto(x, y, arrows=False):
        """Walk to (x,y) one confirmed step at a time (like a player tapping keys)."""
        guard = 0
        while pos() != (x, y) and guard < 120:
            px, py = pos()
            if px != x: k, nxt = (('Right' if arrows else 'd'), (px + 1, py)) if x > px else (('Left' if arrows else 'a'), (px - 1, py))
            else: k, nxt = (('Down' if arrows else 's'), (px, py + 1)) if y > py else (('Up' if arrows else 'w'), (px, py - 1))
            step(k, nxt)
            time.sleep(0.03)
            guard += 1
        return pos() == (x, y)

    # --- out of range first
    check(goto(32, 16), 'back at the crossroads (32,16)')
    keys('q'); time.sleep(0.4)
    check('Hãy đến gần một mỏ hoặc lâu đài' in screen() and 'interact=no' in screen(), 'Q out of range: short hint, no popup, interact=no')

    # --- all 9 sites: stand on the edge of the zone (distance R, alternating arrow keys / WASD) and press Q
    for i, (name, sx, sy) in enumerate(SITES):
        tx, ty = (sx + R, sy) if sx + R <= 62 and i % 2 == 0 else (sx - R, sy)
        if i % 3 == 0: tx, ty = sx, sy + (R if sy + R <= 29 else -R)
        ok = goto(tx, ty, arrows=(i % 2 == 1))
        check(ok, '%s: reached (%d,%d), distance %d from the site' % (name, tx, ty, max(abs(tx - sx), abs(ty - sy))))
        time.sleep(0.25)
        scr = screen()
        check('nearest=%s' % name in scr and 'interact=yes' in scr, '%s: debug shows nearest=%s interact=yes' % (name, name))
        keys('q'); time.sleep(0.5)
        scr = screen()
        if name.startswith('M'):
            check('KHAI THÁC MỎ' in scr, '%s: Q opens the resource picker' % name)
            for res, label in ((1, 'Gỗ'), (2, 'Đá'), (3, 'Sắt')):
                keys(str(res)); time.sleep(0.6)
                scr = screen()
                check('CÂU ĐỐ KHAI THÁC' in scr and ('A)' in scr and 'D)' in scr), '%s: resource %s opens a quiz with options A-D' % (name, label))
                p1 = pos()
                keys('w', 's', 'Up', 'Down', 'Left', 'Right'); time.sleep(0.4)   # non-answer keys inside a quiz must never move the player
                check(pos() == p1 and 'CÂU ĐỐ' in screen(), '%s: movement keys inside the quiz did not move the player' % name)
                keys('Escape'); time.sleep(0.3)
                if res < 3: keys('q'); time.sleep(0.4)
            keys('q'); time.sleep(0.4); keys('1'); time.sleep(0.5)
            keys('a' if i % 2 else 'b'); time.sleep(0.8)                    # answer (right or wrong: either result must be reported)
            scr = screen()
            check(('Đúng' in scr) or ('Chưa đúng' in scr) or ('đã có quyền' in scr), '%s: answering reports a result in the Match Log' % name)
        else:
            check('CÂU ĐỐ' in scr and 'D)' in scr, '%s: Q at a neutral castle opens the capture quiz' % name)
            keys('Escape'); time.sleep(0.3)
        time.sleep(0.2)                                              # (every popup is already closed: a stray Esc would leave the match)

    # --- key hold: terminal auto-repeat is ~30 keys/s. The player must follow it smoothly, never backwards, never jump later.
    goto(20, 16)
    p0 = pos()
    t0 = time.time()
    for _ in range(45):
        keys('d'); time.sleep(0.033)
    time.sleep(0.8)
    p1 = pos()
    moved = p1[0] - p0[0]
    check(p1[1] == p0[1] and 15 <= moved <= 45, 'holding "d" (45 repeats in %.1fs) moved %d tiles right (stable)' % (time.time() - t0, moved))
    time.sleep(0.6)
    check(pos() == p1, 'position stays put after the key is released (no late jumps)')
    keys(*(['a'] * 12)); time.sleep(0.5)                              # an instant burst is coalesced to the newest direction: still no overshoot
    check(0 <= p1[0] - pos()[0] <= 12, 'an instant burst of 12 "a" never moves more than 12 tiles')

    # --- chat must not move the player
    p0 = pos()
    keys('Enter'); time.sleep(0.3); lit('wasd wasd'); time.sleep(0.4)
    check(pos() == p0 and 'CHAT ĐỘI' in screen(), 'typing wasd in the chat box does not move the player')
    keys('Escape'); time.sleep(0.3)

    # --- resize keeps the logical position and input working
    p0 = pos()
    tmux('resize-window', '-t', SESS, '-x', '110', '-y', '34'); time.sleep(0.8)
    check(pos() == p0, 'resize keeps the logical position %s' % (p0,))
    tmux('resize-window', '-t', SESS, '-x', '140', '-y', '42'); time.sleep(0.6)
    check(step('a', (p0[0] - 1, p0[1])), 'movement still works after resize')
finally:
    tmux('kill-session', '-t', SESS)
    srv.terminate()

print('\nINTERACT SMOKE:', 'PASS' if not fails else 'FAIL (%d)' % len(fails))
sys.exit(1 if fails else 0)
