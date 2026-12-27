# MuLIB: GGUF model-weight files

[Container support matrix](data-exchange-containers.md)

## Integration

Implementation switches: GGUF BUFFER UTF8. Prefix each switch with `MULIB_IMPL_`. Define them in one translation unit, and include `mulib-gguf.h`.

Open a bounded image with `mulib_gguf_open`. Metadata is sorted by name and tensor views by file offset. `mulib_gguf_value_bits` and `mulib_gguf_value_text` expose typed payloads. `mulib_gguf_type_layout` reflects registered block geometries. Raw tensor data remains in input endianness/quantization. `mulib_gguf_write` validates and appends a v3 image; close the reader explicitly.

See `tests/exchange/containers.c` for portable tests and `tests/exchange/containers-native.c` for optional HDF5/NetCDF tests. The support matrix lists exact profile boundaries and specification sources.
