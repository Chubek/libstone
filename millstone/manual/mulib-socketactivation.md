# mulib-socketactivation

Validate inherited activation descriptor numbering and process identity.

Descriptor numbering only, caller verifies actual socket type and ownership.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_socketactivation(uint64_t expected_pid,uint64_t listen_pid,size_t descriptors,size_t capacity,int *fds);
```
