; Illustrative homoiconic rewrite rules (S-expression form).
; Read by third_party/sfsexp or evaluated by third_party/S7.
(rewrite-rules
  (rule (name add-zero)
        (match (add ?dst ?x 0))
        (replace (copy ?dst ?x))
        (requires (same-type ?x ?dst)))
  (rule (name drop-dead)
        (match (?op ?dst))
        (replace (nothing))
        (requires (zero-uses ?dst))))
