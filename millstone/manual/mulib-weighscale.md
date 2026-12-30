# mulib-weighscale

Parse the workbook's fictional sequence, grams, stability, unit line protocol.

Fictional test protocol, not vendor scale compatibility. Caller bounds range and freshness.

## API

```c
typedef struct {uint64_t seq;uint32_t grams;int stable;} mulib_weighscale_sample;
int mulib_weighscale_parse(const char *s,size_t n,mulib_weighscale_sample *out);
```

Define `MULIB_IMPL_WEIGHSCALE` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
