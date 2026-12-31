# mulib-device-backoff

Capped exponential backoff with caller-entropy full jitter.

Delay in [0,min(maximum,base*2^attempt)]. Caller supplies entropy; modulo bias is possible, not a cryptographic RNG. Reset after success.

C11, header-only static inline API; caller owns buffers and serializes access. Return 1 for success, 0 for invalid input or capacity failure, and 2 only where explicitly documented for idempotent replay. Scratch/output arrays may be unspecified on failure unless documented otherwise. No hidden allocation or external service. See `tests/test-intellimart-hardening.c`.
