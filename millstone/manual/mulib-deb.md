# mulib-deb

`mulib_deb_open` parses ordered canonical short-name ar members, validates padding and version, and identifies compression for control/data tar streams. `mulib_deb_write` serializes the 2.0 container to a sink. Supports raw, gzip, xz, zstd, bzip2 and lzma suffix identification; caller supplies matching compressed data where needed. Does not decompress, install, parse control policy, or verify repository signatures. Sink returns 1 for success. A generated raw-tar DEB was inspected using dpkg-deb.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_deb(const unsigned char *p,size_t n,mulib_distro_view *control,mulib_distro_view *data);
```
