# mulib-shebang

Extract an interpreter and optional single argument from a script first line.



Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_shebang(const unsigned char *p,size_t n,mulib_distro_view *interp,mulib_distro_view *arg);
```
