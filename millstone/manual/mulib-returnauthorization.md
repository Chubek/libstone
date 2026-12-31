# mulib-returnauthorization

Bound cumulative sale-line returns and monetary refunds with idempotent authorization.

Host supplies immutable trusted original sale terms. Caps aggregate units and refund money, not per-unit pricing policy; exact ID replay returns 2. A successful authorization is not proof of money transfer.

C11, header-only static inline API; caller owns buffers and serializes access. Return 1 for success, 0 for invalid input or capacity failure, and 2 only where explicitly documented for idempotent replay. Scratch/output arrays may be unspecified on failure unless documented otherwise. No hidden allocation or external service. See `tests/test-intellimart-hardening.c`.
