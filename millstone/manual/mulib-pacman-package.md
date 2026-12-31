# mulib-pacman-package

Parse a property from a decompressed .PKGINFO text member.

Text-member subset only. APK v3 and full archive parsing are outside this API.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_pacman_package(const char *s,size_t n,const char *key,mulib_distro_view *out);
```
