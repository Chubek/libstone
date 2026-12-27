#!/usr/bin/env python3
"""Independent container interoperability; optional dependencies documented in
manual/data-exchange-containers.md. Native HDF5/NetCDF fixtures are produced by
containers-native.c. The default C test uses embedded reference fixtures."""
import sys
from pathlib import Path

import numpy as np
import pyarrow as pa
import pyarrow.parquet as pq
import pyarrow.feather as pf
import pyarrow.orc as orc
from safetensors.numpy import save_file, load_file
from fastavro import writer, reader
from gguf import GGUFWriter, GGUFReader
import zarr

def generate(p):
    p.mkdir(parents=True, exist_ok=True)
    a = np.arange(6, dtype=">i4").reshape((2, 3))
    np.save(p / "array.npy", a)
    np.savez(p / "array.npz", a=a, b=np.array([1., 2., 3.]))
    np.savez_compressed(p / "array-compressed.npz", a=a)
    schema = pa.schema([pa.field("a", pa.int32(), nullable=False), pa.field("b", pa.string()), pa.field("c", pa.bool_())])
    table = pa.Table.from_arrays([pa.array([3,5,8], pa.int32()), pa.array(["a", None, "abc"]), pa.array([True, False, None], pa.bool_())], schema=schema)
    with pa.ipc.new_file(p / "table.arrow", schema) as w:
        w.write_table(table)
    with pa.ipc.new_stream(p / "table-stream.arrow", schema) as w:
        w.write_table(table)
    pf.write_feather(table, p / "table.feather", compression="uncompressed")
    required = pa.Table.from_arrays([pa.array([3,5,8], pa.int32())], schema=pa.schema([pa.field("a", pa.int32(), nullable=False)]))
    pq.write_table(required, p / "table.parquet", compression="NONE", use_dictionary=False, write_page_checksum=True)
    orc.write_table(table, p / "table.orc", compression="UNCOMPRESSED")
    orc.write_table(table, p / "table-zlib.orc", compression="ZLIB")
    save_file({"x": np.array([42,5], dtype=np.int32)}, p / "oracle.safetensors")
    with (p / "oracle.avro").open("wb") as f:
        writer(f, "int", [3,5,8], codec="deflate", sync_marker=bytes(range(16)))
    w = GGUFWriter(p / "oracle.gguf", "test")
    w.add_tensor("weight", np.array([1.,2.], dtype=np.float32))
    w.write_header_to_file(); w.write_kv_data_to_file(); w.write_tensors_to_file(); w.close()
    store = zarr.storage.DirectoryStore(str(p / "oracle.zarr"))
    a = zarr.create(shape=(3,4), chunks=(2,2), dtype="<i4", compressor=None, fill_value=0, store=store, overwrite=True)
    a[:] = np.arange(12, dtype=np.int32).reshape(3,4)
    (p / "oracle.zarray").write_bytes((p / "oracle.zarr" / ".zarray").read_bytes())
    (p / "oracle.zarr.chunk").write_bytes((p / "oracle.zarr" / "1.1").read_bytes())

def check(p):
    assert np.load(p / "native.npy", allow_pickle=False).tolist() == [[1,2], [3,4]]
    with np.load(p / "native.npz", allow_pickle=False) as archive:
        assert archive["sample"].tolist() == [[1,2], [3,4]]
    a = load_file(p / "native.safetensors")
    assert a["x"].tolist() == [42,5] and a["empty"].size == 0
    for name in ("native.avro", "native-deflate.avro"):
        with (p / name).open("rb") as f:
            assert list(reader(f)) == [3,5,8]
    r = GGUFReader(p / "native.gguf")
    assert len(r.tensors) == 1 and r.tensors[0].name == "weight"
    assert r.tensors[0].data.tolist() == [1.0]
    store = p / "native.zarr"
    store.mkdir(exist_ok=True)
    (store / ".zarray").write_bytes((p / "native.zarray").read_bytes())
    (store / "1.1").write_bytes(bytes(16))
    a = zarr.open_array(store, mode="r")
    assert a.shape == (3,4) and a.chunks == (2,2) and a[2,3] == 0
    print("Independent writer-format checks passed")

if __name__ == "__main__":
    if len(sys.argv) != 3 or sys.argv[1] not in ("generate", "check"):
        raise SystemExit("usage: containers-oracles.py generate|check FIXTURE_DIR")
    (generate if sys.argv[1] == "generate" else check)(Path(sys.argv[2]))
