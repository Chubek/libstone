# mulib-canbus

Validate classic CAN and CAN FD frame metadata and identifier filters.



## API

```c
typedef struct {uint32_t id;uint8_t length,extended,fd,remote;uint8_t payload[64];} mulib_canbus_frame;
int mulib_canbus_valid(const mulib_canbus_frame *f);
int mulib_canbus_matches(const mulib_canbus_frame *f,uint32_t id,uint32_t mask,int extended);
```

Define `MULIB_IMPL_CANBUS` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
