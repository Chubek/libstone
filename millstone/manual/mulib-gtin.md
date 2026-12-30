# mulib-gtin

Validate GS1 modulo-10 check digit and identifier length.



## API

```c

int mulib_gtin_valid(const char *s,size_t n);
```

Define `MULIB_IMPL_GTIN` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
