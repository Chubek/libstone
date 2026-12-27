# MuLIB: Checked dense-array shape and dtype arithmetic

[Container support matrix](data-exchange-containers.md)

## Integration

Implementation switches: ARRAYCONTAINER. Prefix each switch with `MULIB_IMPL_`. Define them in one translation unit, and include `mulib-arraycontainer.h`.

Parse a simple dtype with `mulib_arraycontainer_dtype_parse`; compute checked storage size or element offset with `mulib_arraycontainer_size` and `mulib_arraycontainer_offset`. Rank zero is a scalar. Order is an explicit C/Fortran choice. No allocations or implied conversion.

See `tests/exchange/containers.c` for portable tests and `tests/exchange/containers-native.c` for optional HDF5/NetCDF tests. The support matrix lists exact profile boundaries and specification sources.
