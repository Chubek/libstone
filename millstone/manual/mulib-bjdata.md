# Binary JData (BJData)

[Header](../kernels/mulib-bjdata.h) · [Native binary test](../tests/test-exchange-binary-formats.c)

Header-only static inline C11 API; C++17 consumers can link the C dependency implementations. Define `MULIB_IMPL_BUFFER` and `MULIB_IMPL_UTF8` in one C translation unit. No external runtime dependencies.

`mulib_bjdata_next/validate` implement the little-endian BJData scalar and flat container profile on the shared UBJSON reader. Supports unsigned 16/32/64-bit extensions, float16 raw bits, single byte B values, 1-D fixed-type and counted containers. Rejects multidimensional dimension vectors, packed table/structure-of-arrays, timestamps, high-precision H values, and unsupported optimization markers rather than interpreting them as regular arrays.

`mulib_bjdata_put_bits/put_int/put_text/put_container` compose values and validate containers. The endian variant is explicitly selected by the application; there is no format autodetection.

[Wire specification](https://github.com/NeuroJSON/bjdata/blob/master/Binary_JData_Specification.md).

Testing: the native regression includes golden byte vectors, truncation checks, writers and malformed inputs. The optional [interop test](../tests/check-binary-exchange-interop.py) uses six independent upstream libraries.
