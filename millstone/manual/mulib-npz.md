# MuLIB: NumPy NPZ archives

[Container support matrix](data-exchange-containers.md)

## Integration

Implementation switches: NPZ NPY ARRAYCONTAINER ZIP DEFLATE BUFFER CRC32 UTF8. Prefix each switch with `MULIB_IMPL_`. Define them in one translation unit, and include `mulib-npz.h`.

Use zero-initialized `mulib_zip_reader_t`, `mulib_npz_open` with array count and total uncompressed limits, then `mulib_npz_extract` into a fresh buffer. The array borrows that buffer. Free it and close the reader. Use `mulib_npz_add` and `mulib_zip_finish` for writing. All NPZ/ZIP results use zero-success.

See `tests/exchange/containers.c` for portable tests and `tests/exchange/containers-native.c` for optional HDF5/NetCDF tests. The support matrix lists exact profile boundaries and specification sources.
