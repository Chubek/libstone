"""Compare strict CLI replies with Z3: python3 sort_reference.py CLI Z3."""
import subprocess
import sys


def replies(command, script):
    return subprocess.run(command, input=script, text=True, capture_output=True,
                          check=True, timeout=15).stdout.splitlines()


cli, z3 = sys.argv[1:]
for width in range(1, 65):
    script = f"""
(set-logic QF_BV)
(define-sort Second (A B) B)
(define-sort Word () (_ BitVec {width}))
(define-sort W () (Second Bool Word))
(declare-const x W)
(define-fun inc ((v Word)) W ((as bvadd W) (as v Word) (_ bv1 {width})))
(assert (= ((as inc Word) x) (as (_ bv0 {width}) W)))
(check-sat)
(push 1)
(assert ((as = Bool) x (_ bv0 {width})))
(check-sat)
(pop 1)
(check-sat)
"""
    ours = replies([cli, "--strict"], script)
    reference = replies([z3, "-in", "-smt2"], script)
    if ours != reference or ours != ["sat", "unsat", "sat"]:
        sys.exit(f"width {width}: CLI {ours}, Z3 {reference}")
print("64 scripts, 192 check-sat replies matched")

for width in (65, 127, 128, 129, 257):
    high = f"(_ bv{1 << (width - 1)} {width})"
    zero = f"(_ bv0 {width})"
    script = f"""
(set-logic QF_BV)
(define-sort Word () (_ BitVec {width}))
(declare-const x Word)
(assert (= x {high}))
(check-sat)
(push 1)
(assert (distinct ((as bvxor Word) x x x) {high}))
(check-sat)
(pop 1)
(assert (= (bvnor {zero} x) (bvnot x)))
(check-sat)
"""
    ours = replies([cli, "--strict"], script)
    reference = replies([z3, "-in", "-smt2"], script)
    if ours != reference or ours != ["sat", "unsat", "sat"]:
        sys.exit(f"wide width {width}: CLI {ours}, Z3 {reference}")
print("5 wide scripts, 15 check-sat replies matched")
