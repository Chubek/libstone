# mulib-packaging

Convert complete packages to base units and back with a remainder.



## API

```c

int mulib_packaging_expand(uint64_t packs,uint64_t units,uint64_t *out);
int mulib_packaging_split(uint64_t base,uint64_t units,uint64_t *packs,uint64_t *remainder);
```

Define `MULIB_IMPL_PACKAGING` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
