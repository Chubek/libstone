# MuLIB: ORC metadata/chunks and RLE

[Container support matrix](data-exchange-containers.md)

## Integration

Implementation switches: ORC PROTOBUF VARINT DEFLATE BUFFER. Prefix each switch with `MULIB_IMPL_`. Define them in one translation unit, and include `mulib-orc.h`.

`mulib_orc_open` locates compressed metadata/footer; `mulib_orc_decode_stream` expands bounded raw-DEFLATE or original chunks, with optional explicit callback for other codecs. `mulib_orc_footer_open` validates stripe geometry and `mulib_orc_stripe` exposes spans. Separate ORC byte-RLE/RLEv1 decoders return checked values. Input and output of RLE decoders must not alias.

See `tests/exchange/containers.c` for portable tests and `tests/exchange/containers-native.c` for optional HDF5/NetCDF tests. The support matrix lists exact profile boundaries and specification sources.
