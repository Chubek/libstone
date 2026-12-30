# mulib-modbus-tcp

Encode/decode Modbus MBAP header and PDU framing.



## API

```c
typedef struct {uint16_t transaction;uint8_t unit;const uint8_t *pdu;size_t length;} mulib_modbus_tcp_frame;
int mulib_modbus_tcp_encode(mulib_modbus_tcp_frame f,uint8_t *out,size_t cap,size_t *used);
int mulib_modbus_tcp_decode(const uint8_t *p,size_t n,mulib_modbus_tcp_frame *out);
```

Define `MULIB_IMPL_MODBUS_TCP` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
