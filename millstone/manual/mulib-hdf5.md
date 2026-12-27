# MuLIB: HDF5 superblocks and native C dataset adapter

[Container support matrix](data-exchange-containers.md)

## Integration

Implementation switches: HDF5 (ARRAYCONTAINER when native). Prefix each switch with `MULIB_IMPL_`. Define them in one translation unit, and include `mulib-hdf5.h`.

Portable `mulib_hdf5_superblock` reflects encoded addresses and verifies v2/v3 checksum. Define `MULIB_HDF5_NATIVE`, link HDF5 C library and use a handle initialized to -1 for nonclobber create/read-only open, numeric dataset inspection, full read and new-dataset write. Native adapter trusts local files, rejects external links/storage, filters and virtual layouts; no portable object-graph decoder.

See `tests/exchange/containers.c` for portable tests and `tests/exchange/containers-native.c` for optional HDF5/NetCDF tests. The support matrix lists exact profile boundaries and specification sources.
