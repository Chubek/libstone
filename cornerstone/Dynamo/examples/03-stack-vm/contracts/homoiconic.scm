; Illustrative homoiconic contract: data that is also a program.
; Evaluated in a bounded context by third_party/S7 or read as an
; S-expression by third_party/sfsexp.
(define stack-effects
  '((iconst (pop . 0) (push . 1) (types . (i32)))
    (iadd   (pop . 2) (push . 1) (types . (i32)))
    (isub   (pop . 2) (push . 1) (types . (i32)))
    (idup (pop . 1) (push . 2) (types . (i32)))
    (iswap (pop . 2) (push . 2) (types . (i32)))
    (ipop (pop . 1) (push . 0) (types . (i32)))
    (ijump (pop . 0) (push . 0) (types . (i32)))
    (ibranchz (pop . 1) (push . 0) (types . (i32)))
    (ibranchnz (pop . 1) (push . 0) (types . (i32)))
    (ireturn (pop . 1) (push . 0) (types . (i32)))))

(define (balanced? effect)
  (and (>= (cdr (assq 'pop effect)) 0)
       (>= (cdr (assq 'push effect)) 0)))

(map balanced? stack-effects)
