# mulib-vrp

Greedy capacity-constrained route partition in supplied customer order.

Feasible partition of fixed order; route distance optimization is external.

## API

```c

int mulib_vrp_partition(const uint32_t *demand,size_t n,uint32_t capacity,size_t *vehicle,size_t *count);
```

Define `MULIB_IMPL_VRP` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
