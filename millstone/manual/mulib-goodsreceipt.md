# mulib-goodsreceipt

Atomic purchase-order receipt posting with receipt identity.

One receipt per unique ID, unique SKU per batch. Exact ordered replay returns 2, conflicting replay fails. On failure neither order nor logical log changes. Durable transaction belongs to the host.

C11, header-only static inline API; caller owns buffers and serializes access. Return 1 for success, 0 for invalid input or capacity failure, and 2 only where explicitly documented for idempotent replay. Scratch/output arrays may be unspecified on failure unless documented otherwise. No hidden allocation or external service. See `tests/test-intellimart-hardening.c`.
