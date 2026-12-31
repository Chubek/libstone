# mulib-pkgtransaction

Package transaction monotonic state transition with explicit failure.

States 0 through 5. Host defines durable action boundaries; transition itself does not perform I/O.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_pkgtransaction(unsigned *state,unsigned expected,unsigned next);
```
