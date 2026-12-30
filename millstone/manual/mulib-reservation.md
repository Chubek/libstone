# mulib-reservation

Reserve and release bounded capacity.



## API

```c
typedef struct {uint64_t capacity,reserved;} mulib_reservation_state;
int mulib_reservation_take(mulib_reservation_state *s,uint64_t n);
int mulib_reservation_release(mulib_reservation_state *s,uint64_t n);
```

Define `MULIB_IMPL_RESERVATION` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
