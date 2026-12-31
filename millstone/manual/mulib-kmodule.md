# mulib-kmodule

Extract a module name from .ko or compressed .ko filename.

Filename semantics only. ELF module metadata is independent.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_kmodule(const char *path,mulib_distro_view *name);
```
