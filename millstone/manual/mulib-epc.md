# mulib-epc

Encode and decode hexadecimal EPC byte sequences.

Raw EPC octets, no SGTIN partition or URI semantics.

## API

```c

int mulib_epc_decode(const char *s,size_t n,uint8_t *out,size_t cap,size_t *used);
int mulib_epc_encode(const uint8_t *s,size_t n,char *out,size_t cap);
```

Define `MULIB_IMPL_EPC` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
