# mulib-stockhold

Identified inventory holds with expiry and bounded consumption.

Reservations count only unused, unexpired, open quantities. Reserve/release replay returns 2; consumption is not replay-safe and must be paired with an idempotent stock transaction. Caller supplies current on-hand stock and monotonic time.

C11, header-only static inline API; caller owns buffers and serializes access. Return 1 for success, 0 for invalid input or capacity failure, and 2 only where explicitly documented for idempotent replay. Scratch/output arrays may be unspecified on failure unless documented otherwise. No hidden allocation or external service. See `tests/test-intellimart-hardening.c`.
