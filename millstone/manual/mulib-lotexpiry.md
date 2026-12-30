# mulib-lotexpiry

Calculate days to expiry from signed day ordinals, with overflow checking.



## API

```c

int mulib_lotexpiry_days(int64_t expiry,int64_t today,int64_t *days);
```

Define `MULIB_IMPL_LOTEXPIRY` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
