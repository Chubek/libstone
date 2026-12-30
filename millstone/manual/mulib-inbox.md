# mulib-inbox

Record unique origin/generation/sequence triples in bounded caller memory.

Commit this index together with the event effect; no durable store in this kernel.

## API

```c
typedef struct {uint64_t origin,generation,seq;} mulib_inbox_key;
int mulib_inbox_accept(mulib_inbox_key *keys,size_t *n,size_t cap,mulib_inbox_key k);
```

Define `MULIB_IMPL_INBOX` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
