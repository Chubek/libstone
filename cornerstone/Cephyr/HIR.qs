; Cephyr HIR rewrite conformance probe (QSynth 16-bit fragment).
;
; The program returns the number of HIR rewrite equations that hold for the
; input word x. The harness `hir/tests/test_qsynth_probe.py` expects the value
; below to equal the number of `eq` checks. A failed check contributes zero,
; so a mismatch is visible without relying on QSynth having a richer
; diagnostic channel.
;
; Every equation here is also represented in cornerstone/Cephyr/hir/*.hirpass
; or is a documented algebraic consequence of those passes. The probe is an
; independent check of the word algebra, not a proof for 64-bit HIR.
(program (x)
  (add (eq (add x 0) x) (add (eq (add 0 x) x) (add (eq (sub x 0) x) (add (eq (mul x 1) x) (add (eq (mul x 0) 0) (add (eq (bit-and x 65535) x) (add (eq (bit-and x 0) 0) (add (eq (bit-or x 0) x) (add (eq (bit-or x 65535) 65535) (add (eq (bit-xor x 0) x) (add (eq (bit-xor x x) 0) (add (eq (sub x x) 0) (add (eq (shl x 0) x) (add (eq (shr x 0) x) (add (eq (div x 1) x) (add (eq (rem x 1) 0) (add (eq (eq x x) 1) (add (eq (lt x x) 0) (add (eq (mul x 2) (shl x 1)) (add (eq (mul x 8) (shl x 3)) (add (eq (div x 8) (shr x 3)) (add (eq (rem x 8) (bit-and x 7)) (add (eq (add (add x 3) 4) (add x 7)) (add (eq (mul (mul x 3) 4) (mul x 12)) (add (eq (bit-xor (bit-xor x 3) 4) (bit-xor x 7)) (add (eq (sub (add x 5) 5) x) (add (eq (bit-and x (bit-or x 5)) x) (add (eq (bit-or x (bit-and x 5)) x) (add (eq (select (eq x x) 7 9) 7) (add (eq (select 0 7 9) 9) (add (eq (add x x) (shl x 1)) (eq (bit-and 65535 x) x)))))))))))))))))))))))))))))))))
