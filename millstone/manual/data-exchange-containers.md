# Analytical, scientific and model-data containers

These kernels are independent of a particular storage provider. The portable
code works on caller-supplied byte spans and uses explicit limits. View
pointers borrow the original bytes; calls that own metadata indices have
explicit close functions. Unless stated otherwise, 1 means success and 0 means
failure; the NPZ and ZIP calls use the existing ZIP zero-success convention.
Results are committed only after checks succeed. A valid envelope or footer
does **not** establish semantic validity of every contained value.

| Kernel | Implemented and tested profile | Deliberate boundary |
|---|---|---|
| arraycontainer | Simple NumPy dtype parser/formatter; checked rank, shape, byte count and C/Fortran indexing | Structured/object/datetime types and implicit byte-order conversion |
| NPY | v1/2/3 simple scalar dtypes; exact-size dense payload; v1 writer | Pickle/object, structured datatypes, unsupported dtype qualifiers |
| NPZ | ZIP32 stored/DEFLATE arrays, including NumPy's local-only ZIP64 size reservation; CRC-checked extraction, NPY writer | Full ZIP64 directories/descriptors, arbitrary non-NPY archive members |
| SafeTensors | Exact integer shape/offset validation, named tensor index, metadata map, zero-copy reads, dense writer for listed whole-byte scalar dtypes | New sub-byte or unrecognized dtypes; model semantics |
| Zarr | v2 .zarray metadata reader/writer, raw shape/chunk dimensions, C/F order, `.` and `/` keys, unfiltered/uncompressed full chunks including edge extents | v3, compressed/filter codecs, structured/object dtypes, store I/O, missing-chunk fill synthesis |
| Avro OCF | Obj1 header and map block parsing, schema JSON syntax, sync markers, null/raw-DEFLATE payload decode/encode, metadata index | Record schema validation/decoding belongs to Avro wire/schema kernels; other OCF codecs |
| GGUF | v2 little-endian and v3 little/big endian; raw typed metadata (including arrays), dense and registered GGML block layouts, aligned tensor views; v3 writer | Dequantization, inference, model/tokenizer interpretation, unregistered/removed types |
| Arrow IPC | File/footer and stream frame reader; uncompressed metadata V5 flat numeric, boolean, binary/string and large binary/string column views, validity and offsets | Writer, nested/dictionary/extension/complex logical types, compressed column bodies, full FlatBuffers schema verification |
| Feather | v2 Arrow IPC file reader and primitive column access | V1 and Arrow's unsupported types/codecs; no Feather writer |
| Parquet | PAR1 Compact footer/row groups/column paths and page traversal; optional page CRC; required flat uncompressed PLAIN DATA_PAGE v1 physical values | Encrypted files, external column data, dictionary, compression, levels/other encodings, schema/logical conversion and writer |
| ORC | v0.11/v0.12 postscript, stripe/footer metadata, original/raw-DEFLATE chunks, optional decoder callbacks, byte-RLE and integer RLEv1 | End-to-end relational decoder, RLEv2, encrypted extensions, other compressed codecs without callback, writer |
| HDF5 | Portable v0/1/2/3 superblock reflection, checksum v2/v3; optional linked native C API dense numeric read/write | Portable HDF graph traversal; native filters, VDS, external links/storage, special/compound types |
| NetCDF | Portable CDF-1/2 header and fixed/interleaved record array access; optional C library read/write CDF1/2/5 and NetCDF-4 atomic numeric and char hyperslabs | Portable CDF5/streaming, NC4 graph reader, compound/string/vlen, group API |

All readers must be given initialized valid handles/structs from the matching
open routine. Do not construct fake views and pass them to accessors. Keep
input storage immutable for the view lifetime. Work limits constrain header
length, entries, rows or decode bytes as appropriate; malformed or unsupported
data fails rather than falling into a generic JSON approximation.
Native scientific adapters are opt-in and assume trusted local files and a
maintained dependency. They are not security sandboxes, do not disable library
plugins globally, and do not alter global error handling.

## Build and verification

Portable suite (no external dependencies) uses embedded fixtures produced by
reference libraries as well as native round-trips and rejection tests:

```sh
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -I millstone/kernels \
  millstone/tests/exchange/containers.c -lm -o /tmp/containers
/tmp/containers
```

With installed native development packages (pkg-config module names can vary):

```sh
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -I millstone/kernels \
  $(pkg-config --cflags hdf5 netcdf) \
  millstone/tests/exchange/containers-native.c \
  $(pkg-config --libs hdf5 netcdf) -o /tmp/containers-native
fixtures=$(mktemp -d)
/tmp/containers-native "$fixtures"
python3 millstone/tests/exchange/containers-oracles.py generate "$fixtures"
/tmp/containers "$fixtures"
python3 millstone/tests/exchange/containers-oracles.py check "$fixtures"
```

Optional oracle script requires NumPy, PyArrow (with Parquet, Feather and ORC
enabled), fastavro, safetensors, gguf and **Zarr 2.x**. Fixture regeneration
does not require network if those dependencies are installed. The C native
test writes only new files in the provided directory and refuses overwrite.
Verification used GCC C11 strict warnings, ASan/UBSan, real NumPy 2.3.5,
PyArrow 25.0.1, SafeTensors 0.8.0, fastavro 1.14.0, GGUF Python 0.19.0,
Zarr 2.18.7, HDF5 1.14.5 and NetCDF C 4.9.3.

## Format references

- [NumPy NPY format](https://numpy.org/doc/stable/reference/generated/numpy.lib.format.html)
- [SafeTensors format](https://github.com/huggingface/safetensors)
- [Zarr v2 specification](https://zarr-specs.readthedocs.io/en/latest/v2/v2.0.html)
- [Avro object container files](https://avro.apache.org/docs/1.12.0/specification/#object-container-files)
- [GGUF specification](https://github.com/ggml-org/ggml/blob/master/docs/gguf.md), [GGML type IDs](https://github.com/ggml-org/ggml/blob/master/include/ggml.h), [block sizes](https://github.com/ggml-org/ggml/blob/master/src/ggml-common.h)
- [Arrow columnar and IPC format](https://arrow.apache.org/docs/format/Columnar.html), [FlatBuffers schemas](https://github.com/apache/arrow/tree/main/format)
- [Parquet format](https://github.com/apache/parquet-format), [Thrift schema](https://github.com/apache/parquet-format/blob/master/src/main/thrift/parquet.thrift)
- [ORC v1 specification](https://orc.apache.org/specification/ORCv1/)
- [HDF5 format specifications](https://docs.hdfgroup.org/hdf5/develop/_f_m_t3.html)
- [NetCDF file format specifications](https://docs.unidata.ucar.edu/netcdf-c/current/file_format_specifications.html)
