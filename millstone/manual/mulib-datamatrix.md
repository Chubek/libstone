# mulib-datamatrix

ECC 200 ASCII codeword generation for the 10x10 symbol (3 data and 5 parity words).

Codewords only, restricted ASCII and smallest symbol. No placement, finder pattern, decoding or error correction.

## API

```c

int mulib_datamatrix_codewords(const uint8_t *text,size_t n,uint8_t out[8]);
```

Define `MULIB_IMPL_DATAMATRIX` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
