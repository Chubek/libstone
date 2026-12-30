# mulib-idempotency

Bounded request/result index using full caller-provided 32-byte payload fingerprints.

Persistence and cryptographic fingerprint calculation are caller responsibilities.

## API

```c
typedef struct {uint64_t id,result;uint8_t fingerprint[32];} mulib_idempotency_entry;
int mulib_idempotency_record(mulib_idempotency_entry *e,size_t *n,size_t cap,uint64_t id,const uint8_t digest[32],uint64_t result,uint64_t *original);
```

Define `MULIB_IMPL_IDEMPOTENCY` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
