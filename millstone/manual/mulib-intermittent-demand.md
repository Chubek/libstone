# mulib-intermittent-demand

Croston and bias-adjusted SBA forecast updates.

Croston and SBA interface; the TSB variant is described below.

## API

```c
typedef struct {double size,interval;uint64_t gap;int initialized;} mulib_intermittent_demand_state;
int mulib_intermittent_demand_update(mulib_intermittent_demand_state *s,double y,double alpha,double *croston,double *sba);
```

Define `MULIB_IMPL_INTERMITTENT_DEMAND` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.

## Additional operations

TSB updates demand probability each observation and conditional size on positive observations. Initialize from the first observation.

```c

typedef struct {double probability,size;int initialized;} mulib_intermittent_demand_tsb;
int mulib_intermittent_demand_tsb_update(mulib_intermittent_demand_tsb *s,double y,double alpha,double beta,double *forecast);

```
