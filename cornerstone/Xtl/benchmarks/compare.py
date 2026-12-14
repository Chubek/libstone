#!/usr/bin/env python3
import argparse,json,pathlib,subprocess,tempfile,statistics,re
ap=argparse.ArgumentParser();ap.add_argument('--xtl',required=True);ap.add_argument('--reference',required=True)
ap.add_argument('--samples',type=int,default=7);ap.add_argument('--iterations',type=int,default=500)
a=ap.parse_args()
if a.samples<3 or a.iterations<1:ap.error('need at least 3 samples and positive iteration count')
workloads={'arithmetic':'expr {12345*67890+7}', 'list':'llength [lreverse {a b c d e f g h}]',
           'dictionary':'dict get {a 1 b 2 c 3} c','loop':'set n 0;for {set i 0} {$i<100} {incr i} {incr n $i}'}
result={}
with tempfile.TemporaryDirectory() as d:
    f=pathlib.Path(d)/'bench.tcl'
    for name,body in workloads.items():
        f.write_text(f'puts [time {{{body}}} {a.iterations}]\n')
        times={}
        for kind,exe in [('xtl',a.xtl),('reference',a.reference)]:
            runs=[]
            for i in range(a.samples+1):
                p=subprocess.run([exe,str(f)],capture_output=True,text=True,timeout=60,check=True)
                m=re.fullmatch(r'([0-9.eE+\-]+) microseconds per iteration\s*',p.stdout)
                if not m:raise SystemExit(f'invalid timing output: {p.stdout!r}')
                if i:runs.append(float(m[1]))
            times[kind]={'samples_us':runs,'median_us':statistics.median(runs)}
        result[name]=times
print(json.dumps({'protocol':'xtl.benchmark/v1','iterations':a.iterations,'workloads':result},indent=2))
