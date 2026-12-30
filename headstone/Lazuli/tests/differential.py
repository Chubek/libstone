#!/usr/bin/env python3
"""Run curated, independent Ruby 3.3 behavior fixtures.

The repo RubySpec suite is an inventory/reference, not silently counted as
executed. Optional --ruby points to an independent MRI executable or wrapper.
"""
import argparse
import json
import pathlib
import random
import subprocess
import sys

def execute(binary, source):
    try:
        p = subprocess.run([binary, "-e", source], capture_output=True, timeout=15)
        return p.returncode, p.stdout.decode("utf-8", errors="backslashreplace"), p.stderr.decode("utf-8", errors="backslashreplace")
    except subprocess.TimeoutExpired as e:
        return 124, "", "timeout"

def arithmetic(seed=1234, n=100):
    rng = random.Random(seed)
    bits = [64, 80, 120, 160]
    for i in range(n):
        a = rng.randrange(-(1 << rng.choice(bits)), 1 << rng.choice(bits))
        b = rng.randrange(-100000,100001) or 1
        op = rng.choice(["+", "-", "*", "/", "%", "==", "<", ">"])
        expr = f"({a}) {op} ({b})"
        result = {"+": lambda:a+b,"-":lambda:a-b,"*":lambda:a*b,"/":lambda:a//b,"%":lambda:a%b,
                  "==":lambda:a==b,"<":lambda:a<b,">":lambda:a>b}[op]()
        wanted = ("true" if result else "false") if isinstance(result,bool) else str(result)
        yield {"name":f"arithmetic-{i:03d}","source":f"p({expr})","stdout":wanted+"\n","oracle":"Python exact integer arithmetic + optional MRI"}

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("lazuli")
    p.add_argument("--ruby",help="MRI 3.3 executable or wrapper")
    p.add_argument("--cases",type=pathlib.Path,default=pathlib.Path(__file__).with_name("ruby_cases.json"))
    p.add_argument("--arithmetic",type=int,default=100)
    args=p.parse_args()
    cases=json.loads(args.cases.read_text())+list(arithmetic(n=args.arithmetic))
    failed=[]
    oracle_count=0
    for case in cases:
        got=execute(args.lazuli,case["source"])
        wanted=case["stdout"]
        if got[0] or got[1]!=wanted:
            failed.append(case["name"]);print(case["name"],"FAIL",repr(got), "expected",repr(wanted),file=sys.stderr)
        if args.ruby:
            ref=execute(args.ruby,case["source"])
            if ref[0] or ref[1]!=wanted:
                failed.append("oracle:"+case["name"]);print(case["name"],"MRI mismatch",repr(ref),file=sys.stderr)
            else: oracle_count+=1
    print(f"{len(cases)-sum(1 for x in failed if not x.startswith('oracle:'))}/{len(cases)} Lazuli fixtures passed; {oracle_count} MRI oracle comparisons")
    return bool(failed)
if __name__=="__main__":
    raise SystemExit(main())
