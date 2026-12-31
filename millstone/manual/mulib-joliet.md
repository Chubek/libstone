# mulib-joliet

Encode ASCII filenames as big-endian UCS-2 code units.

ASCII subset only, no full UCS-2 input conversion.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_joliet(const char *name,size_t n,unsigned char *out,size_t cap,size_t *used);
```
