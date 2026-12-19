"""Exercise filters through the PostScript driver; pass the path to quoin-ps."""

import re
import subprocess
import sys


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
print("filter driver passed")
