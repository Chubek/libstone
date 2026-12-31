# mulib-purchaseorder

Purchase order line reconciliation and lifecycle.

Open immutable order lines, record bounded receives/cancellations, then close only when every line is resolved. Total is net ordered amount in minor units. No supplier transmission.

C11, header-only static inline API; caller owns buffers and serializes access. Return 1 for success, 0 for invalid input or capacity failure, and 2 only where explicitly documented for idempotent replay. Scratch/output arrays may be unspecified on failure unless documented otherwise. No hidden allocation or external service. See `tests/test-intellimart-hardening.c`.
