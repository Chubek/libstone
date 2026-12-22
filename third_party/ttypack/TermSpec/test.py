import json
import os
import pty
import select
import subprocess as sp
import tempfile
import termios
from pathlib import Path


def run(*args, fail=False, data=b''):
    r = sp.run(['./termspec', *args], input=data, capture_output=True, timeout=4)
    assert r.returncode == (1 if fail else 0), (args, r.stderr)
    return r.stdout


opts = ['-d', 'standard.tdb', '-t', 'xterm-kitty']
assert run('put', *opts, 'cursor.move', '0', '6') == b'\x1b[1;7H'
assert run('put', *opts, 'style.foreground.rgb', '1', '2', '3') == b'\x1b[38;2;1;2;3m'
assert b'graphics.kitty' in run('diff', *opts, 'dumb')
run('put', *opts, 'cursor.move', '-1', '4', fail=True)
run('probe', *opts, fail=True)
assert json.loads(run('trace', data=b'\x1b[97;5u'))['mods'] == 4
with tempfile.TemporaryDirectory() as d:
    src = Path(d, 'test')
    db = Path(d, 'out')
    for s in ['terminal x { use missing; }', 'terminal x { a(i:u8)=CSI(j,"m"); }',
              'terminal x { a=256;', 'terminal x { a="oops; }']:
        src.write_text(s)
        run('lint', src, fail=True)
    raw = Path('standard.tdb').read_bytes()
    for b in [raw[:-1], raw + b'!', raw[:5], b'TDB1'+b'\xff'*4]:
        db.write_bytes(b)
        run('dump', db, fail=True)
    src.write_text(r'vt|test:am:co#80:cm=\E[%i%d;%dH:')
    run('termcap', src, 'vt', db)
    assert run('put', '-d', db, '-t', 'vt', 'cursor.move', '1', '2') == b'\x1b[2;3H'
    src.write_bytes(run('export', *opts))
    sp.run(['tic', '-x', '-o', d, src], check=True)
    run('import', Path(d,'x','xterm-kitty'), db)
    assert run('put','-d',db,'-t','xterm-kitty','cursor.move','1','2') == b'\x1b[2;3H'

for respond in [False, True]:
    master, slave = pty.openpty()
    old = termios.tcgetattr(slave)
    proc = sp.Popen(['./tsprobe', *opts, '--timeout', '200'], stdin=slave, stdout=slave)
    buf = b''
    while select.select([master], [], [], 1)[0]:
        buf += os.read(master, 8192)
        if respond and b'\x1b[?u' in buf:
            os.write(master, b'\x1b[?62;4c')
            break
    assert proc.wait(timeout=2) == 0
    while select.select([master], [], [], 0)[0]:
        buf += os.read(master,8192)
    assert termios.tcgetattr(slave) == old
    caps = json.loads(buf.split(b'\x1b[?u',1)[1])
    assert ('graphics.sixel' in caps) == respond
    os.close(master)
    os.close(slave)
print('TermSpec CLI and PTY checks passed')
