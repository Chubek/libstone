# mulib-tspl

Build a single safe ASCII text label command for TSPL.

Fixed origin and font; printer-specific setup and transport are external. Rejects command delimiters instead of escaping.

## API

```c

int mulib_tspl_label(const char *text,size_t n,char *out,size_t cap,size_t *used);
```

Define `MULIB_IMPL_TSPL` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
