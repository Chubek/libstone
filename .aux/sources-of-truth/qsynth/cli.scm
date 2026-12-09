(load "qsynth/qsynth.scm")
(load "qsynth/libraries.scm")
(load "qsynth/backends.scm")
(load "qsynth/instr.scm")
(load "qsynth/asm.scm")
(load "qsynth/stdlib/sexp.scm")
(load "qsynth/stdlib/meta.scm")

(define (qs-read-one path)
  (with-input-from-file
   path
   (lambda ()
     (let ((datum (read)))
       (qs-require (and (not (eof-object? datum)) (eof-object? (read)))
                   "expected exactly one datum in ~A" path)
       datum))))

(define (qs-print value)
  (write value)
  (newline))

(define (qs-static-bindings arguments index argc)
  (if (or (= argc index)
          (string=? (list-ref arguments index) "-"))
      '()
      (qs-read-one (list-ref arguments index))))

(define (script-main arguments)
  (let ((argc (length arguments))
        (usage (string-append
                "usage: s7-run qsynth/cli.scm generate LANGUAGE\n"
                "   or: s7-run qsynth/cli.scm {residual|bytecode|c} COMPILER PROGRAM [STATIC]\n"
                "   or: s7-run qsynth/cli.scm asm TARGET COMPILER PROGRAM [STATIC]\n"
                "   or: s7-run qsynth/cli.scm run COMPILER PROGRAM STATIC INPUTS\n"
                "   or: s7-run qsynth/cli.scm rewrite PROGRAM RULES\n"
                "   or: s7-run qsynth/cli.scm targets\n"
                "TARGET is one of amd64, arm64, or rv64.\n"
                "Use - for STATIC when there are no static bindings.")))
    (qs-require (pair? arguments) usage)
    (let ((command (string->symbol (car arguments))))
      (case command
        ((generate)
         (qs-require (= argc 2) usage)
         (qs-generate (qs-read-one (cadr arguments)) (current-output-port)))
        ((rewrite)
         (qs-require (= argc 3) usage)
         (let ((rules (apply string-append
                             (map (lambda (line) (string-append line "\n"))
                                  (qs-read-lines (caddr arguments))))))
           (qs-print (meta-rewrite-program (qs-read-one (cadr arguments)) rules))))
        ((targets)
         (qs-require (= argc 1) usage)
         (for-each (lambda (target) (display target) (newline))
                   (qs-asm-targets)))
        ((residual bytecode c run asm)
         (qs-require
          (case command
            ((run) (= argc 5))
            ((asm) (<= 4 argc 5))
            (else (<= 3 argc 4)))
          usage)
         (if (eq? command 'asm)
             (let ((target (string->symbol (cadr arguments)))
                   (compiler (caddr arguments))
                   (program (cadddr arguments)))
               (load compiler)
               (qs-emit-asm
                (qs-generated-compiler
                 (qs-read-one program)
                 (qs-static-bindings arguments 4 argc))
                (current-output-port)
                target))
             (begin
               (load (cadr arguments))
               (let* ((known (qs-static-bindings arguments 3 argc))
                      (program (qs-generated-compiler
                                (qs-read-one (caddr arguments)) known)))
                 (case command
                   ((residual) (qs-print program))
                   ((bytecode)
                    (let ((bytecode (qs-bytecode program)))
                      (qs-print (list (car bytecode) (cadr bytecode)
                                      (vector->list (caddr bytecode))))))
                   ((c) (qs-emit-c program (current-output-port)))
                   ((run) (qs-print (qs-run (qs-bytecode program)
                                            (qs-read-one (list-ref arguments 4))))))))))
        (else (qs-require #f usage)))))
  0)
