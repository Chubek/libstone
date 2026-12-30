# mulib-gs1-128

Convert a GS1 field sequence into Code 128 subset C codewords with FNC1 and checksum.

Numeric subset only, initial FNC1. Caller provides AI digits. No variable-length separators or rasterization.

## API

```c

int mulib_gs1_128_numeric(const char *digits,size_t n,uint8_t *words,size_t cap,size_t *used);
```

Define `MULIB_IMPL_GS1_128` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
