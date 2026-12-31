# mulib-device-command

Device generation/sequence command state machine with bounded retries.

One in-flight command per state, caller retains serialized payload and sends on start/retry. Duplicate acknowledged command returns 2. Receiver must deduplicate generation/sequence; clock is monotonic across generations.

C11, header-only static inline API; caller owns buffers and serializes access. Return 1 for success, 0 for invalid input or capacity failure, and 2 only where explicitly documented for idempotent replay. Scratch/output arrays may be unspecified on failure unless documented otherwise. No hidden allocation or external service. See `tests/test-intellimart-hardening.c`.
