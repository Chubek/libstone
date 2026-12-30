# mulib-stockvaluation

Weighted average cost of current inventory and new receipt in minor units.



## API

```c

int mulib_stockvaluation_average(uint32_t stock,uint32_t cost,uint32_t added,uint32_t price,uint32_t *out);
```

Define `MULIB_IMPL_STOCKVALUATION` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
