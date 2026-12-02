; Illustrative equivalence obligation for a synthesized 64-bit sequence.
; The source computes (x + 1); the candidate must agree for every x.
(set-logic QF_BV)
(declare-const x (_ BitVec 64))
(define-fun source () (_ BitVec 64) (bvadd x #x0000000000000001))
(define-fun candidate () (_ BitVec 64) (bvadd x #x0000000000000001))
(assert (not (= source candidate)))
(check-sat)
(exit)
