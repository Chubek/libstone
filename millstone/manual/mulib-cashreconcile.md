# mulib-cashreconcile

Count denomination inventory and reconcile a cash drawer.

All amounts in a single currency’s minor units; refund/payout totals are nonnegative. Reject duplicate denominations and impossible expected cash.

C11, header-only static inline API; caller owns buffers and serializes access. Return 1 for success, 0 for invalid input or capacity failure, and 2 only where explicitly documented for idempotent replay. Scratch/output arrays may be unspecified on failure unless documented otherwise. No hidden allocation or external service. See `tests/test-intellimart-hardening.c`.
