# mulib-toolchainprobe

Check compiler probe ELF output architecture against expected class and machine.



Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_toolchainprobe(const unsigned char *p,size_t n,unsigned bits,unsigned machine);
```
