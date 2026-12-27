; Non-C frontend demonstration, not an executable Shiba30 program.
(define (sum items)
  (let loop ((rest items) (total 0))
    (cond
      ((null? rest) total)
      (else (loop (cdr rest) (+ total (car rest)))))))

(define numbers '(1 2 3 4 5))
(define (scale factor)
  (lambda (item) (* factor item)))
(define doubled (map (scale 2) numbers))
(display (sum doubled))
(newline)
