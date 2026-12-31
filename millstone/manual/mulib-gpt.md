# mulib-gpt

Check GPT header CRC and partition-entry array CRC, including bounds.

Checks CRCs only. Full partition semantics, backup headers and writers remain separate.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_gpt(const unsigned char *header,size_t n,const unsigned char *entries,size_t en);
```
