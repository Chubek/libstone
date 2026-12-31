# mulib-pkgconstraint

Evaluate a package version against optional inclusive/exclusive interval.



Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_pkgconstraint(const char *v,const char *lower,const char *upper,int include_lower,int include_upper);
```
