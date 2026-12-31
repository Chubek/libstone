# mulib-planogram

Shelf-facing geometry, load and overlap validation.

Each shelf has one horizontal row of facings, no stacking. Width, height and depth share units; max_load and per-facing weight share units.

C11, header-only static inline API; caller owns buffers and serializes access. Return 1 for success, 0 for invalid input or capacity failure, and 2 only where explicitly documented for idempotent replay. Scratch/output arrays may be unspecified on failure unless documented otherwise. No hidden allocation or external service. See `tests/test-intellimart-hardening.c`.
