# MuLIB: Zarr v2 raw chunks

[Container support matrix](data-exchange-containers.md)

## Integration

Implementation switches: ZARR ARRAYCONTAINER JSON PARSEC STRBUF BUFFER UTF8. Prefix each switch with `MULIB_IMPL_`. Define them in one translation unit, and include `mulib-zarr.h`.

Parse .zarray JSON with `mulib_zarr_open`, generate a chunk key with `mulib_zarr_chunk_key`, and check exact bytes and edge extents with `mulib_zarr_chunk_validate`. Caller handles store I/O. `mulib_zarr_write` serializes metadata, not chunk contents or fill values. Close with `mulib_zarr_close`.

See `tests/exchange/containers.c` for portable tests and `tests/exchange/containers-native.c` for optional HDF5/NetCDF tests. The support matrix lists exact profile boundaries and specification sources.
