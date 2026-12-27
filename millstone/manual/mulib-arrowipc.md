# MuLIB: Arrow IPC stream and file readers

[Container support matrix](data-exchange-containers.md)

## Integration

Implementation switches: ARROWIPC FLATBUFFERS BYCUTILS UTF8. Prefix each switch with `MULIB_IMPL_`. Define them in one translation unit, and include `mulib-arrowipc.h`.

Iterate stream frames with `mulib_arrowipc_next`; open Arrow IPC files with `mulib_arrowipc_open_file` and access footer record batches. For flat primitive V5 uncompressed fields, pass the schema table and message to `mulib_arrowipc_column`. Read cell bits/bytes with 1 value, 0 null, -1 error. This validates the selected primitive profile rather than providing a complete Arrow C IPC implementation.

See `tests/exchange/containers.c` for portable tests and `tests/exchange/containers-native.c` for optional HDF5/NetCDF tests. The support matrix lists exact profile boundaries and specification sources.
