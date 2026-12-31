# mulib-iot-telemetry

Online telemetry statistics with time gaps and threshold excursions.

Hold-last-value model on intervals no longer than max_gap; longer intervals are unknown, not excursions. Keep policy constant for a stream. Counts excursions separated by gaps or in-range samples. Units and timestamps supplied by caller.

C11, header-only static inline API; caller owns buffers and serializes access. Return 1 for success, 0 for invalid input or capacity failure, and 2 only where explicitly documented for idempotent replay. Scratch/output arrays may be unspecified on failure unless documented otherwise. No hidden allocation or external service. See `tests/test-intellimart-hardening.c`.
