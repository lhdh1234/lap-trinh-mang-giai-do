#!/usr/bin/env python3
"""Sixel-path check for movement + Q (no tmux): runs build/cq_term in a pseudo-terminal that ANSWERS the Sixel
capability query like Windows Terminal does, then walks to M1 and checks Q at distance 4 (inside the zone) and 5
(outside). Also counts Sixel images (DCS) to prove the Sixel backend is the one in use. This validates logic and
backend selection; it cannot judge picture quality - look at the picture on a real Windows Terminal.
    python3 tools/ui_interact_sixel.py"""
import fcntl, os, pty, re, select, signal, struct, subprocess, sys, termios, time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PORT = 5990 + os.getpid() % 9
ESC = chr(27)
fails = []
def check(c, m):
    print(('  ok   ' if c else '  FAIL ') + m)
    if not c: fails.append(m)

srv = subprocess.Popen([ROOT + '/build/cq_server', '--port', str(PORT), '--dev-user', 'lhdh', '--tick-ms', '2000', '--match-ms', '300000'],
                       cwd=ROOT, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
time.sleep(0.8)
pid, fd = pty.fork()
if pid == 0:
    os.chdir(ROOT)
    os.environ['TERM'] = 'xterm-256color'
    os.execv(ROOT + '/build/cq_term', ['cq_term', '--port', str(PORT), '--renderer=auto', '--debug'])
fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack('HHHH', 42, 140, 1680, 840))
buf = b''
CSI = re.compile(ESC + r'\[[0-9;?]*[A-Za-z]|' + ESC + r'\([A-Z0-9]|' + ESC + r'P[^' + ESC + r']*' + ESC + r'\\')
def pump(sec):
    global buf
    end = time.time() + sec
    while time.time() < end:
        r, _, _ = select.select([fd], [], [], 0.03)
        if r:
            try: d = os.read(fd, 1 << 16)
            except OSError: return
            buf += d
            if (ESC + '[c').encode() in d: os.write(fd, (ESC + '[?64;1;2;4;6c').encode())     # DA1: "I support Sixel"
            if (ESC + '[16t').encode() in d: os.write(fd, (ESC + '[6;20;10t').encode())       # cell size 10x20
def send(s, w=0.12):
    os.write(fd, s.encode()); pump(w)
def text(since=0): return CSI.sub('', buf[since:].decode('utf8', 'ignore'))
def dcs(since=0): return buf[since:].count((ESC + 'P').encode())

def tap(key):
    """One key; a moved player changes the picture, so wait for a NEW Sixel image (ncurses only redraws diffs of the text,
    so the position text cannot be read back reliably here - the tmux test reads it, this one counts images)."""
    n = dcs()
    os.write(fd, key.encode())
    end = time.time() + 1.5
    while time.time() < end and dcs() == n: pump(0.03)
    pump(0.06)
    return dcs() > n
def walk(keys):
    return all(tap(k) for k in keys)

try:
    end = time.time() + 10
    while time.time() < end and 'Player Name' not in text():     # startup includes the terminal capability probe
        pump(0.2)
    pump(0.5)
    send('lhdh\r', 1.2); send('c', 0.4); send('Solo\r', 1.0)
    send('t', 0.4); send('1', 0.5); send(ESC, 0.4); send('f', 2.5)
    t = text()
    check('backend=sixel' in t, 'cq_term picked the Sixel backend in auto mode on a Sixel-capable terminal')
    check(dcs() >= 1, 'Sixel images are being emitted (%d DCS so far)' % dcs())
    check(walk('a' * 20 + 'w' * 6), 'walked 20 left + 6 up from the spawn: every key produced a new image')   # (12,10): 4 below M1 = zone edge
    pump(0.6)
    m = len(buf); d0 = dcs()
    send('q', 0.7)
    check('KHAI THÁC MỎ' in text(m), 'Q at distance 4 from M1 opens the resource picker (Sixel backend)')
    send(ESC, 0.4)
    check(tap('s'), 'one more step down (12,11): distance 5 = outside the zone')
    pump(0.5); m = len(buf)
    send('q', 0.6)
    check('Hãy đến gần một mỏ hoặc lâu đài' in text(m) and 'KHAI THÁC MỎ' not in text(m), 'Q at distance 5 shows the hint and opens nothing')
    m = len(buf); d1 = dcs()
    walk('www')
    check(dcs(m) >= 3, 'moving re-sends the Sixel image (%d images for 3 steps)' % dcs(m))
    m = len(buf)
    pump(1.5)
    check(dcs(m) == 0, 'an idle frame sends no new image')
finally:
    os.kill(pid, signal.SIGTERM)
    srv.terminate()
print('\nSIXEL INTERACT:', 'PASS' if not fails else 'FAIL (%d)' % len(fails))
sys.exit(1 if fails else 0)
