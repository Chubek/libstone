# mulib-cashdrawer

Build ESC/POS pulse command after validating pin, timing and host authorization.

Caller authorization and hardware timing limits are required; bytes only.

## API

```c

int mulib_cashdrawer_pulse(int authorized,uint8_t pin,uint8_t on,uint8_t off,uint8_t out[5]);
```

Define `MULIB_IMPL_CASHDRAWER` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
