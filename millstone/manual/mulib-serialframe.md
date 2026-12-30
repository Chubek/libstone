# mulib-serialframe

Incremental delimiter framing with overflow resynchronization.

One byte per call; 1 complete, 0 pending, -1 rejected. Consume frame before next call. Delimiter stream state; separate COBS and SLIP codecs below. Timeout policy is caller-owned.

## API

```c
typedef struct {uint8_t *buf;size_t cap,len;uint8_t delimiter;int dropping;} mulib_serialframe_state;
int mulib_serialframe_feed(mulib_serialframe_state *s,uint8_t b,size_t *frame_len);
```

Define `MULIB_IMPL_SERIALFRAME` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.

## Additional operations

COBS works on frame contents without the zero delimiter. SLIP emits and accepts a leading and trailing END byte. Both reject malformed streams and insufficient buffers; discard partial output on failure. Incremental framing remains delimiter-based.

```c

int mulib_serialframe_cobs_encode(const uint8_t *in,size_t n,uint8_t *out,size_t cap,size_t *used);
int mulib_serialframe_cobs_decode(const uint8_t *in,size_t n,uint8_t *out,size_t cap,size_t *used);
int mulib_serialframe_slip_encode(const uint8_t *in,size_t n,uint8_t *out,size_t cap,size_t *used);
int mulib_serialframe_slip_decode(const uint8_t *in,size_t n,uint8_t *out,size_t cap,size_t *used);

```
