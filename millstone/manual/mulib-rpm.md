# mulib-rpm

`mulib_rpm_open` parses the lead, signature header, alignment, main header, typed tag bounds and payload. `mulib_rpm_tag_at` and `mulib_rpm_find` expose typed data views. `mulib_rpm_header_write` serializes sorted typed tags; `mulib_rpm_write` writes an envelope from caller-supplied lead, signature header, main header and payload. Byte order of numeric tag payloads is big-endian. Region tags, actual signing, RPM database and install policy remain external. No claim of complete rpmbuild interoperability; the round-trip test covers the envelope and typed tags. Sink returns 1 for success.

Static inline C11 API. Caller owns all buffers and scratch storage. Pass valid readable inputs and disjoint writable outputs with the stated lengths. Unless otherwise noted, integer status 1 succeeds and 0 rejects. Discard scratch/partial outputs on failure. No implicit allocation or host modification. See the executable example for usage.

```c

int mulib_rpm(const unsigned char *p,size_t n,size_t *next);
```
