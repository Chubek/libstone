# mulib-queuing

M/M/1 steady-state utilization and mean waiting times.



## API

```c
typedef struct {double utilization,system,queue;} mulib_queuing_result;
int mulib_queuing_mm1(double arrival,double service,mulib_queuing_result *out);
```

Define `MULIB_IMPL_QUEUING` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
