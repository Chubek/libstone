;;; From the repository root, regenerate word-kernel.inc with:
;;; s7-run mortarstone/P8CC/P8IR/word-kernel.scm > mortarstone/P8CC/P8IR/word-kernel.inc

(load "cornerstone/QSynth/qsynth.scm")
(load "cornerstone/QSynth/backends.scm")

(define (script-main arguments)
  (qs-require (null? arguments) "expected no arguments")
  (let* ((rules (qs-prepare-language
                 '(language (primitive add +) (primitive sub -)
                            (primitive mul *) (primitive bit-and &)
                            (primitive bit-or |) (primitive bit-xor ^)
                            (primitive eq =))))
         (compile-word (qs-make-compiler rules))
         (port (current-output-port)))
    (display "/* Regenerate with P8IR/word-kernel.scm. */\n" port)
    (display "#define qs_run evaluate_qsynth_word\n" port)
    (qs-emit-c
     (compile-word
      '(program (operation left right)
         (if (eq operation 0) (add left right)
             (if (eq operation 1) (sub left right)
                 (if (eq operation 2) (mul left right)
                     (if (eq operation 3) (bit-and left right)
                         (if (eq operation 4) (bit-or left right) (bit-xor left right)))))))
      '())
     port)
    (display "#undef qs_run\n" port))
  0)
