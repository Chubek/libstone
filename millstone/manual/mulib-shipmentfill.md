# mulib-shipmentfill

Compute item and order fill rates for supplied ordered and delivered quantities.



## API

```c

int mulib_shipmentfill_rate(const uint32_t *ordered,const uint32_t *delivered,size_t n,double *items,double *orders);
```

Define `MULIB_IMPL_SHIPMENTFILL` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
