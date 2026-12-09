(load "qsynth/qsynth.scm")
(load "qsynth/backends.scm")
(load "qsynth/libraries.scm")
(load "qsynth/stdlib/sexp.scm")
(load "qsynth/stdlib/meta.scm")

(define (script-main arguments)
  (let* ((compile-word
          (qs-make-compiler
           (qs-prepare-language
            '(language
               (primitive add +)
               (primitive sub -)
               (primitive mul *)
               (primitive div /)
               (primitive rem %)
               (primitive bit-and &)
               (primitive bit-or |)
               (primitive bit-xor ^)
               (primitive shl <<)
               (primitive shr >>)
               (primitive same =)
               (primitive less <)
               (primitive + +)
               (primitive - -)
               (primitive * *)
               (primitive / /)
               (primitive % %)
               (primitive & &)
               (primitive | |)
               (primitive ^ ^)
               (primitive << <<)
               (primitive >> >>)
               (primitive = =)
               (primitive < <)
               (form (twice x) (add x x))
               (form (offset x) (let ((y 3)) (twice (add x y))))
               (form (bits a b)
                 (add (bit-xor (shl a b) (shr a 2))
                      (add (bit-and a b) (bit-or a b))))))))
         (source '(program (unit count)
                    (let ((y unit) (unit count))
                      (if (same unit 10)
                          (sub (offset y) unit)
                          (mul y unit)))))
         (generic (qs-bytecode (compile-word source '())))
         (residual (qs-bytecode (compile-word source '((count 10)))))
         (libraries
          '(base arith compare logic bits fixed hash checksum random pack
            geometry color poly control stats interp vector encoding units misc)))
    (define (expect result expected)
      (qs-require (equal? result expected) "expected ~S, got ~S" expected result))

    (define (reject thunk)
      (qs-require (catch 'qsynth (lambda () (thunk) #f) (lambda args #t))
                  "expected a qsynth error"))

    (define (run-word expression)
      (qs-run (qs-bytecode
               (compile-word (list 'program '() expression) '()))
              '()))

    (define (library-run library expression)
      (let* ((language (qs-resolve-language
                        (list 'language (list 'use library))))
             (compiler (qs-make-compiler (qs-prepare-language language))))
        (qs-run (qs-bytecode
                 (compiler (list 'program '() expression) '()))
                '())))

    ;; Armory services work on compile-time S-expression text.
    (expect (sexp-parse " (add x 0) ; comment\n") "(add x 0)")
    (expect (meta-node "add" "x" "0") "(add x 0)")
    (expect (meta-match "(add ?x ?x)" "(add a b)") "#f")
    (expect (meta-match "(add ?x ?x)" "(add a a)") "((?x a))")
    (expect (meta-rewrite "(add (add x 0) 0)" "(= (add ?x 0) ?x)") "x")
    (expect (meta-saturate "(add x 0)" "(= (add ?x 0) ?x)") "(saturated x)")
    (expect (meta-rewrite-program '(program (x) (add x 0))
                                  "(= (add ?x 0) ?x)") '(program (x) x))
    (expect (meta-select "rv64" "l" "(add x y)" "(x y)"
                         "(((add ?a ?b) add (?a ?b) 1))")
            "(saturated 1 2 (0 1 ) ((2 add (0 1 ))))")
    (expect (meta-select "rv64" "l" "(twice x)" "(x)"
                         "(((add ?a ?a) add (?a ?a) 1))"
                         "(= (twice ?x) (add ?x ?x))")
            "(saturated 1 1 (0 ) ((1 add (0 0 ))))")
    (reject (lambda () (sexp-parse "(unclosed")))
    (reject (lambda () (meta-rewrite "x" "(= ?x ?unbound)")))

    (for-each
     (lambda (unit)
       (expect (qs-run residual (list unit)) (modulo (- (* 2 (+ unit 3)) 10) 65536))
       (expect (qs-run generic (list unit 10)) (qs-run residual (list unit))))
     '(0 1 5 32768 65535))
    (expect (qs-run generic '(65535 65535)) 1)
    (expect (qs-run (qs-bytecode (compile-word source '((unit 5) (count 10)))) '()) 6)
    (expect (compile-word '(program (x) (if x 2 3)) '((x 0))) '(() 1 (lit 3)))
    (reject (lambda () (compile-word '(program () (if 0 missing 7)) '())))
    (reject (lambda () (compile-word '(program (x) (twice x x)) '())))
    (reject (lambda () (compile-word '(program (x) x) '((x 1) (x 2)))))
    (reject (lambda () (qs-run generic '(7 65536))))
    (reject (lambda ()
              (qs-prepare-language '(language (form (loop x) (loop x))))))

    ;; Total word primitives: division and remainder by zero are zero, and a
    ;; shift count of 16 or more clears the word.
    (expect (run-word '(/ 7 2)) 3)
    (expect (run-word '(% 7 2)) 1)
    (expect (run-word '(/ 7 0)) 0)
    (expect (run-word '(% 7 0)) 0)
    (expect (run-word '(& 12 10)) 8)
    (expect (run-word '(| 12 10)) 14)
    (expect (run-word '(^ 12 10)) 6)
    (expect (run-word '(<< 1 15)) 32768)
    (expect (run-word '(<< 1 16)) 0)
    (expect (run-word '(>> 32768 15)) 1)
    (expect (run-word '(>> 1 16)) 0)
    (expect (compile-word '(program () (+ (/ 7 2) (<< 1 4))) '())
            '(() 0 (lit 19)))

    ;; Every shipped library must resolve, and the catalogue must remain large
    ;; enough to be useful rather than a token example.
    (qs-require (>= (length libraries) 15) "standard library is too small")
    (for-each
     (lambda (library)
       (let* ((language (qs-resolve-language
                         (list 'language (list 'use library))))
              (rules (qs-prepare-language language)))
         (qs-require (>= (length rules) 1)
                     "library ~A produced no rules" library)))
     libraries)

    ;; Representative forms from several libraries, exercised through the VM.
    (expect (library-run 'base '(saturating-add 65535 1)) 65535)
    (expect (library-run 'base '(avg-floor 5 8)) 6)
    (expect (library-run 'arith '(median3 9 2 5)) 5)
    (expect (library-run 'compare '(compare 4 9)) 1)
    (expect (library-run 'logic '(xor2 1 0)) 1)
    (expect (library-run 'bits '(popcount 65535)) 16)
    (expect (library-run 'bits '(reverse-bits 1)) 32768)
    (expect (library-run 'fixed '(q8-mul 384 512)) 768)
    (expect (library-run 'checksum '(fletcher-s1 0 255)) 0)
    (expect (library-run 'random '(random-range 1 10))
            (modulo (library-run 'hash '(lcg-nr 1)) 10))
    (expect (library-run 'pack '(bcd-decode 66)) 42)
    (expect (library-run 'geometry '(square-distance 3 4)) 25)
    (expect (library-run 'color '(rgb565 31 63 31)) 65535)
    (expect (library-run 'poly '(poly2 2 3 4 5)) 69)
    (expect (library-run 'control '(cond2 0 1 1 2 3)) 2)
    (expect (library-run 'stats '(mean3 2 5 8)) 5)
    (expect (library-run 'interp '(lerp8 0 255 8)) 127)
    (expect (library-run 'vector '(dot2 1 2 3 4)) 11)
    (expect (library-run 'encoding '(from-gray 7)) 5)
    (expect (library-run 'units '(celsius-to-fahrenheit 100)) 212)
    (expect (library-run 'misc '(mux4 2 10 20 30 40)) 30)

    ;; Shared dependencies are emitted once even when two libraries require them.
    (qs-prepare-language
     (qs-resolve-language '(language (use base bits) (use base))))
    0))
