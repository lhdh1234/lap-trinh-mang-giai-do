#!/usr/bin/env python3
"""Run build/ui_demo inside the *real* terminal this script is started from, and inject scripted keys.

All output goes to the real terminal and all replies (DA1, CSI 16 t) come from the real terminal, so what is
drawn is exactly what that terminal renders. Only the key presses are synthetic. Test tooling, not part of the game.

usage: pty_drive.py FLAGFILE SCRIPT      SCRIPT = "t:keys,t:keys" with t in seconds after start and keys
       built from  U D L R (arrows), E (Enter), X (Esc), or any literal character.  Example: "2:UUUUUUU,5:E,8:X"
"""
import os, pty, sys, time, select, tty, termios, struct, fcntl, signal

# Arrows use the application-mode codes (ESC O x): ui_demo calls keypad(), so terminfo expects kcuu1=\EOA.
KEYMAP = {'U': b'\x1bOA', 'D': b'\x1bOB', 'R': b'\x1bOC', 'L': b'\x1bOD', 'E': b'\r', 'X': b'\x1b'}
flag, script = sys.argv[1], sys.argv[2]
events = []
for part in script.split(','):
    if part:
        t, keys = part.split(':', 1)
        for i, k in enumerate(keys):
            events.append((float(t) + i * 0.12, KEYMAP.get(k, k.encode())))
events.sort()

def winsize():
    return fcntl.ioctl(sys.stdout.fileno(), termios.TIOCGWINSZ, b'\0' * 8)

pid, fd = pty.fork()
if pid == 0:
    os.execv('build/ui_demo', ['build/ui_demo', '--debug'])
fcntl.ioctl(fd, termios.TIOCSWINSZ, winsize())
signal.signal(signal.SIGWINCH, lambda *_: (fcntl.ioctl(fd, termios.TIOCSWINSZ, winsize()), os.kill(pid, signal.SIGWINCH)))
old = termios.tcgetattr(sys.stdin.fileno())
tty.setraw(sys.stdin.fileno())
open(flag, 'w').write('started')
t0 = time.time()
try:
    while True:
        now = time.time() - t0
        while events and events[0][0] <= now:
            os.write(fd, events.pop(0)[1])
        try:
            r, _, _ = select.select([fd, sys.stdin.fileno()], [], [], 0.05)
        except InterruptedError:
            continue
        if fd in r:
            try:
                data = os.read(fd, 1 << 16)
            except OSError:
                break
            if not data:
                break
            os.write(sys.stdout.fileno(), data)
        if sys.stdin.fileno() in r:
            os.write(fd, os.read(sys.stdin.fileno(), 1 << 12))   # real terminal replies and real keys
finally:
    termios.tcsetattr(sys.stdin.fileno(), termios.TCSADRAIN, old)
    try:
        _, status = os.waitpid(pid, 0)
        open(flag + '.exit', 'w').write(str(os.waitstatus_to_exitcode(status)))
    except ChildProcessError:
        pass
