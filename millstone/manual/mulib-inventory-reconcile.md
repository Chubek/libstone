# mulib-inventory-reconcile

Reconcile two keyed SKU/lot/location inventory snapshots.

Produces nonzero counted-minus-expected deltas, treating absent keys as zero. Duplicate keys, overflow and insufficient capacity fail before output changes. Inputs and output must not alias.

C11, header-only static inline API; caller owns buffers and serializes access. Return 1 for success, 0 for invalid input or capacity failure, and 2 only where explicitly documented for idempotent replay. Scratch/output arrays may be unspecified on failure unless documented otherwise. No hidden allocation or external service. See `tests/test-intellimart-hardening.c`.
