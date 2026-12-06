;;; qsynth: discover and compose the language libraries under stdlib/.
;;;
;;; A library file is a datum of the form
;;;
;;;   (library NAME
;;;     (requires DEPENDENCY ...)
;;;     (export NAME ...)
;;;     (primitive ALIAS OP) ...
;;;     (form (NAME ARG ...) TEMPLATE) ...)
;;;
;;; Requires are loaded first, in order, and each library contributes its own
;;; rules once. A language may write (use NAME ...) before its own rules.

(define qs-library-cache '())

(define (qs-library-file name)
  (let ((configured (getenv "QSQ_STDLIB")))
    (let loop ((directories (append (if configured (list configured) '())
                                    (list "qsynth/stdlib" "stdlib" "../stdlib"
                                          "armory/qsynth/stdlib"))))
      (if (null? directories)
          (qs-require #f "cannot find qsynth library ~A" name)
          (let ((path (string-append (car directories) "/"
                                     (symbol->string name) ".lang")))
            (if (file-exists? path)
                path
                (loop (cdr directories))))))))

(define (qs-read-library-file path)
  (with-input-from-file
   path
   (lambda ()
     (let ((datum (read)))
       (qs-require (and (not (eof-object? datum)) (eof-object? (read)))
                   "expected exactly one library datum in ~A" path)
       datum))))

(define (qs-parse-library datum name)
  (qs-require (and (pair? datum) (list? datum) (eq? (car datum) 'library))
              "expected (library NAME ...)")
  (qs-require (and (>= (length datum) 2) (eq? (cadr datum) name))
              "library ~A does not name itself ~A" name name)
  (let loop ((clauses (cddr datum)) (requires '()) (rules '()))
    (if (null? clauses)
        (list name (reverse requires) (reverse rules))
        (let ((clause (car clauses)))
          (cond
            ((and (pair? clause) (eq? (car clause) 'requires))
             (qs-require (qs-names? (cdr clause))
                         "invalid library requirements: ~S" clause)
             (loop (cdr clauses)
                   (append (reverse (cdr clause)) requires)
                   rules))
            ((and (pair? clause) (eq? (car clause) 'export))
             (qs-require (qs-names? (cdr clause))
                         "invalid library exports: ~S" clause)
             (loop (cdr clauses) requires rules))
            ((or (qs-form? clause 'primitive 3)
                 (qs-form? clause 'form 3))
             (loop (cdr clauses) requires (cons clause rules)))
            (else (qs-require #f "invalid library clause: ~S" clause)))))))

(define (qs-library-def name)
  (let ((hit (assq name qs-library-cache)))
    (if hit
        (cdr hit)
        (let* ((path (qs-library-file name))
               (definition (qs-parse-library
                            (qs-read-library-file path) name)))
          (set! qs-library-cache (cons (cons name definition) qs-library-cache))
          definition))))

(define (qs-library-order names)
  (let ((seen '())
        (ordered '()))
    (define (visit name)
      (unless (memq name seen)
        (set! seen (cons name seen))
        (let ((definition (qs-library-def name)))
          (for-each visit (cadr definition))
          (set! ordered (append ordered (caddr definition))))))
    (for-each visit names)
    ordered))

(define (qs-resolve-language datum)
  (cond
    ((and (pair? datum) (eq? (car datum) 'language))
     (let loop ((clauses (cdr datum)) (uses '()) (rules '()))
       (if (null? clauses)
           (cons 'language (append (qs-library-order uses) (reverse rules)))
           (let ((clause (car clauses)))
             (if (and (pair? clause) (eq? (car clause) 'use)
                      (qs-names? (cdr clause)))
                 (loop (cdr clauses) (append uses (cdr clause)) rules)
                 (loop (cdr clauses) uses (cons clause rules)))))))
    ((and (pair? datum) (eq? (car datum) 'library))
     (let ((definition (qs-parse-library datum (cadr datum))))
       (cons 'language
             (append (qs-library-order (cadr definition))
                     (caddr definition)))))
    (else datum)))

;; qsynth.scm calls this hook from qs-generate.
(set! qs-expand-language qs-resolve-language)
