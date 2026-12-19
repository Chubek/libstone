"""Check new font operator contracts and bundled-driver behavior."""
from pathlib import Path
import re
import subprocess
import sys
import tempfile

project = Path(__file__).resolve().parents[1]
checker, cli = sys.argv[1:3]
if checker != "--driver-only":
    prefix = ""
    for name, path in (
        ("new", "Runtime/vm.lua"),
        ("install_graphics", "Runtime/graphics.lua"),
        ("install_execution", "Runtime/execution.lua"),
        ("new_resources", "Runtime/font_resources.lua"),
        ("currentfont", "Commands/currentfont.lua"),
    ):
        prefix += f"local {name} = (function()\n{(project / path).read_text()}\nend)()\n"

    with tempfile.TemporaryDirectory() as tmp:
        assertions = Path(tmp) / "assertions.lua"
        assertions.write_text(prefix + (project / "tests/font-operators-check.lua").read_text())
        for name in ("findencoding", "selectfont", "glyphshow", "rootfont", "setcachedevice2",
                     "xshow", "yshow"):
            command = [checker, name, project / "Commands" / (name + ".lua"), assertions]
            subprocess.run(command, check=True)
        assertions.write_text("return false\n")
        if subprocess.run(command, capture_output=True).returncode == 0:
            raise SystemExit("checker accepted a deliberately wrong result")
        print("font operator checker passed and rejected deliberately wrong result")


def check(source, expected="", *, error=None):
    result = subprocess.run([cli], input=source, text=True, capture_output=True, timeout=60)
    if error:
        assert result.returncode == 1 and not result.stdout, (source, result)
        assert re.fullmatch(rf"{error} at byte \d+\n", result.stderr), (source, result)
    else:
        assert (result.returncode, result.stdout, result.stderr) == (
            0, expected + "\n", ""
        ), (source, result)


base = "/Test << /FontType 3 /FontMatrix [1 0 0 1 0 0] /FontBBox [0 0 20 20] "
glyph = (
    base + "/Encoding [/A] /BuildGlyph "
    "{exch pop /unencoded eq {2 3} {5 7} ifelse setcharwidth} >> definefont "
)
check(glyph + "pop false /Test 2 selectfont currentfont rootfont eq "
      "10 20 moveto /unencoded glyphshow currentpoint",
      "false true 14.0 26.0")
check(glyph + "/Saved exch def /findfont {pop Saved} def "
      "/Unknown [2 1 -1 3 0 0] selectfont 10 20 moveto /unencoded glyphshow currentpoint",
      "11.0 31.0")
check(glyph + "pop /findfont {0 0 div} def /Test 2 selectfont "
      "0 0 moveto /unencoded glyphshow currentpoint", "4.0 6.0")
check(glyph + "setfont /unencoded glyphshow", error="nocurrentpoint")
check(glyph + "setfont 0 0 moveto 1 glyphshow", error="typecheck")
check("false /Unavailable 2 selectfont", error="invalidfont")
check("false /unencoded glyphshow", error="invalidfont")
check("/ISOLatin1Encoding findencoding ISOLatin1Encoding eq "
      "(StandardEncoding) findencoding StandardEncoding eq "
      "/Custom [/.notdef] /Encoding defineresource /Custom findencoding eq",
      "true true true")
check("/Missing findencoding", error="undefinedresource")

char = (
    base + "/Encoding [/A /.notdef /A] /BuildChar "
    "{exch pop 1 add 0 setcharwidth} >> definefont setfont "
)
check(char + "10 20 moveto /A glyphshow /B glyphshow currentpoint", "13.0 20.0")
check(char.replace("[/A /.notdef /A]", "[/A]") + "0 0 moveto /B glyphshow",
      error="invalidfont")
check(base + "/Encoding [] /BuildGlyph {exch pop /outer eq "
      "{2 0 setcharwidth 0 0 moveto /inner glyphshow} {3 0 setcharwidth} ifelse} >> "
      "definefont setfont 10 20 moveto /outer glyphshow currentpoint", "12.0 20.0")
check(base + "/Encoding [] /BuildGlyph "
      "{exch pop 0 0 setcharwidth 0 0 moveto glyphshow} >> "
      "definefont setfont 0 0 moveto /Loop glyphshow", error="limitcheck")

for mode, expected in ((0, "32.0 43.0"), (1, "35.0 47.0")):
    check(base + f"/WMode {mode} /Encoding [] /BuildGlyph {{pop pop "
          "2 3 0 0 3 4 5 7 11 13 setcachedevice2} >> definefont setfont "
          "30 40 moveto /A glyphshow currentpoint", expected)

check(char + "false 10 20 moveto (AB) [3 -5 false] xshow currentpoint "
      "(AB) <95200002FFFE0006> yshow currentpoint", "false 8.0 20.0 8.0 24.0")
check(char + "10 20 moveto () [false] yshow currentpoint", "10.0 20.0")
check(char + "0 0 moveto (AB) [1] xshow", error="rangecheck")
check(char + "0 0 moveto (AB) [1 2] noaccess yshow", error="invalidaccess")

if "--type1" in sys.argv[3:]:
    check("/Helvetica 20 selectfont 0 0 moveto /Aacute glyphshow currentpoint "
          "0 eq exch 0 gt false StandardEncoding {/Aacute eq or} forall not",
          "true true true")
    check("/Helvetica 20 selectfont 0 0 moveto /.notdef glyphshow currentpoint "
          "0 0 moveto /NoSuchGlyph glyphshow currentpoint 3 -1 roll eq 3 1 roll eq",
          "true true")
    check("/Helvetica findfont dup length dict begin "
          "{1 index /FID ne {def} {pop pop} ifelse} forall "
          "/Encoding ISOLatin1Encoding def currentdict end "
          "/Helvetica-ISOLatin1 exch definefont pop "
          "/Helvetica-ISOLatin1 1000 selectfont (\\351) stringwidth "
          "0 0 moveto /eacute glyphshow currentpoint",
          "556.0 0.0 556.0 0.0")
    copy = "/Helvetica findfont dup length dict copy dup "
    check(copy + "/Encoding [0 /W /.notdef 0] 1 2 getinterval put "
          "/Reencoded exch definefont 1000 scalefont setfont "
          "0 0 moveto (\\000) show currentpoint "
          "0 0 moveto (\\000) false charpath pathbbox",
          "944.0 0.0 22.0 0.0 929.0 729.0")
    check(copy + "/Encoding [/A (W)] put /Bad exch definefont", error="typecheck")
    check(copy + "/Encoding [/A] noaccess put /Bad exch definefont", error="invalidfont")
    check(copy + "/CharStrings 0 dict put /Bad exch definefont", error="invalidfont")

print("font operator driver passed")
