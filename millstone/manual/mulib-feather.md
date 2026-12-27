# MuLIB: Feather v2 files

[Container support matrix](data-exchange-containers.md)

## Integration

Implementation switches: FEATHER ARROWIPC FLATBUFFERS BYCUTILS UTF8. Prefix each switch with `MULIB_IMPL_`. Define them in one translation unit, and include `mulib-feather.h`.

`mulib_feather_open` opens the Arrow IPC file underlying Feather v2. Use Arrow IPC message and primitive column accessors thereafter. V1 and unsupported Arrow compression/logical types do not receive implicit conversion.

See `tests/exchange/containers.c` for portable tests and `tests/exchange/containers-native.c` for optional HDF5/NetCDF tests. The support matrix lists exact profile boundaries and specification sources.
