"""Execution/reader integration checks; pass the path to the built quoin-ps."""
import subprocess
import sys

cli = sys.argv[1]


def check(source, out="", error=""):
    if isinstance(source, str):
        source = source.encode()
    result = subprocess.run([cli], input=source, capture_output=True, timeout=60)
    expected = (1 if error else 0, b"" if error else (out + "\n").encode(), error.encode())
    actual = (result.returncode, result.stdout, result.stderr)
    assert actual == expected, (source, actual, expected)


check("false { 1 } { 2 } ifelse", "2")
check("true { false } if", "false")
check("true cvx { 11 } if false cvx { 12 } if", "11")
check("false cvx { 1 } { 2 } ifelse", "2")
check("2 cvx { 7 } repeat", "7 7")
check("1 cvx 1 cvx 3 cvx {} for", "1 2 3")
check("-1 cvx {} repeat", error="rangecheck at byte 10\n")
check("/p { 2 3 add } def p", "5")
check("{ { 7 } exec } exec", "7")
check("0 1 4 { dup 2 eq { exit } if } for 8", "0 1 2 8")
check("3 -1 1 {} for", "3 2 1")
check("16#ff 2#101 1.5e1", "255 5 15.0")
check(b"12" + bytes([136, 255, 141, 0, 142, 1]) + b"x", "12 -1 false (x)")
check(b"{" + bytes([136, 7]) + b"} exec", "7")
check(b"1 " + bytes([142, 2, 0]), error="syntaxerror at byte 2\n")
check("{ 8#17 } exec", "15")
check("/0x10 17 def 0x10", "17")
check("1e9999", error="limitcheck at byte 0\n")
check("{ 1e9999 }", error="limitcheck at byte 2\n")
check("0 { 99 } repeat 3 { 8 } repeat", "8 8 8")
check("{ 4 exit 5 } loop 6", "4 6")
check("(ab) {} forall", "97 98")
check("{ 1 stop 2 } stopped 3", "1 true 3")
check("{ 1 } stopped", "1 false")
check("4 stop 5", "4")
check("{ pop } stopped", "true")
check("false countexecstack {countexecstack {countexecstack} exec} exec countexecstack",
      "false 0 1 2 0")
check("[9 8] dup execstack", "[9 8] []")
check("{ {4 array execstack} exec false } exec", "[{false} {}] false")
check("(3 array execstack 7) cvx exec", "[( 7)] 7")
check("(" + b"1 array execstack 0 get type 7".hex() + ">) /ASCIIHexDecode filter cvx exec",
      "filetype 7")
check("true setpacking {1 array execstack 0 get type} exec", "packedarraytype")
check("{1 array execstack 0 get rcheck} executeonly exec", "false")
check("1 {2 array execstack} repeat {2 array execstack} stopped",
      "[/--loop-- {}] [/--stopped-- {}] false")
check("/a [/prefix 99 98 /suffix] def "
      "{a 1 2 getinterval execstack pop a 1 get dup length 1 sub 8 put 7} exec "
      "a 0 get a 2 get a 3 get", "8 /prefix 98 /suffix")
check("execstack", error="stackunderflow at byte 0\n")
check("false execstack", error="typecheck at byte 6\n")
check("0 array {execstack} stopped", "[] true")
check("1 array readonly {execstack} stopped", "[null] true")
check("mark true setglobal 3 array false setglobal "
      "{{execstack} exec} stopped", "mark [null null null] true")
check("false countdictstack 0 dict begin 0 dict begin countdictstack cleardictstack "
      "cleardictstack countdictstack currentdict userdict eq", "false 2 4 2 true")
check("0 dict begin cleardictstack end", error="dictstackunderflow at byte 28\n")
check("exit", error="invalidexit at byte 0\n")
check("2 { } if", error="typecheck at byte 6\n")
check("-1 {} repeat", error="rangecheck at byte 6\n")
check("{ 1", error="syntaxerror at byte 0\n")
check("42(unterminated", error="syntaxerror at byte 2\n")
check("token", error="stackunderflow at byte 0\n")
check("(false  7) token", "( 7) false true")
check("( % comment) token", "false")
check("filter", error="stackunderflow at byte 0\n")
check("<~87cURD]i,\"Ebo7~>", "(Hello World)")
check("<~!~>", error="syntaxerror at byte 0\n")
check("<< /a 1 /a 2 /b false >> dup /a get exch /b get", "1 false")
check("/a [null 7] def a 0 a 1 1 getinterval put a", "[[7] 7]")
check("/a 1 array def a 0 a put a", "[--nostringval--]")
check("<< /a >>", error="rangecheck at byte 6\n")
check("/true {7} def true /false load", "7 false")
check("/s (9) cvx def { //s } exec", "9")
check("/a /a cvx def a", error="limitcheck at byte 14\n")

# Reading through one alias advances the cursor seen by the others.
check("(312032>) /ASCIIHexDecode filter dup token pop pop token", "2 true")
check("(20202578>) /ASCIIHexDecode filter dup token exch 4 string readstring",
      "false () false")
check("(48656c6c6f>) /ASCIIHexDecode filter dup 7 string readstring 3 2 roll closefile",
      "(Hello) false")
check("/b 16 string def b /ASCIIHexEncode filter dup (Hi) writestring closefile "
      "b 0 5 getinterval", "(4869>)")
check("/b 16 string def b /ASCII85Encode filter dup (Hi) writestring closefile "
      "b 0 5 getinterval /ASCII85Decode filter 2 string readstring", "(Hi) true")
check("<0241424380> /RunLengthDecode filter 4 string readstring", "(ABC) false")
check("(AQ>) /ASCIIHexDecode filter token", error="ioerror at byte 29\n")

check("1 1 moveto 10 1 lineto strokepath currentpoint", "1.0 1.5")
check("/move {pop pop old restore} def /noop {} def 0 0 moveto 1 1 lineto "
      "/old save def /move load {pop pop} /noop load /noop load pathforall",
      error="invalidrestore at byte 124\n")
check("0 0 10 10 rectclip clippath currentpoint", "0.0 0.0")
check("1 2 moveto [] rectfill [0 0 4 5] matrix rectstroke currentpoint", "1.0 2.0")
check("1 2 moveto {0 0 10 10 setbbox 0 0 moveto 10 10 lineto} ustroke currentpoint", "1.0 2.0")
check("5 setlinewidth nulldevice showpage currentlinewidth clippath currentpoint", "5 0.0 0.0")
check("<< /BeginPage {/count exch def} /EndPage {pop pop true} >> setpagedevice "
      "{showpage count} exec", "1")
check("<< /EndPage {pop pop stop} >> setpagedevice {showpage 9} stopped 10", "true 10")
check("<< /Install {2 2 scale} >> setpagedevice matrix defaultmatrix", "[2.0 0.0 0.0 2.0 0 0]")
check("<< /NumCopies 2 >> setpagedevice currentpagedevice /NumCopies get", "2")
check("[/Indexed /DeviceRGB 1 <FF000000FF00>] setcolorspace 1 setcolor currentrgbcolor",
      "0.0 1.0 0.0")
check("[/DeviceN [/Ink] /DeviceRGB {0 0}] setcolorspace currentrgbcolor", "1.0 0 0")
check("<< /ShadingType 2 /ColorSpace /DeviceRGB /Coords [0 0 100 0] "
      "/Function << /FunctionType 2 /Domain [0 1] /C0 [0 0 0] /C1 [1 1 1] /N 1 >> >> shfill")
check("<< /HalftoneType 1 /Frequency 60 /Angle 45 /SpotFunction {pop} >> sethalftone")
check("currentsmoothness .25 setsmoothness gsave 2 setsmoothness "
      "currentsmoothness grestore currentsmoothness", "0.0 1 0.25")
check("<< /PatternType 1 /PaintType 1 /TilingType 1 /BBox [0 0 5 5] /XStep 5 /YStep 5 "
      "/PaintProc {pop /painted true def 0 0 4 4 rectfill} >> matrix makepattern setpattern "
      "{0 0 10 10 rectfill painted} exec", "true")

font = ("/Box << /FontType 3 /FontMatrix [1 0 0 1 0 0] /FontBBox [0 0 4 4] "
        "/Encoding [] /BuildChar {pop pop 5 0 setcharwidth 0 0 4 4 rectfill} >> "
        "definefont pop /Box findfont 2 scalefont setfont ")
check(font + "(aa) stringwidth", "20.0 0.0")
check(font + "10 20 moveto (ab) show currentpoint", "30.0 20.0")
check(font + "10 20 moveto (ab) [1 2 3 4] xyshow currentpoint", "14.0 26.0")
check(font + "10 20 moveto {pop pop 1 0 rmoveto} (ab) kshow currentpoint", "31.0 20.0")
check(font + "{pop pop} (ab) cshow", "97 98")
check(font + "10 20 moveto (ab) false charpath currentpoint", "30.0 20.0")
check(font + "currentfont wcheck", "false")
print("execution driver passed")
