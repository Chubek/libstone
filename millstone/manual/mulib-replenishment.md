# mulib-replenishment

Order-up-to replenishment with lead demand, case multiples and supplier constraints.

All amounts are integral units. Zero maximum denotes no maximum. Reports unmet target when the maximum or minimum order constraint prevents replenishment; no forecast is generated.

C11, header-only static inline API; caller owns buffers and serializes access. Return 1 for success, 0 for invalid input or capacity failure, and 2 only where explicitly documented for idempotent replay. Scratch/output arrays may be unspecified on failure unless documented otherwise. No hidden allocation or external service. See `tests/test-intellimart-hardening.c`.
