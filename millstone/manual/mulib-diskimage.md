# mulib-diskimage

Copy a partition payload into a bounded raw disk image buffer.



Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_diskimage(unsigned char *disk,size_t n,uint64_t offset,const unsigned char *payload,size_t len);
```
