# mulib-retail-wal

Portable checksummed retail write-ahead log record framing and ordered replay.

Wire layout: magic IMW1, sequence u64 LE, kind u32 LE, payload length u32 LE, payload, CRC32 LE over preceding fields. Decode/replay returns 2 for truncated tail, 0 for corruption or callback error; consumed identifies last complete successful record. Persist callback must synchronously ensure durable append (such as write + fsync); partial writes and ambiguous failure require host recovery before retry. Not a filesystem or database engine.

C11, header-only static inline API; caller owns buffers and serializes access. Return 1 for success, 0 for invalid input or capacity failure, and 2 only where explicitly documented for idempotent replay. Scratch/output arrays may be unspecified on failure unless documented otherwise. No hidden allocation or external service. See `tests/test-intellimart-hardening.c`.
