# mulib-fstree

Validate canonical filesystem trees and resolve path identities.

Directory entries precede descendants. Digest is a caller-provided content reference.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c
typedef struct {const char *path,*target;uint64_t size,ino;uint32_t mode,uid,gid;uint64_t mtime;unsigned char digest[32];} mulib_fstree_node;
size_t mulib_fstree_find(const mulib_fstree_node *a,size_t n,const char *path);
int mulib_fstree_valid(const mulib_fstree_node *a,size_t n);
```
