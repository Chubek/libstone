# mulib-retail-taxallocation

Allocate invoice-level rounded tax by largest remainder.

One tax group with rate 0–10,000 basis points; round total half-up and distribute residual units by largest remainder, stable line ID ties. The remainder field is scratch, not original remainder after allocation. Not a tax jurisdiction engine.

C11, header-only static inline API; caller owns buffers and serializes access. Return 1 for success, 0 for invalid input or capacity failure, and 2 only where explicitly documented for idempotent replay. Scratch/output arrays may be unspecified on failure unless documented otherwise. No hidden allocation or external service. See `tests/test-intellimart-hardening.c`.
