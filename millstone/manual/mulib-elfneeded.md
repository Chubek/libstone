# mulib-elfneeded

Extract indexed DT_NEEDED shared object name using PT_DYNAMIC and PT_LOAD mappings.

Borrowed view. Runtime loader search policy and dlopen dependencies are external.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_elfneeded(const unsigned char *p,size_t n,size_t ordinal,mulib_distro_view *out);
```
