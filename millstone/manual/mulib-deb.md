# mulib-deb

Locate ar binary-package members control.tar and data.tar.

Traditional short ar names and Debian 2.0 marker. No payload decompression.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_deb(const unsigned char *p,size_t n,mulib_distro_view *control,mulib_distro_view *data);
```
