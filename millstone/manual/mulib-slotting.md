# mulib-slotting

Demand-ranked greedy warehouse slot assignment with dimensional and load constraints.

One SKU per slot, no rotation; most demanded SKU first, nearest compatible slot next. Deterministic heuristic, not a proof of feasibility or an optimal assignment. Caller supplies n rank and assignment entries and m used flags.

C11, header-only static inline API; caller owns buffers and serializes access. Return 1 for success, 0 for invalid input or capacity failure, and 2 only where explicitly documented for idempotent replay. Scratch/output arrays may be unspecified on failure unless documented otherwise. No hidden allocation or external service. See `tests/test-intellimart-hardening.c`.
