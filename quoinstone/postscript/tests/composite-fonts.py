"""Exercise FMapType 9 composition and CIDInit scoping through the interpreter."""
import re
import subprocess
import sys
import tempfile
from pathlib import Path


if len(sys.argv) > 2:
    project = Path(__file__).resolve().parents[1]
    prefix = ""
    for name, path in (
        ("new", "Runtime/vm.lua"),
        ("install_execution", "Runtime/execution.lua"),
        ("new_resources", "Runtime/font_resources.lua"),
        ("install_composite_fonts", "Runtime/composite_fonts.lua"),
    ):
        prefix += f"local {name} = (function()\n{(project / path).read_text()}\nend)()\n"
    with tempfile.TemporaryDirectory() as tmp:
        assertions = Path(tmp) / "assertions.lua"
        assertions.write_text(prefix + (project / "tests/composite-fonts-check.lua").read_text())
        for name in ("composefont", "begincmap", "endcmap", "begincodespacerange",
                     "endcodespacerange", "beginbfchar", "endbfchar", "usefont"):
            command = [sys.argv[2], name, project / "Commands" / (name + ".lua"), assertions]
            subprocess.run(command, check=True)
        assertions.write_text("return false\n")
        if subprocess.run(command, capture_output=True).returncode == 0:
            raise SystemExit("checker accepted a deliberately wrong result")
        print("composite font checker passed and rejected deliberately wrong result")


def check(source, expected="", *, error=None):
    p = subprocess.run([sys.argv[1]], input=source, text=True,
                       capture_output=True, timeout=60)
    if error:
        assert p.returncode == 1 and not p.stdout, (source, p)
        assert re.fullmatch(rf"{error} at byte \d+\n", p.stderr), (source, p)
    else:
        assert (p.returncode, p.stdout, p.stderr) == (0, expected + "\n", ""), (source, p)


cidinit = "/CIDInit /ProcSet findresource begin "
start = (cidinit + "12 dict begin begincmap /CMapName /DemoMap def /CMapType 1 def "
         "/CIDSystemInfo [null null] def ")
end = "endcmap CMapName currentdict /CMap defineresource pop end end "
mapping = ("2 begincodespacerange <00> <7F> <8140> <82FE> endcodespacerange "
           "1 beginbfchar <01> /Named endbfchar "
           "1 usefont 1 beginbfchar <8140> <00> endbfchar ")
font = "/FontType 3 /FontMatrix [1 0 0 1 0 0] /FontBBox [0 0 20 20] "
leaves = (
    f"/One << {font} /Encoding [] /BuildGlyph {{exch pop /Named eq "
    "{ currentfont /Tag get 1 eq rootfont /FontType get 0 eq and {2 0} {99 0} ifelse } "
    "{7 0} ifelse setcharwidth "
    "newpath 0 0 moveto 1 0 lineto 0 1 lineto closepath fill } /Tag 1 >> definefont pop "
    f"/Two << {font} /Encoding [/Zero] /BuildChar "
    "{exch pop 10 add 0 setcharwidth} >> definefont pop "
)
compose = "/Demo /DemoMap [/One /Two] composefont "
setup = start + mapping + end + leaves + compose

check("systemdict /begincmap known /CIDInit /ProcSet findresource /begincmap known "
      "9 /FMapType findresource 0 /FontType findresource", "false true 9 0")
check(setup + "dup /Demo findfont eq exch dup /FontType get exch dup /FMapType get "
      "exch dup /WMode get exch dup /Encoding get 1 get exch /FDepVector get 1 get "
      "/Two findfont eq", "true 0 9 0 1 true")
check(setup + "(Demo) (DemoMap) [(One) /Two findfont] composefont "
      "2 copy ne /Demo findfont 2 index eq 4 2 roll pop pop", "true true")
check(setup + "setfont <018140028121> stringwidth 0 0 moveto <018140> show currentpoint",
      "26.0 0.0 12.0 0.0")
check(setup + "2 scalefont setfont <018140> stringwidth "
      "0 0 moveto <018140> [3 5 false] xshow currentpoint "
      "<018140> [1 2 3 4] xyshow currentpoint",
      "24.0 0.0 8.0 0.0 12.0 6.0")
check(setup + "[2 1 -1 3 5 6] makefont setfont <018140> stringwidth "
      "0 0 moveto <01> false charpath pathbbox", "24.0 12.0 4.0 6.0 7.0 9.0")
check(setup + "setfont {exch pop pop currentfont /OrigFont get /One findfont eq "
      "rootfont /Demo findfont eq} <01814002> cshow currentfont rootfont eq",
      "1 true true 0 false true 0 true true true")
check(setup + "2 scalefont setfont {pop /measured exch def pop "
      "<00> stringwidth pop measured eq} <8140> cshow", "true")
check(setup + "setfont 0 0 moveto 8 0 256 <018140> widthshow currentpoint "
      "0 0 moveto 6 0 1 <018140> widthshow currentpoint", "20.0 0.0 18.0 0.0")
check(setup + "setfont <81> stringwidth <8001> stringwidth <813F> stringwidth",
      "7.0 0.0 9.0 0.0 7.0 0.0")
check(start + mapping + "1 begincodespacerange <F0000000> <FFFFFFFF> endcodespacerange "
      "0 usefont 1 beginbfchar <FFFFFFFF> /Named endbfchar " + end + leaves + compose +
      "setfont 0 0 moveto 3 0 -1 <FFFFFFFF> widthshow currentpoint", "5.0 0.0")
check(setup + "pop /s save def /Temp /DemoMap [/One /Two] composefont pop "
      "s restore /Temp /Font resourcestatus", "false")
check(start + "/s save def 1 begincodespacerange <00> <FF> endcodespacerange "
      "s restore " + mapping + end + leaves + compose + "setfont <018140> stringwidth",
      "12.0 0.0")
check(start + mapping + "/WMode 1 def " + end + leaves +
      f"/Vert << {font} /Encoding [] /BuildGlyph "
      "{pop pop 3 0 0 0 5 5 0 5 1 2 setcachedevice2} >> definefont pop "
      "/Vertical /DemoMap [/Vert /Two] composefont setfont <018140> stringwidth", "10.0 5.0")

for source, error in [
    ("composefont", "stackunderflow"),
    ("begincmap", "undefined"),
    (cidinit + "0 dict begin -1 beginbfchar", "rangecheck"),
    (start + "1 beginbfchar <12> endbfchar", "stackunderflow"),
    (start + "1 beginbfchar <12> 37 endbfchar", "typecheck"),
    (start + "1 beginbfchar <12> <1234> endbfchar", "rangecheck"),
    (start + "2 begincodespacerange <00> <80> <8040> <80FF> endcodespacerange endcmap",
     "rangecheck"),
    (start + "1 begincodespacerange <8120> <82FE> noaccess endcodespacerange",
     "invalidaccess"),
    ("/x /Missing [] composefont", "undefinedresource"),
    ("/x << /CodeMap << >> >> [] composefont", "invalidfont"),
    (setup + "/x /DemoMap [/Missing /Two] composefont", "undefinedresource"),
    (setup + "/x /DemoMap [/One /Two] noaccess composefont", "invalidaccess"),
    (setup + "/x /DemoMap [/One] composefont", "rangecheck"),
    (setup + "/x /DemoMap [/Demo /Two] composefont", "invalidfont"),
    (setup + "/DemoMap /CMap findresource true setglobal /x exch [/One /Two] composefont",
     "invalidaccess"),
    (setup + "setfont 0 0 moveto {} () kshow", "invalidfont"),
    (setup + "setfont 0 0 moveto /Named glyphshow", "invalidfont"),
    (setup + "setfont 0 0 moveto <018140> [1] xshow", "rangecheck"),
]:
    check(source, error=error)

print("composite font driver passed")
