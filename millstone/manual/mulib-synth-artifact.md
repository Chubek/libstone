# mulib-synth-artifact

Validate signed synthesizer artifact manifests against an execution policy.

Signature covers 88-byte canonical IMA1 manifest (ABI u32 LE, capabilities u64 LE, artifact size u64 LE, 32-byte spec digest and artifact digest). Host must supply trusted cryptographic digest and signature verification (e.g. SHA-256 and Ed25519), immutable bytes and trusted keys. Authorization is not sandboxing or proof of program correctness.

C11, header-only static inline API; caller owns buffers and serializes access. Return 1 for success, 0 for invalid input or capacity failure, and 2 only where explicitly documented for idempotent replay. Scratch/output arrays may be unspecified on failure unless documented otherwise. No hidden allocation or external service. See `tests/test-intellimart-hardening.c`.
