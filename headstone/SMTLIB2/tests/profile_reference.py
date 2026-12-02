"""Compare strict scalar profile queries with Z3: python3 profile_reference.py CLI Z3."""
import re
import subprocess
import sys


def replies(command, script):
    p = subprocess.run(command, input=script, text=True, capture_output=True, timeout=15)
    if p.returncode or 'error' in p.stdout or 'unsupported' in p.stdout:
        sys.exit(f'{command}: {p.stdout} {p.stderr}\n{script}')
    # The generated terms contain no quoted symbols or strings. Whitespace is
    # insignificant; a reference implementation may print a reply on many lines.
    return re.findall(r'\(|\)|[^\s()]+', p.stdout)


cli, z3 = sys.argv[1:]
for logic in ['QF_LIA', 'ALL']:
    for i in range(24):
        n = f'(- {i})' if i % 2 else str(i)
        bv = '' if logic == 'QF_LIA' else f'''
(declare-const b (_ BitVec 8))
(assert (= b (_ bv{i} 8)))
(assert (= (ite positive b #xff) (_ bv{i if i % 2 == 0 else 255} 8)))'''
        bit_value = '' if logic == 'QF_LIA' else f' (= (bvnot b) (_ bv{255-i} 8))'
        label = '(! (>= x 0) :named positive)'
        assertion = f'(not {label})' if i % 2 else label
        script = f'''
(set-option :produce-models true)
(set-option :produce-assignments true)
(set-logic {logic})
(define-sort I () Int)
(declare-const x I)
(define-fun bump ((x Int)) Int (+ x 1))
(assert (= x {n}))
(assert (= (! (bump x) :named next) (+ {n} 1)))
; A closed Bool label need not be asserted true to have an assignment.
(assert {assertion})
{bv}
(check-sat)
(get-value (x next positive (ite positive x next){bit_value}))
(get-assignment)
(push 1)
(assert (distinct x {n}))
(check-sat)
(pop 1)
(check-sat)
'''
        actual = replies([cli, '--strict'], script)
        reference = replies([z3, '-in', '-smt2'], script)
        if actual != reference or actual[:1] != ['sat'] or actual[-2:] != ['unsat', 'sat']:
            sys.exit(f'{logic} case {i}: CLI {actual}; Z3 {reference}')
print('48 scripts: 144 checks, 48 get-value and 48 get-assignment replies matched')
