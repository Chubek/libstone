# mulib-arrivalprocess

Deterministic exponential interarrival samples using xorshift64*.

Simulation PRNG, not cryptographic. Math library results can differ across platforms.

## API

```c

int mulib_arrivalprocess_next(uint64_t *seed,double rate,double *out);
```

Define `MULIB_IMPL_ARRIVALPROCESS` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
