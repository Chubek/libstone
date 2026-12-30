# mulib-modbus-rtu

Modbus RTU unit/PDU framing and CRC16 validation.



## API

```c

uint16_t mulib_modbus_rtu_crc(const uint8_t *p,size_t n);
int mulib_modbus_rtu_encode(uint8_t unit,const uint8_t *p,size_t n,uint8_t *out,size_t cap,size_t *used);
int mulib_modbus_rtu_valid(const uint8_t *p,size_t n);
```

Define `MULIB_IMPL_MODBUS_RTU` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
