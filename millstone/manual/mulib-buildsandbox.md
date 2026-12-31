# mulib-buildsandbox

Evaluate requested build capabilities against an explicit allowlist.

Policy check only. Use existing namespace/sandbox-process primitives for enforcement.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_buildsandbox(uint64_t requested,uint64_t allowed,uint64_t *denied);
```
