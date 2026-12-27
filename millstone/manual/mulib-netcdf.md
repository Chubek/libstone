# MuLIB: NetCDF classic arrays and native C adapter

[Container support matrix](data-exchange-containers.md)

## Integration

Implementation switches: NETCDF UTF8 (ARRAYCONTAINER when native). Prefix each switch with `MULIB_IMPL_`. Define them in one translation unit, and include `mulib-netcdf.h`.

Open CDF-1/2 memory image with `mulib_netcdf_open`; borrow fixed or record slab/element wire bytes, then close. Define `MULIB_NETCDF_NATIVE` and link libnetcdf for CDF-1/2/5/NC4 native read/write atomic numeric/char hyperslabs. Native local trusted files only. Native handle starts at -1; create is nonclobbering and enters define mode.

See `tests/exchange/containers.c` for portable tests and `tests/exchange/containers-native.c` for optional HDF5/NetCDF tests. The support matrix lists exact profile boundaries and specification sources.
