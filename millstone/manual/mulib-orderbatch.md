# mulib-orderbatch

Multi-capacity order batching with stable first fit.

Input order is batching priority; caller supplies cap remaining entries and n assignments. Greedy heuristic and indivisible orders.

C11, header-only static inline API; caller owns buffers and serializes access. Return 1 for success, 0 for invalid input or capacity failure, and 2 only where explicitly documented for idempotent replay. Scratch/output arrays may be unspecified on failure unless documented otherwise. No hidden allocation or external service. See `tests/test-intellimart-hardening.c`.
