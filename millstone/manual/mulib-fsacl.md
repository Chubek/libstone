# mulib-fsacl

Evaluate an owner/group/other permission triple with optional group mask.

Mode ACL subset; named user and group entries are not modeled.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_fsacl(unsigned owner,unsigned group,unsigned other,unsigned mask,int is_owner,int in_group,unsigned requested);
```
