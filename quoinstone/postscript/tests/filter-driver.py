"""Exercise filters through quoin-ps; add --ghostscript for Flate interoperability."""

import re
import subprocess
import sys
import zlib


def check(source, expected=None, *, error=None):
    p = subprocess.run([sys.argv[1]], input=source, text=True, capture_output=True)
    if error is not None:
        assert p.returncode == 1 and not p.stdout, (source, p)
        assert re.fullmatch(rf"{error} at byte \d+\n", p.stderr), (source, p)
    else:
        assert (p.returncode, p.stdout, p.stderr) == (0, expected + "\n", ""), (source, p)


# The target is a shared substring, and a record can span two writes.
check("/b 12 string def b 2 7 getinterval 2 /RunLengthEncode filter "
      "dup (A) writestring dup (AAAB) writestring closefile "
      "b <0000ff41ff41004280000000> eq", "true")
check("/b 3 string def b 0 /RunLengthEncode filter closefile b <800000> eq", "true")
check("/b 12 string def b 2147483647 /RunLengthEncode filter "
      "dup (ABC) writestring closefile b 0 5 getinterval <0241424380> eq", "true")

data = "A" * 129
check(f"/b 10 string def b 0 /RunLengthEncode filter dup ({data}) writestring closefile "
      "b 0 5 getinterval <8141004180> eq "
      f"b /RunLengthDecode filter 129 string readstring exch ({data}) eq", "true true true")

literal = bytes(range(129))
check(f"/b 140 string def b 0 /RunLengthEncode filter dup <{literal.hex()}> writestring closefile "
      f"b 0 132 getinterval <7f{literal[:128].hex()}008080> eq", "true")

# CloseTarget finalizes both filters in order. With the default, a second
# explicit close is required. The source survives a decode by default.
for params, close_outer in (("<< /CloseTarget true >> ", ""),
                            ("", "bfile closefile ")):
    check("/b 32 string def /bfile b /ASCIIHexEncode filter def "
          f"bfile {params}0 /RunLengthEncode filter dup (AAA) writestring closefile "
          f"{close_outer}b 0 7 getinterval /ASCIIHexDecode filter "
          "/RunLengthDecode filter 4 string readstring", "(AAA) false")
check("/s (00418042>) /ASCIIHexDecode filter def "
      "s /RunLengthDecode filter 1 string readstring "
      "s 1 string readstring", "(A) true (B) true")

# CloseSource cascades to other filters that also requested it.
check("/s (30303431383034323e>) /ASCIIHexDecode filter def "
      "/middle s << /CloseSource true >> /ASCIIHexDecode filter def "
      "middle << /CloseSource true >> /RunLengthDecode filter 8 string readstring "
      "middle 8 string readstring s 8 string readstring", "(A) false () false () false")
check("/b 4 string def b /NullEncode filter dup (Hi) writestring closefile "
      "b <48690000> eq", "true")
# Flush propagates through an encoder pipeline without writing either EOD.
# Keep the RunLengthEncode record boundary even after flushing a partial run.
check("/b 32 string def /hexout b /ASCIIHexEncode filter def "
      "/out hexout 2 /RunLengthEncode filter def out (A) writestring out flushfile "
      "b 0 5 getinterval <3030343100> eq "
      "out (ABB) writestring out closefile hexout closefile "
      "b 0 15 getinterval (00410041ff4280>) eq", "true true")
check("/b 16 string def /out b /ASCII85Encode filter def "
      "out <00000000ff> writestring out flushfile "
      "b 0 2 getinterval <7a00> eq "
      "out <000000> writestring out closefile "
      "b /ASCII85Decode filter 8 string readstring exch <00000000ff000000> eq",
      "true true true")

# Flush consumes precisely through EOD and closes only the requested filters.
check("/s (00418042>) /ASCIIHexDecode filter def "
      "s /RunLengthDecode filter flushfile s 2 string readstring", "(B) false")
check("/s (ff418042>) /ASCIIHexDecode filter def "
      "/r s << /CloseSource true >> /RunLengthDecode filter def "
      "r 1 string readstring r 1 string readstring s 1 string readstring",
      "(A) true (A) true () false")
check("/s (00418042>) /ASCIIHexDecode filter def "
      "s << /CloseSource true >> /RunLengthDecode filter closefile "
      "s 1 string readstring", "() false")
# A short byte read does not require the rest of the encoded source to be valid.
check("(4142!) /ASCIIHexDecode filter 1 string readstring", "(A) true")
check("(4142!) /ASCIIHexDecode filter 2 string readstring", "(AB) true")
check("/r (4142!) /ASCIIHexDecode filter def r 2 string readstring pop pop "
      "r 1 string readstring", error="ioerror")
check("(4142!) /ASCIIHexDecode filter flushfile", error="ioerror")
check("(41>) /ASCIIHexDecode filter 0 string readstring", error="rangecheck")

# Raw and line reads share the filter cursor with aliases and other operators.
check("/r (00ff0d0a>) /ASCIIHexDecode filter def r read r read "
      "r 0 string readline r read", "0 true 255 true () true false")
check("/r <410d0a0a420d430044> 0 () /SubFileDecode filter def "
      "/b (....) def r b 1 1 getinterval readline "
      "r 0 string readline r 1 string readline r read r 4 string readline b",
      "(A) true () true (B) true 67 true (\x00D) false (.A..)")
check("/r (4142430a>) /ASCIIHexDecode filter def /b (xx) def "
      "{r b readline} stopped 3 1 roll pop pop b r 1 string readline", "true (xx) (C) true")
check("/n 0 def /r { /n n 1 add def [(410d) (0a42) (43>) ] n 1 sub get } "
      "/ASCIIHexDecode filter def r 1 string readline n r read n "
      "r 3 string readstring n", "(A) true 2 66 true 2 (C) false 3")
check("read", error="stackunderflow")
check("false read", error="typecheck")
check("(%stdout) (w) file read", error="invalidaccess")
check("(!) /ASCIIHexDecode filter read", error="ioerror")
check("readline", error="stackunderflow")
check("false () readline", error="typecheck")
check("(>) /ASCIIHexDecode filter () readonly readline", error="invalidaccess")
check("(410d!) /ASCIIHexDecode filter 2 string readline", error="ioerror")
# Keep line reads bounded by decoder packets even for realistic buffer sizes.
long_line = zlib.compress(b"x" * 32768 + b"\r\nY")
check(f"/r <{long_line.hex()}> /FlateDecode filter def "
      "r 32768 string readline exch length r read", "true 32768 89 true")
check("2 string /NullEncode filter dup closefile flushfile", error="ioerror")
check("(41>) /ASCIIHexDecode filter dup flushfile flushfile true", "true")
check("false flushfile", error="typecheck")
check("flushfile", error="stackunderflow")
check("/b 82 string def b /ASCIIHexEncode filter dup (" + "A" * 40 + ") writestring closefile "
      "b 80 2 getinterval <0a3e> eq", "true")
check("/b 83 string def b /ASCII85Encode filter dup (" + "A" * 64 + ") writestring closefile "
      "b 80 3 getinterval <0a7e3e> eq "
      "b /ASCII85Decode filter 64 string readstring exch (" + "A" * 64 + ") eq",
      "true true true")
check("<024142> /RunLengthDecode filter 4 string readstring", error="ioerror")
check("<ff> /RunLengthDecode filter 4 string readstring", error="ioerror")
check("2 string 0 /RunLengthEncode filter dup (A) writestring closefile", error="ioerror")
check("8 string /RunLengthEncode filter", error="stackunderflow")
check("8 string -1 /RunLengthEncode filter", error="rangecheck")
check("8 string 1.0 /RunLengthEncode filter", error="typecheck")

# Subfiles can terminate by byte count, sentinel, or exhaustion of the source.
check("(abcdef) 3 () /SubFileDecode filter 8 string readstring", "(abc) false")
check("(abc) 2147483647 () /SubFileDecode filter 8 string readstring", "(abc) false")
check("(abcdef) 0 () /SubFileDecode filter 8 string readstring", "(abcdef) false")
check("(ENDtail) 0 (END) /SubFileDecode filter 8 string readstring", "() false")
check("(abcEN) 1 (END) /SubFileDecode filter 8 string readstring", "(abc) false")
check("(aaaabTAIL) 0 (aaab) /SubFileDecode filter 8 string readstring", "(a) false")
check("(aaaaZ) 2 (aaa) /SubFileDecode filter 8 string readstring", "(aaaaZ) false")
check("(aaaaXaaaTAIL) 2 (aaa) /SubFileDecode filter 16 string readstring", "(aaaaXaaa) false")
check("(abaxababtail) << /EODCount 0 /EODString (abab) >> /SubFileDecode filter "
      "8 string readstring", "(abax) false")
check("(abcENDtail) << /EODCount 1 /EODString (tail) >> 0 (END) /SubFileDecode filter "
      "8 string readstring", "(abc) false")
check("<6100620063> 2 <00> /SubFileDecode filter 8 string readstring pop <61006200> eq", "true")
check("/m (old) def /sub (abcENDtail) 0 m /SubFileDecode filter def "
      "m 0 (END) putinterval sub 8 string readstring", "(abc) false")

# The EOD marker can span source packets; neither reading nor flushing it
# consumes bytes belonging to the next reader of the source file.
check("/s (616263454e447461696c>) /ASCIIHexDecode filter def "
      "/sub s 0 (END) /SubFileDecode filter def "
      "sub 1 string readstring sub 2 string readstring s 8 string readstring",
      "(a) true (bc) true (tail) false")
check("/s (616263454e447461696c>) /ASCIIHexDecode filter def "
      "/sub s 0 (END) /SubFileDecode filter def sub 1 string readstring "
      "sub flushfile s 8 string readstring", "(a) true (tail) false")
check("/s (616263454e447461696c>) /ASCIIHexDecode filter def "
      "s << /CloseSource true /EODCount 0 /EODString (END) >> /SubFileDecode filter flushfile "
      "s 8 string readstring", "() false")
check("/s (313220333420454e44207461696c>) /ASCIIHexDecode filter def "
      "s 0 (END) /SubFileDecode filter cvx exec s 8 string readstring",
      "12 34 ( tail) false")

check("(abc) /SubFileDecode filter", error="stackunderflow")
check("0 (END) /SubFileDecode filter", error="stackunderflow")
check("(abc) -1 (END) /SubFileDecode filter", error="rangecheck")
check("(abc) 1.0 (END) /SubFileDecode filter", error="typecheck")
check("(abc) 1 false /SubFileDecode filter", error="typecheck")
check("(abc) 1 (END) noaccess /SubFileDecode filter", error="invalidaccess")
check("(abc) << /EODCount 0 >> /SubFileDecode filter", error="rangecheck")
check("(abc) << /EODString (END) >> /SubFileDecode filter", error="rangecheck")


# PLRM §3.13.1: input callbacks run on demand with the normal operand and
# dictionary stacks. Packets may straddle callback strings; EOD discards the
# last string's tail and no later callback is invoked.
check("/n 0 def /src { /n n 1 add def [ (4) (142) (>43) ] n 1 sub get } /ASCIIHexDecode filter def "
      "n src 1 string readstring n src 4 string readstring n src 1 string readstring n",
      "0 (A) true 2 (B) false 3 () false 3")
check("/n 0 def /b 3 string def /src { /n n 1 add def "
      "n 2 le { b 1 n 1 eq { 65 } { 66 } ifelse put b 1 1 getinterval } { () } ifelse "
      "} 0 () /SubFileDecode filter def src 8 string readstring n", "(AB) false 3")
check("true setpacking { (41>) } executeonly /ASCIIHexDecode filter "
      "4 string readstring", "(A) false")
check("{ (3132203334>) } /ASCIIHexDecode filter cvx exec", "12 34")
check("{ (303120>) } /ASCIIHexDecode filter token", "1 true")
check("/n 0 def /src { /n n 1 add def (41>) } /ASCIIHexDecode filter def src closefile n", "0")
check("/n 0 def /src { /n n 1 add def (41>) } /ASCIIHexDecode filter def src flushfile n", "1")
check("/a { (34313e>) } /ASCIIHexDecode filter def a /ASCIIHexDecode filter "
      "1 string readstring", "(A) true")
check("{ 7 setlinewidth (41>) } /ASCIIHexDecode filter 1 string readstring "
      "currentlinewidth 7 eq", "(A) true true")
check("[] /ASCIIHexDecode filter", error="typecheck")
check("{ (41>) } noaccess /ASCIIHexDecode filter", error="invalidaccess")
check("{ } /ASCIIHexDecode filter 1 string readstring", error="typecheck")
check("{ false } /ASCIIHexDecode filter 1 string readstring", error="typecheck")
check("{ (41>) noaccess } /ASCIIHexDecode filter 1 string readstring", error="invalidaccess")
check("{ missingName } /ASCIIHexDecode filter 1 string readstring", error="undefined")
check("/r { r 1 string readstring pop } /ASCIIHexDecode filter def r 1 string readstring",
      error="ioerror")
check("/r { stop } /ASCIIHexDecode filter def { r 1 string readstring } stopped "
      "exch pop exch pop", "true")
check("/r { exit } /ASCIIHexDecode filter def "
      "{ r 1 string readstring 42 } loop pop pop true", "true")
check("/r { exit } /ASCIIHexDecode filter def "
      "{ { r 1 string readstring 42 } loop } stopped pop pop pop true", "true")
check("/r { exit } /ASCIIHexDecode filter def "
      "{ { r 1 string readstring } stopped exit } loop pop pop pop true", "true")
check("{ exit } /ASCIIHexDecode filter 1 string readstring", error="invalidexit")
check("/r { quit } /ASCIIHexDecode filter def { r flushfile 42 } stopped 43",
      "--file--")
check("/n 0 def /r { /n n 1 add def false } /ASCIIHexDecode filter def "
      "{ r 1 string readstring } stopped clear { r 1 string readstring } stopped "
      "exch pop exch pop n", "true 1")

# A target can return a writable substring and continually reuse it. The
# boolean distinguishes buffer requests/flushes from the final EOD delivery.
check("/n 0 def /p 0 def /buf 4 string def /out 7 string def "
      "/sink { /more exch def /chunk exch def /n n 1 add def "
      "out p chunk putinterval /p p chunk length add def "
      "more { buf 1 2 getinterval } { () } ifelse } /ASCIIHexEncode filter def "
      "n sink (ABC) writestring sink closefile sink closefile out n more",
      "0 (414243>) 5 false")
check("/n 0 def /p 0 def /out 4 string def "
      "/sink { /more exch def dup out exch p exch putinterval "
      "length p add /p exch def /n n 1 add def 2 string } /NullEncode filter def "
      "sink (A) writestring n sink flushfile n sink (BCD) writestring sink closefile out n more",
      "1 2 (ABCD) 4 false")
check("/n 0 def { /more exch def pop /n n 1 add def () } /NullEncode filter closefile n more",
      "1 false")
check("/p 0 def /out 3 string def "
      "/sink { pop dup out exch p exch putinterval length p add /p exch def 4 string } "
      "/NullEncode filter def sink << /CloseTarget true >> /ASCIIHexEncode filter "
      "dup (A) writestring closefile p out", "3 (41>)")
check("/s save def /w { pop pop (unexpected) print () } /NullEncode filter def "
      "s restore true", "true")
check("{ pop pop (readonly) readonly } /NullEncode filter (A) writestring", error="invalidaccess")
check("{ pop pop () } /NullEncode filter (A) writestring", error="rangecheck")
check("{ pop pop false } /NullEncode filter closefile", error="typecheck")
check("/f { pop pop f (A) writestring 1 string } /NullEncode filter def f (B) writestring",
      error="ioerror")
check("/f { pop pop stop } /NullEncode filter def "
      "{ f (X) writestring } stopped exch pop exch pop", "true")
# Structured output (PLRM §3.14.6) uses the same procedure-backed file path.
check("/p 0 def /buf 12 string def "
      "{ pop dup buf exch p exch putinterval length p add /p exch def 4 string } "
      "/NullEncode filter dup 42 0 writeobject closefile "
      "{ buf } 12 () /SubFileDecode filter token pop exec p", "42 12")
check("/n 0 def /src { /n n 1 add def [ <789c> <7374020000c60084dead> ] n 1 sub get } "
      "/FlateDecode filter def src 8 string readstring n", "(AB) false 2")


def lzw_pack(codes, *, low_first=False):
    """Pack explicitly sized fixture codes, independently of dictionary state."""
    if low_first:
        bits = "".join(f"{code:0{width}b}"[::-1] for code, width in codes)
    else:
        bits = "".join(f"{code:0{width}b}" for code, width in codes)
    bits += "0" * (-len(bits) % 8)
    return bytes(int(bits[i:i+8][::-1] if low_first else bits[i:i+8], 2)
                 for i in range(0, len(bits), 8)).hex()


def lzw_literals(data):
    return lzw_pack((code, 9) for code in (256, *data, 257))


def lzw_check(encoded, decoded, params=""):
    check(f"<{encoded}> {params} /LZWDecode filter {len(decoded) + 1} string "
          f"readstring exch <{decoded.hex()}> eq", "false true")


# PLRM's packed example (Table 3.18 and accompanying text), in both bit orders.
lzw_check("800b6050220c0e02", b"-----A---")
lzw_check("005b081418646040", b"-----A---", "<< /LowBitFirst true >>")
for low_first in (True, False):
    encoded = lzw_pack([(8, 4), (1, 4), (2, 4), (10, 4), (9, 4)], low_first=low_first)
    flag = str(low_first).lower()
    lzw_check(encoded, b"\x01\x02\x01\x02", f"<< /UnitLength 3 /LowBitFirst {flag} >>")

# Cross the 10- and 11-bit boundaries for both EarlyChange modes, then clear
# the dictionary and read a fresh 9-bit code and the EOD marker.
for early in (0, 1):
    data = bytes((i * 73) % 256 for i in range(780))
    codes = [(256, 9)]
    for i, byte in enumerate(data):
        width = 9 + sum(i >= boundary - early for boundary in (255, 767))
        codes.append((byte, width))
    codes.extend([(256, 11), (65, 9), (257, 9)])
    lzw_check(lzw_pack(codes), data + b"A", f"<< /EarlyChange {early} >>")

# TIFF prediction reconstructs per-component samples (including packed pixels);
# PNG prediction reconstructs per-byte, selecting a function from each row tag.
lzw_check(lzw_literals(b"\x12\x23\x98" * 2), b"\x12\x35\xcd" * 2,
          "<< /Predictor 2 /Columns 3 /Colors 2 /BitsPerComponent 4 >>")
lzw_check(lzw_literals(b"\xff\xff"), b"\xe7\xe7",
          "<< /Predictor 2 /Columns 3 /BitsPerComponent 2 >>")
lzw_check(lzw_literals(bytes([0, 10, 20, 30, 1, 5, 195, 86, 2, 5, 66, 236,
                              3, 6, 20, 2, 4, 6, 231, 95])),
          bytes([10, 20, 30, 5, 200, 30, 10, 10, 10, 11, 30, 22, 17, 5, 100]),
          "<< /Predictor 15 /Columns 3 >>")
lzw_check(lzw_literals(bytes([1, 1, 2, 3, 3, 4, 5])), bytes([1, 2, 3, 4, 6, 8]),
          "<< /Predictor 10 /Columns 2 /Colors 3 >>")
lzw_check(lzw_literals(bytes([1, 21, 22])), bytes([21, 43]),
          "<< /Predictor 12 /Columns 3 >>")

# EOD consumes the containing byte, leaving following source bytes for others.
check("/s (800b6050220c0e025441494c>) /ASCIIHexDecode filter def "
      "/out s /LZWDecode filter def out 4 string readstring out flushfile "
      "s 8 string readstring", "(----) true (TAIL) false")
check("/s (800b6050220c0e025441494c>) /ASCIIHexDecode filter def "
      "s << /CloseSource true >> /LZWDecode filter flushfile s 1 string readstring",
      "() false")
lzw_check("80107f", b"A")  # Physical EOF can replace a missing EOD.
check(f"<{lzw_pack([(256, 9), (258, 9)])}> /LZWDecode filter 1 string readstring",
      error="ioerror")
check(f"<{lzw_literals(bytes([5, 1, 2, 3]))}> << /Predictor 10 /Columns 3 >> "
      "/LZWDecode filter 1 string readstring", error="ioerror")
check("() << /EarlyChange 2 >> /LZWDecode filter", error="rangecheck")
check("() << /UnitLength 9 >> /LZWDecode filter", error="rangecheck")
check("() << /LowBitFirst 0 >> /LZWDecode filter", error="typecheck")
check("() << /Predictor 9 >> /LZWDecode filter", error="rangecheck")
check("() << /Predictor 2 /Colors 0 >> /LZWDecode filter", error="rangecheck")
check("() << /Predictor 2 /BitsPerComponent 3 >> /LZWDecode filter", error="rangecheck")
lzw_check(lzw_literals(b"A"), b"A", "<< /Predictor 2 /Colors 2147483647 /Columns 2147483647 >>")


def binary_output(source, *, ghostscript=False):
    command = (["gs", "-q", "-dNODISPLAY", "-dBATCH", "-dNOPAUSE", "-"]
               if ghostscript else [sys.argv[1]])
    # A guest output byte keeps quoin-ps from rendering its empty stack as
    # a newline when the decoded member itself emits no bytes.
    result = subprocess.run(command, input=("(.) print " + source).encode(), capture_output=True)
    assert (result.returncode, result.stderr, result.stdout[:1]) == (0, b"", b"."), (source, result)
    return result.stdout[1:]


def flate_decode_source(encoded, size, params=""):
    return (f"<{encoded.hex()}> {params} /FlateDecode filter "
            f"{size + 1} string readstring pop print")


def flate_encode_source(data, params="", *, flush=False):
    middle = len(data) // 2
    flush_op = "dup flushfile " if flush else ""
    return (f"(%stdout) (w) file {params} /FlateEncode filter "
            f"dup <{data[:middle].hex()}> writestring {flush_op}"
            f"dup <{data[middle:].hex()}> writestring closefile")


# Cross the zlib output-packet boundary with independently encoded fixtures;
# exercise stored blocks as well as deflated binary data.
flate_data = bytes(range(256)) * 12 + b"\0\0zlib\xff"
dynamic_data = b"flate with arbitrary binary data\0\xff " * 137
for data, level in ((b"", 6), (flate_data, 6), (dynamic_data, 6), (flate_data[:600], 0)):
    source = flate_decode_source(zlib.compress(data, level), len(data))
    assert binary_output(source) == data
    if "--ghostscript" in sys.argv:
        assert binary_output(source, ghostscript=True) == data

for effort in (-1, 0, 1, 9):
    source = flate_encode_source(flate_data, f"<< /Effort {effort} >>", flush=True)
    encoded = binary_output(source)
    assert zlib.decompress(encoded) == flate_data
    if "--ghostscript" in sys.argv:
        assert binary_output(flate_decode_source(encoded, len(flate_data)),
                             ghostscript=True) == flate_data
        gs_encoded = binary_output(source, ghostscript=True)
        assert binary_output(flate_decode_source(gs_encoded, len(flate_data))) == flate_data
assert zlib.decompress(binary_output(flate_encode_source(b""))) == b""

# Independently check the predictor data fed to zlib, including TIFF packed
# and interleaved components. PNG's row tags control decode independently of
# the decoder's selected PNG Predictor value.
png_data = bytes.fromhex("0a141e0a141e")
for predictor, transformed in (
    (10, "000a141e000a141e"), (11, "010a0a0a010a0a0a"),
    (12, "020a141e02000000"), (13, "030a0f1403050505"),
    (14, "040a0a0a04000000"), (15, "010a0a0a02000000"),
):
    params = f"<< /Predictor {predictor} /Columns 3 >>"
    source = flate_encode_source(png_data, params, flush=True)
    encoded = binary_output(source)
    assert zlib.decompress(encoded) == bytes.fromhex(transformed)
    fixture = zlib.compress(bytes.fromhex(transformed))
    read_params = "<< /Predictor 10 /Columns 3 >>"
    assert binary_output(flate_decode_source(fixture, len(png_data), read_params)) == png_data
    if "--ghostscript" in sys.argv:
        assert binary_output(flate_decode_source(encoded, len(png_data), read_params),
                             ghostscript=True) == png_data
        gs_encoded = binary_output(source, ghostscript=True)
        assert binary_output(flate_decode_source(gs_encoded, len(png_data), read_params)) == png_data

tiff_params = "<< /Predictor 2 /Columns 3 /Colors 2 /BitsPerComponent 4 >>"
tiff_data = bytes.fromhex("1235cd1235cd")
tiff_expected = bytes.fromhex("122398122398")
tiff_out = binary_output(flate_encode_source(tiff_data, tiff_params, flush=True))
assert zlib.decompress(tiff_out) == tiff_expected
assert binary_output(flate_decode_source(zlib.compress(tiff_expected), len(tiff_data),
                                         tiff_params)) == tiff_data
if "--ghostscript" in sys.argv:
    assert binary_output(flate_decode_source(tiff_out, len(tiff_data), tiff_params),
                         ghostscript=True) == tiff_data
    gs_encoded = binary_output(flate_encode_source(tiff_data, tiff_params), ghostscript=True)
    assert binary_output(flate_decode_source(gs_encoded, len(tiff_data), tiff_params)) == tiff_data

# The first flush occurs mid-row; the final row is closed with only two bytes.
adaptive_partial = png_data[:-1]
adaptive_params = "<< /Predictor 15 /Columns 3 >>"
encoded = binary_output(flate_encode_source(adaptive_partial, adaptive_params, flush=True))
assert zlib.decompress(encoded) == bytes.fromhex("010a0a0a020000")
assert binary_output(flate_decode_source(encoded, len(adaptive_partial),
                                         adaptive_params)) == adaptive_partial

# Close, flush and shared guest cursors in both directions.
packed = zlib.compress(b"abc").hex()
chain = f"/s ({packed}5441494c>) /ASCIIHexDecode filter def "
check(chain + "s /FlateDecode filter 3 string readstring s 8 string readstring",
      "(abc) true (TAIL) false")
check(chain + "s /FlateDecode filter flushfile s 8 string readstring", "(TAIL) false")
check(chain + "s << /CloseSource true >> /FlateDecode filter flushfile s 8 string readstring",
      "() false")
check(chain + f"s /FlateDecode filter closefile s 2 string readstring exch <{packed[:4]}> eq",
      "true true")
if "--ghostscript" in sys.argv:
    source = chain + "s /FlateDecode filter flushfile s 8 string readstring pop print"
    assert binary_output(source, ghostscript=True) == binary_output(source) == b"TAIL"
check("/b 96 string def /s b /ASCIIHexEncode filter def "
      "s << /CloseTarget true >> /FlateEncode filter "
      "dup (a) writestring dup flushfile dup flushfile dup (bc) writestring closefile "
      "b /ASCIIHexDecode filter /FlateDecode filter 8 string readstring", "(abc) false")
check(f"<{zlib.compress(b'12 34').hex()}> /FlateDecode filter cvx exec", "12 34")
check("/f 96 string /FlateEncode filter def f closefile f closefile true", "true")
check("2 string /FlateEncode filter dup (a) writestring closefile", error="ioerror")
check("96 string << /Effort 10 >> /FlateEncode filter", error="rangecheck")
check("96 string << /Effort 0.0 >> /FlateEncode filter", error="typecheck")
check("96 string << /CloseTarget 0 >> /FlateEncode filter", error="typecheck")
check("() << /Predictor 5 >> /FlateDecode filter", error="rangecheck")
check("() << /Predictor 10 /BitsPerComponent 16 >> /FlateDecode filter", error="rangecheck")
check("() << /Predictor 2 /Columns 0 >> /FlateDecode filter", error="rangecheck")
check("() << /Predictor 2 /Colors 1.0 >> /FlateDecode filter", error="typecheck")
check("() << /Predictor 1 /Columns 0 /Effort -2 >> /FlateDecode filter pop true", "true")
check("(path) noaccess /FlateDecode filter", error="invalidaccess")
check("8 string readonly /FlateEncode filter", error="invalidaccess")
check("false /FlateDecode filter", error="typecheck")
check("/FlateEncode filter", error="stackunderflow")
check("() /FlateDecode filter flushfile", error="ioerror")
check(f"<{packed[:-2]}> /FlateDecode filter flushfile", error="ioerror")
check(f"<{packed[:-2]}00> /FlateDecode filter flushfile", error="ioerror")
check("(invalid) /FlateDecode filter flushfile", error="ioerror")
check(f"<{zlib.compress(bytes([5, 1])).hex()}> << /Predictor 10 >> /FlateDecode filter "
      "flushfile", error="ioerror")
check(f"<{zlib.compress(b'A' * 65536).hex()}> /FlateDecode filter flushfile",
      error="limitcheck")

check("/fs 32 array def 0 1 31 { fs exch () /FlateDecode filter put } for "
      "() /FlateDecode filter", error="limitcheck")
check("/fs 32 array def 0 1 31 { fs exch () /FlateDecode filter put } for "
      "fs 0 get closefile () /FlateDecode filter closefile true", "true")
check("64 { () /FlateDecode filter pop } repeat true", "true")
print("filter driver passed")
