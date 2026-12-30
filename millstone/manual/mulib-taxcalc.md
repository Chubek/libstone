# mulib-taxcalc

Single-rate inclusive or exclusive tax split, floor in minor units.

One supplied rate, no jurisdiction rules or compound taxes. Outputs distinct.

## API

```c

int mulib_taxcalc_split(uint32_t amount,uint32_t bp,int inclusive,uint32_t *net,uint32_t *tax,uint32_t *gross);
```

Define `MULIB_IMPL_TAXCALC` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
