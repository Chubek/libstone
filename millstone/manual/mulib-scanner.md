# mulib-scanner

Normalize ASCII scanner input by removing trailing CR/LF and rejecting controls.



## API

```c

int mulib_scanner_normalize(const char *s,size_t n,char *out,size_t cap,size_t *used);
```

Define `MULIB_IMPL_SCANNER` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
