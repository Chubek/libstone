;;; Compile-time S-expression services. These are Scheme host procedures,
;;; not word-valued forms in a qsynth language.
(define (qs-armory-result result)
  (if (car result) (cdr result)
      (qs-require #f "Armory: ~A" (cdr result))))

;; Armory's reader has its own documented atom/string syntax, not s7's full
;; reader syntax. This interface takes and returns text to preserve that fact.
(define (sexp-parse text)
  (qs-armory-result (%armory-parse text)))
(define (sexp-match pattern subject)
  (qs-armory-result (%armory-match pattern subject)))
