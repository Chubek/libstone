# mulib-priceaudit

Audit versioned shelf/POS prices against authoritative expected prices.

Report unknown, missing, stale, future and mismatched observations. When both sides exist, delta is observed minus expected (minor units). Inputs must have one price per SKU; no partial output on failure.

C11, header-only static inline API; caller owns buffers and serializes access. Return 1 for success, 0 for invalid input or capacity failure, and 2 only where explicitly documented for idempotent replay. Scratch/output arrays may be unspecified on failure unless documented otherwise. No hidden allocation or external service. See `tests/test-intellimart-hardening.c`.
