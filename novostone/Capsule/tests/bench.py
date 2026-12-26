#!/usr/bin/env python3
"""Small reproducibility experiment; elapsed CLI time includes startup + CAS.
No claim about optimized program throughput. Compare profile=retain to fold.
"""
import json, os, pathlib, statistics, subprocess, sys, tempfile, time
exe=pathlib.Path(sys.argv[1]).resolve(); n=int(sys.argv[2]) if len(sys.argv)>2 else 7
assert 3<=n<=100
with tempfile.TemporaryDirectory() as tmp:
    w=pathlib.Path(tmp); report={}
    for case,body in {'affine':'rpn1 32 1\nx0 2 3 add mul 0 add\n','nonlinear':'rpn1 32 1\nx0 x0 mul 0 add\n'}.items():
        src=w/(case+'.rpn');src.write_text(body)
        for profile in ('retain','fold'):
            elapsed=[]; ids=[]; measurements=[]
            for i in range(n):
                env=dict(os.environ,LC_ALL=('C' if i%2 else 'C.UTF-8'),TZ=('UTC' if i%2 else 'Pacific/Honolulu'),OMP_NUM_THREADS=str(1+i%4)); metrics=w/f'{case}-{profile}-{i}.csv'
                start=time.perf_counter_ns();p=subprocess.run([exe,'compile',w/'store',src,'--profile','1',profile,'--metrics',metrics],env=env,check=True,capture_output=True,text=True);elapsed.append(time.perf_counter_ns()-start);ids.append(p.stdout.strip());measurements.append(int(metrics.read_text().splitlines()[1].split(',')[2]))
            assert len(set(ids))==1
            capsule=ids[0];info=subprocess.check_output([exe,'inspect',w/'store',capsule],text=True);output=info.splitlines()[-1].split()[1];manifest_size=(w/'store'/'objects'/capsule).stat().st_size
            report[case+'/'+profile]={'runs':n,'unique_capsule_ids':len(set(ids)),'capture_ms_min':min(elapsed)/1e6,'capture_ms_median':statistics.median(elapsed)/1e6,'capture_ms_max':max(elapsed)/1e6,'compiler_stage_ms_median':statistics.median(measurements)/1e6,'manifest_bytes':manifest_size,'output_ir_bytes':(w/'store'/'objects'/output).stat().st_size,'decision':next(x.strip() for x in info.splitlines() if x.strip().startswith(('accepted','fallback','error')))}
    print(json.dumps(report,indent=2))
