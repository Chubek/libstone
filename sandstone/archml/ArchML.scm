(begin
  ;; A literal declaration evaluates to the canonical ArchML document.
  (define-macro (archml . body)
    (list 'quote (cons 'archml body)))

  ;; For Scheme-authored profiles whose records are computed.
  (define (archml-build version name records)
    (cons 'archml (cons version (cons name records)))))
