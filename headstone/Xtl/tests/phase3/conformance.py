#!/usr/bin/env python3
# Differential runner: no skipped reference run can be reported as success.
import argparse, json, pathlib, random, re, subprocess, tempfile, time

def run(exe, script, directory, timeout):
    path=directory/'case.tcl'; path.write_text(script, encoding='utf-8')
    try:
        p=subprocess.run([exe,str(path)],capture_output=True,timeout=timeout)
        return {'returncode':p.returncode,'stdout':p.stdout.decode('utf-8','replace'),
                'stderr':p.stderr.decode('utf-8','replace')}
    except (OSError,subprocess.TimeoutExpired) as e:
        return {'returncode':None,'stdout':'','stderr':str(e)}

def wrap(body):
    # The body lives in a separate file; no interpolation into Tcl source.
    return '''set code [catch {source [file join [file dirname [info script]] body.tcl]} result options]
puts [list $code [binary encode hex [encoding convertto utf-8 $result]] [dict get $options -code] [dict get $options -level]]
if {$code == 1 && [dict exists $options -errorcode]} {puts [dict get $options -errorcode]}
'''

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--xtl',required=True);ap.add_argument('--reference',required=True)
    ap.add_argument('--reference-version',default='9.1');ap.add_argument('--cases',type=int,default=200)
    ap.add_argument('--seed',type=int,default=19491);ap.add_argument('--timeout',type=float,default=8)
    ap.add_argument('--report',type=pathlib.Path,required=True)
    ap.add_argument('--upstream-all',type=pathlib.Path,help='optional trusted Tcl upstream tests/all.tcl; run both binaries')
    ap.add_argument('--upstream-timeout',type=int,default=900)
    a=ap.parse_args()
    if a.cases<0 or a.timeout<=0:ap.error('invalid case count or timeout')
    report={'protocol':'xtl.phase3.conformance/v1','seed':a.seed,'cases':[],'upstream':None}
    with tempfile.TemporaryDirectory() as d:
        p=pathlib.Path(d)
        v=run(a.reference,'puts [info tclversion]',p,a.timeout);report['reference']=v
        if v['returncode']!=0 or v['stdout'].strip()!=a.reference_version:
            report['status']='blocked-reference-version'; a.report.parent.mkdir(parents=True,exist_ok=True); a.report.write_text(json.dumps(report,indent=2)); return 2
        cases=['expr {010 + 1}','expr {2**100 + 1}','expr {-0.0}',
               'set i 0; while {$i<10} {incr i}; set i','concat {a b} {c d}',
               'set x 0; time {incr x} 3; set x','catch {error marker} msg; set msg',
               'expr {1 ? 42 : (1 / 0)}','dict get {a 1} missing','expr {1/0}',
               'namespace eval foo {proc p {x} {expr {$x+1}}}; foo::p 4',
               'proc f {n} {if {$n<2} {return 1};expr {$n*[f [expr {$n-1}]]}};f 7']
        rng=random.Random(a.seed)
        for _ in range(a.cases):
            x,y,z=[rng.randrange(-100000,100001) for _ in range(3)]
            op=rng.choice(['+','-','*']);cases.append(f'expr {{({x}) {op} ({y}) + ({z})}}')
        for i,body in enumerate(cases):
            (p/'body.tcl').write_text(body,encoding='utf-8')
            l=run(a.xtl,wrap(body),p,a.timeout);r=run(a.reference,wrap(body),p,a.timeout)
            equal=l['returncode']==r['returncode']==0 and l['stdout']==r['stdout'] and l['stderr']==r['stderr']
            report['cases'].append({'id':i,'body':body,'pass':equal,'xtl':l,'reference':r})
    if a.upstream_all:
        path=a.upstream_all.resolve(); results={}
        for name,exe in [('xtl',a.xtl),('reference',a.reference)]:
            try:
                p=subprocess.run([exe,str(path),'-singleproc','1'],cwd=path.parent,text=True,capture_output=True,timeout=a.upstream_timeout)
                match=re.findall(r'Total\s+(\d+)\s+Passed\s+(\d+)\s+Skipped\s+(\d+)\s+Failed\s+(\d+)',p.stdout)
                totals=list(map(int,match[-1])) if match else None
                results[name]={'returncode':p.returncode,'totals':totals,'stdout':p.stdout,'stderr':p.stderr}
            except (OSError,subprocess.TimeoutExpired) as e:results[name]={'returncode':None,'totals':None,'stderr':str(e)}
        report['upstream']=results
    ok=all(c['pass'] for c in report['cases'])
    if report['upstream']:
        u=report['upstream'];ok=ok and all(x['returncode']==0 and x['totals'] and x['totals'][0]>0 and x['totals'][3]==0 for x in u.values())
        # Refuse a pass when Xtl silently executes fewer tests than reference.
        ok=ok and u['xtl']['totals'][:3]==u['reference']['totals'][:3]
    report['status']='pass' if ok else 'fail';report['passed']=sum(c['pass'] for c in report['cases']);report['total']=len(report['cases'])
    a.report.parent.mkdir(parents=True,exist_ok=True);a.report.write_text(json.dumps(report,indent=2)+'\n')
    print(f"{report['passed']}/{report['total']} differential cases; status={report['status']}")
    return 0 if ok else 1
if __name__=='__main__':raise SystemExit(main())
