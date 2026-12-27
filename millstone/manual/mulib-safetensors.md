# MuLIB: SafeTensors tensor files

[Container support matrix](data-exchange-containers.md)

## Integration

Implementation switches: SAFETENSORS ARRAYCONTAINER JSON PARSEC STRBUF BUFFER UTF8. Prefix each switch with `MULIB_IMPL_`. Define them in one translation unit, and include `mulib-safetensors.h`.

`mulib_safetensors_open` indexes tensors and owns the parsed header. Find names by exact byte length with `mulib_safetensors_find`. Close with `mulib_safetensors_close`. `mulib_safetensors_write` appends a packed dense little-endian tensor file. Caller data must be in C order.

See `tests/exchange/containers.c` for portable tests and `tests/exchange/containers-native.c` for optional HDF5/NetCDF tests. The support matrix lists exact profile boundaries and specification sources.
