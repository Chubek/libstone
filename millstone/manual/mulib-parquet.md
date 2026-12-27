# MuLIB: Parquet metadata and PLAIN pages

[Container support matrix](data-exchange-containers.md)

## Integration

Implementation switches: PARQUET VARINT CRC32. Prefix each switch with `MULIB_IMPL_`. Define them in one translation unit, and include `mulib-parquet.h`.

Open the plaintext file footer, select row group and in-file column, then iterate pages with `mulib_parquet_next_page` from the first page offset. `mulib_parquet_plain_open` requires caller-confirmed zero definition/repetition levels and uncompressed PLAIN DATA_PAGE v1. Decode physical bits or byte arrays. No schema-to-column derivation or generic query engine.

See `tests/exchange/containers.c` for portable tests and `tests/exchange/containers-native.c` for optional HDF5/NetCDF tests. The support matrix lists exact profile boundaries and specification sources.
