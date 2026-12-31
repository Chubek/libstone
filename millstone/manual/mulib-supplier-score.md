# mulib-supplier-score

Deterministic weighted supplier scorecard with hard eligibility.

Five caller-defined benefit criteria (e.g. delivery, quality, cost, compliance, resilience), normalized 0–10,000. Weighted numerator is exact; stable ID breaks ties. Eligibility is a hard constraint.

C11, header-only static inline API; caller owns buffers and serializes access. Return 1 for success, 0 for invalid input or capacity failure, and 2 only where explicitly documented for idempotent replay. Scratch/output arrays may be unspecified on failure unless documented otherwise. No hidden allocation or external service. See `tests/test-intellimart-hardening.c`.
