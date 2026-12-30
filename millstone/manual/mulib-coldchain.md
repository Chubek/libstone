# mulib-coldchain

Accumulate excursion time under a caller-supplied threshold with sample-and-hold semantics.

Keep thresholds constant for a stream. No food safety classification.

## API

```c
typedef struct {uint64_t last,excursion;double value;int initialized;} mulib_coldchain_state;
int mulib_coldchain_sample(mulib_coldchain_state *s,uint64_t time,double value,double low,double high);
```

Define `MULIB_IMPL_COLDCHAIN` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
