; Illustrative SMT-LIB2 obligation for the rooted-dce rewrite.
; Emitted by the proof facet and discharged by headstone/SMTLIB2.
(set-logic QF_BV)
(declare-const x (_ BitVec 64))
(declare-const y (_ BitVec 64))
; The removed node has no uses; only the returned value is observable.
(assert (= y x))
(check-sat)
(exit)
