# mulib-gs1

Parse parenthesized human-readable GS1 element strings for AIs 01, 17, 10, 21.

Supported AIs only. Values borrow input storage; partial output on failure must be discarded. Structural parser, not full GS1 validation.

## API

```c
typedef struct {char ai[3];const char *value;size_t len;} mulib_gs1_field;
int mulib_gs1_parse(const char *s,size_t n,mulib_gs1_field *out,size_t cap,size_t *count);
```

Define `MULIB_IMPL_GS1` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
