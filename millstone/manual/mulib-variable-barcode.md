# mulib-variable-barcode

Decode a configurable decimal prefix/item/measure layout with modulo-10 checksum.



## API

```c
typedef struct {uint32_t item,measure;} mulib_variable_barcode_result;
int mulib_variable_barcode_parse(const char *s,size_t n,const char *prefix,size_t pn,size_t items,size_t values,mulib_variable_barcode_result *out);
```

Define `MULIB_IMPL_VARIABLE_BARCODE` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
