# MuLIB: Avro object container files

[Container support matrix](data-exchange-containers.md)

## Integration

Implementation switches: AVRO_OCF VARINT DEFLATE BUFFER JSON PARSEC STRBUF UTF8. Prefix each switch with `MULIB_IMPL_`. Define them in one translation unit, and include `mulib-avro-ocf.h`.

Open `mulib_avro_ocf_t` from immutable input, iterate `mulib_avro_ocf_next` (1 block, 0 EOF, -1 error), decode payload with `mulib_avro_ocf_decode`. Write header and encoded records with `mulib_avro_ocf_write_header` and `mulib_avro_ocf_write_block`; the caller supplies the same 16-byte sync marker and accurate record count. No schema-directed record validation here.

See `tests/exchange/containers.c` for portable tests and `tests/exchange/containers-native.c` for optional HDF5/NetCDF tests. The support matrix lists exact profile boundaries and specification sources.
