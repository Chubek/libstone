# MuLIB: NumPy NPY images

[Container support matrix](data-exchange-containers.md)

## Integration

Implementation switches: NPY ARRAYCONTAINER BUFFER. Prefix each switch with `MULIB_IMPL_`. Define them in one translation unit, and include `mulib-npy.h`.

`mulib_npy_open(bytes,len,header_limit,&array)` borrows the payload and parses versions 1/2/3. Use `mulib_npy_write(&array,&buffer)` to append a v1 image. Data must already have the indicated byte order and layout. Object/structured arrays are rejected.

See `tests/exchange/containers.c` for portable tests and `tests/exchange/containers-native.c` for optional HDF5/NetCDF tests. The support matrix lists exact profile boundaries and specification sources.
