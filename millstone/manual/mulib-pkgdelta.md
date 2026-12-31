# mulib-pkgdelta

Apply bounded copy/literal delta operations.



Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c
typedef struct {size_t off,len;int literal;} mulib_pkgdelta_op;
int mulib_pkgdelta(const unsigned char *base,size_t base_n,const unsigned char *literal,size_t literal_n,const mulib_pkgdelta_op *ops,size_t n,unsigned char *out,size_t cap,size_t *used);
```
