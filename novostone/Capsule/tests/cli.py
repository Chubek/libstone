#!/usr/bin/env python3
import os, pathlib, shutil, subprocess, sys, tempfile
exe = pathlib.Path(sys.argv[1]).resolve()
def run(*args, env=None, ok=True):
    p = subprocess.run([str(exe), *map(str,args)], text=True, capture_output=True, env=env)
    if ok: assert p.returncode == 0, (args,p.stdout,p.stderr)
    else: assert p.returncode != 0, (args,p.stdout,p.stderr)
    return p.stdout.strip()
with tempfile.TemporaryDirectory() as work:
    w=pathlib.Path(work); a=w/'a'; b=w/'b'; src=w/'source.rpn'; src.write_text('rpn1 32 1\nx0 2 3 add mul 0 add\n'); metrics=w/'metrics.csv'
    i=run('compile',a,src,'--metrics',metrics); assert len(i)==64 and metrics.read_text().startswith('capsule,stage,compiler_elapsed_ns')
    # Pinned values, not the process's ambient locale/timezone or schedule.
    for loc in ('C','C.UTF-8'):
        env=dict(os.environ,LC_ALL=loc,TZ='Pacific/Honolulu',LANG=loc,OMP_NUM_THREADS='8')
        assert run('compile',a,src,env=env)==i
    assert 'proven' in run('inspect',a,i)
    assert 'not semantic validation' in run('verify',a,i)
    assert run('replay',a,i).splitlines()[0]==i
    unlinked = w / 'unlinked-capsule'
    shutil.copyfile(exe, unlinked)
    unlinked.chmod(0o700)
    with unlinked.open('rb') as binary:
        unlinked.unlink()
        fd = binary.fileno()
        p = subprocess.run(
            [f'/proc/self/fd/{fd}', 'replay', str(a), i],
            pass_fds=(fd,), text=True, capture_output=True,
        )
    assert p.returncode == 0 and p.stdout.splitlines()[0] == i, (p.stdout, p.stderr)
    output=run('inspect',a,i).splitlines()[-1].split()[1]
    assert run('eval',a,output,4294967295)=='4294967291'
    box=w/'capsule.hcap';run('pack',a,i,box); assert run('unpack',b,box)==i; assert run('replay',b,i).splitlines()[0]==i
    box2=w/'second.hcap';run('pack',b,i,box2);assert box.read_bytes()==box2.read_bytes()
    run('pack',b,i,box2,ok=False) # exclusive output
    corrupted=w/'bad.hcap'; data=bytearray(box.read_bytes());data[-1]^=1;corrupted.write_bytes(data);run('unpack',b,corrupted,ok=False)
    j=run('compile',a,src,'--profile',2,'retain');assert j!=i and 'inputs/profile/assumptions changed' in run('diff',a,i,j)
    run('inspect',a,'../outside',ok=False)
    unused = w / 'unused-store'
    run('verify', unused, i, 'extra', ok=False)
    run('unknown', unused, i, ok=False)
    run('compile', unused, src, '--revision', ok=False)
    assert not unused.exists()
    print('Capsule CLI determinism, metrics, bundle exchange and rejection tests passed')
