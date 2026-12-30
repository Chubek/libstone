# mulib-binpack

First-fit one-dimensional bin packing.

Heuristic, input order determines packing; discard partial output on failure.

## API

```c

int mulib_binpack_firstfit(const uint32_t *items,size_t n,uint32_t capacity,uint32_t *remaining,size_t cap,size_t *bins,size_t *assignment);
```

Define `MULIB_IMPL_BINPACK` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
