; SMT-LIB 2.6 query, runnable with a supporting SMT solver.
; Expected UNSAT, not by itself a Henpecked certificate.
(set-logic QF_BV)
(declare-const x (_ BitVec 32))
(assert (not (= (bvmul x (_ bv2 32)) (bvshl x (_ bv1 32)))))
(check-sat)
