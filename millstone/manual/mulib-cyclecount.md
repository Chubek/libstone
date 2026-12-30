# mulib-cyclecount

Select next cycle-count location by earliest due date and identifier.



## API

```c
typedef struct {uint64_t id,due;int enabled;} mulib_cyclecount_location;
int mulib_cyclecount_choose(const mulib_cyclecount_location *l,size_t n,uint64_t now,size_t *out);
```

Define `MULIB_IMPL_CYCLECOUNT` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
