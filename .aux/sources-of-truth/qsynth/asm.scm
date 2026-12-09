;;; qsynth: lower the residual word IR to target assembly through the
;;; instruction templates in armory/instr. The backend uses a simple frame:
;;; every IR node and every language slot receives a stack slot, so no
;;; register allocator is needed. Values are masked to 16 bits after each
;;; operation, matching qsynth.scm and backends.scm.

(define (qs-asm-targets) '(amd64 arm64 rv64))

(define (qs-asm-r0 target)
  (case target ((amd64) "rax") ((arm64) "x0") ((rv64) "a0")))

(define (qs-asm-r1 target)
  (case target ((amd64) "rcx") ((arm64) "x1") ((rv64) "a1")))

(define (qs-asm-r2 target)
  (case target ((amd64) "rdx") ((arm64) "x2") ((rv64) "a2")))

(define (qs-asm-align16 n)
  (* 16 (quotient (+ n 15) 16)))

(define (qs-asm-slot target slot)
  (case target
    ((amd64) (format #f "~D(%rbp)" (- (* 8 (+ slot 1)))))
    ((arm64) (format #f "[x29, #~D]" (- (* 8 (+ slot 1)))))
    ((rv64) (format #f "~D(s0)" (- (+ 16 (* 8 (+ slot 1))))))))

(define (qs-asm-load target slot register)
  (case target
    ((amd64) (list (format #f "    movq ~A, %~A" (qs-asm-slot target slot) register)))
    ((arm64)
     (let ((offset (- (* 8 (+ slot 1)))))
       (list (format #f "    mov x3, #~D" (- offset))
             (format #f "    sub x3, x29, x3")
             (format #f "    ldr ~A, [x3]" register))))
    ((rv64)
     (let ((offset (- (+ 16 (* 8 (+ slot 1))))))
       (list (format #f "    li t0, ~D" offset)
             "    add t0, s0, t0"
             (format #f "    ld ~A, 0(t0)" register))))))

(define (qs-asm-store target register slot)
  (case target
    ((amd64) (list (format #f "    movq %~A, ~A" register (qs-asm-slot target slot))))
    ((arm64)
     (let ((offset (- (* 8 (+ slot 1)))))
       (list (format #f "    mov x3, #~D" (- offset))
             (format #f "    sub x3, x29, x3")
             (format #f "    str ~A, [x3]" register))))
    ((rv64)
     (let ((offset (- (+ 16 (* 8 (+ slot 1))))))
       (list (format #f "    li t0, ~D" offset)
             "    add t0, s0, t0"
             (format #f "    sd ~A, 0(t0)" register))))))

(define (qs-asm-copy target destination source)
  (append (qs-asm-load target source (qs-asm-r0 target))
          (qs-asm-store target (qs-asm-r0 target) destination)))

(define (qs-asm-imm target value)
  (case target
    ((amd64) (format #f "    movq $~D, %rax" value))
    ((arm64) (format #f "    mov w0, #~D" value))
    ((rv64) (format #f "    li a0, ~D" value))))

(define (qs-asm-mask target)
  (case target
    ((amd64) (list "    andq $65535, %rax"))
    ((arm64) (list "    and w0, w0, #0xffff"))
    ((rv64) (list "    slli a0, a0, 48"
                  "    srli a0, a0, 48"))))

(define (qs-asm-branch-zero target label)
  (case target
    ((amd64) (list "    cmpq $0, %rax"
                   (format #f "    je ~A" label)))
    ((arm64) (list (format #f "    cbz x0, ~A" label)))
    ((rv64) (list (format #f "    beqz a0, ~A" label)))))

(define (qs-asm-jump target label)
  (case target
    ((amd64) (format #f "    jmp ~A" label))
    ((arm64) (format #f "    b ~A" label))
    ((rv64) (format #f "    j ~A" label))))

(define (qs-asm-suffix target)
  (case target ((amd64) "q") ((arm64) "") ((rv64) "w")))

(define (qs-asm-catalog-name op)
  (case op
    ((+) 'add)
    ((-) 'sub)
    ((*) 'mul)
    ((&) 'and)
    ((|) 'or)
    ((^) 'xor)
    ((<<) 'shl)
    ((>>) 'shr)
    ((/) 'udiv)
    ((%) 'urem)
    ((=) 'flagieq)
    ((<) 'flagiult)
    (else op)))

(define (qs-asm-template-lines target catalog name registers suffix)
  (let* ((block (qs-instr-select catalog name))
         (text (qs-instr-expand block target registers suffix)))
    (map (lambda (line) (string-append "    " (qs-string-trim line)))
         (qs-string-split text #\newline))))

(define (qs-asm-bin target catalog op left right result fresh-label)
  (let* ((r0 (qs-asm-r0 target))
         (r1 (qs-asm-r1 target))
         (r2 (qs-asm-r2 target))
         (registers (list (cons 'rs1 r0) (cons 'rs2 r1)
                          (cons 'rd r0) (cons 'scratch r2)))
         (suffix (qs-asm-suffix target))
         (load (append (qs-asm-load target left r0)
                       (qs-asm-load target right r1)))
         (store (qs-asm-store target r0 result))
         (mask (qs-asm-mask target)))
    (define (template name) (qs-asm-template-lines target catalog name registers suffix))
    (case op
      ((+ - * & | ^)
       (append load (template (qs-asm-catalog-name op)) mask store))
      ((<< >>)
       (let ((zero (fresh-label))
             (done (fresh-label)))
         (append
          load
          (case target
            ((amd64) (list "    cmpq $16, %rcx"
                           (format #f "    jae ~A" zero)))
            ((arm64) (list "    cmp x1, #16"
                           (format #f "    b.hs ~A" zero)))
            ((rv64) (list "    li t0, 16"
                          (format #f "    bgeu a1, t0, ~A" zero))))
          (template (qs-asm-catalog-name op))
          (list (qs-asm-jump target done)
                (format #f "~A:" zero))
          (case target
            ((amd64) (list "    xorq %rax, %rax"))
            ((arm64) (list "    mov x0, #0"))
            ((rv64) (list "    li a0, 0")))
          (list (format #f "~A:" done))
          mask
          store)))
      ((/ %)
       (let ((zero (fresh-label))
             (done (fresh-label)))
         (append
          load
          (case target
            ((amd64) (list "    cmpq $0, %rcx"
                           (format #f "    je ~A" zero)
                           "    xorq %rdx, %rdx"
                           "    divq %rcx"))
            ((arm64) (list (format #f "    cbz x1, ~A" zero)))
            ((rv64) (list (format #f "    beqz a1, ~A" zero))))
          (cond
            ((eq? target 'amd64)
             (if (eq? op '/)
                 (list (format #f "    jmp ~A" done))
                 (list "    movq %rdx, %rax"
                       (format #f "    jmp ~A" done))))
            (else
             (append (template (if (eq? op '/) 'udiv 'urem))
                     (list (qs-asm-jump target done)))))
          (list (format #f "~A:" zero))
          (case target
            ((amd64) (list "    xorq %rax, %rax"))
            ((arm64) (list "    mov x0, #0"))
            ((rv64) (list "    li a0, 0")))
          (list (format #f "~A:" done))
          mask
          store)))
      ((= <)
       (let ((flag (if (eq? op '=) 'flagieq 'flagiult)))
         (append
          load
          (case target
            ((amd64) (list "    cmpq %rcx, %rax"))
            ((arm64) (list "    cmp x0, x1"))
            ((rv64) (if (eq? op '=)
                        (list "    xor a0, a0, a1")
                        '())))
          (if (eq? target 'rv64)
              (if (eq? op '=)
                  (qs-asm-template-lines target catalog 'reqz registers suffix)
                  (qs-asm-template-lines target catalog 'cultl registers suffix))
              (qs-asm-template-lines target catalog flag registers suffix))
          mask
          store)))
      (else (qs-require #f "assembly backend does not support operator ~A" op)))))

(define (qs-asm-node-count node)
  (case (car node)
    ((lit get) 1)
    ((bind) (+ 1
               (qs-asm-node-count (caddr node))
               (qs-asm-node-count (cadddr node))))
    ((if) (+ 1
             (qs-asm-node-count (cadr node))
             (qs-asm-node-count (caddr node))
             (qs-asm-node-count (cadddr node))))
    ((bin) (+ 1
              (qs-asm-node-count (caddr node))
              (qs-asm-node-count (cadddr node))))))

(define (qs-asm-body target catalog program)
  (let* ((r0 (qs-asm-r0 target))
         (first-free (cadr program))
         (node-count (qs-asm-node-count (caddr program)))
         (slots (+ first-free node-count 4))
         (next-slot first-free)
         (next-label 0)
         (code '()))
    (define (emit lines)
      (set! code (append code lines)))
    (define (fresh-slot)
      (let ((slot next-slot))
        (set! next-slot (+ next-slot 1))
        slot))
    (define (fresh-label)
      (let ((label (format #f ".Lqs~D" next-label)))
        (set! next-label (+ next-label 1))
        label))
    (define (compile node)
      (let ((result (fresh-slot)))
        (case (car node)
          ((lit)
           (emit (append (list (qs-asm-imm target (cadr node)))
                         (qs-asm-store target r0 result))))
          ((get)
           (emit (append (qs-asm-load target (cadr node) r0)
                         (qs-asm-store target r0 result))))
          ((bind)
           (let ((value (compile (caddr node))))
             (emit (qs-asm-copy target (cadr node) value))
             (let ((body (compile (cadddr node))))
               (emit (qs-asm-copy target result body)))))
          ((if)
           (let ((test (compile (cadr node)))
                 (else-label (fresh-label))
                 (end-label (fresh-label)))
             (emit (qs-asm-load target test r0))
             (emit (qs-asm-branch-zero target else-label))
             (let ((yes (compile (caddr node))))
               (emit (qs-asm-copy target result yes)))
             (emit (list (qs-asm-jump target end-label)
                         (format #f "~A:" else-label)))
             (let ((no (compile (cadddr node))))
               (emit (qs-asm-copy target result no)))
             (emit (list (format #f "~A:" end-label)))))
          ((bin)
           (let ((left (compile (caddr node)))
                 (right (compile (cadddr node))))
             (emit (qs-asm-bin target catalog (cadr node)
                               left right result fresh-label)))))
        result))
    (let ((root (compile (caddr program))))
      (list code root slots))))

(define (qs-asm-frame target slots)
  (case target
    ((amd64) (qs-asm-align16 (* 8 slots)))
    ((arm64) (qs-asm-align16 (* 8 slots)))
    ((rv64) (qs-asm-align16 (+ 16 (* 8 slots))))))

(define (qs-asm-arg-registers target)
  (case target
    ((amd64) '("rdi" "rsi" "rdx" "rcx" "r8" "r9"))
    ((arm64) '("x0" "x1" "x2" "x3" "x4" "x5" "x6" "x7"))
    ((rv64) '("a0" "a1" "a2" "a3" "a4" "a5" "a6" "a7"))))

(define (qs-asm-store-arg target register slot)
  (case target
    ((amd64) (format #f "    movq %~A, ~A" register (qs-asm-slot target slot)))
    ((arm64) (format #f "    str ~A, ~A" register (qs-asm-slot target slot)))
    ((rv64) (format #f "    sd ~A, ~A" register (qs-asm-slot target slot)))))

(define (qs-emit-asm program port target)
  (qs-require (memq target (qs-asm-targets))
              "unknown assembly target: ~A" target)
  (let* ((catalog (qs-instr-load target))
         (body (qs-asm-body target catalog program))
         (code (car body))
         (root (cadr body))
         (slots (caddr body))
         (frame (qs-asm-frame target slots))
         (arguments (qs-asm-arg-registers target)))
    (qs-require (<= (length (car program)) (length arguments))
                "too many parameters for ~A (at most ~A)"
                target (length arguments))
    (display "/* Generated by qsynth from the Armory instruction catalog. */\n" port)
    (display "    .text\n    .globl qs_run\n    .type qs_run, @function\n" port)
    (display "qs_run:\n" port)
    (case target
      ((amd64)
       (display "    pushq %rbp\n    movq %rsp, %rbp\n" port)
       (format port "    subq $~D, %rsp\n" frame))
      ((arm64)
       (display "    stp x29, x30, [sp, #-16]!\n    mov x29, sp\n" port)
       (format port "    mov x3, #~D\n    sub sp, sp, x3\n" frame))
      ((rv64)
       (format port "    addi sp, sp, -~D\n" frame)
       (format port "    sd ra, ~D(sp)\n" (- frame 8))
       (format port "    sd s0, ~D(sp)\n" (- frame 16))
       (format port "    addi s0, sp, ~D\n" frame)))
    (let store-args ((params (car program)) (registers arguments))
      (unless (null? params)
        (display (qs-asm-store-arg target (car registers) (cdar params)) port)
        (newline port)
        (store-args (cdr params) (cdr registers))))
    (for-each (lambda (line) (display line port) (newline port)) code)
    (for-each (lambda (line) (display line port) (newline port))
              (qs-asm-load target root (qs-asm-r0 target)))
    (case target
      ((amd64) (display "    leave\n    ret\n" port))
      ((arm64)
       (display "    mov sp, x29\n    ldp x29, x30, [sp], #16\n    ret\n" port))
      ((rv64)
       (display "    ld ra, -8(s0)\n    addi sp, s0, 0\n" port)
       (display "    ld s0, -16(sp)\n    ret\n" port)))
    (display "    .size qs_run, .-qs_run\n" port)
    (display "    .section .note.GNU-stack,\"\",@progbits\n" port)))
