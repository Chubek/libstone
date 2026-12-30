# mulib-spi

Validate SPI transfer descriptors and compute clocked duration.



## API

```c
typedef struct {uint32_t hz;uint8_t mode,bits;size_t words;const void *tx;void *rx;} mulib_spi_transfer;
int mulib_spi_duration(const mulib_spi_transfer *t,uint64_t *ns);
```

Define `MULIB_IMPL_SPI` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
