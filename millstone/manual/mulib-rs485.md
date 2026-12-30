# mulib-rs485

Half-duplex transmit, turnaround and receive state machine.



## API

```c
typedef enum {mulib_rs485_RX,mulib_rs485_TX,mulib_rs485_TURN} mulib_rs485_phase;
typedef struct {mulib_rs485_phase phase;uint64_t at;} mulib_rs485_state;
int mulib_rs485_start(mulib_rs485_state *s);
int mulib_rs485_drained(mulib_rs485_state *s,uint64_t now,uint64_t delay);
int mulib_rs485_poll(mulib_rs485_state *s,uint64_t now);
```

Define `MULIB_IMPL_RS485` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
