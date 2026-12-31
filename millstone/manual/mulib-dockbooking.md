# mulib-dockbooking

Non-overlapping loading-dock reservations and earliest-gap search.

Half-open intervals, no overlapping active reservations on one dock. Exact reservation/cancellation replay returns 2; cancelled IDs are retained.

C11, header-only static inline API; caller owns buffers and serializes access. Return 1 for success, 0 for invalid input or capacity failure, and 2 only where explicitly documented for idempotent replay. Scratch/output arrays may be unspecified on failure unless documented otherwise. No hidden allocation or external service. See `tests/test-intellimart-hardening.c`.
