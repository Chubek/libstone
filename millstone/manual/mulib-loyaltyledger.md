# mulib-loyaltyledger

Idempotent points ledger with nonnegative balances and full reversals.

Exact replay returns 2, mismatched transaction ID rejects. Reversal references one prior non-reversal, must be opposite direction and same points; no double reversal or negative balances. Persistence external.

C11, header-only static inline API; caller owns buffers and serializes access. Return 1 for success, 0 for invalid input or capacity failure, and 2 only where explicitly documented for idempotent replay. Scratch/output arrays may be unspecified on failure unless documented otherwise. No hidden allocation or external service. See `tests/test-intellimart-hardening.c`.
