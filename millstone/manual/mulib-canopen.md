# mulib-canopen

Encode expedited SDO download and decode expedited upload replies (1–4 bytes).



## API

```c

int mulib_canopen_download(uint16_t index,uint8_t sub,const uint8_t *v,size_t n,uint8_t out[8]);
int mulib_canopen_upload_reply(const uint8_t p[8],uint16_t index,uint8_t sub,uint8_t out[4],size_t *n);
```

Define `MULIB_IMPL_CANOPEN` in one C11 translation unit. Include the header normally elsewhere. Link libm if needed. Inputs and output buffers are caller-owned, must remain valid during the call, and must not overlap unless documented. No internal allocation. Instances are independent; synchronize concurrent access to shared storage. See the executable example and tests for concrete usage.
