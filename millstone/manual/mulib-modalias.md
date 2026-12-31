# mulib-modalias

Match Linux modalias wildcard patterns with '*' and '?'.

Glob subset; bracket character classes are not interpreted.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_modalias(const char *pattern,const char *value);
```
