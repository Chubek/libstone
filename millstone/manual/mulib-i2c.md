# mulib-i2c

Validate address and ordered I²C read/write message descriptors.

Descriptor validation; platform adapter controls repeated START and bus I/O.

## API

```c
typedef struct {uint16_t address;uint8_t ten_bit,read;uint8_t *data;size_t length;} mulib_i2c_message;
int mulib_i2c_valid(const mulib_i2c_message *m,size_t n);
```

Define `MULIB_IMPL_I2C` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
