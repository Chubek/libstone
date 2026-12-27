#!/usr/bin/env python3
"""Independent reference check, optional dependencies:
python3 -m pip install avro thrift pyasn1 asn1tools pycapnp flatbuffers protobuf
python3 millstone/tests/check-schema-directed-wire.py
"""
import io
import os
from pathlib import Path
import shlex
import struct
import subprocess
import tempfile

import avro.io
import asn1tools
import capnp
import flatbuffers
import flatbuffers.number_types as nt
from flatbuffers.table import Table
from google.protobuf import descriptor_pb2, descriptor_pool, message_factory
from pyasn1.codec.der.encoder import encode as der_encode
from pyasn1.type.univ import Integer
from thrift.Thrift import TType, TMessageType
from thrift.protocol import TBinaryProtocol, TCompactProtocol
from thrift.transport import TTransport

ROOT = Path(__file__).resolve().parents[2]
SOURCE = r"""
#define MULIB_IMPL_BUFFER
#define MULIB_IMPL_VARINT
#define MULIB_IMPL_PROTOBUF
#define MULIB_IMPL_BYCUTILS
#define MULIB_IMPL_FLATBUFFERS
#include "mulib-avro.h"
#include "mulib-thrift-wire.h"
#include "mulib-ber.h"
#include "mulib-asn1-per.h"
#include "mulib-asn1-oer.h"
#include "mulib-asn1-xer.h"
#include "mulib-capnproto.h"
#include "mulib-flatbuffers.h"
#include "mulib-protobuf.h"
#include <stdio.h>
#include <assert.h>
static void emit(const char *name,const unsigned char *p,size_t n)
{
    printf("%s ",name); for(size_t i=0;i<n;i++) printf("%02x",p[i]); puts("");
}
int main(void)
{
    unsigned char b[128]={0};
    mulib_schemawire_writer_t w={b,sizeof(b),0};
    assert(mulib_avro_write_long(&w,42)&&mulib_avro_write_long(&w,-1)&&
           mulib_avro_write_bytes(&w,"ab",2,1)&&mulib_avro_write_bool(&w,1)&&
           mulib_avro_write_float_bits(&w,4,0x3f800000));
    emit("avro",b,w.offset); w.offset=0;
    assert(mulib_thrift_binary_message_write(&w,1,42,"f",1)&&
           mulib_thrift_binary_field_write(&w,8,1)&&mulib_schemawire_sint_write(&w,4,1,42)&&
           mulib_thrift_binary_field_write(&w,2,2)&&mulib_schemawire_uint_write(&w,1,0,1)&&
           mulib_thrift_binary_field_write(&w,0,0));
    emit("thrift-binary",b,w.offset); w.offset=0;
    assert(mulib_thrift_compact_message_write(&w,1,42,"f",1)&&
           mulib_thrift_compact_field_write(&w,5,0,1)&&mulib_schemawire_zig_write(&w,42)&&
           mulib_thrift_compact_field_write(&w,1,1,2)&&mulib_thrift_compact_field_write(&w,0,2,0));
    emit("thrift-compact",b,w.offset); w.offset=0;
    assert(mulib_ber_write_integer(&w,-129)); emit("der",b,w.offset); w.offset=0;
    assert(mulib_asn1_oer_integer_write(&w,-129)); emit("oer",b,w.offset); w.offset=0;
    assert(mulib_asn1_xer_integer_write(&w,"N",-129)); emit("xer",b,w.offset); w.offset=0;
    memset(b,0,sizeof(b)); mulib_asn1_per_writer_t pw={b,sizeof(b)*8,0};
    assert(mulib_asn1_per_constrained_write(&pw,5,4)); emit("uper",b,(pw.bit_offset+7)/8);
    unsigned char seg[32]={0}; mulib_schemawire_writer_t sw={seg,sizeof(seg),0}; uint64_t ptr;
    assert(mulib_capnproto_struct_pointer_word(0,1,1,&ptr)&&mulib_schemawire_uint_write(&sw,8,0,ptr)&&
           mulib_schemawire_uint_write(&sw,8,0,42)&&mulib_capnproto_list_pointer_word(0,2,3,&ptr)&&
           mulib_schemawire_uint_write(&sw,8,0,ptr)&&mulib_schemawire_put(&sw,"ab\0",3));
    mulib_capnproto_segment_t s={seg,4};
    assert(mulib_capnproto_message_write(&w,&s,1)); emit("capnp",b,w.offset); w.offset=0;
    const unsigned char id[]={'T','E','S','T'};
    mulib_flatbuffers_scalar_field_t scalar[]={{0,4,42},{2,8,UINT64_C(0x1234567890abcdef)}};
    size_t written;
    assert(mulib_flatbuffers_build_scalars(b,sizeof(b),id,scalar,2,&written)); emit("flatbuffers",b,written);
    mulib_buffer_t out={0}; mulib_protobuf_field_t f={1,0,42,NULL,0};
    const unsigned char inner[]={8,1};
    assert(mulib_protobuf_write(&out,&f)&&mulib_protobuf_write_group(&out,2,inner,sizeof(inner),8));
    emit("protobuf",out.data,out.length); mulib_buffer_free(&out);
}
"""
with tempfile.TemporaryDirectory() as tmp:
    folder = Path(tmp)
    src, exe = folder / "test.c", folder / "test"
    src.write_text(SOURCE)
    subprocess.run(
        shlex.split(os.environ.get("CC", "cc")) +
        ["-std=c11", "-Wall", "-Wextra", "-Werror", "-I", str(ROOT / "millstone/kernels"),
         str(src), "-o", str(exe)], check=True)
    records = {k: bytes.fromhex(v) for k, v in
               (line.split() for line in subprocess.check_output([exe], text=True).splitlines())}

    output = io.BytesIO()
    writer = avro.io.BinaryEncoder(output)
    writer.write_long(42)
    writer.write_long(-1)
    writer.write_utf8("ab")
    writer.write_boolean(True)
    writer.write_float(1)
    assert records["avro"] == output.getvalue()

    for name, cls in [("thrift-binary", TBinaryProtocol.TBinaryProtocol),
                      ("thrift-compact", TCompactProtocol.TCompactProtocol)]:
        transport = TTransport.TMemoryBuffer()
        protocol = cls(transport)
        protocol.writeMessageBegin("f", TMessageType.CALL, 42)
        protocol.writeStructBegin("T")
        protocol.writeFieldBegin("x", TType.I32, 1)
        protocol.writeI32(42)
        protocol.writeFieldEnd()
        protocol.writeFieldBegin("y", TType.BOOL, 2)
        protocol.writeBool(True)
        protocol.writeFieldEnd()
        protocol.writeFieldStop()
        protocol.writeStructEnd()
        protocol.writeMessageEnd()
        assert records[name] == transport.getvalue(), (records[name].hex(), transport.getvalue().hex())

    assert records["der"] == der_encode(Integer(-129))
    schema = "M DEFINITIONS ::= BEGIN N ::= INTEGER C ::= INTEGER (0..5) END"
    assert records["oer"] == asn1tools.compile_string(schema, "oer").encode("N", -129)
    assert records["xer"] == asn1tools.compile_string(schema, "xer").encode("N", -129)
    assert records["uper"] == asn1tools.compile_string(schema, "uper").encode("C", 4)

    cs = folder / "test.capnp"
    cs.write_text("@0x924e0934ac6ccefa; struct Test { n @0 :UInt32; text @1 :Text; }")
    cp = capnp.load(str(cs))
    with cp.Test.from_bytes(records["capnp"]) as msg:
        assert msg.n == 42 and msg.text == "ab"
    ref = cp.Test.new_message(n=42, text="ab").to_bytes()
    assert ref == records["capnp"], (ref.hex(), records["capnp"].hex())

    fb = records["flatbuffers"]
    assert fb[4:8] == b"TEST"
    table = Table(bytearray(fb), struct.unpack_from("<I", fb)[0])
    assert table.Get(nt.Uint32Flags, table.Pos + table.Offset(4)) == 42
    assert table.Offset(6) == 0
    assert table.Get(nt.Uint64Flags, table.Pos + table.Offset(8)) == 0x1234567890ABCDEF

    fd = descriptor_pb2.FileDescriptorProto(name="wire_test.proto", package="test", syntax="proto2")
    msg = fd.message_type.add(name="Test")
    nested = msg.nested_type.add(name="Inner")
    nested.field.add(name="x", number=1, type=5, label=1)
    msg.field.add(name="x", number=1, type=5, label=1)
    msg.field.add(name="inner", number=2, type=10, type_name=".test.Test.Inner", label=1)
    pool = descriptor_pool.DescriptorPool()
    pool.Add(fd)
    cls = message_factory.GetMessageClass(pool.FindMessageTypeByName("test.Test"))
    decoded = cls.FromString(records["protobuf"])
    assert decoded.x == 42 and decoded.inner.x == 1
    assert decoded.SerializeToString() == records["protobuf"]

print("10 independent wire fixture checks passed (Avro, Thrift Binary/Compact, DER, OER, XER, UPER, Cap'n Proto, FlatBuffers, Protobuf).")
