#!/usr/bin/env python3
"""Run ui_demo in a pty that answers DA1 / CSI 16 t like a Sixel terminal, optionally send keys,
and save the raw Sixel DCS payloads. Offline decoder check only; NOT proof of Windows Terminal output.

usage: sixel_probe.py COLS ROWS [KEYS] [OUTDIR]   (KEYS uses python escapes, e.g. 'dddd\\r')
"""
import os, pty, sys, time, select, struct, fcntl, termios, re

ST = b'\x1b\\'
cols, rows, cw, ch = int(sys.argv[1]), int(sys.argv[2]), 10, 20
keys = sys.argv[3].encode().decode('unicode_escape').encode('latin1') if len(sys.argv) > 3 else b''
outdir = sys.argv[4] if len(sys.argv) > 4 else 'build/verify'
env = dict(os.environ, TERM='xterm-256color', LANG='C.UTF-8', LC_ALL='C.UTF-8')
pid, fd = pty.fork()
if pid == 0:
    os.execvpe('build/ui_demo', ['build/ui_demo', '--debug'], env)
fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack('HHHH', rows, cols, cols * cw, rows * ch))
data = b''
answered = keysent = quit_sent = False
t0 = time.time()
while time.time() - t0 < 7:
    r, _, _ = select.select([fd], [], [], 0.2)
    if r:
        try:
            chunk = os.read(fd, 1 << 20)
        except OSError:
            break
        if not chunk:
            break
        data += chunk
        if b'\x1b[c' in data and not answered:
            os.write(fd, b'\x1b[?62;4;6c' + b'\x1b[6;%d;%dt' % (ch, cw))
            answered = True
    now = time.time() - t0
    if answered and keys and not keysent and now > 2:
        os.write(fd, keys); keysent = True
    if answered and now > 5 and not quit_sent:
        os.write(fd, b'\x1b'); quit_sent = True
os.makedirs(outdir, exist_ok=True)
imgs = re.findall(rb'\x1bP[0-9;]*q.*?' + re.escape(ST), data, re.S)
print('dcs images:', len(imgs), 'bytes:', [len(i) for i in imgs])
print('stray text after ST:', len(re.findall(re.escape(ST) + rb'x1', data)))
for i, im in enumerate(imgs):
    open(f'{outdir}/frame{i}.six', 'wb').write(im)
m = re.search(rb'backend=[^\x1b]*', data)
print('debug line:', m.group(0)[:260] if m else None)
print('clean exit (rmcup seen):', b'\x1b[?1049l' in data)
