# mulib-switchroot

Validate a root switch plan and produce a shell-free argv for switch_root.

Plan only. Actual root switch must be performed by early userspace PID 1 with validated mounts.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_switchroot(const char *newroot,const char *init,const char **argv,size_t cap);
```
