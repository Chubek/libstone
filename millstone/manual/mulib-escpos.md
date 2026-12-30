# mulib-escpos

Build ESC/POS initialize, text and optional full-cut command stream.

Raw bytes in configured printer code page; escape controls rejected.

## API

```c

int mulib_escpos_receipt(const uint8_t *text,size_t n,int cut,uint8_t *out,size_t cap,size_t *used);
```

Define `MULIB_IMPL_ESCPOS` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
