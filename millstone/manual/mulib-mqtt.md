# mulib-mqtt

MQTT fixed header and canonical variable-length remaining length codec.

Fixed header only, no session, transport, payload or authentication.

## API

```c
typedef struct {uint8_t type,flags;uint32_t remaining;size_t header;} mulib_mqtt_fixed;
int mulib_mqtt_decode(const uint8_t *p,size_t n,mulib_mqtt_fixed *out);
int mulib_mqtt_length(uint32_t n,uint8_t out[4],size_t *used);
```

Define `MULIB_IMPL_MQTT` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
