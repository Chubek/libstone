# mulib-repotrust

`mulib_repotrust_accept` verifies SHA-256 payload binding, role, signed version and expiry, threshold signatures over a fixed canonical message, distinct public keys and local rollback/equivocation checks. Define MULIB_REPOTRUST_OPENSSL and link -lcrypto for Ed25519 verification; other cryptographic backends can be injected. Define _POSIX_C_SOURCE=200809L and MULIB_REPOTRUST_POSIX for atomic, fsync-backed per-role version state. Caller must pin role-specific keys and exclusively lock the trusted directory across read/verify/write. Local state CRC is corruption detection, not a local-adversary defense. No TUF JSON/key rotation, delegation or repository protocol implementation.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_repotrust(const uint64_t *trusted,size_t n,const uint64_t *verified,size_t m,size_t threshold,uint64_t version,uint64_t minimum);
```
