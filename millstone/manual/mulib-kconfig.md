# mulib-kconfig

Read CONFIG_FOO=y/m/n or '# CONFIG_FOO is not set' lines.

Dot-config reading, not Kconfig language evaluation.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_kconfig(const char *s,size_t n,const char *name,int *value);
```
