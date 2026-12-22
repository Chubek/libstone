import pathlib, subprocess, sys, tempfile

def run(args, **kw):
    return subprocess.run(args, text=True, capture_output=True, timeout=30, **kw)

with tempfile.TemporaryDirectory() as d:
    p=pathlib.Path(d); source=p/'program.c'; exe=p/'program'
    r=run([sys.argv[1],'-e','$x * 2 + $y','-o',str(source)])
    assert r.returncode==0,r.stderr
    r=run([sys.argv[2],'-std=c17','-Wall','-Wextra','-Werror',str(source),'-o',str(exe)])
    assert r.returncode==0,r.stderr
    for a,b in [(20,2),(-2,5),(0,0),(100000,1000)]:
        r=run([str(exe),str(a),str(b)])
        assert r.returncode==0 and r.stdout.strip()==str(a*2+b),r
    assert run([str(exe),'010','1']).returncode==3
    assert run([str(exe),'999999999999999999999999999999','0']).returncode==3
    assert run([str(exe),'1']).returncode==2
    before=source.read_bytes()
    assert run([sys.argv[1],'-e','[exec bad]','-o',str(source)]).returncode!=0
    assert source.read_bytes()==before

    for expression, args, expected in [
        ('$x / $y', ['-7', '3'], '-3'),
        ('$x % $y', ['7', '-3'], '-2'),
        ('($x & 7) | $y ^ 2', ['-5', '16'], '19'),
    ]:
        r=run([sys.argv[1],'-e',expression,'-o',str(source)])
        assert r.returncode==0,r.stderr
        r=run([sys.argv[2],'-std=c17','-Wall','-Wextra','-Werror',str(source),'-o',str(exe)])
        assert r.returncode==0,r.stderr
        r=run([str(exe),*args])
        assert r.returncode==0 and r.stdout.strip()==expected,r
    r=run([sys.argv[1],'-e','$x / $y','-o',str(source)])
    assert r.returncode==0,r.stderr
    r=run([sys.argv[2],'-std=c17',str(source),'-o',str(exe)])
    assert r.returncode==0,r.stderr
    assert run([str(exe),'5','0']).returncode==3
