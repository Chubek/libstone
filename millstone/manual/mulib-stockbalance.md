# mulib-stockbalance

Derive available stock from physical, reserved and quarantine amounts.



## API

```c

int mulib_stockbalance_available(uint64_t physical,uint64_t reserved,uint64_t quarantine,uint64_t *out);
```

Define `MULIB_IMPL_STOCKBALANCE` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
