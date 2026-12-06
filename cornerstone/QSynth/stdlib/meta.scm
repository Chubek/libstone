;;; Compile-time AST and rewrite services over Armory S-expression text.
;;; Rules is a string containing zero or more (= lhs rhs) forms.
(define (meta-node head . children)
  (sexp-parse (string-append "(" head
                            (apply string-append
                                   (map (lambda (x) (string-append " " x)) children))
                            ")")))
(define (meta-match pattern tree) (sexp-match pattern tree))
(define (meta-rewrite tree rules)
  (qs-armory-result (%armory-rewrite tree rules)))
(define (meta-saturate tree rules)
  ;; Returns text (STOP EXTRACTED); STOP is not silently discarded.
  (qs-armory-result (%armory-saturate tree rules)))
(define (meta-select target class tree inputs tiles . rewrites)
  (qs-require (<= (length rewrites) 1) "expected at most one rewrite string")
  (qs-armory-result (%armory-select target class tree inputs tiles
                                    (if (null? rewrites) "" (car rewrites)))))

;; Rewrite the expression of a qsynth program, preserving its parameters.
;; Check the reader round trip so an s7-specific printed symbol cannot silently
;; change the program. The caller must supply semantics-preserving rules.
(define (meta-rewrite-program program rules)
  (qs-require (and (qs-form? program 'program 3) (qs-names? (cadr program)))
              "expected a qsynth program")
  (let* ((body (caddr program))
         (text (format #f "~S" body))
         (normalized (sexp-parse text))
         (roundtrip (read (open-input-string normalized))))
    (qs-require (equal? body roundtrip) "expression cannot round-trip through Armory S-expressions")
    (let* ((rewritten (meta-rewrite normalized rules))
           (result (read (open-input-string rewritten))))
      (qs-require (string=? rewritten (sexp-parse (format #f "~S" result)))
                  "rewritten expression cannot round-trip through the Scheme reader")
      (list 'program (cadr program) result))))
