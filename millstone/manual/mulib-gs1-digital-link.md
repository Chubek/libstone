# mulib-gs1-digital-link

Extract the GTIN segment from a restricted HTTPS Digital Link URI.

Restricted unescaped /01/GTIN path, no resolver, no URL normalization.

## API

```c

int mulib_gs1_digital_link_gtin(const char *uri,size_t n,char out[15]);
```

Define `MULIB_IMPL_GS1_DIGITAL_LINK` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
