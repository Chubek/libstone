# mulib-coupon

Consume coupon usage within an effective interval and usage limit.



## API

```c
typedef struct {uint64_t start,end;uint32_t limit,used;} mulib_coupon_state;
int mulib_coupon_redeem(mulib_coupon_state *s,uint64_t now);
```

Define `MULIB_IMPL_COUPON` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
