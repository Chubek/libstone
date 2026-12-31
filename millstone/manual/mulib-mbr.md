# mulib-mbr

Read and write MBR primary partition entries with checked LBA bounds.

LBA primary entries only. CHS fields zeroed; no EBR chains.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c
typedef struct {uint8_t flags,type;uint32_t start,count;} mulib_mbr_entry;
int mulib_mbr_read(const unsigned char *p,size_t n,size_t index,mulib_mbr_entry *out);
int mulib_mbr_write(unsigned char *p,size_t n,size_t index,mulib_mbr_entry e);
```
