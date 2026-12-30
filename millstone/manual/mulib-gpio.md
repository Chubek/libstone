# mulib-gpio

Time-based binary input debounce with edge notification.



## API

```c
typedef struct {uint64_t since,last;uint8_t stable,candidate,initialized;} mulib_gpio_state;
int mulib_gpio_sample(mulib_gpio_state *s,uint64_t now,int level,uint64_t debounce,int *edge);
```

Define `MULIB_IMPL_GPIO` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
